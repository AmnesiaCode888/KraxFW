#pragma once

#include "Layout.hpp"
#include <cstdint>

namespace krax::ui {

// Reusable display & layout metrics profile.
// UI components read geometry exclusively from UiProfile instead of hardcoded 240x135 constants,
// making it straightforward to target other ESP32 / LovyanGFX displays in future projects.
struct UiProfile {
    int16_t width;
    int16_t height;
    int16_t statusBarH;
    int16_t footerH;
    int16_t padX;
    int16_t padY;
    int16_t rowGap;
    uint16_t visibleRows;
    int16_t radius;
    int16_t cardRadius;
    int16_t badgeRadius;
    int16_t scrollbarW;

    constexpr int16_t contentY() const { return statusBarH; }
    constexpr int16_t contentH() const { return static_cast<int16_t>(height - statusBarH - footerH); }

    constexpr Rect statusBarRect() const { return {0, 0, width, statusBarH}; }
    constexpr Rect contentRect() const { return {0, contentY(), width, contentH()}; }
    constexpr Rect footerRect() const { return {0, static_cast<int16_t>(height - footerH), width, footerH}; }

    constexpr Rect panelRect() const {
        return contentRect().inset(padX, padY);
    }

    constexpr int16_t rowHeight(uint16_t rows = 0) const {
        const uint16_t n = rows > 0 ? rows : (visibleRows > 0 ? visibleRows : 1);
        return static_cast<int16_t>((panelRect().h - static_cast<int16_t>(n - 1) * rowGap) / static_cast<int16_t>(n));
    }

    constexpr Rect rowRect(uint16_t index, bool withScrollbar = false, uint16_t rows = 0) const {
        const Rect panel = panelRect();
        const int16_t rh = rowHeight(rows);
        const int16_t w = static_cast<int16_t>(panel.w - (withScrollbar ? scrollbarW : 0));
        return {panel.x, static_cast<int16_t>(panel.y + index * (rh + rowGap)), w, rh};
    }

    constexpr bool isCompact() const { return width <= 240 || height <= 140; }
};

// Default preset: M5Stack Cardputer-Adv 240x135 ST7789V2 IPS
inline constexpr UiProfile kCardputerProfile{
    Layout::kW,       // width = 240
    Layout::kH,       // height = 135
    Layout::kStatusH, // statusBarH = 16
    Layout::kFooterH, // footerH = 13
    Layout::kPadX,    // padX = 6
    4,                // padY = 4
    Layout::kRowGap,  // rowGap = 2
    5,                // visibleRows = 5
    Layout::kRadius,  // radius = 6
    Layout::kRadius,  // cardRadius = 6
    3,                // badgeRadius = 3
    4,                // scrollbarW = 4
};

// Example preset for future 320x240 TFT projects
inline constexpr UiProfile kTft320x240Profile{
    320, // width
    240, // height
    22,  // statusBarH
    18,  // footerH
    10,  // padX
    6,   // padY
    4,   // rowGap
    7,   // visibleRows
    8,   // radius
    8,   // cardRadius
    4,   // badgeRadius
    5,   // scrollbarW
};

} // namespace krax::ui
