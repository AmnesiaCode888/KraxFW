#pragma once

#include "IModule.hpp"
#include "ui/Screen.hpp"

namespace krax {

// Zero-overhead adapter that lets any pure ui::Screen live inside ModuleRegistry's 4 KB arena.
// Legacy modules stay on IModule untouched; new/migrated screens only implement ui::Screen.
template <typename TScreen, typename... Args>
class ScreenModuleAdapter final : public IModule {
public:
    explicit ScreenModuleAdapter(Args... args) : screen_(args...) {}

    ModuleResult onInput(AppContext&, const KeyEvent&) override { return ModuleResult::Stay; }
    void onRender(AppContext&, ui::BandPainter&) override {}

    ui::Screen* asScreen() override { return &screen_; }
    const ui::Screen* asScreen() const override { return &screen_; }

private:
    TScreen screen_;
};

} // namespace krax
