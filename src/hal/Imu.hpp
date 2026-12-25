#pragma once

#include "I2cBus.hpp"
#include <cstddef>
#include <cstdint>

namespace krax {

struct ImuSample {
    float ax = 0.0f;       // Acceleration X (g)
    float ay = 0.0f;       // Acceleration Y (g)
    float az = 0.0f;       // Acceleration Z (g)
    float gx = 0.0f;       // Angular rate X (deg/s)
    float gy = 0.0f;       // Angular rate Y (deg/s)
    float gz = 0.0f;       // Angular rate Z (deg/s)
    float pitchDeg = 0.0f; // Tilt pitch (degrees)
    float rollDeg = 0.0f;  // Tilt roll (degrees)
};

// Lazy Bosch BMI270 6-axis IMU driver on Cardputer-Adv internal I2C (0x69).
// Not stored inside Hal so idle firmware pays 0 B static BSS.
class Imu {
public:
    bool begin(I2cBus& bus);
    void end();

    bool isReady() const { return ready_; }
    bool read(ImuSample& out);

private:
    bool writeBurst(uint8_t reg, const uint8_t* data, size_t len);
    bool readBurst(uint8_t reg, uint8_t* out, size_t len);

    I2cBus* bus_ = nullptr;
    bool ready_ = false;
};

} // namespace krax
