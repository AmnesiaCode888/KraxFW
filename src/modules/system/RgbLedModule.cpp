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
    pulse_.start(millis());
    const auto& p = kPresets[idx];
    if (!p.rainbow) {
        neopixelWrite(BoardPins::kRgbLed, p.r, p.g, p.b);
    }
}

void RgbLedModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (pulse_.advance(nowMs)) ctx.requestDirty(Dirty::Content);
    if (!kPresets[sel_].rainbow) return;
    if ((nowMs - lastAnimMs_) >= 35u) {
        lastAnimMs_ = nowMs;
        hue_ = static_cast<uint16_t>((hue_ + 3u) % 360u);
        uint8_t r = 0, g = 0, b = 0;
        hueToRgb(hue_, r, g, b);
        neopixelWrite(BoardPins::kRgbLed, r, g, b);
        if ((hue_ % 18u) == 0u) ctx.requestDirty(Dirty::Content);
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

    if (ev.isLeft()) {
        sel_ = static_cast<uint8_t>((sel_ + kPresetCount - 1u) % kPresetCount);
    } else if (ev.isRight() || ev.code == KeyCode::Tab) {
        sel_ = static_cast<uint8_t>((sel_ + 1u) % kPresetCount);
    } else if (ev.isUp() || ev.isDown()) {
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
    static constexpr int16_t kGridX = 6;
    static constexpr int16_t kGridY = ui::Layout::kContentY + 6;
    static constexpr int16_t kTileW = 54;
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
        if (!p.intersects(r.y, r.h)) continue;
        p.fillRoundRect(r, 6, sel ? t.accent : t.surface);

        const char numStr[2] = {static_cast<char>('1' + i), 0};
        p.drawTextMidLeft(numStr, static_cast<int16_t>(r.x + 5), static_cast<int16_t>(r.y + 8),
                          sel ? t.onAccent : t.textDim, ui::FontRole::Micro);

        if (sel && pulse_.frame < 4) {
            const int radius = 9 + pulse_.frame;
            p.drawCircle(r.midX(), r.y + 18, radius, t.onAccent);
        }
        const auto& pr = kPresets[i];
        if (pr.rainbow) {
            uint8_t rr = 0, rg = 0, rb = 0;
            hueToRgb(hue_, rr, rg, rb);
            const uint16_t liveCol = ui::rgb565(
                static_cast<uint8_t>(rr > 127 ? 255 : rr * 2),
                static_cast<uint8_t>(rg > 127 ? 255 : rg * 2),
                static_cast<uint8_t>(rb > 127 ? 255 : rb * 2));
            if (sel) {
                p.fillCircle(r.midX(), static_cast<int16_t>(r.y + 18), 7, t.onAccent);
                p.fillCircle(r.midX(), static_cast<int16_t>(r.y + 18), 5, liveCol);
            } else {
                p.fillCircle(static_cast<int16_t>(r.midX() - 6), static_cast<int16_t>(r.y + 18), 3, ui::rgb565(0xEF, 0x44, 0x44));
                p.fillCircle(r.midX(), static_cast<int16_t>(r.y + 18), 3, ui::rgb565(0x22, 0xC5, 0x5E));
                p.fillCircle(static_cast<int16_t>(r.midX() + 6), static_cast<int16_t>(r.y + 18), 3, ui::rgb565(0x3B, 0x82, 0xF6));
            }
        } else {
            const uint16_t sw = ui::rgb565(
                static_cast<uint8_t>(pr.r > 127 ? 255 : pr.r * 2),
                static_cast<uint8_t>(pr.g > 127 ? 255 : pr.g * 2),
                static_cast<uint8_t>(pr.b > 127 ? 255 : pr.b * 2));
            if (sel) p.fillCircle(r.midX(), static_cast<int16_t>(r.y + 18), 7, t.onAccent);
            else if (i == 0) p.drawCircle(r.midX(), static_cast<int16_t>(r.y + 18), 6, t.textDim);
            ui::drawColorSwatch(p, r.midX(), static_cast<int16_t>(r.y + 18), 5, sw);
        }

        p.drawTextMidCentered(pr.name, r.midX(), static_cast<int16_t>(r.y + 35),
                              sel ? t.onAccent : t.textPrimary,
                              ui::FontRole::Micro);
    }
}

const ui::KeyHint* RgbLedModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {{"1-8", "Color"}, {"Tab", "Next"}, {"Esc", "Off"}};
    outCount = 3;
    return kHints;
}

} // namespace krax
