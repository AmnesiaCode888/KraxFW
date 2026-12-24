#pragma once

#include "core/NavModel.hpp"
#include "core/Types.hpp"
#include "ui/DirtyCanvas.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"
#include <cstdint>

namespace krax {

// Displays the list of modules registered under the active Category.
class CategoryView {
public:
    void enter(Category cat, uint16_t savedCursor = 0);
    Category category() const { return category_; }
    uint16_t selected() const { return list_.selected; }

    // Returns true when visual redraw is needed.
    // Sets outLaunchModuleIdx to a valid registry index when user opens a module.
    bool handleInput(const KeyEvent& ev, bool& outBack, size_t& outLaunchModuleIdx);
    void render(ui::BandPainter& p, const ui::Theme& t) const;
    const ui::KeyHint* footerHints(size_t& outCount) const;

private:
    Category category_ = Category::System;
    ListWindow list_{};
};

} // namespace krax
