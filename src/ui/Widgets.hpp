#pragma once

#include "DirtyCanvas.hpp"
#include "Icons.hpp"
#include "Theme.hpp"
#include "core/HwReq.hpp"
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
    Category category = Category::Count;
    ModuleIcon module = ModuleIcon::Generic;
    int8_t lift = 0;
    uint8_t batteryPct = 0;
    PowerState powerState = PowerState::Unknown;
    bool showHeapHud = false;
    uint32_t freeHeapBytes = 0;
    uint8_t cpuLoadPct = 0;
    bool capsLock = false;
    const char* contextLabel = nullptr; // Optional live pill ("12", "USB", "BT", "INT")
    uint16_t contextColor = 0;
    const char* fwVersion = nullptr;    // Optional Home firmware version ("0.2.7")
    int8_t scanRailPhase = -1;          // -1 = static hairline, 0..100 = live 1px rail
};

void drawKraxMark(BandPainter& p, int16_t cx, int16_t cy, uint16_t color, int16_t scale = 1);
void drawStatusBar(BandPainter& p, const Theme& t, const StatusBarModel& model);
void drawFooterHints(BandPainter& p, const Theme& t, const KeyHint* hints, size_t count,
                     const char* toastMsg = nullptr, ToastTone toastTone = ToastTone::Info,
                     uint8_t frame = 4, const char* pressed = nullptr);

void drawSignalBars(BandPainter& p, const Theme& t, int16_t x, int16_t bottomY, int8_t rssi,
                    bool active = true, bool onAccent = false);

// Borderless tonal surface card (highlighted uses surfaceHi)
void drawCard(BandPainter& p, const Theme& t, const Rect& r, bool highlighted = false, int16_t rad = Layout::kRadius);

// Unified high-contrast list row (solid accent pill when selected)
void drawListRow(BandPainter& p, const Theme& t, const Rect& r, const char* title,
                 const char* rightText, uint16_t rightColor, bool selected,
                 bool showChevron = false, int16_t leftPad = 10, int16_t rightReserve = 0);

// Rich CategoryView menu row: [number] [module icon] [title] [badge]
void drawMenuRow(BandPainter& p, const Theme& t, const Rect& r, uint8_t number,
                 ModuleIcon icon, const char* title, const char* badge, bool selected);

// Shared missing/add-on hardware card (reusable from Addons & Signals without cross-module coupling)
void drawHardwareCard(BandPainter& p, const Theme& t, const HwSpec& spec,
                         const char* statusOverride = nullptr, uint8_t frame = 4, const char* detail = nullptr);

void drawKeyValueRow(BandPainter& p, const Theme& t, int16_t x, int16_t cy, int16_t w,
                     const char* key, const char* value, uint16_t valueColor);

void drawProgressBar(BandPainter& p, const Theme& t, const Rect& r, uint8_t pct, uint16_t fillColor);
void drawInlineSlider(BandPainter& p, const Theme& t, int16_t x, int16_t cy, int16_t w, uint8_t pct, bool focused);
void drawColorSwatch(BandPainter& p, int16_t cx, int16_t cy, int16_t r, uint16_t color);
void drawTogglePill(BandPainter& p, const Theme& t, int16_t rightX, int16_t cy, bool on, bool onAccent = false, uint8_t frame = 4);
void drawBadge(BandPainter& p, const Theme& t, int16_t rightX, int16_t cy, const char* label,
               uint16_t fg, uint16_t bg);
void drawScrollbar(BandPainter& p, const Theme& t, int16_t x, int16_t y, int16_t h,
                   uint16_t total, uint16_t visible, uint16_t offset, bool subtle = false);
void drawEmptyState(BandPainter& p, const Theme& t, const char* title, const char* hint,
                    bool hasCat = false, Category cat = Category::System,
                    Rect bounds = Layout::kPanel);

} // namespace krax::ui
