#pragma once

#include "I2cBus.hpp"
#include "core/RingBuffer.hpp"
#include "core/Types.hpp"
#include <cstdint>

namespace krax {

// Direct, zero-heap driver for Cardputer-Adv TCA8418 I2C keypad scanner + BtnG0.
// Uses the exact verified 7x8 -> 4x14 coordinate remap from m5stack/M5Cardputer.
class Keyboard {
public:
    bool begin(I2cBus& bus);
    void poll(uint32_t nowMs);

    bool nextEvent(KeyEvent& out);
    bool isReady() const { return ready_; }
    uint8_t modifiers() const { return mods_; }
    uint8_t heldCount() const { return heldCount_; }
    uint32_t overflowCount() const { return overflowCount_; }
    uint32_t busErrorCount() const { return busErrorCount_; }

    static constexpr uint8_t kRows = 4;
    static constexpr uint8_t kCols = 14;

private:
    static void IRAM_ATTR isrHandler(void* arg);

    bool configureTca();
    void processFifoByte(uint8_t raw, uint32_t nowMs);
    void handleMatrixEdge(uint8_t row, uint8_t col, bool pressed, uint8_t rawByte, uint32_t nowMs);
    void emitTranslated(uint8_t row, uint8_t col, KeyEventType type, uint8_t rawByte);
    void updateModifiers();
    void pollBtnG0(uint32_t nowMs);
    void pollRepeat(uint32_t nowMs);

    I2cBus* bus_ = nullptr;
    bool ready_ = false;
    volatile bool irqFlag_ = false;

    bool held_[kRows][kCols]{};
    uint8_t heldCount_ = 0;
    uint8_t mods_ = 0;
    bool capsLock_ = false;

    // Repeat state for single held non-modifier key
    bool repeatActive_ = false;
    uint8_t repeatRow_ = 0;
    uint8_t repeatCol_ = 0;
    uint8_t repeatRaw_ = 0;
    uint32_t repeatNextMs_ = 0;

    // Debounced BtnG0 state
    bool g0StablePressed_ = false;
    bool g0LastSample_ = false;
    uint32_t g0ChangeMs_ = 0;

    // I2C fault backoff when INT is stuck low
    uint32_t backoffUntilMs_ = 0;
    uint32_t busErrorCount_ = 0;
    uint32_t overflowCount_ = 0;
    RingBuffer<KeyEvent, 16> queue_;
};

} // namespace krax
