#pragma once

#include "BoardConfig.hpp"
#include "Layout.hpp"
#include "SmoothFonts.hpp"
#include "hal/Display.hpp"
#include <LovyanGFX.hpp>
#include <cstdint>
#include <type_traits>

namespace krax::ui {

enum class FontRole : uint8_t {
    Micro   = 0, // NotoSans 9px AA (labels, hints, badges)
    Body    = 1, // NotoSans 11px AA (menu rows, card copy)
    Title   = 2, // NotoSans-Bold 11px AA (status bar, tiles, focused rows)
    Mono    = 3, // CascadiaMono 9px AA (dBm, MAC, hex, mV)
    Hero    = 4, // Rubik-Bold 22px AA (battery %, RSSI, key glyph)
    Heading = 5, // Rubik-Bold 15px AA (section titles, deck headers)
};

// Coordinate-translating painter scoped to one horizontal strip [bandY, bandY + bandH).
// Renders 4-bit anti-aliased SmoothFonts directly into s_stripBuf (zero SPI readback, zero heap).
class BandPainter {
public:
    BandPainter(lgfx::LGFX_Sprite& sp, uint16_t* rawBuf, int16_t bandY, int16_t bandH)
        : sp_(sp), rawBuf_(rawBuf), bandY_(bandY), bandH_(bandH) {}

    bool intersects(int16_t y, int16_t h) const {
        return (y + h) > bandY_ && y < (bandY_ + bandH_);
    }

    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
    void fillRect(const Rect& r, uint16_t color) { fillRect(r.x, r.y, r.w, r.h, color); }

    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
    void drawRect(const Rect& r, uint16_t color) { drawRect(r.x, r.y, r.w, r.h, color); }

    void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t rad, uint16_t color);
    void fillRoundRect(const Rect& r, int16_t rad, uint16_t color) {
        fillRoundRect(r.x, r.y, r.w, r.h, rad, color);
    }

    void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t rad, uint16_t color);
    void drawRoundRect(const Rect& r, int16_t rad, uint16_t color) {
        drawRoundRect(r.x, r.y, r.w, r.h, rad, color);
    }

    void drawHLine(int16_t x, int16_t y, int16_t w, uint16_t color);
    void drawVLine(int16_t x, int16_t y, int16_t h, uint16_t color);
    void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color);
    void drawPixel(int16_t x, int16_t y, uint16_t color);

    void drawCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color);
    void fillCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color);
    void drawArc(int16_t cx, int16_t cy, int16_t r0, int16_t r1, float a0, float a1, uint16_t color);
    void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color);

    // Top-left aligned (y is top of ascent box)
    void drawText(const char* text, int16_t x, int16_t y, uint16_t color, FontRole role = FontRole::Body);
    void drawTextRight(const char* text, int16_t rightX, int16_t y, uint16_t color, FontRole role = FontRole::Body);
    void drawTextCentered(const char* text, int16_t centerX, int16_t y, uint16_t color, FontRole role = FontRole::Body);

    // Optically centered vertically on cap-height at cy
    void drawTextMidLeft(const char* text, int16_t x, int16_t cy, uint16_t color, FontRole role = FontRole::Body);
    void drawTextMidRight(const char* text, int16_t rightX, int16_t cy, uint16_t color, FontRole role = FontRole::Body);
    void drawTextMidCentered(const char* text, int16_t centerX, int16_t cy, uint16_t color, FontRole role = FontRole::Body);

    // Truncates with "..." (U+2026) when text exceeds maxW pixels
    void drawTextEllipsized(const char* text, int16_t x, int16_t cy, int16_t maxW,
                            uint16_t color, FontRole role = FontRole::Body);

    int16_t textWidth(const char* text, FontRole role = FontRole::Body) const;
    int16_t fontLineHeight(FontRole role = FontRole::Body) const;

private:
    static const SmoothFont& fontForRole(FontRole role);
    void drawGlyphAt(const SmoothGlyph& g, const SmoothFont& font,
                     int16_t penX, int16_t baselineY, uint16_t color);
    void drawSpanBaseline(const char* text, int16_t x, int16_t baselineY, uint16_t color, FontRole role);

    lgfx::LGFX_Sprite& sp_;
    uint16_t* rawBuf_;
    int16_t bandY_;
    int16_t bandH_;
};

// Zero-heap strip renderer backed by a single static 240x16 RGB565 buffer (7.68 KB SRAM).
class DirtyCanvas {
public:
    using DrawFn = void (*)(BandPainter& p, void* ctx);

    void begin(Display& display);
    void renderRegion(const Rect& region, uint16_t bgColor, DrawFn drawFn, void* ctx);

    template <typename Callable>
    void render(const Rect& region, uint16_t bgColor, Callable&& fn) {
        auto thunk = [](BandPainter& p, void* ctx) {
            (*static_cast<std::remove_reference_t<Callable>*>(ctx))(p);
        };
        renderRegion(region, bgColor, thunk, &fn);
    }

    template <typename Callable>
    void renderBands(int16_t y0, int16_t y1, uint16_t bgColor, Callable&& fn) {
        render(Rect{0, y0, Layout::kW, static_cast<int16_t>(y1 - y0)}, bgColor, fn);
    }

private:
    Display* display_ = nullptr;
    lgfx::LGFX_Sprite strip_;
    static uint16_t s_stripBuf[DisplayMetrics::kWidth * DisplayMetrics::kStripHeight];
};

} // namespace krax::ui
