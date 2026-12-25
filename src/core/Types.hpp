#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

enum class Error : uint8_t {
    None = 0,
    InvalidArg,
    NotReady,
    NotFound,
    Timeout,
    BusError,
    NoSpace,
    CorruptData,
    Unsupported,
};

template <typename T>
struct Result {
    T value{};
    Error err = Error::None;

    constexpr bool ok() const { return err == Error::None; }
    static constexpr Result success(T v) { return Result{v, Error::None}; }
    static constexpr Result failure(Error e) { return Result{T{}, e}; }
};

// Order is also the Home shortcut number.
enum class Category : uint8_t {
    WiFi = 0,
    Ble,
    Remote,
    System,
    Signals,
    Addons,
    Count
};

struct CategoryInfo {
    Category id;
    const char* title;
    const char* shortDesc;
};

constexpr size_t kCategoryCount = static_cast<size_t>(Category::Count);

inline constexpr CategoryInfo kCategories[kCategoryCount] = {
    {Category::WiFi,    "WiFi",    "Scan 2.4 GHz"},
    {Category::Ble,     "BLE",     "Nearby LE"},
    {Category::Remote,  "Remote",  "USB / BT HID"},
    {Category::System,  "System",  "Power & tools"},
    {Category::Signals, "Signals", "IR remotes"},
    {Category::Addons,  "Add-ons", "KraxVM & USB"},
};

// Semantic tone for footer-morph feedback notifications
enum class ToastTone : uint8_t {
    Info = 0,
    Ok,
    Warn,
    Err,
};

constexpr const char* categoryTitle(Category c) {
    const size_t idx = static_cast<size_t>(c);
    return idx < kCategoryCount ? kCategories[idx].title : "?";
}

// Modifier bitmask for local keyboard events
namespace KeyMod {
constexpr uint8_t None  = 0x00;
constexpr uint8_t Shift = 0x01;
constexpr uint8_t Ctrl  = 0x02;
constexpr uint8_t Alt   = 0x04;
constexpr uint8_t Opt   = 0x08;
constexpr uint8_t Fn    = 0x10;
constexpr uint8_t Caps  = 0x20;
} // namespace KeyMod

// Logical key actions decoupled from TCA8418 hardware scan codes
enum class KeyCode : uint8_t {
    None = 0,
    Char,
    Up,
    Down,
    Left,
    Right,
    Enter,
    Back,      // Esc, Backspace, or BtnG0
    Delete,
    Tab,
    Space,
    Function,  // F1..F12 (stored in KeyEvent::extra)
    Home,
    RawOnly,   // Modifier or unmapped physical key (for KeyTester)
};

enum class KeyEventType : uint8_t {
    Press = 0,
    Repeat,
    Release,
};

struct KeyEvent {
    KeyCode code = KeyCode::None;
    KeyEventType type = KeyEventType::Press;
    char ch = 0;            // Printable ASCII when code == Char
    uint8_t mods = 0;       // KeyMod bitmask at event time
    uint8_t row = 0xFF;     // Logical 4x14 matrix row (0xFF for BtnG0)
    uint8_t col = 0xFF;     // Logical 4x14 matrix col
    uint8_t rawByte = 0;    // Original TCA8418 FIFO byte (or 0xFE for BtnG0)
    uint8_t extra = 0;      // F-key number (1..12) when code == Function

    constexpr bool isPressOrRepeat() const {
        return type == KeyEventType::Press || type == KeyEventType::Repeat;
    }

    // Translated by AppKernel::translateLegendNav according to config.keyLegendNav
    constexpr bool isUp() const {
        return isPressOrRepeat() && code == KeyCode::Up;
    }
    constexpr bool isDown() const {
        return isPressOrRepeat() && code == KeyCode::Down;
    }
    constexpr bool isLeft() const {
        return isPressOrRepeat() && code == KeyCode::Left;
    }
    constexpr bool isRight() const {
        return isPressOrRepeat() && code == KeyCode::Right;
    }
    constexpr bool isSelect() const {
        return isPressOrRepeat() && (code == KeyCode::Enter || code == KeyCode::Space);
    }
    constexpr bool isBack() const {
        return type == KeyEventType::Press && code == KeyCode::Back;
    }
};

// Dirty region bitmask to minimize SPI transfers and CPU wakeups
namespace Dirty {
constexpr uint8_t None      = 0x00;
constexpr uint8_t StatusBar = 0x01;
constexpr uint8_t Content   = 0x02;
constexpr uint8_t Footer    = 0x04;
constexpr uint8_t All       = StatusBar | Content | Footer;
} // namespace Dirty

} // namespace krax
