#pragma once

#include "core/NavModel.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Borderless NVS settings editor: inline slider, theme swatch, toggles, inline confirm, auto-save.
class SettingsModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;

    const char* screenTitle() const override { return "Settings"; }
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    void adjustItem(AppContext& ctx, uint16_t idx, int8_t dir);

    static constexpr uint16_t kItemCount = 9;
    static constexpr uint16_t kVisibleRows = 5;

    ListWindow list_{};
    uint16_t pendingConfirmIdx_ = 0xFFFF;
    uint32_t confirmUntilMs_ = 0;
};

} // namespace krax
