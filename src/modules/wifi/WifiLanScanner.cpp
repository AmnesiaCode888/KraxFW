#include "WifiLanModule.hpp"
#include <ESPmDNS.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <cstdio>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <lwip/etharp.h>
#include <lwip/ip4_addr.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>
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
    uint8_t selIp[4]{};
    const bool hadSel = (hostCount_ > 0 && hostList_.selected < hostCount_);
    if (hadSel) memcpy(selIp, hosts_[hostList_.selected].ip, 4);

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

    if (hadSel) {
        for (uint16_t i = 0; i < hostCount_; ++i) {
            if (memcmp(hosts_[i].ip, selIp, 4) == 0) {
                hostList_.selected = i;
                break;
            }
        }
    }
}

void WifiLanModule::stepArpSweep(uint32_t nowMs) {
    struct netif* nf = netif_default;
    if (!nf) {
        stage_ = ScanStage::Done;
        return;
    }

    if (arpCursor_ <= 254 && static_cast<int32_t>(nowMs - stepMs_) >= 0) {
        LOCK_TCPIP_CORE();
        for (int k = 0; k < 14 && arpCursor_ <= 254; ++k, ++arpCursor_) {
            if (arpCursor_ == selfIp_[3]) continue;
            ip4_addr_t ip{};
            IP4_ADDR(&ip, subnetPrefix_[0], subnetPrefix_[1], subnetPrefix_[2], arpCursor_);
            etharp_request(nf, &ip);
        }
        UNLOCK_TCPIP_CORE();
        stepMs_ = nowMs + 35u;
    }

    bool changed = false;
    uint8_t foundIps[ARP_TABLE_SIZE][4]{};
    uint8_t foundMacs[ARP_TABLE_SIZE][6]{};
    size_t foundCount = 0;
    LOCK_TCPIP_CORE();
    for (size_t i = 0; i < ARP_TABLE_SIZE; ++i) {
        ip4_addr_t* ipOut = nullptr;
        struct netif* nfOut = nullptr;
        struct eth_addr* ethOut = nullptr;
        if (etharp_get_entry(i, &ipOut, &nfOut, &ethOut) && ipOut && ethOut) {
            const uint8_t ipBytes[4] = {
                ip4_addr1(ipOut), ip4_addr2(ipOut), ip4_addr3(ipOut), ip4_addr4(ipOut)
            };
            if (ipBytes[0] == subnetPrefix_[0] && ipBytes[1] == subnetPrefix_[1] && ipBytes[2] == subnetPrefix_[2]) {
                memcpy(foundIps[foundCount], ipBytes, 4);
                memcpy(foundMacs[foundCount], ethOut->addr, 6);
                ++foundCount;
            }
        }
    }
    UNLOCK_TCPIP_CORE();
    for (size_t i = 0; i < foundCount; ++i) {
        const uint16_t prev = hostCount_;
        upsertHost(foundIps[i], foundMacs[i]);
        if (hostCount_ != prev) changed = true;
    }
    if (changed) sortHosts();

    if (arpCursor_ > 254 && static_cast<uint32_t>(nowMs - stageStartMs_) >= 2100u) {
        stage_ = ScanStage::MdnsQuery;
        stageStartMs_ = nowMs;
        stepMs_ = nowMs;
    }
}

void WifiLanModule::stepMdns() {
    if (!mdnsStarted_ || mdnsIdx_ >= kMdnsSpecCount || WiFi.status() != WL_CONNECTED) {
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
    bool anyActive = false;
    for (auto& s : probes_) {
        if (s.fd < 0) continue;
        if (s.fd >= FD_SETSIZE) {
            close(s.fd);
            s.fd = -1;
            continue;
        }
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

bool WifiLanModule::sendWakeOnLan(AppContext& ctx, const uint8_t mac[6]) {
    (void)ctx;
    if (!mac || lan::isZeroMac(mac) || WiFi.status() != WL_CONNECTED) {
        return false;
    }

    uint8_t packet[102];
    memset(packet, 0xFF, 6);
    for (int i = 0; i < 16; ++i) {
        memcpy(packet + 6 + i * 6, mac, 6);
    }

    WiFiUDP udp;
    bool ok = false;

    if (udp.beginPacket(IPAddress(255, 255, 255, 255), 9) == 1) {
        const size_t written = udp.write(packet, sizeof(packet));
        if (written == sizeof(packet) && udp.endPacket() == 1) {
            ok = true;
        }
    }

    if (subnetPrefix_[0] != 0) {
        const IPAddress subnetBcast(subnetPrefix_[0], subnetPrefix_[1], subnetPrefix_[2], 255);
        if (udp.beginPacket(subnetBcast, 9) == 1) {
            const size_t written = udp.write(packet, sizeof(packet));
            if (written == sizeof(packet) && udp.endPacket() == 1) {
                ok = true;
            }
        }
    }

    return ok;
}

} // namespace krax
