#pragma once

#include "core/MemoryStats.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// 3-tab minimal system dashboard: Core | Memory (with live bars) | Hardware probes.
class SystemInfoModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;

    const char* screenTitle() const override { return "SysInfo"; }
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    static constexpr uint8_t kTabCount = 3;

    MemorySnapshot snap_{};
    uint8_t tab_ = 0; // 0 = Core, 1 = Memory, 2 = Hardware
    uint32_t lastRefreshMs_ = 0;
};

} // namespace krax
