#pragma once

#include <cstddef>
#include <cstdint>
#include <esp_wifi.h>

namespace krax {

class NetService;

// Exclusive raw Wi-Fi station/ap-station lease. Restores auto-connect and radio
// state on release, including partially failed initialization paths.
class WifiRawRadio {
public:
    explicit WifiRawRadio(NetService& net) : net_(net) {}
    ~WifiRawRadio() { release(); }

    WifiRawRadio(const WifiRawRadio&) = delete;
    WifiRawRadio& operator=(const WifiRawRadio&) = delete;

    bool acquire(uint8_t channel, bool ap = false);
    void release();
    bool active() const { return active_; }

    bool setPromiscuous(wifi_promiscuous_filter_t filter, wifi_promiscuous_cb_t cb);
    void clearPromiscuous();

private:
    NetService& net_;
    bool active_ = false;
    bool suspended_ = false;
    bool promiscuous_ = false;
};

} // namespace krax
