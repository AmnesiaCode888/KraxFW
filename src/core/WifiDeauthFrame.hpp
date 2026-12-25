#pragma once

#include <cstddef>
#include <cstdint>

namespace krax::wifi {

// Portable management-frame builder, kept independent from Arduino/ESP-IDF.
inline size_t buildDeauth(uint8_t* out, size_t cap, const uint8_t bssid[6],
                          const uint8_t client[6], uint16_t sequence, uint16_t reason) {
    if (!out || !bssid || !client || cap < 26) return 0;
    out[0] = 0xC0; // Deauthentication, protocol version 0.
    out[1] = 0x00;
    out[2] = 0x00; out[3] = 0x00;
    for (uint8_t i = 0; i < 6; ++i) out[4 + i] = client[i];
    for (uint8_t i = 0; i < 6; ++i) out[10 + i] = bssid[i];
    for (uint8_t i = 0; i < 6; ++i) out[16 + i] = bssid[i];
    const uint16_t seq = static_cast<uint16_t>((sequence & 0x0FFFu) << 4);
    out[22] = static_cast<uint8_t>(seq);
    out[23] = static_cast<uint8_t>(seq >> 8);
    out[24] = static_cast<uint8_t>(reason);
    out[25] = static_cast<uint8_t>(reason >> 8);
    return 26;
}

} // namespace krax::wifi
