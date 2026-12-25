#include "NetService.hpp"
#include <Arduino.h>
#include <WiFi.h>
#include <cstdio>
#include <cstring>
#include <esp_event.h>
#include <esp_wifi.h>
#include <esp_wps.h>
#include <freertos/portmacro.h>
#include <new>
#include <nvs.h>

namespace krax {

namespace {

constexpr const char* kNetNs = "krax_net";
constexpr const char* kModeKey = "online";

portMUX_TYPE s_evtMux = portMUX_INITIALIZER_UNLOCKED;
esp_event_handler_instance_t s_wifiEventInst = nullptr;

volatile bool s_staStarted = false;
volatile bool s_staDisconnected = false;
volatile uint8_t s_lastDiscReason = 0;
volatile uint32_t s_assocLeaveSeq = 0;
volatile bool s_driverConnecting = false;
volatile bool s_staSettledForScan = false;

volatile uint32_t s_scanSeq = 0;
volatile bool s_scanDoneFlag = false;
volatile uint8_t s_scanDoneStatus = 0;
volatile uint16_t s_scanDoneCount = 0;

volatile bool s_wpsSuccess = false;
volatile bool s_wpsFailed = false;
volatile bool s_wpsTimeout = false;
volatile bool s_wpsOverlap = false;
volatile bool s_wpsPin = false;
volatile uint8_t s_wpsFailReason = 0;
volatile bool s_wpsHasCreds = false;
volatile char s_wpsSsid[33]{};
volatile char s_wpsPass[65]{};

struct WiFiScanAccessor : public WiFiScanClass {
    static uint16_t cachedCount() { return _scanCount; }
    static const wifi_ap_record_t* cachedRecords() {
        return static_cast<const wifi_ap_record_t*>(_scanResult);
    }
    static void adopt(wifi_ap_record_t* recs, uint16_t count) {
        if (_scanResult) {
            delete[] static_cast<wifi_ap_record_t*>(_scanResult);
        }
        _scanResult = recs;
        _scanCount = count;
    }
};

void onRawWifiEvent(void*, esp_event_base_t eventBase, int32_t eventId, void* eventData) {
    if (eventBase != WIFI_EVENT) return;

    switch (eventId) {
        case WIFI_EVENT_STA_START:
            s_staStarted = true;
            s_staSettledForScan = false;
            break;
        case WIFI_EVENT_STA_STOP:
            s_staStarted = false;
            s_driverConnecting = false;
            s_staSettledForScan = true;
            break;
        case WIFI_EVENT_STA_CONNECTED:
            s_driverConnecting = false;
            break;
        case WIFI_EVENT_STA_DISCONNECTED:
            s_driverConnecting = false;
            if (eventData) {
                const auto* d = static_cast<const wifi_event_sta_disconnected_t*>(eventData);
                const uint8_t r = static_cast<uint8_t>(d->reason);
                portENTER_CRITICAL(&s_evtMux);
                if (r == WIFI_REASON_ASSOC_LEAVE) {
                    s_assocLeaveSeq = s_assocLeaveSeq + 1u;
                    // Never clobber an unconsumed fatal/real disconnect reason with trailing ASSOC_LEAVE.
                    if (!s_staDisconnected || s_lastDiscReason == 0 ||
                        s_lastDiscReason == WIFI_REASON_ASSOC_LEAVE) {
                        s_lastDiscReason = r;
                        s_staDisconnected = true;
                    }
                } else {
                    s_lastDiscReason = r;
                    s_staDisconnected = true;
                    s_staSettledForScan = false;
                }
                portEXIT_CRITICAL(&s_evtMux);
            }
            break;
        case WIFI_EVENT_SCAN_DONE:
            if (eventData) {
                const auto* sd = static_cast<const wifi_event_sta_scan_done_t*>(eventData);
                portENTER_CRITICAL(&s_evtMux);
                s_scanDoneStatus = static_cast<uint8_t>(sd->status);
                s_scanDoneCount = sd->number;
                s_scanDoneFlag = true;
                s_scanSeq = s_scanSeq + 1u;
                portEXIT_CRITICAL(&s_evtMux);
            } else {
                portENTER_CRITICAL(&s_evtMux);
                s_scanDoneStatus = 1u;
                s_scanDoneCount = 0u;
                s_scanDoneFlag = true;
                s_scanSeq = s_scanSeq + 1u;
                portEXIT_CRITICAL(&s_evtMux);
            }
            break;
        case WIFI_EVENT_STA_WPS_ER_SUCCESS:
            if (eventData) {
                const auto* ev = static_cast<const wifi_event_sta_wps_er_success_t*>(eventData);
                if (ev->ap_cred_cnt > 0) {
                    portENTER_CRITICAL(&s_evtMux);
                    for (size_t i = 0; i < 32; ++i) {
                        s_wpsSsid[i] = static_cast<char>(ev->ap_cred[0].ssid[i]);
                    }
                    s_wpsSsid[32] = '\0';
                    for (size_t i = 0; i < 64; ++i) {
                        s_wpsPass[i] = static_cast<char>(ev->ap_cred[0].passphrase[i]);
                    }
                    s_wpsPass[64] = '\0';
                    s_wpsHasCreds = (s_wpsSsid[0] != '\0');
                    portEXIT_CRITICAL(&s_evtMux);
                }
            }
            s_wpsSuccess = true;
            break;
        case WIFI_EVENT_STA_WPS_ER_FAILED:
            if (eventData) {
                s_wpsFailReason = static_cast<uint8_t>(
                    *static_cast<const wifi_event_sta_wps_fail_reason_t*>(eventData));
            } else {
                s_wpsFailReason = 0;
            }
            s_wpsFailed = true;
            break;
        case WIFI_EVENT_STA_WPS_ER_TIMEOUT:
            s_wpsTimeout = true;
            break;
        case WIFI_EVENT_STA_WPS_ER_PBC_OVERLAP:
            s_wpsOverlap = true;
            break;
        case WIFI_EVENT_STA_WPS_ER_PIN:
            s_wpsPin = true;
            break;
        default:
            break;
    }
}

void clearWpsFlags() {
    portENTER_CRITICAL(&s_evtMux);
    s_wpsSuccess = false;
    s_wpsFailed = false;
    s_wpsTimeout = false;
    s_wpsOverlap = false;
    s_wpsPin = false;
    s_wpsFailReason = 0;
    s_wpsHasCreds = false;
    s_wpsSsid[0] = '\0';
    s_wpsPass[0] = '\0';
    portEXIT_CRITICAL(&s_evtMux);
}

void clearDisconnectFlags() {
    portENTER_CRITICAL(&s_evtMux);
    s_staDisconnected = false;
    s_lastDiscReason = 0;
    portEXIT_CRITICAL(&s_evtMux);
}

uint32_t currentAssocLeaveSeq() {
    portENTER_CRITICAL(&s_evtMux);
    const uint32_t seq = s_assocLeaveSeq;
    portEXIT_CRITICAL(&s_evtMux);
    return seq;
}

void waitForAssocLeave(uint32_t prevSeq, uint32_t timeoutMs) {
    const uint32_t start = millis();
    while ((millis() - start) < timeoutMs) {
        if (currentAssocLeaveSeq() != prevSeq) break;
        delay(5);
    }
}

bool isAllHexStr(const char* s) {
    if (!s) return false;
    for (size_t i = 0; s[i] != '\0'; ++i) {
        const char c = s[i];
        const bool ok = (c >= '0' && c <= '9') ||
                        (c >= 'a' && c <= 'f') ||
                        (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

bool ensureRawWifiEvents() {
    if (s_wifiEventInst != nullptr) return true;
    const esp_err_t loopErr = esp_event_loop_create_default();
    if (loopErr != ESP_OK && loopErr != ESP_ERR_INVALID_STATE) {
        return false;
    }
    return esp_event_handler_instance_register(
               WIFI_EVENT, ESP_EVENT_ANY_ID, &onRawWifiEvent, nullptr, &s_wifiEventInst) == ESP_OK;
}

bool isFatalDisconnectReason(uint8_t reason) {
    switch (reason) {
        case WIFI_REASON_AUTH_EXPIRE:
        case WIFI_REASON_AUTH_LEAVE:
        case WIFI_REASON_ASSOC_EXPIRE:
        case WIFI_REASON_ASSOC_TOOMANY:
        case WIFI_REASON_NOT_AUTHED:
        case WIFI_REASON_NOT_ASSOCED:
        case WIFI_REASON_ASSOC_NOT_AUTHED:
        case WIFI_REASON_IE_INVALID:
        case WIFI_REASON_MIC_FAILURE:
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_GROUP_KEY_UPDATE_TIMEOUT:
        case WIFI_REASON_IE_IN_4WAY_DIFFERS:
        case WIFI_REASON_GROUP_CIPHER_INVALID:
        case WIFI_REASON_PAIRWISE_CIPHER_INVALID:
        case WIFI_REASON_AKMP_INVALID:
        case WIFI_REASON_UNSUPP_RSN_IE_VERSION:
        case WIFI_REASON_INVALID_RSN_IE_CAP:
        case WIFI_REASON_802_1X_AUTH_FAILED:
        case WIFI_REASON_CIPHER_SUITE_REJECTED:
        case WIFI_REASON_BAD_CIPHER_OR_AKM:
        case WIFI_REASON_NOT_AUTHORIZED_THIS_LOCATION:
        case WIFI_REASON_TIMEOUT:
        case WIFI_REASON_INVALID_PMKID:
        case WIFI_REASON_BEACON_TIMEOUT:
        case WIFI_REASON_NO_AP_FOUND:
        case WIFI_REASON_AUTH_FAIL:
        case WIFI_REASON_ASSOC_FAIL:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_CONNECTION_FAIL:
        case 210: // NO_AP_FOUND_W_COMPATIBLE_SECURITY
        case 211: // NO_AP_FOUND_IN_AUTHMODE_THRESHOLD
        case 212: // NO_AP_FOUND_IN_RSSI_THRESHOLD
            return true;
        default:
            return false;
    }
}

} // namespace

const char* NetService::disconnectReasonText(uint8_t reason) {
    switch (reason) {
        case WIFI_REASON_NO_AP_FOUND:               return "AP not found";
        case WIFI_REASON_AUTH_FAIL:                 return "Wrong password";
        case WIFI_REASON_AUTH_EXPIRE:               return "Auth expired";
        case WIFI_REASON_AUTH_LEAVE:                return "Auth left";
        case WIFI_REASON_NOT_AUTHED:                return "Not authed";
        case WIFI_REASON_NOT_ASSOCED:               return "Not assoced";
        case WIFI_REASON_ASSOC_NOT_AUTHED:          return "Assoc not authed";
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT:         return "Wrong pass / timeout";
        case WIFI_REASON_GROUP_KEY_UPDATE_TIMEOUT:  return "Key update timeout";
        case WIFI_REASON_IE_INVALID:                return "Invalid IE";
        case WIFI_REASON_IE_IN_4WAY_DIFFERS:        return "4-way IE mismatch";
        case WIFI_REASON_AKMP_INVALID:              return "AKMP invalid";
        case WIFI_REASON_UNSUPP_RSN_IE_VERSION:     return "Unsupported RSN";
        case WIFI_REASON_INVALID_RSN_IE_CAP:        return "Invalid RSN cap";
        case WIFI_REASON_INVALID_PMKID:             return "Invalid PMKID";
        case WIFI_REASON_802_1X_AUTH_FAILED:        return "802.1X unsupported";
        case WIFI_REASON_NOT_AUTHORIZED_THIS_LOCATION: return "Not authorized";
        case WIFI_REASON_TIMEOUT:                   return "Auth timeout";
        case WIFI_REASON_ASSOC_FAIL:                return "Assoc failed";
        case WIFI_REASON_ASSOC_EXPIRE:              return "Assoc expired";
        case WIFI_REASON_ASSOC_TOOMANY:             return "AP full";
        case WIFI_REASON_BEACON_TIMEOUT:            return "Signal lost";
        case WIFI_REASON_CONNECTION_FAIL:           return "Connect failed";
        case WIFI_REASON_MIC_FAILURE:               return "Wrong pass (MIC)";
        case WIFI_REASON_GROUP_CIPHER_INVALID:      return "Group cipher err";
        case WIFI_REASON_PAIRWISE_CIPHER_INVALID:   return "Pair cipher err";
        case WIFI_REASON_CIPHER_SUITE_REJECTED:
        case WIFI_REASON_BAD_CIPHER_OR_AKM:         return "Security mismatch";
        case 210:                                   return "Security mismatch";
        case 211:                                   return "Auth mode blocked";
        case 212:                                   return "Signal too weak";
        case WIFI_REASON_ASSOC_LEAVE:               return "Disconnected";
        case 0:                                     return "";
        default:                                    return "Link failed";
    }
}

uint32_t NetService::currentScanSeq() {
    ensureRawWifiEvents();
    portENTER_CRITICAL(&s_evtMux);
    const uint32_t seq = s_scanSeq;
    portEXIT_CRITICAL(&s_evtMux);
    return seq;
}

void NetService::clearScanDone() {
    ensureRawWifiEvents();
    portENTER_CRITICAL(&s_evtMux);
    s_scanDoneFlag = false;
    s_scanDoneStatus = 0;
    s_scanDoneCount = 0;
    portEXIT_CRITICAL(&s_evtMux);
}

bool NetService::isScanDone(uint32_t minSeq, uint8_t& statusOut) {
    portENTER_CRITICAL(&s_evtMux);
    const bool done = s_scanDoneFlag && (static_cast<int32_t>(s_scanSeq - minSeq) >= 0);
    if (done) {
        statusOut = s_scanDoneStatus;
    }
    portEXIT_CRITICAL(&s_evtMux);
    return done;
}

uint16_t NetService::scanDoneCount() {
    portENTER_CRITICAL(&s_evtMux);
    const uint16_t cnt = s_scanDoneCount;
    portEXIT_CRITICAL(&s_evtMux);
    return cnt;
}

bool NetService::waitForStaReady(uint32_t timeoutMs) {
    ensureRawWifiEvents();
    const uint32_t start = millis();
    for (;;) {
        const wifi_mode_t m = WiFi.getMode();
        const bool staMode = (m == WIFI_STA || m == WIFI_AP_STA);
        const bool started = s_staStarted ||
                             ((WiFiGenericClass::getStatusBits() & STA_STARTED_BIT) != 0);
        if (staMode && started) return true;
        if ((millis() - start) >= timeoutMs) return false;
        delay(10);
    }
}

uint16_t NetService::takeScanRecords(wifi_ap_record_t*& outRecords, bool clearAfter) {
    outRecords = nullptr;

    uint16_t apNum = 0;
    if (esp_wifi_scan_get_ap_num(&apNum) == ESP_OK && apNum > 0) {
        auto* recs = new (std::nothrow) wifi_ap_record_t[apNum];
        if (!recs) {
            esp_wifi_clear_ap_list();
            if (clearAfter) WiFi.scanDelete();
            return 0;
        }
        uint16_t got = apNum;
        if (esp_wifi_scan_get_ap_records(&got, recs) == ESP_OK && got > 0) {
            outRecords = recs;
            if (clearAfter) {
                WiFi.scanDelete();
                esp_wifi_clear_ap_list();
            }
            return got;
        }
        delete[] recs;
    }

    // Fallback when Arduino's _arduino_event_task already drained IDF into WiFiScanClass.
    const uint16_t doneCount = scanDoneCount();
    const uint16_t cachedCnt = WiFiScanAccessor::cachedCount();
    const wifi_ap_record_t* cachedPtr = WiFiScanAccessor::cachedRecords();
    if (doneCount > 0 && cachedCnt > 0 && cachedPtr != nullptr) {
        auto* recs = new (std::nothrow) wifi_ap_record_t[cachedCnt];
        if (recs) {
            memcpy(recs, cachedPtr, static_cast<size_t>(cachedCnt) * sizeof(wifi_ap_record_t));
            outRecords = recs;
            if (clearAfter) {
                WiFi.scanDelete();
                esp_wifi_clear_ap_list();
            }
            return cachedCnt;
        }
    }

    if (clearAfter) {
        WiFi.scanDelete();
        esp_wifi_clear_ap_list();
    }
    return 0;
}

void NetService::populateArduinoScanCache(const wifi_ap_record_t* recs, uint16_t count) {
    if (!recs || count == 0) return;
    auto* copy = new (std::nothrow) wifi_ap_record_t[count];
    if (!copy) return;
    memcpy(copy, recs, static_cast<size_t>(count) * sizeof(wifi_ap_record_t));
    WiFiScanAccessor::adopt(copy, count);
}

void NetService::configureRadioDefaults() const {
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    WiFi.setSleep(false);
    WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
}

void NetService::stopAnyScan() const {
    if (WiFi.getMode() != WIFI_OFF) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
    }
    WiFi.scanDelete();
}

bool NetService::waitForStaStart(uint32_t timeoutMs) const {
    return waitForStaReady(timeoutMs);
}

bool NetService::startStaConnect(const char* ssid, const char* pass) {
    if (!ssid || !ssid[0] || strlen(ssid) > 32) {
        setStatus("Invalid SSID");
        stateChanged_ = true;
        return false;
    }
    const char* effPass = pass ? pass : "";
    const size_t passLen = strlen(effPass);
    const bool passOk = (passLen == 0) ||
                        (passLen >= 8 && passLen <= 63) ||
                        (passLen == 64 && isAllHexStr(effPass));
    if (!passOk) {
        setStatus(passLen > 64 ? "Password too long" : "Pass: 8-63 chars or 64 hex");
        stateChanged_ = true;
        return false;
    }

    ensureWifiEvents();
    configureRadioDefaults();

    if (!WiFi.mode(WIFI_STA)) {
        setStatus("WiFi unavailable");
        stateChanged_ = true;
        return false;
    }
    if (!waitForStaReady(800u)) {
        setStatus("WiFi STA not ready");
        stateChanged_ = true;
        return false;
    }

    const uint32_t leaveSeq = currentAssocLeaveSeq();
    const bool wasActive = (state_ == NetState::Connecting || state_ == NetState::Connected ||
                            s_driverConnecting || WiFi.status() == WL_CONNECTED ||
                            WiFi.status() == WL_IDLE_STATUS);
    esp_wifi_disconnect();
    if (wasActive) {
        waitForAssocLeave(leaveSeq, 50u);
    } else {
        delay(15);
    }
    clearDisconnectFlags();
    lastDisconnectReason_ = 0;

    // Reset Arduino's stale WL_* status before starting a fresh attempt.
    WiFiSTAClass::_setStatus(WL_DISCONNECTED);
    WiFi.setMinSecurity(passLen == 0 ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

    s_driverConnecting = true;
    s_staSettledForScan = false;
    connectingSince_ = millis();
    const wl_status_t beg = WiFi.begin(ssid, passLen > 0 ? effPass : nullptr);
    if (beg == WL_CONNECT_FAILED) {
        s_driverConnecting = false;
        connectingSince_ = 0;
        setStatus("Connect start err");
        stateChanged_ = true;
        return false;
    }
    return true;
}

void NetService::ensureWifiEvents() {
    if (eventsRegistered_) return;
    if (ensureRawWifiEvents()) {
        eventsRegistered_ = true;
    }
}

AppMode NetService::loadPersistedMode(bool hasSavedWifi) const {
    nvs_handle_t h = 0;
    if (nvs_open(kNetNs, NVS_READONLY, &h) != ESP_OK) {
        return hasSavedWifi ? AppMode::Online : AppMode::Offline;
    }
    uint8_t val = hasSavedWifi ? 1u : 0u;
    nvs_get_u8(h, kModeKey, &val);
    nvs_close(h);
    return val ? AppMode::Online : AppMode::Offline;
}

void NetService::persistMode(AppMode mode) const {
    nvs_handle_t h = 0;
    if (nvs_open(kNetNs, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_u8(h, kModeKey, mode == AppMode::Online ? 1u : 0u);
    nvs_commit(h);
    nvs_close(h);
}

void NetService::setStatus(const char* msg) {
    if (!msg) return;
    snprintf(statusText_, sizeof(statusText_), "%s", msg);
}

uint8_t NetService::lastDisconnectReason() const {
    const uint8_t live = static_cast<uint8_t>(s_lastDiscReason);
    return lastDisconnectReason_ ? lastDisconnectReason_ : live;
}

void NetService::suspendAutoConnect(bool suspend) {
    if (suspend) {
        if (suspendCount_ < 255u) ++suspendCount_;
    } else if (suspendCount_ > 0) {
        --suspendCount_;
    }
}

void NetService::refreshSavedCount() {
    if (!hal_) {
        savedCount_ = 0;
        return;
    }
    const auto res = hal_->wifiCreds.load();
    savedCount_ = res.ok() ? res.value.count : 0;
}

WifiCredsStore::List NetService::loadSaved() const {
    if (!hal_) return WifiCredsStore::List{};
    const auto res = hal_->wifiCreds.load();
    return res.ok() ? res.value : WifiCredsStore::List{};
}

void NetService::updateConnectedSnapshot() {
    if (WiFi.status() == WL_CONNECTED) {
        const String s = WiFi.SSID();
        snprintf(curSsid_, sizeof(curSsid_), "%s", s.c_str());
        const IPAddress ip = WiFi.localIP();
        snprintf(curIp_, sizeof(curIp_), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        rssi_ = static_cast<int8_t>(WiFi.RSSI());
    } else {
        curSsid_[0] = '\0';
        curIp_[0] = '\0';
        rssi_ = 0;
    }
}

void NetService::begin(Hal& hal) {
    hal_ = &hal;
    configureRadioDefaults();
    ensureWifiEvents();
    refreshSavedCount();
    mode_ = loadPersistedMode(savedCount_ > 0);
    manualHold_ = false;
    pendingPromoteOnline_ = false;
    suspendCount_ = 0;
    lastDisconnectReason_ = 0;
    lastSaveError_ = Error::None;
    clearDisconnectFlags();
    tryIdx_ = 0;
    lastAttemptMs_ = 0;
    connectingSince_ = 0;
    lastPollMs_ = millis();

    if (mode_ == AppMode::Offline) {
        state_ = NetState::OfflineMode;
        setStatus("Offline mode");
        return;
    }

    if (savedCount_ > 0) {
        state_ = NetState::Disconnected;
        setStatus("Auto-connecting...");
        retryAutoConnect(true);
    } else {
        state_ = NetState::Disconnected;
        setStatus("No saved WiFi");
    }
}

void NetService::setMode(AppMode mode) {
    if (mode == mode_ && (mode != AppMode::Offline || state_ == NetState::OfflineMode)) return;
    mode_ = mode;
    persistMode(mode);
    stateChanged_ = true;
    manualHold_ = false;
    pendingPromoteOnline_ = false;
    connectingSince_ = 0;

    if (mode == AppMode::Offline) {
        cancelWps();
        stopAnyScan();
        WiFi.disconnect(false, false);
        WiFiSTAClass::_setStatus(WL_NO_SHIELD);
        WiFi.mode(WIFI_OFF);
        updateConnectedSnapshot();
        clearDisconnectFlags();
        lastDisconnectReason_ = 0;
        s_driverConnecting = false;
        s_staSettledForScan = true;
        state_ = NetState::OfflineMode;
        setStatus("Offline mode");
        return;
    }

    // Online mode enabled
    refreshSavedCount();
    tryIdx_ = 0;
    state_ = NetState::Disconnected;

    // Never tear down active SoftAP Web Portal or suspended foreground WiFi tool.
    const wifi_mode_t wm = WiFi.getMode();
    if (wm == WIFI_AP || wm == WIFI_AP_STA || suspendCount_ > 0) {
        setStatus(savedCount_ > 0 ? "Saved; exit AP to join" : "No saved WiFi");
        return;
    }

    if (savedCount_ > 0) {
        retryAutoConnect(true);
    } else {
        setStatus("No saved WiFi");
    }
}

bool NetService::connectSaved(uint8_t index) {
    if (!hal_) return false;
    const auto saved = loadSaved();
    if (index >= saved.count || !saved.entries[index].ssid[0]) return false;
    if (mode_ != AppMode::Online) {
        mode_ = AppMode::Online;
        persistMode(mode_);
    }
    pendingPromoteOnline_ = false;
    ensureWifiEvents();
    configureRadioDefaults();
    cancelWps();
    stopAnyScan();
    manualHold_ = true;
    lastSaveError_ = Error::None;

    const auto& c = saved.entries[index];
    if (!startStaConnect(c.ssid, c.password)) {
        manualHold_ = false;
        connectingSince_ = 0;
        state_ = NetState::Disconnected;
        return false;
    }

    snprintf(curSsid_, sizeof(curSsid_), "%s", c.ssid);
    curIp_[0] = '\0';
    state_ = NetState::Connecting;
    lastAttemptMs_ = connectingSince_;
    char msg[48]{};
    snprintf(msg, sizeof(msg), "Joining %.32s", c.ssid);
    setStatus(msg);
    stateChanged_ = true;
    return true;
}

bool NetService::connectManual(const char* ssid, const char* pass, bool saveNow) {
    lastSaveError_ = Error::None;
    if (!hal_ || !ssid || !ssid[0] || strlen(ssid) > 32) {
        lastSaveError_ = Error::InvalidArg;
        setStatus("Invalid SSID");
        stateChanged_ = true;
        return false;
    }
    const char* effPass = pass ? pass : "";
    const size_t passLen = strlen(effPass);
    const bool passOk = (passLen == 0) ||
                        (passLen >= 8 && passLen <= 63) ||
                        (passLen == 64 && isAllHexStr(effPass));
    if (!passOk) {
        lastSaveError_ = Error::InvalidArg;
        setStatus(passLen > 64 ? "Password too long" : "Pass: 8-63 chars or 64 hex");
        stateChanged_ = true;
        return false;
    }

    if (saveNow) {
        const Error err = hal_->wifiCreds.upsert(ssid, effPass);
        lastSaveError_ = err;
        if (err != Error::None) {
            setStatus(err == Error::NoSpace ? "NVS storage full" : "WiFi save failed");
            stateChanged_ = true;
            return false;
        }
        refreshSavedCount();
        tryIdx_ = 0;
        if (mode_ != AppMode::Online) {
            mode_ = AppMode::Online;
            persistMode(mode_);
        }
        pendingPromoteOnline_ = false;
    } else {
        // Preserve AppMode::Offline until association actually succeeds.
        pendingPromoteOnline_ = (mode_ == AppMode::Offline);
    }

    ensureWifiEvents();
    configureRadioDefaults();
    cancelWps();
    stopAnyScan();
    manualHold_ = true;

    if (!startStaConnect(ssid, effPass)) {
        manualHold_ = false;
        pendingPromoteOnline_ = false;
        connectingSince_ = 0;
        state_ = (mode_ == AppMode::Offline) ? NetState::OfflineMode : NetState::Disconnected;
        return false;
    }

    snprintf(curSsid_, sizeof(curSsid_), "%s", ssid);
    curIp_[0] = '\0';
    state_ = NetState::Connecting;
    lastAttemptMs_ = connectingSince_;
    char msg[48]{};
    snprintf(msg, sizeof(msg), "Joining %.32s", ssid);
    setStatus(msg);
    stateChanged_ = true;
    return true;
}

void NetService::retryAutoConnect(bool immediate) {
    if (!hal_ || mode_ != AppMode::Online) return;
    if (suspendCount_ > 0) return;
    if (state_ == NetState::WpsListening) return;
    const wifi_mode_t wm = WiFi.getMode();
    if (wm == WIFI_AP || wm == WIFI_AP_STA) return;
    if (WiFi.status() == WL_CONNECTED) return;

    const uint32_t now = millis();
    if (!immediate && (now - lastAttemptMs_) < kAutoRetryMs) return;

    const auto saved = loadSaved();
    savedCount_ = saved.count;
    if (saved.count == 0) {
        state_ = NetState::Disconnected;
        setStatus("No saved WiFi");
        return;
    }

    if (tryIdx_ >= saved.count) tryIdx_ = 0;
    const auto& cred = saved.entries[tryIdx_];
    tryIdx_ = static_cast<uint8_t>((tryIdx_ + 1u) % saved.count);

    ensureWifiEvents();
    configureRadioDefaults();
    stopAnyScan();
    manualHold_ = false;
    if (!startStaConnect(cred.ssid, cred.password)) {
        state_ = NetState::Disconnected;
        lastAttemptMs_ = now;
        return;
    }

    snprintf(curSsid_, sizeof(curSsid_), "%s", cred.ssid);
    curIp_[0] = '\0';
    state_ = NetState::Connecting;
    lastAttemptMs_ = connectingSince_ ? connectingSince_ : now;
    char msg[48]{};
    snprintf(msg, sizeof(msg), "Joining %.32s", cred.ssid);
    setStatus(msg);
    stateChanged_ = true;
}

void NetService::disconnect() {
    cancelWps();
    stopAnyScan();
    const uint32_t leaveSeq = currentAssocLeaveSeq();
    esp_wifi_disconnect();
    if (state_ == NetState::Connecting || state_ == NetState::Connected || WiFi.status() == WL_CONNECTED) {
        waitForAssocLeave(leaveSeq, 40u);
    }
    WiFiSTAClass::_setStatus(WL_DISCONNECTED);
    s_driverConnecting = false;
    s_staSettledForScan = true;
    pendingPromoteOnline_ = false;
    connectingSince_ = 0;
    manualHold_ = false;
    updateConnectedSnapshot();
    clearDisconnectFlags();
    lastDisconnectReason_ = 0;
    if (mode_ == AppMode::Offline) {
        state_ = NetState::OfflineMode;
        setStatus("Offline mode");
    } else {
        state_ = NetState::Disconnected;
        setStatus("Disconnected");
    }
    stateChanged_ = true;
}

void NetService::abortConnectingForScan() {
    cancelWps();
    const wifi_mode_t wm = WiFi.getMode();
    const bool staActive = (wm == WIFI_STA || wm == WIFI_AP_STA);
    const bool connected = (WiFi.status() == WL_CONNECTED);
    if (state_ == NetState::Connecting || (staActive && !connected)) {
        const bool needWait = (state_ == NetState::Connecting ||
                               s_driverConnecting ||
                               !s_staSettledForScan ||
                               WiFi.status() == WL_IDLE_STATUS);
        const uint32_t leaveSeq = currentAssocLeaveSeq();
        esp_wifi_disconnect();
        if (needWait) {
            waitForAssocLeave(leaveSeq, 40u);
        }
        s_driverConnecting = false;
        s_staSettledForScan = true;
        clearDisconnectFlags();
        lastDisconnectReason_ = 0;
        if (!connected) {
            WiFiSTAClass::_setStatus(WL_DISCONNECTED);
            curSsid_[0] = '\0';
            curIp_[0] = '\0';
            rssi_ = 0;
        }
        pendingPromoteOnline_ = false;
        connectingSince_ = 0;
        manualHold_ = false;
        if (mode_ == AppMode::Offline) {
            state_ = NetState::OfflineMode;
            setStatus("Offline mode");
        } else {
            state_ = NetState::Disconnected;
            setStatus(savedCount_ == 0 ? "No saved WiFi" : "Disconnected");
        }
        stateChanged_ = true;
    }
}

void NetService::cancelConnect() {
    cancelWps();
    const wifi_mode_t wm = WiFi.getMode();
    const bool staActive = (wm == WIFI_STA || wm == WIFI_AP_STA);
    const bool connected = (WiFi.status() == WL_CONNECTED);
    if (state_ == NetState::Connecting || (staActive && !connected)) {
        const uint32_t leaveSeq = currentAssocLeaveSeq();
        esp_wifi_disconnect();
        waitForAssocLeave(leaveSeq, 40u);
        s_driverConnecting = false;
        s_staSettledForScan = true;
        clearDisconnectFlags();
        lastDisconnectReason_ = 0;
        if (!connected) {
            WiFiSTAClass::_setStatus(WL_DISCONNECTED);
        }
    }
    pendingPromoteOnline_ = false;
    connectingSince_ = 0;
    manualHold_ = false;
    if (!connected) {
        curSsid_[0] = '\0';
        curIp_[0] = '\0';
        rssi_ = 0;
    }
    if (mode_ == AppMode::Offline) {
        state_ = NetState::OfflineMode;
        setStatus("Offline mode");
    } else if (!connected) {
        state_ = NetState::Disconnected;
        setStatus(savedCount_ == 0 ? "No saved WiFi" : "Cancelled");
    }
    stateChanged_ = true;
}

void NetService::confirmOnlineConnected() {
    if (WiFi.status() != WL_CONNECTED) return;
    if (pendingPromoteOnline_ || mode_ != AppMode::Online) {
        pendingPromoteOnline_ = false;
        mode_ = AppMode::Online;
        persistMode(AppMode::Online);
    }
    updateConnectedSnapshot();
    clearDisconnectFlags();
    lastDisconnectReason_ = 0;
    connectingSince_ = 0;
    manualHold_ = false;
    s_driverConnecting = false;
    refreshSavedCount();
    resetTryIndex();
    if (state_ != NetState::Connected) {
        state_ = NetState::Connected;
        setStatus("Internet ready");
        stateChanged_ = true;
    }
}

bool NetService::startWps() {
    ensureWifiEvents();
    configureRadioDefaults();
    if (mode_ != AppMode::Online) {
        mode_ = AppMode::Online;
        persistMode(mode_);
    }
    cancelWps();
    clearWpsFlags();
    clearDisconnectFlags();
    lastDisconnectReason_ = 0;

    stopAnyScan();
    WiFi.mode(WIFI_STA);
    waitForStaStart(1500u);
    WiFi.disconnect(false, false);
    delay(50);

    esp_wps_config_t cfg = WPS_CONFIG_INIT_DEFAULT(WPS_TYPE_PBC);
    snprintf(cfg.factory_info.manufacturer, sizeof(cfg.factory_info.manufacturer), "KraxFW");
    snprintf(cfg.factory_info.model_number, sizeof(cfg.factory_info.model_number), "ADV");
    snprintf(cfg.factory_info.model_name, sizeof(cfg.factory_info.model_name), "Cardputer-Adv");
    snprintf(cfg.factory_info.device_name, sizeof(cfg.factory_info.device_name), "KraxFW");

    const esp_err_t enErr = esp_wifi_wps_enable(&cfg);
    if (enErr != ESP_OK) {
        char msg[48]{};
        snprintf(msg, sizeof(msg), "WPS enable err 0x%x", static_cast<unsigned>(enErr));
        state_ = NetState::WpsFailed;
        setStatus(msg);
        stateChanged_ = true;
        return false;
    }
    const esp_err_t stErr = esp_wifi_wps_start(0);
    if (stErr != ESP_OK) {
        esp_wifi_wps_disable();
        char msg[48]{};
        snprintf(msg, sizeof(msg), "WPS start err 0x%x", static_cast<unsigned>(stErr));
        state_ = NetState::WpsFailed;
        setStatus(msg);
        stateChanged_ = true;
        return false;
    }

    state_ = NetState::WpsListening;
    wpsStartMs_ = millis();
    setStatus("Press WPS on router");
    stateChanged_ = true;
    return true;
}

void NetService::cancelWps() {
    if (state_ == NetState::WpsListening) {
        esp_wifi_wps_disable();
        clearWpsFlags();
        state_ = (WiFi.status() == WL_CONNECTED) ? NetState::Connected : NetState::Disconnected;
        stateChanged_ = true;
    }
}

Error NetService::forgetNetwork(const char* ssid) {
    if (!hal_ || !ssid || !ssid[0]) return Error::InvalidArg;
    const Error err = hal_->wifiCreds.remove(ssid);
    refreshSavedCount();
    stateChanged_ = true;
    return err;
}

void NetService::handleWpsEvents(uint32_t nowMs) {
    if (state_ != NetState::WpsListening) return;

    if (s_wpsSuccess) {
        char ssid[33]{};
        char pass[65]{};
        bool hasCreds = false;
        portENTER_CRITICAL(&s_evtMux);
        hasCreds = s_wpsHasCreds;
        if (hasCreds) {
            for (size_t i = 0; i < 33; ++i) ssid[i] = s_wpsSsid[i];
            for (size_t i = 0; i < 65; ++i) pass[i] = s_wpsPass[i];
            ssid[32] = '\0';
            pass[64] = '\0';
        }
        portEXIT_CRITICAL(&s_evtMux);

        clearWpsFlags();
        esp_wifi_wps_disable();
        manualHold_ = false;
        clearDisconnectFlags();
        lastDisconnectReason_ = 0;

        // Fall back to driver STA config only when event payload omitted credentials.
        if (!hasCreds || !ssid[0]) {
            wifi_config_t conf{};
            if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0] != 0) {
                memcpy(ssid, conf.sta.ssid, 32);
                memcpy(pass, conf.sta.password, 64);
                ssid[32] = '\0';
                pass[64] = '\0';
            }
        }

        if (ssid[0]) {
            Error saveErr = Error::None;
            if (hal_) {
                saveErr = hal_->wifiCreds.upsert(ssid, pass);
                lastSaveError_ = saveErr;
                if (saveErr == Error::None) {
                    refreshSavedCount();
                    tryIdx_ = 0;
                }
            }
            snprintf(curSsid_, sizeof(curSsid_), "%s", ssid);
            curIp_[0] = '\0';
            setStatus(saveErr == Error::None
                          ? "WPS paired! Joining"
                          : (saveErr == Error::NoSpace ? "WPS OK, NVS full" : "WPS OK, save err"));
            WiFiSTAClass::_setStatus(WL_DISCONNECTED);
            s_driverConnecting = true;
            s_staSettledForScan = false;
            if (pass[0]) {
                WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
                WiFi.begin(ssid, pass);
            } else {
                WiFi.setMinSecurity(WIFI_AUTH_OPEN);
                WiFi.begin(ssid);
            }
        } else {
            WiFiSTAClass::_setStatus(WL_DISCONNECTED);
            s_driverConnecting = true;
            s_staSettledForScan = false;
            WiFi.begin();
            setStatus("WPS OK, joining...");
        }
        state_ = NetState::Connecting;
        connectingSince_ = nowMs;
        lastAttemptMs_ = nowMs;
        stateChanged_ = true;
        return;
    }

    if (s_wpsOverlap) {
        clearWpsFlags();
        esp_wifi_wps_disable();
        state_ = NetState::WpsFailed;
        setStatus("WPS overlap, retry");
        stateChanged_ = true;
        return;
    }

    if (s_wpsPin) {
        clearWpsFlags();
        esp_wifi_wps_disable();
        state_ = NetState::WpsFailed;
        setStatus("WPS PIN unsupported");
        stateChanged_ = true;
        return;
    }

    if (s_wpsFailed) {
        const uint8_t reason = s_wpsFailReason;
        clearWpsFlags();
        esp_wifi_wps_disable();
        char msg[48]{};
        snprintf(msg, sizeof(msg), "WPS failed (r=%u)", static_cast<unsigned>(reason));
        state_ = NetState::WpsFailed;
        setStatus(msg);
        stateChanged_ = true;
        return;
    }

    if (s_wpsTimeout || (nowMs - wpsStartMs_) >= kWpsTimeoutMs) {
        clearWpsFlags();
        esp_wifi_wps_disable();
        state_ = NetState::WpsFailed;
        setStatus("WPS timeout (120s)");
        stateChanged_ = true;
    }
}

void NetService::tick(uint32_t nowMs) {
    if (!hal_) return;

    if (state_ == NetState::WpsListening) {
        if (suspendCount_ == 0) handleWpsEvents(nowMs);
        return;
    }

    const uint32_t interval = (state_ == NetState::Connecting) ? 250u : 1000u;
    if ((nowMs - lastPollMs_) < interval) return;
    lastPollMs_ = nowMs;

    if (mode_ == AppMode::Offline && !pendingPromoteOnline_) {
        if (state_ != NetState::OfflineMode) {
            state_ = NetState::OfflineMode;
            setStatus("Offline mode");
            stateChanged_ = true;
        }
        return;
    }

    // Do not interrupt SoftAP Web Portal if active
    const wifi_mode_t wm = WiFi.getMode();
    if (wm == WIFI_AP || wm == WIFI_AP_STA) return;

    const wl_status_t ws = WiFi.status();
    if (ws == WL_CONNECTED) {
        if (pendingPromoteOnline_) {
            pendingPromoteOnline_ = false;
            mode_ = AppMode::Online;
            persistMode(AppMode::Online);
        }
        if (state_ != NetState::Connected) {
            updateConnectedSnapshot();
            clearDisconnectFlags();
            lastDisconnectReason_ = 0;
            connectingSince_ = 0;
            s_driverConnecting = false;
            state_ = NetState::Connected;
            manualHold_ = false;
            setStatus("Internet ready");
            stateChanged_ = true;
        } else {
            rssi_ = static_cast<int8_t>(WiFi.RSSI());
        }
        return;
    }

    // Capture asynchronous disconnect reason from raw WIFI_EVENT callback.
    bool gotDisc = false;
    uint8_t reason = 0;
    portENTER_CRITICAL(&s_evtMux);
    if (s_staDisconnected) {
        gotDisc = true;
        reason = static_cast<uint8_t>(s_lastDiscReason);
        s_staDisconnected = false;
    }
    portEXIT_CRITICAL(&s_evtMux);

    if (gotDisc) {
        const bool transientSelfDisc =
            (reason == WIFI_REASON_ASSOC_LEAVE) &&
            (connectingSince_ != 0 && (nowMs - connectingSince_) < 1500u);
        if (transientSelfDisc) {
            // Ignore self-initiated disconnect from reset immediately before connect.
        } else if (state_ == NetState::Connecting && isFatalDisconnectReason(reason)) {
            esp_wifi_disconnect(); // Abort any Arduino first_connect background retry.
            s_driverConnecting = false;
            lastDisconnectReason_ = reason;
            char msg[48]{};
            snprintf(msg, sizeof(msg), "%s (%u)",
                     disconnectReasonText(reason), static_cast<unsigned>(reason));
            setStatus(msg);
            state_ = NetState::Disconnected;
            connectingSince_ = 0;
            lastAttemptMs_ = nowMs;
            manualHold_ = false; // allow auto-retry after backoff
            pendingPromoteOnline_ = false;
            stateChanged_ = true;
            return;
        } else if (reason != 0 && reason != WIFI_REASON_ASSOC_LEAVE) {
            lastDisconnectReason_ = reason;
        }
    }

    // Disconnected while Online mode is enabled
    const uint32_t connElapsed = connectingSince_ ? (nowMs - connectingSince_) : (nowMs - lastAttemptMs_);
    if (state_ == NetState::Connected) {
        updateConnectedSnapshot();
        state_ = NetState::Disconnected;
        connectingSince_ = 0;
        if (lastDisconnectReason_ != 0) {
            char msg[48]{};
            snprintf(msg, sizeof(msg), "%s (%u)",
                     disconnectReasonText(lastDisconnectReason_),
                     static_cast<unsigned>(lastDisconnectReason_));
            setStatus(msg);
        } else {
            setStatus("WiFi lost");
        }
        lastAttemptMs_ = nowMs;
        stateChanged_ = true;
    } else if (state_ == NetState::Connecting && connElapsed >= kConnectTimeoutMs) {
        esp_wifi_disconnect();
        s_driverConnecting = false;
        state_ = NetState::Disconnected;
        connectingSince_ = 0;
        lastAttemptMs_ = nowMs;
        manualHold_ = false; // never permanently wedge auto-connect after a timeout
        pendingPromoteOnline_ = false;
        if (lastDisconnectReason_ != 0) {
            char msg[48]{};
            snprintf(msg, sizeof(msg), "%s (%u)",
                     disconnectReasonText(lastDisconnectReason_),
                     static_cast<unsigned>(lastDisconnectReason_));
            setStatus(msg);
        } else {
            setStatus("Connect timeout");
        }
        stateChanged_ = true;
    } else if (mode_ == AppMode::Online && state_ == NetState::Disconnected && !manualHold_ &&
               suspendCount_ == 0 && savedCount_ > 0 && (nowMs - lastAttemptMs_) >= kAutoRetryMs) {
        retryAutoConnect(true);
    }
}

bool NetService::takeStateChanged() {
    const bool v = stateChanged_;
    stateChanged_ = false;
    return v;
}

} // namespace krax
