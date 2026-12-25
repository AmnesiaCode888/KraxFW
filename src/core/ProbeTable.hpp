#pragma once

#include "ProbeRequestParser.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace krax::probe {

// Bounded, fixed-size passive store: 16 devices x 4 SSID hints.
class ProbeTable {
public:
    static constexpr uint8_t kMaxDevices = 16;
    static constexpr uint8_t kMaxSsids = 4;

    struct Device {
        uint8_t mac[6]{};
        int8_t rssi = 0;
        uint8_t channel = 0;
        uint32_t lastSeenMs = 0;
        uint16_t packets = 0;
        uint8_t ssidCount = 0;
        char ssids[kMaxSsids][33]{};
        bool used = false;
    };

    void clear() {
        for (auto& d : devices_) d = Device{};
        count_ = 0;
        dropped_ = 0;
    }

    bool add(const Frame& frame, uint32_t nowMs) {
        Device* d = findByMac(frame.mac);
        if (!d) {
            if (count_ >= kMaxDevices) { ++dropped_; return false; }
            d = &devices_[count_++];
            *d = Device{};
            memcpy(d->mac, frame.mac, 6);
            d->used = true;
        }
        ++d->packets;
        d->rssi = frame.rssi;
        d->channel = frame.channel;
        d->lastSeenMs = nowMs;
        if (frame.hasSsid) {
            bool known = false;
            for (uint8_t i = 0; i < d->ssidCount; ++i) {
                if (strcmp(d->ssids[i], frame.ssid) == 0) { known = true; break; }
            }
            if (!known && d->ssidCount < kMaxSsids) {
                memcpy(d->ssids[d->ssidCount], frame.ssid, 33);
                ++d->ssidCount;
            }
        }
        return true;
    }

    uint8_t count() const { return count_; }
    uint16_t dropped() const { return dropped_; }
    const Device* at(uint8_t index) const {
        return index < count_ ? &devices_[index] : nullptr;
    }

private:
    Device* findByMac(const uint8_t mac[6]) {
        for (uint8_t i = 0; i < count_; ++i) {
            if (memcmp(devices_[i].mac, mac, 6) == 0) return &devices_[i];
        }
        return nullptr;
    }

    Device devices_[kMaxDevices]{};
    uint8_t count_ = 0;
    uint16_t dropped_ = 0;
};

} // namespace krax::probe
