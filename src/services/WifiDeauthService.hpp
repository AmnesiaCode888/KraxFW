#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

class NetService;

struct WifiDeauthConfig {
    uint8_t bssid[6]{};
    uint8_t client[6]{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    uint8_t channel = 1;
    uint8_t burst = 3;
    uint16_t intervalMs = 500;
    uint16_t durationSec = 15;
};

struct WifiDeauthStats {
    uint32_t txOk = 0;
    uint32_t txFailed = 0;
    bool running = false;
};

class WifiDeauthService {
public:
    bool start(NetService& net, const WifiDeauthConfig& config);
    void stop();
    WifiDeauthStats stats() const;

private:
    static void taskLoop(void* arg);
    NetService* net_ = nullptr;
    void* task_ = nullptr;
    void* doneSem_ = nullptr;
    void* doneSemBuf_ = nullptr;
    void* radio_ = nullptr;
    WifiDeauthConfig config_{};
    volatile bool run_ = false;
    volatile uint32_t txOk_ = 0;
    volatile uint32_t txFailed_ = 0;
};

} // namespace krax
