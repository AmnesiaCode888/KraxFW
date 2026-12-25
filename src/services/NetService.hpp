#pragma once

#include "hal/Hal.hpp"
#include "hal/WifiCredsStore.hpp"
#include <cstddef>
#include <cstdint>
#include <esp_wifi_types.h>

namespace krax {

enum class AppMode : uint8_t {
    Offline = 0, // Radio stays off, no auto-connect, pure local tools
    Online = 1,  // Auto-connects to saved WiFi networks (no account required)
};

enum class NetState : uint8_t {
    OfflineMode = 0,
    Disconnected,
    Connecting,
    Connected,
    WpsListening,
    WpsFailed,
};

// Pure connectivity layer: manages Offline/Online mode, saved WiFi auto-connect,
// WPS Push-Button (passwordless pairing with router), and manual STA joins.
// Intentionally decoupled from CloudService / accounts / UI.
class NetService {
public:
    void begin(Hal& hal);
    void tick(uint32_t nowMs);

    AppMode mode() const { return mode_; }
    bool isOnlineMode() const { return mode_ == AppMode::Online; }
    NetState state() const { return state_; }
    bool isConnected() const { return state_ == NetState::Connected; }
    bool isWpsActive() const { return state_ == NetState::WpsListening; }

    // Switches between Offline (WiFi radio off) and Online (auto-connect enabled).
    void setMode(AppMode mode);

    // Suspend/resume automatic background connection attempts (refcounted lease).
    void suspendAutoConnect(bool suspend);
    bool isAutoConnectSuspended() const { return suspendCount_ > 0; }
    void resetTryIndex() { tryIdx_ = 0; }

    // Non-blocking connect attempts.
    bool connectSaved(uint8_t index);
    bool connectManual(const char* ssid, const char* pass, bool saveNow = true);
    void retryAutoConnect(bool immediate = true);
    void disconnect();
    void abortConnectingForScan();
    void cancelConnect();
    void confirmOnlineConnected();

    // Raw WIFI_EVENT_SCAN_DONE & STA readiness helpers (avoid Arduino WIFI_SCAN_DONE_BIT races).
    static uint32_t currentScanSeq();
    static void clearScanDone();
    static bool isScanDone(uint32_t minSeq, uint8_t& statusOut);
    static uint16_t scanDoneCount();
    static bool waitForStaReady(uint32_t timeoutMs = 800);
    static uint16_t takeScanRecords(wifi_ap_record_t*& outRecords, bool clearAfter = true);
    static void populateArduinoScanCache(const wifi_ap_record_t* recs, uint16_t count);

    // Passwordless WPS Push-Button pairing (ESP32-S3 STA PBC mode).
    bool startWps();
    void cancelWps();

    // Saved pairs CRUD (delegates to WifiCredsStore).
    WifiCredsStore::List loadSaved() const;
    uint8_t savedCount() const { return savedCount_; }
    void refreshSavedCount();
    Error forgetNetwork(const char* ssid);

    // Current connection snapshot (safe fixed buffers, zero heap allocation).
    const char* currentSsid() const { return curSsid_; }
    const char* currentIp() const { return curIp_; }
    const char* statusText() const { return statusText_; }
    int8_t rssi() const { return rssi_; }
    uint8_t lastDisconnectReason() const;
    Error lastSaveError() const { return lastSaveError_; }
    static const char* disconnectReasonText(uint8_t reason);

    // Returns true once whenever connectivity or state visibly changes (for StatusBar redraws).
    bool takeStateChanged();

private:
    static constexpr uint32_t kAutoRetryMs = 12000u;
    static constexpr uint32_t kConnectTimeoutMs = 20000u;
    static constexpr uint32_t kWpsTimeoutMs = 120000u;

    void ensureWifiEvents();
    void configureRadioDefaults() const;
    void stopAnyScan() const;
    bool waitForStaStart(uint32_t timeoutMs) const;
    bool startStaConnect(const char* ssid, const char* pass);
    void persistMode(AppMode mode) const;
    AppMode loadPersistedMode(bool hasSavedWifi) const;
    void setStatus(const char* msg);
    void updateConnectedSnapshot();
    void handleWpsEvents(uint32_t nowMs);

    Hal* hal_ = nullptr;
    AppMode mode_ = AppMode::Offline;
    NetState state_ = NetState::OfflineMode;
    uint8_t savedCount_ = 0;
    uint8_t tryIdx_ = 0;
    uint8_t suspendCount_ = 0;
    uint8_t lastDisconnectReason_ = 0;
    Error lastSaveError_ = Error::None;
    uint32_t lastAttemptMs_ = 0;
    uint32_t connectingSince_ = 0;
    uint32_t lastPollMs_ = 0;
    uint32_t wpsStartMs_ = 0;
    bool eventsRegistered_ = false;
    bool stateChanged_ = false;
    bool manualHold_ = false;
    bool pendingPromoteOnline_ = false;

    char curSsid_[33]{};
    char curIp_[16]{};
    char statusText_[48]{};
    int8_t rssi_ = 0;
};

} // namespace krax
