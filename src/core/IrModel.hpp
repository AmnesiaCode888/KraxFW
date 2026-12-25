#pragma once

#include <cstddef>
#include <cstdint>

namespace krax::ir {

enum class Protocol : uint8_t { Nec, Samsung, Sony, Rc5, Sony15, Coolix, Midea };
constexpr const char* name(Protocol p) {
    switch (p) {
        case Protocol::Nec: return "NEC";
        case Protocol::Samsung: return "Samsung32";
        case Protocol::Sony: return "SIRC12";
        case Protocol::Rc5: return "RC5";
        case Protocol::Sony15: return "SIRC15";
        case Protocol::Coolix: return "Coolix24";
        case Protocol::Midea: return "Midea48";
    }
    return "?";
}

struct Code {
    Protocol protocol;
    uint16_t address;  // NEC extended addresses are stored low byte first on the wire.
    uint8_t command;
    constexpr uint16_t maxAddress() const {
        return (protocol == Protocol::Nec || protocol == Protocol::Coolix || protocol == Protocol::Midea) ? 0xFFFF :
               (protocol == Protocol::Samsung || protocol == Protocol::Sony15) ? 0xFF : 0x1F;
    }
    constexpr uint8_t maxCommand() const {
        return (protocol == Protocol::Sony || protocol == Protocol::Sony15) ? 0x7F :
               protocol == Protocol::Rc5 ? 0x3F : 0xFF;
    }
    constexpr uint8_t carrierKhz() const {
        return (protocol == Protocol::Sony || protocol == Protocol::Sony15) ? 40 :
               protocol == Protocol::Rc5 ? 36 : 38;
    }
};

// One keypress fits in one RMT transaction, including all three Sony frames
// and 48-bit inverted-pair A/C frames (Coolix / Midea).
// emit(level, microseconds, level, microseconds) emits one pair of half pulses.
constexpr size_t kMaxItems = 50;
template<class Emit>
bool encode(Code code, bool toggle, Emit emit) {
    if (code.address > code.maxAddress() || code.command > code.maxCommand()) return false;
    if (code.protocol == Protocol::Rc5) {
        const uint16_t bits = 0x3000u | (toggle ? 0x800u : 0u) | (code.address << 6) | code.command;
        for (uint16_t mask = 0x2000; mask; mask >>= 1) {
            const bool one = (bits & mask) != 0;
            emit(!one, 889, one, 889);
        }
        return true;
    }
    if (code.protocol == Protocol::Sony || code.protocol == Protocol::Sony15) {
        const int totalBits = (code.protocol == Protocol::Sony15) ? 15 : 12;
        const uint32_t bits = (static_cast<uint32_t>(code.address) << 7) | code.command;
        for (int frame = 0; frame < 3; ++frame) {
            emit(true, 2400, false, 600);
            uint16_t elapsed = 3000;
            for (int i = 0; i < totalBits; ++i) {
                const uint16_t mark = (bits & (1u << i)) ? 1200 : 600;
                elapsed += mark + 600;
                const uint16_t gap = (i == totalBits - 1 && frame < 2) ? static_cast<uint16_t>(45000 - elapsed) : 0;
                emit(true, mark, false, 600 + gap);
            }
        }
        return true;
    }
    if (code.protocol == Protocol::Coolix || code.protocol == Protocol::Midea) {
        // 3 payload bytes sent MSB-first with each byte followed by its bitwise complement.
        const uint8_t b0 = static_cast<uint8_t>(code.address >> 8);
        const uint8_t b1 = static_cast<uint8_t>(code.address & 0xFF);
        const uint8_t b2 = code.command;
        const uint8_t bytes[] = {b0, static_cast<uint8_t>(~b0), b1, static_cast<uint8_t>(~b1), b2, static_cast<uint8_t>(~b2)};
        emit(true, 4480, false, 4480);
        for (auto byte : bytes) {
            for (int i = 7; i >= 0; --i) emit(true, 560, false, (byte & (1u << i)) ? 1680 : 560);
        }
        emit(true, 560, false, 5220);
        return true;
    }
    const bool samsung = code.protocol == Protocol::Samsung;
    const auto lo = static_cast<uint8_t>(code.address);
    const auto hi = static_cast<uint8_t>(code.address > 255 ? code.address >> 8 : ~lo);
    const uint8_t bytes[] = {lo, samsung ? lo : hi, code.command, static_cast<uint8_t>(~code.command)};
    emit(true, samsung ? 4500 : 9000, false, 4500);
    for (auto byte : bytes) {
        for (int i = 0; i < 8; ++i) emit(true, 560, false, (byte & (1 << i)) ? 1690 : 560);
    }
    emit(true, 560, false, 560);
    return true;
}

struct Profile {
    const char* brand;
    Protocol protocol;
    uint16_t address;
    uint8_t commands[8];
    constexpr Code key(uint8_t n) const { return {protocol, address, commands[n]}; }
};
constexpr const char* kKeys[] = {"Power", "Vol +", "Vol -", "Mute", "CH +", "CH -", "Off", "On"};
constexpr Profile kTv[] = {
    {"Samsung", Protocol::Samsung, 7, {2, 7, 11, 15, 18, 16, 0x98, 0x99}},
    {"LG",      Protocol::Nec,     4, {8, 2, 3, 9, 0, 1, 0xC5, 0xC4}},
    {"Sony",    Protocol::Sony,    1, {21, 18, 19, 20, 16, 17, 47, 46}},
    {"Toshiba", Protocol::Nec,  0x40, {0x12, 0x1A, 0x1E, 0x10, 0x1B, 0x1F, 0x7F, 0x7E}},
};
constexpr uint8_t kTvCount = sizeof(kTv) / sizeof(kTv[0]);
constexpr Profile kPhilips{"Philips", Protocol::Rc5, 0, {12, 16, 17, 13, 32, 33, 0xFF, 0xFF}};
constexpr Profile kLed{"LED Strip", Protocol::Nec, 0, {3, 2, 4, 5, 6, 7, 0, 1}};
constexpr const char* kLedKeys[] = {"On", "Off", "Red", "Green", "Blue", "White", "Bright+", "Bright-"};

// TV Power address/command pairs (LSB format, references in README).
// Keep one candidate per protocol/address to avoid toggling the same set twice.
// Do not follow a discrete Off with Power for any of the four primary profiles.
constexpr Code nec(uint16_t address, uint8_t cmd) { return {Protocol::Nec, address, cmd}; }
constexpr Code kOtherPower[] = {
    {Protocol::Rc5, 0, 12}, nec(0xDF00, 0x1C), nec(0x08, 0x05), nec(0x38, 0x12),
    nec(0x20, 0x11), nec(0x50, 0x08), nec(0x00, 0x0B), nec(0x01, 0x1C),
    nec(0x10, 0xEF), nec(0x15, 0x12), nec(0x18, 0x08), nec(0x19, 0x18),
    nec(0x28, 0x0B), nec(0x37, 0x12), nec(0x42, 0x01), nec(0x48, 0x00),
    nec(0x51, 0x08), nec(0x53, 0x17), nec(0x60, 0x03), nec(0x6D, 0x14),
    nec(0x6E, 0x14), nec(0x71, 0x08), nec(0x80, 0x12), nec(0x83, 0x08),
    nec(0xA0, 0x1C), nec(0xC4, 0x18), nec(0xFF, 0x3F),
    nec(0x7F00, 0x0A), nec(0xBD00, 0x01), nec(0xBF00, 0x0D), nec(0xF700, 0x0C),
    nec(0xFB00, 0x0A), nec(0x3E01, 0x0A), nec(0x7201, 0x1E), nec(0x7D02, 0x46),
    nec(0xF404, 0x08), nec(0x2D10, 0x1F), nec(0xFF12, 0x0E), nec(0x1818, 0xC0),
    nec(0x4040, 0x0A), nec(0x4664, 0x5D), nec(0x6969, 0x01), nec(0xDD72, 0x0E),
    nec(0xE084, 0x20), nec(0x7C85, 0x80), nec(0x0586, 0x0F), nec(0x2287, 0xE0),
    nec(0xB7A0, 0xE9), nec(0xEDAD, 0xB5), nec(0xA0BA, 0x4C), nec(0xC7EA, 0x17),
    {Protocol::Samsung, 0x05, 2}, {Protocol::Samsung, 0x0E, 12},
    {Protocol::Samsung, 0x3E, 12}, {Protocol::Rc5, 1, 12},
};

// Universal TV volume/mute/channel codes extracted from official Flipper tv.ir
// (Big 5 brands first: Samsung, LG, Sony, Toshiba, Philips RC5).
constexpr Code kAllVolUp[] = {
    {Protocol::Samsung, 0x7, 0x07}, nec(0x4, 0x02), {Protocol::Sony, 0x1, 0x12}, nec(0x40, 0x1A),
    {Protocol::Rc5, 0x0, 0x10}, nec(0x8, 0x00), nec(0xDF00, 0x4B), {Protocol::Samsung, 0xE, 0x14},
    {Protocol::Rc5, 0x1, 0x10}, nec(0x40, 0x13), nec(0x7201, 0x0A), nec(0x1, 0x0E),
    nec(0xE084, 0x60), nec(0xC7EA, 0x0F), nec(0xDD72, 0x49), nec(0xBF00, 0x44),
    nec(0x7F00, 0x0A), nec(0x7D02, 0x0C), nec(0x1, 0x18), nec(0xBF00, 0x16),
    nec(0x7F00, 0x1E), nec(0x8, 0x80), nec(0x20, 0x02), nec(0x80, 0x9F),
    nec(0x7D02, 0x0F), nec(0x586, 0x0C), nec(0x4040, 0x15), nec(0x7F00, 0x1B),
    nec(0x6E, 0x06), nec(0x20, 0x03), nec(0x0, 0x11), nec(0x80, 0x1A),
    {Protocol::Rc5, 0x3, 0x10}, nec(0x50, 0x12), nec(0x3E01, 0x1E), nec(0xF404, 0x02),
    nec(0x6969, 0x0A), nec(0x7C85, 0x8F), nec(0xBF00, 0x48), nec(0xA0, 0x40),
    {Protocol::Samsung, 0x17, 0x12}, nec(0x19, 0x4F), nec(0xFB00, 0x58), nec(0x38, 0x0C),
    {Protocol::Samsung, 0x3E, 0x14}, nec(0xBD00, 0x0C), nec(0x38, 0x0E), nec(0x28, 0x0E),
    nec(0xF700, 0x10), nec(0xDD72, 0x58), {Protocol::Sony, 0x10, 0x12}, nec(0x2, 0x1F),
    nec(0xEDAD, 0xBA), nec(0x7F00, 0x48), nec(0x7A83, 0x02), nec(0x1, 0x4B),
};
constexpr Code kAllVolDown[] = {
    {Protocol::Samsung, 0x7, 0x0B}, nec(0x4, 0x03), {Protocol::Sony, 0x1, 0x13}, nec(0x40, 0x1E),
    {Protocol::Rc5, 0x0, 0x11}, nec(0x8, 0x01), nec(0xDF00, 0x4F), {Protocol::Samsung, 0xE, 0x15},
    {Protocol::Rc5, 0x1, 0x11}, nec(0x7201, 0x06), nec(0x1, 0x0F), nec(0xE084, 0x61),
    nec(0xC7EA, 0x10), nec(0xDD72, 0x43), nec(0xBF00, 0x43), nec(0x7F00, 0x06),
    nec(0x7D02, 0x19), nec(0x1, 0x10), nec(0xBF00, 0x1A), nec(0x7F00, 0x5F),
    nec(0x8, 0x8E), nec(0x40, 0x12), nec(0x20, 0x09), nec(0x80, 0x8B),
    nec(0x7D02, 0x5A), nec(0x586, 0x0D), nec(0x4040, 0x1C), nec(0x7F00, 0x1A),
    nec(0x6E, 0x0C), nec(0x20, 0x41), nec(0x0, 0x33), nec(0x80, 0x1E),
    {Protocol::Rc5, 0x3, 0x11}, nec(0x50, 0x15), nec(0x3E01, 0x5F), nec(0xF404, 0x03),
    nec(0x6969, 0x0B), nec(0x7C85, 0x93), nec(0xBF00, 0x49), nec(0xA0, 0x5D),
    {Protocol::Samsung, 0x17, 0x13}, nec(0x19, 0x0D), nec(0xFB00, 0x4B), nec(0x38, 0x10),
    {Protocol::Samsung, 0x3E, 0x15}, nec(0xBD00, 0x10), nec(0x38, 0x0F), nec(0x28, 0x0F),
    nec(0xDD72, 0x5B), {Protocol::Sony, 0x10, 0x13}, nec(0x2, 0x1E), nec(0xEDAD, 0xBB),
    nec(0x7F00, 0x44), nec(0x7A83, 0x03), nec(0x1, 0x4F),
};
constexpr Code kAllMute[] = {
    {Protocol::Samsung, 0x7, 0x0F}, nec(0x4, 0x09), {Protocol::Sony, 0x1, 0x14}, nec(0x40, 0x10),
    {Protocol::Rc5, 0x0, 0x0D}, nec(0x8, 0x0B), nec(0xDF00, 0x08), {Protocol::Samsung, 0xE, 0x0D},
    {Protocol::Rc5, 0x1, 0x0D}, nec(0x40, 0x17), nec(0x7201, 0x5C), nec(0x1, 0x17),
    nec(0xE084, 0x64), nec(0xC7EA, 0x20), nec(0xDD72, 0x1A), nec(0xBF00, 0x0E),
    nec(0x7D02, 0x4C), nec(0x1, 0x41), nec(0xBF00, 0x15), nec(0x7F00, 0x50),
    nec(0xB7A0, 0xAF), nec(0xA0BA, 0x01), nec(0x8, 0xDF), nec(0x4, 0x12),
    nec(0x7F00, 0x5C), nec(0x40, 0x14), nec(0x20, 0x53), nec(0x80, 0xD0),
    nec(0x586, 0x0E), nec(0x4040, 0x0F), nec(0x6E, 0x04), nec(0x80, 0x10),
    {Protocol::Rc5, 0x3, 0x0D}, nec(0x50, 0x0B), nec(0x3E01, 0x0B), nec(0xF404, 0x09),
    nec(0x6969, 0x0E), nec(0x7C85, 0x97), nec(0xBF00, 0x01), nec(0xA0, 0x1C),
    {Protocol::Samsung, 0x17, 0x15}, nec(0x19, 0x56), nec(0xFB00, 0x0F), nec(0x38, 0x04),
    nec(0x7F00, 0x16), {Protocol::Samsung, 0x3E, 0x0D}, nec(0xBD00, 0x04), nec(0x38, 0x18),
    nec(0x28, 0x10), nec(0xF700, 0x11), nec(0xDD72, 0x11), {Protocol::Sony, 0x10, 0x14},
    nec(0xA0, 0x5F), nec(0x2, 0x1C), nec(0x1, 0x11), nec(0xEDAD, 0xC5),
    nec(0x7F00, 0x5A), nec(0x7A83, 0x09), nec(0x1, 0x08),
};
constexpr Code kAllChUp[] = {
    {Protocol::Samsung, 0x7, 0x12}, nec(0x4, 0x00), {Protocol::Sony, 0x1, 0x10}, nec(0x40, 0x1B),
    {Protocol::Rc5, 0x0, 0x20}, nec(0x8, 0x02), nec(0xDF00, 0x09), {Protocol::Samsung, 0xE, 0x12},
    {Protocol::Rc5, 0x1, 0x20}, nec(0x40, 0x11), nec(0x7201, 0x48), nec(0xE084, 0x50),
    nec(0xC7EA, 0x19), nec(0xDD72, 0x51), nec(0xBF00, 0x4A), nec(0x7F00, 0x5B),
    nec(0x7D02, 0x0F), nec(0x1, 0x0C), nec(0x7F00, 0x1F), nec(0x8, 0x83),
    nec(0x7F00, 0x48), nec(0x20, 0x03), nec(0x80, 0x9B), nec(0x7D02, 0x0C),
    nec(0x586, 0x0A), nec(0x4040, 0x1F), {Protocol::Rc5, 0x1, 0x14}, nec(0x7F00, 0x19),
    nec(0x6E, 0x08), nec(0x4664, 0xDE), nec(0x20, 0x02), {Protocol::Rc5, 0x3, 0x20},
    nec(0x50, 0x19), nec(0x3E01, 0x1F), nec(0x7C85, 0x8D), {Protocol::Rc5, 0x0, 0x18},
    nec(0xA0, 0x03), {Protocol::Samsung, 0x17, 0x10}, nec(0x19, 0x4C), nec(0xFB00, 0x1F),
    nec(0x38, 0x18), {Protocol::Samsung, 0x3E, 0x12}, nec(0xBD00, 0x18),
    nec(0x38, 0x0A), nec(0x28, 0x0C), nec(0xF700, 0x0E), nec(0xDD72, 0x5E),
    {Protocol::Sony, 0xD, 0x10}, nec(0xEDAD, 0xB0), nec(0x7F00, 0x0A), nec(0x7A83, 0x00),
    {Protocol::Samsung, 0x5, 0x12}, nec(0x1, 0x09),
};
constexpr Code kAllChDown[] = {
    {Protocol::Samsung, 0x7, 0x10}, nec(0x4, 0x01), {Protocol::Sony, 0x1, 0x11}, nec(0x40, 0x1F),
    {Protocol::Rc5, 0x0, 0x21}, nec(0x8, 0x03), nec(0xDF00, 0x05), {Protocol::Samsung, 0xE, 0x13},
    {Protocol::Rc5, 0x1, 0x21}, nec(0x40, 0x10), nec(0x7201, 0x44), nec(0xE084, 0x51),
    nec(0xC7EA, 0x33), nec(0xDD72, 0x4D), nec(0xBF00, 0x4B), nec(0x7F00, 0x18),
    nec(0x7D02, 0x5A), nec(0x1, 0x0D), nec(0x7F00, 0x5C), nec(0x7D02, 0x41),
    nec(0x8, 0x86), nec(0x7F00, 0x44), nec(0x20, 0x41), nec(0x80, 0x8F),
    nec(0x7D02, 0x19), nec(0x586, 0x0B), nec(0x4040, 0x1E), nec(0x6E, 0x0E),
    nec(0x4664, 0xDB), nec(0x20, 0x09), {Protocol::Rc5, 0x3, 0x21}, nec(0x50, 0x18),
    nec(0x3E01, 0x5C), nec(0x7C85, 0x91), {Protocol::Rc5, 0x0, 0x17}, nec(0xA0, 0x1F),
    {Protocol::Samsung, 0x17, 0x11}, nec(0x19, 0x0F), nec(0xFB00, 0x1E), nec(0x38, 0x1C),
    {Protocol::Samsung, 0x3E, 0x13}, nec(0xBD00, 0x1C),
    nec(0x38, 0x0B), nec(0x28, 0x0D), nec(0xDD72, 0x56), {Protocol::Sony, 0xD, 0x11},
    nec(0xEDAD, 0xB1), nec(0x7F00, 0x06), nec(0x7A83, 0x01), {Protocol::Samsung, 0x5, 0x10},
    nec(0x1, 0x05),
};

// Non-blocking multi-brand IR broadcast for TV remote "ALL" mode.
// Power/Mute/Off/On always transmit 1x per brand so they never double-toggle.
struct Burst {
    uint8_t key = 1; // 0..7 index into kKeys
    uint8_t sent = 0;
    uint8_t repeat = 1;
    bool running = false;
    uint32_t next = 0;

    static constexpr bool isRepeatable(uint8_t k) {
        return k == 1 || k == 2 || k == 4 || k == 5;
    }

    uint8_t baseCount() const {
        switch (key) {
            case 0: return kTvCount + sizeof(kOtherPower) / sizeof(Code);
            case 1: return sizeof(kAllVolUp) / sizeof(Code);
            case 2: return sizeof(kAllVolDown) / sizeof(Code);
            case 3: return sizeof(kAllMute) / sizeof(Code);
            case 4: return sizeof(kAllChUp) / sizeof(Code);
            case 5: return sizeof(kAllChDown) / sizeof(Code);
            default: return kTvCount; // discrete Off (6) / On (7) only
        }
    }

    uint8_t count() const {
        return static_cast<uint8_t>(baseCount() * (isRepeatable(key) ? repeat : 1));
    }

    Code at(uint8_t index) const {
        const uint8_t i = static_cast<uint8_t>(index % baseCount());
        switch (key) {
            case 0: return i < kTvCount ? kTv[i].key(0) : kOtherPower[i - kTvCount];
            case 1: return kAllVolUp[i];
            case 2: return kAllVolDown[i];
            case 3: return kAllMute[i];
            case 4: return kAllChUp[i];
            case 5: return kAllChDown[i];
            case 6: return kTv[i].key(6);
            default: return kTv[i].key(7);
        }
    }

    void start(uint8_t keyIdx, uint32_t now, uint8_t rep = 1) {
        key = keyIdx < 8 ? keyIdx : 1;
        repeat = rep > 1 ? 2 : 1;
        sent = 0;
        running = true;
        next = now;
    }
    bool due(uint32_t now) const { return running && static_cast<int32_t>(now - next) >= 0; }
    void delivered(uint32_t now) {
        running = ++sent < count();
        next = now + 45; // quiet gap after last RMT transaction
    }
};

struct Sweep {
    enum class Mode : uint8_t { All, OffOnly, Fallback };
    Mode mode = Mode::All;
    uint8_t sent = 0;
    bool running = false;
    uint32_t next = 0;

    uint8_t count() const {
        return kTvCount + (mode == Mode::All ? sizeof(kOtherPower) / sizeof(Code) : 0);
    }
    Code at(uint8_t index) const {
        if (index < kTvCount) return kTv[index].key(mode == Mode::Fallback ? 0 : 6);
        return kOtherPower[index - kTvCount];
    }
    void start(uint32_t now) { sent = 0; running = true; next = now; }
    bool due(uint32_t now) const { return running && static_cast<int32_t>(now - next) >= 0; }
    void delivered(uint32_t now) {
        running = ++sent < count();
        next = now + 90; // quiet time after the last RMT transaction
    }
};

// --- Universal multi-device hub (6 classes, same 8-slot deck layout) ---
enum class DeviceKind : uint8_t { Tv = 0, Projector, Ac, Audio, Led, Fan };
constexpr uint8_t kDeviceKindCount = 6;

constexpr const char* deviceShortName(DeviceKind k) {
    switch (k) {
        case DeviceKind::Tv: return "TV";
        case DeviceKind::Projector: return "PROJ";
        case DeviceKind::Ac: return "A/C";
        case DeviceKind::Audio: return "AUD";
        case DeviceKind::Led: return "LED";
        case DeviceKind::Fan: return "FAN";
    }
    return "TV";
}

constexpr const char* deviceTitle(DeviceKind k) {
    switch (k) {
        case DeviceKind::Tv: return "TV control";
        case DeviceKind::Projector: return "Projector";
        case DeviceKind::Ac: return "A/C control";
        case DeviceKind::Audio: return "Audio control";
        case DeviceKind::Led: return "LED control";
        case DeviceKind::Fan: return "Fan control";
    }
    return "IR control";
}

constexpr const char* kSlotLabels[kDeviceKindCount][8] = {
    {"POWER", "OFF", "ON", "Vol+", "Vol-", "Mute", "CH+", "CH-"},      // TV
    {"POWER", "OFF", "ON", "Src",  "Menu", "Frz",  "Vol+", "Vol-"},    // Projector
    {"POWER", "OFF", "ON", "Cool", "Heat", "Fan",  "Tmp+", "Tmp-"},    // A/C
    {"POWER", "OFF", "ON", "Vol+", "Vol-", "Mute", "In",   "Play"},    // Audio
    {"POWER", "OFF", "ON", "Red",  "Grn",  "Blu",  "Brt+", "Brt-"},    // LED
    {"POWER", "OFF", "ON", "Spd",  "Swng", "Tmr",  "Mode", "Lgt"},     // Fan
};

constexpr Code naCode() { return {Protocol::Nec, 0, 0xFF}; }
constexpr Code coolix(uint16_t addr, uint8_t cmd) { return {Protocol::Coolix, addr, cmd}; }
constexpr Code midea(uint16_t addr, uint8_t cmd) { return {Protocol::Midea, addr, cmd}; }
constexpr Code sony15(uint8_t addr, uint8_t cmd) { return {Protocol::Sony15, addr, cmd}; }

struct DeviceProfile {
    const char* brand;
    Code keys[8]; // Slot order matches kSlotLabels[kind][0..7]
};

// Common projector IR profiles (NEC / SIRC15).
constexpr DeviceProfile kProjectors[] = {
    {"Epson",   {nec(0x8355, 0x90), nec(0x8355, 0x91), nec(0x8355, 0x90), nec(0x8355, 0xB3),
                 nec(0x8355, 0xD0), nec(0x8355, 0x92), nec(0x8355, 0xC6), nec(0x8355, 0xC7)}},
    {"BenQ",    {nec(0x3000, 0x02), nec(0x3000, 0x4F), nec(0x3000, 0x4E), nec(0x3000, 0x0F),
                 nec(0x3000, 0x06), nec(0x3000, 0x16), nec(0x3000, 0x19), nec(0x3000, 0x1A)}},
    {"Optoma",  {nec(0xCD32, 0x02), nec(0xCD32, 0x2E), nec(0xCD32, 0x02), nec(0xCD32, 0x17),
                 nec(0xCD32, 0x88), nec(0xCD32, 0x04), nec(0xCD32, 0x0A), nec(0xCD32, 0x0B)}},
    {"ViewSnc", {nec(0x0083, 0x12), nec(0x0083, 0x12), naCode(),          nec(0x0083, 0x40),
                 nec(0x0083, 0x19), nec(0x0083, 0x1B), nec(0x0083, 0x14), nec(0x0083, 0x15)}},
    {"Sony",    {sony15(0x54, 0x15), sony15(0x54, 0x2F), sony15(0x54, 0x2E), sony15(0x54, 0x2B),
                 sony15(0x54, 0x29), sony15(0x54, 0x3C), sony15(0x54, 0x12), sony15(0x54, 0x13)}},
};

// Common A/C profiles (Coolix24 / Midea48 inverted-pair + generic NEC portable A/C).
constexpr DeviceProfile kAcProfiles[] = {
    {"Coolix",  {coolix(0xB2BF, 0x40), coolix(0xB27B, 0xE0), coolix(0xB2BF, 0x40), coolix(0xB2BF, 0x40),
                 coolix(0xB2BF, 0x4C), coolix(0xB2BF, 0xE4), coolix(0xB2BF, 0x50), coolix(0xB2BF, 0x70)}},
    {"Midea",   {midea(0xB2BF, 0x40),  midea(0xB27B, 0xE0),  midea(0xB2BF, 0x40),  midea(0xB2BF, 0x40),
                 midea(0xB2BF, 0x4C),  midea(0xB2BF, 0xE4),  midea(0xB2BF, 0x60),  midea(0xB2BF, 0x30)}},
    {"NEC AC",  {nec(0x0088, 0x00), nec(0x0088, 0xC0), nec(0x0088, 0x00), nec(0x0088, 0x08),
                 nec(0x0088, 0x0C), nec(0x0088, 0x04), nec(0x0088, 0x11), nec(0x0088, 0x12)}},
};

// Common Audio / Soundbar profiles.
constexpr DeviceProfile kAudioProfiles[] = {
    {"Samsung", {{Protocol::Samsung, 0x07, 0x02}, {Protocol::Samsung, 0x07, 0x98}, {Protocol::Samsung, 0x07, 0x99},
                 {Protocol::Samsung, 0x07, 0x07}, {Protocol::Samsung, 0x07, 0x0B}, {Protocol::Samsung, 0x07, 0x0F},
                 {Protocol::Samsung, 0x07, 0x01}, {Protocol::Samsung, 0x07, 0x47}}},
    {"LG",      {nec(0x04, 0x08), nec(0x04, 0xC5), nec(0x04, 0xC4), nec(0x04, 0x02),
                 nec(0x04, 0x03), nec(0x04, 0x09), nec(0x04, 0x0B), nec(0x04, 0xB0)}},
    {"Sony",    {sony15(0x10, 0x15), sony15(0x10, 0x2F), sony15(0x10, 0x2E), sony15(0x10, 0x12),
                 sony15(0x10, 0x13), sony15(0x10, 0x14), sony15(0x10, 0x25), sony15(0x10, 0x32)}},
    {"Yamaha",  {nec(0x7E81, 0x2A), nec(0x7E81, 0x1E), nec(0x7E81, 0x1D), nec(0x7E81, 0x1A),
                 nec(0x7E81, 0x1B), nec(0x7E81, 0x1C), nec(0x7E81, 0x28), naCode()}},
};

// Common RGB LED strip / bulb profiles (NEC 24-key / 44-key).
constexpr DeviceProfile kLedProfiles[] = {
    {"LED 24",  {nec(0x00, 0x03), nec(0x00, 0x02), nec(0x00, 0x03), nec(0x00, 0x04),
                 nec(0x00, 0x05), nec(0x00, 0x06), nec(0x00, 0x00), nec(0x00, 0x01)}},
    {"LED 44",  {nec(0xEF00, 0x03), nec(0xEF00, 0x02), nec(0xEF00, 0x03), nec(0xEF00, 0x04),
                 nec(0xEF00, 0x05), nec(0xEF00, 0x06), nec(0xEF00, 0x00), nec(0xEF00, 0x01)}},
};

// Common Fan / Air purifier profiles (NEC).
constexpr DeviceProfile kFanProfiles[] = {
    {"NEC-A",   {nec(0x00, 0x45), nec(0x00, 0x45), naCode(),       nec(0x00, 0x47),
                 nec(0x00, 0x44), nec(0x00, 0x40), nec(0x00, 0x43), nec(0x00, 0x46)}},
    {"NEC-B",   {nec(0x01FE, 0x48), nec(0x01FE, 0x48), naCode(),     nec(0x01FE, 0x58),
                 nec(0x01FE, 0x78), nec(0x01FE, 0x50), nec(0x01FE, 0x80), nec(0x01FE, 0x40)}},
    {"Dyson",   {nec(0x00, 0x10), nec(0x00, 0x10), naCode(),       nec(0x00, 0x12),
                 nec(0x00, 0x13), nec(0x00, 0x14), nec(0x00, 0x15), nec(0x00, 0x16)}},
};

inline uint8_t deviceProfileCount(DeviceKind k) {
    switch (k) {
        case DeviceKind::Tv: return kTvCount + 1; // kTv + kPhilips
        case DeviceKind::Projector: return sizeof(kProjectors) / sizeof(kProjectors[0]);
        case DeviceKind::Ac: return sizeof(kAcProfiles) / sizeof(kAcProfiles[0]);
        case DeviceKind::Audio: return sizeof(kAudioProfiles) / sizeof(kAudioProfiles[0]);
        case DeviceKind::Led: return sizeof(kLedProfiles) / sizeof(kLedProfiles[0]);
        case DeviceKind::Fan: return sizeof(kFanProfiles) / sizeof(kFanProfiles[0]);
    }
    return 0;
}

inline const char* deviceBrandName(DeviceKind k, uint8_t idx) {
    const uint8_t count = deviceProfileCount(k);
    if (count == 0) return "?";
    switch (k) {
        case DeviceKind::Tv: return idx < kTvCount ? kTv[idx].brand : kPhilips.brand;
        case DeviceKind::Projector: return kProjectors[idx % count].brand;
        case DeviceKind::Ac: return kAcProfiles[idx % count].brand;
        case DeviceKind::Audio: return kAudioProfiles[idx % count].brand;
        case DeviceKind::Led: return kLedProfiles[idx % count].brand;
        case DeviceKind::Fan: return kFanProfiles[idx % count].brand;
    }
    return "?";
}

inline Code deviceSlotCode(DeviceKind k, uint8_t brand, uint8_t slot) {
    constexpr uint8_t kTvSlotKey[8] = {0, 6, 7, 1, 2, 3, 4, 5};
    const uint8_t count = deviceProfileCount(k);
    if (count == 0) return naCode();
    slot &= 7;
    switch (k) {
        case DeviceKind::Tv: {
            const Profile& p = brand < kTvCount ? kTv[brand] : kPhilips;
            return p.key(kTvSlotKey[slot]);
        }
        case DeviceKind::Projector: return kProjectors[brand % count].keys[slot];
        case DeviceKind::Ac: return kAcProfiles[brand % count].keys[slot];
        case DeviceKind::Audio: return kAudioProfiles[brand % count].keys[slot];
        case DeviceKind::Led: return kLedProfiles[brand % count].keys[slot];
        case DeviceKind::Fan: return kFanProfiles[brand % count].keys[slot];
    }
    return naCode();
}

// Generic non-blocking multi-brand burst for non-TV device classes in ALL mode.
struct DeviceBurst {
    DeviceKind kind = DeviceKind::Projector;
    uint8_t slot = 0;
    uint8_t sent = 0;
    uint8_t total = 0;
    bool running = false;
    uint32_t next = 0;

    void start(DeviceKind k, uint8_t s, uint32_t now) {
        kind = k;
        slot = s & 7;
        sent = 0;
        total = deviceProfileCount(k);
        running = total > 0;
        next = now;
    }
    Code at(uint8_t idx) const { return deviceSlotCode(kind, idx, slot); }
    bool due(uint32_t now) const { return running && static_cast<int32_t>(now - next) >= 0; }
    void delivered(uint32_t now) {
        running = ++sent < total;
        next = now + 55;
    }
};

} // namespace krax::ir
