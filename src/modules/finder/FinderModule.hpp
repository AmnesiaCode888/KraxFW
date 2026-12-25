#pragma once

#include "core/FinderModel.hpp"
#include "core/SignalMap.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Unified visual + acoustic (ES8311 Geiger) proximity finder for BLE, WiFi AP, and WiFi LAN clients.
class FinderModule final : public IModule {
public:
    explicit FinderModule(FinderSource defaultSource = FinderSource::Ble)
        : defaultSource_(defaultSource) {}

    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return mapOpen_ ? "Signal map" : "Finder"; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    void startBackend(AppContext& ctx);
    void stopBackend();
    void startBleSweep();
    void startWifiApScan(AppContext& ctx);
    void startWifiClientSniff();
    void stopWifiClientSniff();
    void sendWakeNudge(uint32_t nowMs);
    void setSoundEnabled(AppContext& ctx, bool on);
    void classifyBleResult(void* devPtr, int8_t rssi);
    void upsertBlip(const uint8_t mac[6], int8_t rssi, uint8_t channel, bool randomMac,
                    DeviceKind kind, const char* name, uint32_t nowMs);
    void pruneBlips(uint32_t nowMs);
    void renderRadar(const ui::Theme& t, ui::BandPainter& p, const ui::Rect& card, uint32_t now) const;
    void renderGuide(const ui::Theme& t, ui::BandPainter& p, const ui::Rect& card, uint32_t now) const;

    struct RadarBlip {
        uint8_t mac[6]{};
        int8_t rssi = -100;
        uint8_t channel = 0;
        DeviceKind kind = DeviceKind::Unknown;
        bool randomMac = false;
        uint32_t lastSeenMs = 0;
        char name[18]{};
    };
    static constexpr uint8_t kMaxBlips = 12;

    FinderSource defaultSource_;
    FinderTarget target_{};
    FinderTracker tracker_{};
    SignalMap map_{};
    uint32_t sweepId_ = 0;
    bool mapOpen_ = false;
    bool resetPending_ = false;
    uint32_t resetAt_ = 0;
    RadarBlip blips_[kMaxBlips]{};
    uint8_t blipCount_ = 0;
    uint8_t blipSel_ = 0;
    uint16_t sweepAngle_ = 0;

    bool locked_ = false;
    bool radarView_ = true;
    bool soundOn_ = true;
    bool wifiWasConnected_ = false;
    bool backendActive_ = false;
    bool scanning_ = false;
    bool pingOnlyMode_ = false;
    bool lastPingOk_ = false;
    bool infoOpen_ = false;

    uint8_t volumePct_ = 65;
    uint32_t sweepStartMs_ = 0;
    uint32_t wifiScanSeq_ = 0;
    uint32_t nextSweepMs_ = 0;
    uint32_t lastNudgeMs_ = 0;
    uint32_t lastRenderMs_ = 0;
    uint32_t lastApRelay_ = 0;
    uint32_t lastClientPkts_ = 0;
};

} // namespace krax
