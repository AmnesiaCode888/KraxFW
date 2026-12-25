#include "DeviceClassifier.hpp"
#include <cstdio>
#include <cstring>

namespace krax::classifier {

namespace {

struct OuiEntry {
    uint8_t b0, b1, b2;
    const char* vendor;
    DeviceKind hint;
};

// High-value Flash-resident OUI table (no heap, zero RAM).
// Focuses on consumer electronics, phones, laptops, routers, cameras, printers, and IoT.
constexpr OuiEntry kOuiTable[] = {
    // Apple
    {0x00, 0x03, 0x93, "Apple", DeviceKind::Unknown},
    {0x00, 0x17, 0xF2, "Apple", DeviceKind::Unknown},
    {0x00, 0x1E, 0xC2, "Apple", DeviceKind::Unknown},
    {0x00, 0x25, 0x00, "Apple", DeviceKind::Unknown},
    {0x04, 0x0C, 0xCE, "Apple", DeviceKind::Unknown},
    {0x14, 0x10, 0x9F, "Apple", DeviceKind::Unknown},
    {0x28, 0xCF, 0xE9, "Apple", DeviceKind::Unknown},
    {0x3C, 0x06, 0x30, "Apple", DeviceKind::Unknown},
    {0x40, 0xA6, 0xD9, "Apple", DeviceKind::Unknown},
    {0x50, 0x32, 0x37, "Apple", DeviceKind::Unknown},
    {0x60, 0xF8, 0x1D, "Apple", DeviceKind::Unknown},
    {0x70, 0xDE, 0xE2, "Apple", DeviceKind::Unknown},
    {0x88, 0x66, 0x5A, "Apple", DeviceKind::Unknown},
    {0xA4, 0x83, 0xE7, "Apple", DeviceKind::Unknown},
    {0xAC, 0xBC, 0x32, "Apple", DeviceKind::Unknown},
    {0xBC, 0x92, 0x6B, "Apple", DeviceKind::Unknown},
    {0xDC, 0x2B, 0x2A, "Apple", DeviceKind::Unknown},
    {0xF0, 0x18, 0x98, "Apple", DeviceKind::Unknown},
    // Samsung
    {0x00, 0x12, 0xFB, "Samsung", DeviceKind::Unknown},
    {0x00, 0x16, 0x32, "Samsung", DeviceKind::Unknown},
    {0x1C, 0x66, 0xAA, "Samsung", DeviceKind::Unknown},
    {0x24, 0x4B, 0x03, "Samsung", DeviceKind::Unknown},
    {0x34, 0x23, 0xBA, "Samsung", DeviceKind::Unknown},
    {0x50, 0xCC, 0xF8, "Samsung", DeviceKind::Unknown},
    {0x78, 0x47, 0x1D, "Samsung", DeviceKind::Unknown},
    {0x8C, 0x77, 0x12, "Samsung", DeviceKind::Unknown},
    {0xA0, 0x82, 0x1F, "Samsung", DeviceKind::Unknown},
    {0xBC, 0x14, 0x85, "Samsung", DeviceKind::Unknown},
    {0xD0, 0x22, 0xBE, "Samsung", DeviceKind::Unknown},
    {0xE4, 0x7C, 0xF9, "Samsung", DeviceKind::Unknown},
    // Google
    {0x3C, 0x5A, 0xB4, "Google", DeviceKind::Unknown},
    {0x54, 0x60, 0x09, "Google", DeviceKind::Tv},
    {0xF4, 0xF5, 0xD8, "Google", DeviceKind::Unknown},
    {0xF8, 0x8F, 0xCA, "Google", DeviceKind::Unknown},
    {0xD8, 0x6C, 0x63, "Google", DeviceKind::IoT},
    // Espressif (ESP8266 / ESP32)
    {0x24, 0x0A, 0xC4, "Espressif", DeviceKind::IoT},
    {0x24, 0x6F, 0x28, "Espressif", DeviceKind::IoT},
    {0x30, 0xAE, 0xA4, "Espressif", DeviceKind::IoT},
    {0x3C, 0x71, 0xBF, "Espressif", DeviceKind::IoT},
    {0x48, 0xE7, 0x29, "Espressif", DeviceKind::IoT},
    {0x5C, 0xCF, 0x7F, "Espressif", DeviceKind::IoT},
    {0x7C, 0x9E, 0xBD, "Espressif", DeviceKind::IoT},
    {0x80, 0x7D, 0x3A, "Espressif", DeviceKind::IoT},
    {0x84, 0xCC, 0xA8, "Espressif", DeviceKind::IoT},
    {0xA4, 0xCF, 0x12, "Espressif", DeviceKind::IoT},
    {0xAC, 0x67, 0xB2, "Espressif", DeviceKind::IoT},
    {0xB4, 0xE6, 0x2D, "Espressif", DeviceKind::IoT},
    {0xC4, 0x4F, 0x33, "Espressif", DeviceKind::IoT},
    {0xCC, 0x50, 0xE3, "Espressif", DeviceKind::IoT},
    {0xDC, 0x4F, 0x22, "Espressif", DeviceKind::IoT},
    {0xEC, 0xFA, 0xBC, "Espressif", DeviceKind::IoT},
    {0xF4, 0xCF, 0xA2, "Espressif", DeviceKind::IoT},
    // Raspberry Pi
    {0xB8, 0x27, 0xEB, "Raspberry Pi", DeviceKind::IoT},
    {0xDC, 0xA6, 0x32, "Raspberry Pi", DeviceKind::IoT},
    {0xE4, 0x5F, 0x01, "Raspberry Pi", DeviceKind::IoT},
    {0x28, 0xCD, 0xC1, "Raspberry Pi", DeviceKind::IoT},
    // Routers / Networking
    {0x00, 0x1D, 0x0F, "TP-Link", DeviceKind::Router},
    {0x14, 0xCC, 0x20, "TP-Link", DeviceKind::Router},
    {0x50, 0xC7, 0xBF, "TP-Link", DeviceKind::Router},
    {0x60, 0x32, 0xB1, "TP-Link", DeviceKind::Router},
    {0x98, 0xDA, 0xC4, "TP-Link", DeviceKind::Router},
    {0xB0, 0xBE, 0x76, "TP-Link", DeviceKind::Router},
    {0xC0, 0x25, 0xE9, "TP-Link", DeviceKind::Router},
    {0xE8, 0x94, 0xF6, "TP-Link", DeviceKind::Router},
    {0x50, 0xFF, 0x20, "Keenetic", DeviceKind::Router},
    {0x52, 0xFF, 0x20, "Keenetic", DeviceKind::Router},
    {0x4C, 0x5E, 0x0C, "MikroTik", DeviceKind::Router},
    {0x64, 0xD1, 0x54, "MikroTik", DeviceKind::Router},
    {0xB8, 0x69, 0xF4, "MikroTik", DeviceKind::Router},
    {0xCC, 0x2D, 0xE0, "MikroTik", DeviceKind::Router},
    {0xD4, 0xCA, 0x6D, "MikroTik", DeviceKind::Router},
    {0x04, 0x18, 0xD6, "Ubiquiti", DeviceKind::Router},
    {0x18, 0xE8, 0x29, "Ubiquiti", DeviceKind::Router},
    {0x74, 0xAC, 0xB9, "Ubiquiti", DeviceKind::Router},
    {0xFC, 0xEC, 0xDA, "Ubiquiti", DeviceKind::Router},
    {0x04, 0x92, 0x26, "ASUS", DeviceKind::Router},
    {0x1C, 0x87, 0x2C, "ASUS", DeviceKind::Router},
    {0x2C, 0xFD, 0xA1, "ASUS", DeviceKind::Router},
    {0xAC, 0x9E, 0x17, "ASUS", DeviceKind::Router},
    {0x00, 0x1B, 0x11, "D-Link", DeviceKind::Router},
    {0x1C, 0x7E, 0xE5, "D-Link", DeviceKind::Router},
    {0x28, 0x10, 0x7B, "D-Link", DeviceKind::Router},
    {0x10, 0x0C, 0x6B, "Netgear", DeviceKind::Router},
    {0x28, 0xC6, 0x8E, "Netgear", DeviceKind::Router},
    {0xC0, 0x3F, 0x0E, "Netgear", DeviceKind::Router},
    {0xC8, 0x3A, 0x35, "Tenda", DeviceKind::Router},
    {0xCC, 0x2D, 0x21, "Tenda", DeviceKind::Router},
    // Xiaomi / Huawei / Honor / OnePlus
    {0x00, 0x9E, 0xC8, "Xiaomi", DeviceKind::Unknown},
    {0x14, 0xF6, 0x5A, "Xiaomi", DeviceKind::Unknown},
    {0x28, 0x6C, 0x07, "Xiaomi", DeviceKind::Unknown},
    {0x34, 0xCE, 0x00, "Xiaomi", DeviceKind::IoT},
    {0x50, 0x64, 0x2B, "Xiaomi", DeviceKind::Router},
    {0x64, 0x09, 0x80, "Xiaomi", DeviceKind::Unknown},
    {0x78, 0x11, 0xDC, "Xiaomi", DeviceKind::IoT},
    {0x7C, 0x49, 0xEB, "Xiaomi", DeviceKind::IoT},
    {0xF0, 0xB4, 0x29, "Xiaomi", DeviceKind::Unknown},
    {0x00, 0xE0, 0xFC, "Huawei", DeviceKind::Router},
    {0x24, 0xDF, 0x6A, "Huawei", DeviceKind::Unknown},
    {0x48, 0x46, 0xFB, "Huawei", DeviceKind::Unknown},
    {0x88, 0x28, 0xB3, "Huawei", DeviceKind::Unknown},
    {0xC4, 0xFF, 0x1F, "Huawei", DeviceKind::Unknown},
    {0xA4, 0x50, 0x46, "OnePlus", DeviceKind::Phone},
    {0xC0, 0xEE, 0xFB, "OnePlus", DeviceKind::Phone},
    // PC / NIC chipsets
    {0x00, 0x1B, 0x21, "Intel", DeviceKind::Laptop},
    {0x14, 0x4F, 0x8A, "Intel", DeviceKind::Laptop},
    {0x3C, 0xF0, 0x11, "Intel", DeviceKind::Laptop},
    {0x48, 0x51, 0xB7, "Intel", DeviceKind::Laptop},
    {0x80, 0x86, 0xF2, "Intel", DeviceKind::Laptop},
    {0xAC, 0xED, 0x5C, "Intel", DeviceKind::Laptop},
    {0xD8, 0xFC, 0x93, "Intel", DeviceKind::Laptop},
    {0x00, 0xE0, 0x4C, "Realtek", DeviceKind::Laptop},
    {0x00, 0x14, 0x22, "Dell", DeviceKind::Laptop},
    {0xF8, 0xBC, 0x12, "Dell", DeviceKind::Laptop},
    {0x00, 0x21, 0xCC, "Lenovo", DeviceKind::Laptop},
    {0x70, 0x72, 0x0D, "Lenovo", DeviceKind::Laptop},
    {0x28, 0x18, 0x78, "Microsoft", DeviceKind::Unknown},
    {0x7C, 0xED, 0x8D, "Microsoft", DeviceKind::Console},
    // Printers
    {0x00, 0x1E, 0x0B, "HP", DeviceKind::Printer},
    {0x3C, 0xD9, 0x2B, "HP", DeviceKind::Printer},
    {0x94, 0x57, 0xA5, "HP", DeviceKind::Printer},
    {0x00, 0x1E, 0x8F, "Canon", DeviceKind::Printer},
    {0x18, 0x0C, 0xAC, "Canon", DeviceKind::Printer},
    {0x00, 0x26, 0xAB, "Epson", DeviceKind::Printer},
    {0x64, 0xEB, 0x8C, "Epson", DeviceKind::Printer},
    {0x00, 0x1B, 0xA9, "Brother", DeviceKind::Printer},
    {0x30, 0x05, 0x5C, "Brother", DeviceKind::Printer},
    // Cameras
    {0x28, 0x57, 0xBE, "Hikvision", DeviceKind::Camera},
    {0x44, 0x19, 0xB6, "Hikvision", DeviceKind::Camera},
    {0xBC, 0xAD, 0x28, "Hikvision", DeviceKind::Camera},
    {0x14, 0xA7, 0x8B, "Dahua", DeviceKind::Camera},
    {0x3C, 0xEF, 0x8C, "Dahua", DeviceKind::Camera},
    {0xEC, 0x71, 0xDB, "Reolink", DeviceKind::Camera},
    // TVs / Audio / Consoles / NAS / Smart Home
    {0x00, 0x1F, 0xE2, "LG", DeviceKind::Tv},
    {0x10, 0xF9, 0x6F, "LG", DeviceKind::Tv},
    {0x78, 0x5D, 0xC8, "LG", DeviceKind::Tv},
    {0x00, 0x1A, 0x80, "Sony", DeviceKind::Unknown},
    {0x2C, 0xCC, 0x44, "Sony", DeviceKind::Console},
    {0x78, 0xC8, 0x81, "Sony", DeviceKind::Console},
    {0x00, 0x1F, 0x32, "Nintendo", DeviceKind::Console},
    {0x98, 0x41, 0x5C, "Nintendo", DeviceKind::Console},
    {0x00, 0x11, 0x32, "Synology", DeviceKind::Nas},
    {0x90, 0x09, 0xD0, "Synology", DeviceKind::Nas},
    {0x00, 0x08, 0x9B, "QNAP", DeviceKind::Nas},
    {0x24, 0x5E, 0xBE, "QNAP", DeviceKind::Nas},
    {0x00, 0x0E, 0x58, "Sonos", DeviceKind::Audio},
    {0x5C, 0xAA, 0xFD, "Sonos", DeviceKind::Audio},
    {0xB8, 0xE9, 0x37, "Sonos", DeviceKind::Audio},
    {0x00, 0x0C, 0x8A, "Bose", DeviceKind::Audio},
    {0x00, 0x17, 0x88, "Philips Hue", DeviceKind::IoT},
    {0xEC, 0xB5, 0xFA, "Philips Hue", DeviceKind::IoT},
    {0x10, 0xD5, 0x61, "Tuya", DeviceKind::IoT},
    {0xD8, 0x1F, 0x12, "Tuya", DeviceKind::IoT},
    {0x54, 0xEF, 0x44, "Aqara", DeviceKind::IoT},
    {0xE8, 0xDB, 0x84, "Shelly", DeviceKind::IoT},
    {0x0C, 0x47, 0xC9, "Amazon", DeviceKind::IoT},
    {0x44, 0x65, 0x0D, "Amazon", DeviceKind::IoT},
    {0x68, 0x37, 0xE9, "Amazon", DeviceKind::IoT},
    {0xB4, 0x7C, 0x9C, "Amazon", DeviceKind::IoT},
    {0xDC, 0x9F, 0xDB, "Valve", DeviceKind::Console},
    {0x00, 0x1A, 0x7D, "Texas Instr.", DeviceKind::IoT},
    {0xD0, 0x39, 0x72, "Texas Instr.", DeviceKind::IoT},
    {0xC0, 0x98, 0xE5, "Nordic Semi", DeviceKind::IoT},
    {0xE0, 0x4E, 0x7A, "AzureWave", DeviceKind::Unknown},
};

struct BleCompanyEntry {
    uint16_t id;
    const char* name;
    DeviceKind hint;
};

constexpr BleCompanyEntry kBleCompanies[] = {
    {0x0006, "Microsoft", DeviceKind::Laptop},
    {0x004C, "Apple", DeviceKind::Unknown},
    {0x0055, "Plantronics", DeviceKind::Audio},
    {0x0057, "JBL/Harman", DeviceKind::Audio},
    {0x0059, "Nordic Semi", DeviceKind::IoT},
    {0x006B, "Polar", DeviceKind::Watch},
    {0x0075, "Samsung", DeviceKind::Unknown},
    {0x0087, "Garmin", DeviceKind::Watch},
    {0x009E, "Bose", DeviceKind::Audio},
    {0x00D1, "Fitbit", DeviceKind::Watch},
    {0x00E0, "Google", DeviceKind::Unknown},
    {0x012D, "Sony", DeviceKind::Audio},
    {0x0131, "Cypress", DeviceKind::IoT},
    {0x0143, "Sennheiser", DeviceKind::Audio},
    {0x0157, "Amazfit/Zepp", DeviceKind::Watch},
    {0x0171, "Amazon", DeviceKind::IoT},
    {0x01AB, "Meta", DeviceKind::Unknown},
    {0x01DA, "Logitech", DeviceKind::Unknown},
    {0x027D, "Huawei", DeviceKind::Unknown},
    {0x02E5, "Espressif", DeviceKind::IoT},
    {0x0307, "Tile", DeviceKind::Tracker},
    {0x038F, "Xiaomi", DeviceKind::Unknown},
    {0x0397, "LEGO", DeviceKind::IoT},
    {0x0494, "Sonova/Senn.", DeviceKind::Audio},
    {0x0553, "Nintendo", DeviceKind::Console},
    {0x05A7, "Sonos", DeviceKind::Audio},
    {0x0642, "Anker", DeviceKind::Audio},
    {0x079A, "Oppo/OnePlus", DeviceKind::Unknown},
    {0x07D0, "Tuya", DeviceKind::IoT},
    {0x0822, "Nothing", DeviceKind::Audio},
    {0x0913, "Govee", DeviceKind::IoT},
    {0x0969, "SwitchBot", DeviceKind::IoT},
    {0x0A12, "Honor", DeviceKind::Unknown},
    {0x0CB7, "Valve", DeviceKind::Console},
};

struct NameRule {
    const char* token;
    DeviceKind kind;
    const char* vendor;
    const char* model;
    uint8_t weight;
};

// Ordered from most specific to most general.
constexpr NameRule kNameRules[] = {
    // Trackers
    {"airtag",       DeviceKind::Tracker, "Apple",    "AirTag",           82},
    {"smarttag",     DeviceKind::Tracker, "Samsung",  "SmartTag",         82},
    {"chipolo",      DeviceKind::Tracker, "Chipolo",  "Tracker",          78},
    {"tile ",        DeviceKind::Tracker, "Tile",     "Tile Tracker",     74},
    // Audio / Earbuds / Speakers
    {"airpods max",  DeviceKind::Audio,   "Apple",    "AirPods Max",      86},
    {"airpods pro",  DeviceKind::Audio,   "Apple",    "AirPods Pro",      86},
    {"airpods",      DeviceKind::Audio,   "Apple",    "AirPods",          84},
    {"powerbeats",   DeviceKind::Audio,   "Beats",    "Powerbeats",       82},
    {"beats",        DeviceKind::Audio,   "Beats",    "Beats Audio",      72},
    {"galaxy buds",  DeviceKind::Audio,   "Samsung",  "Galaxy Buds",      84},
    {"buds",         DeviceKind::Audio,   nullptr,    "Earbuds",          64},
    {"wh-1000",      DeviceKind::Audio,   "Sony",     "Sony WH-1000",     84},
    {"wf-1000",      DeviceKind::Audio,   "Sony",     "Sony WF-1000",     84},
    {"soundcore",    DeviceKind::Audio,   "Anker",    "Soundcore",        78},
    {"jbl",          DeviceKind::Audio,   "JBL",      "JBL Speaker/HP",   72},
    {"bose",         DeviceKind::Audio,   "Bose",     "Bose Audio",       76},
    {"sonos",        DeviceKind::Audio,   "Sonos",    "Sonos Speaker",    78},
    {"homepod",      DeviceKind::Audio,   "Apple",    "HomePod",          82},
    {"marshall",     DeviceKind::Audio,   "Marshall", "Marshall Audio",   76},
    {"sennheiser",   DeviceKind::Audio,   "Sennheiser","Headphones",      76},
    {"headset",      DeviceKind::Audio,   nullptr,    "Headset",          58},
    {"speaker",      DeviceKind::Audio,   nullptr,    "Speaker",          54},
    {"earbuds",      DeviceKind::Audio,   nullptr,    "Earbuds",          62},
    {"yandex",       DeviceKind::Audio,   "Yandex",   "Yandex Station",   68},
    {"station",      DeviceKind::Audio,   nullptr,    "Smart Speaker",    38},
    // Phones / Hotspots
    {"iphone",       DeviceKind::Phone,   "Apple",    "iPhone",           80},
    {"pixel",        DeviceKind::Phone,   "Google",   "Google Pixel",     72},
    {"galaxy s",     DeviceKind::Phone,   "Samsung",  "Galaxy Phone",     76},
    {"galaxy a",     DeviceKind::Phone,   "Samsung",  "Galaxy Phone",     74},
    {"galaxy z",     DeviceKind::Phone,   "Samsung",  "Galaxy Fold/Flip", 78},
    {"redmi",        DeviceKind::Phone,   "Xiaomi",   "Redmi Phone",      74},
    {"poco",         DeviceKind::Phone,   "Xiaomi",   "POCO Phone",       74},
    {"oneplus",      DeviceKind::Phone,   "OnePlus",  "OnePlus Phone",    74},
    {"android",      DeviceKind::Phone,   nullptr,    "Android Device",   52},
    {"honor",        DeviceKind::Phone,   "Honor",    "Honor Phone",      62},
    {"huawei",       DeviceKind::Phone,   "Huawei",   "Huawei Device",    58},
    {"xiaomi",       DeviceKind::Phone,   "Xiaomi",   "Xiaomi Device",    54},
    // Tablets
    {"ipad",         DeviceKind::Tablet,  "Apple",    "iPad",             80},
    {"galaxy tab",   DeviceKind::Tablet,  "Samsung",  "Galaxy Tab",       78},
    // Watches / Wearables
    {"apple watch",  DeviceKind::Watch,   "Apple",    "Apple Watch",      84},
    {"galaxy watch", DeviceKind::Watch,   "Samsung",  "Galaxy Watch",     82},
    {"mi band",      DeviceKind::Watch,   "Xiaomi",   "Mi Band",          80},
    {"smart band",   DeviceKind::Watch,   nullptr,    "Fitness Band",     72},
    {"amazfit",      DeviceKind::Watch,   "Amazfit",  "Amazfit Watch",    78},
    {"garmin",       DeviceKind::Watch,   "Garmin",   "Garmin Watch",     76},
    {"fitbit",       DeviceKind::Watch,   "Fitbit",   "Fitbit",           76},
    {"watch",        DeviceKind::Watch,   nullptr,    "Smart Watch",      58},
    // Computers / Laptops
    {"macbook",      DeviceKind::Laptop,  "Apple",    "MacBook",          82},
    {"imac",         DeviceKind::Laptop,  "Apple",    "iMac",             80},
    {"macmini",      DeviceKind::Laptop,  "Apple",    "Mac mini",         80},
    {"desktop-",     DeviceKind::Laptop,  "Microsoft","Windows PC",       72},
    {"laptop-",      DeviceKind::Laptop,  "Microsoft","Windows Laptop",   74},
    {"win-",         DeviceKind::Laptop,  "Microsoft","Windows Host",     66},
    {"thinkpad",     DeviceKind::Laptop,  "Lenovo",   "ThinkPad",         78},
    {"surface",      DeviceKind::Laptop,  "Microsoft","Surface",          70},
    {"zenbook",      DeviceKind::Laptop,  "ASUS",     "ZenBook",          74},
    {"raspberrypi",  DeviceKind::IoT,     "Raspberry Pi","Raspberry Pi",  78},
    // TVs / Media
    {"apple tv",     DeviceKind::Tv,      "Apple",    "Apple TV",         82},
    {"appletv",      DeviceKind::Tv,      "Apple",    "Apple TV",         82},
    {"chromecast",   DeviceKind::Tv,      "Google",   "Chromecast",       82},
    {"bravia",       DeviceKind::Tv,      "Sony",     "Sony Bravia TV",   80},
    {"webos",        DeviceKind::Tv,      "LG",       "LG webOS TV",      80},
    {"tizen",        DeviceKind::Tv,      "Samsung",  "Samsung TV",       76},
    {"smart tv",     DeviceKind::Tv,      nullptr,    "Smart TV",         72},
    {"samsung tv",   DeviceKind::Tv,      "Samsung",  "Samsung TV",       80},
    {"roku",         DeviceKind::Tv,      "Roku",     "Roku TV/Box",      78},
    {"shield",       DeviceKind::Tv,      "NVIDIA",   "Shield TV",        74},
    {"firetv",       DeviceKind::Tv,      "Amazon",   "Fire TV",          78},
    {"mi box",       DeviceKind::Tv,      "Xiaomi",   "Mi Box TV",        78},
    // Consoles
    {"ps5",          DeviceKind::Console, "Sony",     "PlayStation 5",    80},
    {"ps4",          DeviceKind::Console, "Sony",     "PlayStation 4",    80},
    {"playstation",  DeviceKind::Console, "Sony",     "PlayStation",      78},
    {"xbox",         DeviceKind::Console, "Microsoft","Xbox Console",     78},
    {"steamdeck",    DeviceKind::Console, "Valve",    "Steam Deck",       80},
    {"nintendo",     DeviceKind::Console, "Nintendo", "Switch/Console",   78},
    // Printers
    {"laserjet",     DeviceKind::Printer, "HP",       "HP LaserJet",      82},
    {"deskjet",      DeviceKind::Printer, "HP",       "HP DeskJet",       82},
    {"officejet",    DeviceKind::Printer, "HP",       "HP OfficeJet",     82},
    {"epson",        DeviceKind::Printer, "Epson",    "Epson Printer",    72},
    {"canon",        DeviceKind::Printer, "Canon",    "Canon Printer",    70},
    {"brother",      DeviceKind::Printer, "Brother",  "Brother Printer",  70},
    {"printer",      DeviceKind::Printer, nullptr,    "Printer",          62},
    // Cameras
    {"hikvision",    DeviceKind::Camera,  "Hikvision","IP Camera",        80},
    {"dahua",        DeviceKind::Camera,  "Dahua",    "IP Camera",        80},
    {"reolink",      DeviceKind::Camera,  "Reolink",  "IP Camera",        80},
    {"ezviz",        DeviceKind::Camera,  "EZVIZ",    "WiFi Camera",      78},
    {"tapo",         DeviceKind::Camera,  "TP-Link",  "Tapo Camera/Plug", 66},
    {"dashcam",      DeviceKind::Camera,  nullptr,    "Dash Camera",      76},
    {"70mai",        DeviceKind::Camera,  "70mai",    "Dash Camera",      78},
    {"ipc-",         DeviceKind::Camera,  nullptr,    "IP Camera",        64},
    {"cam_",         DeviceKind::Camera,  nullptr,    "WiFi Camera",      58},
    // NAS
    {"synology",     DeviceKind::Nas,     "Synology", "Synology NAS",     84},
    {"diskstation",  DeviceKind::Nas,     "Synology", "DiskStation NAS",  84},
    {"qnap",         DeviceKind::Nas,     "QNAP",     "QNAP NAS",         84},
    {"truenas",      DeviceKind::Nas,     "TrueNAS",  "TrueNAS Server",   84},
    // Routers / APs
    {"keenetic",     DeviceKind::Router,  "Keenetic", "Keenetic Router",  78},
    {"tp-link",      DeviceKind::Router,  "TP-Link",  "TP-Link Router",   74},
    {"archer",       DeviceKind::Router,  "TP-Link",  "TP-Link Archer",   76},
    {"deco",         DeviceKind::Router,  "TP-Link",  "TP-Link Deco",     72},
    {"mikrotik",     DeviceKind::Router,  "MikroTik", "MikroTik Router",  80},
    {"unifi",        DeviceKind::Router,  "Ubiquiti", "UniFi AP",         78},
    {"openwrt",      DeviceKind::Router,  "OpenWrt",  "OpenWrt Router",   78},
    {"fritz!box",    DeviceKind::Router,  "AVM",      "FRITZ!Box",        80},
    {"netgear",      DeviceKind::Router,  "Netgear",  "Netgear Router",   74},
    {"d-link",       DeviceKind::Router,  "D-Link",   "D-Link Router",    72},
    {"tenda",        DeviceKind::Router,  "Tenda",    "Tenda Router",     70},
    {"asus_",        DeviceKind::Router,  "ASUS",     "ASUS Router",      72},
    {"rt-ax",        DeviceKind::Router,  "ASUS",     "ASUS WiFi 6",      78},
    {"rt-ac",        DeviceKind::Router,  "ASUS",     "ASUS Router",      76},
    // IoT / MCU / Smart Home
    {"esp_",         DeviceKind::IoT,     "Espressif","ESP Device",       74},
    {"esp32",        DeviceKind::IoT,     "Espressif","ESP32",            76},
    {"krax",        DeviceKind::IoT,     "KraxFW",  "Cardputer",        80},
    {"wled",         DeviceKind::IoT,     "WLED",     "WLED Strip",       78},
    {"tasmota",      DeviceKind::IoT,     "Tasmota",  "Tasmota IoT",      78},
    {"shelly",       DeviceKind::IoT,     "Shelly",   "Shelly Relay",     78},
    {"tuya",         DeviceKind::IoT,     "Tuya",     "Tuya Smart IoT",   72},
    {"yeelight",     DeviceKind::IoT,     "Xiaomi",   "Yeelight Bulb",    78},
    {"aqara",        DeviceKind::IoT,     "Aqara",    "Aqara Smart Home", 76},
    {"govee",        DeviceKind::IoT,     "Govee",    "Govee LED",        76},
    {"switchbot",    DeviceKind::IoT,     "SwitchBot","SwitchBot",        78},
    {"miio",         DeviceKind::IoT,     "Xiaomi",   "Xiaomi IoT",       74},
    {"sonoff",       DeviceKind::IoT,     "Sonoff",   "Sonoff Relay",     78},
    {"hue",          DeviceKind::IoT,     "Philips",  "Hue Light",        64},
};

char asciiLower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool containsIgnoreCase(const char* haystack, const char* needle) {
    if (!haystack || !haystack[0] || !needle || !needle[0]) return false;
    for (const char* h = haystack; *h; ++h) {
        const char* a = h;
        const char* b = needle;
        while (*a && *b && asciiLower(*a) == asciiLower(*b)) {
            ++a;
            ++b;
        }
        if (*b == '\0') return true;
    }
    return false;
}

void setStr(char* dst, size_t maxLen, const char* src) {
    if (!dst || maxLen == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, maxLen, "%s", src);
}

struct ScoreState {
    uint8_t bestScore = 0;
    DeviceKind kind = DeviceKind::Unknown;
    const char* vendor = nullptr;
    char model[24]{};
    char reason[24]{};
    uint8_t signalsMatched = 0;

    void consider(DeviceKind k, uint8_t score, const char* v, const char* m, const char* r) {
        if (v && !vendor) vendor = v;
        if (k != DeviceKind::Unknown) ++signalsMatched;
        if (k != DeviceKind::Unknown && (score > bestScore || kind == DeviceKind::Unknown)) {
            bestScore = score;
            kind = k;
            if (v) vendor = v;
            if (m && m[0]) setStr(model, sizeof(model), m);
            if (r && r[0]) setStr(reason, sizeof(reason), r);
        } else if (score > 0 && bestScore == 0) {
            bestScore = score;
            if (v) vendor = v;
            if (m && m[0] && !model[0]) setStr(model, sizeof(model), m);
            if (r && r[0] && !reason[0]) setStr(reason, sizeof(reason), r);
        }
    }
};

const char* appleAirPodsModel(uint16_t modelId) {
    switch (modelId) {
        case 0x0220: return "AirPods 1";
        case 0x0F20: return "AirPods 2";
        case 0x1320: return "AirPods 3";
        case 0x0E20: return "AirPods Pro";
        case 0x1420: return "AirPods Pro 2";
        case 0x2420: return "AirPods Pro 2 C";
        case 0x0A20: return "AirPods Max";
        case 0x0320: return "Powerbeats 3";
        case 0x0B20: return "Powerbeats Pro";
        case 0x0620: return "Beats Solo 3";
        case 0x0920: return "Beats Studio 3";
        case 0x1120: return "Beats Studio Buds";
        case 0x1220: return "Beats Fit Pro";
        default:     return "AirPods / Beats";
    }
}

void parseAppleContinuity(const uint8_t* data, uint8_t len, ScoreState& st) {
    if (!data || len < 1) return;
    const uint8_t type = data[0];
    switch (type) {
        case 0x02:
            st.consider(DeviceKind::IoT, 72, "Apple", "iBeacon", "Apple iBeacon");
            break;
        case 0x05:
            st.consider(DeviceKind::Phone, 78, "Apple", "iPhone/Mac AirDrop", "Apple 0x05");
            break;
        case 0x07: {
            const char* model = "AirPods / Beats";
            if (len >= 5) {
                const uint16_t mid = static_cast<uint16_t>((static_cast<uint16_t>(data[3]) << 8) | data[4]);
                model = appleAirPodsModel(mid);
            }
            st.consider(DeviceKind::Audio, 92, "Apple", model, "Apple 0x07");
            break;
        }
        case 0x09:
            st.consider(DeviceKind::Tv, 84, "Apple", "Apple TV / HomePod", "Apple 0x09");
            break;
        case 0x0C:
            st.consider(DeviceKind::Phone, 76, "Apple", "iPhone/Mac Handoff", "Apple 0x0C");
            break;
        case 0x0F:
            st.consider(DeviceKind::Phone, 74, "Apple", "iOS Nearby Action", "Apple 0x0F");
            break;
        case 0x10:
            st.consider(DeviceKind::Phone, 72, "Apple", "iPhone / Apple", "Apple 0x10");
            break;
        case 0x12:
            st.consider(DeviceKind::Tracker, 90, "Apple", "AirTag / Find My", "Apple 0x12");
            break;
        default:
            st.consider(DeviceKind::Unknown, 40, "Apple", "Apple BLE", "Apple Mfg");
            break;
    }
}

void parseMicrosoftMfg(const uint8_t* data, uint8_t len, ScoreState& st) {
    if (!data || len < 1) return;
    if (data[0] == 0x03) {
        st.consider(DeviceKind::Laptop, 74, "Microsoft", "Swift Pair PC", "MS Swift Pair");
    } else if (data[0] == 0x01 && len >= 2) {
        const uint8_t devType = data[1] & 0x3Fu;
        if (devType == 1)      st.consider(DeviceKind::Console, 84, "Microsoft", "Xbox One/Series", "MS CDP Xbox");
        else if (devType == 6) st.consider(DeviceKind::Phone, 76, "Microsoft", "Win Mobile", "MS CDP");
        else if (devType == 8) st.consider(DeviceKind::Laptop, 82, "Microsoft", "Windows Laptop", "MS CDP");
        else if (devType == 9) st.consider(DeviceKind::Laptop, 82, "Microsoft", "Windows Desktop", "MS CDP");
        else if (devType == 12) st.consider(DeviceKind::Tablet, 80, "Microsoft", "Windows Tablet", "MS CDP");
        else                   st.consider(DeviceKind::Laptop, 68, "Microsoft", "Windows Device", "MS CDP");
    }
}

bool hasUuid(const DeviceSignals& sig, uint16_t target) {
    if (!sig.svcUuids16) return false;
    for (uint8_t i = 0; i < sig.svcUuidCount; ++i) {
        if (sig.svcUuids16[i] == target) return true;
    }
    return false;
}

void appendToken(char* out, size_t maxLen, bool& first, const char* tok) {
    const size_t cur = strlen(out);
    if (cur >= maxLen - 1) return;
    snprintf(out + cur, maxLen - cur, "%s%s", first ? "" : " ", tok);
    first = false;
}

} // namespace

const char* kindBadge(DeviceKind kind) {
    switch (kind) {
        case DeviceKind::Phone:   return "PHONE";
        case DeviceKind::Laptop:  return "PC";
        case DeviceKind::Tablet:  return "TAB";
        case DeviceKind::Audio:   return "AUDIO";
        case DeviceKind::Watch:   return "WATCH";
        case DeviceKind::Tracker: return "TAG";
        case DeviceKind::Tv:      return "TV";
        case DeviceKind::Printer: return "PRINT";
        case DeviceKind::Camera:  return "CAM";
        case DeviceKind::Router:  return "AP";
        case DeviceKind::IoT:     return "IOT";
        case DeviceKind::Console: return "GAME";
        case DeviceKind::Nas:     return "NAS";
        default:                  return "DEV";
    }
}

const char* kindLabel(DeviceKind kind) {
    switch (kind) {
        case DeviceKind::Phone:   return "Phone";
        case DeviceKind::Laptop:  return "Computer";
        case DeviceKind::Tablet:  return "Tablet";
        case DeviceKind::Audio:   return "Audio";
        case DeviceKind::Watch:   return "Wearable";
        case DeviceKind::Tracker: return "Tracker";
        case DeviceKind::Tv:      return "TV / Media";
        case DeviceKind::Printer: return "Printer";
        case DeviceKind::Camera:  return "Camera";
        case DeviceKind::Router:  return "Router / AP";
        case DeviceKind::IoT:     return "Smart / IoT";
        case DeviceKind::Console: return "Console";
        case DeviceKind::Nas:     return "NAS";
        default:                  return "Unknown";
    }
}

bool isLocallyAdministeredMac(const uint8_t mac[6]) {
    return (mac[0] & 0x02u) != 0;
}

const char* lookupOuiVendor(const uint8_t mac[6]) {
    for (const auto& e : kOuiTable) {
        if (e.b0 == mac[0] && e.b1 == mac[1] && e.b2 == mac[2]) {
            return e.vendor;
        }
    }
    return nullptr;
}

const char* lookupBleCompany(uint16_t companyId) {
    for (const auto& e : kBleCompanies) {
        if (e.id == companyId) return e.name;
    }
    return nullptr;
}

const char* appleContinuityTypeLabel(uint8_t type) {
    switch (type) {
        case 0x02: return "iBeacon";
        case 0x05: return "AirDrop";
        case 0x07: return "Proximity";
        case 0x09: return "AirPlay";
        case 0x0C: return "Handoff";
        case 0x0F: return "Action";
        case 0x10: return "Nearby";
        case 0x12: return "Find My";
        default:   return "Other";
    }
}

void formatPortMask(uint16_t mask, char* out, size_t maxLen) {
    if (!out || maxLen == 0) return;
    out[0] = '\0';
    bool first = true;
    if (mask & LanPort::Ssh)      appendToken(out, maxLen, first, "22");
    if (mask & LanPort::Http)     appendToken(out, maxLen, first, "80");
    if (mask & LanPort::Https)    appendToken(out, maxLen, first, "443");
    if (mask & LanPort::Smb)      appendToken(out, maxLen, first, "445");
    if (mask & LanPort::Afp)      appendToken(out, maxLen, first, "548");
    if (mask & LanPort::Rtsp)     appendToken(out, maxLen, first, "554");
    if (mask & LanPort::Ipp)      appendToken(out, maxLen, first, "631");
    if (mask & LanPort::Rdp)      appendToken(out, maxLen, first, "3389");
    if (mask & LanPort::DsmUpnp)  appendToken(out, maxLen, first, "5000");
    if (mask & LanPort::Cast8008) appendToken(out, maxLen, first, "8008");
    if (mask & LanPort::Cast8009) appendToken(out, maxLen, first, "8009");
    if (mask & LanPort::HttpAlt)  appendToken(out, maxLen, first, "8080");
    if (mask & LanPort::RawPrint) appendToken(out, maxLen, first, "9100");
    if (mask & LanPort::AppleMob) appendToken(out, maxLen, first, "62078");
    if (first) snprintf(out, maxLen, "None");
}

void formatMdnsMask(uint16_t mask, char* out, size_t maxLen) {
    if (!out || maxLen == 0) return;
    out[0] = '\0';
    bool first = true;
    if (mask & MdnsSvc::AirPlay)    appendToken(out, maxLen, first, "AirPlay");
    if (mask & MdnsSvc::GoogleCast) appendToken(out, maxLen, first, "Cast");
    if (mask & MdnsSvc::Ipp)        appendToken(out, maxLen, first, "IPP");
    if (mask & MdnsSvc::Smb)        appendToken(out, maxLen, first, "SMB");
    if (mask & MdnsSvc::Ssh)        appendToken(out, maxLen, first, "SSH");
    if (mask & MdnsSvc::HomeKit)    appendToken(out, maxLen, first, "HomeKit");
    if (mask & MdnsSvc::Spotify)    appendToken(out, maxLen, first, "Spotify");
    if (mask & MdnsSvc::AppleComp)  appendToken(out, maxLen, first, "Apple");
    if (mask & MdnsSvc::Workstn)    appendToken(out, maxLen, first, "PC");
    if (mask & MdnsSvc::Http)       appendToken(out, maxLen, first, "HTTP");
    if (first) snprintf(out, maxLen, "None");
}

DeviceIdentity classify(const DeviceSignals& sig) {
    ScoreState st{};
    const bool macRandom = sig.randomMac || (sig.macValid && isLocallyAdministeredMac(sig.mac));

    // 1. Trustworthy OUI lookup (skip randomized/locally administered MACs)
    if (sig.macValid && !macRandom) {
        for (const auto& e : kOuiTable) {
            if (e.b0 == sig.mac[0] && e.b1 == sig.mac[1] && e.b2 == sig.mac[2]) {
                st.consider(e.hint, e.hint == DeviceKind::Unknown ? 30 : 58, e.vendor, e.vendor, "MAC OUI");
                break;
            }
        }
    }

    // 2. BLE Manufacturer Specific Data & Company ID
    if (sig.hasMfg) {
        if (sig.mfgId == 0x004C) {
            parseAppleContinuity(sig.mfgData, sig.mfgLen, st);
        } else if (sig.mfgId == 0x0006) {
            parseMicrosoftMfg(sig.mfgData, sig.mfgLen, st);
        } else {
            for (const auto& c : kBleCompanies) {
                if (c.id == sig.mfgId) {
                    st.consider(c.hint, c.hint == DeviceKind::Unknown ? 36 : 62, c.name, c.name, "BLE Mfg");
                    break;
                }
            }
        }
    }

    // 3. BLE 16-bit Service UUIDs
    if (hasUuid(sig, 0xFD44)) st.consider(DeviceKind::Tracker, 90, st.vendor ? st.vendor : "Apple", "Find My Tag", "UUID 0xFD44");
    if (hasUuid(sig, 0xFD5A)) st.consider(DeviceKind::Tracker, 90, "Samsung", "SmartTag", "UUID 0xFD5A");
    if (hasUuid(sig, 0xFEED) || hasUuid(sig, 0xFEEC)) st.consider(DeviceKind::Tracker, 86, "Tile", "Tile Tracker", "UUID Tile");
    if (hasUuid(sig, 0xFE2C)) st.consider(DeviceKind::Audio, 76, "Google", "Fast Pair Audio", "UUID 0xFE2C");
    if (hasUuid(sig, 0x110B) || hasUuid(sig, 0x110E) || hasUuid(sig, 0x111E) || hasUuid(sig, 0x184E) || hasUuid(sig, 0x1853)) {
        st.consider(DeviceKind::Audio, 78, st.vendor, "BT Audio", "Audio UUID");
    }
    if (hasUuid(sig, 0xFEBE)) st.consider(DeviceKind::Audio, 78, "Bose", "Bose Audio", "UUID Bose");
    if (hasUuid(sig, 0xFE07)) st.consider(DeviceKind::Audio, 76, "Sonos", "Sonos Speaker", "UUID Sonos");
    if (hasUuid(sig, 0x180D)) st.consider(DeviceKind::Watch, 74, st.vendor, "HR / Fitness", "UUID 0x180D");
    if (hasUuid(sig, 0x1812)) st.consider(DeviceKind::IoT, 66, st.vendor, "BLE HID Input", "UUID 0x1812");
    if (hasUuid(sig, 0xFFF6)) st.consider(DeviceKind::IoT, 76, st.vendor, "Matter Device", "UUID Matter");
    if (hasUuid(sig, 0xFE95)) st.consider(DeviceKind::IoT, 56, "Xiaomi", "Mi Home BLE", "UUID 0xFE95");
    if (hasUuid(sig, 0xFEAA)) st.consider(DeviceKind::IoT, 68, "Google", "Eddystone", "UUID 0xFEAA");

    // 4. BLE GAP Appearance
    const uint16_t appCat = static_cast<uint16_t>(sig.appearance & 0xFFC0u);
    if (sig.appearance != 0) {
        if (appCat == 0x0040)      st.consider(DeviceKind::Phone, 72, st.vendor, "BLE Phone", "GAP Appear");
        else if (appCat == 0x0080) st.consider(DeviceKind::Laptop, 72, st.vendor, "BLE Computer", "GAP Appear");
        else if (appCat == 0x00C0) st.consider(DeviceKind::Watch, 76, st.vendor, "BLE Watch", "GAP Appear");
        else if (appCat == 0x0140) st.consider(DeviceKind::Tv, 72, st.vendor, "BLE Display", "GAP Appear");
        else if (appCat == 0x03C0) st.consider(DeviceKind::IoT, 68, st.vendor, "HID Peripheral", "GAP Appear");
        else if (appCat == 0x0540) st.consider(DeviceKind::Tracker, 70, st.vendor, "BLE Tag", "GAP Appear");
        else if (appCat == 0x0840 || appCat == 0x0940 || appCat == 0x0880) {
            st.consider(DeviceKind::Audio, 76, st.vendor, "BLE Audio", "GAP Appear");
        }
    }

    // 5. Name / SSID / Hostname / SSDP extra text
    const char* texts[2] = {sig.name, sig.extraText};
    for (int tIdx = 0; tIdx < 2; ++tIdx) {
        const char* text = texts[tIdx];
        if (!text || !text[0]) continue;
        for (const auto& rule : kNameRules) {
            if (containsIgnoreCase(text, rule.token)) {
                st.consider(rule.kind, rule.weight, rule.vendor, rule.model,
                            tIdx == 0 ? "Name match" : "SSDP / Info");
                break;
            }
        }
    }

    // 6. Wi-Fi LAN TCP ports + mDNS fusion
    if (sig.portMask & LanPort::AppleMob) {
        st.consider(DeviceKind::Phone, 90, "Apple", "iPhone / iPad", "Port 62078");
    }
    if ((sig.portMask & (LanPort::RawPrint | LanPort::Ipp)) || (sig.mdnsMask & MdnsSvc::Ipp)) {
        const char* v = st.vendor;
        st.consider(DeviceKind::Printer, 88, v, v ? v : "Network Printer",
                    (sig.mdnsMask & MdnsSvc::Ipp) ? "mDNS IPP" : "Port 9100/631");
    }
    if (sig.portMask & LanPort::Rtsp) {
        st.consider(DeviceKind::Camera, 84, st.vendor, "RTSP Camera", "Port 554");
    }
    if ((sig.portMask & (LanPort::Cast8008 | LanPort::Cast8009)) || (sig.mdnsMask & MdnsSvc::GoogleCast)) {
        st.consider(DeviceKind::Tv, 86, st.vendor ? st.vendor : "Google", "Cast / Smart TV",
                    (sig.mdnsMask & MdnsSvc::GoogleCast) ? "mDNS Cast" : "Port 8008/8009");
    }
    if (sig.mdnsMask & MdnsSvc::AirPlay) {
        st.consider(DeviceKind::Tv, 82, st.vendor ? st.vendor : "Apple", "AirPlay Device", "mDNS AirPlay");
    }
    if (sig.mdnsMask & MdnsSvc::HomeKit) {
        st.consider(DeviceKind::IoT, 80, st.vendor, "HomeKit Accessory", "mDNS HAP");
    }
    if (sig.mdnsMask & MdnsSvc::Spotify) {
        st.consider(DeviceKind::Audio, 76, st.vendor, "Spotify Connect", "mDNS Spotify");
    }
    if (sig.portMask & LanPort::Rdp) {
        st.consider(DeviceKind::Laptop, 86, st.vendor ? st.vendor : "Microsoft", "Windows PC (RDP)", "Port 3389");
    }
    if (sig.portMask & LanPort::Afp) {
        st.consider(DeviceKind::Laptop, 82, "Apple", "Mac (AFP)", "Port 548");
    }
    if ((sig.portMask & LanPort::Smb) || (sig.mdnsMask & MdnsSvc::Smb)) {
        const bool isNas = st.kind == DeviceKind::Nas || (sig.portMask & LanPort::DsmUpnp);
        st.consider(isNas ? DeviceKind::Nas : DeviceKind::Laptop, isNas ? 84 : 68,
                    st.vendor, isNas ? "NAS (SMB)" : "PC / Share", "Port 445 SMB");
    }
    if (sig.isGateway) {
        st.consider(DeviceKind::Router, 85, st.vendor, st.vendor ? st.vendor : "WiFi Gateway", "Gateway IP");
    } else if (sig.isAp && st.kind == DeviceKind::Unknown) {
        st.consider(DeviceKind::Router, 50, st.vendor, sig.hidden ? "Hidden AP" : "WiFi AP",
                    macRandom ? "AP (RND MAC)" : "WiFi Beacon");
    }

    // 7. Combine independent evidence gently into final confidence.
    uint8_t conf = st.bestScore;
    if (st.signalsMatched >= 2 && conf < 95) {
        conf = static_cast<uint8_t>(conf + (st.signalsMatched - 1) * 5);
        if (conf > 98) conf = 98;
    }

    DeviceIdentity out{};
    out.kind = st.kind;
    out.confidence = conf;
    out.vendor = st.vendor;
    if (st.model[0]) {
        setStr(out.modelHint, sizeof(out.modelHint), st.model);
    } else if (st.vendor) {
        setStr(out.modelHint, sizeof(out.modelHint), st.vendor);
    } else if (macRandom) {
        setStr(out.modelHint, sizeof(out.modelHint), "Private MAC");
    } else {
        setStr(out.modelHint, sizeof(out.modelHint), kindLabel(st.kind));
    }

    if (st.reason[0]) {
        setStr(out.reason, sizeof(out.reason), st.reason);
    } else if (macRandom) {
        setStr(out.reason, sizeof(out.reason), "MAC LAA/RND");
    } else {
        setStr(out.reason, sizeof(out.reason), "No fingerprint");
    }
    return out;
}

} // namespace krax::classifier
