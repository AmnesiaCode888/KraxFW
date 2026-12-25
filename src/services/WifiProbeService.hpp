#pragma once

#include "core/ProbeTable.hpp"
#include <cstdint>
#include <esp_wifi.h>

namespace krax {

class NetService;
class WifiRawRadio;

// Passive Probe Request sniffer with channel hopping and bounded RAM storage.
class WifiProbeService {
public:
    bool start(NetService& net);
    void stop();
    void poll(uint32_t nowMs);
    bool running() const { return radio_ != nullptr; }
    uint8_t channel() const { return channel_; }

    // Snapshot helpers (safe against the Wi-Fi callback task).
    uint8_t count() const;
    uint16_t dropped() const;
    bool get(uint8_t index, probe::ProbeTable::Device& out) const;
    void clear();

private:
    static void promiscuousCb(void* buf, wifi_promiscuous_pkt_type_t type);

    WifiRawRadio* radio_ = nullptr;
    probe::ProbeTable table_{};
    uint8_t channel_ = 1;
    uint32_t lastHopMs_ = 0;
};

} // namespace krax
