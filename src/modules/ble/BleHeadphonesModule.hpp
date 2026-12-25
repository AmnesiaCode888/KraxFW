#pragma once

#include "services/BleSpoofService.hpp"
#include "ui/Screen.hpp"
#include <cstdint>

namespace krax {

// BLE headphone advertisement emulator screen built on ui::Screen,
// ui::drawSegmentedRow, ui::drawPulseScene, and BleSpoofService.
class BleHeadphonesModule final : public ui::Screen {
public:
    void onMount(ui::UiHost& host) override;
    void onTick(ui::UiHost& host, uint32_t nowMs) override;
    ui::ScreenResult onAction(ui::UiHost& host, const ui::InputAction& action) override;
    void onDraw(const ui::UiHost& host, ui::BandPainter& p) override;
    void onUnmount(ui::UiHost& host) override;

    const char* title() const override { return "BLE Phones"; }
    bool statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    enum class Mode : uint8_t { Config = 0, Run };

    bool toggleRun(ui::UiHost& host);
    void stepParam(ui::UiHost& host, int8_t dir, bool repeat);
    void setProfile(ui::UiHost& host, BleSpoofProfile next);

    Mode mode_ = Mode::Config;
    BleSpoofProfile profile_ = BleSpoofProfile::Apple;
    uint8_t battery_ = 85;
    uint8_t androidModel_ = 0;
    uint8_t editIdx_ = 2; // 0=profile, 1=battery/model, 2=start CTA
    uint32_t advStartMs_ = 0;
    uint32_t lastRotateMs_ = 0;
    uint32_t lastAnimMs_ = 0;
};

} // namespace krax
