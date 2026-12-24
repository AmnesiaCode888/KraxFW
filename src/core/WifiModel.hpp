#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace krax::wifi {

inline uint32_t elapsed(uint32_t now, uint32_t start) {
    const int32_t delta = static_cast<int32_t>(now - start);
    return delta < 0 ? 0u : static_cast<uint32_t>(delta);
}

struct ChannelMap {
    uint16_t count[13]{};
    uint16_t total = 0;
    uint16_t highest = 0;

    void add(int channel) {
        if (channel < 1 || channel > 13) return;
        ++total;
        const auto n = ++count[channel - 1];
        if (n > highest) highest = n;
    }

    // Estimate based on AP counts, not measured airtime.
    uint8_t suggestion() const {
        if (!total) return 0;
        uint32_t best = UINT32_MAX;
        uint8_t pick = 0;
        for (int c = 1; c <= 11; c += 5) {
            uint32_t score = 0;
            for (int k = 1; k <= 13; ++k) {
                const int d = k > c ? k - c : c - k;
                score += count[k - 1] * (d == 0 ? 4u : d <= 2 ? 2u : d <= 4 ? 1u : 0u);
            }
            if (score < best) {
                best = score;
                pick = static_cast<uint8_t>(c);
            }
        }
        return pick;
    }
};

struct SignalHistory {
    static constexpr int8_t gap = INT8_MIN;
    static constexpr uint8_t capacity = 28;
    int8_t samples[capacity]{};
    uint8_t size = 0;
    int8_t peak = gap;

    int8_t latest() const { return size ? samples[size - 1] : gap; }
    void push(int8_t value) {
        if (size == capacity) {
            memmove(samples, samples + 1, capacity - 1);
            --size;
        }
        samples[size++] = value;
        if (value > peak) peak = value;
    }
};

inline void formatPower(char* out, size_t len, int8_t quarters) {
    const int magnitude = quarters < 0 ? -quarters : quarters;
    snprintf(out, len, "%s%d.%02d dBm", quarters < 0 ? "-" : "",
             magnitude / 4, magnitude % 4 * 25);
}

} // namespace krax::wifi
