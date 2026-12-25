#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace krax::probe {

struct Frame {
    uint8_t mac[6]{};
    uint8_t channel = 0;
    int8_t rssi = 0;
    char ssid[33]{};
    bool hasSsid = false;
};

// Passive Probe Request only. Returns false for every non-probe/truncated frame.
inline bool parseProbeRequest(const uint8_t* frame, size_t len, int8_t rssi, Frame& out) {
    if (!frame || len < 24 || frame[0] != 0x40 || frame[1] != 0x00) return false;
    Frame parsed{};
    for (uint8_t i = 0; i < 6; ++i) parsed.mac[i] = frame[10 + i];
    parsed.rssi = rssi;
    parsed.hasSsid = false;
    size_t at = 24;
    while (at + 2 <= len) {
        const uint8_t id = frame[at];
        const uint8_t size = frame[at + 1];
        at += 2;
        if (at + size > len) return false;
        if (id == 0) {
            if (size > 32) return false;
            memcpy(parsed.ssid, frame + at, size);
            parsed.ssid[size] = '\0';
            parsed.hasSsid = size > 0;
            out = parsed;
            return true;
        }
        at += size;
    }
    out = parsed;
    return true;
}

} // namespace krax::probe
