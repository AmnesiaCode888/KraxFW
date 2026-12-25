#pragma once

#include <cstdint>
#include <esp_wifi.h>

namespace krax {

class NetService;
class WifiRawRadio;

// Isolated captive portal: AP + wildcard DNS + tiny HTTP server.
// No administrative endpoints (/api/wifi, /api/ducky) are registered here.
class LabPortalService {
public:
    static constexpr uint8_t kChannel = 1;
    static constexpr const char* kPortalHost = "192.168.4.1";
    static constexpr const char* kApSsid = "Krax-Lab-Portal";

    bool start(NetService& net);
    void stop();
    void poll();
    bool running() const { return radio_ != nullptr; }
    uint8_t clients() const;
    uint32_t hits() const { return hits_; }

private:
    static void promiscuousCb(void*, wifi_promiscuous_pkt_type_t) {}

    WifiRawRadio* radio_ = nullptr;
    uint32_t hits_ = 0;
};

} // namespace krax
