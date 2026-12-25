#pragma once

#include <cstdint>

namespace krax {

// Shared zero-heap animation phase helpers for 1px status scan rails and UI scenes.
// Four 38 ms steps and a stable resting pose. Unsigned subtraction tolerates rollover.
struct ActionPulse {
    uint32_t started = 0;
    uint8_t frame = 4;
    void start(uint32_t now) { started = now; frame = 0; }
    bool advance(uint32_t now) {
        if (frame == 4) return false;
        const uint32_t elapsed = now - started;
        const uint8_t next = elapsed >= 152 ? 4 : elapsed / 38;
        if (next == frame) return false;
        frame = next;
        return true;
    }
};

inline int8_t pingPongPhase(uint32_t elapsedMs) {
    const uint32_t p = (elapsedMs / 10u) % 200u;
    return static_cast<int8_t>(p <= 100u ? p : 200u - p);
}

inline uint8_t stepPhase(uint32_t elapsedMs, uint32_t stepMs = 190u, uint8_t mod = 12u) {
    if (stepMs == 0u || mod == 0u) return 0u;
    return static_cast<uint8_t>((elapsedMs / stepMs) % mod);
}

// Reverses little-endian NimBLE native MAC bytes into standard MSB-first order.
inline void copyReversedMac(const uint8_t srcLe[6], uint8_t dstBe[6]) {
    for (int i = 0; i < 6; ++i) dstBe[i] = srcLe[5 - i];
}

} // namespace krax
