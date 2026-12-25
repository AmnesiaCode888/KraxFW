#pragma once

#include <cstddef>
#include <cstdint>

namespace krax::ui {

// Packed 4-bit grayscale anti-aliased glyph stored in Flash (zero heap allocation).
struct SmoothGlyph {
    uint16_t codepoint;
    uint8_t width;
    uint8_t height;
    uint8_t xAdvance;
    int8_t xOffset;
    int8_t yOffset;
    uint8_t reserved;
    uint32_t bitmapOffset;
};

struct SmoothFont {
    uint8_t lineHeight;
    uint8_t ascent;
    uint8_t capHeight;
    uint16_t glyphCount;
    const SmoothGlyph* glyphs;
    const uint8_t* bitmap;
};

extern const SmoothFont kFontMicro;
extern const SmoothFont kFontBody;
extern const SmoothFont kFontTitle;
extern const SmoothFont kFontHeading;
extern const SmoothFont kFontMono;
extern const SmoothFont kFontHero;

const SmoothGlyph* findSmoothGlyph(const SmoothFont& font, uint16_t codepoint);

// Decodes one UTF-8 codepoint from *ptr, advancing *ptr past it.
uint16_t nextUtf8Codepoint(const char*& ptr);

} // namespace krax::ui
