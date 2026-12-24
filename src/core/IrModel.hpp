#pragma once

#include <cstddef>
#include <cstdint>

namespace krax::ir {

enum class Protocol : uint8_t { Nec, Samsung, Sony, Rc5 };
constexpr const char* name(Protocol p) {
    switch (p) {
        case Protocol::Nec: return "NEC";
        case Protocol::Samsung: return "Samsung32";
        case Protocol::Sony: return "SIRC12";
        case Protocol::Rc5: return "RC5";
    }
    return "?";
}

struct Code {
    Protocol protocol;
    uint16_t address;  // NEC extended addresses are stored low byte first on the wire.
    uint8_t command;
    constexpr uint16_t maxAddress() const {
        return protocol == Protocol::Nec ? 0xFFFF : protocol == Protocol::Samsung ? 0xFF : 0x1F;
    }
    constexpr uint8_t maxCommand() const {
        return protocol == Protocol::Sony ? 0x7F : protocol == Protocol::Rc5 ? 0x3F : 0xFF;
    }
    constexpr uint8_t carrierKhz() const {
        return protocol == Protocol::Sony ? 40 : protocol == Protocol::Rc5 ? 36 : 38;
    }
};

// One keypress fits in one RMT transaction, including all three Sony frames.
// emit(level, microseconds, level, microseconds) emits one pair of half pulses.
constexpr size_t kMaxItems = 39;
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
    if (code.protocol == Protocol::Sony) {
        const uint16_t bits = (code.address << 7) | code.command;
        for (int frame = 0; frame < 3; ++frame) {
            emit(true, 2400, false, 600);
            uint16_t elapsed = 3000;
            for (int i = 0; i < 12; ++i) {
                const uint16_t mark = (bits & (1u << i)) ? 1200 : 600;
                elapsed += mark + 600;
                const uint16_t gap = (i == 11 && frame < 2) ? 45000 - elapsed : 0;
                emit(true, mark, false, 600 + gap);
            }
        }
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

} // namespace krax::ir
