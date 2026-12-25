#pragma once

#include "core/Types.hpp"
#include "ui/Components.hpp"
#include "ui/DirtyCanvas.hpp"
#include "ui/InputAction.hpp"
#include "ui/Theme.hpp"
#include "ui/UiProfile.hpp"
#include "ui/Widgets.hpp"
#include <cstdint>

namespace krax {

// Displays the list of modules registered under the active Category using ui::ListView.
class CategoryView {
public:
    void enter(Category cat, uint16_t savedCursor = 0);
    Category category() const { return category_; }
    uint16_t selected() const { return list_.selected(); }

    bool handleInput(const KeyEvent& ev, bool& outBack, size_t& outLaunchModuleIdx);
    void animate(uint32_t now) { list_.pulse(now); }
    bool advance(uint32_t now) { return list_.advance(now); }
    ui::Rect selectedRow() const { return list_.selectedRowRect(ui::kCardputerProfile); }
    void render(ui::BandPainter& p, const ui::Theme& t) const;
    const ui::KeyHint* footerHints(size_t& outCount) const;

private:
    static ui::ListItem provideItem(const void* ctx, uint16_t index);

    Category category_ = Category::System;
    ui::ListView list_{};
};

} // namespace krax
