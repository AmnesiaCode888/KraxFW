#include "Imu.hpp"
#include "BoardPins.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>
#include <Wire.h>
#include <cmath>

namespace krax {

namespace {

constexpr uint8_t kChipIdExpected = 0x24;

constexpr uint8_t kRegChipId        = 0x00;
constexpr uint8_t kRegDataStart     = 0x0C; // DATA_8..DATA_19 (12 bytes: acc xyz + gyr xyz)
constexpr uint8_t kRegInternalStat  = 0x21;
constexpr uint8_t kRegAccConf       = 0x40;
constexpr uint8_t kRegAccRange      = 0x41;
constexpr uint8_t kRegGyrConf       = 0x42;
constexpr uint8_t kRegGyrRange      = 0x43;
constexpr uint8_t kRegInitCtrl      = 0x59;
constexpr uint8_t kRegInitAddr0     = 0x5B;
constexpr uint8_t kRegInitData      = 0x5E;
constexpr uint8_t kRegPwrConf       = 0x7C;
constexpr uint8_t kRegPwrCtrl       = 0x7D;
constexpr uint8_t kRegCmd           = 0x7E;

constexpr uint8_t kSoftResetCmd     = 0xB6;
constexpr float kAccScale4g         = 4.0f / 32768.0f;
constexpr float kGyrScale2000dps    = 2000.0f / 32768.0f;
constexpr float kRadToDeg           = 57.2957795f;

// Official Bosch Sensortec BMI270 maximum_fifo config image (328 B, stored in Flash).
static const uint8_t kBmi270MaxFifoCfg[] PROGMEM = {
    0xc8, 0x2e, 0x00, 0x2e, 0x80, 0x2e, 0x1a, 0x00, 0xc8, 0x2e, 0x00, 0x2e, 0xc8, 0x2e, 0x00, 0x2e,
    0xc8, 0x2e, 0x00, 0x2e, 0xc8, 0x2e, 0x00, 0x2e, 0xc8, 0x2e, 0x00, 0x2e, 0xc8, 0x2e, 0x00, 0x2e,
    0x90, 0x32, 0x21, 0x2e, 0x59, 0xf5, 0x10, 0x30, 0x21, 0x2e, 0x6a, 0xf5, 0x1a, 0x24, 0x22, 0x00,
    0x80, 0x2e, 0x3b, 0x00, 0xc8, 0x2e, 0x44, 0x47, 0x22, 0x00, 0x37, 0x00, 0xa4, 0x00, 0xff, 0x0f,
    0xd1, 0x00, 0x07, 0xad, 0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1,
    0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1,
    0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1, 0x80, 0x2e, 0x00, 0xc1,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x24, 0xfc, 0xf5, 0x80, 0x30, 0x40, 0x42, 0x50, 0x50,
    0x00, 0x30, 0x12, 0x24, 0xeb, 0x00, 0x03, 0x30, 0x00, 0x2e, 0xc1, 0x86, 0x5a, 0x0e, 0xfb, 0x2f,
    0x21, 0x2e, 0xfc, 0xf5, 0x13, 0x24, 0x63, 0xf5, 0xe0, 0x3c, 0x48, 0x00, 0x22, 0x30, 0xf7, 0x80,
    0xc2, 0x42, 0xe1, 0x7f, 0x3a, 0x25, 0xfc, 0x86, 0xf0, 0x7f, 0x41, 0x33, 0x98, 0x2e, 0xc2, 0xc4,
    0xd6, 0x6f, 0xf1, 0x30, 0xf1, 0x08, 0xc4, 0x6f, 0x11, 0x24, 0xff, 0x03, 0x12, 0x24, 0x00, 0xfc,
    0x61, 0x09, 0xa2, 0x08, 0x36, 0xbe, 0x2a, 0xb9, 0x13, 0x24, 0x38, 0x00, 0x64, 0xbb, 0xd1, 0xbe,
    0x94, 0x0a, 0x71, 0x08, 0xd5, 0x42, 0x21, 0xbd, 0x91, 0xbc, 0xd2, 0x42, 0xc1, 0x42, 0x00, 0xb2,
    0xfe, 0x82, 0x05, 0x2f, 0x50, 0x30, 0x21, 0x2e, 0x21, 0xf2, 0x00, 0x2e, 0x00, 0x2e, 0xd0, 0x2e,
    0xf0, 0x6f, 0x02, 0x30, 0x02, 0x42, 0x20, 0x26, 0xe0, 0x6f, 0x02, 0x31, 0x03, 0x40, 0x9a, 0x0a,
    0x02, 0x42, 0xf0, 0x37, 0x05, 0x2e, 0x5e, 0xf7, 0x10, 0x08, 0x12, 0x24, 0x1e, 0xf2, 0x80, 0x42,
    0x83, 0x84, 0xf1, 0x7f, 0x0a, 0x25, 0x13, 0x30, 0x83, 0x42, 0x3b, 0x82, 0xf0, 0x6f, 0x00, 0x2e,
    0x00, 0x2e, 0xd0, 0x2e, 0x12, 0x40, 0x52, 0x42, 0x00, 0x2e, 0x12, 0x40, 0x52, 0x42, 0x3e, 0x84,
    0x00, 0x40, 0x40, 0x42, 0x7e, 0x82, 0xe1, 0x7f, 0xf2, 0x7f, 0x98, 0x2e, 0x6a, 0xd6, 0x21, 0x30,
    0x23, 0x2e, 0x61, 0xf5, 0xeb, 0x2c, 0xe1, 0x6f,
};

static_assert(sizeof(kBmi270MaxFifoCfg) == 328, "BMI270 max FIFO config must be 328 bytes");

inline int16_t le16(uint8_t lo, uint8_t hi) {
    return static_cast<int16_t>(static_cast<uint16_t>(lo) | (static_cast<uint16_t>(hi) << 8));
}

} // namespace

bool Imu::writeBurst(uint8_t reg, const uint8_t* data, size_t len) {
    if (!bus_ || !bus_->isReady() || !data || len == 0) return false;
    Wire.beginTransmission(I2cAddr::kBmi270);
    Wire.write(reg);
    if (Wire.write(data, len) != len) {
        Wire.endTransmission(true);
        return false;
    }
    return Wire.endTransmission(true) == 0;
}

bool Imu::readBurst(uint8_t reg, uint8_t* out, size_t len) {
    if (!bus_ || !bus_->isReady() || !out || len == 0) return false;
    Wire.beginTransmission(I2cAddr::kBmi270);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) {
        return false;
    }
    const size_t got = Wire.requestFrom(I2cAddr::kBmi270, len, true);
    if (got != len) return false;
    for (size_t i = 0; i < len; ++i) {
        if (!Wire.available()) return false;
        out[i] = static_cast<uint8_t>(Wire.read());
    }
    return true;
}

bool Imu::begin(I2cBus& bus) {
    if (ready_ && bus_ == &bus) return true;
    ready_ = false;
    bus_ = &bus;

    if (!bus_->isReady()) {
        bus_ = nullptr;
        return false;
    }

    const auto chip = bus_->readReg8(I2cAddr::kBmi270, kRegChipId);
    if (!chip.ok() || chip.value != kChipIdExpected) {
        KRAX_LOGW("IMU", "BMI270 bad chip id: 0x%02X", chip.ok() ? chip.value : 0);
        bus_ = nullptr;
        return false;
    }

    // Reset chip so repeated begin() calls can always upload the config image cleanly.
    if (bus_->writeReg8(I2cAddr::kBmi270, kRegCmd, kSoftResetCmd) != Error::None) {
        bus_ = nullptr;
        return false;
    }
    delay(2);

    // Disable advanced power save before config upload (Bosch requires >= 450 us wait).
    if (bus_->writeReg8(I2cAddr::kBmi270, kRegPwrConf, 0x00) != Error::None) {
        bus_ = nullptr;
        return false;
    }
    delayMicroseconds(500);

    if (bus_->writeReg8(I2cAddr::kBmi270, kRegInitCtrl, 0x00) != Error::None) {
        bus_ = nullptr;
        return false;
    }

    // Upload 328-byte config in 16-byte word-addressed chunks (last chunk 8 bytes).
    constexpr size_t kChunkMax = 16;
    for (size_t offset = 0; offset < sizeof(kBmi270MaxFifoCfg); offset += kChunkMax) {
        const size_t remain = sizeof(kBmi270MaxFifoCfg) - offset;
        const size_t chunkLen = remain > kChunkMax ? kChunkMax : remain;
        const uint16_t wordAddr = static_cast<uint16_t>(offset / 2u);
        const uint8_t addrBytes[2] = {
            static_cast<uint8_t>(wordAddr & 0x0Fu),
            static_cast<uint8_t>(wordAddr >> 4),
        };
        if (!writeBurst(kRegInitAddr0, addrBytes, sizeof(addrBytes))) {
            KRAX_LOGW("IMU", "INIT_ADDR write failed at %u", static_cast<unsigned>(offset));
            bus_ = nullptr;
            return false;
        }
        uint8_t buf[kChunkMax];
        for (size_t i = 0; i < chunkLen; ++i) {
            buf[i] = pgm_read_byte(&kBmi270MaxFifoCfg[offset + i]);
        }
        if (!writeBurst(kRegInitData, buf, chunkLen)) {
            KRAX_LOGW("IMU", "INIT_DATA write failed at %u", static_cast<unsigned>(offset));
            bus_ = nullptr;
            return false;
        }
    }

    if (bus_->writeReg8(I2cAddr::kBmi270, kRegInitCtrl, 0x01) != Error::None) {
        bus_ = nullptr;
        return false;
    }

    bool initOk = false;
    for (uint8_t ms = 0; ms < 40; ++ms) {
        delay(1);
        const auto st = bus_->readReg8(I2cAddr::kBmi270, kRegInternalStat);
        if (st.ok() && (st.value & 0x0Fu) == 0x01u) {
            initOk = true;
            break;
        }
    }
    if (!initOk) {
        KRAX_LOGW("IMU", "BMI270 config init timeout");
        bus_ = nullptr;
        return false;
    }

    bool ok = true;
    ok &= (bus_->writeReg8(I2cAddr::kBmi270, kRegPwrCtrl, 0x0E) == Error::None);  // Temp + Acc + Gyr
    ok &= (bus_->writeReg8(I2cAddr::kBmi270, kRegAccConf, 0xA8) == Error::None);  // 100 Hz, norm BWP, perf
    ok &= (bus_->writeReg8(I2cAddr::kBmi270, kRegAccRange, 0x01) == Error::None); // +/-4g
    ok &= (bus_->writeReg8(I2cAddr::kBmi270, kRegGyrConf, 0xA9) == Error::None);  // 200 Hz, norm BWP, perf
    ok &= (bus_->writeReg8(I2cAddr::kBmi270, kRegGyrRange, 0x00) == Error::None); // +/-2000 deg/s
    if (!ok) {
        KRAX_LOGW("IMU", "BMI270 sensor config failed");
        bus_ = nullptr;
        return false;
    }

    ready_ = true;
    KRAX_LOGI("IMU", "BMI270 ready (4g/2000dps)");
    return true;
}

bool Imu::read(ImuSample& out) {
    if (!ready_ || !bus_) return false;

    uint8_t raw[12]{};
    if (!readBurst(kRegDataStart, raw, sizeof(raw))) {
        return false;
    }

    const int16_t rawAx = le16(raw[0], raw[1]);
    const int16_t rawAy = le16(raw[2], raw[3]);
    const int16_t rawAz = le16(raw[4], raw[5]);
    const int16_t rawGx = le16(raw[6], raw[7]);
    const int16_t rawGy = le16(raw[8], raw[9]);
    const int16_t rawGz = le16(raw[10], raw[11]);

    out.ax = static_cast<float>(rawAx) * kAccScale4g;
    out.ay = static_cast<float>(rawAy) * kAccScale4g;
    out.az = static_cast<float>(rawAz) * kAccScale4g;
    out.gx = static_cast<float>(rawGx) * kGyrScale2000dps;
    out.gy = static_cast<float>(rawGy) * kGyrScale2000dps;
    out.gz = static_cast<float>(rawGz) * kGyrScale2000dps;

    const float yz = sqrtf(out.ay * out.ay + out.az * out.az);
    out.pitchDeg = atan2f(-out.ax, yz) * kRadToDeg;
    out.rollDeg = atan2f(out.ay, out.az) * kRadToDeg;
    return true;
}

void Imu::end() {
    if (ready_ && bus_ && bus_->isReady()) {
        bus_->writeReg8(I2cAddr::kBmi270, kRegPwrCtrl, 0x00);
    }
    ready_ = false;
    bus_ = nullptr;
}

} // namespace krax
