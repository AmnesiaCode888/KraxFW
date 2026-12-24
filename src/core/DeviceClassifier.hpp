#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

enum class DeviceKind : uint8_t {
    Unknown = 0,
    Phone,
    Laptop,
    Tablet,
    Audio,
    Watch,
    Tracker,
    Tv,
    Printer,
    Camera,
    Router,
    IoT,
    Console,
    Nas,
};

// Bitmask for probed LAN TCP ports (16 bits).
namespace LanPort {
constexpr uint16_t Ssh      = 1u << 0;  // 22
constexpr uint16_t Http     = 1u << 1;  // 80
constexpr uint16_t Https    = 1u << 2;  // 443
constexpr uint16_t Smb      = 1u << 3;  // 445
constexpr uint16_t Afp      = 1u << 4;  // 548
constexpr uint16_t Rtsp     = 1u << 5;  // 554
constexpr uint16_t Ipp      = 1u << 6;  // 631
constexpr uint16_t Rdp      = 1u << 7;  // 3389
constexpr uint16_t DsmUpnp  = 1u << 8;  // 5000
constexpr uint16_t Cast8008 = 1u << 9;  // 8008
constexpr uint16_t Cast8009 = 1u << 10; // 8009
constexpr uint16_t HttpAlt  = 1u << 11; // 8080
constexpr uint16_t RawPrint = 1u << 12; // 9100
constexpr uint16_t AppleMob = 1u << 13; // 62078 (iOS lockdownd)
} // namespace LanPort

// Bitmask for discovered mDNS service records.
namespace MdnsSvc {
constexpr uint16_t AirPlay    = 1u << 0; // _airplay._tcp / _raop._tcp
constexpr uint16_t GoogleCast = 1u << 1; // _googlecast._tcp
constexpr uint16_t Ipp        = 1u << 2; // _ipp._tcp / _printer._tcp
constexpr uint16_t Smb        = 1u << 3; // _smb._tcp
constexpr uint16_t Ssh        = 1u << 4; // _ssh._tcp
constexpr uint16_t HomeKit    = 1u << 5; // _hap._tcp
constexpr uint16_t Spotify    = 1u << 6; // _spotify-connect._tcp
constexpr uint16_t AppleComp  = 1u << 7; // _companion-link._tcp
constexpr uint16_t Http       = 1u << 8; // _http._tcp
constexpr uint16_t Workstn    = 1u << 9; // _workstation._tcp
} // namespace MdnsSvc

struct DeviceSignals {
    uint8_t mac[6]{};
    bool macValid = false;
    bool randomMac = false;   // BLE random addrType or known random flag

    const char* name = nullptr;      // BLE GAP name / WiFi SSID / mDNS host / SSDP name
    const char* extraText = nullptr; // SSDP SERVER/ST/USN or mDNS instance string

    // BLE advertising fields
    bool hasMfg = false;
    uint16_t mfgId = 0;
    const uint8_t* mfgData = nullptr;
    uint8_t mfgLen = 0;
    const uint16_t* svcUuids16 = nullptr;
    uint8_t svcUuidCount = 0;
    uint16_t appearance = 0;

    // Wi-Fi LAN fields
    uint16_t portMask = 0;
    uint16_t mdnsMask = 0;
    bool isGateway = false;

    // Wi-Fi AP fields
    bool isAp = false;
    bool hidden = false;
};

struct DeviceIdentity {
    DeviceKind kind = DeviceKind::Unknown;
    uint8_t confidence = 0;      // 0..100
    const char* vendor = nullptr;
    char modelHint[24]{};
    char reason[24]{};
};

namespace classifier {

const char* kindBadge(DeviceKind kind);
const char* kindLabel(DeviceKind kind);
bool isLocallyAdministeredMac(const uint8_t mac[6]);
const char* lookupOuiVendor(const uint8_t mac[6]);
const char* lookupBleCompany(uint16_t companyId);
const char* appleContinuityTypeLabel(uint8_t type);

void formatPortMask(uint16_t mask, char* out, size_t maxLen);
void formatMdnsMask(uint16_t mask, char* out, size_t maxLen);

DeviceIdentity classify(const DeviceSignals& sig);

} // namespace classifier
} // namespace krax
