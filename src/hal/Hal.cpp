#include "Hal.hpp"
#include "BoardPins.hpp"
#include "core/Logger.hpp"
#include <Wire.h>

namespace krax {

bool Hal::begin(AppConfig& outConfig) {
    // 1. Load persisted configuration before lighting up the screen
    const auto cfgRes = settings.load();
    outConfig = cfgRes.value;
    outConfig.sanitize();

    // 2. Internal shared I2C bus (TCA8418 + BMI270 + ES8311)
    if (!i2c.begin(Wire, BoardPins::kI2cSda, BoardPins::kI2cScl, BoardPins::kI2cFreqHz)) {
        KRAX_LOGE("HAL", "Internal I2C init failed");
    }

    // 3. Probe onboard chips without allocating heavy drivers
    probes = probeOnboardPeripherals(i2c);

    // 4. Display (ST7789V2, 240x135 landscape)
    if (!display.begin(outConfig.brightness)) {
        KRAX_LOGE("HAL", "Display init failed");
        return false;
    }

    // 4b. Register TinyUSB HID keyboard + CDC composite (no keystrokes sent until Remote runs)
    hid.beginUsbComposite();

    // 5. Keyboard (TCA8418 + BtnG0)
    keyboard.begin(i2c);

    // 6. Battery & power telemetry
    power.begin();

    return true;
}

} // namespace krax
