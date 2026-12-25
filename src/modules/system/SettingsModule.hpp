#pragma once

#include "ui/Components.hpp"
#include "ui/Screen.hpp"
#include <cstdint>

namespace krax {

// Borderless NVS settings editor built on ui::FormView + SettingsService + live 3x4 Theme Gallery.
class SettingsModule final : public ui::Screen {
public:
    void onMount(ui::UiHost& host) override;
    void onTick(ui::UiHost& host, uint32_t nowMs) override;
    ui::ScreenResult onAction(ui::UiHost& host, const ui::InputAction& action) override;
    void onDraw(const ui::UiHost& host, ui::BandPainter& p) override;

    const char* title() const override { return themePicker_ ? "Themes" : "Settings"; }
    bool statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    void openThemePicker(ui::UiHost& host);
    ui::ScreenResult handleThemePicker(ui::UiHost& host, const ui::InputAction& action);
    void drawThemePicker(const ui::UiHost& host, ui::BandPainter& p) const;

    ui::FormView form_{};
    ui::UiHost* host_ = nullptr; // Used briefly for dynamic footerHints signature compatibility
    bool themePicker_ = false;
    uint8_t savedThemeIdx_ = 0;
};

} // namespace krax
