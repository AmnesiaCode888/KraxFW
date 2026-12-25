#pragma once

#include "ui/Screen.hpp"
#include <cstdint>

namespace krax {

// Isolated captive portal lab screen. Keeps no secrets on disk or Serial.
class WifiLabPortalModule final : public ui::Screen {
public:
    void onMount(ui::UiHost& host) override;
    void onUnmount(ui::UiHost& host) override;
    void onTick(ui::UiHost& host, uint32_t nowMs) override;
    ui::ScreenResult onAction(ui::UiHost& host, const ui::InputAction& action) override;
    void onDraw(const ui::UiHost& host, ui::BandPainter& p) override;

    const char* title() const override { return "Lab Portal"; }
    bool statusChip(const ui::UiHost&, char* out, size_t n, uint16_t& color) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& n) const override;

private:
    bool running_ = false;
    uint8_t scroll_ = 0;
    uint32_t startMs_ = 0;
    uint32_t lastDrawMs_ = 0;
};

} // namespace krax
