#pragma once

#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Live ES8311 microphone spectrum analyzer & oscilloscope.
// Fits comfortably inside ModuleRegistry's 4 KB placement-new arena (zero heap).
class MicSpectrumModule final : public IModule {
public:
    static constexpr uint8_t kBandCount = 16;
    static constexpr uint8_t kBatchSamples = 128;
    static constexpr uint8_t kWindowSamples = 64;
    static constexpr uint8_t kScopeSamples = 64;

    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return "Mic Spectrum"; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    bool initMicCodec(I2cBus& bus);
    void shutdownMicCodec(I2cBus& bus);
    bool startI2sRx();
    void stopI2sRx();
    void processAudioFrame(uint32_t nowMs);
    void renderBars(const ui::Theme& t, ui::BandPainter& p) const;
    void renderScope(const ui::Theme& t, ui::BandPainter& p) const;

    int16_t samples_[kBatchSamples]{};
    int16_t scope_[kScopeSamples]{};
    float bands_[kBandCount]{};
    float peaks_[kBandCount]{};
    uint8_t peakHold_[kBandCount]{};

    uint32_t lastTickMs_ = 0;
    uint32_t peakDbHoldUntilMs_ = 0;
    float rmsDb_ = -60.0f;
    float peakDb_ = -60.0f;

    uint8_t gainIdx_ = 1; // 0:x1, 1:x2, 2:x4, 3:x8
    bool scopeView_ = false;
    bool showPeaks_ = true;
    bool codecOk_ = false;
    bool i2sInstalled_ = false;
};

static_assert(sizeof(MicSpectrumModule) <= 4096, "MicSpectrumModule exceeds 4 KB arena");
static_assert(alignof(MicSpectrumModule) <= 8, "MicSpectrumModule alignment exceeds 8 bytes");

} // namespace krax
