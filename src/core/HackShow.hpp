#pragma once
#include <cstdint>

namespace krax::remote {

// Animation clock shared by the four on-device scenes. The optional browser
// companion understands just four scene digits, pause/resume and reset.
struct HackShow {
    static constexpr uint32_t duration = 8000;
    static constexpr const char* names[] = {"HACKED x100", "Code rain", "Vault", "Signal"};
    enum class State : uint8_t { Menu, Playing, Paused, Done };
    State state = State::Menu;
    uint8_t scene = 0;
    bool browser = false;
    uint32_t started = 0;
    uint32_t elapsed = 0;

    uint8_t percent() const { return elapsed / (duration / 100); }
    bool update(uint32_t now) {
        if (state != State::Playing) return false;
        const auto age = now - started;
        if (age >= duration) {
            state = State::Done;
            elapsed = duration;
        } else if (age - elapsed >= 65) {
            elapsed = age;
        } else return false;
        return true;
    }
    void play(uint8_t index, uint32_t now) {
        if (index >= 4) return;
        scene = index;
        started = now;
        elapsed = 0;
        state = State::Playing;
    }
    void pause(uint32_t now) {
        if (state == State::Paused) {
            started = now - elapsed;
            state = State::Playing;
        } else if (state == State::Playing) {
            update(now);
            if (state == State::Playing) state = State::Paused;
        }
    }
};

} // namespace krax::remote
