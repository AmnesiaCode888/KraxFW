#pragma once

#include "core/HomeModel.hpp"
#include "core/AnimMath.hpp"
#include "core/Types.hpp"
#include "ui/DirtyCanvas.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"
#include <cstdint>

namespace krax {

struct HomeStatus {
    bool usbConnected = false;
    bool btConnected = false;
    uint8_t batteryPct = 100;
    bool charging = false;
};

// Four cohesive Home interfaces (Krax, Deck, Imprint, Eclipse) sharing one cursor.
class HomeView {
public:
    void setSelected(uint8_t idx) { model_.restore(idx); reaction_ = {}; }
    void setStyle(uint8_t style) { model_.setStyle(style); reaction_ = {}; }
    uint8_t selected() const { return model_.selected(); }
    uint8_t style() const { return model_.style(); }
    bool expanded() const { return model_.expanded(); }
    bool due(uint32_t now) {
        reactionDue_ = reaction_.advance(now);
        return model_.due(now) || reactionDue_;
    }
    bool handleInput(const KeyEvent& ev, uint32_t now) {
        const auto old = selected();
        const bool open = model_.input(ev, now);
        if (expanded() || open) reaction_ = {};
        else if (old != selected()) reaction_.start(now);
        return open;
    }
    void paint(ui::DirtyCanvas& canvas, const ui::Theme& t, uint32_t now, bool force,
               const HomeStatus& status = {});
    const ui::KeyHint* footerHints(size_t& outCount) const;

private:
    HomeModel model_{};
    ActionPulse reaction_{};
    bool reactionDue_ = false;
};

} // namespace krax
