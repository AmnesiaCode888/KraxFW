#include "I2cBus.hpp"
#include "core/Logger.hpp"

namespace krax {

I2cBus::~I2cBus() {
    end();
    if (mutex_) {
        vSemaphoreDelete(mutex_);
        mutex_ = nullptr;
    }
}

bool I2cBus::begin(TwoWire& wire, int8_t sda, int8_t scl, uint32_t freqHz) {
    if (!mutex_) {
        mutex_ = xSemaphoreCreateMutex();
        if (!mutex_) {
            KRAX_LOGE("I2C", "Failed to create mutex");
            return false;
        }
    }
    if (!wire.begin(sda, scl, freqHz)) {
        KRAX_LOGE("I2C", "Wire.begin(%d,%d) failed", sda, scl);
        return false;
    }
    wire.setTimeOut(25);
    wire_ = &wire;
    return true;
}

void I2cBus::end() {
    if (wire_) {
        if (!lock()) {
            KRAX_LOGW("I2C", "end() timed out waiting for bus mutex");
            return;
        }
        wire_->end();
        wire_ = nullptr;
        unlock();
    }
}

bool I2cBus::lock(uint32_t timeoutMs) {
    if (!mutex_) return true;
    return xSemaphoreTake(mutex_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

void I2cBus::unlock() {
    if (mutex_) {
        xSemaphoreGive(mutex_);
    }
}

bool I2cBus::probe(uint8_t addr) {
    if (!wire_ || !lock()) return false;
    wire_->beginTransmission(addr);
    const uint8_t err = wire_->endTransmission(true);
    unlock();
    return err == 0;
}

Result<uint8_t> I2cBus::readReg8(uint8_t addr, uint8_t reg) {
    if (!wire_) return Result<uint8_t>::failure(Error::NotReady);
    if (!lock()) return Result<uint8_t>::failure(Error::Timeout);

    wire_->beginTransmission(addr);
    wire_->write(reg);
    const uint8_t txErr = wire_->endTransmission(false);
    if (txErr != 0) {
        unlock();
        return Result<uint8_t>::failure(Error::BusError);
    }
    const size_t got = wire_->requestFrom(addr, static_cast<size_t>(1), true);
    if (got != 1 || !wire_->available()) {
        unlock();
        return Result<uint8_t>::failure(Error::BusError);
    }
    const uint8_t val = static_cast<uint8_t>(wire_->read());
    unlock();
    return Result<uint8_t>::success(val);
}

Error I2cBus::writeReg8(uint8_t addr, uint8_t reg, uint8_t value) {
    if (!wire_) return Error::NotReady;
    if (!lock()) return Error::Timeout;

    wire_->beginTransmission(addr);
    wire_->write(reg);
    wire_->write(value);
    const uint8_t err = wire_->endTransmission(true);
    unlock();
    return err == 0 ? Error::None : Error::BusError;
}

size_t I2cBus::scan(uint8_t* outAddrs, size_t maxCount) {
    if (!wire_ || !outAddrs || maxCount == 0 || !lock(150)) {
        return 0;
    }
    wire_->setTimeOut(5); // Fast probe timeout prevents freezing loop on unpowered Grove
    size_t found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        wire_->beginTransmission(addr);
        if (wire_->endTransmission(true) == 0) {
            if (found < maxCount) {
                outAddrs[found] = addr;
            }
            ++found;
        }
    }
    wire_->setTimeOut(25);
    unlock();
    return found < maxCount ? found : maxCount;
}

} // namespace krax
