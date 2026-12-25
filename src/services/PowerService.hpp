#pragma once

#include "hal/Hal.hpp"
#include <cstdint>

namespace krax {

// Clean service facade for battery telemetry and power actions.
class PowerService {
public:
    explicit PowerService(Hal& hal) : hal_(hal) {}

    const PowerTelemetry& telemetry() const { return hal_.power.telemetry(); }
    void refresh(uint32_t nowMs) { hal_.power.update(nowMs, true); }
    void resetMinMax() { hal_.power.resetMinMax(); }
    void enterDeepSleep() {
        hal_.display.sleep();
        hal_.power.enterDeepSleep();
    }

private:
    Hal& hal_;
};

} // namespace krax
