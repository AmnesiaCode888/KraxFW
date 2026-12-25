#!/usr/bin/env python3
"""
Generate compact 4-bit grayscale anti-aliased PROGMEM fonts for KraxFW (LovyanGFX strip renderer).
Uses open-source DejaVu Sans / DejaVu Sans Mono fonts (zero heap at runtime, ~45 KB Flash total).

Usage:
    python tools/gen_fonts.py
"""
from __future__ import annotations

import os
from dataclasses import dataclass
from typing import List, Sequence, Tuple
from PIL import Image, ImageDraw, ImageFont

OUT_HPP = os.path.join("src", "ui", "SmoothFonts.hpp")
OUT_CPP = os.path.join("src", "ui", "SmoothFonts.cpp")

FONT_DIR = r"C:\Windows\Fonts"

# Standard ASCII printable + minimal UI punctuation (ellipsis, middle dot, en-dash, degree, mult, bullet, arrows)
BASE_CPS: List[int] = list(range(0x20, 0x7F)) + [
    0x00B0,  # °
    0x00B7,  # ·
    0x00D7,  # ×
    0x2013,  # –
    0x2022,  # •
    0x2026,  # …
    0x2190,  # ←
    0x2191,  # ↑
    0x2192,  # →
    0x2193,  # ↓
]

# Compact Hero set (big % / numeric / single-key readouts — saves ~15 KB Flash)
HERO_CPS: List[int] = sorted(
    set(
        [ord(c) for c in " 0123456789%.-+:/_<>!?'\"#()[]"]
        + list(range(ord("A"), ord("Z") + 1))
        + list(range(ord("a"), ord("z") + 1))
        + [0x00B0, 0x2190, 0x2191, 0x2192, 0x2193]
    )
)


@dataclass
class GlyphSpec:
    cp: int
    width: int
    height: int
    x_advance: int
    x_offset: int
    y_offset: int
    offset: int
    packed: bytes


@dataclass
class FontSpec:
    symbol: str
    ttf_file: str
    px_size: int
    codepoints: Sequence[int]
    gamma: float = 0.85  # Slight boost keeps thin 9-11px strokes crisp on ST7789V2 IPS


# Network names and UI labels use full ASCII + UI symbols + Cyrillic.
NAME_CPS = sorted(BASE_CPS + [0x401, 0x451] + list(range(0x410, 0x450)))
SPECS: List[FontSpec] = [
    FontSpec("kFontMicro",   "NotoSans-Regular.ttf", 9,  NAME_CPS, gamma=0.80),
    FontSpec("kFontBody",    "NotoSans-Regular.ttf", 11, NAME_CPS, gamma=0.82),
    FontSpec("kFontTitle",   "NotoSans-Bold.ttf",    11, NAME_CPS, gamma=0.86),
    FontSpec("kFontHeading", "Rubik-Bold.ttf",       15, HERO_CPS, gamma=0.90),
    FontSpec("kFontMono",    "CascadiaMono.ttf",     9,  BASE_CPS, gamma=0.78),
    FontSpec("kFontHero",    "Rubik-Bold.ttf",       22, HERO_CPS, gamma=0.94),
]


def pack_4bit(alpha_bytes: List[int]) -> bytes:
    out = bytearray()
    for i in range(0, len(alpha_bytes), 2):
        hi = alpha_bytes[i] & 0x0F
        lo = alpha_bytes[i + 1] & 0x0F if i + 1 < len(alpha_bytes) else 0
        out.append((hi << 4) | lo)
    return bytes(out)


def arrow_pixels(cp: int) -> bytes:
    # Some bundled fonts map all four arrows to the same missing-glyph box.
    rows = (0b0001000, 0b0011100, 0b0110110, 0b1100011, 0, 0, 0)
    ink = {(x, y) for y, row in enumerate(rows) for x in range(7) if row & (64 >> x)}
    ink.update((3, y) for y in range(7))
    for _ in range((cp - 0x2191) % 4):
        ink = {(6 - y, x) for x, y in ink}
    return pack_4bit([15 if (x, y) in ink else 0 for y in range(7) for x in range(7)])


def build_font(spec: FontSpec) -> Tuple[int, int, int, List[GlyphSpec], bytes]:
    font_path = os.path.join(FONT_DIR, spec.ttf_file)
    if not os.path.isfile(font_path):
        raise FileNotFoundError(f"Font not found: {font_path}")

    font = ImageFont.truetype(font_path, spec.px_size, layout_engine=ImageFont.Layout.BASIC)
    ascent, descent = font.getmetrics()
    # Compact optical line height
    line_h = ascent + descent

    # Compute tight optical cap-height from 'H' for consistent middle-alignment
    h_bbox = font.getbbox("H", anchor="ls")
    cap_height = max(1, -h_bbox[1]) if h_bbox else max(1, ascent)

    glyphs: List[GlyphSpec] = []
    blob = bytearray()

    for cp in sorted(set(spec.codepoints)):
        if 0x2190 <= cp <= 0x2193:
            packed = arrow_pixels(cp)
            glyphs.append(GlyphSpec(cp, 7, 7, 8, 0, -4 - cap_height // 2, len(blob), packed))
            blob.extend(packed)
            continue
        ch = chr(cp)
        adv_f = font.getlength(ch)
        x_adv = max(1, int(round(adv_f)))

        # Render onto generously padded grayscale canvas using baseline anchor ("ls")
        pad = 6
        cw = max(spec.px_size * 3, x_adv + pad * 2 + 8)
        ch_px = max(spec.px_size * 3, ascent + descent + pad * 2 + 8)
        origin_x = pad + 4
        origin_y = pad + ascent + 4

        img = Image.new("L", (cw, ch_px), 0)
        d = ImageDraw.Draw(img)
        d.text((origin_x, origin_y), ch, font=font, fill=255, anchor="ls")

        bbox = img.getbbox()
        if bbox is None:
            glyphs.append(
                GlyphSpec(
                    cp=cp,
                    width=0,
                    height=0,
                    x_advance=x_adv,
                    x_offset=0,
                    y_offset=0,
                    offset=len(blob),
                    packed=b"",
                )
            )
            continue

        x0, y0, x1, y1 = bbox
        crop = img.crop(bbox)
        w, h = crop.size
        raw = list(crop.getdata())
        q4: List[int] = []
        for a in raw:
            if a <= 4:
                q4.append(0)
            else:
                v = (a / 255.0) ** spec.gamma
                lvl = int(round(v * 15.0))
                if lvl > 15:
                    lvl = 15
                q4.append(lvl)

        packed = pack_4bit(q4)
        offset = len(blob)
        blob.extend(packed)

        glyphs.append(
            GlyphSpec(
                cp=cp,
                width=w,
                height=h,
                x_advance=x_adv,
                x_offset=x0 - origin_x,
                y_offset=y0 - origin_y,
                offset=offset,
                packed=packed,
            )
        )

    return line_h, ascent, cap_height, glyphs, bytes(blob)


def format_bytes(data: bytes, indent: str = "    ", per_line: int = 16) -> str:
    lines: List[str] = []
    for i in range(0, len(data), per_line):
        chunk = data[i : i + per_line]
        lines.append(indent + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
    return "\n".join(lines)


def main() -> None:
    results = []
    total_flash = 0
    for spec in SPECS:
        line_h, ascent, cap_h, glyphs, blob = build_font(spec)
        struct_bytes = len(glyphs) * 12 + len(blob)
        total_flash += struct_bytes
        print(
            f"{spec.symbol:11s} ({spec.ttf_file} {spec.px_size}px): "
            f"{len(glyphs):3d} glyphs, lineH={line_h}, asc={ascent}, cap={cap_h}, "
            f"bitmap={len(blob):5d}B, total~={struct_bytes:5d}B"
        )
        results.append((spec, line_h, ascent, cap_h, glyphs, blob))

    print(f"TOTAL estimated Flash: {total_flash} B ({total_flash / 1024:.1f} KB)")

    hpp = """#pragma once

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
"""

    cpp_parts: List[str] = [
        '#include "SmoothFonts.hpp"',
        "",
        "namespace krax::ui {",
        "",
        "namespace {",
        "",
    ]

    for spec, line_h, ascent, cap_h, glyphs, blob in results:
        tag = spec.symbol[1:]  # e.g. FontMicro
        cpp_parts.append(f"const uint8_t k{tag}Bitmap[] = {{")
        cpp_parts.append(format_bytes(blob))
        cpp_parts.append("};")
        cpp_parts.append("")
        cpp_parts.append(f"const SmoothGlyph k{tag}Glyphs[] = {{")
        for g in glyphs:
            cpp_parts.append(
                f"    {{0x{g.cp:04X}, {g.width}, {g.height}, {g.x_advance}, "
                f"{g.x_offset}, {g.y_offset}, 0, {g.offset}u}},"
            )
        cpp_parts.append("};")
        cpp_parts.append("")

    cpp_parts.append("} // namespace")
    cpp_parts.append("")

    for spec, line_h, ascent, cap_h, glyphs, blob in results:
        tag = spec.symbol[1:]
        cpp_parts.append(
            f"const SmoothFont {spec.symbol} = {{"
            f"{line_h}, {ascent}, {cap_h}, "
            f"static_cast<uint16_t>(sizeof(k{tag}Glyphs) / sizeof(k{tag}Glyphs[0])), "
            f"k{tag}Glyphs, k{tag}Bitmap}};"
        )

    cpp_parts.append(
        """
const SmoothGlyph* findSmoothGlyph(const SmoothFont& font, uint16_t codepoint) {
    if (!font.glyphs || font.glyphCount == 0) return nullptr;
    int32_t lo = 0;
    int32_t hi = static_cast<int32_t>(font.glyphCount) - 1;
    while (lo <= hi) {
        const int32_t mid = (lo + hi) >> 1;
        const uint16_t cp = font.glyphs[mid].codepoint;
        if (cp == codepoint) return &font.glyphs[mid];
        if (cp < codepoint) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}

uint16_t nextUtf8Codepoint(const char*& ptr) {
    const uint8_t b0 = static_cast<uint8_t>(*ptr++);
    if (b0 < 0x80u) return b0;
    if ((b0 & 0xE0u) == 0xC0u) {
        const uint8_t b1 = static_cast<uint8_t>(*ptr);
        if ((b1 & 0xC0u) == 0x80u) {
            ++ptr;
            return static_cast<uint16_t>(((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu));
        }
        return '?';
    }
    if ((b0 & 0xF0u) == 0xE0u) {
        const uint8_t b1 = static_cast<uint8_t>(ptr[0]);
        if ((b1 & 0xC0u) == 0x80u) {
            const uint8_t b2 = static_cast<uint8_t>(ptr[1]);
            if ((b2 & 0xC0u) == 0x80u) {
                ptr += 2;
                return static_cast<uint16_t>(((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu));
            }
        }
        return '?';
    }
    if ((b0 & 0xF8u) == 0xF0u) {
        for (int i = 0; i < 3 && (*ptr & 0xC0) == 0x80; ++i) ++ptr;
        return '?';
    }
    return '?';
}

} // namespace krax::ui
"""
    )

    os.makedirs(os.path.dirname(OUT_HPP), exist_ok=True)
    with open(OUT_HPP, "w", encoding="utf-8", newline="\n") as f:
        f.write(hpp)
    with open(OUT_CPP, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(cpp_parts))
    print(f"Wrote {OUT_HPP} and {OUT_CPP}")


if __name__ == "__main__":
    main()
