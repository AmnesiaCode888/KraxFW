#pragma once

#include "ui/Screen.hpp"
#include <cstdint>

namespace krax {

// Minimalist battery dashboard built on ui::Screen, ui::drawHeroBanner, ui::drawMetricGrid,
// PowerService, and host-managed confirmation.
class PowerInfoModule final : public ui::Screen {
public:
    void onMount(ui::UiHost& host) override;
    void onTick(ui::UiHost& host, uint32_t nowMs) override;
    ui::ScreenResult onAction(ui::UiHost& host, const ui::InputAction& action) override;
    void onDraw(const ui::UiHost& host, ui::BandPainter& p) override;

    const char* title() const override { return "Power"; }
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    static constexpr uint16_t kConfirmSleepId = 1;
    uint32_t lastRefreshMs_ = 0;
    bool confirmingSnapshot_ = false;
};

} // namespace krax
