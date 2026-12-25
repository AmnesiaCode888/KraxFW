#pragma once

#include "ui/Components.hpp"
#include "ui/Screen.hpp"
#include <cstdint>

namespace krax {

// Multi-SSID beacon spoofer screen built on ui::Screen, ui::FormView,
// host TextEditorOverlay, ui::drawPulseScene, and WifiSpoofService.
class WifiApModule final : public ui::Screen {
public:
    void onMount(ui::UiHost& host) override;
    void onTick(ui::UiHost& host, uint32_t nowMs) override;
    ui::ScreenResult onAction(ui::UiHost& host, const ui::InputAction& action) override;
    void onDraw(const ui::UiHost& host, ui::BandPainter& p) override;
    void onUnmount(ui::UiHost& host) override;

    const char* title() const override { return "AP Spoofer"; }
    bool statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

    bool isRunning() const { return running_; }
    uint8_t count() const { return count_; }
    uint8_t channel() const { return channel_; }
    const char* baseName() const { return baseName_; }
    void setBaseName(const char* name);
    bool toggleRun(ui::UiHost& host);
    void openNameEditor(ui::UiHost& host);

private:
    enum class Mode : uint8_t { Config = 0, Run };

    Mode mode_ = Mode::Config;
    uint8_t count_ = 10;
    uint8_t channel_ = 1;
    bool running_ = false;
    char baseName_[33] = "KraxAP";
    uint32_t txStartMs_ = 0;
    uint32_t lastAnimMs_ = 0;
    ui::FormView form_{};
    ui::UiHost* host_ = nullptr;
};

} // namespace krax
