#include "HomeView.hpp"
#include "ui/Layout.hpp"
#include <cstdio>

namespace krax {
namespace {
using ui::BandPainter;
using ui::FontRole;
using ui::Layout;
using ui::Theme;

static_assert(HomeModel::kEdges[HomeModel::kLast] == Layout::kContentH);
constexpr int16_t kListY = 19, kListStep = 20, kRowH = 19;
constexpr int16_t kGridY = 19, kGridStep = 34, kTileH = 31;
static_assert(kGridY + ((kCategoryCount - 1) / 2) * kGridStep + kTileH <= Layout::kFooter.y);
static_assert(kListY + 4 * kListStep + kRowH <= Layout::kFooter.y);

const char* categoryTag(Category id) {
    switch (id) {
        case Category::WiFi:    return "6 tools";
        case Category::Ble:     return "3 tools";
        case Category::Remote:  return "USB / BT";
        case Category::System:  return "7 tools";
        case Category::Signals: return "IR ALL";
        case Category::Addons:  return "HW req";
        default:                return "";
    }
}

void drawByte(BandPainter& p, const Theme& t, uint8_t visibleRow) {
    // Byte, on a 70 px grid. Mirror the antennae, claws and feet.
    if (!p.intersects(38, 60)) return;
    const auto ink = t.accent;
    p.fillRect(38, 52, 34, 7, ink);
    p.fillRect(30, 59, 50, 18, ink);
    p.fillRect(38, 77, 34, 7, ink);
    const int16_t gaze = static_cast<int16_t>(visibleRow > 4 ? 4 : visibleRow);
    for (int side : {-1, 1}) {
        const auto block = [&](int dx, int y, int w, int h) {
            p.fillRect(55 + (side < 0 ? -dx - w : dx), y, w, h, ink);
        };
        block(10, 38, 7, 7);
        block(3, 45, 7, 7);
        block(24, 65, 11, 7);
        block(31, 58, 4, 7);
        block(24, 58, 4, 7);
        block(3, 84, 7, 7);
        block(3, 91, 14, 7);
        p.fillRect(52 + side * 10, 61 + gaze, 6, 8, t.onAccent);
    }
    p.fillRect(52, 74, 6, 3, t.onAccent);
}

// Style 0a: Krax Pet + vertically scrollable 5-row list
void drawKraxList(BandPainter& p, const Theme& t, uint8_t selected, uint8_t offset) {
    drawByte(p, t, static_cast<uint8_t>(selected >= offset ? selected - offset : 0));
    constexpr uint8_t kVis = 5;
    for (uint8_t v = 0; v < kVis; ++v) {
        const uint8_t i = static_cast<uint8_t>(offset + v);
        if (i >= kCategoryCount) break;
        const int16_t y = static_cast<int16_t>(kListY + v * kListStep);
        if (!p.intersects(y, kRowH)) continue;
        const bool active = i == selected;
        const char number[] = {static_cast<char>('1' + i), 0};
        if (active) {
            p.fillRoundRect(106, y, 124, kRowH, 7, t.accent);
            p.drawTextMidRight("→", 222, static_cast<int16_t>(y + 9), t.onAccent, FontRole::Title);
        }
        p.drawTextMidLeft(number, 114, static_cast<int16_t>(y + 9),
                          active ? t.onAccent : t.textSecondary, FontRole::Mono);
        p.drawTextMidLeft(kCategories[i].title, 130, static_cast<int16_t>(y + 9),
                          active ? t.onAccent : t.textPrimary, FontRole::Title);
        if (!active && kCategories[i].id == Category::Addons) {
            p.drawTextMidRight("HW", 222, static_cast<int16_t>(y + 9), t.warn, FontRole::Micro);
        }
    }
    ui::drawScrollbar(p, t, 234, kListY + 2, 95, kCategoryCount, kVis, offset);
}

// Style 0b: Krax balanced 2x3 Keycap Grid
void drawKraxGrid(BandPainter& p, const Theme& t, uint8_t selected) {
    const auto midpoint = [](uint16_t a, uint16_t b) -> uint16_t {
        constexpr uint16_t mask = 0xF7DE;
        return static_cast<uint16_t>(((a & mask) >> 1) + ((b & mask) >> 1));
    };
    const auto imprint = midpoint(t.accent, midpoint(t.accent, t.onAccent));
    for (uint8_t i = 0; i < kCategoryCount; ++i) {
        const int16_t y = static_cast<int16_t>(kGridY + (i / 2) * kGridStep);
        if (!p.intersects(y, kTileH)) continue;
        const int16_t x = static_cast<int16_t>(6 + (i % 2) * 116);
        const bool active = i == selected;
        const auto color = active ? t.onAccent : t.textPrimary;
        const char number[] = {static_cast<char>('1' + i), 0};
        p.fillRoundRect(x, y, 112, kTileH, 8, active ? t.accent : t.surface);
        if (active) ui::drawKraxMark(p, static_cast<int16_t>(x + 88), static_cast<int16_t>(y + 15), imprint, 1);
        ui::drawCategoryIcon(p, kCategories[i].id, static_cast<int16_t>(x + 15),
                             static_cast<int16_t>(y + 15), color, 1);
        p.drawTextMidLeft(kCategories[i].title, static_cast<int16_t>(x + 25),
                          static_cast<int16_t>(y + 15), color, FontRole::Title);
        p.drawTextMidRight(number, static_cast<int16_t>(x + 107), static_cast<int16_t>(y + 15),
                           active ? color : t.textSecondary, FontRole::Mono);
    }
}

// Style 1: Deck (Bento featured card + scrollable right mini-dock)
void drawDeck(BandPainter& p, const Theme& t, uint8_t selected, uint8_t offset) {
    const auto& cat = kCategories[selected];
    const ui::Rect hero{8, 22, 134, 92};
    ui::drawCard(p, t, hero, false, 10);
    p.fillRoundRect(hero.x + 12, hero.y + 10, 32, 32, 9, t.accentSoft);
    ui::drawCategoryIcon(p, cat.id, static_cast<int16_t>(hero.x + 28),
                         static_cast<int16_t>(hero.y + 26), t.accentBright, 1);
    const bool isAddon = cat.id == Category::Addons;
    ui::drawBadge(p, t, static_cast<int16_t>(hero.right() - 10), static_cast<int16_t>(hero.y + 20),
                  categoryTag(cat.id), isAddon ? t.bg : t.accentBright, isAddon ? t.warn : t.accentSoft);
    p.drawTextEllipsized(cat.title, static_cast<int16_t>(hero.x + 12), static_cast<int16_t>(hero.y + 57),
                         static_cast<int16_t>(hero.w - 24), t.textPrimary, FontRole::Hero);
    p.drawTextEllipsized(cat.shortDesc, static_cast<int16_t>(hero.x + 12), static_cast<int16_t>(hero.y + 79),
                         static_cast<int16_t>(hero.w - 24), t.textSecondary, FontRole::Micro);

    constexpr uint8_t kVis = 4;
    for (uint8_t v = 0; v < kVis; ++v) {
        const uint8_t i = static_cast<uint8_t>(offset + v);
        if (i >= kCategoryCount) break;
        const int16_t y = static_cast<int16_t>(22 + v * 23);
        if (!p.intersects(y, 20)) continue;
        const bool active = i == selected;
        const ui::Rect pill{148, y, 80, 20};
        p.fillRoundRect(pill, 6, active ? t.accent : t.surface);
        const char num[] = {static_cast<char>('1' + i), 0};
        p.drawTextMidLeft(num, static_cast<int16_t>(pill.x + 7), pill.midY(),
                          active ? t.onAccent : t.accentBright, FontRole::Mono);
        p.drawTextMidLeft(kCategories[i].title, static_cast<int16_t>(pill.x + 19), pill.midY(),
                          active ? t.onAccent : t.textSecondary,
                          active ? FontRole::Title : FontRole::Body);
    }
    ui::drawScrollbar(p, t, 233, 24, 86, kCategoryCount, kVis, offset);
}

// Style 2: Cyber (Monospace hacker terminal HUD with [OK]/[HW] tags)
void drawCyber(BandPainter& p, const Theme& t, uint8_t selected, uint8_t offset) {
    p.fillRect(Layout::kContent, t.bg);
    // Prompt header
    p.drawTextMidLeft("krax@s3:~$ ls /mod", 8, 25, t.accentBright, FontRole::Mono);
    p.fillRect(136, 21, 5, 8, t.ok);
    char idx[12];
    snprintf(idx, sizeof(idx), "%u/%u", static_cast<unsigned>(selected + 1),
             static_cast<unsigned>(kCategoryCount));
    p.drawTextMidRight(idx, 232, 25, t.textDim, FontRole::Mono);
    p.drawHLine(8, 33, 224, t.divider);

    constexpr uint8_t kVis = 4;
    for (uint8_t v = 0; v < kVis; ++v) {
        const uint8_t i = static_cast<uint8_t>(offset + v);
        if (i >= kCategoryCount) break;
        const int16_t y = static_cast<int16_t>(38 + v * 20);
        if (!p.intersects(y, 18)) continue;
        const bool active = i == selected;
        const auto& cat = kCategories[i];
        const bool hw = cat.id == Category::Addons;
        if (active) {
            p.fillRoundRect(6, y, 222, 18, 4, t.surfaceAlt);
            p.fillRect(6, y + 3, 2, 12, t.ok);
        }
        char row[24];
        snprintf(row, sizeof(row), "%s0%u %s", active ? "> " : "  ",
                 static_cast<unsigned>(i + 1), cat.title);
        p.drawTextMidLeft(row, 11, static_cast<int16_t>(y + 9),
                          active ? t.ok : t.textPrimary, FontRole::Mono);
        p.drawTextMidLeft(cat.shortDesc, 108, static_cast<int16_t>(y + 9),
                          active ? t.textPrimary : t.textDim, FontRole::Micro);
        p.drawTextMidRight(hw ? "[HW]" : "[OK]", 222, static_cast<int16_t>(y + 9),
                           hw ? t.warn : (active ? t.ok : t.accentBright), FontRole::Mono);
    }
    ui::drawScrollbar(p, t, 233, 39, 76, kCategoryCount, kVis, offset);
}

// Style 3a: Orbit (Concentric radar rings + centered hero showcase)
void drawOrbitHero(BandPainter& p, const Theme& t, uint8_t selected) {
    const int16_t cx = 120, cy = 56;
    p.drawCircle(cx, cy, 42, t.surface);
    p.drawCircle(cx, cy, 29, t.surfaceHi);
    p.drawArc(cx, cy, 42, 41, 210.0f, 330.0f, t.accentBright);
    p.fillCircle(cx, cy, 20, t.accentSoft);
    const auto& cat = kCategories[selected];
    ui::drawCategoryIcon(p, cat.id, cx, cy, t.accentBright, 2);

    p.drawTextMidLeft("<", 16, 62, t.textDim, FontRole::Hero);
    p.drawTextMidRight(">", 224, 62, t.textDim, FontRole::Hero);

    p.drawTextMidCentered(cat.title, cx, 89, t.textPrimary, FontRole::Title);
    p.drawTextMidCentered(cat.shortDesc, cx, 102,
                          cat.id == Category::Addons ? t.warn : t.textSecondary, FontRole::Micro);

    // 6 crisp pager dots at the bottom edge
    const int16_t startX = static_cast<int16_t>(cx - ((kCategoryCount - 1) * 10) / 2);
    for (uint8_t i = 0; i < kCategoryCount; ++i) {
        const bool active = i == selected;
        const int16_t dx = static_cast<int16_t>(startX + i * 10);
        if (active) p.fillRoundRect(static_cast<int16_t>(dx - 4), 113, 8, 3, 1, t.accentBright);
        else p.fillCircle(dx, 114, 1, t.textDim);
    }
}

// Style 3b: Orbit scrolled drawer (compact 4-row vertical list)
void drawOrbitDrawer(BandPainter& p, const Theme& t, uint8_t selected, uint8_t offset) {
    p.drawTextMidLeft("All modules", 10, 25, t.textSecondary, FontRole::Micro);
    p.drawTextMidRight("↑ Orbit", 230, 25, t.accentBright, FontRole::Micro);
    constexpr uint8_t kVis = 4;
    for (uint8_t v = 0; v < kVis; ++v) {
        const uint8_t i = static_cast<uint8_t>(offset + v);
        if (i >= kCategoryCount) break;
        const int16_t y = static_cast<int16_t>(34 + v * 21);
        if (!p.intersects(y, 19)) continue;
        const bool sel = i == selected;
        const auto& cat = kCategories[i];
        const ui::Rect r{6, y, 222, 19};
        ui::drawListRow(p, t, r, cat.title, categoryTag(cat.id),
                        cat.id == Category::Addons ? t.warn : t.accentBright, sel, true, 12);
    }
    ui::drawScrollbar(p, t, 233, 35, 81, kCategoryCount, kVis, offset);
}
} // namespace

void HomeView::paint(ui::DirtyCanvas& canvas, const ui::Theme& t, uint32_t now, bool force) {
    const auto change = model_.take(now, force);
    const uint8_t s = model_.style();
    const uint8_t off = model_.scrollOffset();
    const uint8_t sel = selected();

    const auto paintBand = [&](int16_t y0, int16_t y1) {
        canvas.renderBands(y0, y1, t.bg, [&](BandPainter& p) {
            if (s == 1) drawDeck(p, t, sel, off);
            else if (s == 2) drawCyber(p, t, sel, off);
            else if (s == 3) {
                if (expanded()) drawOrbitDrawer(p, t, sel, off);
                else drawOrbitHero(p, t, sel);
            } else {
                if (expanded()) drawKraxGrid(p, t, sel);
                else drawKraxList(p, t, sel, off);
            }
        });
    };

    if (!change.selectionOnly || s != 0) {
        paintBand(static_cast<int16_t>(Layout::kContentY + change.from),
                  static_cast<int16_t>(Layout::kContentY + change.to));
        return;
    }

    // Partial fast-path redraw for Krax style (eyes + affected rows only)
    if (expanded()) {
        for (size_t row = 0; row < (kCategoryCount + 1) / 2; ++row) {
            if (row != change.previous / 2 && row != sel / 2) continue;
            const int16_t y = static_cast<int16_t>(kGridY + row * kGridStep);
            paintBand(y, static_cast<int16_t>(y + kTileH));
        }
    } else {
        paintBand(Layout::kContentY, static_cast<int16_t>(Layout::kContentY + Layout::kContentH));
    }
}

const ui::KeyHint* HomeView::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint scrollHints[] = {{"↑↓", "Scroll"}, {"V", "UI"}, {"Ent", "Open"}};
    static constexpr ui::KeyHint gridHints[] = {{"Esc", "List"}, {"1-6", "Open"}, {"V", "UI"}};
    static constexpr ui::KeyHint orbitHints[] = {{"↓", "List"}, {"V", "UI"}, {"Ent", "Open"}};
    outCount = 3;
    if (model_.style() == 0 && model_.expanded()) return gridHints;
    if (model_.style() == 3 && !model_.expanded()) return orbitHints;
    return scrollHints;
}
} // namespace krax
