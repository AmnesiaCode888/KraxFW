#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

class NetService;

// Clean service facade encapsulating the multi-SSID 802.11 beacon spoofer task.
// Screens never touch FreeRTOS tasks, raw beacon frames, or esp_wifi_* APIs directly.
class WifiSpoofService {
public:
    static constexpr uint8_t kMaxCount = 60;
    static constexpr uint8_t kMaxChannel = 13;
    static constexpr size_t kMaxSsidLen = 32;

    bool start(NetService& net, const char* baseName, uint8_t count, uint8_t channel);
    void stop(bool keepWifiOn = false);
    bool isRunning() const;

    void setCount(uint8_t count);
    void setChannel(uint8_t channel);
    void setBaseName(const char* name);

    uint8_t count() const;
    uint8_t channel() const;
    const char* baseName() const;
    uint32_t txPackets() const;

    static void cyclePreset(char* outName, size_t maxLen, int8_t dir);
    static uint16_t channelFreqMhz(uint8_t channel);
    static const char* previewName(const char* base, uint8_t count, char* out, size_t maxLen);
};

} // namespace krax
