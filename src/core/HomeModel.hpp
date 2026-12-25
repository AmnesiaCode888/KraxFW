#pragma once

#include "NavModel.hpp"
#include "Types.hpp"

namespace krax {

// Shared Home cursor, vertical scroll state, and reveal transition for all 4 Home interfaces.
class HomeModel {
public:
    static constexpr uint8_t kEdges[] = {0, 9, 24, 43, 63, 82, 97, 106};
    static constexpr uint8_t kLast = sizeof(kEdges) / sizeof(kEdges[0]) - 1;
    static constexpr uint32_t kStepMs = 16;
    static constexpr uint8_t kStyleCount = 4;
    static constexpr const char* kStyleNames[kStyleCount] = {"Krax", "Deck", "Imprint", "Eclipse"};

    struct Change {
        uint8_t from, to; // Changed scanlines, relative to content, end exclusive.
        uint8_t previous;
        bool selectionOnly;
    };

    uint8_t selected() const { return nav_.selected; }
    uint8_t style() const { return style_; }
    bool expanded() const { return expanded_; }
    uint8_t visibleRows() const {
        return style_ == 0 && !expanded_ ? 5 : 4;
    }
    uint8_t scrollOffset() const { return scrollOffset_; }

    void setStyle(uint8_t s) {
        const uint8_t next = s < kStyleCount ? s : 0;
        if (next == style_) return;
        style_ = next;
        expanded_ = false;
        step_ = 0;
        painted_ = 0xFF; // force full redraw
        syncScroll();
    }

    void restore(uint8_t i) {
        nav_.configure(2, static_cast<uint8_t>(kCategoryCount), i);
        syncScroll();
        painted_ = selected();
        step_ = target();
    }

    // True means launch the selected category now.
    bool input(const KeyEvent& e, uint32_t now) {
        if (!e.isPressOrRepeat()) return false;
        if (e.code == KeyCode::Char && e.ch >= '1' && e.ch < '1' + static_cast<int>(kCategoryCount)) {
            if (e.type != KeyEventType::Press) return false;
            nav_.select(static_cast<uint8_t>(e.ch - '1'));
            syncScroll();
            return true;
        }
        if (e.isSelect()) return e.type == KeyEventType::Press;
        // Ignore held Up/Down repeats while a grid/drawer reveal transition is running.
        if (e.type == KeyEventType::Repeat && (style_ == 0 || style_ == 3) &&
            step_ != target() && (e.isDown() || e.isUp())) {
            return false;
        }

        // Shortcut G toggles the keycap grid in Krax mode or drawer in Orbit mode.
        if (e.type == KeyEventType::Press && e.code == KeyCode::Char && (e.ch == 'g' || e.ch == 'G')) {
            if (style_ == 0 || style_ == 3) {
                expanded_ = !expanded_;
                lastStep_ = now;
                syncScroll();
                return false;
            }
        }

        const bool hasReveal = (style_ == 0 || style_ == 3);
        if (hasReveal && expanded_) {
            if (e.isBack() || (e.type == KeyEventType::Press && e.isUp() && selected() < (style_ == 0 ? 2 : 1))) {
                expanded_ = false;
                lastStep_ = now;
                syncScroll();
                return false;
            }
            if (style_ == 0) {
                // Symmetrical 2x3 keycap grid navigation
                if (e.isLeft()) nav_.move(-1, 0);
                else if (e.isRight() || e.code == KeyCode::Tab) nav_.move(1, 0);
                else if (e.isUp()) nav_.move(0, -1);
                else if (e.isDown()) nav_.move(0, 1);
            } else {
                // Orbit scrollable drawer list
                if (e.isUp() || e.isLeft()) stepItem(-1);
                else if (e.isDown() || e.isRight() || e.code == KeyCode::Tab) stepItem(1);
            }
            syncScroll();
            return false;
        }

        if (style_ == 3 && !expanded_) {
            // Orbit hero carousel: Left/Right rotates, Down opens the scrollable list drawer.
            if (e.isDown() && e.type == KeyEventType::Press) {
                expanded_ = true;
                lastStep_ = now;
                syncScroll();
            } else if (e.isLeft() || e.isUp()) {
                stepItem(-1);
            } else if (e.isRight() || e.code == KeyCode::Tab) {
                stepItem(1);
            }
            syncScroll();
            return false;
        }

        // Scrollable list (Krax list, Deck dock, Cyber HUD):
        // Down scrolls down through every item; in Krax, Down past the last item reveals the 2x3 grid.
        if (e.isDown()) {
            if (style_ == 0 && selected() + 1 >= kCategoryCount) {
                if (e.type == KeyEventType::Press) {
                    expanded_ = true;
                    lastStep_ = now;
                }
            } else {
                stepItem(1);
            }
        } else if (e.isUp()) {
            stepItem(-1);
        } else if (e.isLeft()) {
            stepItem(-1);
        } else if (e.isRight() || e.code == KeyCode::Tab) {
            stepItem(1);
        }
        syncScroll();
        return false;
    }

    bool due(uint32_t now) const {
        return painted_ != selected() ||
               (step_ != target() && now - lastStep_ >= kStepMs);
    }

    Change take(uint32_t now, bool force) {
        const uint8_t previous = painted_;
        painted_ = selected();
        if (force || previous == 0xFF || previous != selected()) {
            const bool partial = !force && previous != 0xFF && step_ == target() && style_ == 0;
            step_ = target();
            return {0, kEdges[kLast], previous == 0xFF ? selected() : previous, partial};
        }
        const uint32_t ticks = (now - lastStep_) / kStepMs;
        const uint8_t old = step_;
        if (expanded_) {
            step_ = ticks >= static_cast<uint32_t>(kLast - step_) ? kLast : static_cast<uint8_t>(step_ + ticks);
        } else {
            step_ = ticks >= step_ ? 0 : static_cast<uint8_t>(step_ - ticks);
        }
        lastStep_ += ticks * kStepMs;
        return {kEdges[old < step_ ? old : step_], kEdges[old < step_ ? step_ : old], previous, false};
    }

private:
    static_assert(kCategoryCount == 6, "Six home categories (3x2 grid / scrollable list)");

    uint8_t target() const { return (style_ == 0 || style_ == 3) && expanded_ ? kLast : 0; }

    void stepItem(int8_t delta) {
        const int next = (static_cast<int>(nav_.selected) + delta + static_cast<int>(kCategoryCount))
                         % static_cast<int>(kCategoryCount);
        nav_.select(static_cast<uint8_t>(next));
    }

    void syncScroll() {
        const uint8_t vis = visibleRows();
        if (selected() < scrollOffset_) {
            scrollOffset_ = selected();
        } else if (selected() >= scrollOffset_ + vis) {
            scrollOffset_ = static_cast<uint8_t>(selected() - vis + 1);
        }
        const uint8_t maxOff = kCategoryCount > vis ? static_cast<uint8_t>(kCategoryCount - vis) : 0;
        if (scrollOffset_ > maxOff) scrollOffset_ = maxOff;
    }

    GridNav nav_{2, static_cast<uint8_t>(kCategoryCount), 0};
    uint8_t style_ = 0;
    uint8_t scrollOffset_ = 0;
    uint8_t painted_ = 0;
    uint8_t step_ = 0;
    bool expanded_ = false;
    uint32_t lastStep_ = 0;
};

} // namespace krax
