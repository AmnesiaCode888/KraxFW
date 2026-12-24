#pragma once

#include "core/DeviceClassifier.hpp"
#include "core/NavModel.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// Optional handoff when user picks "Connect" from WifiScanModule.
struct WifiConnectIntent {
    bool valid = false;
    char ssid[33]{};
    uint8_t auth = 0;
    uint8_t channel = 0;
    uint8_t bssid[6]{};

    static WifiConnectIntent& pending() {
        static WifiConnectIntent s_intent{};
        return s_intent;
    }
    static void clear() { pending() = WifiConnectIntent{}; }
};

// Wi-Fi STA Connect (saved NVS networks + keyboard password entry) + staged LAN scanner:
// ARP sweep -> mDNS service query -> SSDP M-SEARCH -> non-blocking TCP port fingerprint.
class WifiLanModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override;
    bool wantsRawKeys() const override { return view_ == View::Password; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    enum class View : uint8_t {
        PickAp = 0,
        Password,
        Connecting,
        LanList,
        LanDetail,
    };

    enum class ScanStage : uint8_t {
        Idle = 0,
        ArpSweep,
        MdnsQuery,
        SsdpListen,
        PortProbe,
        Done,
    };

    struct ApChoice {
        char ssid[33];
        int8_t rssi;
        uint8_t auth;
        uint8_t channel;
        bool saved;
    };

    struct LanHost {
        uint8_t ip[4];
        uint8_t mac[6];
        char name[25];
        char modelHint[24];
        char reason[24];
        const char* vendor;
        uint16_t portMask;
        uint16_t mdnsMask;
        DeviceKind kind;
        uint8_t confidence;
        bool isGateway;
    };

    static constexpr int kMaxAps = 12;
    static constexpr int kMaxHosts = 20;

    void startApScan(AppContext& ctx);
    void collectAps(int n);
    void beginConnect(AppContext& ctx, const char* ssid, const char* pass);
    void startLanDiscovery(AppContext& ctx);
    void stopLanDiscovery();
    void stepArpSweep(uint32_t nowMs);
    void stepMdns();
    void stepSsdp(uint32_t nowMs);
    void stepPortProbe(uint32_t nowMs);
    int upsertHost(const uint8_t ip[4], const uint8_t mac[6]);
    void reclassifyHost(int idx, const char* extraText = nullptr);
    void sortHosts();
    void launchFinder(AppContext& ctx);
    void openPasswordFor(const ApChoice& ap, const char* initialPass);

    View view_ = View::PickAp;
    ScanStage stage_ = ScanStage::Idle;
    bool apScanning_ = false;
    bool showPass_ = false;
    bool keepWifiOnExit_ = false;
    bool mdnsStarted_ = false;

    uint32_t stageStartMs_ = 0;
    uint32_t stepMs_ = 0;
    uint8_t subnetPrefix_[3]{};
    uint8_t gatewayIp_[4]{};
    uint8_t selfIp_[4]{};
    uint8_t arpCursor_ = 1;
    uint8_t mdnsIdx_ = 0;

    // Non-blocking TCP port probe state (single host + port cursor, max 3 simultaneous sockets).
    struct ProbeSlot {
        int fd = -1;
        int16_t hostIdx = -1;
        uint16_t portBit = 0;
        uint32_t deadlineMs = 0;
    };
    ProbeSlot probes_[3]{};
    int16_t probeHost_ = 0;
    uint8_t probePortIdx_ = 0;

    char targetSsid_[33]{};
    char passBuf_[65]{};
    uint8_t passLen_ = 0;

    int ssdpFd_ = -1;

    ApChoice aps_[kMaxAps]{};
    uint16_t apCount_ = 0;
    ListWindow apList_{};

    LanHost hosts_[kMaxHosts]{};
    uint16_t hostCount_ = 0;
    ListWindow hostList_{};
};

} // namespace krax
