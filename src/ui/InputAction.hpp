#pragma once

#include "core/Types.hpp"
#include <cstdint>

namespace krax::ui {

// Semantic navigation/control actions decoupled from any physical keyboard or rotary encoder.
enum class ActionKind : uint8_t {
    None = 0,
    Up,
    Down,
    Left,
    Right,
    Select,
    Back,
    Action,   // Secondary action / Tab / quick toggle
    Shortcut, // Numeric shortcut 1..9 (0 = 10)
    Delete,
    Char,
};

struct InputAction {
    ActionKind kind = ActionKind::None;
    bool pressed = true;   // true on Press or Repeat
    bool repeat = false;   // true when auto-repeating while held
    char ch = 0;           // Printable ASCII when kind == Char
    uint8_t index = 0;     // 0-based shortcut index (1 -> 0, 2 -> 1, ...)
    uint8_t mods = 0;      // KeyMod bitmask
    const KeyEvent* raw = nullptr; // Optional pointer to original KeyEvent (for legacy/raw screens)

    constexpr bool isPress() const { return pressed && !repeat; }
    constexpr bool isPressOrRepeat() const { return pressed; }

    constexpr bool isUp() const { return pressed && kind == ActionKind::Up; }
    constexpr bool isDown() const { return pressed && kind == ActionKind::Down; }
    constexpr bool isLeft() const { return pressed && kind == ActionKind::Left; }
    constexpr bool isRight() const { return pressed && kind == ActionKind::Right; }
    constexpr bool isSelect() const { return pressed && kind == ActionKind::Select; }
    constexpr bool isBack() const { return pressed && !repeat && kind == ActionKind::Back; }
    constexpr bool isAction() const { return pressed && kind == ActionKind::Action; }
    constexpr bool isShortcut() const { return pressed && !repeat && kind == ActionKind::Shortcut; }
    constexpr bool isDelete() const { return pressed && kind == ActionKind::Delete; }

    static constexpr InputAction fromKeyEvent(const KeyEvent& ev, bool allowLegendNav = true) {
        InputAction a{};
        a.pressed = ev.isPressOrRepeat();
        a.repeat = (ev.type == KeyEventType::Repeat);
        a.mods = ev.mods;
        a.raw = &ev;

        KeyCode code = ev.code;
        if (allowLegendNav && code == KeyCode::Char) {
            switch (ev.ch) {
                case ';': code = KeyCode::Up; break;
                case '.': code = KeyCode::Down; break;
                case ',': code = KeyCode::Left; break;
                case '/': code = KeyCode::Right; break;
                default: break;
            }
        }

        switch (code) {
            case KeyCode::Up:    a.kind = ActionKind::Up; break;
            case KeyCode::Down:  a.kind = ActionKind::Down; break;
            case KeyCode::Left:  a.kind = ActionKind::Left; break;
            case KeyCode::Right: a.kind = ActionKind::Right; break;
            case KeyCode::Enter:
            case KeyCode::Space: a.kind = ActionKind::Select; break;
            case KeyCode::Back:  a.kind = ActionKind::Back; break;
            case KeyCode::Tab:   a.kind = ActionKind::Action; break;
            case KeyCode::Delete:a.kind = ActionKind::Delete; break;
            case KeyCode::Char:
                a.ch = ev.ch;
                if (ev.ch >= '1' && ev.ch <= '9') {
                    a.kind = ActionKind::Shortcut;
                    a.index = static_cast<uint8_t>(ev.ch - '1');
                } else if (ev.ch == '0') {
                    a.kind = ActionKind::Shortcut;
                    a.index = 9;
                } else {
                    a.kind = ActionKind::Char;
                }
                break;
            default:
                a.kind = ActionKind::None;
                break;
        }
        return a;
    }
};

} // namespace krax::ui
