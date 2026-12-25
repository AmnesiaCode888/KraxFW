#include "HidRemote.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>
#include <atomic>

// TinyUSB must be included BEFORE NimBLEHIDDevice so NimBLE's HIDTypes.h
// macro HID_SUBCLASS_NONE doesn't collide with TinyUSB's enum value.
#if !ARDUINO_USB_MODE && CONFIG_TINYUSB_HID_ENABLED
#include "USB.h"
#include "USBHIDKeyboard.h"
#include "USBHIDConsumerControl.h"
#include "USBHIDMouse.h"
#include "tusb.h"
#define KRAX_HAS_TINYUSB_HID 1
#else
#include "class/hid/hid_device.h"
#define KRAX_HAS_TINYUSB_HID 0
#endif

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>

namespace krax {

namespace {

constexpr const char* kBleDeviceName = "Krax-Remote";

// US-QWERTY ASCII -> {HID usage, shiftFlag} stored in Flash (.rodata)
struct HidMapEntry {
    uint8_t usage;
    uint8_t shift;
};

constexpr HidMapEntry kAsciiHid[128] = {
    {0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},
    {0x2A,0},{0x2B,0},{0x28,0},{0,0},{0,0},{0x28,0},{0,0},{0,0}, // BS, TAB, LF, CR
    {0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},
    {0,0},{0,0},{0,0},{0x29,0},{0,0},{0,0},{0,0},{0,0},         // ESC
    {0x2C,0}, // ' '
    {0x1E,1},{0x34,1},{0x20,1},{0x21,1},{0x22,1},{0x24,1},{0x34,0}, // ! " # $ % & '
    {0x26,1},{0x27,1},{0x25,1},{0x2E,1},{0x36,0},{0x2D,0},{0x37,0},{0x38,0}, // ( ) * + , - . /
    {0x27,0},{0x1E,0},{0x1F,0},{0x20,0},{0x21,0},{0x22,0},{0x23,0},{0x24,0},{0x25,0},{0x26,0}, // 0..9
    {0x33,1},{0x33,0},{0x36,1},{0x2E,0},{0x37,1},{0x38,1},{0x1F,1}, // : ; < = > ? @
    {0x04,1},{0x05,1},{0x06,1},{0x07,1},{0x08,1},{0x09,1},{0x0A,1},{0x0B,1},{0x0C,1},{0x0D,1}, // A..J
    {0x0E,1},{0x0F,1},{0x10,1},{0x11,1},{0x12,1},{0x13,1},{0x14,1},{0x15,1},{0x16,1},{0x17,1}, // K..T
    {0x18,1},{0x19,1},{0x1A,1},{0x1B,1},{0x1C,1},{0x1D,1},          // U..Z
    {0x2F,0},{0x31,0},{0x30,0},{0x23,1},{0x2D,1},{0x35,0},          // [ \ ] ^ _ `
    {0x04,0},{0x05,0},{0x06,0},{0x07,0},{0x08,0},{0x09,0},{0x0A,0},{0x0B,0},{0x0C,0},{0x0D,0}, // a..j
    {0x0E,0},{0x0F,0},{0x10,0},{0x11,0},{0x12,0},{0x13,0},{0x14,0},{0x15,0},{0x16,0},{0x17,0}, // k..t
    {0x18,0},{0x19,0},{0x1A,0},{0x1B,0},{0x1C,0},{0x1D,0},          // u..z
    {0x2F,1},{0x31,1},{0x30,1},{0x35,1},{0x4C,0},                   // { | } ~ DEL
};

constexpr uint8_t kKeyboard = 1, kMouse = 2, kConsumer = 4;
constexpr uint8_t kHidReportMap[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(1)),
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(2)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(4))
};

#if KRAX_HAS_TINYUSB_HID
static_assert(HID_REPORT_ID_KEYBOARD == kKeyboard && HID_REPORT_ID_MOUSE == kMouse &&
              HID_REPORT_ID_CONSUMER_CONTROL == kConsumer, "USB/BLE report IDs must match");
// Register each descriptor before the CDC composite enumerates. USBHID exposes
// completion status, unlike the keyboard and mouse convenience wrappers.
USBHIDKeyboard s_usbKb;
USBHIDMouse s_usbMouse;
USBHIDConsumerControl s_usbMedia;
USBHID s_usb;
#endif

NimBLEHIDDevice* s_hidDev = nullptr;
NimBLECharacteristic* s_inputs[kConsumer + 1]{};
// The host task owns NimBLE's subscriber vector. Publish just the flags
// needed by the UI thread, including the encrypted link requirement for HID.
std::atomic<bool> s_encrypted{false};
std::atomic<uint8_t> s_subscribed{0};

class BleServerCallbacks final : public NimBLEServerCallbacks {
    void onAuthenticationComplete(ble_gap_conn_desc* desc) override {
        s_encrypted = desc->sec_state.encrypted;
    }
    void onDisconnect(NimBLEServer*) override {
        s_encrypted = false;
        s_subscribed = 0;
    }
};

class ReportCallbacks final : public NimBLECharacteristicCallbacks {
    void onSubscribe(NimBLECharacteristic* input, ble_gap_conn_desc*, uint16_t value) override {
        uint8_t flag = 0;
        if (input == s_inputs[kKeyboard]) flag = kKeyboard;
        else if (input == s_inputs[kMouse]) flag = kMouse;
        else if (input == s_inputs[kConsumer]) flag = kConsumer;
        else return;
        if (value & 1) s_subscribed |= flag;
        else s_subscribed &= uint8_t(~flag);
    }
};

ReportCallbacks s_reports;
BleServerCallbacks s_bleCallbacks;

} // namespace

void HidRemote::beginUsbComposite() {
#if KRAX_HAS_TINYUSB_HID
    if (usbInited_) return;
    s_usbKb.begin();
    s_usbMouse.begin();
    s_usbMedia.begin();
    USB.productName(kBleDeviceName);
    USB.manufacturerName("KraxFW");
    USB.begin();
    usbInited_ = true;
#endif
}

bool HidRemote::isUsbMounted() const {
#if KRAX_HAS_TINYUSB_HID
    return usbInited_ && (static_cast<bool>(USB) || tud_mounted());
#else
    return false;
#endif
}

bool HidRemote::startBle(uint8_t batteryPct) {
    if (bleActive_) return true;

    s_encrypted = false;
    s_subscribed = 0;

    NimBLEDevice::init(kBleDeviceName);
    NimBLEDevice::setPower(ESP_PWR_LVL_P6);
    NimBLEDevice::setSecurityAuth(true, false, true); // Bonding + Secure Connections (Just Works)

    auto* server = NimBLEDevice::createServer();
    if (!server) {
        NimBLEDevice::deinit(true);
        return false;
    }
    server->setCallbacks(&s_bleCallbacks, false); // Static storage; never delete on deinit.

    s_hidDev = new NimBLEHIDDevice(server);
    if (!s_hidDev) {
        NimBLEDevice::deinit(true);
        return false;
    }

    s_inputs[kKeyboard] = s_hidDev->inputReport(kKeyboard);
    s_inputs[kMouse] = s_hidDev->inputReport(kMouse);
    s_inputs[kConsumer] = s_hidDev->inputReport(kConsumer);
    for (auto* input : s_inputs) if (input) input->setCallbacks(&s_reports);
    s_hidDev->outputReport(kKeyboard);
    s_hidDev->manufacturer()->setValue("KraxFW");
    s_hidDev->pnp(0x02, 0x303A, 0x4844, 0x0100);
    s_hidDev->hidInfo(0x00, 0x01);
    s_hidDev->reportMap(const_cast<uint8_t*>(kHidReportMap), sizeof(kHidReportMap));
    s_hidDev->setBatteryLevel(batteryPct);
    s_hidDev->startServices();

    auto* adv = NimBLEDevice::getAdvertising();
    adv->setAppearance(HID_KEYBOARD);
    adv->addServiceUUID(s_hidDev->hidService()->getUUID());
    adv->setScanResponse(true);
    bleActive_ = true;
    if (!adv->start()) {
        stopBle();
        return false;
    }
    KRAX_LOGI("BLEHID", "Advertising as '%s'", kBleDeviceName);
    return true;
}

void HidRemote::stopBle() {
    if (!bleActive_) return;
    if (auto* srv = NimBLEDevice::getServer()) {
        srv->advertiseOnDisconnect(false);
    }
    if (auto* adv = NimBLEDevice::getAdvertising()) {
        adv->stop();
    }
    bool hadPeers = false;
    if (auto* srv = NimBLEDevice::getServer()) {
        const auto peers = srv->getPeerDevices();
        hadPeers = !peers.empty();
        for (uint16_t handle : peers) {
            srv->disconnect(handle);
        }
    }
    if (hadPeers) {
        delay(20);
    }
    bleActive_ = false;
    s_encrypted = false;
    s_subscribed = 0;
    // Stop NimBLE host task BEFORE clearing pointers and freeing s_hidDev.
    NimBLEDevice::deinit(true);
    for (auto& input : s_inputs) input = nullptr;
    delete s_hidDev;
    s_hidDev = nullptr;
    KRAX_LOGI("BLEHID", "Stopped & freed BLE stack");
}

void HidRemote::setBatteryLevel(uint8_t pct) {
    if (bleActive_ && s_hidDev) {
        s_hidDev->setBatteryLevel(pct);
    }
}

bool HidRemote::isBleConnected() const {
    return bleActive_ && s_encrypted && (s_subscribed & kKeyboard);
}

bool HidRemote::isConnected() const {
    if (transport_ == HidTransport::Ble) return isBleConnected();
    if (transport_ == HidTransport::Usb) return isUsbMounted();
    return false;
}

bool HidRemote::report(uint8_t id, const uint8_t* data, size_t size) {
    if (!isConnected()) return false;
    if (transport_ == HidTransport::Ble) {
        if (id > kConsumer) return false;
        auto* input = s_inputs[id];
        if (!input || !(s_subscribed & id)) return false;
        input->notify(data, size);
        return true;
    }
#if KRAX_HAS_TINYUSB_HID
    return s_usb.SendReport(id, data, size, 20);
#else
    return false;
#endif
}

bool HidRemote::sendRawReport(uint8_t mods, uint8_t usage) {
    const uint8_t keys[8] = {mods, 0, usage};
    return report(kKeyboard, keys, sizeof(keys));
}

bool HidRemote::sendMouse(int8_t x, int8_t y, int8_t wheel, uint8_t buttons) {
    const uint8_t mouse[] = {buttons, uint8_t(x), uint8_t(y), uint8_t(wheel), 0};
    return report(kMouse, mouse, sizeof(mouse));
}

bool HidRemote::sendConsumer(uint16_t usage) {
    const uint8_t value[] = {uint8_t(usage), uint8_t(usage >> 8)};
    return report(kConsumer, value, sizeof(value));
}

bool HidRemote::sendKey(uint8_t mods, uint8_t usage, uint16_t holdMs) {
    if (!sendRawReport(mods, usage)) return false;
    delay(holdMs);
    const bool released = sendRawReport(0, 0);
    delay(8);
    return released;
}

bool HidRemote::sendChar(char c) {
    const uint8_t idx = static_cast<uint8_t>(c);
    if (idx >= 128) return false;
    const HidMapEntry entry = kAsciiHid[idx];
    if (entry.usage == 0) return false;
    const uint8_t mods = entry.shift ? HidMod::LShift : HidMod::None;
    return sendKey(mods, entry.usage, 10);
}

void HidRemote::releaseAll() {
    sendRawReport(0, 0);
    sendConsumer(0);
    sendMouse(0, 0, 0, 0);
}

} // namespace krax
