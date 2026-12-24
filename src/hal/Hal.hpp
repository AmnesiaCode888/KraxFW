#pragma once

#include "Audio.hpp"
#include "Display.hpp"
#include "HidRemote.hpp"
#include "I2cBus.hpp"
#include "Keyboard.hpp"
#include "Peripherals.hpp"
#include "Power.hpp"
#include "SettingsStore.hpp"
#include "WifiCredsStore.hpp"
#include "core/Config.hpp"

namespace krax {

// Single owned aggregate for Cardputer-Adv hardware subsystems.
struct Hal {
    I2cBus i2c;
    Display display;
    Keyboard keyboard;
    Power power;
    SettingsStore settings;
    WifiCredsStore wifiCreds;
    Audio audio;
    HidRemote hid;
    HardwareProbe probes{};

    bool begin(AppConfig& outConfig);
};

} // namespace krax
