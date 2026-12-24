#pragma once

#include "DirtyCanvas.hpp"
#include "Theme.hpp"
#include "core/PowerMath.hpp"
#include "core/Types.hpp"
#include <cstdint>

namespace krax::ui {

struct KeyHint {
    const char* key;
    const char* label;
};

struct StatusBarModel {
    const char* title = "Krax";
    bool isHome = false;
    uint8_t batteryPct = 0;
    PowerState powerState = PowerState::Unknown;
    bool showHeapHud = false;
    uint32_t freeHeapBytes = 0;
    bool capsLock = false;
    const char* contextLabel = nullptr; // Optional live pill ("12", "USB", "BT", "INT")
    uint16_t contextColor = 0;
    int8_t scanRailPhase = -1;          // -1 = static hairline, 0..100 = live 1px rail
};

void drawKraxMark(BandPainter& p, int16_t cx, int16_t cy, uint16_t color, int16_t scale = 1);
void drawStatusBar(BandPainter& p, const Theme& t, const StatusBarModel& model);
void drawFooterHints(BandPainter& p, const Theme& t, const KeyHint* hints, size_t count,
                     const char* toastMsg = nullptr, ToastTone toastTone = ToastTone::Info);

void drawCategoryIcon(BandPainter& p, Category cat, int16_t cx, int16_t cy, uint16_t color, uint8_t scale = 1);
void drawSignalBars(BandPainter& p, const Theme& t, int16_t x, int16_t bottomY, int8_t rssi, bool active = true);

// Borderless tonal surface card (highlighted uses surfaceHi)
void drawCard(BandPainter& p, const Theme& t, const Rect& r, bool highlighted = false, int16_t rad = Layout::kRadius);

// Unified borderless list row with optional ellipsized title, badge, and chevron
void drawListRow(BandPainter& p, const Theme& t, const Rect& r, const char* title,
                 const char* rightText, uint16_t rightColor, bool selected,
                 bool showChevron = false, int16_t leftPad = 10, int16_t rightReserve = 0);

void drawKeyValueRow(BandPainter& p, const Theme& t, int16_t x, int16_t cy, int16_t w,
                     const char* key, const char* value, uint16_t valueColor);

void drawProgressBar(BandPainter& p, const Theme& t, const Rect& r, uint8_t pct, uint16_t fillColor);
void drawInlineSlider(BandPainter& p, const Theme& t, int16_t x, int16_t cy, int16_t w, uint8_t pct, bool focused);
void drawColorSwatch(BandPainter& p, int16_t cx, int16_t cy, int16_t r, uint16_t color);
void drawTogglePill(BandPainter& p, const Theme& t, int16_t rightX, int16_t cy, bool on);
void drawBadge(BandPainter& p, const Theme& t, int16_t rightX, int16_t cy, const char* label,
               uint16_t fg, uint16_t bg);
void drawScrollbar(BandPainter& p, const Theme& t, int16_t x, int16_t y, int16_t h,
                   uint16_t total, uint16_t visible, uint16_t offset);
void drawEmptyState(BandPainter& p, const Theme& t, const char* title, const char* hint,
                    bool hasCat = false, Category cat = Category::System);

} // namespace krax::ui
