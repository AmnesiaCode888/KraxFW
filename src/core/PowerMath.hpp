#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

// Honest battery state estimate. Cardputer-Adv has no gas-gauge IC or CHG_STAT pin,
// so charging/USB status is inferred solely from voltage level and dV/dt trend.
enum class PowerState : uint8_t {
    Unknown = 0,
    Discharging,
    Charging,
    UsbOrFull,
};

constexpr const char* powerStateLabel(PowerState st) {
    switch (st) {
        case PowerState::Discharging: return "Battery";
        case PowerState::Charging:    return "Charging?";
        case PowerState::UsbOrFull:   return "USB/Full";
        default:                      return "Unknown";
    }
}

struct PowerTelemetry {
    uint16_t rawMv = 0;
    uint16_t filteredMv = 0;
    uint16_t minMv = 0;
    uint16_t maxMv = 0;
    uint8_t percent = 0;
    int16_t deltaMv = 0; // Recent change relative to baseline window
    PowerState state = PowerState::Unknown;
    bool initialized = false;
};

namespace power_math {

struct LutPoint {
    uint16_t mv;
    uint8_t pct;
};

// Piecewise-linear LiPo single-cell OCV discharge curve (3.27 V -> 0%, 4.20 V -> 100%)
constexpr LutPoint kLipoCurve[] = {
    {3270,   0},
    {3500,   5},
    {3610,  10},
    {3690,  20},
    {3730,  30},
    {3770,  40},
    {3800,  50},
    {3850,  60},
    {3920,  70},
    {4000,  80},
    {4100,  90},
    {4180,  98},
    {4200, 100},
};

constexpr size_t kLipoCurveLen = sizeof(kLipoCurve) / sizeof(kLipoCurve[0]);

constexpr uint8_t mvToPercent(uint16_t mv) {
    if (mv <= kLipoCurve[0].mv) return 0;
    if (mv >= kLipoCurve[kLipoCurveLen - 1].mv) return 100;

    for (size_t i = 1; i < kLipoCurveLen; ++i) {
        if (mv <= kLipoCurve[i].mv) {
            const uint32_t v0 = kLipoCurve[i - 1].mv;
            const uint32_t v1 = kLipoCurve[i].mv;
            const uint32_t p0 = kLipoCurve[i - 1].pct;
            const uint32_t p1 = kLipoCurve[i].pct;
            const uint32_t span = v1 - v0;
            if (span == 0) return static_cast<uint8_t>(p1);
            return static_cast<uint8_t>(p0 + ((uint32_t)(mv - v0) * (p1 - p0) + span / 2u) / span);
        }
    }
    return 100;
}

// Trimmed mean drops single lowest and highest outliers when n >= 4
inline uint16_t trimmedMean(const uint16_t* samples, size_t n) {
    if (!samples || n == 0) return 0;
    uint32_t sum = 0;
    uint16_t minV = samples[0];
    uint16_t maxV = samples[0];
    for (size_t i = 0; i < n; ++i) {
        const uint16_t v = samples[i];
        sum += v;
        if (v < minV) minV = v;
        if (v > maxV) maxV = v;
    }
    if (n >= 4) {
        return static_cast<uint16_t>((sum - minV - maxV + (n - 2u) / 2u) / (n - 2u));
    }
    return static_cast<uint16_t>((sum + n / 2u) / n);
}

// Integer exponential moving average: alpha = 1 / 2^Shift
template <uint8_t Shift = 3>
class EmaFilter {
    static_assert(Shift >= 1 && Shift <= 8, "EMA shift out of range");

public:
    void reset() {
        seeded_ = false;
        accum_ = 0;
    }

    uint16_t update(uint16_t sample) {
        if (!seeded_) {
            accum_ = static_cast<uint32_t>(sample) << Shift;
            seeded_ = true;
            return sample;
        }
        accum_ = accum_ - (accum_ >> Shift) + sample;
        return static_cast<uint16_t>((accum_ + (1u << (Shift - 1u))) >> Shift);
    }

    uint16_t value() const {
        return seeded_ ? static_cast<uint16_t>((accum_ + (1u << (Shift - 1u))) >> Shift) : 0;
    }

    bool seeded() const { return seeded_; }

private:
    uint32_t accum_ = 0;
    bool seeded_ = false;
};

// Classifies power state from filtered voltage + baseline delta over a sampling window
constexpr PowerState estimatePowerState(uint16_t filteredMv, int16_t deltaMv, uint16_t windowSamples) {
    if (filteredMv >= 4170) {
        return PowerState::UsbOrFull;
    }
    if (windowSamples < 3) {
        return PowerState::Unknown;
    }
    if (deltaMv >= 18) {
        return PowerState::Charging;
    }
    if (deltaMv <= -10) {
        return PowerState::Discharging;
    }
    return filteredMv >= 4100 ? PowerState::UsbOrFull : PowerState::Discharging;
}

} // namespace power_math
} // namespace krax
