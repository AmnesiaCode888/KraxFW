#include "ModuleRegistry.hpp"
#include "modules/ScreenAdapter.hpp"
#include "addons/AddonsModule.hpp"
#include "ble/BleHeadphonesModule.hpp"
#include "ble/BleScanModule.hpp"
#include "ble/BleStatsModule.hpp"
#include "finder/FinderModule.hpp"
#include "remote/DuckyMacroModule.hpp"
#include "remote/RemoteModule.hpp"
#include "signals/IrRemoteModule.hpp"
#include "system/I2cScannerModule.hpp"
#include "system/KeyTesterModule.hpp"
#include "system/MicSpectrumModule.hpp"
#include "system/PowerInfoModule.hpp"
#include "system/QrToolModule.hpp"
#include "system/RgbLedModule.hpp"
#include "system/SettingsModule.hpp"
#include "system/SystemInfoModule.hpp"
#include "wifi/WebPortalModule.hpp"
#include "wifi/WifiApModule.hpp"
#include "wifi/WifiChannelModule.hpp"
#include "wifi/WifiDeauthModule.hpp"
#include "wifi/WifiProbeModule.hpp"
#include "wifi/WifiLabPortalModule.hpp"
#include "wifi/WifiInfoModule.hpp"
#include "wifi/WifiLanModule.hpp"
#include "wifi/WifiRssiModule.hpp"
#include "wifi/WifiScanModule.hpp"
#include "wifi/WifiSetupModule.hpp"
#include <cstring>
#include <new>

namespace krax {

using ui::ModuleIcon;

template <typename T, typename... Args>
IModule* makeInArena(void* arena, Args&&... args) {
    static_assert(sizeof(T) <= ModuleRegistry::kArenaSize, "Module exceeds static arena size");
    static_assert(alignof(T) <= 8, "Module alignment exceeds arena alignment");
    return new (arena) T(args...);
}

template <typename TScreen, typename... Args>
IModule* makeScreenInArena(void* arena, Args&&... args) {
    using Adapter = ScreenModuleAdapter<TScreen, Args...>;
    static_assert(sizeof(Adapter) <= ModuleRegistry::kArenaSize, "Screen exceeds static arena size");
    static_assert(alignof(Adapter) <= 8, "Screen alignment exceeds arena alignment");
    return new (arena) Adapter(args...);
}

static const ModuleEntry kEntries[] = {
    // WiFi Suite (9 tools — Internet/WPS right at top)
    {{"krax.wifi", "Internet", "WPS/QR", Category::WiFi, ModuleIcon::WifiScan, false},
     [](void* a) { return makeInArena<WifiSetupModule>(a); }},
    {{"wifi.scan", "Networks", "2.4 GHz", Category::WiFi, ModuleIcon::WifiScan, false},
     [](void* a) { return makeInArena<WifiScanModule>(a); }},
    {{"wifi.lan", "LAN devices", "CONNECT", Category::WiFi, ModuleIcon::WifiLan, false},
     [](void* a) { return makeInArena<WifiLanModule>(a); }},
    {{"wifi.portal", "Web Portal", "AP+QR", Category::WiFi, ModuleIcon::Portal, false},
     [](void* a) { return makeInArena<WebPortalModule>(a); }},
    {{"wifi.finder", "Device finder", "AUDIO", Category::WiFi, ModuleIcon::Radar, false},
     [](void* a) { return makeInArena<FinderModule>(a, FinderSource::WifiAp); }},
    {{"wifi.channels", "Channel map", "1 - 13", Category::WiFi, ModuleIcon::Channels, false},
     [](void* a) { return makeInArena<WifiChannelModule>(a); }},
    {{"wifi.rssi", "Live signal", "dBm", Category::WiFi, ModuleIcon::Waveform, false},
     [](void* a) { return makeInArena<WifiRssiModule>(a); }},
    {{"wifi.info", "Radio info", "MAC / TX", Category::WiFi, ModuleIcon::Info, false},
     [](void* a) { return makeInArena<WifiInfoModule>(a); }},
    {{"wifi.ap", "AP Spoofer", "SPOOF", Category::WiFi, ModuleIcon::Portal, false},
     [](void* a) { return makeScreenInArena<WifiApModule>(a); }},
    {{"wifi.deauth", "Deauth Lab", "OWN NET", Category::WiFi, ModuleIcon::Waveform, false},
     [](void* a) { return makeScreenInArena<WifiDeauthModule>(a); }},
    {{"wifi.probe", "Probe Sniffer", "PASSIVE", Category::WiFi, ModuleIcon::Radar, false},
     [](void* a) { return makeScreenInArena<WifiProbeModule>(a); }},
    {{"wifi.labportal", "Lab Portal", "OWN NET", Category::WiFi, ModuleIcon::Portal, false},
     [](void* a) { return makeScreenInArena<WifiLabPortalModule>(a); }},

    // BLE Suite (4 tools)
    {{"ble.scan", "Scanner", "SMART", Category::Ble, ModuleIcon::Ble, false},
     [](void* a) { return makeInArena<BleScanModule>(a); }},
    {{"ble.radar", "Device finder", "AUDIO", Category::Ble, ModuleIcon::Radar, false},
     [](void* a) { return makeInArena<FinderModule>(a, FinderSource::Ble); }},
    {{"ble.stats", "Env Stats", "MAP", Category::Ble, ModuleIcon::Bars, false},
     [](void* a) { return makeInArena<BleStatsModule>(a); }},
    {{"ble.phones", "BLE Phones", "IOS/AND", Category::Ble, ModuleIcon::Ble, false},
     [](void* a) { return makeScreenInArena<BleHeadphonesModule>(a); }},

    // Remote (launches directly from Home)
    {{"remote.hid", "Remote PC", "USB/BT", Category::Remote, ModuleIcon::Keycap, false},
     [](void* a) { return makeInArena<RemoteModule>(a); }},

    // System & Onboard Hardware Suite (9 focused tools — IR lives cleanly under Signals)
    {{"sys.settings", "Settings", "NVS", Category::System, ModuleIcon::Sliders, false},
     [](void* a) { return makeScreenInArena<SettingsModule>(a); }},
    {{"sys.ducky", "Ducky Macros", "LFS", Category::System, ModuleIcon::Script, false},
     [](void* a) { return makeInArena<DuckyMacroModule>(a); }},
    {{"sys.mic", "Mic Spectrum", "ES8311", Category::System, ModuleIcon::Mic, false},
     [](void* a) { return makeInArena<MicSpectrumModule>(a); }},
    {{"sys.qr", "QR Code", "GEN", Category::System, ModuleIcon::QrCode, false},
     [](void* a) { return makeInArena<QrToolModule>(a); }},
    {{"sys.power", "Battery & Power", "LIVE", Category::System, ModuleIcon::Battery, false},
     [](void* a) { return makeScreenInArena<PowerInfoModule>(a); }},
    {{"sys.info", "Chip & Memory", "LIVE", Category::System, ModuleIcon::Chip, false},
     [](void* a) { return makeInArena<SystemInfoModule>(a); }},
    {{"sys.led", "RGB LED", "G21", Category::System, ModuleIcon::LedBulb, false},
     [](void* a) { return makeInArena<RgbLedModule>(a); }},
    {{"sys.i2c", "I2C Scanner", "HW", Category::System, ModuleIcon::I2cBus, false},
     [](void* a) { return makeInArena<I2cScannerModule>(a); }},
    {{"sys.keys", "Key Tester", "HW", Category::System, ModuleIcon::Keycap, false},
     [](void* a) { return makeInArena<KeyTesterModule>(a); }},

    // Signals / IR Suite (3 tools)
    {{"ir.tv", "Universal IR", "6 DEV", Category::Signals, ModuleIcon::PowerIr, false},
     [](void* a) { return makeInArena<IrRemoteModule>(a, IrRemoteModule::Tool::Tv); }},
    {{"ir.led", "LED strip", "RGB", Category::Signals, ModuleIcon::LedBulb, false},
     [](void* a) { return makeInArena<IrRemoteModule>(a, IrRemoteModule::Tool::Led); }},
    {{"ir.code", "Custom code", "HEX", Category::Signals, ModuleIcon::HexCode, false},
     [](void* a) { return makeInArena<IrRemoteModule>(a, IrRemoteModule::Tool::Custom); }},

    // User Add-ons (LittleFS /addons/*.kbc uploaded via USB-C — starts empty)
    {{"addons.list", "Add-ons", "KBC", Category::Addons, ModuleIcon::Script, false},
     [](void* a) { return makeInArena<ScreenModuleAdapter<AddonsModule>>(a); }},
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
