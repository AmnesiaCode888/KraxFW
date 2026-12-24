#pragma once

#include <cstdint>
#include <cstddef>

namespace krax {

// Standard USB HID modifier bits (identical for TinyUSB & BLE HID Keyboard report byte 0)
namespace HidMod {
constexpr uint8_t None   = 0x00;
constexpr uint8_t LCtrl  = 0x01;
constexpr uint8_t LShift = 0x02;
constexpr uint8_t LAlt   = 0x04;
constexpr uint8_t LGui   = 0x08; // Windows / Super key
} // namespace HidMod

namespace HidUsage {
constexpr uint8_t Enter = 0x28;
constexpr uint8_t Esc   = 0x29;
constexpr uint8_t Back  = 0x2A;
constexpr uint8_t Tab   = 0x2B;
constexpr uint8_t Space = 0x2C;
constexpr uint8_t D     = 0x07;
constexpr uint8_t L     = 0x0F;
constexpr uint8_t R     = 0x15;
constexpr uint8_t F4    = 0x3D;
} // namespace HidUsage

enum class HidTransport : uint8_t {
    None = 0,
    Usb,
    Ble,
};

// Keyboard, relative mouse and consumer control service supporting TinyUSB wired mode and NimBLE wireless mode.
// BLE stack is created on demand and fully freed via NimBLEDevice::deinit(true) on disconnect.
class HidRemote {
public:
    // Must be called once at boot (before host enumerates USB-C) so CDC + HID compose cleanly.
    void beginUsbComposite();

    bool isUsbMounted() const;

    // BLE lifecycle (reclaims ~100 KB SRAM cleanly when stopped)
    bool startBle(uint8_t batteryPct);
    void stopBle();
    bool isBleActive() const { return bleActive_; }
    bool isBleConnected() const;
    void setBatteryLevel(uint8_t pct);

    void setActiveTransport(HidTransport tr) { transport_ = tr; }
    HidTransport activeTransport() const { return transport_; }
    bool isConnected() const;

    // Sends a single HID key report (modifier + usage), holds briefly, then releases.
    bool sendKey(uint8_t mods, uint8_t usage, uint16_t holdMs = 18);
    // Sends a single printable ASCII character (US layout) or '\n'/'\t'/'\b'.
    bool sendChar(char c);
    bool sendConsumer(uint16_t usage);
    bool sendMouse(int8_t x, int8_t y, int8_t wheel, uint8_t buttons);
    // Releases all keys on active transport (safety helper).
    void releaseAll();

private:
    bool report(uint8_t id, const uint8_t* data, size_t size);
    bool sendRawReport(uint8_t mods, uint8_t usage);

    HidTransport transport_ = HidTransport::None;
    bool usbInited_ = false;
    bool bleActive_ = false;
};

} // namespace krax
