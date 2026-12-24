#pragma once

#include "WifiSurvey.hpp"

namespace krax {

class WifiRssiModule final : public WifiSurvey {
public:
    WifiRssiModule() : WifiSurvey(true) {}
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    const char* screenTitle() const override { return "Live signal"; }
    bool statusContext(const AppContext& ctx, char* out, size_t len, uint16_t& color) const override;
    const ui::KeyHint* footerHints(size_t& count) const override;

private:
    void collect(AppContext&, int n) override;
    void missed() override;

    wifi::SignalHistory history_{};
    char ssid_[33]{};
    uint8_t bssid_[6]{};
    uint8_t channel_ = 0;
    bool locked_ = false;
};

} // namespace krax
