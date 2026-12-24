#pragma once

#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Live inspector for TCA8418 events, raw FIFO bytes, 4x14 coordinates, and modifier states.
class KeyTesterModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;

    const char* screenTitle() const override { return "Key Tester"; }
    bool wantsRawKeys() const override { return true; }
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    KeyEvent last_{};
    bool hasEvent_ = false;
    uint32_t eventCount_ = 0;
};

} // namespace krax
