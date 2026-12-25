#include "Keyboard.hpp"
#include "BoardPins.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>

namespace krax {

namespace tca {
constexpr uint8_t kRegCfg        = 0x01;
constexpr uint8_t kRegIntStat    = 0x02;
constexpr uint8_t kRegKeyLckEc   = 0x03;
constexpr uint8_t kRegKeyEventA  = 0x04;
constexpr uint8_t kRegKpGpio1    = 0x1D;
constexpr uint8_t kRegKpGpio2    = 0x1E;
constexpr uint8_t kRegKpGpio3    = 0x1F;
constexpr uint8_t kRegGpioDir1   = 0x23;
constexpr uint8_t kRegGpioDir2   = 0x24;
constexpr uint8_t kRegGpioDir3   = 0x25;
constexpr uint8_t kRegDebounceDis1 = 0x29;
constexpr uint8_t kRegDebounceDis2 = 0x2A;
constexpr uint8_t kRegDebounceDis3 = 0x2B;

constexpr uint8_t kCfgKeIen      = 0x01;
constexpr uint8_t kIntKeyEvent   = 0x01;
constexpr uint8_t kIntOverflow   = 0x08;
} // namespace tca

// Key cell encoding matching physical M5Stack Cardputer-Adv 4x14 QWERTY layout
struct KeyDef {
    char base;
    char shifted;
    uint8_t fnCode; // 0 = none, 0x01 = Esc, 0x02 = Del, 0x03..0x06 = Arrows, 0xF1..0xFC = F1..F12
};

namespace fn_id {
constexpr uint8_t kNone  = 0;
constexpr uint8_t kEsc   = 0x1B;
constexpr uint8_t kDel   = 0x7F;
constexpr uint8_t kUp    = 0x81;
constexpr uint8_t kDown  = 0x82;
constexpr uint8_t kLeft  = 0x83;
constexpr uint8_t kRight = 0x84;
constexpr uint8_t kF1    = 0x91;
} // namespace fn_id

// Special tokens stored in KeyDef::base
constexpr char kKeyBs    = '\b';
constexpr char kKeyTab   = '\t';
constexpr char kKeyEnter = '\n';
constexpr char kKeyFn    = 0x01;
constexpr char kKeyShift = 0x02;
constexpr char kKeyCtrl  = 0x03;
constexpr char kKeyOpt   = 0x04;
constexpr char kKeyAlt   = 0x05;

constexpr KeyDef kKeyMap[Keyboard::kRows][Keyboard::kCols] = {
    // Row 0
    {
        {'`', '~', fn_id::kEsc},
        {'1', '!', fn_id::kF1 + 0},
        {'2', '@', fn_id::kF1 + 1},
        {'3', '#', fn_id::kF1 + 2},
        {'4', '$', fn_id::kF1 + 3},
        {'5', '%', fn_id::kF1 + 4},
        {'6', '^', fn_id::kF1 + 5},
        {'7', '&', fn_id::kF1 + 6},
        {'8', '*', fn_id::kF1 + 7},
        {'9', '(', fn_id::kF1 + 8},
        {'0', ')', fn_id::kF1 + 9},
        {'-', '_', fn_id::kF1 + 10},
        {'=', '+', fn_id::kF1 + 11},
        {kKeyBs, kKeyBs, fn_id::kDel},
    },
    // Row 1
    {
        {kKeyTab, kKeyTab, 0},
        {'q', 'Q', 0}, {'w', 'W', 0}, {'e', 'E', 0}, {'r', 'R', 0},
        {'t', 'T', 0}, {'y', 'Y', 0}, {'u', 'U', 0}, {'i', 'I', 0},
        {'o', 'O', 0}, {'p', 'P', 0}, {'[', '{', 0}, {']', '}', 0},
        {'\\', '|', 0},
    },
    // Row 2
    {
        {kKeyFn, kKeyFn, 0},
        {kKeyShift, kKeyShift, 0},
        {'a', 'A', 0}, {'s', 'S', 0}, {'d', 'D', 0}, {'f', 'F', 0},
        {'g', 'G', 0}, {'h', 'H', 0}, {'j', 'J', 0}, {'k', 'K', 0},
        {'l', 'L', 0},
        {';', ':', fn_id::kUp},
        {'\'', '"', 0},
        {kKeyEnter, kKeyEnter, 0},
    },
    // Row 3
    {
        {kKeyCtrl, kKeyCtrl, 0},
        {kKeyOpt, kKeyOpt, 0},
        {kKeyAlt, kKeyAlt, 0},
        {'z', 'Z', 0}, {'x', 'X', 0}, {'c', 'C', 0}, {'v', 'V', 0},
        {'b', 'B', 0}, {'n', 'N', 0}, {'m', 'M', 0},
        {',', '<', fn_id::kLeft},
        {'.', '>', fn_id::kDown},
        {'/', '?', fn_id::kRight},
        {' ', ' ', 0},
    },
};

static bool isModifierCell(uint8_t row, uint8_t col) {
    const char b = kKeyMap[row][col].base;
    return b >= 0x01 && b <= 0x05;
}

static bool isAlpha(char c) {
    return c >= 'a' && c <= 'z';
}

void IRAM_ATTR Keyboard::isrHandler(void* arg) {
    auto* self = static_cast<Keyboard*>(arg);
    self->irqFlag_ = true;
}

bool Keyboard::configureTca() {
    if (!bus_ || !bus_->probe(I2cAddr::kTca8418)) {
        KRAX_LOGE("KB", "TCA8418 not found at 0x%02X", I2cAddr::kTca8418);
        return false;
    }

    Error err = Error::None;
    // Set unused GPIO direction to input
    err = bus_->writeReg8(I2cAddr::kTca8418, tca::kRegGpioDir1, 0x00);
    if (err != Error::None) return false;
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegGpioDir2, 0x00);
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegGpioDir3, 0x00);

    // Cardputer-Adv scans 7 rows x 8 cols on the TCA8418
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegKpGpio1, 0x7F);
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegKpGpio2, 0xFF);
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegKpGpio3, 0x00);

    // Enable hardware debounce across all rows/cols (0 = enabled in TCA8418 DEBOUNCE_DIS*)
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegDebounceDis1, 0x00);
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegDebounceDis2, 0x00);
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegDebounceDis3, 0x00);

    // Drain stale FIFO events (at most 16 reads to prevent spin on bus fault)
    for (uint8_t i = 0; i < 16; ++i) {
        const auto ev = bus_->readReg8(I2cAddr::kTca8418, tca::kRegKeyEventA);
        if (!ev.ok() || ev.value == 0) break;
    }

    // Clear all pending interrupts, then enable key event IRQ only
    bus_->writeReg8(I2cAddr::kTca8418, tca::kRegIntStat, 0xFF);
    return bus_->writeReg8(I2cAddr::kTca8418, tca::kRegCfg, tca::kCfgKeIen) == Error::None;
}

bool Keyboard::begin(I2cBus& bus) {
    bus_ = &bus;
    pinMode(BoardPins::kBtnG0, INPUT_PULLUP);
    g0StablePressed_ = (digitalRead(BoardPins::kBtnG0) == LOW);
    g0LastSample_ = g0StablePressed_;
    g0ChangeMs_ = millis();

    ready_ = configureTca();
    if (!ready_) {
        return false;
    }

    pinMode(BoardPins::kKbInt, INPUT_PULLUP);
    attachInterruptArg(digitalPinToInterrupt(BoardPins::kKbInt), isrHandler, this, FALLING);
    KRAX_LOGI("KB", "TCA8418 ready (IRQ G%d)", BoardPins::kKbInt);
    return true;
}

void Keyboard::poll(uint32_t nowMs) {
    pollBtnG0(nowMs);

    if (!ready_ || !bus_) {
        return;
    }

    if (static_cast<int32_t>(nowMs - backoffUntilMs_) < 0) {
        return;
    }

    if (irqFlag_ || digitalRead(BoardPins::kKbInt) == LOW) {
        const auto statRes = bus_->readReg8(I2cAddr::kTca8418, tca::kRegIntStat);
        if (!statRes.ok()) {
            ++busErrorCount_;
            backoffUntilMs_ = nowMs + 100u; // Prevent I2C storm on stuck INT / glitch
            return;
        }
        if (statRes.value & tca::kIntOverflow) {
            ++overflowCount_;
            bus_->writeReg8(I2cAddr::kTca8418, tca::kRegIntStat, tca::kIntOverflow);
            // A dropped release event would otherwise stick keys/modifiers forever.
            memset(held_, 0, sizeof(held_));
            heldCount_ = 0;
            mods_ = 0;
            repeatActive_ = false;
        }

        // Drain the entire 10-byte hardware FIFO (capped at 12 reads)
        for (uint8_t i = 0; i < 12; ++i) {
            const auto ev = bus_->readReg8(I2cAddr::kTca8418, tca::kRegKeyEventA);
            if (!ev.ok()) {
                ++busErrorCount_;
                backoffUntilMs_ = nowMs + 100u;
                return;
            }
            if (ev.value == 0) {
                break;
            }
            processFifoByte(ev.value, nowMs);
        }

        // Clear key-event interrupt; if INT remains low, re-read next tick
        bus_->writeReg8(I2cAddr::kTca8418, tca::kRegIntStat, tca::kIntKeyEvent);
        const auto verify = bus_->readReg8(I2cAddr::kTca8418, tca::kRegIntStat);
        if (!verify.ok()) {
            ++busErrorCount_;
            backoffUntilMs_ = nowMs + 100u;
        } else if ((verify.value & tca::kIntKeyEvent) == 0) {
            irqFlag_ = false;
        }
    }

    pollRepeat(nowMs);
}

void Keyboard::processFifoByte(uint8_t raw, uint32_t nowMs) {
    const uint8_t code = raw & 0x7Fu;
    if (code == 0 || code > 80) {
        return;
    }
    const bool pressed = (raw & 0x80u) != 0;
    const uint8_t idx = code - 1u;
    const uint8_t rawRow = idx / 10u;
    const uint8_t rawCol = idx % 10u;

    // Exact Cardputer-Adv coordinate remap matching m5stack/M5Cardputer
    const uint8_t col = static_cast<uint8_t>(rawRow * 2u + (rawCol > 3u ? 1u : 0u));
    const uint8_t row = static_cast<uint8_t>((rawCol + 4u) % 4u);
    if (row >= kRows || col >= kCols) {
        return;
    }

    handleMatrixEdge(row, col, pressed, raw, nowMs);
}

void Keyboard::handleMatrixEdge(uint8_t row, uint8_t col, bool pressed, uint8_t rawByte, uint32_t nowMs) {
    if (held_[row][col] == pressed) {
        return;
    }
    held_[row][col] = pressed;
    if (pressed) {
        ++heldCount_;
    } else if (heldCount_ > 0) {
        --heldCount_;
    }

    updateModifiers();

    if (isModifierCell(row, col)) {
        const char base = kKeyMap[row][col].base;
        if (pressed && (base == kKeyShift || base == kKeyFn)) {
            if ((mods_ & (KeyMod::Fn | KeyMod::Shift)) == (KeyMod::Fn | KeyMod::Shift)) {
                capsLock_ = !capsLock_;
                updateModifiers();
            }
        }
        KeyEvent ev{};
        ev.code = KeyCode::RawOnly;
        ev.type = pressed ? KeyEventType::Press : KeyEventType::Release;
        ev.mods = mods_;
        ev.row = row;
        ev.col = col;
        ev.rawByte = rawByte;
        queue_.push(ev);
        return;
    }

    if (pressed) {
        emitTranslated(row, col, KeyEventType::Press, rawByte);
        repeatActive_ = true;
        repeatRow_ = row;
        repeatCol_ = col;
        repeatRaw_ = rawByte;
        repeatNextMs_ = nowMs + 420u;
    } else {
        if (repeatActive_ && repeatRow_ == row && repeatCol_ == col) {
            repeatActive_ = false;
        }
        emitTranslated(row, col, KeyEventType::Release, rawByte);
    }
}

void Keyboard::updateModifiers() {
    uint8_t m = 0;
    if (held_[2][0]) m |= KeyMod::Fn;
    if (held_[2][1]) m |= KeyMod::Shift;
    if (held_[3][0]) m |= KeyMod::Ctrl;
    if (held_[3][1]) m |= KeyMod::Opt;
    if (held_[3][2]) m |= KeyMod::Alt;
    if (capsLock_)   m |= KeyMod::Caps;
    mods_ = m;
}

void Keyboard::emitTranslated(uint8_t row, uint8_t col, KeyEventType type, uint8_t rawByte) {
    const KeyDef& def = kKeyMap[row][col];
    KeyEvent ev{};
    ev.type = type;
    ev.mods = mods_;
    ev.row = row;
    ev.col = col;
    ev.rawByte = rawByte;

    const bool fnHeld = (mods_ & KeyMod::Fn) != 0;
    const bool shiftHeld = (mods_ & KeyMod::Shift) != 0;
    const bool caps = (mods_ & KeyMod::Caps) != 0;

    if (fnHeld && def.fnCode != 0) {
        switch (def.fnCode) {
            case fn_id::kEsc:   ev.code = KeyCode::Back;   break;
            case fn_id::kDel:   ev.code = KeyCode::Delete; break;
            case fn_id::kUp:    ev.code = KeyCode::Up;     break;
            case fn_id::kDown:  ev.code = KeyCode::Down;   break;
            case fn_id::kLeft:  ev.code = KeyCode::Left;   break;
            case fn_id::kRight: ev.code = KeyCode::Right;  break;
            default:
                if (def.fnCode >= fn_id::kF1 && def.fnCode < fn_id::kF1 + 12) {
                    ev.code = KeyCode::Function;
                    ev.extra = static_cast<uint8_t>(def.fnCode - fn_id::kF1 + 1u);
                } else {
                    ev.code = KeyCode::RawOnly;
                }
                break;
        }
        queue_.push(ev);
        return;
    }

    switch (def.base) {
        case kKeyBs:
            ev.code = KeyCode::Back; // Allows smooth Back in menus; rawByte distinguishes BS vs Esc
            break;
        case kKeyTab:
            ev.code = KeyCode::Tab;
            break;
        case kKeyEnter:
            ev.code = KeyCode::Enter;
            break;
        case ' ':
            ev.code = KeyCode::Space;
            ev.ch = ' ';
            break;
        default: {
            const bool upper = isAlpha(def.base) ? (shiftHeld ^ caps) : shiftHeld;
            ev.code = KeyCode::Char;
            ev.ch = upper ? def.shifted : def.base;
            break;
        }
    }
    queue_.push(ev);
}

void Keyboard::pollRepeat(uint32_t nowMs) {
    if (!repeatActive_) return;
    if (!held_[repeatRow_][repeatCol_]) {
        repeatActive_ = false;
        return;
    }
    if (static_cast<int32_t>(nowMs - repeatNextMs_) >= 0) {
        repeatNextMs_ = nowMs + 75u;
        emitTranslated(repeatRow_, repeatCol_, KeyEventType::Repeat, repeatRaw_);
    }
}

void Keyboard::pollBtnG0(uint32_t nowMs) {
    const bool sample = (digitalRead(BoardPins::kBtnG0) == LOW);
    if (sample != g0LastSample_) {
        g0LastSample_ = sample;
        g0ChangeMs_ = nowMs;
    }
    if (sample != g0StablePressed_ && (nowMs - g0ChangeMs_) >= 25u) {
        g0StablePressed_ = sample;
        KeyEvent ev{};
        ev.code = KeyCode::Back;
        ev.type = sample ? KeyEventType::Press : KeyEventType::Release;
        ev.mods = mods_;
        ev.row = 0xFF;
        ev.col = 0xFF;
        ev.rawByte = 0xFE;
        queue_.push(ev);
    }
}

bool Keyboard::nextEvent(KeyEvent& out) {
    return queue_.pop(out);
}

} // namespace krax
