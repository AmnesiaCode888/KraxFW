#include "WifiLanModule.hpp"
#include "core/FinderModel.hpp"
#include "core/LanModel.hpp"
#include "core/Logger.hpp"
#include "ui/Layout.hpp"
#include <ESPmDNS.h>
#include <WiFi.h>
#include <cstdio>
#include <cstring>
#include <errno.h>
#include <esp_wifi.h>
#include <fcntl.h>
#include <lwip/etharp.h>
#include <lwip/ip4_addr.h>
#include <lwip/netif.h>
#include <lwip/sockets.h>

namespace krax {

namespace {

struct PortSpec {
    uint16_t port;
    uint16_t bit;
};

constexpr PortSpec kProbePorts[] = {
    {62078, LanPort::AppleMob},
    {9100,  LanPort::RawPrint},
    {554,   LanPort::Rtsp},
    {3389,  LanPort::Rdp},
    {8009,  LanPort::Cast8009},
    {8008,  LanPort::Cast8008},
    {631,   LanPort::Ipp},
    {548,   LanPort::Afp},
    {445,   LanPort::Smb},
    {5000,  LanPort::DsmUpnp},
    {22,    LanPort::Ssh},
    {80,    LanPort::Http},
    {443,   LanPort::Https},
    {8080,  LanPort::HttpAlt},
};
constexpr uint8_t kProbePortCount = sizeof(kProbePorts) / sizeof(kProbePorts[0]);

struct MdnsSpec {
    const char* service;
    uint16_t bit;
};

constexpr MdnsSpec kMdnsSpecs[] = {
    {"_airplay",         MdnsSvc::AirPlay},
    {"_googlecast",      MdnsSvc::GoogleCast},
    {"_ipp",             MdnsSvc::Ipp},
    {"_hap",             MdnsSvc::HomeKit},
    {"_spotify-connect", MdnsSvc::Spotify},
    {"_companion-link",  MdnsSvc::AppleComp},
    {"_smb",             MdnsSvc::Smb},
    {"_ssh",             MdnsSvc::Ssh},
    {"_workstation",     MdnsSvc::Workstn},
};
constexpr uint8_t kMdnsSpecCount = sizeof(kMdnsSpecs) / sizeof(kMdnsSpecs[0]);

int8_t pingPongPhase(uint32_t elapsedMs) {
    const uint32_t p = (elapsedMs / 10u) % 200u;
    return static_cast<int8_t>(p <= 100u ? p : 200u - p);
}

bool ipEqual(const uint8_t a[4], const uint8_t b[4]) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

void copyIp(uint8_t dst[4], const IPAddress& ip) {
    dst[0] = ip[0];
    dst[1] = ip[1];
    dst[2] = ip[2];
    dst[3] = ip[3];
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
    keepWifiOnExit_ = false;
    stage_ = ScanStage::Idle;
    apScanning_ = false;
    showPass_ = false;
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
        } else if (ctx.hal.wifiCreds.find(chosen.ssid, savedPass)) {
            beginConnect(ctx, chosen.ssid, savedPass);
        } else {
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

    // 3. Otherwise scan APs so user can pick a network (saved networks show SAVED badge!).
    WiFi.mode(WIFI_STA);
    startApScan(ctx);
    ctx.requestDirty(Dirty::All);
}

void WifiLanModule::startApScan(AppContext& ctx) {
    view_ = View::PickAp;
    WiFi.scanDelete();
    wifi_scan_config_t cfg{};
    cfg.show_hidden = false;
    cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    cfg.scan_time.active.min = 80;
    cfg.scan_time.active.max = 220;
    if (esp_wifi_scan_start(&cfg, false) == ESP_OK) {
        apScanning_ = true;
        stageStartMs_ = millis();
    } else {
        apScanning_ = false;
        ctx.showToastTone("WiFi scan failed", ToastTone::Warn);
    }
    ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
}

void WifiLanModule::collectAps(int n) {
    WifiCredsStore::List saved{};
    const auto res = WifiCredsStore().load();
    if (res.ok()) saved = res.value;

    apCount_ = 0;
    for (int i = 0; i < n && apCount_ < kMaxAps; ++i) {
        const auto* ap = static_cast<const wifi_ap_record_t*>(WiFi.getScanInfoByIndex(i));
        if (!ap || ap->ssid[0] == 0) continue;

        // Deduplicate by SSID keeping strongest AP.
        int existing = -1;
        for (uint16_t k = 0; k < apCount_; ++k) {
            if (strcmp(aps_[k].ssid, reinterpret_cast<const char*>(ap->ssid)) == 0) {
                existing = k;
                break;
            }
        }
        if (existing >= 0) {
            if (ap->rssi > aps_[existing].rssi) {
                aps_[existing].rssi = ap->rssi;
                aps_[existing].channel = ap->primary;
            }
            continue;
        }

        auto& dst = aps_[apCount_++];
        snprintf(dst.ssid, sizeof(dst.ssid), "%s", reinterpret_cast<const char*>(ap->ssid));
        dst.rssi = ap->rssi;
        dst.auth = ap->authmode;
        dst.channel = ap->primary;
        dst.saved = false;
        for (uint8_t s = 0; s < saved.count; ++s) {
            if (strcmp(saved.entries[s].ssid, dst.ssid) == 0) {
                dst.saved = true;
                break;
            }
        }
    }

    // Sort: saved first, then strongest RSSI.
    for (uint16_t i = 1; i < apCount_; ++i) {
        const ApChoice key = aps_[i];
        int16_t j = static_cast<int16_t>(i) - 1;
        while (j >= 0 && ((aps_[j].saved < key.saved) ||
               (aps_[j].saved == key.saved && aps_[j].rssi < key.rssi))) {
            aps_[j + 1] = aps_[j];
            --j;
        }
        aps_[j + 1] = key;
    }
    apList_.selected = 0;
    apList_.scrollOffset = 0;
    apList_.configure(apCount_, 5);
    apScanning_ = false;
}

void WifiLanModule::openPasswordFor(const ApChoice& ap, const char* initialPass) {
    snprintf(targetSsid_, sizeof(targetSsid_), "%s", ap.ssid);
    snprintf(passBuf_, sizeof(passBuf_), "%s", initialPass ? initialPass : "");
    passLen_ = static_cast<uint8_t>(strlen(passBuf_));
    showPass_ = false;
    view_ = View::Password;
}

void WifiLanModule::beginConnect(AppContext& ctx, const char* ssid, const char* pass) {
    stopLanDiscovery();
    snprintf(targetSsid_, sizeof(targetSsid_), "%s", ssid);
    snprintf(passBuf_, sizeof(passBuf_), "%s", pass ? pass : "");
    passLen_ = static_cast<uint8_t>(strlen(passBuf_));

    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, false);
    if (passBuf_[0]) {
        WiFi.begin(targetSsid_, passBuf_);
    } else {
        WiFi.begin(targetSsid_);
    }
    view_ = View::Connecting;
    stageStartMs_ = millis();
    ctx.requestDirty(Dirty::All);
}

void WifiLanModule::stopLanDiscovery() {
    for (auto& s : probes_) {
        if (s.fd >= 0) {
            close(s.fd);
            s.fd = -1;
        }
    }
    if (ssdpFd_ >= 0) {
        close(ssdpFd_);
        ssdpFd_ = -1;
    }
    if (mdnsStarted_) {
        MDNS.end();
        mdnsStarted_ = false;
    }
    stage_ = ScanStage::Idle;
}

void WifiLanModule::startLanDiscovery(AppContext& ctx) {
    stopLanDiscovery();
    view_ = View::LanList;
    hostCount_ = 0;
    hostList_.selected = 0;
    hostList_.scrollOffset = 0;
    hostList_.configure(0, 5);

    copyIp(selfIp_, WiFi.localIP());
    copyIp(gatewayIp_, WiFi.gatewayIP());
    lan::buildSubnetPrefix(selfIp_, subnetPrefix_);

    // Seed gateway immediately so router appears first.
    uint8_t gwMac[6]{};
    const uint8_t* bssid = WiFi.BSSID();
    if (bssid) memcpy(gwMac, bssid, 6);
    if (gatewayIp_[0] != 0) {
        const int gwIdx = upsertHost(gatewayIp_, gwMac);
        if (gwIdx >= 0) {
            hosts_[gwIdx].isGateway = true;
            reclassifyHost(gwIdx);
        }
    }

    arpCursor_ = 1;
    mdnsIdx_ = 0;
    probeHost_ = 0;
    probePortIdx_ = 0;
    stage_ = ScanStage::ArpSweep;
    stageStartMs_ = millis();
    stepMs_ = stageStartMs_;

    if (!mdnsStarted_) {
        mdnsStarted_ = MDNS.begin("kraxfw");
    }

    // Open non-blocking SSDP M-SEARCH UDP socket.
    ssdpFd_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (ssdpFd_ >= 0) {
        const int fl = fcntl(ssdpFd_, F_GETFL, 0);
        fcntl(ssdpFd_, F_SETFL, fl | O_NONBLOCK);
        struct sockaddr_in mcast{};
        mcast.sin_family = AF_INET;
        mcast.sin_port = htons(1900);
        mcast.sin_addr.s_addr = inet_addr("239.255.255.250");
        const char* req =
            "M-SEARCH * HTTP/1.1\r\n"
            "HOST: 239.255.255.250:1900\r\n"
            "MAN: \"ssdp:discover\"\r\n"
            "MX: 2\r\n"
            "ST: ssdp:all\r\n\r\n";
        sendto(ssdpFd_, req, strlen(req), 0, reinterpret_cast<struct sockaddr*>(&mcast), sizeof(mcast));
    }

    ctx.requestDirty(Dirty::All);
}

int WifiLanModule::upsertHost(const uint8_t ip[4], const uint8_t mac[6]) {
    if (ipEqual(ip, selfIp_)) return -1;
    for (uint16_t i = 0; i < hostCount_; ++i) {
        if (ipEqual(hosts_[i].ip, ip)) {
            if (mac && !lan::isZeroMac(mac) && lan::isZeroMac(hosts_[i].mac)) {
                memcpy(hosts_[i].mac, mac, 6);
                reclassifyHost(i);
            }
            return i;
        }
    }
    if (hostCount_ >= kMaxHosts) return -1;
    auto& h = hosts_[hostCount_];
    h = LanHost{};
    memcpy(h.ip, ip, 4);
    if (mac) memcpy(h.mac, mac, 6);
    h.isGateway = ipEqual(ip, gatewayIp_);
    char ipStr[16];
    lan::formatIp(ipStr, ip);
    snprintf(h.name, sizeof(h.name), "%s", ipStr);
    reclassifyHost(hostCount_);
    ++hostCount_;
    hostList_.configure(hostCount_, 5);
    return hostCount_ - 1;
}

void WifiLanModule::reclassifyHost(int idx, const char* extraText) {
    if (idx < 0 || idx >= hostCount_) return;
    auto& h = hosts_[idx];
    DeviceSignals sig{};
    memcpy(sig.mac, h.mac, 6);
    sig.macValid = !lan::isZeroMac(h.mac);
    sig.name = h.name;
    sig.extraText = extraText;
    sig.portMask = h.portMask;
    sig.mdnsMask = h.mdnsMask;
    sig.isGateway = h.isGateway;
    const auto id = classifier::classify(sig);
    h.kind = id.kind;
    h.confidence = id.confidence;
    h.vendor = id.vendor;
    snprintf(h.modelHint, sizeof(h.modelHint), "%s", id.modelHint);
    snprintf(h.reason, sizeof(h.reason), "%s", id.reason);
}

void WifiLanModule::sortHosts() {
    for (uint16_t i = 1; i < hostCount_; ++i) {
        const LanHost key = hosts_[i];
        int16_t j = static_cast<int16_t>(i) - 1;
        while (j >= 0 && ((hosts_[j].isGateway < key.isGateway) ||
               (hosts_[j].isGateway == key.isGateway && hosts_[j].ip[3] > key.ip[3]))) {
            hosts_[j + 1] = hosts_[j];
            --j;
        }
        hosts_[j + 1] = key;
    }
}

void WifiLanModule::stepArpSweep(uint32_t nowMs) {
    struct netif* nf = netif_default;
    if (!nf) {
        stage_ = ScanStage::Done;
        return;
    }

    // Send 14 ARP requests per tick (~1.8 s for whole /24 without stalling UI).
    if (arpCursor_ <= 254 && static_cast<int32_t>(nowMs - stepMs_) >= 0) {
        for (int k = 0; k < 14 && arpCursor_ <= 254; ++k, ++arpCursor_) {
            if (arpCursor_ == selfIp_[3]) continue;
            ip4_addr_t ip{};
            IP4_ADDR(&ip, subnetPrefix_[0], subnetPrefix_[1], subnetPrefix_[2], arpCursor_);
            etharp_request(nf, &ip);
        }
        stepMs_ = nowMs + 35u;
    }

    // Harvest resolved ARP table entries live.
    bool changed = false;
    for (size_t i = 0; i < ARP_TABLE_SIZE; ++i) {
        ip4_addr_t* ipOut = nullptr;
        struct netif* nfOut = nullptr;
        struct eth_addr* ethOut = nullptr;
        if (etharp_get_entry(i, &ipOut, &nfOut, &ethOut) && ipOut && ethOut) {
            const uint8_t ipBytes[4] = {
                ip4_addr1(ipOut), ip4_addr2(ipOut), ip4_addr3(ipOut), ip4_addr4(ipOut)
            };
            if (ipBytes[0] == subnetPrefix_[0] && ipBytes[1] == subnetPrefix_[1] && ipBytes[2] == subnetPrefix_[2]) {
                const uint16_t prev = hostCount_;
                upsertHost(ipBytes, ethOut->addr);
                if (hostCount_ != prev) changed = true;
            }
        }
    }
    if (changed) sortHosts();

    if (arpCursor_ > 254 && static_cast<uint32_t>(nowMs - stageStartMs_) >= 2100u) {
        stage_ = ScanStage::MdnsQuery;
        stageStartMs_ = nowMs;
        stepMs_ = nowMs;
    }
}

void WifiLanModule::stepMdns() {
    if (!mdnsStarted_ || mdnsIdx_ >= kMdnsSpecCount) {
        stage_ = ScanStage::SsdpListen;
        stageStartMs_ = millis();
        return;
    }
    const auto& spec = kMdnsSpecs[mdnsIdx_++];
    const int n = MDNS.queryService(spec.service, "tcp");
    for (int i = 0; i < n; ++i) {
        const IPAddress ip = MDNS.IP(i);
        uint8_t ipb[4];
        copyIp(ipb, ip);
        if (ipb[0] == 0) continue;
        const int idx = upsertHost(ipb, nullptr);
        if (idx >= 0) {
            hosts_[idx].mdnsMask |= spec.bit;
            const String hn = MDNS.hostname(i);
            if (hn.length() > 0) {
                snprintf(hosts_[idx].name, sizeof(hosts_[idx].name), "%s", hn.c_str());
            }
            reclassifyHost(idx);
        }
    }
    sortHosts();
}

void WifiLanModule::stepSsdp(uint32_t nowMs) {
    if (ssdpFd_ >= 0) {
        char buf[768];
        struct sockaddr_in from{};
        for (int tries = 0; tries < 6; ++tries) {
            socklen_t fromLen = sizeof(from);
            const ssize_t n = recvfrom(ssdpFd_, buf, sizeof(buf) - 1, 0,
                                       reinterpret_cast<struct sockaddr*>(&from), &fromLen);
            if (n <= 0) break;
            buf[n] = '\0';
            const uint32_t addr = ntohl(from.sin_addr.s_addr);
            const uint8_t ipb[4] = {
                static_cast<uint8_t>((addr >> 24) & 0xFF),
                static_cast<uint8_t>((addr >> 16) & 0xFF),
                static_cast<uint8_t>((addr >> 8) & 0xFF),
                static_cast<uint8_t>(addr & 0xFF),
            };
            const int idx = upsertHost(ipb, nullptr);
            if (idx >= 0) {
                char srv[96]{};
                if (lan::extractHeaderValue(buf, "SERVER", srv, sizeof(srv)) ||
                    lan::extractHeaderValue(buf, "ST", srv, sizeof(srv))) {
                    reclassifyHost(idx, srv);
                }
            }
        }
    }
    if (static_cast<uint32_t>(nowMs - stageStartMs_) >= 900u) {
        if (ssdpFd_ >= 0) {
            close(ssdpFd_);
            ssdpFd_ = -1;
        }
        sortHosts();
        stage_ = ScanStage::PortProbe;
        stageStartMs_ = nowMs;
        probeHost_ = 0;
        probePortIdx_ = 0;
    }
}

void WifiLanModule::stepPortProbe(uint32_t nowMs) {
    // 1. Poll in-flight non-blocking connect sockets.
    bool anyActive = false;
    for (auto& s : probes_) {
        if (s.fd < 0) continue;
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(s.fd, &wfds);
        struct timeval tv{0, 0};
        const int ready = select(s.fd + 1, nullptr, &wfds, nullptr, &tv);
        if (ready > 0 && FD_ISSET(s.fd, &wfds)) {
            int err = -1;
            socklen_t len = sizeof(err);
            if (getsockopt(s.fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 &&
                err == 0 && s.hostIdx >= 0 && s.hostIdx < hostCount_) {
                hosts_[s.hostIdx].portMask |= s.portBit;
                reclassifyHost(s.hostIdx);
            }
            close(s.fd);
            s.fd = -1;
        } else if (static_cast<int32_t>(nowMs - s.deadlineMs) >= 0) {
            close(s.fd);
            s.fd = -1;
        } else {
            anyActive = true;
        }
    }

    // 2. Refill empty slots.
    for (auto& s : probes_) {
        if (s.fd >= 0) continue;
        if (probeHost_ >= hostCount_) break;
        const int16_t curHost = probeHost_;
        const auto& h = hosts_[curHost];
        const auto& ps = kProbePorts[probePortIdx_++];
        if (probePortIdx_ >= kProbePortCount) {
            probePortIdx_ = 0;
            ++probeHost_;
        }

        const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd < 0) continue;
        const int fl = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        struct sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(ps.port);
        dst.sin_addr.s_addr = (static_cast<uint32_t>(h.ip[0])) |
                              (static_cast<uint32_t>(h.ip[1]) << 8) |
                              (static_cast<uint32_t>(h.ip[2]) << 16) |
                              (static_cast<uint32_t>(h.ip[3]) << 24);
        const int rc = connect(fd, reinterpret_cast<struct sockaddr*>(&dst), sizeof(dst));
        if (rc == 0) {
            hosts_[curHost].portMask |= ps.bit;
            reclassifyHost(curHost);
            close(fd);
        } else if (errno == EINPROGRESS) {
            s.fd = fd;
            s.hostIdx = curHost;
            s.portBit = ps.bit;
            s.deadlineMs = nowMs + 150u;
            anyActive = true;
        } else {
            close(fd);
        }
    }

    if (!anyActive && probeHost_ >= hostCount_) {
        sortHosts();
        stage_ = ScanStage::Done;
    }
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
        if (WiFi.getStatusBits() & WIFI_SCAN_DONE_BIT) {
            collectAps(WiFi.scanComplete());
            WiFi.scanDelete();
            ctx.requestDirty(Dirty::All);
        } else if (static_cast<uint32_t>(nowMs - stageStartMs_) > 9000u) {
            esp_wifi_scan_stop();
            WiFi.scanDelete();
            apScanning_ = false;
            ctx.requestDirty(Dirty::All);
        }
        return;
    }

    if (view_ == View::Connecting) {
        if (WiFi.status() == WL_CONNECTED) {
            ctx.hal.wifiCreds.upsert(targetSsid_, passBuf_);
            ctx.showToastTone("Connected & saved", ToastTone::Ok);
            startLanDiscovery(ctx);
        } else if (static_cast<uint32_t>(nowMs - stageStartMs_) > 14000u ||
                   WiFi.status() == WL_CONNECT_FAILED) {
            ctx.showToastTone("Connect failed", ToastTone::Err);
            startApScan(ctx);
        }
        return;
    }

    if (view_ == View::LanList || view_ == View::LanDetail) {
        if (stage_ == ScanStage::ArpSweep) {
            stepArpSweep(nowMs);
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        } else if (stage_ == ScanStage::MdnsQuery) {
            stepMdns();
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        } else if (stage_ == ScanStage::SsdpListen) {
            stepSsdp(nowMs);
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        } else if (stage_ == ScanStage::PortProbe) {
            stepPortProbe(nowMs);
            ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        }
    }
}

ModuleResult WifiLanModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (view_ == View::Password) {
        if (ev.isBack()) {
            if (ev.type == KeyEventType::Press && passLen_ > 0 && ev.rawByte != 0xFE) {
                passBuf_[--passLen_] = '\0';
                ctx.requestDirty(Dirty::Content);
            } else {
                startApScan(ctx);
            }
            return ModuleResult::Stay;
        }
        if (!ev.isPressOrRepeat()) return ModuleResult::Stay;
        if (ev.code == KeyCode::Enter) {
            beginConnect(ctx, targetSsid_, passBuf_);
        } else if (ev.code == KeyCode::Tab) {
            showPass_ = !showPass_;
            ctx.requestDirty(Dirty::Content);
        } else if (ev.code == KeyCode::Char && ev.ch >= 32 && ev.ch <= 126 && passLen_ < 64) {
            passBuf_[passLen_++] = ev.ch;
            passBuf_[passLen_] = '\0';
            ctx.requestDirty(Dirty::Content);
        } else if (ev.code == KeyCode::Space && passLen_ < 64) {
            passBuf_[passLen_++] = ' ';
            passBuf_[passLen_] = '\0';
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    if (ev.isBack()) {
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
            } else if (ctx.hal.wifiCreds.find(ap.ssid, savedPass)) {
                beginConnect(ctx, ap.ssid, savedPass);
            } else {
                openPasswordFor(ap, "");
                ctx.requestDirty(Dirty::All);
            }
        } else if (ev.code == KeyCode::Char && (ev.ch == 'x' || ev.ch == 'X') && apCount_ > 0) {
            const auto& ap = aps_[apList_.selected];
            if (ap.saved) {
                ctx.hal.wifiCreds.remove(ap.ssid);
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
        } else if (ev.code == KeyCode::Char && (ev.ch == 'c' || ev.ch == 'C')) {
            stopLanDiscovery();
            WiFi.disconnect(false, false);
            startApScan(ctx);
        }
        return ModuleResult::Stay;
    }

    if (view_ == View::LanDetail) {
        if (ev.code == KeyCode::Char && (ev.ch == 'f' || ev.ch == 'F')) {
            launchFinder(ctx);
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

void WifiLanModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);

    if (view_ == View::Connecting) {
        ui::drawEmptyState(p, t, "Connecting...", targetSsid_, true, Category::WiFi);
        return;
    }

    if (view_ == View::Password) {
        const ui::Rect card{8, ui::Layout::kContentY + 10, ui::Layout::kW - 16, 84};
        ui::drawCard(p, t, card, false, 8);
        p.drawTextEllipsized(targetSsid_, card.x + 11, card.y + 16, card.w - 22, t.textPrimary, ui::FontRole::Title);
        p.drawTextMidLeft("WiFi password", card.x + 11, card.y + 32, t.textSecondary, ui::FontRole::Micro);

        p.fillRoundRect(card.x + 10, card.y + 42, card.w - 20, 22, 5, t.bg);
        char shown[68];
        if (showPass_) {
            snprintf(shown, sizeof(shown), "%s_", passBuf_);
        } else {
            uint8_t k = 0;
            for (; k < passLen_ && k < 64; ++k) shown[k] = '*';
            shown[k++] = '_';
            shown[k] = '\0';
        }
        p.drawTextEllipsized(shown, card.x + 16, card.y + 53, card.w - 32, t.accentBright, ui::FontRole::Mono);
        p.drawTextMidLeft(showPass_ ? "Tab: hide  Enter: join" : "Tab: show  Enter: join",
                          card.x + 11, card.y + 74, t.textDim, ui::FontRole::Micro);
        return;
    }

    if (view_ == View::PickAp) {
        if (apScanning_) {
            ui::drawEmptyState(p, t, "Scanning WiFi...", "Pick network to inspect LAN", true, Category::WiFi);
            return;
        }
        if (apCount_ == 0) {
            ui::drawEmptyState(p, t, "No networks", "Tab to scan again", true, Category::WiFi);
            return;
        }
        const int16_t startY = ui::Layout::kContentY + 3;
        const bool scroll = apCount_ > apList_.visibleRows;
        const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (scroll ? 16 : 12));
        for (uint16_t v = 0; v < apList_.visibleRows; ++v) {
            const uint16_t idx = static_cast<uint16_t>(apList_.scrollOffset + v);
            if (idx >= apCount_) break;
            const auto& ap = aps_[idx];
            const bool sel = (idx == apList_.selected);
            const ui::Rect r{6, static_cast<int16_t>(startY + v * 20), rowW, 19};
            const char* tag = ap.saved ? "SAVED" : (ap.auth == WIFI_AUTH_OPEN ? "OPEN" : "WPA");
            ui::drawListRow(p, t, r, ap.ssid, tag,
                            ap.saved ? t.ok : (ap.auth == WIFI_AUTH_OPEN ? t.warn : t.textDim),
                            sel, false, 10, 4);
        }
        if (scroll) {
            ui::drawScrollbar(p, t, ui::Layout::kW - 6, startY + 2, 95,
                              apList_.count, apList_.visibleRows, apList_.scrollOffset);
        }
        return;
    }

    if (view_ == View::LanDetail && hostList_.selected < hostCount_) {
        const auto& h = hosts_[hostList_.selected];
        const ui::Rect card{6, ui::Layout::kContentY + 4, ui::Layout::kW - 12, 98};
        ui::drawCard(p, t, card, false, 8);
        const char* badge = classifier::kindBadge(h.kind);
        const int16_t bw = static_cast<int16_t>(p.textWidth(badge, ui::FontRole::Micro) + 14);
        ui::drawBadge(p, t, card.right() - 8, card.y + 12, badge, t.accentBright, t.bg);
        p.drawTextEllipsized(h.name, card.x + 10, card.y + 12, card.w - 24 - bw, t.textPrimary, ui::FontRole::Title);
        p.drawHLine(card.x + 10, card.y + 24, card.w - 20, t.divider);

        char ipBuf[16];
        char macBuf[18];
        char guessBuf[34];
        char portsBuf[32];
        char mdnsBuf[32];
        lan::formatIp(ipBuf, h.ip);
        lan::formatMac(macBuf, h.mac);
        snprintf(guessBuf, sizeof(guessBuf), "%s (%u%%)", h.modelHint, static_cast<unsigned>(h.confidence));
        classifier::formatPortMask(h.portMask, portsBuf, sizeof(portsBuf));
        classifier::formatMdnsMask(h.mdnsMask, mdnsBuf, sizeof(mdnsBuf));

        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 36, card.w - 20, "Guess", guessBuf, t.accentBright);
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 50, card.w - 20, "Why", h.reason, t.textPrimary);
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 64, card.w - 20, "IP", ipBuf, t.textPrimary);
        ui::drawKeyValueRow(p, t, card.x + 10, card.y + 77, card.w - 20, "MAC",
                            lan::isZeroMac(h.mac) ? "Pending" : macBuf,
                            classifier::isLocallyAdministeredMac(h.mac) ? t.warn : t.textSecondary);
        char extra[44];
        snprintf(extra, sizeof(extra), "P:%s  S:%s", portsBuf, mdnsBuf);
        p.drawTextEllipsized(extra, card.x + 10, card.y + 90, card.w - 20, t.textDim, ui::FontRole::Micro);
        return;
    }

    if (hostCount_ == 0) {
        ui::drawEmptyState(p, t, "Scanning LAN...", targetSsid_, true, Category::WiFi);
        return;
    }

    const int16_t startY = ui::Layout::kContentY + 3;
    const bool scroll = hostCount_ > hostList_.visibleRows;
    const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (scroll ? 16 : 12));
    for (uint16_t v = 0; v < hostList_.visibleRows; ++v) {
        const uint16_t idx = static_cast<uint16_t>(hostList_.scrollOffset + v);
        if (idx >= hostCount_) break;
        const auto& h = hosts_[idx];
        const bool sel = (idx == hostList_.selected);
        const ui::Rect r{6, static_cast<int16_t>(startY + v * 20), rowW, 19};
        const char* display = h.modelHint[0] && h.kind != DeviceKind::Unknown ? h.modelHint : h.name;
        ui::drawListRow(p, t, r, display, classifier::kindBadge(h.kind),
                        h.isGateway ? t.ok : (sel ? t.accentBright : t.textDim),
                        sel, false, 10, 4);
    }
    if (scroll) {
        ui::drawScrollbar(p, t, ui::Layout::kW - 6, startY + 2, 95,
                          hostList_.count, hostList_.visibleRows, hostList_.scrollOffset);
    }
}

void WifiLanModule::onExit(AppContext& ctx) {
    (void)ctx;
    stopLanDiscovery();
    if (apScanning_) {
        esp_wifi_scan_stop();
        WiFi.scanDelete();
        apScanning_ = false;
    }
    if (!keepWifiOnExit_) {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
    }
}

const ui::KeyHint* WifiLanModule::footerHints(size_t& outCount) const {
    if (view_ == View::Password) {
        static constexpr ui::KeyHint kPw[] = {{"Ent", "Join"}, {"Tab", "Show"}, {"Esc", "Back"}};
        outCount = 3;
        return kPw;
    }
    if (view_ == View::PickAp) {
        static constexpr ui::KeyHint kAp[] = {{"Ent", "Join"}, {"X", "Forget"}, {"Tab", "Scan"}};
        outCount = 3;
        return kAp;
    }
    if (view_ == View::LanDetail) {
        static constexpr ui::KeyHint kDet[] = {{"F", "Find"}, {"← →", "Next"}, {"Esc", "List"}};
        outCount = 3;
        return kDet;
    }
    static constexpr ui::KeyHint kLan[] = {{"F", "Find"}, {"Ent", "Info"}, {"C", "WiFi"}, {"Tab", "Scan"}};
    outCount = 4;
    return kLan;
}

} // namespace krax
