#pragma once

#include "services/WifiDeauthService.hpp"
#include "ui/Screen.hpp"
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace krax {

class WifiDeauthModule final : public ui::Screen {
public:
    void onMount(ui::UiHost& host) override;
    void onUnmount(ui::UiHost& host) override;
    void onTick(ui::UiHost& host, uint32_t nowMs) override;
    ui::ScreenResult onAction(ui::UiHost& host, const ui::InputAction& action) override;
    void onDraw(const ui::UiHost& host, ui::BandPainter& p) override;

    const char* title() const override { return "Deauth Lab"; }
    bool statusChip(const ui::UiHost&, char* out, size_t n, uint16_t& color) const override;
    const ui::KeyHint* footerHints(size_t& n) const override;

    bool setClientMac(const char* text);

private:
    WifiDeauthConfig config_{};
    char ssid_[33]{};
    uint8_t field_ = 0;
    bool broadcast_ = true;
    bool running_ = false;
    uint32_t lastDrawMs_ = 0;
};

} // namespace krax
