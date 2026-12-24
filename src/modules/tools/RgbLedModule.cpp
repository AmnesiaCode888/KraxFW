#include "RgbLedModule.hpp"
#include "hal/BoardPins.hpp"
#include "ui/Layout.hpp"
#include <Arduino.h>

namespace krax {

namespace {
struct ColorPreset {
    const char* name;
    uint8_t r;
    uint8_t g;
    uint8_t b;
    bool rainbow;
};

constexpr ColorPreset kPresets[] = {
    {"Off",     0,   0,   0,   false},
    {"Blue",    0,   45,  140, false},
    {"Cyan",    0,   110, 120, false},
    {"Green",   0,   120, 30,  false},
    {"Amber",   130, 70,  0,   false},
    {"Red",     140, 15,  15,  false},
    {"White",   90,  90,  95,  false},
    {"Rainbow", 255, 255, 255, true},
};

constexpr uint8_t kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

void hueToRgb(uint16_t h, uint8_t& r, uint8_t& g, uint8_t& b) {
    const uint8_t region = static_cast<uint8_t>(h / 60u);
    const uint8_t rem = static_cast<uint8_t>(((h % 60u) * 255u) / 60u);
    const uint8_t q = static_cast<uint8_t>(255u - rem);
    switch (region % 6u) {
        case 0: r = 255; g = rem; b = 0;   break;
        case 1: r = q;   g = 255; b = 0;   break;
        case 2: r = 0;   g = 255; b = rem; break;
        case 3: r = 0;   g = q;   b = 255; break;
        case 4: r = rem; g = 0;   b = 255; break;
        default:r = 255; g = 0;   b = q;   break;
    }
    r >>= 1;
    g >>= 1;
    b >>= 1;
}
} // namespace

void RgbLedModule::onEnter(AppContext& ctx) {
    sel_ = 1;
    hue_ = 0;
    lastAnimMs_ = millis();
    // On Cardputer-Adv, GPIO38 shares power rail with RGB LED -> boost backlight to 100% while active
    ctx.applyBrightness(100);
    applyPreset(sel_);
    ctx.requestDirty(Dirty::Content);
}

void RgbLedModule::onExit(AppContext& ctx) {
    neopixelWrite(BoardPins::kRgbLed, 0, 0, 0);
    ctx.applyBrightness(ctx.config.brightness);
}

void RgbLedModule::applyPreset(uint8_t idx) {
    if (idx >= kPresetCount) return;
    const auto& p = kPresets[idx];
    if (!p.rainbow) {
        neopixelWrite(BoardPins::kRgbLed, p.r, p.g, p.b);
    }
}

void RgbLedModule::onTick(AppContext& ctx, uint32_t nowMs) {
    (void)ctx;
    if (!kPresets[sel_].rainbow) return;
    if ((nowMs - lastAnimMs_) >= 35u) {
        lastAnimMs_ = nowMs;
        hue_ = static_cast<uint16_t>((hue_ + 3u) % 360u);
        uint8_t r = 0, g = 0, b = 0;
        hueToRgb(hue_, r, g, b);
        neopixelWrite(BoardPins::kRgbLed, r, g, b);
    }
}

ModuleResult RgbLedModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '8') {
        sel_ = static_cast<uint8_t>(ev.ch - '1');
        applyPreset(sel_);
        ctx.requestDirty(Dirty::Content);
        return ModuleResult::Stay;
    }

    if (ev.code == KeyCode::Left) {
        sel_ = static_cast<uint8_t>((sel_ + kPresetCount - 1u) % kPresetCount);
    } else if (ev.code == KeyCode::Right || ev.code == KeyCode::Tab) {
        sel_ = static_cast<uint8_t>((sel_ + 1u) % kPresetCount);
    } else if (ev.code == KeyCode::Up || ev.code == KeyCode::Down) {
        sel_ = static_cast<uint8_t>((sel_ + 4u) % kPresetCount);
    } else {
        return ModuleResult::Stay;
    }
    applyPreset(sel_);
    ctx.requestDirty(Dirty::Content);
    return ModuleResult::Stay;
}

void RgbLedModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    static constexpr int16_t kGridX = 7;
    static constexpr int16_t kGridY = ui::Layout::kContentY + 6;
    static constexpr int16_t kTileW = 53;
    static constexpr int16_t kTileH = 45;
    static constexpr int16_t kGap = 4;

    for (uint8_t i = 0; i < kPresetCount; ++i) {
        const int16_t col = static_cast<int16_t>(i % 4u);
        const int16_t row = static_cast<int16_t>(i / 4u);
        const ui::Rect r{
            static_cast<int16_t>(kGridX + col * (kTileW + kGap)),
            static_cast<int16_t>(kGridY + row * (kTileH + kGap)),
            kTileW,
            kTileH,
        };
        const bool sel = (i == sel_);
        const bool inv = sel && t.invertSelected;

        p.fillRoundRect(r, 6, inv ? t.accent : (sel ? t.surfaceHi : t.surface));

        const auto& pr = kPresets[i];
        const uint16_t sw = pr.rainbow ? t.accentBright : ui::rgb565(
            static_cast<uint8_t>(pr.r > 127 ? 255 : pr.r * 2),
            static_cast<uint8_t>(pr.g > 127 ? 255 : pr.g * 2),
            static_cast<uint8_t>(pr.b > 127 ? 255 : pr.b * 2));
        ui::drawColorSwatch(p, r.midX(), static_cast<int16_t>(r.y + 16), sel ? 6 : 5, sw);

        p.drawTextMidCentered(pr.name, r.midX(), static_cast<int16_t>(r.y + 34),
                              inv ? t.onAccent : (sel ? t.textPrimary : t.textSecondary),
                              ui::FontRole::Micro);
    }
}

const ui::KeyHint* RgbLedModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {{"1-8", "Color"}, {"Tab", "Next"}, {"Esc", "Off"}};
    outCount = 3;
    return kHints;
}

} // namespace krax
