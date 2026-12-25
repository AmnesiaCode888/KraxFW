#include "CategoryView.hpp"
#include "modules/ModuleRegistry.hpp"

namespace krax {

void CategoryView::enter(Category cat, uint16_t savedCursor) {
    category_ = cat;
    const size_t count = ModuleRegistry::countInCategory(cat, true);
    const uint16_t visible = count <= 4 ? 4 : ui::kCardputerProfile.visibleRows;
    list_.configure(static_cast<uint16_t>(count), visible, savedCursor);
}

bool CategoryView::handleInput(const KeyEvent& ev, bool& outBack, size_t& outLaunchModuleIdx) {
    outLaunchModuleIdx = ModuleRegistry::totalCount();
    const ui::InputAction action = ui::InputAction::fromKeyEvent(ev, false);
    uint16_t activated = 0xFFFF;
    const bool changed = list_.handleAction(action, activated, outBack);
    if (activated != 0xFFFF) {
        outLaunchModuleIdx = ModuleRegistry::findByCategory(category_, activated);
    }
    return changed;
}

ui::ListItem CategoryView::provideItem(const void* ctx, uint16_t index) {
    const auto* self = static_cast<const CategoryView*>(ctx);
    const size_t regIdx = ModuleRegistry::findByCategory(self->category_, index);
    const auto* entry = ModuleRegistry::entryAt(regIdx);
    if (!entry) return ui::ListItem{};
    return ui::ListItem{
        entry->desc.title,
        entry->desc.badge,
        entry->desc.icon,
        true,
        false,
        0,
    };
}

void CategoryView::render(ui::BandPainter& p, const ui::Theme& t) const {
    list_.draw(p, t, ui::kCardputerProfile, &CategoryView::provideItem, this,
               "No modules", "Nothing registered here");
}

const ui::KeyHint* CategoryView::footerHints(size_t& outCount) const {
    return list_.footerHints(outCount);
}

} // namespace krax
