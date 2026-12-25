#pragma once

#include "DirtyCanvas.hpp"
#include "Icons.hpp"
#include "InputAction.hpp"
#include "Screen.hpp"
#include "Theme.hpp"
#include "UiProfile.hpp"
#include "Widgets.hpp"
#include "core/AnimMath.hpp"
#include "core/NavModel.hpp"
#include "core/TextInput.hpp"
#include <cstddef>
#include <cstdint>

namespace krax::ui {

// Reusable tonal metric tile for dashboards and live telemetry views.
struct MetricTile {
    const char* label = "";
    const char* value = "";
    uint16_t valueColor = 0; // 0 = theme.textPrimary
};

void drawMetricGrid(BandPainter& p, const Theme& t, const Rect& area,
                    const MetricTile* tiles, size_t count, int16_t gap = 3);

// Reusable hero banner card: optional icon/mood, headline value, sublabel, bar, and badge.
struct HeroBannerSpec {
    const char* valueText = "";
    const char* subText = "";
    uint16_t subColor = 0;
    const char* rightTopLabel = nullptr;
    const char* rightValue = nullptr;
    uint16_t rightValueColor = 0;
    const char* badge = nullptr;
    uint16_t badgeFg = 0;
    uint16_t badgeBg = 0;
    bool hasProgress = false;
    uint8_t progressPct = 0;
    uint16_t progressColor = 0;
    bool hasByteMood = false;
    ByteMood mood = ByteMood::Happy;
    uint8_t animFrame = 0;
    int8_t iconLift = 0;
};

void drawHeroBanner(BandPainter& p, const Theme& t, const Rect& area, const HeroBannerSpec& spec);

// Reusable 2–3 side-by-side selectable option tiles (segmented control).
void drawSegmentedRow(BandPainter& p, const Theme& t, const Rect& area,
                      const char* const* labels, size_t count, size_t selected,
                      bool rowFocused, int16_t gap = 4);

// Reusable compact channel bar strip (e.g. WiFi 1..13) highlighting active & clean channels.
void drawChannelStrip(BandPainter& p, const Theme& t, int16_t x, int16_t cy,
                      uint8_t activeChannel, uint8_t maxChannel = 13,
                      bool onAccent = false, int16_t barW = 4, int16_t step = 6);

// Reusable live animated radio/activity scene (pulsing arcs + icon + headline + telemetry line).
struct PulseSceneSpec {
    ModuleIcon icon = ModuleIcon::Radar;
    uint16_t accentColor = 0;
    const char* badgeText = nullptr;
    const char* title = "";
    const char* subtitle = "";
    const char* telemetryLeft = nullptr;
    const char* telemetryRight = nullptr;
    uint8_t pulsePhase = 0; // 0..2
};

void drawPulseScene(BandPainter& p, const Theme& t, const Rect& area, const PulseSceneSpec& spec);

// Generic interactive list view with instant 1..N shortcuts, pulse animation, and scrollbar.
struct ListItem {
    const char* title = "";
    const char* badge = nullptr;
    ModuleIcon icon = ModuleIcon::Generic;
    bool showNumber = true;
    bool showChevron = false;
    uint16_t badgeColor = 0; // 0 = auto
};

class ListView {
public:
    void configure(uint16_t count, uint16_t visibleRows, uint16_t initialSelected = 0);
    bool handleAction(const InputAction& action, uint16_t& outActivated, bool& outBack);
    void pulse(uint32_t nowMs) { pulse_.start(nowMs); }
    bool advance(uint32_t nowMs) { return pulse_.advance(nowMs); }

    uint16_t selected() const { return list_.selected; }
    uint16_t count() const { return list_.count; }
    uint16_t scrollOffset() const { return list_.scrollOffset; }
    uint16_t visibleRows() const { return list_.visibleRows; }

    Rect rowRect(const UiProfile& profile, uint16_t visibleIndex) const;
    Rect selectedRowRect(const UiProfile& profile) const;

    using ItemProvider = ListItem (*)(const void* ctx, uint16_t index);
    void draw(BandPainter& p, const Theme& t, const UiProfile& profile,
              ItemProvider provider, const void* ctx,
              const char* emptyTitle = "Empty", const char* emptyHint = "Nothing here") const;

    const KeyHint* footerHints(size_t& outCount) const;

private:
    ListWindow list_{};
    ActionPulse pulse_{};
};

// Declarative row types for FormView.
enum class FormRowKind : uint8_t {
    Slider = 0,     // Horizontal inline slider with Left/Right adjust (Repeat = fast step)
    Value,          // Label + right value adjusted with Left/Right (Select optional)
    Toggle,         // On/Off pill toggled with Select or Left/Right
    Action,         // Action row triggered on Select
    ConfirmAction,  // Two-step confirmation action (Ent twice within confirmMs)
    TextField,      // Opens host TextEditorOverlay on Select
    Cta,            // Highlighted primary CTA button (default t.ok when idle)
};

struct FormRowState {
    const char* label = "";
    const char* value = "";
    const char* tag = "";       // Right muted tag for Action / ConfirmAction / Cta
    uint16_t valueColor = 0;    // 0 = theme default
    uint8_t percent = 0;        // 0..100 for Slider
    bool toggled = false;       // for Toggle
    bool hasSwatch = false;
    uint16_t swatchColor = 0;
    bool hasChannelStrip = false;
    uint8_t channel = 1;
    uint8_t maxChannel = 13;
};

struct FormRowDef {
    uint16_t id = 0;
    FormRowKind kind = FormRowKind::Action;
    const char* label = "";
    void (*read)(const void* ctx, FormRowState& out) = nullptr;
    void (*onAdjust)(void* ctx, int8_t delta, bool repeat) = nullptr;
    void (*onSelect)(void* ctx, UiHost& host) = nullptr;
    uint16_t confirmColor = 0; // 0 = theme.warn
};

// Declarative zero-heap form component.
// Handles navigation, slider repeat acceleration, toggle animation, two-step confirm,
// scrolling, footer hints, and BandPainter rendering using UiProfile.
class FormView {
public:
    void configure(const FormRowDef* rows, size_t count, uint16_t visibleRows = 5, uint16_t initialSelected = 0);
    void setSelected(uint16_t index);
    uint16_t selected() const { return list_.selected; }
    uint16_t count() const { return list_.count; }
    const FormRowDef* currentRow() const;

    bool handleAction(UiHost& host, void* ctx, const InputAction& action, bool& outBack);
    bool advance(uint32_t nowMs) { return pulse_.advance(nowMs); }

    void draw(BandPainter& p, const UiHost& host, const void* ctx) const;
    const KeyHint* footerHints(const UiHost& host, size_t& outCount) const;

private:
    const FormRowDef* rows_ = nullptr;
    ListWindow list_{};
    ActionPulse pulse_{};
};

// Reusable host-managed full-width text editor overlay (zero duplication across screens).
class TextEditorOverlay {
public:
    bool active() const { return active_; }
    void open(const TextEditorRequest& req);
    void close();
    void handleAction(UiHost& host, const InputAction& action);
    void draw(BandPainter& p, const UiHost& host) const;
    const KeyHint* footerHints(size_t& outCount) const;

private:
    bool active_ = false;
    size_t maxLen_ = 32;
    TextEditorRequest req_{};
    TextInput<48> input_{};
};

} // namespace krax::ui
