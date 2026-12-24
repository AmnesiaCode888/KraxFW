#pragma once

#include "core/PowerMath.hpp"
#include <cstdint>

namespace krax {

// Calibrated battery voltage sampling (GPIO10 divider, ADC_11db), EMA smoothing,
// piecewise-linear LiPo percentage curve, and sleep/reboot control.
class Power {
public:
    void begin();
    // Non-blocking periodic sample update. Returns true when telemetry changed meaningfully.
    bool update(uint32_t nowMs, bool force = false);

    const PowerTelemetry& telemetry() const { return data_; }
    uint16_t getBatteryMv() const { return data_.filteredMv; }
    uint8_t getBatteryPercent() const { return data_.percent; }
    PowerState state() const { return data_.state; }

    void resetMinMax();
    void enterDeepSleep();
    void reboot();

private:
    uint16_t sampleBatteryMvRaw();

    PowerTelemetry data_{};
    power_math::EmaFilter<3> ema_;
    uint32_t lastSampleMs_ = 0;
    uint32_t windowStartMs_ = 0;
    uint16_t baselineMv_ = 0;
    uint16_t windowSamples_ = 0;
};

} // namespace krax
