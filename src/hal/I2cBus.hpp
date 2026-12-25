#pragma once

#include "core/Types.hpp"
#include <Wire.h>
#include <cstddef>
#include <cstdint>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace krax {

// Thread-safe wrapper around an ESP32 TwoWire bus.
// Ensures future FreeRTOS module tasks (audio/IMU/sensors) cannot collide with keyboard I/O.
class I2cBus {
public:
    I2cBus() = default;
    ~I2cBus();
    I2cBus(const I2cBus&) = delete;
    I2cBus& operator=(const I2cBus&) = delete;

    bool begin(TwoWire& wire, int8_t sda, int8_t scl, uint32_t freqHz);
    void end();

    bool isReady() const { return wire_ != nullptr; }
    bool probe(uint8_t addr);
    Result<uint8_t> readReg8(uint8_t addr, uint8_t reg);
    size_t readRegs(uint8_t addr, uint8_t reg, uint8_t* out, size_t len);
    Error writeReg8(uint8_t addr, uint8_t reg, uint8_t value);

    // Scans 0x08..0x77 into caller-supplied buffer. Returns count found.
    size_t scan(uint8_t* outAddrs, size_t maxCount);

private:
    bool lock(uint32_t timeoutMs = 50);
    void unlock();

    TwoWire* wire_ = nullptr;
    StaticSemaphore_t mutexBuf_{};
    SemaphoreHandle_t mutex_ = nullptr;
};

} // namespace krax
