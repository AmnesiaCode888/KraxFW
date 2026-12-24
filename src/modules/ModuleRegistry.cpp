#include "ModuleRegistry.hpp"
#include "ble/BleScanModule.hpp"
#include "ble/BleStatsModule.hpp"
#include "finder/FinderModule.hpp"
#include "hardware/HwReqModule.hpp"
#include "remote/RemoteModule.hpp"
#include "system/PowerInfoModule.hpp"
#include "system/SettingsModule.hpp"
#include "system/SystemInfoModule.hpp"
#include "tools/I2cScannerModule.hpp"
#include "tools/IrRemoteModule.hpp"
#include "tools/KeyTesterModule.hpp"
#include "tools/RgbLedModule.hpp"
#include "wifi/WifiChannelModule.hpp"
#include "wifi/WifiInfoModule.hpp"
#include "wifi/WifiLanModule.hpp"
#include "wifi/WifiRssiModule.hpp"
#include "wifi/WifiScanModule.hpp"
#include <cstring>
#include <new>

namespace krax {

template <typename T, typename... Args>
IModule* makeInArena(void* arena, Args&&... args) {
    static_assert(sizeof(T) <= ModuleRegistry::kArenaSize, "Module exceeds static arena size");
    static_assert(alignof(T) <= 8, "Module alignment exceeds arena alignment");
    return new (arena) T(args...);
}

static const ModuleEntry kEntries[] = {
    // WiFi Suite (6 live tools)
    {{"wifi.scan", "Networks", "2.4 GHz", Category::WiFi, false},
     [](void* a) { return makeInArena<WifiScanModule>(a); }},
    {{"wifi.lan", "LAN devices", "CONNECT", Category::WiFi, false},
     [](void* a) { return makeInArena<WifiLanModule>(a); }},
    {{"wifi.finder", "Device finder", "AUDIO", Category::WiFi, false},
     [](void* a) { return makeInArena<FinderModule>(a, FinderSource::WifiAp); }},
    {{"wifi.channels", "Channel map", "1 - 13", Category::WiFi, false},
     [](void* a) { return makeInArena<WifiChannelModule>(a); }},
    {{"wifi.rssi", "Live signal", "dBm", Category::WiFi, false},
     [](void* a) { return makeInArena<WifiRssiModule>(a); }},
    {{"wifi.info", "Radio info", "MAC / TX", Category::WiFi, false},
     [](void* a) { return makeInArena<WifiInfoModule>(a); }},

    // BLE Suite (3 live tools)
    {{"ble.scan", "Scanner", "SMART", Category::Ble, false},
     [](void* a) { return makeInArena<BleScanModule>(a); }},
    {{"ble.radar", "Device finder", "AUDIO", Category::Ble, false},
     [](void* a) { return makeInArena<FinderModule>(a, FinderSource::Ble); }},
    {{"ble.stats", "Env Stats", "MAP", Category::Ble, false},
     [](void* a) { return makeInArena<BleStatsModule>(a); }},

    // Remote (launches directly from Home)
    {{"remote.hid", "Remote PC", "USB/BT", Category::Remote, false},
     [](void* a) { return makeInArena<RemoteModule>(a); }},

    // System & Hardware Suite (7 live tools)
    {{"sys.settings", "Settings", "NVS", Category::System, false},
     [](void* a) { return makeInArena<SettingsModule>(a); }},
    {{"sys.power", "Battery & Power", "LIVE", Category::System, false},
     [](void* a) { return makeInArena<PowerInfoModule>(a); }},
    {{"sys.info", "Chip & Memory", "LIVE", Category::System, false},
     [](void* a) { return makeInArena<SystemInfoModule>(a); }},
    {{"sys.ir", "IR Remote", "G44", Category::System, false},
     [](void* a) { return makeInArena<IrRemoteModule>(a); }},
    {{"sys.led", "RGB LED", "G21", Category::System, false},
     [](void* a) { return makeInArena<RgbLedModule>(a); }},
    {{"sys.i2c", "I2C Scanner", "HW", Category::System, false},
     [](void* a) { return makeInArena<I2cScannerModule>(a); }},
    {{"sys.keys", "Key Tester", "HW", Category::System, false},
     [](void* a) { return makeInArena<KeyTesterModule>(a); }},

    {{"ir.tv", "TV control", "ALL IR", Category::Signals, false},
     [](void* a) { return makeInArena<IrRemoteModule>(a, IrRemoteModule::Tool::Tv); }},
    {{"ir.led", "LED strip", "RGB", Category::Signals, false},
     [](void* a) { return makeInArena<IrRemoteModule>(a, IrRemoteModule::Tool::Led); }},
    {{"ir.code", "Custom code", "HEX", Category::Signals, false},
     [](void* a) { return makeInArena<IrRemoteModule>(a, IrRemoteModule::Tool::Custom); }},

    // External Add-ons (honest live/spec missing-component checks)
    {{"hw.subghz", "Sub-GHz", "CC1101", Category::Addons, false},
     [](void* a) { return makeInArena<HwReqModule>(a, HwKind::SubGhz); }},
    {{"hw.nfc", "NFC / RFID", "PN532", Category::Addons, false},
     [](void* a) { return makeInArena<HwReqModule>(a, HwKind::Nfc); }},
    {{"hw.nrf24", "2.4 GHz RF", "NRF24", Category::Addons, false},
     [](void* a) { return makeInArena<HwReqModule>(a, HwKind::Nrf24); }},
    {{"hw.irrx", "IR Capture", "RX MOD", Category::Addons, false},
     [](void* a) { return makeInArena<HwReqModule>(a, HwKind::IrRx); }},
    {{"hw.gps", "GPS", "UART", Category::Addons, false},
     [](void* a) { return makeInArena<HwReqModule>(a, HwKind::Gps); }},
    {{"hw.sd", "MicroSD", "SPI SD", Category::Addons, false},
     [](void* a) { return makeInArena<HwReqModule>(a, HwKind::SdCard); }},
};

constexpr size_t kEntryCount = sizeof(kEntries) / sizeof(kEntries[0]);

alignas(8) uint8_t ModuleRegistry::s_arena[ModuleRegistry::kArenaSize]{};
IModule* ModuleRegistry::s_active = nullptr;

size_t ModuleRegistry::totalCount() {
    return kEntryCount;
}

const ModuleEntry* ModuleRegistry::entryAt(size_t index) {
    return index < kEntryCount ? &kEntries[index] : nullptr;
}

size_t ModuleRegistry::countInCategory(Category cat, bool includeStubs) {
    size_t n = 0;
    for (size_t i = 0; i < kEntryCount; ++i) {
        if (kEntries[i].desc.category == cat && (includeStubs || !kEntries[i].desc.isStub)) {
            ++n;
        }
    }
    return n;
}

size_t ModuleRegistry::liveCountInCategory(Category cat) {
    return countInCategory(cat, false);
}

size_t ModuleRegistry::findByCategory(Category cat, size_t ordinal) {
    size_t seen = 0;
    for (size_t i = 0; i < kEntryCount; ++i) {
        if (kEntries[i].desc.category == cat) {
            if (seen == ordinal) return i;
            ++seen;
        }
    }
    return kEntryCount;
}

size_t ModuleRegistry::findById(const char* id) {
    if (!id) return kEntryCount;
    for (size_t i = 0; i < kEntryCount; ++i) {
        if (kEntries[i].desc.id && strcmp(kEntries[i].desc.id, id) == 0) {
            return i;
        }
    }
    return kEntryCount;
}

IModule* ModuleRegistry::constructActive(size_t index) {
    destroyActive();
    if (index >= kEntryCount) return nullptr;
    s_active = kEntries[index].construct(s_arena);
    return s_active;
}

void ModuleRegistry::destroyActive() {
    if (s_active) {
        s_active->~IModule();
        s_active = nullptr;
    }
}

IModule* ModuleRegistry::active() {
    return s_active;
}

} // namespace krax
