#pragma once

#include "modules/IModule.hpp"

namespace krax {

class WifiInfoModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t now) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return "Radio info"; }
    const ui::KeyHint* footerHints(size_t& count) const override;

private:
    void refresh(AppContext& ctx);
    char staMac_[18]{};
    char apMac_[18]{};
    char power_[16]{};
    uint32_t heapKiB_ = 0;
    uint32_t lastTick_ = 0;
};

} // namespace krax
