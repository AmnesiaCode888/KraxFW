#pragma once

#include "BoardConfig.hpp"
#include <cstdint>

namespace krax::ui {

struct Rect {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;

    constexpr int16_t right() const { return static_cast<int16_t>(x + w); }
    constexpr int16_t bottom() const { return static_cast<int16_t>(y + h); }
    constexpr int16_t midY() const { return static_cast<int16_t>(y + h / 2); }
    constexpr int16_t midX() const { return static_cast<int16_t>(x + w / 2); }

    constexpr Rect inset(int16_t padX, int16_t padY) const {
        return Rect{
            static_cast<int16_t>(x + padX),
            static_cast<int16_t>(y + padY),
            static_cast<int16_t>(w - padX * 2),
            static_cast<int16_t>(h - padY * 2),
        };
    }
};

struct Layout {
    static constexpr int16_t kW = DisplayMetrics::kWidth;   // 240
    static constexpr int16_t kH = DisplayMetrics::kHeight;  // 135

    // Slim minimalist chrome: 16px status + 13px footer = 106px content (+7px vs v0.2)
    static constexpr int16_t kStatusH = 16;
    static constexpr int16_t kFooterH = 13;
    static constexpr int16_t kContentY = kStatusH;
    static constexpr int16_t kContentH = kH - kStatusH - kFooterH; // 106

    static constexpr Rect kStatusBar{0, 0, kW, kStatusH};
    static constexpr Rect kContent{0, kContentY, kW, kContentH};
    static constexpr Rect kFooter{0, kH - kFooterH, kW, kFooterH};

    static constexpr int16_t kPadX = 6;
    static constexpr Rect kPanel = kContent.inset(kPadX, 4);
    static constexpr int16_t kRowGap = 2;
    static constexpr int16_t kRowH = (kPanel.h - 4 * kRowGap) / 5;
    static_assert(5 * kRowH + 4 * kRowGap == kPanel.h);
    static constexpr int16_t kRadius = 6;
};

} // namespace krax::ui
