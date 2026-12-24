#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

// Fixed-depth scrollable list model used by both menus and views (zero heap, host-testable)
struct ListWindow {
    uint16_t count = 0;
    uint16_t selected = 0;
    uint16_t scrollOffset = 0;
    uint16_t visibleRows = 4;

    void configure(uint16_t itemCount, uint16_t visRows) {
        count = itemCount;
        visibleRows = visRows > 0 ? visRows : 1;
        if (count == 0) {
            selected = 0;
            scrollOffset = 0;
        } else if (selected >= count) {
            selected = count - 1;
        }
        clampScroll();
    }

    bool move(int16_t delta, bool wrap = true) {
        if (count <= 1 || delta == 0) return false;
        const int32_t oldSel = selected;
        int32_t next = oldSel + delta;
        if (wrap) {
            next %= static_cast<int32_t>(count);
            if (next < 0) next += count;
        } else {
            if (next < 0) next = 0;
            if (next >= count) next = count - 1;
        }
        if (next == oldSel) return false;
        selected = static_cast<uint16_t>(next);
        clampScroll();
        return true;
    }

    void clampScroll() {
        if (selected < scrollOffset) {
            scrollOffset = selected;
        } else if (selected >= scrollOffset + visibleRows) {
            scrollOffset = static_cast<uint16_t>(selected - visibleRows + 1);
        }
        if (count <= visibleRows) {
            scrollOffset = 0;
        } else if (scrollOffset > count - visibleRows) {
            scrollOffset = static_cast<uint16_t>(count - visibleRows);
        }
    }
};

// Zero-heap 2D grid navigation model for Home and Remote Action Deck
struct GridNav {
    uint8_t cols = 2;
    uint8_t count = 4;
    uint8_t selected = 0;

    void configure(uint8_t numCols, uint8_t itemCount, uint8_t initial = 0) {
        cols = numCols > 0 ? numCols : 1;
        count = itemCount;
        selected = (count > 0 && initial < count) ? initial : 0;
    }

    bool select(uint8_t idx) {
        if (idx >= count || idx == selected) return false;
        selected = idx;
        return true;
    }

    bool move(int8_t dx, int8_t dy) {
        if (count <= 1) return false;
        const uint8_t old = selected;
        if (dx != 0) {
            int32_t next = static_cast<int32_t>(selected) + dx;
            next %= static_cast<int32_t>(count);
            if (next < 0) next += count;
            selected = static_cast<uint8_t>(next);
        }
        if (dy != 0) {
            const int16_t next = static_cast<int16_t>(selected) + static_cast<int16_t>(dy) * cols;
            if (next >= 0 && next < count) {
                selected = static_cast<uint8_t>(next);
            } else if (next < 0) {
                const uint8_t col = static_cast<uint8_t>(selected % cols);
                uint8_t last = static_cast<uint8_t>(((count - 1u) / cols) * cols + col);
                if (last >= count && last >= cols) {
                    last = static_cast<uint8_t>(last - cols);
                }
                selected = last;
            } else {
                selected = static_cast<uint8_t>(selected % cols);
            }
        }
        return selected != old;
    }
};

// Lightweight fixed-depth view stack for Home -> Category -> Module navigation
enum class ScreenKind : uint8_t {
    Home = 0,
    Category,
    Module,
};

struct NavEntry {
    ScreenKind kind = ScreenKind::Home;
    uint8_t index = 0;      // Category index or module registry index
    uint16_t savedCursor = 0;
};

template <size_t MaxDepth = 6>
class NavStack {
public:
    bool push(const NavEntry& entry) {
        if (depth_ >= MaxDepth) return false;
        items_[depth_++] = entry;
        return true;
    }

    bool pop(NavEntry& out) {
        if (depth_ == 0) return false;
        out = items_[--depth_];
        return true;
    }

    NavEntry* top() {
        return depth_ > 0 ? &items_[depth_ - 1] : nullptr;
    }

    const NavEntry* top() const {
        return depth_ > 0 ? &items_[depth_ - 1] : nullptr;
    }

    size_t depth() const { return depth_; }
    void clear() { depth_ = 0; }

private:
    NavEntry items_[MaxDepth]{};
    size_t depth_ = 0;
};

} // namespace krax
