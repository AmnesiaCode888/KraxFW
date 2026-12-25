#pragma once

#include "WifiSurvey.hpp"
#include "core/DeviceClassifier.hpp"
#include "core/NavModel.hpp"

namespace krax {

class WifiScanModule final : public WifiSurvey {
public:
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    const char* screenTitle() const override { return detail_ ? "Network" : "Networks"; }
    const ui::KeyHint* footerHints(size_t& count) const override;
    bool statusContext(const AppContext& ctx, char* out, size_t len, uint16_t& color) const override;

private:
    struct NetItem {
        char ssid[33];
        uint8_t bssid[6];
        int8_t rssi;
        uint8_t channel;
        uint8_t auth;
        DeviceKind kind;
        uint8_t confidence;
        char modelHint[24];
        char reason[24];
    };

    void collect(AppContext& ctx, int n) override;
    void launchFinder(AppContext& ctx) const;
    void launchConnect(AppContext& ctx) const;
    void launchDeauth(AppContext& ctx) const;

    static constexpr int kMaxNets = 18;
    NetItem items_[kMaxNets]{};
    bool detail_ = false;
    ListWindow list_{};
};

} // namespace krax
