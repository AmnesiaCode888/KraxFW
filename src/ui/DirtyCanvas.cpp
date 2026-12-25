#include "DirtyCanvas.hpp"

namespace krax::ui {

alignas(4) uint16_t DirtyCanvas::s_stripBuf[DisplayMetrics::kWidth * DisplayMetrics::kStripHeight]{};

namespace {

inline uint16_t bswap16(uint16_t v) {
    return static_cast<uint16_t>((v >> 8) | (v << 8));
}

// Fast division-free 4-bit alpha blend for RGB565 against LovyanGFX byte-swapped strip memory
inline uint16_t blendSwapped565(uint16_t dstSwapped, uint16_t fg565, uint8_t alpha4) {
    if (alpha4 == 0) return dstSwapped;
    if (alpha4 >= 15) return bswap16(fg565);

    const uint16_t bg = bswap16(dstSwapped);
    const uint32_t a = static_cast<uint32_t>(alpha4) + (alpha4 >= 8u ? 1u : 0u);
    const uint32_t inv = 16u - a;

    const uint32_t fr = (fg565 >> 11) & 0x1Fu;
    const uint32_t fg = (fg565 >> 5) & 0x3Fu;
    const uint32_t fb = fg565 & 0x1Fu;

    const uint32_t br = (bg >> 11) & 0x1Fu;
    const uint32_t bgc = (bg >> 5) & 0x3Fu;
    const uint32_t bb = bg & 0x1Fu;

    const uint32_t r = (fr * a + br * inv + 8u) >> 4;
    const uint32_t g = (fg * a + bgc * inv + 8u) >> 4;
    const uint32_t b = (fb * a + bb * inv + 8u) >> 4;

    return bswap16(static_cast<uint16_t>((r << 11) | (g << 5) | b));
}

} // namespace

const SmoothFont& BandPainter::fontForRole(FontRole role) {
    switch (role) {
        case FontRole::Micro:   return kFontMicro;
        case FontRole::Title:   return kFontTitle;
        case FontRole::Heading: return kFontHeading;
        case FontRole::Mono:    return kFontMono;
        case FontRole::Hero:    return kFontHero;
        case FontRole::Body:
        default:                return kFontBody;
    }
}

void BandPainter::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    if (w <= 0 || h <= 0 || !intersects(y, h)) return;
    sp_.fillRect(x, y - bandY_, w, h, color);
}

void BandPainter::drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
    if (w <= 0 || h <= 0 || !intersects(y, h)) return;
    sp_.drawRect(x, y - bandY_, w, h, color);
}

void BandPainter::fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t rad, uint16_t color) {
    if (w <= 0 || h <= 0 || !intersects(y, h)) return;
    sp_.fillRoundRect(x, y - bandY_, w, h, rad, color);
}

void BandPainter::drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t rad, uint16_t color) {
    if (w <= 0 || h <= 0 || !intersects(y, h)) return;
    sp_.drawRoundRect(x, y - bandY_, w, h, rad, color);
}

void BandPainter::drawHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
    if (w <= 0 || !intersects(y, 1)) return;
    sp_.drawFastHLine(x, y - bandY_, w, color);
}

void BandPainter::drawVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
    if (h <= 0 || !intersects(y, h)) return;
    sp_.drawFastVLine(x, y - bandY_, h, color);
}

void BandPainter::drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color) {
    const int16_t minY = y0 < y1 ? y0 : y1;
    const int16_t maxY = y0 > y1 ? y0 : y1;
    if (!intersects(minY, static_cast<int16_t>(maxY - minY + 1))) return;
    sp_.drawLine(x0, y0 - bandY_, x1, y1 - bandY_, color);
}

void BandPainter::drawPixel(int16_t x, int16_t y, uint16_t color) {
    if (!intersects(y, 1)) return;
    sp_.drawPixel(x, y - bandY_, color);
}

void BandPainter::drawCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    if (r <= 0 || !intersects(static_cast<int16_t>(cy - r), static_cast<int16_t>(r * 2 + 1))) return;
    sp_.drawCircle(cx, cy - bandY_, r, color);
}

void BandPainter::fillCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    if (r <= 0 || !intersects(static_cast<int16_t>(cy - r), static_cast<int16_t>(r * 2 + 1))) return;
    sp_.fillCircle(cx, cy - bandY_, r, color);
}

void BandPainter::drawArc(int16_t cx, int16_t cy, int16_t r0, int16_t r1, float a0, float a1, uint16_t color) {
    const int16_t maxR = r0 > r1 ? r0 : r1;
    if (maxR <= 0 || !intersects(static_cast<int16_t>(cy - maxR), static_cast<int16_t>(maxR * 2 + 1))) return;
    sp_.fillArc(cx, cy - bandY_, r0, r1, a0, a1, color);
}

void BandPainter::fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color) {
    int16_t minY = y0 < y1 ? y0 : y1;
    if (y2 < minY) minY = y2;
    int16_t maxY = y0 > y1 ? y0 : y1;
    if (y2 > maxY) maxY = y2;
    if (!intersects(minY, static_cast<int16_t>(maxY - minY + 1))) return;
    sp_.fillTriangle(x0, y0 - bandY_, x1, y1 - bandY_, x2, y2 - bandY_, color);
}

int16_t BandPainter::fontLineHeight(FontRole role) const {
    return fontForRole(role).lineHeight;
}

int16_t BandPainter::textWidth(const char* text, FontRole role) const {
    if (!text || !text[0]) return 0;
    const SmoothFont& font = fontForRole(role);
    int32_t w = 0;
    const char* ptr = text;
    while (*ptr) {
        const uint16_t cp = nextUtf8Codepoint(ptr);
        const SmoothGlyph* g = findSmoothGlyph(font, cp);
        if (!g) g = findSmoothGlyph(font, '?');
        if (g) w += g->xAdvance;
    }
    return static_cast<int16_t>(w);
}

void BandPainter::drawGlyphAt(const SmoothGlyph& g, const SmoothFont& font,
                              int16_t penX, int16_t baselineY, uint16_t color) {
    if (!rawBuf_ || g.width == 0 || g.height == 0) return;

    const int16_t gx = static_cast<int16_t>(penX + g.xOffset);
    const int16_t gy = static_cast<int16_t>(baselineY + g.yOffset);
    if (!intersects(gy, g.height)) return;
    if (gx >= Layout::kW || gx + g.width <= 0) return;

    const uint8_t* bmp = font.bitmap + g.bitmapOffset;
    const uint16_t gw = g.width;
    const uint16_t gh = g.height;

    const int16_t yStart = gy < bandY_ ? static_cast<int16_t>(bandY_ - gy) : 0;
    const int16_t yEnd = (gy + gh) > (bandY_ + bandH_)
        ? static_cast<int16_t>(bandY_ + bandH_ - gy)
        : static_cast<int16_t>(gh);

    for (int16_t row = yStart; row < yEnd; ++row) {
        const int16_t dstY = static_cast<int16_t>(gy + row - bandY_);
        uint16_t* dstRow = rawBuf_ + static_cast<size_t>(dstY) * Layout::kW;
        const uint32_t rowPixBase = static_cast<uint32_t>(row) * gw;

        const int16_t xStart = gx < 0 ? static_cast<int16_t>(-gx) : 0;
        const int16_t xEnd = (gx + gw) > Layout::kW ? static_cast<int16_t>(Layout::kW - gx) : static_cast<int16_t>(gw);

        for (int16_t col = xStart; col < xEnd; ++col) {
            const uint32_t pixIdx = rowPixBase + static_cast<uint32_t>(col);
            const uint8_t packed = bmp[pixIdx >> 1];
            const uint8_t a4 = (pixIdx & 1u) ? (packed & 0x0Fu) : (packed >> 4);
            if (a4 == 0) continue;
            const int16_t dstX = static_cast<int16_t>(gx + col);
            dstRow[dstX] = blendSwapped565(dstRow[dstX], color, a4);
        }
    }
}

void BandPainter::drawSpanBaseline(const char* text, int16_t x, int16_t baselineY, uint16_t color, FontRole role) {
    if (!text || !text[0]) return;
    const SmoothFont& font = fontForRole(role);
    const int16_t topY = static_cast<int16_t>(baselineY - font.ascent);
    if (!intersects(topY, static_cast<int16_t>(font.lineHeight + 2))) return;

    int16_t penX = x;
    const char* ptr = text;
    while (*ptr) {
        const uint16_t cp = nextUtf8Codepoint(ptr);
        const SmoothGlyph* g = findSmoothGlyph(font, cp);
        if (!g) g = findSmoothGlyph(font, '?');
        if (!g) continue;
        drawGlyphAt(*g, font, penX, baselineY, color);
        penX = static_cast<int16_t>(penX + g->xAdvance);
        if (penX >= Layout::kW) break;
    }
}

void BandPainter::drawText(const char* text, int16_t x, int16_t y, uint16_t color, FontRole role) {
    if (!text || !text[0]) return;
    const SmoothFont& font = fontForRole(role);
    drawSpanBaseline(text, x, static_cast<int16_t>(y + font.ascent), color, role);
}

void BandPainter::drawTextRight(const char* text, int16_t rightX, int16_t y, uint16_t color, FontRole role) {
    if (!text || !text[0]) return;
    const int16_t tw = textWidth(text, role);
    drawText(text, static_cast<int16_t>(rightX - tw), y, color, role);
}

void BandPainter::drawTextCentered(const char* text, int16_t centerX, int16_t y, uint16_t color, FontRole role) {
    if (!text || !text[0]) return;
    const int16_t tw = textWidth(text, role);
    drawText(text, static_cast<int16_t>(centerX - tw / 2), y, color, role);
}

void BandPainter::drawTextMidLeft(const char* text, int16_t x, int16_t cy, uint16_t color, FontRole role) {
    if (!text || !text[0]) return;
    const SmoothFont& font = fontForRole(role);
    const int16_t baselineY = static_cast<int16_t>(cy + (font.capHeight + 1) / 2);
    drawSpanBaseline(text, x, baselineY, color, role);
}

void BandPainter::drawTextMidRight(const char* text, int16_t rightX, int16_t cy, uint16_t color, FontRole role) {
    if (!text || !text[0]) return;
    const int16_t tw = textWidth(text, role);
    drawTextMidLeft(text, static_cast<int16_t>(rightX - tw), cy, color, role);
}

void BandPainter::drawTextMidCentered(const char* text, int16_t centerX, int16_t cy, uint16_t color, FontRole role) {
    if (!text || !text[0]) return;
    const int16_t tw = textWidth(text, role);
    drawTextMidLeft(text, static_cast<int16_t>(centerX - tw / 2), cy, color, role);
}

void BandPainter::drawTextEllipsized(const char* text, int16_t x, int16_t cy, int16_t maxW,
                                       uint16_t color, FontRole role) {
    if (!text || !text[0] || maxW <= 0) return;
    const SmoothFont& font = fontForRole(role);
    const int16_t baselineY = static_cast<int16_t>(cy + (font.capHeight + 1) / 2);
    const int16_t topY = static_cast<int16_t>(baselineY - font.ascent);
    if (!intersects(topY, static_cast<int16_t>(font.lineHeight + 2))) return;

    const int16_t fullW = textWidth(text, role);
    if (fullW <= maxW) {
        drawSpanBaseline(text, x, baselineY, color, role);
        return;
    }

    const SmoothGlyph* ell = findSmoothGlyph(font, 0x2026); // …
    const int16_t ellW = ell ? ell->xAdvance : 6;
    const int16_t limitW = static_cast<int16_t>(maxW - ellW);

    int16_t penX = x;
    int16_t usedW = 0;
    const char* ptr = text;
    while (*ptr) {
        const uint16_t cp = nextUtf8Codepoint(ptr);
        const SmoothGlyph* g = findSmoothGlyph(font, cp);
        if (!g) g = findSmoothGlyph(font, '?');
        if (!g) continue;
        if (usedW + g->xAdvance > limitW) break;
        drawGlyphAt(*g, font, penX, baselineY, color);
        penX = static_cast<int16_t>(penX + g->xAdvance);
        usedW = static_cast<int16_t>(usedW + g->xAdvance);
    }
    if (ell && maxW >= ellW) {
        drawGlyphAt(*ell, font, penX, baselineY, color);
    }
}

void DirtyCanvas::begin(Display& display) {
    display_ = &display;
    strip_.setColorDepth(lgfx::color_depth_t::rgb565_2Byte);
    strip_.setBuffer(s_stripBuf, DisplayMetrics::kWidth, DisplayMetrics::kStripHeight, 16);
    strip_.setRotation(0);
    strip_.setTextWrap(false);
}

void DirtyCanvas::renderRegion(const Rect& region, uint16_t bgColor, DrawFn drawFn, void* ctx) {
    if (!display_ || !drawFn || region.w <= 0 || region.h <= 0) return;

    int16_t x0 = region.x < 0 ? 0 : region.x;
    int16_t x1 = region.right() > Layout::kW ? Layout::kW : region.right();
    int16_t y0 = region.y < 0 ? 0 : region.y;
    int16_t y1 = region.bottom() > Layout::kH ? Layout::kH : region.bottom();
    if (x0 >= x1 || y0 >= y1) return;

    auto& lcd = display_->gfx();
    lcd.startWrite();
    lcd.setClipRect(x0, y0, x1 - x0, y1 - y0);

    for (int16_t bandY = y0; bandY < y1; bandY = static_cast<int16_t>(bandY + DisplayMetrics::kStripHeight)) {
        const int16_t remain = static_cast<int16_t>(y1 - bandY);
        const int16_t bandH = remain < DisplayMetrics::kStripHeight ? remain : DisplayMetrics::kStripHeight;
        // Clear only the visible bandH rows (saves up to 2,880 B on short bottom strips).
        if (bgColor == 0) {
            memset(s_stripBuf, 0, static_cast<size_t>(DisplayMetrics::kWidth) * bandH * sizeof(uint16_t));
        } else {
            strip_.fillRect(x0, 0, x1 - x0, bandH, bgColor);
        }
        BandPainter painter(strip_, s_stripBuf, bandY, bandH);
        drawFn(painter, ctx);
        strip_.pushSprite(&lcd, 0, bandY);
        // pushSprite may still be reading s_stripBuf while startWrite is open.
        // Wait on the destination before the next fill reuses this strip.
        lcd.waitDMA();
    }

    lcd.clearClipRect();
    lcd.endWrite();
}

} // namespace krax::ui
