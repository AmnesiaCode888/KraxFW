#pragma once

#include "core/HomeModel.hpp"
#include "core/Types.hpp"
#include "ui/DirtyCanvas.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"
#include <cstdint>

namespace krax {

// Four borderless Home interfaces (Krax, Deck, Cyber, Orbit) sharing one scrollable cursor.
class HomeView {
public:
    void setSelected(uint8_t idx) { model_.restore(idx); }
    void setStyle(uint8_t style) { model_.setStyle(style); }
    uint8_t selected() const { return model_.selected(); }
    uint8_t style() const { return model_.style(); }
    bool expanded() const { return model_.expanded(); }
    bool due(uint32_t now) const { return model_.due(now); }
    bool handleInput(const KeyEvent& ev, uint32_t now) { return model_.input(ev, now); }
    void paint(ui::DirtyCanvas& canvas, const ui::Theme& t, uint32_t now, bool force);
    const ui::KeyHint* footerHints(size_t& outCount) const;

private:
    HomeModel model_{};
};

} // namespace krax
