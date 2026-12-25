#include "FinderModule.hpp"
#include "core/AnimMath.hpp"
#include "core/DeviceClassifier.hpp"
#include "core/LanModel.hpp"
#include "core/Logger.hpp"
#include "services/ServiceHub.hpp"
#include <NimBLEDevice.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <cstdio>
#include <cstring>
#include <esp_wifi.h>
#include <freertos/portmacro.h>
#include <lwip/etharp.h>
#include <lwip/ip4_addr.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>
#include <new>

namespace krax {

namespace {

portMUX_TYPE g_sniffMux = portMUX_INITIALIZER_UNLOCKED;
uint8_t g_targetMac[6]{};
volatile bool g_sniffActive = false;
volatile bool g_hasTxSample = false;
volatile int8_t g_lastTxRssi = -100;
volatile uint32_t g_txPkts = 0;
volatile uint32_t g_apRelayPkts = 0;

inline bool IRAM_ATTR macEqual6(const uint8_t* a, const uint8_t* b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] &&
           a[3] == b[3] && a[4] == b[4] && a[5] == b[5];
}

void IRAM_ATTR promiscRxCb(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (!g_sniffActive || !buf) return;
    if (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA && type != WIFI_PKT_CTRL) return;
    const auto* pkt = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    const uint32_t len = pkt->rx_ctrl.sig_len;
    if (len < 14) return; // Need at least frame ctrl + duration + addr1 + 4-byte FCS
    const uint8_t* f = pkt->payload;
    const uint8_t ftype = (f[0] >> 2) & 0x03u;
    const bool hasAddr2 = (ftype == 0 || ftype == 2) ? (len >= 20) : (len >= 20);

    portENTER_CRITICAL_ISR(&g_sniffMux);
    if (hasAddr2 && macEqual6(f + 10, g_targetMac)) {
        // Transmitter address matches target client -> direct client RF RSSI.
        g_lastTxRssi = static_cast<int8_t>(pkt->rx_ctrl.rssi);
        g_hasTxSample = true;
        g_txPkts = g_txPkts + 1;
    } else if (macEqual6(f + 4, g_targetMac)) {
        g_apRelayPkts = g_apRelayPkts + 1;
    }
    portEXIT_CRITICAL_ISR(&g_sniffMux);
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
    map_.invalidate();
    mapOpen_ = resetPending_ = false;
    sweepId_ = 0;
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
    if (ctx.services) {
        ctx.services->net.suspendAutoConnect(true);
    }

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
            const bool online = ctx.services && ctx.services->net.isOnlineMode();
            if (!online) {
                WiFi.disconnect(true, false);
                WiFi.mode(WIFI_OFF);
            }
        }
        NimBLEDevice::init("");
        NimBLEDevice::setPower(ESP_PWR_LVL_P6);
        backendActive_ = true;
        startBleSweep();
    } else if (target_.source == FinderSource::WifiAp) {
        backendActive_ = true;
        startWifiApScan(ctx);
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
    if (target_.source == FinderSource::WifiAp) {
        if (scanning_) esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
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
    if (WiFi.status() == WL_CONNECTED) {
        // Lower BLE scan duty cycle to avoid starving ESP32-S3 single-radio WiFi coexistence.
        scan->setInterval(120);
        scan->setWindow(40);
    } else {
        scan->setInterval(60);
        scan->setWindow(45);
    }
    scanning_ = true;
    ++sweepId_;
    sweepStartMs_ = millis();
    scan->start(1, nullptr, false);
}

void FinderModule::startWifiApScan(AppContext& ctx) {
    scanning_ = false;
    if (!WiFi.mode(WIFI_STA) || !NetService::waitForStaReady()) {
        nextSweepMs_ = millis() + 450u;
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
    wifiScanSeq_ = NetService::currentScanSeq() + 1u;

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
        ++sweepId_;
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
    if (nf) {
        LOCK_TCPIP_CORE();
        etharp_request(nf, &dest);
        UNLOCK_TCPIP_CORE();
    }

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
    if (nf) {
        LOCK_TCPIP_CORE();
        lastPingOk_ = (etharp_find_addr(nf, &dest, &ethRet, &ipRet) >= 0);
        UNLOCK_TCPIP_CORE();
    } else {
        lastPingOk_ = false;
    }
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

    copyReversedMac(dev->getAddress().getNative(), target_.mac);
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
                const size_t extra = mfg.size() - 2;
                sig.mfgLen = extra > 255 ? 255 : static_cast<uint8_t>(extra);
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
    // Only the current locked sweep may contribute to the grid. Tracker values
    // can include a cached selection or a clamped, invalid radio reading.
    int mapReading = SignalMap::empty;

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
                copyReversedMac(dev.getAddress().getNative(), mac);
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
                        mapReading = dev.getRSSI();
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
            uint8_t scanStatus = 0;
            if (NetService::isScanDone(wifiScanSeq_, scanStatus)) {
                if (scanStatus != 0) {
                    esp_wifi_clear_ap_list();
                    WiFi.scanDelete();
                    scanning_ = false;
                    nextSweepMs_ = nowMs + 350u;
                    return;
                }
                wifi_ap_record_t* recs = nullptr;
                const uint16_t n = NetService::takeScanRecords(recs, true);
                bool found = false;
                int bestIdx = -1;
                int8_t bestRssi = -127;
                for (uint16_t i = 0; i < n && recs != nullptr; ++i) {
                    const auto& ap = recs[i];
                    const char* ssid = ap.ssid[0] ? reinterpret_cast<const char*>(ap.ssid) : "Hidden AP";
                    upsertBlip(ap.bssid, ap.rssi, ap.primary,
                               classifier::isLocallyAdministeredMac(ap.bssid),
                               DeviceKind::Router, ssid, nowMs);
                    if (locked_) {
                        if (memcmp(ap.bssid, target_.mac, 6) == 0) {
                            target_.channel = ap.primary;
                            mapReading = ap.rssi;
                            tracker_.push(ap.rssi, nowMs);
                            found = true;
                        }
                    } else if (ap.rssi > bestRssi) {
                        bestRssi = ap.rssi;
                        bestIdx = static_cast<int>(i);
                    }
                }
                pruneBlips(nowMs);
                if (!locked_ && bestIdx >= 0 && recs != nullptr) {
                    const auto& ap = recs[bestIdx];
                    memcpy(target_.mac, ap.bssid, 6);
                    target_.channel = ap.primary;
                    target_.randomMac = classifier::isLocallyAdministeredMac(ap.bssid);
                    snprintf(target_.name, sizeof(target_.name), "%s",
                             ap.ssid[0] ? reinterpret_cast<const char*>(ap.ssid) : "Hidden AP");
                    DeviceSignals sig{};
                    memcpy(sig.mac, ap.bssid, 6);
                    sig.macValid = true;
                    sig.name = target_.name;
                    sig.isAp = true;
                    sig.hidden = (ap.ssid[0] == 0);
                    fillTargetIdentity(target_, sig);
                    target_.valid = true;
                    tracker_.push(bestRssi, nowMs);
                    found = true;
                }
                delete[] recs;
                if (!found && target_.valid) tracker_.pushGap();
                scanning_ = false;
                nextSweepMs_ = nowMs + 140u;
                ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            } else if (static_cast<uint32_t>(nowMs - sweepStartMs_) > 4500u) {
                esp_wifi_scan_stop();
                esp_wifi_clear_ap_list();
                WiFi.scanDelete();
                scanning_ = false;
                nextSweepMs_ = nowMs + 300u;
            }
        } else if (static_cast<int32_t>(nowMs - nextSweepMs_) >= 0) {
            startWifiApScan(ctx);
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

    if (resetPending_ && nowMs - resetAt_ >= 2500u) {
        resetPending_ = false;
        ctx.requestDirty(Dirty::Footer);
    }
    if (mapOpen_ && map_.update(nowMs, sweepId_, mapReading, nowMs - sweepStartMs_)) {
        ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
    }

    // Refresh stale state and animate the waiting scene.
    const bool animate = !mapOpen_ || map_.state() != SignalMap::State::Saved;
    if (animate && !infoOpen_ && static_cast<uint32_t>(nowMs - lastRenderMs_) >= (radarView_ ? 140u : 260u)) {
        lastRenderMs_ = nowMs;
        sweepAngle_ = static_cast<uint16_t>((sweepAngle_ + 20u) % 360u);
        ctx.requestDirty(Dirty::Content);
    }
}

ModuleResult FinderModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    const bool mapKey = ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
                        (ev.ch == 'g' || ev.ch == 'G');
    if (mapOpen_) {
        if (ev.type != KeyEventType::Press) return ModuleResult::Stay;
        if (resetPending_) {
            resetPending_ = false;
            ctx.requestDirty(Dirty::Footer);
            if (ev.code == KeyCode::Enter && millis() - resetAt_ < 2500u) {
                map_.begin(sweepId_, millis());
                ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
                return ModuleResult::Stay;
            }
            if (ev.isBack()) return ModuleResult::Stay;
        }
        if (ev.isBack() || mapKey) {
            mapOpen_ = false;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
        } else if (ev.code == KeyCode::Space) {
            map_.resume(sweepId_, millis());
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        } else if (ev.code == KeyCode::Enter) {
            resetPending_ = true;
            resetAt_ = millis();
            ctx.requestDirty(Dirty::Footer);
        } else if (ev.isUp() || ev.isDown() || ev.isLeft() || ev.isRight()) {
            const int dx = int(ev.isRight()) - int(ev.isLeft());
            const int dy = int(ev.isDown()) - int(ev.isUp());
            if (!map_.move(dx, dy, sweepId_, millis()))
                ctx.showToastTone("Grid edge", ToastTone::Warn);
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        } else if (ev.code == KeyCode::Char && (ev.ch == 'm' || ev.ch == 'M')) {
            setSoundEnabled(ctx, !soundOn_);
            ctx.showToastTone(soundOn_ ? "Sound ON" : "Sound muted", ToastTone::Info);
        }
        return ModuleResult::Stay;
    }
    if (mapKey && !infoOpen_ && !radarView_ && locked_ && target_.valid &&
        target_.source != FinderSource::WifiClient) {
        mapOpen_ = true;
        map_.resume(sweepId_, millis());
        ctx.requestDirty(Dirty::Content | Dirty::Footer | Dirty::StatusBar);
        return ModuleResult::Stay;
    }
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
            ctx.showToastTone(radarView_ ? "Nearby devices" : "Signal guide", ToastTone::Info);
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
    } else if (ev.type == KeyEventType::Press && ev.isSelect()) {
        map_.invalidate();
        if (radarView_ && blipCount_ > 0 && target_.source != FinderSource::WifiClient) {
            const auto& b = blips_[blipSel_];
            const FinderSource src = target_.source;
            target_ = FinderTarget{};
            target_.source = src;
            memcpy(target_.mac, b.mac, 6);
            target_.channel = b.channel;
            target_.randomMac = b.randomMac;
            target_.kind = b.kind;
            if (target_.kind == DeviceKind::Unknown && target_.source == FinderSource::Ble) {
                DeviceSignals sig{};
                memcpy(sig.mac, b.mac, 6);
                sig.macValid = true;
                sig.randomMac = b.randomMac;
                sig.name = b.name[0] ? b.name : nullptr;
                fillTargetIdentity(target_, sig);
            }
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
            map_.invalidate();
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
    if (mapOpen_) {
        const bool saved = map_.state() == SignalMap::State::Saved;
        const bool lost = map_.state() == SignalMap::State::Lost;
        outColor = saved ? t.ok : lost ? t.warn : t.accentBright;
        snprintf(out, maxLen, "%s %s", src, saved ? "SAVED" : lost ? "LOST" : "WAIT");
    } else if (radarView_ && target_.source != FinderSource::WifiClient) {
        snprintf(out, maxLen, "%s %u", src, static_cast<unsigned>(blipCount_));
        outColor = t.accentBright;
    } else snprintf(out, maxLen, "%s %s", src, FinderTracker::zoneLabel(z));
    return true;
}

int8_t FinderModule::scanRailPhase(uint32_t nowMs) const {
    if (infoOpen_) return -1;
    return pingPongPhase(nowMs - sweepStartMs_);
}

void FinderModule::onExit(AppContext& ctx) {
    ctx.hal.audio.end();
    stopBackend();
    if (ctx.services) {
        ctx.services->net.suspendAutoConnect(false);
    }
    if (!wifiWasConnected_) {
        const bool online = ctx.services && ctx.services->net.isOnlineMode();
        if (online) {
            if (target_.source == FinderSource::WifiAp) {
                WiFi.mode(WIFI_STA);
            }
        } else if (WiFi.getMode() != WIFI_OFF) {
            WiFi.disconnect(true, false);
            WiFi.mode(WIFI_OFF);
        }
    }
}

} // namespace krax
