#pragma once

#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Summarizes nearby BLE environment: Public vs Random, Named vs Unnamed, RSSI histogram.
class BleStatsModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return "BLE Stats"; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    void startScan(AppContext& ctx);
    void collect();

    uint16_t total_ = 0;
    uint16_t named_ = 0;
    uint16_t pubAddr_ = 0;
    uint16_t strong_ = 0; // >= -58 dBm
    uint16_t medium_ = 0; // -59 .. -78
    uint16_t weak_ = 0;   // < -78
    int8_t bestRssi_ = -127;
    char bestName_[20]{};
    bool scanning_ = false;
    uint8_t sceneFrame_ = 0;
    uint32_t scanStartMs_ = 0;
};

} // namespace krax
