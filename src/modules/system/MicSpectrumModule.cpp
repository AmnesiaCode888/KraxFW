#include "MicSpectrumModule.hpp"
#include "core/HwReq.hpp"
#include "core/Logger.hpp"
#include "hal/BoardPins.hpp"
#include "ui/Layout.hpp"
#include <Arduino.h>
#include <cmath>
#include <cstdio>
#include <driver/i2s.h>

namespace krax {

namespace {

constexpr i2s_port_t kI2sPort = I2S_NUM_0;
constexpr uint32_t kSampleRate = 16000;
constexpr uint32_t kTickIntervalMs = 40; // ~25 fps
constexpr float kMinDb = -60.0f;
constexpr float kFloorDb = -54.0f;
constexpr float kGainTable[4] = {1.0f, 2.0f, 4.0f, 8.0f};
constexpr const char* kGainLabel[4] = {"x1", "x2", "x4", "x8"};

// 16 log-spaced Goertzel coefficients: 2 * cos(2 * pi * f / 16000)
// Frequencies (Hz): 120, 156, 204, 266, 347, 453, 591, 771,
//                   1006, 1312, 1712, 2233, 2914, 3802, 4961, 6473
constexpr float kGoertzelCoeff[MicSpectrumModule::kBandCount] = {
    1.997776f, 1.996245f, 1.993585f, 1.989098f,
    1.981494f, 1.968582f, 1.946704f, 1.909753f,
    1.847760f, 1.745011f, 1.577225f, 1.310683f,
    0.903864f, 0.317756f, -0.453408f, -1.320496f,
};

// Precomputed 64-point Hann window in flash (.rodata) to avoid runtime trig & RAM.
constexpr float kHann64[MicSpectrumModule::kWindowSamples] = {
    0.000000f, 0.002485f, 0.009914f, 0.022214f, 0.039262f, 0.060889f, 0.086881f, 0.116978f,
    0.150882f, 0.188255f, 0.228725f, 0.271888f, 0.317309f, 0.364538f, 0.413103f, 0.462520f,
    0.512296f, 0.561932f, 0.610930f, 0.658804f, 0.705079f, 0.749295f, 0.791015f, 0.829822f,
    0.865327f, 0.897171f, 0.925027f, 0.948604f, 0.967647f, 0.981948f, 0.991340f, 0.995708f,
    0.995708f, 0.991340f, 0.981948f, 0.967647f, 0.948604f, 0.925027f, 0.897171f, 0.865327f,
    0.829822f, 0.791015f, 0.749295f, 0.705079f, 0.658804f, 0.610930f, 0.561932f, 0.512296f,
    0.462520f, 0.413103f, 0.364538f, 0.317309f, 0.271888f, 0.228725f, 0.188255f, 0.150882f,
    0.116978f, 0.086881f, 0.060889f, 0.039262f, 0.022214f, 0.009914f, 0.002485f, 0.000000f,
};

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int16_t clampi16(int32_t v) {
    return static_cast<int16_t>(v < -32768 ? -32768 : (v > 32767 ? 32767 : v));
}

} // namespace

bool MicSpectrumModule::initMicCodec(I2cBus& bus) {
    auto wr = [&](uint8_t reg, uint8_t val) {
        return bus.writeReg8(I2cAddr::kEs8311, reg, val) == Error::None;
    };

    // Assert digital/CSM reset, release, then power up CSM.
    if (!wr(0x00, 0x1F)) return false;
    delay(10);
    wr(0x00, 0x00);
    wr(0x00, 0x80);

    // BCLK-as-MCLK mode: 16 kHz * 16-bit 2-slot frame = 32*Fs BCLK -> x8 = 256*Fs internal clock.
    wr(0x01, 0xBF);
    wr(0x02, 0x18); // PRE_DIV=0 (/1), PRE_MULTI=3 (x8)
    wr(0x03, 0x10); // ADC OSR
    wr(0x04, 0x10); // DAC OSR
    wr(0x05, 0x00); // ADC/DAC MCLK dividers = /1
    wr(0x06, 0x03); // BCLK divider (slave ignores)
    wr(0x07, 0x00); // LRCK div H
    wr(0x08, 0xFF); // LRCK div L (= 256)

    // 16-bit standard I2S frame.
    wr(0x09, 0x0C); // SDP_IN 16-bit
    wr(0x0A, 0x0C); // SDP_OUT 16-bit

    // Power up analog references + PGA + ADC, keep DAC muted & powered down to avoid feedback.
    wr(0x0D, 0x01); // Power up analog refs
    wr(0x0E, 0x02); // Power up PGA + ADC modulator
    wr(0x12, 0x02); // Power down DAC
    wr(0x13, 0x00); // Disable speaker/HP driver
    wr(0x14, 0x1A); // Analog mic select + PGA gain (+24 dB)
    wr(0x15, 0x40); // ADC ramp rate
    wr(0x16, 0x04); // ADC gain scale
    wr(0x17, 0xBF); // ADC digital volume (0 dB)
    wr(0x1C, 0x6A); // ADC HPF / DC cancel enabled
    wr(0x32, 0x00); // DAC volume mute
    wr(0x37, 0x08); // Bypass DAC EQ
    wr(0x44, 0x08); // Consistent with Audio.cpp
    return true;
}

void MicSpectrumModule::shutdownMicCodec(I2cBus& bus) {
    bus.writeReg8(I2cAddr::kEs8311, 0x32, 0x00); // Mute DAC
    bus.writeReg8(I2cAddr::kEs8311, 0x14, 0x00); // Power down mic/PGA
    bus.writeReg8(I2cAddr::kEs8311, 0x0E, 0xFF); // Power down ADC
    bus.writeReg8(I2cAddr::kEs8311, 0x0D, 0xFC); // Power down analog refs
    bus.writeReg8(I2cAddr::kEs8311, 0x00, 0x00); // Power down CSM
}

bool MicSpectrumModule::startI2sRx() {
    i2s_config_t cfg{};
    cfg.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX);
    cfg.sample_rate = kSampleRate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count = 4;
    cfg.dma_buf_len = kBatchSamples;
    cfg.use_apll = false;
    cfg.tx_desc_auto_clear = false;
    cfg.fixed_mclk = 0;

    if (i2s_driver_install(kI2sPort, &cfg, 0, nullptr) != ESP_OK) {
        KRAX_LOGW("MIC", "i2s_driver_install failed");
        return false;
    }

    i2s_pin_config_t pins{};
    pins.mck_io_num = I2S_PIN_NO_CHANGE;
    pins.bck_io_num = BoardPins::kI2sBclk;
    pins.ws_io_num = BoardPins::kI2sLrck;
    pins.data_out_num = I2S_PIN_NO_CHANGE;
    pins.data_in_num = BoardPins::kI2sDin;

    if (i2s_set_pin(kI2sPort, &pins) != ESP_OK) {
        KRAX_LOGW("MIC", "i2s_set_pin failed");
        i2s_driver_uninstall(kI2sPort);
        return false;
    }

    i2s_zero_dma_buffer(kI2sPort);
    delay(5); // Let BCLK/LRCK stabilize before configuring ES8311 shadow registers.
    i2sInstalled_ = true;
    return true;
}

void MicSpectrumModule::stopI2sRx() {
    if (!i2sInstalled_) return;
    i2s_driver_uninstall(kI2sPort);
    i2sInstalled_ = false;
}

void MicSpectrumModule::onEnter(AppContext& ctx) {
    // Release shared I2S0 from speaker Audio HAL first.
    ctx.hal.audio.end();

    for (uint8_t i = 0; i < kBandCount; ++i) {
        bands_[i] = 0.0f;
        peaks_[i] = 0.0f;
        peakHold_[i] = 0;
    }
    for (uint8_t i = 0; i < kScopeSamples; ++i) {
        scope_[i] = 0;
    }
    rmsDb_ = kMinDb;
    peakDb_ = kMinDb;
    lastTickMs_ = 0;
    peakDbHoldUntilMs_ = 0;
    codecOk_ = false;
    i2sInstalled_ = false;

    if (!ctx.hal.probes.es8311) {
        ctx.requestDirty(Dirty::All);
        return;
    }

    if (startI2sRx()) {
        if (initMicCodec(ctx.hal.i2c)) {
            codecOk_ = true;
            KRAX_LOGI("MIC", "ES8311 mic ready (16 kHz RX)");
        } else {
            KRAX_LOGW("MIC", "ES8311 mic I2C init failed");
            stopI2sRx();
        }
    }

    ctx.requestDirty(Dirty::All);
}

void MicSpectrumModule::onExit(AppContext& ctx) {
    if (codecOk_) {
        shutdownMicCodec(ctx.hal.i2c);
        codecOk_ = false;
    }
    stopI2sRx();
}

void MicSpectrumModule::processAudioFrame(uint32_t nowMs) {
    size_t bytesRead = 0;
    const esp_err_t err = i2s_read(
        kI2sPort, samples_, sizeof(samples_), &bytesRead, pdMS_TO_TICKS(8));
    if (err != ESP_OK || bytesRead < sizeof(int16_t) * kWindowSamples) {
        return;
    }

    const uint16_t count = static_cast<uint16_t>(bytesRead / sizeof(int16_t));
    int32_t sum = 0;
    for (uint16_t i = 0; i < count; ++i) {
        sum += samples_[i];
    }
    const float mean = static_cast<float>(sum) / static_cast<float>(count);
    const float gain = kGainTable[gainIdx_ & 3u];

    // DC-removed RMS calculation
    float sumSq = 0.0f;
    for (uint16_t i = 0; i < count; ++i) {
        const float s = (static_cast<float>(samples_[i]) - mean) * gain;
        sumSq += s * s;
    }
    const float rms = sqrtf(sumSq / static_cast<float>(count));
    const float instDb = (rms > 1.0f)
                             ? clampf(20.0f * log10f(rms / 32768.0f), kMinDb, 0.0f)
                             : kMinDb;

    // Smooth fast attack, slower release
    const float dbAlpha = (instDb > rmsDb_) ? 0.55f : 0.22f;
    rmsDb_ += (instDb - rmsDb_) * dbAlpha;
    if (rmsDb_ >= peakDb_ || static_cast<int32_t>(nowMs - peakDbHoldUntilMs_) >= 0) {
        peakDb_ = rmsDb_;
        peakDbHoldUntilMs_ = nowMs + 1200u;
    }

    // Decimated 64-sample snapshot for Scope view
    const uint16_t step = (count >= kScopeSamples * 2) ? 2 : 1;
    for (uint8_t i = 0; i < kScopeSamples; ++i) {
        const uint16_t idx = static_cast<uint16_t>(i * step);
        const int16_t raw = (idx < count) ? samples_[idx] : 0;
        const int32_t v = static_cast<int32_t>((static_cast<float>(raw) - mean) * gain);
        scope_[i] = clampi16(v);
    }

    // 16-band Hann-windowed Goertzel spectrum over first 64 samples
    const float normScale = gain / (32768.0f * 16.0f);
    for (uint8_t b = 0; b < kBandCount; ++b) {
        const float coeff = kGoertzelCoeff[b];
        float s1 = 0.0f;
        float s2 = 0.0f;
        for (uint8_t n = 0; n < kWindowSamples; ++n) {
            const float x = (static_cast<float>(samples_[n]) - mean) * kHann64[n];
            const float s0 = x + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        const float pwr = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        const float mag = (pwr > 0.0f ? sqrtf(pwr) : 0.0f) * normScale;
        const float bandDb = (mag > 1e-4f) ? (20.0f * log10f(mag)) : kMinDb;
        const float target = clampf((bandDb - kFloorDb) / (-kFloorDb), 0.0f, 1.0f);

        const float alpha = (target > bands_[b]) ? 0.62f : 0.24f;
        bands_[b] += (target - bands_[b]) * alpha;

        if (bands_[b] >= peaks_[b]) {
            peaks_[b] = bands_[b];
            peakHold_[b] = 8; // ~320 ms hold
        } else if (peakHold_[b] > 0) {
            --peakHold_[b];
        } else {
            peaks_[b] = peaks_[b] > 0.025f ? (peaks_[b] - 0.025f) : 0.0f;
        }
    }
}

void MicSpectrumModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (!codecOk_) return;
    if ((nowMs - lastTickMs_) < kTickIntervalMs) return;
    lastTickMs_ = nowMs;

    processAudioFrame(nowMs);
    ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
}

ModuleResult MicSpectrumModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;

    if (ev.type == KeyEventType::Press && ev.code == KeyCode::Tab) {
        scopeView_ = !scopeView_;
        ctx.showToastTone(scopeView_ ? "Scope view" : "Bars view", ToastTone::Info);
        ctx.requestDirty(Dirty::Content);
        return ModuleResult::Stay;
    }

    if (ev.isUp() || ev.isRight()) {
        if (gainIdx_ < 3) {
            ++gainIdx_;
            char msg[16];
            snprintf(msg, sizeof(msg), "Gain %s", kGainLabel[gainIdx_]);
            ctx.showToastTone(msg, ToastTone::Info);
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        }
        return ModuleResult::Stay;
    }

    if (ev.isDown() || ev.isLeft()) {
        if (gainIdx_ > 0) {
            --gainIdx_;
            char msg[16];
            snprintf(msg, sizeof(msg), "Gain %s", kGainLabel[gainIdx_]);
            ctx.showToastTone(msg, ToastTone::Info);
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        }
        return ModuleResult::Stay;
    }

    if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
        (ev.ch == 'm' || ev.ch == 'M')) {
        showPeaks_ = !showPeaks_;
        ctx.showToastTone(showPeaks_ ? "Peaks ON" : "Peaks OFF", ToastTone::Ok);
        ctx.requestDirty(Dirty::Content);
        return ModuleResult::Stay;
    }

    return ModuleResult::Stay;
}

void MicSpectrumModule::renderBars(const ui::Theme& t, ui::BandPainter& p) const {
    const int16_t y0 = ui::Layout::kContentY;
    ui::drawCard(p, t, {6, 20, 228, 16});

    // Top metadata strip
    ui::drawBadge(p, t, 80, y0 + 12, "M Peaks", showPeaks_ ? t.onAccent : t.textSecondary,
                  showPeaks_ ? t.accent : t.surfaceHi);
    ui::drawBadge(p, t, 128, static_cast<int16_t>(y0 + 12), kGainLabel[gainIdx_ & 3u],
                  t.accentBright, t.accentSoft);

    char dbBuf[16];
    snprintf(dbBuf, sizeof(dbBuf), "%d dB", static_cast<int>(rmsDb_));
    const uint16_t dbCol = rmsDb_ > -8.0f ? t.danger : (rmsDb_ > -18.0f ? t.warn : t.accentBright);
    p.drawTextMidRight(dbBuf, 232, static_cast<int16_t>(y0 + 12), dbCol, ui::FontRole::Mono);

    // 16 sleek rounded spectrum bars
    ui::drawCard(p, t, {6, 39, 228, 79});
    constexpr int16_t kBarW = 11;
    constexpr int16_t kGap = 3;
    constexpr int16_t kStartX = 10;
    const int16_t baseY = static_cast<int16_t>(y0 + 86);
    constexpr int16_t kMaxH = 60;

    // Subtle floor baseline
    p.drawHLine(kStartX - 2, static_cast<int16_t>(baseY + 1),
                static_cast<int16_t>(kBandCount * (kBarW + kGap) - kGap + 4), t.divider);

    for (uint8_t i = 0; i < kBandCount; ++i) {
        const int16_t x = static_cast<int16_t>(kStartX + i * (kBarW + kGap));
        int16_t h = static_cast<int16_t>(bands_[i] * static_cast<float>(kMaxH) + 0.5f);
        if (h < 2) h = 2;
        if (h > kMaxH) h = kMaxH;

        uint16_t col = t.accentBright;
        if (bands_[i] >= 0.92f) {
            col = t.danger;
        } else if (bands_[i] >= 0.78f) {
            col = t.warn;
        } else if (bands_[i] >= 0.50f) {
            col = t.ok;
        }

        const int16_t barY = static_cast<int16_t>(baseY - h + 1);
        if (h >= 5) {
            p.fillRoundRect(x, barY, kBarW, h, 2, col);
        } else {
            p.fillRect(x, barY, kBarW, h, col);
        }

        if (showPeaks_) {
            int16_t ph = static_cast<int16_t>(peaks_[i] * static_cast<float>(kMaxH) + 0.5f);
            if (ph > kMaxH) ph = kMaxH;
            if (ph >= 4) {
                const int16_t py = static_cast<int16_t>(baseY - ph);
                p.fillRect(x, py, kBarW, 2, t.textPrimary);
            }
        }
    }

    // Compact frequency axis labels
    const int16_t axisY = static_cast<int16_t>(y0 + 95);
    p.drawTextMidLeft("120", kStartX, axisY, t.textDim, ui::FontRole::Micro);
    p.drawTextMidCentered("600", static_cast<int16_t>(kStartX + 6 * (kBarW + kGap)), axisY,
                          t.textDim, ui::FontRole::Micro);
    p.drawTextMidCentered("2k", static_cast<int16_t>(kStartX + 11 * (kBarW + kGap)), axisY,
                          t.textDim, ui::FontRole::Micro);
    p.drawTextMidRight("6.5k", 232, axisY, t.textDim, ui::FontRole::Micro);
}

void MicSpectrumModule::renderScope(const ui::Theme& t, ui::BandPainter& p) const {
    const int16_t y0 = ui::Layout::kContentY;
    ui::drawCard(p, t, {6, 20, 228, 16});

    // Top metadata strip
    p.drawTextMidLeft("Scope", 10, static_cast<int16_t>(y0 + 12), t.textSecondary, ui::FontRole::Micro);
    ui::drawBadge(p, t, 88, static_cast<int16_t>(y0 + 12), kGainLabel[gainIdx_ & 3u],
                  t.accentBright, t.accentSoft);

    char stats[28];
    snprintf(stats, sizeof(stats), "RMS %d  PK %d", static_cast<int>(rmsDb_), static_cast<int>(peakDb_));
    p.drawTextMidRight(stats, 232, static_cast<int16_t>(y0 + 12), t.accentBright, ui::FontRole::Mono);

    // Tonal waveform canvas card
    const ui::Rect card{6, static_cast<int16_t>(y0 + 23), 228, 79};
    ui::drawCard(p, t, card);

    const int16_t midY = card.midY();
    // Subtle reference gridlines
    p.drawHLine(static_cast<int16_t>(card.x + 4), midY, static_cast<int16_t>(card.w - 8), t.divider);
    p.drawHLine(static_cast<int16_t>(card.x + 4), static_cast<int16_t>(midY - 20),
                static_cast<int16_t>(card.w - 8), t.surfaceAlt);
    p.drawHLine(static_cast<int16_t>(card.x + 4), static_cast<int16_t>(midY + 20),
                static_cast<int16_t>(card.w - 8), t.surfaceAlt);

    const int16_t plotX = static_cast<int16_t>(card.x + 6);
    const int16_t plotW = static_cast<int16_t>(card.w - 12);
    constexpr int16_t kAmp = 34;

    int16_t prevX = plotX;
    int16_t prevY = static_cast<int16_t>(midY - (static_cast<int32_t>(scope_[0]) * kAmp) / 32768);
    for (uint8_t i = 1; i < kScopeSamples; ++i) {
        const int16_t x = static_cast<int16_t>(plotX + (i * plotW) / (kScopeSamples - 1));
        int16_t dy = static_cast<int16_t>((static_cast<int32_t>(scope_[i]) * kAmp) / 32768);
        if (dy > kAmp) dy = kAmp;
        if (dy < -kAmp) dy = -kAmp;
        const int16_t y = static_cast<int16_t>(midY - dy);
        p.drawLine(prevX, prevY, x, y, t.accentBright);
        prevX = x;
        prevY = y;
    }
}

void MicSpectrumModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    if (!codecOk_) {
        ui::drawHardwareCard(p, t, hwSpecFor(HwKind::Audio), "NO MIC");
        return;
    }

    if (scopeView_) {
        renderScope(t, p);
    } else {
        renderBars(t, p);
    }
}

bool MicSpectrumModule::statusContext(const AppContext& ctx, char* out, size_t maxLen,
                                      uint16_t& outColor) const {
    if (!out || maxLen == 0) return false;
    const auto& t = ctx.getTheme(ctx.config);
    if (!codecOk_) {
        snprintf(out, maxLen, "NO MIC");
        outColor = t.warn;
        return true;
    }
    snprintf(out, maxLen, "%ddB", static_cast<int>(rmsDb_));
    outColor = rmsDb_ > -8.0f ? t.danger : (rmsDb_ > -18.0f ? t.warn : t.accentBright);
    return true;
}

const ui::KeyHint* MicSpectrumModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {
        {"Tab", "View"}, {"↑↓", "Gain"}, {"Esc", "Back"}
    };
    outCount = 3;
    return kHints;
}

} // namespace krax
