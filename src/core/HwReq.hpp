#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

enum class HwKind : uint8_t {
    SubGhz = 0,
    Nfc,
    Nrf24,
    IrRx,
    Gps,
    SdCard,
    Imu,
    Audio,
    IrTx,
};

struct HwSpec {
    HwKind kind;
    const char* title;       // Screen title
    const char* component;   // Exact missing chip / module name
    const char* busPins;     // Cardputer-Adv wiring / bus
    const char* missingHint; // Why it cannot run
    bool liveCheck;          // True if software can probe it at runtime
};

inline constexpr HwSpec kHwSpecs[] = {
    {HwKind::SubGhz, "Sub-GHz", "CC1101 (433/868MHz)",
     "SPI G40/14/39 · CS G12", "External RF module required", false},
    {HwKind::Nfc, "NFC / RFID", "PN532 NFC module",
     "Grove I2C G2/G1 · 0x24", "Not detected on Grove I2C", true},
    {HwKind::Nrf24, "2.4 GHz RF", "NRF24L01+ PA/LNA",
     "SPI G40/14/39 · CS G12", "External radio required", false},
    {HwKind::IrRx, "IR Capture", "VS1838B / TSOP38238",
     "Grove IN G1 · 3.3V", "Board has IR TX only (G44)", false},
    {HwKind::Gps, "GPS", "AT6558 / NEO-6M UART",
     "Grove UART G2/G1", "External GPS unit required", false},
    {HwKind::SdCard, "MicroSD", "microSD card (FAT32)",
     "SD slot G40/14/39 CS12", "No card inserted in slot", true},
    {HwKind::Imu, "Motion IMU", "BMI270 6-axis IMU",
     "Internal I2C G8/G9 0x69", "IMU not responding on I2C", true},
    {HwKind::Audio, "Audio", "ES8311 codec + speaker",
     "I2C 0x18 · I2S G41-43", "Codec not responding on I2C", true},
    {HwKind::IrTx, "IR Emitter", "940nm IR LED (RMT1)",
     "Internal GPIO44", "RMT TX init failed", true},
};

constexpr const HwSpec& hwSpecFor(HwKind kind) {
    const auto idx = static_cast<size_t>(kind);
    return kHwSpecs[idx < (sizeof(kHwSpecs) / sizeof(kHwSpecs[0])) ? idx : 0];
}

} // namespace krax
