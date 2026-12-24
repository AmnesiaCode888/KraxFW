#pragma once

#include "WifiSurvey.hpp"

namespace krax {

class WifiChannelModule final : public WifiSurvey {
public:
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    const char* screenTitle() const override { return "Channels"; }
    const ui::KeyHint* footerHints(size_t& count) const override;

private:
    void collect(AppContext&, int n) override;
    wifi::ChannelMap map_{};
    uint8_t suggested_ = 0;
    uint8_t cursor_ = 0;
    bool manual_ = false;
};

} // namespace krax
