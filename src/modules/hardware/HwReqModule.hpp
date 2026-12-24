#pragma once

#include "core/HwReq.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Shared renderer for any module blocked by absent onboard or add-on hardware.
void drawMissingHardware(ui::BandPainter& p, const ui::Theme& t, const HwSpec& spec,
                         const char* statusOverride = nullptr);

// Probes external / onboard component requirements and clearly explains what is needed.
class HwReqModule final : public IModule {
public:
    explicit HwReqModule(HwKind kind = HwKind::SubGhz) : kind_(kind) {}

    void onEnter(AppContext& ctx) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;

    const char* screenTitle() const override { return hwSpecFor(kind_).title; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    void probeNow(AppContext& ctx, bool notify);

    HwKind kind_;
    bool detected_ = false;
    uint32_t extraMb_ = 0;
};

} // namespace krax
