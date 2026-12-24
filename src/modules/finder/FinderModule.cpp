#include "FinderModule.hpp"
#include "core/DeviceClassifier.hpp"
#include "core/LanModel.hpp"
#include "core/Logger.hpp"
#include "ui/Layout.hpp"
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <esp_wifi.h>
#include <freertos/portmacro.h>
#include <lwip/etharp.h>
#include <lwip/ip4_addr.h>
#include <lwip/netif.h>

namespace krax {

namespace {

portMUX_TYPE g_sniffMux = portMUX_INITIALIZER_UNLOCKED;
uint8_t g_targetMac[6]{};
volatile bool g_sniffActive = false;
volatile bool g_hasTxSample = false;
volatile int8_t g_lastTxRssi = -100;
volatile uint32_t g_txPkts = 0;
volatile uint32_t g_apRelayPkts = 0;

void IRAM_ATTR promiscRxCb(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (!g_sniffActive || !buf) return;
    if (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA && type != WIFI_PKT_CTRL) return;
    const auto* pkt = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    const uint32_t len = pkt->rx_ctrl.sig_len;
    if (len < 16) return;
    const uint8_t* f = pkt->payload;
    const uint8_t ftype = (f[0] >> 2) & 0x03u;
    const bool hasAddr2 = (ftype == 0 || ftype == 2) ? (len >= 24) : (len >= 16);

    portENTER_CRITICAL_ISR(&g_sniffMux);
    if (hasAddr2 && memcmp(f + 10, g_targetMac, 6) == 0) {
        // Transmitter address matches target client -> direct client RF RSSI.
        g_lastTxRssi = static_cast<int8_t>(pkt->rx_ctrl.rssi);
        g_hasTxSample = true;
        g_txPkts = g_txPkts + 1;
    } else if (memcmp(f + 4, g_targetMac, 6) == 0) {
        g_apRelayPkts = g_apRelayPkts + 1;
    }
    portEXIT_CRITICAL_ISR(&g_sniffMux);
}

void copyBleMac(const NimBLEAddress& addr, uint8_t out[6]) {
    const uint8_t* m = addr.getNative(); // little-endian inside NimBLE
    for (int i = 0; i < 6; ++i) out[i] = m[5 - i];
}

int8_t pingPongPhase(uint32_t elapsedMs) {
    const uint32_t p = (elapsedMs / 10u) % 200u;
    return static_cast<int8_t>(p <= 100u ? p : 200u - p);
}

void fillTargetIdentity(FinderTarget& dst, const DeviceSignals& sig) {
    const auto id = classifier::classify(sig);
    dst.kind = id.kind;
    dst.confidence = id.confidence;
    snprintf(dst.vendor, sizeof(dst.vendor), "%s", id.vendor ? id.vendor : "");
    snprintf(dst.modelHint, sizeof(dst.modelHint), "%s", id.modelHint);
    snprintf(dst.reason, sizeof(dst.reason), "%s", id.reason);
}

} // namespace

void FinderModule::onEnter(AppContext& ctx) {
    tracker_.reset();
    locked_ = false;
    infoOpen_ = false;
    pingOnlyMode_ = false;
    lastPingOk_ = false;
    lastApRelay_ = 0;
    lastClientPkts_ = 0;
    lastNudgeMs_ = 0;
    lastRenderMs_ = 0;
    wifiWasConnected_ = (WiFi.status() == WL_CONNECTED);

    blipCount_ = 0;
    blipSel_ = 0;
    sweepAngle_ = 0;
    auto& pending = FinderBridge::pending();
    if (pending.valid) {
        target_ = pending;
        locked_ = true;
        radarView_ = false; // Jump straight to Guide when launched with a locked target.
        FinderBridge::clear();
        if (target_.initialRssi > -105 && target_.initialRssi < 0) {
            tracker_.push(target_.initialRssi, millis());
        }
    } else {
        target_ = FinderTarget{};
        target_.source = defaultSource_;
        locked_ = false;
        radarView_ = (defaultSource_ != FinderSource::WifiClient); // Show live Radar by default!
    }

    // Only keep WiFi STA up for WifiClient mode.
    if (target_.source != FinderSource::WifiClient && wifiWasConnected_) {
        // Keep STA connected only when scanning WiFi APs? Disconnect only on exit if we started it.
    }

    if (soundOn_) setSoundEnabled(ctx, true);
    startBackend(ctx);
    ctx.requestDirty(Dirty::All);
}

void FinderModule::setSoundEnabled(AppContext& ctx, bool on) {
    soundOn_ = on;
    if (on) {
        if (ctx.hal.probes.es8311) {
            if (!ctx.hal.audio.begin(ctx.hal.i2c, volumePct_)) {
                soundOn_ = false;
                ctx.showToastTone("Audio init failed", ToastTone::Warn);
            } else {
                tracker_.resetBeepTimer();
            }
        } else {
            soundOn_ = false;
            ctx.showToastTone("No ES8311 codec", ToastTone::Warn);
        }
    } else {
        ctx.hal.audio.end();
    }
}

void FinderModule::startBackend(AppContext& ctx) {
    stopBackend();
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);

    if (target_.source == FinderSource::Ble) {
        if (WiFi.getMode() != WIFI_OFF) {
            if (WiFi.status() != WL_CONNECTED) WiFi.mode(WIFI_OFF);
        }
        NimBLEDevice::init("");
        NimBLEDevice::setPower(ESP_PWR_LVL_P6);
        backendActive_ = true;
        startBleSweep();
    } else if (target_.source == FinderSource::WifiAp) {
        WiFi.mode(WIFI_STA);
        backendActive_ = true;
        startWifiApScan();
    } else {
        // WifiClient: stay associated on current router channel and enable promiscuous RX filter.
        backendActive_ = true;
        if (WiFi.status() != WL_CONNECTED) {
            ctx.showToastTone("WiFi not connected", ToastTone::Warn);
            return;
        }
        if (target_.channel == 0) target_.channel = static_cast<uint8_t>(WiFi.channel());
        startWifiClientSniff();
    }
}

void FinderModule::stopBackend() {
    stopWifiClientSniff();
    if (scanning_ && target_.source == FinderSource::WifiAp) {
        esp_wifi_scan_stop();
        WiFi.scanDelete();
    }
    if (target_.source == FinderSource::Ble && backendActive_) {
        if (auto* scan = NimBLEDevice::getScan()) {
            scan->stop();
            scan->clearResults();
        }
        NimBLEDevice::deinit(true);
    }
    scanning_ = false;
    backendActive_ = false;
}

void FinderModule::startBleSweep() {
    auto* scan = NimBLEDevice::getScan();
    if (!scan) return;
    scan->stop();
    scan->clearResults();
    scan->setActiveScan(true);
    scan->setInterval(60);
    scan->setWindow(45);
    scanning_ = true;
    sweepStartMs_ = millis();
    scan->start(1, nullptr, false);
}

void FinderModule::startWifiApScan() {
    WiFi.scanDelete();
    wifi_scan_config_t cfg{};
    cfg.show_hidden = true;
    cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    cfg.scan_time.active.min = 60;
    cfg.scan_time.active.max = 120;
    if (locked_ && target_.channel >= 1 && target_.channel <= 13) {
        cfg.channel = target_.channel;
    }
    if (esp_wifi_scan_start(&cfg, false) == ESP_OK) {
        scanning_ = true;
        sweepStartMs_ = millis();
    } else {
        scanning_ = false;
        nextSweepMs_ = millis() + 450u;
    }
}

void FinderModule::startWifiClientSniff() {
    portENTER_CRITICAL(&g_sniffMux);
    memcpy(g_targetMac, target_.mac, 6);
    g_hasTxSample = false;
    g_lastTxRssi = -100;
    g_txPkts = 0;
    g_apRelayPkts = 0;
    g_sniffActive = true;
    portEXIT_CRITICAL(&g_sniffMux);

    wifi_promiscuous_filter_t flt{};
    flt.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA | WIFI_PROMIS_FILTER_MASK_CTRL;
    esp_wifi_set_promiscuous_filter(&flt);
    esp_wifi_set_promiscuous_rx_cb(&promiscRxCb);
    esp_wifi_set_promiscuous(true);
    sweepStartMs_ = millis();
    sendWakeNudge(sweepStartMs_);
}

void FinderModule::stopWifiClientSniff() {
    if (!g_sniffActive) return;
    portENTER_CRITICAL(&g_sniffMux);
    g_sniffActive = false;
    portEXIT_CRITICAL(&g_sniffMux);
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
}

void FinderModule::sendWakeNudge(uint32_t nowMs) {
    lastNudgeMs_ = nowMs;
    if (WiFi.status() != WL_CONNECTED) return;
    if ((target_.ip[0] | target_.ip[1] | target_.ip[2] | target_.ip[3]) == 0) return;

    // 1. Trigger ARP request on local subnet so sleeping phones wake & reply (addr2 == target MAC).
    ip4_addr_t dest{};
    IP4_ADDR(&dest, target_.ip[0], target_.ip[1], target_.ip[2], target_.ip[3]);
    struct netif* nf = netif_default;
    if (nf) etharp_request(nf, &dest);

    // 2. Also send a tiny UDP probe to discard/mDNS-ish high port (zero harm, prompts ACK/ICMP/WiFi TX).
    WiFiUDP udp;
    if (udp.beginPacket(IPAddress(target_.ip[0], target_.ip[1], target_.ip[2], target_.ip[3]), 5353)) {
        const uint8_t b = 0;
        udp.write(&b, 1);
        udp.endPacket();
    }

    // Check if ARP entry currently resolves cleanly for Ping/ARP readout.
    struct eth_addr* ethRet = nullptr;
    const ip4_addr_t* ipRet = nullptr;
    lastPingOk_ = (nf && etharp_find_addr(nf, &dest, &ethRet, &ipRet) >= 0);
}

void FinderModule::upsertBlip(const uint8_t mac[6], int8_t rssi, uint8_t channel, bool randomMac,
                              DeviceKind kind, const char* name, uint32_t nowMs) {
    int idx = -1;
    int weakest = 0;
    for (uint8_t i = 0; i < blipCount_; ++i) {
        if (memcmp(blips_[i].mac, mac, 6) == 0) {
            idx = i;
            break;
        }
        if (blips_[i].rssi < blips_[weakest].rssi) weakest = i;
    }
    if (idx < 0) {
        if (blipCount_ < kMaxBlips) idx = blipCount_++;
        else if (rssi > blips_[weakest].rssi) idx = weakest;
        else return;
    }
    auto& b = blips_[idx];
    memcpy(b.mac, mac, 6);
    b.rssi = rssi;
    b.channel = channel;
    b.randomMac = randomMac;
    b.kind = kind;
    b.lastSeenMs = nowMs;
    snprintf(b.name, sizeof(b.name), "%s", (name && name[0]) ? name : "Device");
}

void FinderModule::pruneBlips(uint32_t nowMs) {
    uint8_t write = 0;
    for (uint8_t i = 0; i < blipCount_; ++i) {
        if (static_cast<uint32_t>(nowMs - blips_[i].lastSeenMs) <= 6500u) {
            if (write != i) blips_[write] = blips_[i];
            ++write;
        }
    }
    blipCount_ = write;
    // Sort strongest-first so Left/Right selects clearest nearby targets.
    for (uint8_t i = 0; i < blipCount_; ++i) {
        for (uint8_t j = i + 1; j < blipCount_; ++j) {
            if (blips_[j].rssi > blips_[i].rssi) {
                const RadarBlip tmp = blips_[i];
                blips_[i] = blips_[j];
                blips_[j] = tmp;
            }
        }
    }
    if (blipSel_ >= blipCount_) blipSel_ = blipCount_ ? static_cast<uint8_t>(blipCount_ - 1) : 0;
}

void FinderModule::classifyBleResult(void* devPtr, int8_t rssi) {
    auto* dev = static_cast<NimBLEAdvertisedDevice*>(devPtr);
    if (!dev) return;

    copyBleMac(dev->getAddress(), target_.mac);
    target_.randomMac = dev->getAddressType() != 0;
    const std::string name = dev->haveName() ? dev->getName() : "";
    if (!name.empty()) {
        snprintf(target_.name, sizeof(target_.name), "%s", name.c_str());
    } else {
        char mb[18];
        lan::formatMac(mb, target_.mac);
        snprintf(target_.name, sizeof(target_.name), "%s", mb);
    }

    DeviceSignals sig{};
    memcpy(sig.mac, target_.mac, 6);
    sig.macValid = true;
    sig.randomMac = target_.randomMac;
    sig.name = name.empty() ? nullptr : name.c_str();

    std::string mfg;
    if (dev->haveManufacturerData()) {
        mfg = dev->getManufacturerData();
        if (mfg.size() >= 2) {
            sig.hasMfg = true;
            sig.mfgId = static_cast<uint16_t>(static_cast<uint8_t>(mfg[0]) |
                                              (static_cast<uint16_t>(static_cast<uint8_t>(mfg[1])) << 8));
            if (mfg.size() > 2) {
                sig.mfgData = reinterpret_cast<const uint8_t*>(mfg.data() + 2);
                sig.mfgLen = static_cast<uint8_t>(mfg.size() - 2);
            }
        }
    }

    uint16_t uuids[8]{};
    uint8_t uCount = 0;
    const int nSvc = dev->getServiceUUIDCount();
    for (int i = 0; i < nSvc && uCount < 8; ++i) {
        const auto u = dev->getServiceUUID(i);
        if (u.bitSize() == 16) uuids[uCount++] = static_cast<uint16_t>(u.getNative()->u16.value);
    }
    sig.svcUuids16 = uuids;
    sig.svcUuidCount = uCount;
    if (dev->haveAppearance()) sig.appearance = dev->getAppearance();

    fillTargetIdentity(target_, sig);
    target_.valid = true;
    tracker_.push(rssi, millis());
}

void FinderModule::onTick(AppContext& ctx, uint32_t nowMs) {
    ctx.hal.audio.tick(nowMs);

    if (target_.source == FinderSource::Ble) {
        auto* scan = NimBLEDevice::getScan();
        if (scanning_ && scan && (!scan->isScanning() || static_cast<uint32_t>(nowMs - sweepStartMs_) > 1500u)) {
            scan->stop();
            auto res = scan->getResults();
            const int n = res.getCount();
            bool found = false;
            int bestIdx = -1;
            int8_t bestRssi = -127;
            uint8_t mac[6]{};

            for (int i = 0; i < n; ++i) {
                auto dev = res.getDevice(i);
                copyBleMac(dev.getAddress(), mac);
                const int8_t rssi = static_cast<int8_t>(dev.getRSSI());
                char dName[18];
                if (dev.haveName() && !dev.getName().empty()) {
                    snprintf(dName, sizeof(dName), "%s", dev.getName().c_str());
                } else {
                    lan::formatMac(dName, mac);
                }
                upsertBlip(mac, rssi, 0, dev.getAddressType() != 0, DeviceKind::Unknown, dName, nowMs);
                if (locked_) {
                    if (memcmp(mac, target_.mac, 6) == 0) {
                        classifyBleResult(&dev, rssi);
                        found = true;
                    }
                } else if (rssi > bestRssi) {
                    bestRssi = rssi;
                    bestIdx = i;
                }
            }
            pruneBlips(nowMs);
            if (!locked_ && bestIdx >= 0) {
                auto dev = res.getDevice(bestIdx);
                classifyBleResult(&dev, bestRssi);
                found = true;
            }
            if (!found && target_.valid) tracker_.pushGap();
            scan->clearResults();
            scanning_ = false;
            nextSweepMs_ = nowMs + 120u;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
        } else if (!scanning_ && static_cast<int32_t>(nowMs - nextSweepMs_) >= 0) {
            startBleSweep();
        }
    } else if (target_.source == FinderSource::WifiAp) {
        if (scanning_) {
            if (WiFi.getStatusBits() & WIFI_SCAN_DONE_BIT) {
                const int n = WiFi.scanComplete();
                bool found = false;
                int bestIdx = -1;
                int8_t bestRssi = -127;
                for (int i = 0; i < n; ++i) {
                    const auto* ap = static_cast<const wifi_ap_record_t*>(WiFi.getScanInfoByIndex(i));
                    if (!ap) continue;
                    const char* ssid = ap->ssid[0] ? reinterpret_cast<const char*>(ap->ssid) : "Hidden AP";
                    upsertBlip(ap->bssid, ap->rssi, ap->primary,
                               classifier::isLocallyAdministeredMac(ap->bssid),
                               DeviceKind::Router, ssid, nowMs);
                    if (locked_) {
                        if (memcmp(ap->bssid, target_.mac, 6) == 0) {
                            target_.channel = ap->primary;
                            tracker_.push(ap->rssi, nowMs);
                            found = true;
                        }
                    } else if (ap->rssi > bestRssi) {
                        bestRssi = ap->rssi;
                        bestIdx = i;
                    }
                }
                pruneBlips(nowMs);
                if (!locked_ && bestIdx >= 0) {
                    const auto* ap = static_cast<const wifi_ap_record_t*>(WiFi.getScanInfoByIndex(bestIdx));
                    if (ap) {
                        memcpy(target_.mac, ap->bssid, 6);
                        target_.channel = ap->primary;
                        target_.randomMac = classifier::isLocallyAdministeredMac(ap->bssid);
                        snprintf(target_.name, sizeof(target_.name), "%s",
                                 ap->ssid[0] ? reinterpret_cast<const char*>(ap->ssid) : "Hidden AP");
                        DeviceSignals sig{};
                        memcpy(sig.mac, ap->bssid, 6);
                        sig.macValid = true;
                        sig.name = target_.name;
                        sig.isAp = true;
                        sig.hidden = (ap->ssid[0] == 0);
                        fillTargetIdentity(target_, sig);
                        target_.valid = true;
                        tracker_.push(bestRssi, nowMs);
                        found = true;
                    }
                }
                if (!found && target_.valid) tracker_.pushGap();
                WiFi.scanDelete();
                scanning_ = false;
                nextSweepMs_ = nowMs + 140u;
                ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            } else if (static_cast<uint32_t>(nowMs - sweepStartMs_) > 4500u) {
                esp_wifi_scan_stop();
                WiFi.scanDelete();
                scanning_ = false;
                nextSweepMs_ = nowMs + 300u;
            }
        } else if (static_cast<int32_t>(nowMs - nextSweepMs_) >= 0) {
            startWifiApScan();
        }
    } else {
        // WifiClient: drain true TX RSSI captured by promiscuous callback + periodic wake nudge.
        bool gotSample = false;
        int8_t rssi = -100;
        uint32_t txPkts = 0;
        uint32_t apRelay = 0;
        portENTER_CRITICAL(&g_sniffMux);
        if (g_hasTxSample) {
            g_hasTxSample = false;
            gotSample = true;
            rssi = g_lastTxRssi;
        }
        txPkts = g_txPkts;
        apRelay = g_apRelayPkts;
        portEXIT_CRITICAL(&g_sniffMux);

        if (gotSample && !pingOnlyMode_) {
            tracker_.push(rssi, nowMs);
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
        }
        if (static_cast<uint32_t>(nowMs - lastNudgeMs_) >= 500u) {
            sendWakeNudge(nowMs);
            if (!gotSample && pingOnlyMode_) tracker_.pushGap();
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        }
        if (txPkts != lastClientPkts_ || apRelay != lastApRelay_) {
            lastClientPkts_ = txPkts;
            lastApRelay_ = apRelay;
            ctx.requestDirty(Dirty::Content);
        }
    }

    // Play Geiger tick from Cardputer-Adv ES8311 speaker when signal is live.
    uint16_t freq = 0;
    uint16_t dur = 0;
    if (!pingOnlyMode_ && tracker_.pollBeep(nowMs, soundOn_ && ctx.hal.audio.ready(), freq, dur)) {
        ctx.hal.audio.playTone(freq, dur);
    }

    // Periodically refresh stale state / animated radar sweep.
    if (static_cast<uint32_t>(nowMs - lastRenderMs_) >= (radarView_ ? 140u : 260u)) {
        lastRenderMs_ = nowMs;
        sweepAngle_ = static_cast<uint16_t>((sweepAngle_ + 20u) % 360u);
        ctx.requestDirty(Dirty::Content);
    }
}

ModuleResult FinderModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) {
        if (infoOpen_) {
            infoOpen_ = false;
            ctx.requestDirty(Dirty::Content | Dirty::Footer);
            return ModuleResult::Stay;
        }
        return ModuleResult::Exit;
    }
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (ev.code == KeyCode::Char && (ev.ch == 'm' || ev.ch == 'M')) {
        setSoundEnabled(ctx, !soundOn_);
        ctx.showToastTone(soundOn_ ? "Sound ON" : "Sound MUTED", soundOn_ ? ToastTone::Ok : ToastTone::Info);
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
    } else if (ev.isUp() || (ev.code == KeyCode::Char && (ev.ch == '+' || ev.ch == '='))) {
        volumePct_ = volumePct_ <= 90 ? static_cast<uint8_t>(volumePct_ + 10) : 100;
        ctx.hal.audio.setVolume(volumePct_);
        char msg[20];
        snprintf(msg, sizeof(msg), "Vol %u%%", static_cast<unsigned>(volumePct_));
        ctx.showToastTone(msg, ToastTone::Info);
        ctx.requestDirty(Dirty::Content);
    } else if (ev.isDown() || (ev.code == KeyCode::Char && ev.ch == '-')) {
        volumePct_ = volumePct_ >= 10 ? static_cast<uint8_t>(volumePct_ - 10) : 0;
        ctx.hal.audio.setVolume(volumePct_);
        char msg[20];
        snprintf(msg, sizeof(msg), "Vol %u%%", static_cast<unsigned>(volumePct_));
        ctx.showToastTone(msg, ToastTone::Info);
        ctx.requestDirty(Dirty::Content);
    } else if (ev.code == KeyCode::Char && (ev.ch == 'i' || ev.ch == 'I')) {
        infoOpen_ = !infoOpen_;
        ctx.requestDirty(Dirty::Content | Dirty::Footer);
    } else if (ev.code == KeyCode::Char && (ev.ch == 'r' || ev.ch == 'R')) {
        if (target_.source == FinderSource::WifiClient) {
            pingOnlyMode_ = !pingOnlyMode_;
            ctx.showToastTone(pingOnlyMode_ ? "ARP check mode" : "RF sniff mode", ToastTone::Info);
        } else {
            radarView_ = !radarView_;
            ctx.showToastTone(radarView_ ? "Radar scope" : "Walk guide", ToastTone::Info);
        }
        ctx.requestDirty(Dirty::Content | Dirty::StatusBar | Dirty::Footer);
    } else if (radarView_ && (ev.isLeft() || ev.isRight()) && blipCount_ > 0) {
        const int delta = ev.isRight() ? 1 : -1;
        blipSel_ = static_cast<uint8_t>((static_cast<int>(blipSel_) + delta + blipCount_) % blipCount_);
        ctx.requestDirty(Dirty::Content);
    } else if (ev.code == KeyCode::Char && (ev.ch == 'p' || ev.ch == 'P') &&
               target_.source == FinderSource::WifiClient) {
        sendWakeNudge(millis());
        ctx.showToastTone("Ping nudge sent", ToastTone::Info);
    } else if (ev.code == KeyCode::Enter || ev.code == KeyCode::Space) {
        if (radarView_ && blipCount_ > 0 && target_.source != FinderSource::WifiClient) {
            const auto& b = blips_[blipSel_];
            memcpy(target_.mac, b.mac, 6);
            target_.channel = b.channel;
            target_.randomMac = b.randomMac;
            target_.kind = b.kind;
            target_.valid = true;
            snprintf(target_.name, sizeof(target_.name), "%s", b.name);
            locked_ = true;
            radarView_ = false;
            tracker_.reset();
            tracker_.push(b.rssi, millis());
            ctx.showToastTone("Target locked", ToastTone::Ok);
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
        } else if (target_.valid && target_.source != FinderSource::WifiClient) {
            locked_ = !locked_;
            ctx.showToastTone(locked_ ? "Target locked" : "Auto strongest", ToastTone::Info);
            ctx.requestDirty(Dirty::Content | Dirty::Footer);
        }
    } else if (ev.code == KeyCode::Tab) {
        if (target_.source == FinderSource::WifiClient) {
            sendWakeNudge(millis());
            ctx.showToastTone("Wake nudge sent", ToastTone::Info);
        } else {
            // Switch between BLE and WiFi AP when browsing freely.
            const FinderSource nextSrc = (target_.source == FinderSource::Ble) ? FinderSource::WifiAp : FinderSource::Ble;
            stopBackend();
            target_ = FinderTarget{};
            target_.source = nextSrc;
            locked_ = false;
            blipCount_ = 0;
            blipSel_ = 0;
            tracker_.reset();
            startBackend(ctx);
            ctx.showToastTone(nextSrc == FinderSource::Ble ? "Mode: BLE" : "Mode: WiFi AP", ToastTone::Info);
            ctx.requestDirty(Dirty::All);
        }
    }
    return ModuleResult::Stay;
}

bool FinderModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    const auto& t = ctx.getTheme(ctx.config);
    const bool stale = tracker_.isStale(millis());
    const auto z = FinderTracker::zoneFor(tracker_.smoothed(), stale);
    outColor = z == ProximityZone::Near ? t.ok
             : z == ProximityZone::Hot  ? t.accentBright
             : z == ProximityZone::Warm ? t.warn
                                        : t.textDim;
    const char* src = target_.source == FinderSource::Ble ? "BLE"
                    : target_.source == FinderSource::WifiAp ? "AP"
                    : (pingOnlyMode_ ? "PING" : "RF");
    snprintf(out, maxLen, "%s %s", src, FinderTracker::zoneLabel(z));
    return true;
}

int8_t FinderModule::scanRailPhase(uint32_t nowMs) const {
    return pingPongPhase(nowMs - sweepStartMs_);
}

void FinderModule::renderRadar(const ui::Theme& t, ui::BandPainter& p,
                               const ui::Rect& card, uint32_t now) const {
    const int16_t cx = static_cast<int16_t>(card.x + 50);
    const int16_t cy = static_cast<int16_t>(card.midY());
    constexpr uint8_t kMaxR = 40;

    // Concentric proximity rings (center = very close, outer = far)
    p.drawCircle(cx, cy, kMaxR, t.divider);
    p.drawCircle(cx, cy, static_cast<int16_t>((kMaxR * 2) / 3), t.surfaceHi);
    p.drawCircle(cx, cy, static_cast<int16_t>(kMaxR / 3), t.surfaceHi);
    p.drawHLine(static_cast<int16_t>(cx - kMaxR), cy, kMaxR * 2, t.divider);
    p.drawVLine(cx, static_cast<int16_t>(cy - kMaxR), kMaxR * 2, t.divider);

    // Animated rotating sweep line
    const float rad = static_cast<float>(sweepAngle_) * 0.01745329f;
    const int16_t sx = static_cast<int16_t>(cx + cosf(rad) * kMaxR);
    const int16_t sy = static_cast<int16_t>(cy + sinf(rad) * kMaxR);
    p.drawLine(cx, cy, sx, sy, t.accentBright);
    p.fillCircle(cx, cy, 2, t.textPrimary);

    // Plot every live nearby device stably by MAC hash angle and RSSI radius
    for (uint8_t i = 0; i < blipCount_; ++i) {
        const auto& b = blips_[i];
        const uint16_t deg = FinderTracker::angleForMac(b.mac);
        const uint8_t r = FinderTracker::radiusForRssi(b.rssi, kMaxR - 3);
        const float a = static_cast<float>(deg) * 0.01745329f;
        const int16_t bx = static_cast<int16_t>(cx + cosf(a) * r);
        const int16_t by = static_cast<int16_t>(cy + sinf(a) * r);
        const auto z = FinderTracker::zoneFor(b.rssi, false);
        const uint16_t col = z == ProximityZone::Near ? t.ok
                           : z == ProximityZone::Hot  ? t.accentBright
                           : z == ProximityZone::Warm ? t.warn
                                                      : t.textDim;
        const bool isSel = (i == blipSel_);
        if (isSel) p.drawCircle(bx, by, 5, t.textPrimary);
        p.fillCircle(bx, by, isSel ? 3 : 2, col);
    }

    // Right info panel: crystal-clear list readout for selected blip
    const int16_t rx = static_cast<int16_t>(card.x + 100);
    const int16_t rw = static_cast<int16_t>(card.right() - rx - 8);
    char hdr[28];
    snprintf(hdr, sizeof(hdr), "%u nearby · %s", static_cast<unsigned>(blipCount_),
             target_.source == FinderSource::Ble ? "BLE" : "AP");
    p.drawTextMidLeft(hdr, rx, static_cast<int16_t>(card.y + 13), t.accentBright, ui::FontRole::Micro);

    if (blipCount_ == 0) {
        p.drawTextMidLeft("Sweeping...", rx, static_cast<int16_t>(card.y + 42),
                          t.textPrimary, ui::FontRole::Title);
        p.drawTextMidLeft("Wait for signal", rx, static_cast<int16_t>(card.y + 58),
                          t.textDim, ui::FontRole::Micro);
    } else {
        const auto& b = blips_[blipSel_];
        const auto z = FinderTracker::zoneFor(b.rssi, false);
        const uint16_t col = z == ProximityZone::Near ? t.ok
                           : z == ProximityZone::Hot  ? t.accentBright
                           : z == ProximityZone::Warm ? t.warn
                                                      : t.textDim;
        p.drawTextEllipsized(b.name, rx, static_cast<int16_t>(card.y + 30), rw,
                             t.textPrimary, ui::FontRole::Title);

        char dbm[16], dist[12];
        snprintf(dbm, sizeof(dbm), "%d dBm", static_cast<int>(b.rssi));
        FinderTracker::formatDistance(b.rssi, dist, sizeof(dist));
        p.drawTextMidLeft(dbm, rx, static_cast<int16_t>(card.y + 47), col, ui::FontRole::Mono);
        ui::drawBadge(p, t, static_cast<int16_t>(card.right() - 8), static_cast<int16_t>(card.y + 47),
                      dist, t.bg, col);

        ui::drawProgressBar(p, t, {rx, static_cast<int16_t>(card.y + 58), rw, 5},
                            FinderTracker::rssiToPct(b.rssi), col);

        char selIdx[28];
        snprintf(selIdx, sizeof(selIdx), "< %u/%u >  Ent=Lock",
                 static_cast<unsigned>(blipSel_ + 1), static_cast<unsigned>(blipCount_));
        p.drawTextEllipsized(selIdx, rx, static_cast<int16_t>(card.y + 74), rw,
                             t.textSecondary, ui::FontRole::Micro);
    }

    // Honest technical note: rings = estimated distance, angle = device slot (no compass on board).
    p.drawTextMidLeft("Ring=dist · Slot=ID", rx, static_cast<int16_t>(card.bottom() - 9),
                      t.textDim, ui::FontRole::Micro);
}

void FinderModule::renderGuide(const ui::Theme& t, ui::BandPainter& p,
                               const ui::Rect& card, uint32_t now) const {
    const bool stale = tracker_.isStale(now);
    const ProximityZone z = FinderTracker::zoneFor(tracker_.smoothed(), stale);
    const SignalTrend tr = tracker_.trend(now);
    const int8_t delta = tracker_.trendDelta();
    const uint8_t pct = stale ? 0 : FinderTracker::rssiToPct(tracker_.smoothed());
    const uint16_t zoneCol = z == ProximityZone::Near ? t.ok
                           : z == ProximityZone::Hot  ? t.accentBright
                           : z == ProximityZone::Warm ? t.warn
                                                      : t.textDim;

    // Header row: Name + Sound pill
    ui::drawBadge(p, t, card.right() - 8, card.y + 12, soundOn_ ? "SND" : "MUTE",
                  soundOn_ ? t.ok : t.textDim, t.bg);
    p.drawTextEllipsized(target_.name, card.x + 9, card.y + 12,
                         static_cast<int16_t>(card.w - 58), t.textPrimary, ui::FontRole::Title);

    // Left directional guidance box (delta-RSSI warmer/colder cue)
    const ui::Rect dirBox{static_cast<int16_t>(card.x + 8), static_cast<int16_t>(card.y + 24), 60, 56};
    p.fillRoundRect(dirBox, 7, t.bg);
    const uint16_t dirCol = tr == SignalTrend::Here    ? t.ok
                          : tr == SignalTrend::Closer  ? t.ok
                          : tr == SignalTrend::Farther ? t.danger
                          : tr == SignalTrend::Hold    ? t.accentBright
                                                       : t.textDim;
    const int16_t dx = dirBox.midX();
    if (tr == SignalTrend::Closer) {
        p.fillTriangle(dx, dirBox.y + 9, dx - 12, dirBox.y + 25, dx + 12, dirBox.y + 25, dirCol);
    } else if (tr == SignalTrend::Farther) {
        p.fillTriangle(dx, dirBox.y + 25, dx - 12, dirBox.y + 9, dx + 12, dirBox.y + 9, dirCol);
    } else if (tr == SignalTrend::Here) {
        p.fillCircle(dx, dirBox.y + 17, 9, dirCol);
    } else {
        p.drawHLine(dx - 10, dirBox.y + 17, 20, dirCol);
        p.fillTriangle(dx + 12, dirBox.y + 17, dx + 6, dirBox.y + 12, dx + 6, dirBox.y + 22, dirCol);
        p.fillTriangle(dx - 12, dirBox.y + 17, dx - 6, dirBox.y + 12, dx - 6, dirBox.y + 22, dirCol);
    }
    p.drawTextMidCentered(FinderTracker::trendLabel(tr), dx, dirBox.y + 36, dirCol, ui::FontRole::Title);
    char dBuf[12];
    if (stale) snprintf(dBuf, sizeof(dBuf), "--");
    else if (delta > 0) snprintf(dBuf, sizeof(dBuf), "+%d dB", static_cast<int>(delta));
    else if (delta < 0) snprintf(dBuf, sizeof(dBuf), "%d dB", static_cast<int>(delta));
    else snprintf(dBuf, sizeof(dBuf), "step");
    p.drawTextMidCentered(dBuf, dx, dirBox.y + 48, t.textSecondary, ui::FontRole::Micro);

    // Right readout: big RSSI + ~distance + bar + sparkline
    const int16_t rx = static_cast<int16_t>(dirBox.right() + 8);
    const int16_t rw = static_cast<int16_t>(card.right() - rx - 8);
    char rssiBuf[12], distBuf[12];
    if (stale) snprintf(rssiBuf, sizeof(rssiBuf), "--");
    else snprintf(rssiBuf, sizeof(rssiBuf), "%d", static_cast<int>(tracker_.smoothed()));
    FinderTracker::formatDistance(tracker_.smoothed(), distBuf, sizeof(distBuf));

    p.drawTextMidLeft(rssiBuf, rx, card.y + 36, zoneCol, ui::FontRole::Hero);
    const int16_t unitX = static_cast<int16_t>(rx + p.textWidth(rssiBuf, ui::FontRole::Hero) + 3);
    p.drawTextMidLeft("dBm", unitX, card.y + 40, t.textDim, ui::FontRole::Micro);
    if (!stale) {
        ui::drawBadge(p, t, card.right() - 8, card.y + 34, distBuf, t.bg, zoneCol);
    }
    ui::drawProgressBar(p, t, {rx, static_cast<int16_t>(card.y + 49), rw, 6}, pct, zoneCol);

    // Mini sparkline inside right zone
    const int16_t gy = static_cast<int16_t>(card.y + 59);
    const int16_t gh = 21;
    p.fillRoundRect(rx, gy, rw, gh, 4, t.bg);
    const uint8_t hc = tracker_.historyCount();
    const int16_t stepX = (rw - 4) / FinderTracker::kHistoryLen;
    for (uint8_t i = 0; i < hc; ++i) {
        const int8_t sample = tracker_.historyAt(i);
        const int16_t bx = static_cast<int16_t>(rx + 2 + i * stepX);
        if (sample == FinderTracker::kNoSample) {
            p.fillRect(bx, static_cast<int16_t>(gy + gh - 4), 2, 2, t.textDim);
            continue;
        }
        const uint8_t hp = FinderTracker::rssiToPct(sample);
        int16_t bh = static_cast<int16_t>((static_cast<uint16_t>(hp) * (gh - 5)) / 100u);
        if (bh < 2) bh = 2;
        p.fillRect(bx, static_cast<int16_t>(gy + gh - 3 - bh),
                   static_cast<int16_t>(stepX > 2 ? stepX - 1 : 2), bh,
                   (i + 1 == hc) ? zoneCol : t.accent);
    }

    // Clear bottom footer line
    char foot[48];
    if (target_.source == FinderSource::WifiClient) {
        snprintf(foot, sizeof(foot), "TX:%lu  Relay:%lu  Peak %d  Vol %u%%",
                 static_cast<unsigned long>(lastClientPkts_),
                 static_cast<unsigned long>(lastApRelay_),
                 tracker_.hasSample() ? static_cast<int>(tracker_.peak()) : 0,
                 static_cast<unsigned>(volumePct_));
    } else {
        snprintf(foot, sizeof(foot), "%s · Peak %d dBm · R=Radar · Vol %u%%",
                 locked_ ? "LOCK" : "AUTO",
                 tracker_.hasSample() ? static_cast<int>(tracker_.peak()) : 0,
                 static_cast<unsigned>(volumePct_));
    }
    p.drawTextEllipsized(foot, card.x + 9, card.bottom() - 8, card.w - 18, t.textDim, ui::FontRole::Micro);
}

void FinderModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const ui::Rect card{6, ui::Layout::kContentY + 4, ui::Layout::kW - 12, 98};
    ui::drawCard(p, t, card, false, 8);
    const uint32_t now = millis();

    if (radarView_ && target_.source != FinderSource::WifiClient && !infoOpen_) {
        renderRadar(t, p, card, now);
        return;
    }

    if (!target_.valid) {
        const char* title = target_.source == FinderSource::Ble ? "Scanning BLE..." : "Scanning WiFi...";
        p.drawTextMidCentered(title, ui::Layout::kW / 2, static_cast<int16_t>(card.midY() - 8),
                              t.textPrimary, ui::FontRole::Title);
        p.drawTextMidCentered("R=Radar · Tab=BLE/WiFi", ui::Layout::kW / 2,
                              static_cast<int16_t>(card.midY() + 10), t.textDim, ui::FontRole::Micro);
        return;
    }

    if (infoOpen_) {
        char macBuf[18];
        lan::formatMac(macBuf, target_.mac);
        p.drawTextEllipsized(target_.name, card.x + 10, card.y + 13, card.w - 64, t.textPrimary, ui::FontRole::Title);
        ui::drawBadge(p, t, card.right() - 10, card.y + 13, classifier::kindBadge(target_.kind),
                      t.accentBright, t.bg);
        p.drawHLine(card.x + 10, card.y + 25, card.w - 20, t.divider);

        char modelBuf[36];
        snprintf(modelBuf, sizeof(modelBuf), "%s (%u%%)", target_.modelHint, static_cast<unsigned>(target_.confidence));
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 38, card.w - 20, "Guess", modelBuf, t.accentBright);
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 53, card.w - 20, "Why", target_.reason, t.textPrimary);
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 68, card.w - 20, "MAC", macBuf,
                            target_.randomMac ? t.warn : t.textSecondary);
        if (target_.source == FinderSource::WifiClient) {
            char ipBuf[16];
            lan::formatIp(ipBuf, target_.ip);
            ui::drawKeyValueRow(p, t, card.x + 10, card.y + 83, card.w - 20, "IP", ipBuf, t.textPrimary);
        } else {
            char chBuf[24];
            snprintf(chBuf, sizeof(chBuf), "Ch %u  Vol %u%%", static_cast<unsigned>(target_.channel),
                     static_cast<unsigned>(volumePct_));
            ui::drawKeyValueRow(p, t, card.x + 10, card.y + 83, card.w - 20, "Link", chBuf, t.textSecondary);
        }
        return;
    }

    renderGuide(t, p, card, now);
}

void FinderModule::onExit(AppContext& ctx) {
    ctx.hal.audio.end();
    stopBackend();
    if (target_.source == FinderSource::WifiAp && !wifiWasConnected_) {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
    }
}

const ui::KeyHint* FinderModule::footerHints(size_t& outCount) const {
    if (infoOpen_) {
        static constexpr ui::KeyHint kInfo[] = {{"I/Esc", "Guide"}, {"M", "Sound"}};
        outCount = 2;
        return kInfo;
    }
    if (radarView_ && target_.source != FinderSource::WifiClient) {
        static constexpr ui::KeyHint kRadar[] = {{"←→", "Pick"}, {"Ent", "Lock"}, {"R", "Guide"}, {"Tab", "Src"}};
        outCount = 4;
        return kRadar;
    }
    if (target_.source == FinderSource::WifiClient) {
        static constexpr ui::KeyHint kLan[] = {{"M", "Sound"}, {"P", "Ping"}, {"I", "Info"}, {"Esc", "Back"}};
        outCount = 4;
        return kLan;
    }
    static constexpr ui::KeyHint kDef[] = {{"R", "Radar"}, {"M", "Sound"}, {"I", "Info"}, {"Tab", "Src"}};
    outCount = 4;
    return kDef;
}

} // namespace krax
