#pragma once

#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Minimalist battery dashboard: hero %, sleek bar, 3 metric tiles, safe Ent x2 deep sleep.
class PowerInfoModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;

    const char* screenTitle() const override { return "Power"; }
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    uint32_t lastRefreshMs_ = 0;
    bool confirmSleep_ = false;
    uint32_t confirmUntilMs_ = 0;
};

} // namespace krax
