#include "WifiLanModule.hpp"
#include "core/AnimMath.hpp"
#include "core/FinderModel.hpp"
#include "services/ServiceHub.hpp"
#include <WiFi.h>
#include <cstdio>
#include <cstring>
#include <esp_wifi.h>

namespace krax {

namespace {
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

bool isValidPassLen(const char* pass) {
    if (!pass) return true;
    const size_t len = strlen(pass);
    return (len == 0) || (len >= 8 && len <= 63) || (len == 64 && isAllHexStr(pass));
}
} // namespace

const char* WifiLanModule::screenTitle() const {
    switch (view_) {
        case View::PickAp:     return "Connect WiFi";
        case View::Password:   return "Password";
        case View::Connecting: return "Connecting";
        case View::LanDetail:  return "Host";
        default:               return "LAN Devices";
    }
}

void WifiLanModule::onEnter(AppContext& ctx) {
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);
    if (ctx.services) {
        ctx.services->net.suspendAutoConnect(true);
    }
    keepWifiOnExit_ = false;
    stage_ = ScanStage::Idle;
    apScanning_ = false;
    showPass_ = true;
    ssdpFd_ = -1;
    mdnsStarted_ = false;
    for (auto& s : probes_) s.fd = -1;

    // 1. Honor explicit connect request from WifiScanModule.
    auto& intent = WifiConnectIntent::pending();
    if (intent.valid) {
        ApChoice chosen{};
        snprintf(chosen.ssid, sizeof(chosen.ssid), "%s", intent.ssid);
        chosen.auth = intent.auth;
        chosen.channel = intent.channel;
        WifiConnectIntent::clear();

        char savedPass[65]{};
        if (chosen.auth == WIFI_AUTH_OPEN) {
            beginConnect(ctx, chosen.ssid, "");
        } else if (ctx.hal.wifiCreds.find(chosen.ssid, savedPass) && savedPass[0] != '\0') {
            beginConnect(ctx, chosen.ssid, savedPass);
        } else {
            if (ctx.services && WiFi.status() != WL_CONNECTED) {
                ctx.services->net.abortConnectingForScan();
            }
            openPasswordFor(chosen, "");
        }
        ctx.requestDirty(Dirty::All);
        return;
    }

    // 2. If already connected (e.g. returning from Finder), go straight to LAN discovery.
    if (WiFi.status() == WL_CONNECTED) {
        snprintf(targetSsid_, sizeof(targetSsid_), "%s", WiFi.SSID().c_str());
        startLanDiscovery(ctx);
        ctx.requestDirty(Dirty::All);
        return;
    }

    // 3. Otherwise scan APs so user can pick a network (saved networks show SAVED badge).
    startApScan(ctx);
    ctx.requestDirty(Dirty::All);
}

void WifiLanModule::startApScan(AppContext& ctx) {
    view_ = View::PickAp;
    apScanning_ = false;
    if (!WiFi.mode(WIFI_STA) || !NetService::waitForStaReady()) {
        ctx.showToastTone("WiFi unavailable", ToastTone::Warn);
        ctx.requestDirty(Dirty::All);
        return;
    }
    if (ctx.services) {
        if (WiFi.status() != WL_CONNECTED) {
            ctx.services->net.abortConnectingForScan();
        }
    } else if (WiFi.status() != WL_CONNECTED) {
        WiFi.disconnect(false, false);
    }

    WiFi.scanDelete();
    esp_wifi_clear_ap_list();
    NetService::clearScanDone();
    scanSeq_ = NetService::currentScanSeq() + 1u;

    wifi_scan_config_t cfg{};
    cfg.show_hidden = false;
    cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    cfg.scan_time.active.min = 80;
    cfg.scan_time.active.max = 220;
    const esp_err_t rc = esp_wifi_scan_start(&cfg, false);
    if (rc == ESP_OK) {
        apScanning_ = true;
        stageStartMs_ = millis();
    } else {
        apScanning_ = false;
        ctx.showToastTone(rc == ESP_ERR_WIFI_STATE ? "WiFi busy" : "WiFi scan failed", ToastTone::Warn);
    }
    ctx.requestDirty(Dirty::All);
}

void WifiLanModule::collectAps(const wifi_ap_record_t* recs, uint16_t n) {
    WifiCredsStore::List saved{};
    const auto res = WifiCredsStore().load();
    if (res.ok()) saved = res.value;

    auto outranks = [](const ApChoice& a, const ApChoice& b) {
        if (a.saved != b.saved) return a.saved;
        return a.rssi > b.rssi;
    };

    apCount_ = 0;
    for (uint16_t i = 0; i < n && recs != nullptr; ++i) {
        const auto& ap = recs[i];
        if (ap.ssid[0] == 0) continue;

        int existing = -1;
        for (uint16_t k = 0; k < apCount_; ++k) {
            if (strcmp(aps_[k].ssid, reinterpret_cast<const char*>(ap.ssid)) == 0) {
                existing = k;
                break;
            }
        }
        if (existing >= 0) {
            if (ap.rssi > aps_[existing].rssi) {
                aps_[existing].rssi = ap.rssi;
                aps_[existing].channel = ap.primary;
                aps_[existing].auth = ap.authmode;
                // Keep sorted order when RSSI improved.
                const ApChoice updated = aps_[existing];
                int16_t j = static_cast<int16_t>(existing) - 1;
                while (j >= 0 && outranks(updated, aps_[j])) {
                    aps_[j + 1] = aps_[j];
                    --j;
                }
                aps_[j + 1] = updated;
            }
            continue;
        }

        ApChoice cand{};
        snprintf(cand.ssid, sizeof(cand.ssid), "%s", reinterpret_cast<const char*>(ap.ssid));
        cand.rssi = ap.rssi;
        cand.auth = ap.authmode;
        cand.channel = ap.primary;
        cand.saved = false;
        for (uint8_t s = 0; s < saved.count; ++s) {
            if (strcmp(saved.entries[s].ssid, cand.ssid) == 0) {
                cand.saved = true;
                break;
            }
        }

        if (apCount_ < kMaxAps) {
            int16_t j = static_cast<int16_t>(apCount_++) - 1;
            while (j >= 0 && outranks(cand, aps_[j])) {
                aps_[j + 1] = aps_[j];
                --j;
            }
            aps_[j + 1] = cand;
        } else if (outranks(cand, aps_[kMaxAps - 1])) {
            int16_t j = static_cast<int16_t>(kMaxAps) - 2;
            while (j >= 0 && outranks(cand, aps_[j])) {
                aps_[j + 1] = aps_[j];
                --j;
            }
            aps_[j + 1] = cand;
        }
    }

    apList_.selected = 0;
    apList_.scrollOffset = 0;
    apList_.configure(apCount_, 5);
    apScanning_ = false;
}

void WifiLanModule::openPasswordFor(const ApChoice& ap, const char* initialPass) {
    snprintf(targetSsid_, sizeof(targetSsid_), "%s", ap.ssid);
    passInput_.set(initialPass);
    showPass_ = true;
    view_ = View::Password;
}

void WifiLanModule::beginConnect(AppContext& ctx, const char* ssid, const char* pass) {
    stopLanDiscovery();
    if (apScanning_) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        WiFi.scanDelete();
        apScanning_ = false;
    }

    // Copy locally first: callers often pass targetSsid_ and passInput_.c_str().
    char ssidBuf[33]{};
    char passBuf[65]{};
    snprintf(ssidBuf, sizeof(ssidBuf), "%s", ssid ? ssid : "");
    snprintf(passBuf, sizeof(passBuf), "%s", pass ? pass : "");
    snprintf(targetSsid_, sizeof(targetSsid_), "%s", ssidBuf);
    if (pass != passInput_.c_str()) {
        passInput_.set(passBuf);
    }

    if (ctx.services) {
        if (!ctx.services->net.connectManual(targetSsid_, passInput_.c_str(), false)) {
            ctx.showToastTone(ctx.services->net.statusText()[0]
                                  ? ctx.services->net.statusText()
                                  : "Connect start failed",
                              ToastTone::Err);
            if (view_ == View::Password || ctx.services->net.lastSaveError() == Error::InvalidArg) {
                showPass_ = true;
                view_ = View::Password;
                ctx.requestDirty(Dirty::All);
            } else {
                startApScan(ctx);
            }
            return;
        }
    } else {
        if (!isValidPassLen(passInput_.c_str())) {
            ctx.showToastTone("Pass: 8-63 chars or 64 hex", ToastTone::Err);
            if (view_ == View::Password) {
                showPass_ = true;
                ctx.requestDirty(Dirty::All);
            } else {
                startApScan(ctx);
            }
            return;
        }
        if (!WiFi.mode(WIFI_STA) || !NetService::waitForStaReady()) {
            ctx.showToastTone("WiFi unavailable", ToastTone::Err);
            startApScan(ctx);
            return;
        }
        WiFi.disconnect(false, false);
        WiFiSTAClass::_setStatus(WL_DISCONNECTED);
        WiFi.setMinSecurity(passInput_.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK);
        if (!passInput_.empty()) {
            WiFi.begin(targetSsid_, passInput_.c_str());
        } else {
            WiFi.begin(targetSsid_);
        }
    }
    view_ = View::Connecting;
    stageStartMs_ = millis();
    ctx.requestDirty(Dirty::All);
}

void WifiLanModule::launchFinder(AppContext& ctx) {
    if (hostList_.selected >= hostCount_) return;
    const auto& h = hosts_[hostList_.selected];
    auto& t = FinderBridge::pending();
    t = FinderTarget{};
    t.valid = true;
    t.source = FinderSource::WifiClient;
    memcpy(t.mac, h.mac, 6);
    memcpy(t.ip, h.ip, 4);
    t.channel = static_cast<uint8_t>(WiFi.channel());
    t.randomMac = classifier::isLocallyAdministeredMac(h.mac);
    t.initialRssi = -100;
    t.kind = h.kind;
    t.confidence = h.confidence;
    snprintf(t.name, sizeof(t.name), "%s", h.name);
    snprintf(t.vendor, sizeof(t.vendor), "%s", h.vendor ? h.vendor : "");
    snprintf(t.modelHint, sizeof(t.modelHint), "%s", h.modelHint);
    snprintf(t.reason, sizeof(t.reason), "%s", h.reason);
    keepWifiOnExit_ = true;
    ctx.openModule("wifi.finder");
}

void WifiLanModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (view_ == View::PickAp && apScanning_) {
        uint8_t scanStatus = 0;
        if (NetService::isScanDone(scanSeq_, scanStatus)) {
            if (scanStatus != 0) {
                esp_wifi_clear_ap_list();
                WiFi.scanDelete();
                apScanning_ = false;
                apCount_ = 0;
                apList_.configure(0, 5);
                ctx.showToastTone("WiFi scan failed", ToastTone::Warn);
                ctx.requestDirty(Dirty::All);
            } else {
                wifi_ap_record_t* recs = nullptr;
                const uint16_t n = NetService::takeScanRecords(recs, true);
                collectAps(recs, n);
                delete[] recs;
                ctx.requestDirty(Dirty::All);
            }
        } else if (static_cast<uint32_t>(nowMs - stageStartMs_) > 9000u) {
            esp_wifi_scan_stop();
            esp_wifi_clear_ap_list();
            WiFi.scanDelete();
            apScanning_ = false;
            ctx.showToastTone("WiFi scan timed out", ToastTone::Warn);
            ctx.requestDirty(Dirty::All);
        } else if (static_cast<uint32_t>(nowMs - animLastMs_) >= 190u) {
            animLastMs_ = nowMs;
            animPhase_ = static_cast<uint8_t>((animPhase_ + 1u) % 12u);
            ctx.requestDirty(Dirty::Content);
        }
        return;
    }

    if (view_ == View::Connecting) {
        const wl_status_t ws = WiFi.status();
        const uint32_t elapsed = static_cast<uint32_t>(nowMs - stageStartMs_);
        const uint8_t reason = ctx.services ? ctx.services->net.lastDisconnectReason() : 0;
        const bool netFailed = ctx.services &&
                               (ctx.services->net.state() == NetState::Disconnected ||
                                ctx.services->net.state() == NetState::OfflineMode);
        const bool statusFailed = !ctx.services &&
                                  elapsed >= 1200u &&
                                  (ws == WL_CONNECT_FAILED ||
                                   ws == WL_NO_SSID_AVAIL ||
                                   ws == WL_CONNECTION_LOST);
        if (ws == WL_CONNECTED) {
            char existingPass[65]{};
            const bool unchanged = ctx.hal.wifiCreds.find(targetSsid_, existingPass) &&
                                   strcmp(existingPass, passInput_.c_str()) == 0;
            const Error saveErr = unchanged
                ? Error::None
                : ctx.hal.wifiCreds.upsert(targetSsid_, passInput_.c_str());
            if (ctx.services) {
                ctx.services->net.confirmOnlineConnected();
            }
            if (saveErr == Error::None) {
                ctx.showToastTone(unchanged ? "Connected" : "Connected & saved", ToastTone::Ok);
            } else {
                ctx.showToastTone(saveErr == Error::NoSpace ? "Connected (NVS full)" : "Connected (save err)",
                                  ToastTone::Warn);
            }
            startLanDiscovery(ctx);
        } else if (elapsed > 20000u || statusFailed || netFailed) {
            if (elapsed > 20000u && ctx.services && ctx.services->net.state() == NetState::Connecting) {
                ctx.services->net.cancelConnect();
            }
            char msg[48]{};
            if (ctx.services && ctx.services->net.statusText()[0] && netFailed) {
                snprintf(msg, sizeof(msg), "%s", ctx.services->net.statusText());
            } else if (reason != 0) {
                snprintf(msg, sizeof(msg), "%s (%u)",
                         NetService::disconnectReasonText(reason),
                         static_cast<unsigned>(reason));
            } else if (!ctx.services && ws == WL_NO_SSID_AVAIL) {
                snprintf(msg, sizeof(msg), "AP not found");
            } else if (!ctx.services && ws == WL_CONNECTION_LOST) {
                snprintf(msg, sizeof(msg), "Connection lost");
            } else if (elapsed > 20000u) {
                snprintf(msg, sizeof(msg), "Connect timeout");
            } else {
                snprintf(msg, sizeof(msg), "Connect failed");
            }
            ctx.showToastTone(msg, ToastTone::Err);
            const bool isAuthErr = (reason == WIFI_REASON_AUTH_FAIL ||
                                    reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                                    reason == WIFI_REASON_HANDSHAKE_TIMEOUT ||
                                    reason == WIFI_REASON_MIC_FAILURE ||
                                    reason == WIFI_REASON_AUTH_EXPIRE ||
                                    reason == WIFI_REASON_IE_IN_4WAY_DIFFERS ||
                                    reason == WIFI_REASON_AKMP_INVALID ||
                                    reason == WIFI_REASON_INVALID_RSN_IE_CAP ||
                                    reason == WIFI_REASON_CIPHER_SUITE_REJECTED ||
                                    reason == WIFI_REASON_BAD_CIPHER_OR_AKM ||
                                    reason == 210 || reason == 211);
            if (isAuthErr && (!passInput_.empty() || reason == 210 || reason == 211)) {
                // Return to Password view so user can enter/edit the password instead of re-scanning.
                showPass_ = true;
                view_ = View::Password;
                ctx.requestDirty(Dirty::All);
            } else {
                startApScan(ctx);
            }
        } else if (static_cast<uint32_t>(nowMs - animLastMs_) >= 190u) {
            animLastMs_ = nowMs;
            animPhase_ = static_cast<uint8_t>((animPhase_ + 1u) % 12u);
            ctx.requestDirty(Dirty::Content);
        }
        return;
    }

    if (view_ == View::LanList || view_ == View::LanDetail) {
        const uint16_t prevHosts = hostCount_;
        const ScanStage prevStage = stage_;
        if (stage_ == ScanStage::ArpSweep) {
            stepArpSweep(nowMs);
        } else if (stage_ == ScanStage::MdnsQuery) {
            stepMdns();
        } else if (stage_ == ScanStage::SsdpListen) {
            stepSsdp(nowMs);
        } else if (stage_ == ScanStage::PortProbe) {
            stepPortProbe(nowMs);
        }
        const bool stateChanged = (hostCount_ != prevHosts) || (stage_ != prevStage);
        if (stateChanged || (stage_ != ScanStage::Done && stage_ != ScanStage::Idle &&
                             static_cast<uint32_t>(nowMs - animLastMs_) >= 180u)) {
            animLastMs_ = nowMs;
            animPhase_ = static_cast<uint8_t>((animPhase_ + 1u) % 12u);
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        }
    }
}

ModuleResult WifiLanModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (view_ == View::Password) {
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Tab) {
            showPass_ = !showPass_;
            ctx.requestDirty(Dirty::Content);
            return ModuleResult::Stay;
        }
        const auto act = passInput_.handleKey(ev, true);
        if (act == TextEditAction::Cancel) {
            if (apCount_ > 0) {
                view_ = View::PickAp;
                ctx.requestDirty(Dirty::All);
            } else {
                startApScan(ctx);
            }
        } else if (act == TextEditAction::Submit) {
            beginConnect(ctx, targetSsid_, passInput_.c_str());
        } else if (act == TextEditAction::Changed) {
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    if (ev.isBack()) {
        if (view_ == View::Connecting) {
            if (ctx.services) {
                ctx.services->net.cancelConnect();
            } else {
                WiFi.disconnect(false, false);
            }
            ctx.showToastTone("Cancelled", ToastTone::Info);
            if (apCount_ > 0) {
                view_ = View::PickAp;
                ctx.requestDirty(Dirty::All);
            } else {
                startApScan(ctx);
            }
            return ModuleResult::Stay;
        }
        if (view_ == View::LanDetail) {
            view_ = View::LanList;
            ctx.requestDirty(Dirty::All);
            return ModuleResult::Stay;
        }
        return ModuleResult::Exit;
    }
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (view_ == View::PickAp) {
        if (ev.code == KeyCode::Tab) {
            if (!apScanning_) startApScan(ctx);
        } else if (ev.isUp() || ev.isLeft()) {
            if (apList_.move(-1, true)) ctx.requestDirty(Dirty::Content);
        } else if (ev.isDown() || ev.isRight()) {
            if (apList_.move(1, true)) ctx.requestDirty(Dirty::Content);
        } else if (ev.isSelect() && apCount_ > 0) {
            const auto& ap = aps_[apList_.selected];
            char savedPass[65]{};
            if (ap.auth == WIFI_AUTH_OPEN) {
                beginConnect(ctx, ap.ssid, "");
            } else if (ctx.hal.wifiCreds.find(ap.ssid, savedPass) && savedPass[0] != '\0') {
                beginConnect(ctx, ap.ssid, savedPass);
            } else {
                if (ctx.services && WiFi.status() != WL_CONNECTED) {
                    ctx.services->net.abortConnectingForScan();
                }
                openPasswordFor(ap, "");
                ctx.requestDirty(Dirty::All);
            }
        } else if (ev.code == KeyCode::Char && (ev.ch == 'x' || ev.ch == 'X') && apCount_ > 0) {
            const auto& ap = aps_[apList_.selected];
            if (ap.saved) {
                ctx.hal.wifiCreds.remove(ap.ssid);
                if (ctx.services) ctx.services->net.refreshSavedCount();
                aps_[apList_.selected].saved = false;
                ctx.showToastTone("Password removed", ToastTone::Info);
                ctx.requestDirty(Dirty::Content);
            }
        }
        return ModuleResult::Stay;
    }

    if (view_ == View::LanList) {
        if (ev.code == KeyCode::Tab) {
            startLanDiscovery(ctx);
        } else if (ev.isUp() || ev.isLeft()) {
            if (hostList_.move(-1, true)) ctx.requestDirty(Dirty::Content);
        } else if (ev.isDown() || ev.isRight()) {
            if (hostList_.move(1, true)) ctx.requestDirty(Dirty::Content);
        } else if (ev.isSelect() && hostCount_ > 0) {
            view_ = View::LanDetail;
            ctx.requestDirty(Dirty::All);
        } else if (ev.code == KeyCode::Char && (ev.ch == 'f' || ev.ch == 'F') && hostCount_ > 0) {
            launchFinder(ctx);
        } else if (ev.code == KeyCode::Char && (ev.ch == 'w' || ev.ch == 'W') && ev.type == KeyEventType::Press) {
            if (hostCount_ > 0 && hostList_.selected < hostCount_) {
                const auto& h = hosts_[hostList_.selected];
                if (lan::isZeroMac(h.mac)) {
                    ctx.showToastTone("MAC pending", ToastTone::Warn);
                } else if (sendWakeOnLan(ctx, h.mac)) {
                    ctx.showToastTone("WoL sent", ToastTone::Ok);
                } else {
                    ctx.showToastTone("WoL failed", ToastTone::Err);
                }
            }
        } else if (ev.code == KeyCode::Char && (ev.ch == 'c' || ev.ch == 'C')) {
            stopLanDiscovery();
            if (ctx.services) {
                ctx.services->net.disconnect();
            } else {
                WiFi.disconnect(false, false);
            }
            startApScan(ctx);
        }
        return ModuleResult::Stay;
    }

    if (view_ == View::LanDetail) {
        if (ev.code == KeyCode::Char && (ev.ch == 'f' || ev.ch == 'F')) {
            launchFinder(ctx);
        } else if (ev.code == KeyCode::Char && (ev.ch == 'w' || ev.ch == 'W') && ev.type == KeyEventType::Press) {
            if (hostCount_ > 0 && hostList_.selected < hostCount_) {
                const auto& h = hosts_[hostList_.selected];
                if (lan::isZeroMac(h.mac)) {
                    ctx.showToastTone("MAC pending", ToastTone::Warn);
                } else if (sendWakeOnLan(ctx, h.mac)) {
                    ctx.showToastTone("WoL sent", ToastTone::Ok);
                } else {
                    ctx.showToastTone("WoL failed", ToastTone::Err);
                }
            }
        } else if (ev.isLeft() || ev.isUp() || ev.isRight() || ev.isDown()) {
            if (hostList_.move(ev.isLeft() || ev.isUp() ? -1 : 1, true)) ctx.requestDirty(Dirty::Content);
        }
    }
    return ModuleResult::Stay;
}

bool WifiLanModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    const auto& t = ctx.getTheme(ctx.config);
    outColor = t.accentBright;
    if (view_ == View::PickAp) {
        snprintf(out, maxLen, apScanning_ ? "SCAN" : "%u AP", static_cast<unsigned>(apCount_));
        return true;
    }
    if (view_ == View::Connecting) {
        snprintf(out, maxLen, "JOIN");
        return true;
    }
    if (view_ == View::LanList || view_ == View::LanDetail) {
        const char* st = stage_ == ScanStage::ArpSweep ? "ARP"
                       : stage_ == ScanStage::MdnsQuery ? "mDNS"
                       : stage_ == ScanStage::SsdpListen ? "SSDP"
                       : stage_ == ScanStage::PortProbe ? "PORT"
                       : "DEV";
        snprintf(out, maxLen, "%s %u", st, static_cast<unsigned>(hostCount_));
        return true;
    }
    return false;
}

int8_t WifiLanModule::scanRailPhase(uint32_t nowMs) const {
    const bool busy = (view_ == View::PickAp && apScanning_) ||
                      view_ == View::Connecting ||
                      (stage_ != ScanStage::Idle && stage_ != ScanStage::Done);
    if (!busy) return -1;
    return pingPongPhase(nowMs - stageStartMs_);
}

void WifiLanModule::onExit(AppContext& ctx) {
    stopLanDiscovery();
    if (view_ == View::Connecting) {
        if (ctx.services) {
            ctx.services->net.cancelConnect();
        } else {
            WiFi.disconnect(false, false);
        }
    }
    if (apScanning_) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        WiFi.scanDelete();
        apScanning_ = false;
    }
    if (ctx.services) {
        ctx.services->net.suspendAutoConnect(false);
    }
    if (!keepWifiOnExit_) {
        const bool stayOnline = ctx.services && ctx.services->net.isOnlineMode();
        if (stayOnline) {
            WiFi.mode(WIFI_STA);
        } else {
            WiFi.disconnect(true, false);
            WiFi.mode(WIFI_OFF);
        }
    }
}

} // namespace krax
