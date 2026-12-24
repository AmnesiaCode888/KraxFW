#include "Peripherals.hpp"
#include "BoardPins.hpp"
#include "core/Logger.hpp"

namespace krax {

HardwareProbe probeOnboardPeripherals(I2cBus& bus) {
    HardwareProbe p{};
    p.tca8418 = bus.probe(I2cAddr::kTca8418);

    if (bus.probe(I2cAddr::kBmi270)) {
        const auto id = bus.readReg8(I2cAddr::kBmi270, 0x00);
        p.bmi270 = id.ok();
        p.bmi270ChipId = id.ok() ? id.value : 0;
    }

    if (bus.probe(I2cAddr::kEs8311)) {
        const auto id = bus.readReg8(I2cAddr::kEs8311, 0xFD);
        p.es8311 = id.ok();
        p.es8311ChipId = id.ok() ? id.value : 0;
    }

    KRAX_LOGI("HW", "Probes: TCA8418=%d BMI270=%d(0x%02X) ES8311=%d(0x%02X)",
               p.tca8418 ? 1 : 0,
               p.bmi270 ? 1 : 0, p.bmi270ChipId,
               p.es8311 ? 1 : 0, p.es8311ChipId);
    return p;
}

const char* knownI2cDeviceName(uint8_t addr) {
    switch (addr) {
        case 0x18: return "ES8311 Codec";
        case 0x34: return "TCA8418 Keypad";
        case 0x3C: return "SSD1306 OLED";
        case 0x48: return "ADS1115 / TMP102";
        case 0x50: return "AT24Cxx EEPROM";
        case 0x51: return "PCF8563 RTC";
        case 0x68: return "MPU/DS3231/BMI";
        case 0x69: return "BMI270 IMU";
        case 0x76:
        case 0x77: return "BME/BMP280";
        case 0x24: return "PN532 NFC";
        default:   return "Unknown";
    }
}

} // namespace krax
