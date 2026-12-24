#pragma once

#include <cstdint>

namespace krax {

// Verified pinout & bus map for M5Stack Cardputer-Adv (Stamp-S3A / ESP32-S3FN8)
struct BoardPins {
    // ST7789V2 1.14" IPS LCD (135x240 native -> 240x135 landscape)
    static constexpr int8_t kLcdMosi = 35;
    static constexpr int8_t kLcdSclk = 36;
    static constexpr int8_t kLcdCs   = 37;
    static constexpr int8_t kLcdDc   = 34;
    static constexpr int8_t kLcdRst  = 33;
    static constexpr int8_t kLcdMiso = -1;
    // NOTE: On Cardputer-Adv, G38 drives LCD BL PWM and shares power rail with RGB LED (G21).
    static constexpr int8_t kLcdBl   = 38;

    // Internal shared I2C bus (TCA8418 + BMI270 + ES8311)
    static constexpr int8_t kI2cSda  = 8;
    static constexpr int8_t kI2cScl  = 9;
    static constexpr uint32_t kI2cFreqHz = 400000;

    // Keyboard controller interrupt (active-low open-drain)
    static constexpr int8_t kKbInt   = 11;

    // Battery voltage divider ADC (Vbat / 2, ADC1)
    static constexpr int8_t kBatAdc  = 10;
    static constexpr uint8_t kBatDividerMul = 2;

    // Boot / side button G0 (active-low)
    static constexpr int8_t kBtnG0   = 0;

    // ES8311 audio codec I2S bus (verified against Cardputer-Adv / M5Unified)
    static constexpr int8_t kI2sBclk = 41;
    static constexpr int8_t kI2sLrck = 43;
    static constexpr int8_t kI2sDout = 42; // ESP32 -> ES8311 DSDIN (Speaker / 3.5mm)
    static constexpr int8_t kI2sDin  = 46; // ES8311 ASDOUT -> ESP32 (Mic)

    // MicroSD card slot / external RF SPI bus
    static constexpr int8_t kSdClk   = 40;
    static constexpr int8_t kSdMosi  = 14;
    static constexpr int8_t kSdMiso  = 39;
    static constexpr int8_t kSdCs    = 12;

    // Misc onboard peripherals
    static constexpr int8_t kIrTx    = 44;
    static constexpr int8_t kRgbLed  = 21;

    // HY2.0-4P Grove port
    static constexpr int8_t kGroveSda = 2;
    static constexpr int8_t kGroveScl = 1;
};

struct I2cAddr {
    static constexpr uint8_t kEs8311  = 0x18;
    static constexpr uint8_t kTca8418 = 0x34;
    static constexpr uint8_t kBmi270  = 0x69;
};

} // namespace krax
