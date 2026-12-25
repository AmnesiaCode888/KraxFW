#pragma once

#include "modules/IModule.hpp"
#include "core/AnimMath.hpp"
#include <cstdint>

namespace krax {

// Controls the Stamp-S3A WS2812 RGB LED (GPIO21) using built-in neopixelWrite().
class RgbLedModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return "RGB LED"; }
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    ActionPulse pulse_{};
    void applyPreset(uint8_t idx);

    uint8_t sel_ = 1; // Default to Krax Blue preview
    uint32_t lastAnimMs_ = 0;
    uint16_t hue_ = 0;
};

} // namespace krax
