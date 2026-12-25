#include "HomeView.hpp"
#include "modules/ModuleRegistry.hpp"
#include "ui/Layout.hpp"
#include <cstdio>

namespace krax {
namespace {
using ui::BandPainter;
using ui::FontRole;
using ui::Layout;
using ui::Theme;

static_assert(HomeModel::kEdges[HomeModel::kLast] == Layout::kContentH);
constexpr int16_t kListY = Layout::kPanel.y, kListStep = 20, kRowH = Layout::kRowH;
constexpr int16_t kGridY = 20, kGridStep = 34, kTileH = 30;
static_assert(kGridY + ((kCategoryCount - 1) / 2) * kGridStep + kTileH <= Layout::kFooter.y);
static_assert(kListY + 4 * kListStep + kRowH <= Layout::kFooter.y);

uint16_t midpoint565(uint16_t a, uint16_t b) {
    constexpr uint16_t mask = 0xF7DE;
    return static_cast<uint16_t>(((a & mask) >> 1) + ((b & mask) >> 1));
}

void formatCategoryTag(Category id, const HomeStatus& st, char* out, size_t maxLen) {
    if (id == Category::Remote) {
        if (st.btConnected) snprintf(out, maxLen, "BT ON");
        else if (st.usbConnected) snprintf(out, maxLen, "USB ON");
        else snprintf(out, maxLen, "USB / BT");
        return;
    }
    if (id == Category::Addons) {
        snprintf(out, maxLen, "KraxVM / USB");
        return;
    }
    const size_t n = ModuleRegistry::countInCategory(id, true);
    snprintf(out, maxLen, "%u %s", static_cast<unsigned>(n), n == 1 ? "tool" : "tools");
}

// Reactive Byte mascot (zero idle CPU/battery cost — redraws only on selection/status change)
void drawByte(BandPainter& p, const Theme& t, uint8_t visibleRow, Category selCat,
              const HomeStatus& st, uint8_t frame) {
    if (!p.intersects(26, 76)) return;
    constexpr int8_t lift[] = {2, -7, -5, -2, 0};
    const int dy = lift[frame];
    const auto ink = t.accent;
    const bool linked = st.usbConnected || st.btConnected;
    const bool sleepy = st.batteryPct <= 20 && !st.charging;
    const bool excited = linked && selCat == Category::Remote;
    const int16_t clawLift = (excited ? -3 : 0) + dy;

    // Core pixel crab body
    p.fillRect(38, 52, 34, 7, ink);
    p.fillRect(30, 59, 50, 18, ink);
    p.fillRect(38, 77, 34, 7, ink);

    const int16_t gaze = static_cast<int16_t>(visibleRow > 4 ? 4 : visibleRow);
    for (int side : {-1, 1}) {
        const auto block = [&](int dx, int y, int w, int h) {
            p.fillRect(55 + (side < 0 ? -dx - w : dx), y, w, h, ink);
        };
        // Antennae
        block(10, 38 + dy / 2, 7, 7);
        block(3, 45 + dy / 2, 7, 7 - dy / 2);
        // Claws (perk up when USB/BT Remote is active!)
        block(24, 65 + clawLift, 11, 7);
        block(31, 58 + clawLift, 4, 7);
        block(24, 58 + clawLift, 4, 7);
        // Feet
        block(3, 84, 7, 7);
        block(3, 91, 14, 7);

        // Reactive eyes
        const int16_t ex = static_cast<int16_t>(52 + side * 10);
        const int16_t ey = static_cast<int16_t>(61 + gaze);
        if (frame == 0) {
            p.fillRect(ex, ey + 4, 6, 2, t.onAccent);
        } else if (sleepy) {
            // Half-lidded sleepy eyes on low battery
            p.fillRect(ex, static_cast<int16_t>(ey + 4), 6, 4, t.onAccent);
        } else if (selCat == Category::Remote) {
            // Sleek sunglasses / visor look for Remote
            p.fillRect(ex, static_cast<int16_t>(ey + 1), 7, 5, t.onAccent);
        } else if (selCat == Category::WiFi || selCat == Category::Ble) {
            // Wide alert scanner eyes
            p.fillRect(ex, ey, 6, 8, t.onAccent);
            p.fillRect(static_cast<int16_t>(ex + (side < 0 ? 4 : 1)),
                       static_cast<int16_t>(ey + 2), 2, 2, ink);
        } else {
            p.fillRect(ex, ey, 6, 8, t.onAccent);
        }
    }

    // Reactive mouth / visor bridge
    if (selCat == Category::Remote && frame != 0) {
        p.fillRect(50, static_cast<int16_t>(63 + gaze), 10, 2, t.onAccent);
        // Subtle smile
        p.fillRect(51, 74, 8, 2, t.onAccent);
        p.fillRect(50, 73, 2, 2, t.onAccent);
        p.fillRect(58, 73, 2, 2, t.onAccent);
    } else if (sleepy) {
        p.fillRect(53, 75, 4, 2, t.onAccent);
    } else {
        p.fillRect(52, 74, 6, 3, t.onAccent);
    }

    if (frame == 1 || frame == 2) {
        const int x = frame == 1 ? 25 : 21;
        p.drawHLine(x - 3, 42, 7, t.accentBright);
        p.drawVLine(x, 39, 7, t.accentBright);
        p.fillRect(85, 48, 2, 2, t.accentBright);
    }

    // Contextual antenna accent: wireless wave for WiFi/BLE/Signals, green link dot for USB/BT
    if (linked) {
        p.fillCircle(72, 36, 3, t.ok);
    } else if (selCat == Category::WiFi || selCat == Category::Ble || selCat == Category::Signals) {
        p.drawArc(72, 39, 6, 5, 290.0f, 355.0f, t.accentBright);
        p.drawArc(72, 39, 9, 8, 295.0f, 350.0f, t.accentSoft);
    }
}

// Style 0a: Krax Pet + vertically scrollable 5-row list
void drawKraxList(BandPainter& p, const Theme& t, uint8_t selected, uint8_t offset,
                  const HomeStatus& st, uint8_t frame) {
    const uint8_t visRow = static_cast<uint8_t>(selected >= offset ? selected - offset : 0);
    ui::drawCard(p, t, {6, 20, 96, 98});
    drawByte(p, t, visRow, kCategories[selected].id, st, frame);
    p.drawTextMidCentered("Byte", 54, 108, t.accentBright, FontRole::Micro);
    const bool linked = st.usbConnected || st.btConnected;

    constexpr uint8_t kVis = 5;
    for (uint8_t v = 0; v < kVis; ++v) {
        const uint8_t i = static_cast<uint8_t>(offset + v);
        if (i >= kCategoryCount) break;
        const int16_t y = static_cast<int16_t>(kListY + v * kListStep);
        if (!p.intersects(y, kRowH)) continue;
        const bool active = i == selected;
        const char number[] = {static_cast<char>('1' + i), 0};
        p.fillRoundRect(106, y, 124, kRowH, 6, active ? t.accent : t.surface);
        if (active) {
            p.drawTextMidRight("→", 222, static_cast<int16_t>(y + 9), t.onAccent, FontRole::Title);
        }
        p.drawTextMidLeft(number, 114, static_cast<int16_t>(y + 9),
                          active ? t.onAccent : t.textDim, FontRole::Mono);
        ui::drawCategoryIcon(p, kCategories[i].id, 132, y + 9, active ? t.onAccent : t.accentBright);
        p.drawTextEllipsized(kCategories[i].title, 145, static_cast<int16_t>(y + 9), 58,
                          active ? t.onAccent : t.textPrimary, active ? FontRole::Title : FontRole::Body);
        if (!active && kCategories[i].id == Category::Remote && linked) {
            p.fillCircle(219, static_cast<int16_t>(y + 9), 2, t.ok);
        }
    }
    ui::drawScrollbar(p, t, 234, kListY + 2, 95, kCategoryCount, kVis, offset, true);
}

// Style 0b: Krax balanced 2x3 Keycap Grid
void drawKraxGrid(BandPainter& p, const Theme& t, uint8_t selected, const HomeStatus& st) {
    const bool linked = st.usbConnected || st.btConnected;
    for (uint8_t i = 0; i < kCategoryCount; ++i) {
        const int16_t y = static_cast<int16_t>(kGridY + (i / 2) * kGridStep);
        if (!p.intersects(y, kTileH)) continue;
        const int16_t x = static_cast<int16_t>(6 + (i % 2) * 116);
        const bool active = i == selected;
        const auto color = active ? t.onAccent : t.textPrimary;
        const char number[] = {static_cast<char>('1' + i), 0};
        p.fillRoundRect(x, y, 112, kTileH, 6, active ? t.accent : t.surface);
        ui::drawCategoryIcon(p, kCategories[i].id, static_cast<int16_t>(x + 15),
                             static_cast<int16_t>(y + 15), active ? t.onAccent : t.accentBright, 1);
        p.drawTextMidLeft(kCategories[i].title, static_cast<int16_t>(x + 27),
                          static_cast<int16_t>(y + 15), color, FontRole::Title);
        if (!active && kCategories[i].id == Category::Remote && linked) {
            p.fillCircle(static_cast<int16_t>(x + 93), static_cast<int16_t>(y + 15), 2, t.ok);
        }
        p.drawTextMidRight(number, static_cast<int16_t>(x + 106), static_cast<int16_t>(y + 15),
                           active ? color : t.textDim, FontRole::Mono);
    }
}

// Style 1: Deck (Bento featured card + crisp right dock)
void drawDeck(BandPainter& p, const Theme& t, uint8_t selected, uint8_t offset, const HomeStatus& st, int lift) {
    const auto& cat = kCategories[selected];
    const ui::Rect hero{6, 21, 130, 95};
    ui::drawCard(p, t, hero);

    // Icon badge
    p.fillRoundRect(static_cast<int16_t>(hero.x + 10), static_cast<int16_t>(hero.y + 10), 32, 32, 9, t.accentSoft);
    ui::drawCategoryIcon(p, cat.id, static_cast<int16_t>(hero.x + 26),
                         static_cast<int16_t>(hero.y + 26 + lift), t.accentBright, 2);

    // Dynamic count / status tag
    char tag[14];
    formatCategoryTag(cat.id, st, tag, sizeof(tag));
    const bool isLiveRemote = cat.id == Category::Remote && (st.usbConnected || st.btConnected);
    ui::drawBadge(p, t, static_cast<int16_t>(hero.right() - 10), static_cast<int16_t>(hero.y + 20),
                  tag,
                  isLiveRemote ? t.onAccent : t.accentBright,
                  isLiveRemote ? t.ok : t.bg);

    p.drawTextEllipsized(cat.title, static_cast<int16_t>(hero.x + 11), static_cast<int16_t>(hero.y + 59),
                         static_cast<int16_t>(hero.w - 22), t.textPrimary, FontRole::Heading);
    p.drawTextEllipsized(cat.shortDesc, static_cast<int16_t>(hero.x + 11), static_cast<int16_t>(hero.y + 80),
                         static_cast<int16_t>(hero.w - 22), t.textSecondary, FontRole::Micro);

    constexpr uint8_t kVis = 4;
    for (uint8_t v = 0; v < kVis; ++v) {
        const uint8_t i = static_cast<uint8_t>(offset + v);
        if (i >= kCategoryCount) break;
        const int16_t y = static_cast<int16_t>(21 + v * 24);
        if (!p.intersects(y, 21)) continue;
        const bool active = i == selected;
        const ui::Rect pill{142, y, 86, 21};
        if (!p.intersects(pill.y, pill.h)) continue;
        p.fillRoundRect(pill, 6, active ? t.accent : t.surface);
        const char num[] = {static_cast<char>('1' + i), 0};
        p.drawTextMidLeft(num, static_cast<int16_t>(pill.x + 7), pill.midY(),
                          active ? t.onAccent : t.textDim, FontRole::Mono);
        p.drawTextEllipsized(kCategories[i].title, static_cast<int16_t>(pill.x + 18), pill.midY(),
                             static_cast<int16_t>(pill.w - 24),
                             active ? t.onAccent : t.textPrimary,
                             active ? FontRole::Title : FontRole::Body);
    }
    ui::drawScrollbar(p, t, 233, 23, 91, kCategoryCount, kVis, offset, true);
}

// Style 2: Imprint (Swiss editorial hero card + giant Krax sigil + bottom icon dock)
void drawImprint(BandPainter& p, const Theme& t, uint8_t selected, const HomeStatus& st, int lift) {
    const auto& cat = kCategories[selected];
    const auto poster = Layout::kPanel;
    if (!p.intersects(poster.y, poster.h)) return;
    p.fillRoundRect(poster, 6, t.accent);

    // Oversized pixel emblem
    const uint16_t markCol = midpoint565(t.accent, midpoint565(t.accent, t.onAccent));
    ui::drawCategoryIcon(p, cat.id, 192, 66 + lift, markCol, 4);

    // Top-left index counter (03 / 06) + live tag
    char idx[14];
    snprintf(idx, sizeof(idx), "0%u / 0%u", static_cast<unsigned>(selected + 1),
             static_cast<unsigned>(kCategoryCount));
    p.drawTextMidLeft(idx, 18, 33, midpoint565(t.onAccent, t.accent), FontRole::Mono);

    char tag[14];
    formatCategoryTag(cat.id, st, tag, sizeof(tag));
    p.drawTextMidLeft(tag, 70, 33, t.onAccent, FontRole::Micro);

    // Bold category title + description
    p.drawTextMidLeft(cat.title, 18, 57, t.onAccent, FontRole::Hero);
    p.drawTextMidLeft(cat.shortDesc, 18, 76, midpoint565(t.onAccent, t.accent), FontRole::Body);

    // Bottom 6-icon horizontal dock inside poster
    const int16_t dockY = 100;
    for (uint8_t i = 0; i < kCategoryCount; ++i) {
        const int16_t cx = static_cast<int16_t>(26 + i * 24);
        const bool active = i == selected;
        if (active) {
            p.fillRoundRect(static_cast<int16_t>(cx - 11), static_cast<int16_t>(dockY - 10), 22, 20, 6, t.onAccent);
            ui::drawCategoryIcon(p, kCategories[i].id, cx, dockY, t.accent, 1);
        } else {
            ui::drawCategoryIcon(p, kCategories[i].id, cx, dockY,
                                 midpoint565(t.onAccent, t.accent), 1);
        }
    }
}

// Style 3a: Eclipse (Horizon arc + crisp centered typography + bottom 6-icon dock)
void drawEclipseHero(BandPainter& p, const Theme& t, uint8_t selected, int lift) {
    ui::drawCard(p, t, Layout::kPanel);
    const int16_t cx = 120;
    // Decorative twin horizon arcs tucked cleanly beneath the headline (zero text overlap!)
    p.drawArc(cx, 152, 132, 131, 215.0f, 325.0f, t.surfaceHi);
    p.drawArc(cx, 158, 128, 127, 222.0f, 318.0f, t.accentSoft);
    // Subtle corner star sparks
    p.fillRect(28, 31, 2, 2, t.accentSoft);
    p.fillRect(212, 34, 2, 2, t.accentSoft);
    p.fillRect(46, 56, 1, 1, t.textDim);
    p.fillRect(194, 52, 1, 1, t.textDim);

    // Centered category headline + description
    const auto& cat = kCategories[selected];
    ui::drawKraxMark(p, cx, 28, t.accentBright, 1);
    p.drawTextMidCentered(cat.title, cx, 50, t.textPrimary, FontRole::Hero);
    p.drawTextMidCentered(cat.shortDesc, cx, 71, t.textSecondary, FontRole::Micro);

    // Sleek 6-icon bottom dock (all categories immediately visible)
    const int16_t dockY = 100;
    const int16_t step = 38;
    const int16_t startX = static_cast<int16_t>(cx - ((kCategoryCount - 1) * step) / 2);
    for (uint8_t i = 0; i < kCategoryCount; ++i) {
        const int16_t ix = static_cast<int16_t>(startX + i * step);
        const bool active = i == selected;
        if (active) {
            p.fillRoundRect(static_cast<int16_t>(ix - 16), static_cast<int16_t>(dockY - 12),
                            32, 24, 7, t.accent);
        }
        ui::drawCategoryIcon(p, kCategories[i].id, ix, dockY + (active ? lift : 0),
                             active ? t.onAccent : t.textSecondary, 1);
    }
}

// Style 3b: Eclipse scrolled drawer (compact 4-row vertical list)
void drawEclipseDrawer(BandPainter& p, const Theme& t, uint8_t selected, uint8_t offset,
                       const HomeStatus& st) {
    ui::drawCard(p, t, {6, 20, 228, 15}, true);
    p.drawTextMidLeft("All categories", 12, 27, t.textSecondary, FontRole::Micro);
    p.drawTextMidRight("↑ Eclipse", 228, 27, t.accentBright, FontRole::Micro);
    constexpr uint8_t kVis = 4;
    for (uint8_t v = 0; v < kVis; ++v) {
        const uint8_t i = static_cast<uint8_t>(offset + v);
        if (i >= kCategoryCount) break;
        const int16_t y = static_cast<int16_t>(37 + v * 21);
        if (!p.intersects(y, 18)) continue;
        const bool sel = i == selected;
        const auto& cat = kCategories[i];
        const ui::Rect r{6, y, 222, 18};
        char tag[14];
        formatCategoryTag(cat.id, st, tag, sizeof(tag));
        ui::drawListRow(p, t, r, cat.title, tag, t.accentBright, sel, true, 12);
    }
    ui::drawScrollbar(p, t, 233, 35, 81, kCategoryCount, kVis, offset, true);
}
} // namespace

void HomeView::paint(ui::DirtyCanvas& canvas, const ui::Theme& t, uint32_t now, bool force,
                     const HomeStatus& status) {
    const bool poseOnly = reactionDue_ && !force && !model_.due(now);
    const auto change = model_.take(now, force);
    const uint8_t s = model_.style();
    const uint8_t off = model_.scrollOffset();
    const uint8_t sel = selected();

    constexpr int shifts[] = {1, -2, -1, 0, 0};
    const int lift = shifts[reaction_.frame];
    const auto paintBand = [&](int16_t y0, int16_t y1) {
        canvas.renderBands(y0, y1, t.bg, [&](BandPainter& p) {
            if (s == 1) drawDeck(p, t, sel, off, status, lift);
            else if (s == 2) drawImprint(p, t, sel, status, lift);
            else if (s == 3) {
                if (expanded()) drawEclipseDrawer(p, t, sel, off, status);
                else drawEclipseHero(p, t, sel, lift);
            } else {
                if (expanded()) drawKraxGrid(p, t, sel, status);
                else drawKraxList(p, t, sel, off, status, reaction_.frame);
            }
        });
    };

    if (poseOnly && !expanded()) {
        if (s == 0) paintBand(29, 78);
        else if (s == 1) paintBand(29, 65);
        else if (s == 2) paintBand(37, 95);
        else paintBand(84, 118);
        return;
    }
    if (!change.selectionOnly || s != 0) {
        paintBand(static_cast<int16_t>(Layout::kContentY + change.from),
                  static_cast<int16_t>(Layout::kContentY + change.to));
        return;
    }

    // Partial fast-path redraw for Krax style (Byte + affected rows)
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
    static constexpr ui::KeyHint listHints[]    = {{"W", "WiFi"}, {"R", "Rem"}, {"V", "Style"}, {"Ent", "Open"}};
    static constexpr ui::KeyHint gridHints[]    = {{"1-6", "Open"}, {"V", "Style"}, {"Esc", "List"}};
    static constexpr ui::KeyHint eclipseHints[] = {{"↓", "List"}, {"V", "Style"}, {"Ent", "Open"}};
    if (model_.style() == 0) {
        if (model_.expanded()) { outCount = 3; return gridHints; }
        outCount = 4;
        return listHints;
    }
    if (model_.style() == 3 && !model_.expanded()) { outCount = 3; return eclipseHints; }
    outCount = 4;
    return listHints;
}
} // namespace krax
