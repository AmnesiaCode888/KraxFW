#include "CategoryView.hpp"
#include "modules/ModuleRegistry.hpp"
#include "ui/Layout.hpp"

namespace krax {

void CategoryView::enter(Category cat, uint16_t savedCursor) {
    category_ = cat;
    const size_t count = ModuleRegistry::countInCategory(cat, true);
    list_.selected = savedCursor;
    list_.scrollOffset = 0;
    const uint16_t visible = (cat == Category::WiFi || cat == Category::Signals) ? 4 : 5;
    list_.configure(static_cast<uint16_t>(count), visible);
}

bool CategoryView::handleInput(const KeyEvent& ev, bool& outBack, size_t& outLaunchModuleIdx) {
    outBack = false;
    outLaunchModuleIdx = ModuleRegistry::totalCount();

    if (ev.isBack()) {
        outBack = true;
        return false;
    }

    if (!ev.isPressOrRepeat()) return false;
    if ((category_ == Category::WiFi || category_ == Category::Signals) && ev.type == KeyEventType::Repeat &&
        (ev.isSelect() || ev.code == KeyCode::Char)) return false;

    // Instant 1..5 launch of visible items
    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '5') {
        const uint16_t visIdx = static_cast<uint16_t>(ev.ch - '1');
        const uint16_t ord = static_cast<uint16_t>(list_.scrollOffset + visIdx);
        if (ord < list_.count) {
            list_.selected = ord;
            outLaunchModuleIdx = ModuleRegistry::findByCategory(category_, ord);
            return true;
        }
    }

    if (ev.code == KeyCode::Up || ev.code == KeyCode::Left) {
        return list_.move(-1, true);
    }
    if (ev.code == KeyCode::Down || ev.code == KeyCode::Right || ev.code == KeyCode::Tab) {
        return list_.move(1, true);
    }

    if (ev.code == KeyCode::Enter || ev.code == KeyCode::Space) {
        if (list_.count > 0) {
            outLaunchModuleIdx = ModuleRegistry::findByCategory(category_, list_.selected);
        }
        return false;
    }

    return false;
}

void CategoryView::render(ui::BandPainter& p, const ui::Theme& t) const {
    if (list_.count == 0) {
        ui::drawEmptyState(p, t, "No modules", "Nothing registered here", true, category_);
        return;
    }

    const int16_t startY = ui::Layout::kContentY + 3; // 19
    const int16_t rowH = 19;
    const int16_t gap = 1;
    const bool showScroll = list_.count > list_.visibleRows;
    const int16_t rowW = static_cast<int16_t>(ui::Layout::kW - (showScroll ? 16 : 12));

    for (uint16_t v = 0; v < list_.visibleRows; ++v) {
        const uint16_t ord = static_cast<uint16_t>(list_.scrollOffset + v);
        if (ord >= list_.count) break;
        const size_t regIdx = ModuleRegistry::findByCategory(category_, ord);
        const auto* entry = ModuleRegistry::entryAt(regIdx);
        if (!entry) continue;

        const bool sel = (ord == list_.selected);
        if (category_ == Category::WiFi || category_ == Category::Signals) {
            const int y = startY + v * 25;
            if (!p.intersects(y, 23)) continue;
            if (sel) p.fillRoundRect(5, y, 230, 23, 7, t.accent);
            const char number[] = {static_cast<char>('1' + v), 0};
            p.drawTextMidCentered(number, 19, y + 11, sel ? t.onAccent : t.accentBright, ui::FontRole::Title);
            p.drawTextMidLeft(entry->desc.title, 36, y + 11, sel ? t.onAccent : t.textPrimary,
                              sel ? ui::FontRole::Title : ui::FontRole::Body);
            p.drawTextMidRight(entry->desc.badge, 224, y + 11, sel ? t.onAccent : t.textSecondary, ui::FontRole::Micro);
            continue;
        }
        const ui::Rect r{6, static_cast<int16_t>(startY + v * (rowH + gap)), rowW, rowH};
        ui::drawListRow(p, t, r, entry->desc.title, entry->desc.badge,
                        sel ? t.accentBright : t.textDim, sel, true, 10);
    }

    if (showScroll) {
        ui::drawScrollbar(p, t, ui::Layout::kW - 6, static_cast<int16_t>(startY + 2), 95,
                          list_.count, list_.visibleRows, list_.scrollOffset);
    }
}

const ui::KeyHint* CategoryView::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint threeHints[] = {
        {"1-3", "Run"}, {"Ent", "Open"}, {"Esc", "Back"}
    };
    static constexpr ui::KeyHint fourHints[] = {
        {"1-4", "Run"}, {"Ent", "Open"}, {"Esc", "Back"}
    };
    static constexpr ui::KeyHint kHints[] = {
        {"1-5", "Run"}, {"Ent", "Open"}, {"Esc", "Back"}
    };
    outCount = 3;
    if (list_.count == 3) return threeHints;
    return list_.count == 4 ? fourHints : kHints;
}

} // namespace krax
