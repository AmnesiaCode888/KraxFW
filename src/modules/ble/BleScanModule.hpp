#pragma once

#include "core/DeviceClassifier.hpp"
#include "core/NavModel.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Smart NimBLE scanner with Manufacturer Data / Service UUID / Appearance fingerprinting.
class BleScanModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return detailView_ ? "BLE Info" : "BLE"; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    struct BleItem {
        uint8_t mac[6];
        char name[24];
        char modelHint[24];
        char reason[24];
        int8_t rssi;
        uint8_t addrType;
        bool named;
        DeviceKind kind;
        uint8_t confidence;
        uint16_t mfgId;
        uint8_t svcCount;
    };

    void startScan(AppContext& ctx);
    void collectResults();
    void launchFinder(AppContext& ctx) const;

    static constexpr size_t kMaxDevices = 16;
    BleItem items_[kMaxDevices]{};
    uint16_t count_ = 0;
    bool scanning_ = false;
    bool detailView_ = false;
    uint32_t scanStartMs_ = 0;
    uint8_t lastElapsedSec_ = 0;
    ListWindow list_{};
};

} // namespace krax
