#pragma once

#include "I2cBus.hpp"
#include <cstdint>

namespace krax {

// Lightweight presence flags probed at boot without loading heavy runtime drivers.
// Future modules (IMU, ES8311 audio, SD, IR, RGB) allocate resources only while active.
struct HardwareProbe {
    bool tca8418 = false;
    bool bmi270 = false;
    uint8_t bmi270ChipId = 0;
    bool es8311 = false;
    uint8_t es8311ChipId = 0;
};

HardwareProbe probeOnboardPeripherals(I2cBus& bus);

// Human-readable name for known Cardputer-Adv / common I2C sensor addresses
const char* knownI2cDeviceName(uint8_t addr);

} // namespace krax
