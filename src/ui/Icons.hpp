#pragma once

#include "DirtyCanvas.hpp"
#include "Theme.hpp"
#include "core/DeviceClassifier.hpp"
#include "core/Types.hpp"
#include <cstdint>

namespace krax::ui {

enum class ByteMood : uint8_t { Alert, Sleep, Curious, Happy };
void drawByteMini(BandPainter& p, const Theme& t, int cx, int cy,
                  ByteMood mood, uint8_t frame = 0);

enum class ConnectScene : uint8_t {
    UsbWait = 0,  // Animated USB-C plug approaching PC port with pulse chevrons
    BlePair,      // Glowing Bluetooth core with symmetrical expanding radio arcs
    WifiJoin,     // Device <-> Router animated link with travelling packet dots
    WifiScan,     // Concentric pulsing WiFi radar waves
    BleScan,      // Concentric pulsing BLE wave rings
};

enum class ModuleIcon : uint8_t {
    Generic = 0,
    WifiScan,
    WifiLan,
    Radar,
    Channels,
    Waveform,
    Info,
    Ble,
    Bars,
    Sliders,
    Battery,
    Chip,
    PowerIr,
    LedBulb,
    HexCode,
    I2cBus,
    Keycap,
    RfAntenna,
    NfcCard,
    IrRx,
    GpsPin,
    SdCard,
    QrCode,
    Mic,
    Script,
    Portal,
};

// Pixel category icons, 13px at 1x through 52px at 4x
void drawCategoryIcon(BandPainter& p, Category cat, int16_t cx, int16_t cy,
                      uint16_t color, uint8_t scale = 1);

// Bespoke 12x12 mini-icon by compile-time ModuleIcon enum (zero strcmp)
void drawModuleIcon(BandPainter& p, ModuleIcon icon, int16_t cx, int16_t cy,
                    uint16_t color);

// Bespoke 11x11 device-type silhouette (Phone, Laptop, Audio, TV, Router, Printer, etc.)
void drawDeviceKindIcon(BandPainter& p, DeviceKind kind, int16_t cx, int16_t cy,
                        uint16_t color);

// Rich transport icons for Remote ModeSelect cards
void drawUsbPlugIcon(BandPainter& p, int16_t cx, int16_t cy, uint16_t color,
                     uint16_t detailColor, bool connected = false);
void drawBleWavesIcon(BandPainter& p, int16_t cx, int16_t cy, uint16_t color,
                      uint16_t waveColor);

// Full-content animated hero scene for connection, pairing, and scanning states.
// `phase` advances smoothly (e.g. (nowMs / 180) % 12).
void drawConnectScene(BandPainter& p, const Theme& t, ConnectScene kind,
                      const char* title, const char* subtitle,
                      const char* pillLabel = nullptr, uint8_t phase = 0);

// 4-stage visual discovery pipeline bar (ARP -> mDNS -> SSDP -> PORT)
void drawStagePipeline(BandPainter& p, const Theme& t, int16_t y,
                       uint8_t activeStage, bool done);

} // namespace krax::ui
