#include "Components.hpp"
#include <cstdio>
#include <cstring>

namespace krax::ui {

void drawMetricGrid(BandPainter& p, const Theme& t, const Rect& area,
                    const MetricTile* tiles, size_t count, int16_t gap) {
    if (!tiles || count == 0 || !p.intersects(area.y, area.h)) return;
    const int16_t totalGap = static_cast<int16_t>(gap * (static_cast<int16_t>(count) - 1));
    const int16_t tileW = static_cast<int16_t>((area.w - totalGap) / static_cast<int16_t>(count));

    for (size_t i = 0; i < count; ++i) {
        const Rect r{
            static_cast<int16_t>(area.x + static_cast<int16_t>(i) * (tileW + gap)),
            area.y,
            tileW,
            area.h,
        };
        drawCard(p, t, r);
        p.drawTextMidCentered(tiles[i].label, r.midX(), static_cast<int16_t>(r.y + r.h / 3),
                              t.textDim, FontRole::Micro);
        const uint16_t vCol = tiles[i].valueColor ? tiles[i].valueColor : t.textPrimary;
        p.drawTextMidCentered(tiles[i].value, r.midX(), static_cast<int16_t>(r.y + (r.h * 2) / 3 + 1),
                              vCol, FontRole::Mono);
    }
}

void drawHeroBanner(BandPainter& p, const Theme& t, const Rect& area, const HeroBannerSpec& spec) {
    if (!p.intersects(area.y, area.h)) return;
    drawCard(p, t, area);

    int16_t textX = static_cast<int16_t>(area.x + 10);
    if (spec.hasByteMood) {
        drawByteMini(p, t, static_cast<int16_t>(area.x + 23),
                     static_cast<int16_t>(area.midY() + 1 - spec.iconLift),
                     spec.mood, spec.animFrame);
        textX = static_cast<int16_t>(area.x + 45);
    }

    p.drawTextMidLeft(spec.valueText, textX, static_cast<int16_t>(area.y + area.h / 3 + 2),
                      t.textPrimary, FontRole::Heading);
    if (spec.subText && spec.subText[0]) {
        p.drawTextMidLeft(spec.subText, textX, static_cast<int16_t>(area.bottom() - 11),
                          spec.subColor ? spec.subColor : t.textSecondary, FontRole::Micro);
    }

    const int16_t rightX = static_cast<int16_t>(area.right() - 8);
    const int16_t barX = static_cast<int16_t>(area.x + area.w / 2 - 8);
    const int16_t barW = static_cast<int16_t>(rightX - barX);

    if (spec.hasProgress && barW > 20) {
        drawProgressBar(p, t, {barX, static_cast<int16_t>(area.y + 15), barW, 6},
                        spec.progressPct, spec.progressColor ? spec.progressColor : t.accent);
    }

    const int16_t metaY = static_cast<int16_t>(area.bottom() - 14);
    if (spec.badge && spec.badge[0]) {
        drawBadge(p, t, static_cast<int16_t>(barX + 55), metaY, spec.badge,
                  spec.badgeFg ? spec.badgeFg : t.bg,
                  spec.badgeBg ? spec.badgeBg : t.warn);
    } else if (spec.rightTopLabel && spec.rightTopLabel[0]) {
        p.drawTextMidLeft(spec.rightTopLabel, barX, metaY, t.textDim, FontRole::Micro);
    }

    if (spec.rightValue && spec.rightValue[0]) {
        p.drawTextMidRight(spec.rightValue, rightX, metaY,
                           spec.rightValueColor ? spec.rightValueColor : t.accentBright,
                           FontRole::Mono);
    }
}

void drawSegmentedRow(BandPainter& p, const Theme& t, const Rect& area,
                      const char* const* labels, size_t count, size_t selected,
                      bool rowFocused, int16_t gap) {
    if (!labels || count == 0 || !p.intersects(area.y, area.h)) return;
    const int16_t totalGap = static_cast<int16_t>(gap * (static_cast<int16_t>(count) - 1));
    const int16_t tileW = static_cast<int16_t>((area.w - totalGap) / static_cast<int16_t>(count));

    for (size_t i = 0; i < count; ++i) {
        const Rect r{
            static_cast<int16_t>(area.x + static_cast<int16_t>(i) * (tileW + gap)),
            area.y,
            tileW,
            area.h,
        };
        const bool active = (i == selected);
        const uint16_t fill = active ? (rowFocused ? t.accent : t.accentSoft) : t.surface;
        const uint16_t fg = active ? (rowFocused ? t.onAccent : t.accentBright) : t.textSecondary;
        p.fillRoundRect(r, 6, fill);
        if (active && !rowFocused) {
            p.drawRoundRect(r, 6, t.accentBright);
        }
        p.drawTextMidCentered(labels[i], r.midX(), r.midY(), fg,
                              active ? FontRole::Title : FontRole::Body);
    }
}

void drawChannelStrip(BandPainter& p, const Theme& t, int16_t x, int16_t cy,
                      uint8_t activeChannel, uint8_t maxChannel,
                      bool onAccent, int16_t barW, int16_t step) {
    for (uint8_t c = 1; c <= maxChannel; ++c) {
        const bool isActive = (c == activeChannel);
        const bool isClean = (c == 1 || c == 6 || c == 11);
        const int16_t h = isActive ? 10 : (isClean ? 7 : 4);
        const int16_t bx = static_cast<int16_t>(x + (c - 1) * step);
        const int16_t by = static_cast<int16_t>(cy + 5 - h);
        const uint16_t col = isActive
            ? (onAccent ? t.onAccent : t.accentBright)
            : (isClean ? (onAccent ? t.accentSoft : t.ok)
                       : (onAccent ? t.accentSoft : t.surfaceHi));
        p.fillRoundRect(bx, by, barW, h, 1, col);
    }
}

void drawPulseScene(BandPainter& p, const Theme& t, const Rect& area, const PulseSceneSpec& spec) {
    if (!p.intersects(area.y, area.h)) return;
    const uint16_t accent = spec.accentColor ? spec.accentColor : t.ok;
    const int16_t cx = static_cast<int16_t>(area.x + 34);
    const int16_t cy = static_cast<int16_t>(area.y + area.h / 2 - 4);

    if (p.intersects(static_cast<int16_t>(cy - 24), 48)) {
        for (uint8_t ring = 0; ring < 3; ++ring) {
            const int16_t rad = static_cast<int16_t>(14 + ring * 5);
            const uint16_t col = (ring == spec.pulsePhase) ? accent : t.surfaceHi;
            p.drawArc(cx, cy, static_cast<int16_t>(rad - 1), rad, 130.0f, 230.0f, col);
            p.drawArc(cx, cy, static_cast<int16_t>(rad - 1), rad, 310.0f, 410.0f, col);
        }
        p.fillCircle(cx, cy, 11, t.surfaceHi);
        drawModuleIcon(p, spec.icon, cx, cy, accent);
    }

    const int16_t tx = static_cast<int16_t>(area.x + 68);
    if (spec.badgeText && spec.badgeText[0]) {
        drawBadge(p, t, static_cast<int16_t>(tx + 38), static_cast<int16_t>(area.y + 14),
                  spec.badgeText, t.bg, accent);
    }
    if (spec.title && spec.title[0]) {
        p.drawTextEllipsized(spec.title, tx, static_cast<int16_t>(area.y + 30),
                             static_cast<int16_t>(area.right() - tx - 8),
                             t.textPrimary, FontRole::Title);
    }
    if (spec.subtitle && spec.subtitle[0]) {
        p.drawTextEllipsized(spec.subtitle, tx, static_cast<int16_t>(area.y + 44),
                             static_cast<int16_t>(area.right() - tx - 8),
                             t.textSecondary, FontRole::Micro);
    }

    if ((spec.telemetryLeft && spec.telemetryLeft[0]) || (spec.telemetryRight && spec.telemetryRight[0])) {
        const Rect foot{static_cast<int16_t>(area.x + 8), static_cast<int16_t>(area.bottom() - 20),
                        static_cast<int16_t>(area.w - 16), 16};
        if (p.intersects(foot.y, foot.h)) {
            if (spec.telemetryLeft && spec.telemetryLeft[0]) {
                p.drawTextMidLeft(spec.telemetryLeft, foot.x, foot.midY(), t.textDim, FontRole::Micro);
            }
            if (spec.telemetryRight && spec.telemetryRight[0]) {
                p.drawTextMidRight(spec.telemetryRight, foot.right(), foot.midY(), accent, FontRole::Mono);
            }
        }
    }
}

// =============================================================================
// ListView
// =============================================================================

void ListView::configure(uint16_t count, uint16_t visibleRows, uint16_t initialSelected) {
    pulse_ = {};
    list_.selected = initialSelected;
    list_.scrollOffset = 0;
    list_.configure(count, visibleRows);
}

bool ListView::handleAction(const InputAction& action, uint16_t& outActivated, bool& outBack) {
    outActivated = 0xFFFF;
    outBack = false;

    if (action.isBack()) {
        outBack = true;
        return false;
    }
    if (!action.isPressOrRepeat()) return false;
    if (action.repeat && (action.kind == ActionKind::Select || action.kind == ActionKind::Shortcut)) {
        return false;
    }

    if (action.isShortcut() && action.index < list_.visibleRows) {
        const uint16_t ord = static_cast<uint16_t>(list_.scrollOffset + action.index);
        if (ord < list_.count) {
            list_.selected = ord;
            outActivated = ord;
            return true;
        }
    }

    if (action.isUp() || action.isLeft()) {
        return list_.move(-1, true);
    }
    if (action.isDown() || action.isRight() || action.isAction()) {
        return list_.move(1, true);
    }
    if (action.isSelect() && list_.count > 0) {
        outActivated = list_.selected;
        return false;
    }
    return false;
}

Rect ListView::rowRect(const UiProfile& profile, uint16_t visibleIndex) const {
    const bool airy = list_.count <= 4 && profile.isCompact();
    const bool showScroll = list_.count > list_.visibleRows;
    if (airy) {
        const int16_t rowH = 23;
        const int16_t step = 25;
        const int16_t startY = static_cast<int16_t>(
            profile.contentY() + (profile.contentH() - (list_.count * step - 2)) / 2);
        const int16_t rowW = static_cast<int16_t>(profile.width - profile.padX * 2 - (showScroll ? profile.scrollbarW : 0));
        return {profile.padX, static_cast<int16_t>(startY + visibleIndex * step), rowW, rowH};
    }
    return profile.rowRect(visibleIndex, showScroll, list_.visibleRows);
}

Rect ListView::selectedRowRect(const UiProfile& profile) const {
    const uint16_t vis = list_.selected >= list_.scrollOffset
        ? static_cast<uint16_t>(list_.selected - list_.scrollOffset)
        : 0;
    return rowRect(profile, vis);
}

void ListView::draw(BandPainter& p, const Theme& t, const UiProfile& profile,
                    ItemProvider provider, const void* ctx,
                    const char* emptyTitle, const char* emptyHint) const {
    if (list_.count == 0 || !provider) {
        drawEmptyState(p, t, emptyTitle, emptyHint, false, Category::System, profile.panelRect());
        return;
    }

    for (uint16_t v = 0; v < list_.visibleRows; ++v) {
        const uint16_t ord = static_cast<uint16_t>(list_.scrollOffset + v);
        if (ord >= list_.count) break;
        Rect r = rowRect(profile, v);
        if (!p.intersects(r.y, r.h)) continue;

        const ListItem item = provider(ctx, ord);
        const bool sel = (ord == list_.selected);
        if (sel) {
            constexpr int16_t inset[] = {4, 2, 1, 0, 0};
            r = r.inset(inset[pulse_.frame], 0);
        }

        if (item.showNumber) {
            drawMenuRow(p, t, r, static_cast<uint8_t>(v + 1), item.icon,
                        item.title, item.badge, sel);
        } else {
            drawListRow(p, t, r, item.title, item.badge,
                        item.badgeColor ? item.badgeColor : (sel ? t.onAccent : t.textSecondary),
                        sel, item.showChevron);
        }
    }

    if (list_.count > list_.visibleRows) {
        const Rect panel = profile.panelRect();
        drawScrollbar(p, t, static_cast<int16_t>(profile.width - profile.padX),
                      static_cast<int16_t>(panel.y + 2), static_cast<int16_t>(panel.h - 4),
                      list_.count, list_.visibleRows, list_.scrollOffset, true);
    }
}

const KeyHint* ListView::footerHints(size_t& outCount) const {
    static constexpr KeyHint kHints[] = {
        {"↑↓", "Move"}, {"Ent", "Open"}, {"Esc", "Back"}
    };
    outCount = 3;
    return kHints;
}

// =============================================================================
// FormView
// =============================================================================

void FormView::configure(const FormRowDef* rows, size_t count, uint16_t visibleRows, uint16_t initialSelected) {
    rows_ = rows;
    pulse_ = {};
    list_.selected = initialSelected;
    list_.scrollOffset = 0;
    list_.configure(static_cast<uint16_t>(count), visibleRows);
}

void FormView::setSelected(uint16_t index) {
    list_.selected = index;
    list_.configure(list_.count, list_.visibleRows);
}

const FormRowDef* FormView::currentRow() const {
    if (!rows_ || list_.selected >= list_.count) return nullptr;
    return &rows_[list_.selected];
}

bool FormView::handleAction(UiHost& host, void* ctx, const InputAction& action, bool& outBack) {
    outBack = false;
    if (!rows_ || list_.count == 0) {
        if (action.isBack()) outBack = true;
        return false;
    }

    const FormRowDef& row = rows_[list_.selected];

    if (action.isBack()) {
        if (host.activeConfirmId() != 0xFFFF) {
            host.clearConfirm();
            host.invalidate(Dirty::Content | Dirty::Footer);
            return true;
        }
        outBack = true;
        return false;
    }

    if (action.isUp() || action.isDown()) {
        host.clearConfirm();
        pulse_ = {};
        if (list_.move(action.isUp() ? -1 : 1, true)) {
            host.invalidate(Dirty::Content | Dirty::Footer);
            return true;
        }
        return false;
    }

    if (action.isLeft() || action.isRight()) {
        const int8_t dir = action.isRight() ? 1 : -1;
        if (row.kind == FormRowKind::Toggle && row.onAdjust) {
            pulse_.start(host.nowMs());
            row.onAdjust(ctx, dir, false);
            host.invalidate(Dirty::Content | Dirty::Footer);
            return true;
        }
        if ((row.kind == FormRowKind::Slider || row.kind == FormRowKind::Value) && row.onAdjust) {
            row.onAdjust(ctx, dir, action.repeat);
            host.invalidate(Dirty::Content | Dirty::Footer | Dirty::StatusBar);
            return true;
        }
        return false;
    }

    if (action.isSelect() && action.isPress()) {
        if (row.kind == FormRowKind::ConfirmAction) {
            if (!host.isConfirming(row.id)) {
                host.requestConfirm(row.id, 2500u);
                host.invalidate(Dirty::Content | Dirty::Footer);
                return true;
            }
            host.clearConfirm();
            if (row.onSelect) row.onSelect(ctx, host);
            host.invalidate(Dirty::Content | Dirty::Footer);
            return true;
        }
        if (row.kind == FormRowKind::Toggle) {
            pulse_.start(host.nowMs());
            if (row.onSelect) row.onSelect(ctx, host);
            else if (row.onAdjust) row.onAdjust(ctx, 1, false);
            host.invalidate(Dirty::Content | Dirty::Footer);
            return true;
        }
        if (row.onSelect) {
            row.onSelect(ctx, host);
            return true;
        }
        if (row.onAdjust) {
            row.onAdjust(ctx, 1, false);
            host.invalidate(Dirty::Content | Dirty::Footer | Dirty::StatusBar);
            return true;
        }
    }

    return false;
}

void FormView::draw(BandPainter& p, const UiHost& host, const void* ctx) const {
    if (!rows_ || list_.count == 0) return;
    const Theme& t = host.theme();
    const UiProfile& profile = host.profile();
    const bool showScroll = list_.count > list_.visibleRows;

    for (uint16_t v = 0; v < list_.visibleRows; ++v) {
        const uint16_t idx = static_cast<uint16_t>(list_.scrollOffset + v);
        if (idx >= list_.count) break;

        const FormRowDef& row = rows_[idx];
        const Rect r = profile.rowRect(v, showScroll, list_.visibleRows);
        if (!p.intersects(r.y, r.h)) continue;

        FormRowState st{};
        st.label = row.label;
        if (row.read) row.read(ctx, st);

        const bool sel = (idx == list_.selected);
        const bool confirming = (row.kind == FormRowKind::ConfirmAction) && host.isConfirming(row.id);

        uint16_t bg = t.surface;
        uint16_t lblCol = t.textPrimary;
        if (confirming) {
            bg = row.confirmColor ? row.confirmColor : t.warn;
            lblCol = t.bg;
        } else if (row.kind == FormRowKind::Cta) {
            bg = sel ? t.ok : t.surfaceHi;
            lblCol = sel ? t.bg : t.ok;
        } else if (sel) {
            bg = t.accent;
            lblCol = t.onAccent;
        }

        p.fillRoundRect(r, profile.radius, bg);
        const int16_t cy = r.midY();

        if (row.kind == FormRowKind::Cta) {
            p.drawTextMidCentered(st.label, r.midX(), cy, lblCol, FontRole::Title);
            continue;
        }

        p.drawTextMidLeft(st.label, static_cast<int16_t>(r.x + 10), cy, lblCol,
                          sel ? FontRole::Title : FontRole::Body);

        const int16_t rx = static_cast<int16_t>(r.right() - 7);
        switch (row.kind) {
            case FormRowKind::Slider: {
                if (st.value && st.value[0]) {
                    p.drawTextMidRight(st.value, rx, cy, sel ? t.onAccent : t.textSecondary, FontRole::Mono);
                }
                const int16_t sliderW = static_cast<int16_t>(profile.isCompact() ? 50 : 72);
                drawInlineSlider(p, t, static_cast<int16_t>(rx - 35 - sliderW), cy, sliderW, st.percent, sel);
                break;
            }
            case FormRowKind::Value: {
                if (st.hasChannelStrip) {
                    const int16_t stripW = static_cast<int16_t>(st.maxChannel * 6);
                    drawChannelStrip(p, t, static_cast<int16_t>(rx - 36 - stripW), cy,
                                     st.channel, st.maxChannel, sel);
                }
                if (st.value && st.value[0]) {
                    const uint16_t vc = sel ? t.onAccent : (st.valueColor ? st.valueColor : t.textSecondary);
                    p.drawTextMidRight(st.value, rx, cy, vc, FontRole::Micro);
                    if (st.hasSwatch) {
                        const int16_t tw = p.textWidth(st.value, FontRole::Micro);
                        drawColorSwatch(p, static_cast<int16_t>(rx - tw - 8), cy, 3,
                                        sel ? t.onAccent : st.swatchColor);
                    }
                }
                break;
            }
            case FormRowKind::Toggle:
                drawTogglePill(p, t, rx, cy, st.toggled, sel, sel ? pulse_.frame : 4);
                break;
            case FormRowKind::ConfirmAction:
                if (confirming) {
                    const uint16_t fg = row.confirmColor ? row.confirmColor : t.warn;
                    drawBadge(p, t, rx, cy, "CONFIRM?", fg, t.bg);
                } else if (st.tag && st.tag[0]) {
                    p.drawTextMidRight(st.tag, rx, cy, sel ? t.onAccent : t.textDim, FontRole::Micro);
                }
                break;
            case FormRowKind::TextField:
                p.drawTextEllipsized(st.value, static_cast<int16_t>(r.x + 80), cy,
                                     static_cast<int16_t>(rx - (r.x + 80)),
                                     sel ? t.onAccent : t.accentBright, FontRole::Mono);
                break;
            case FormRowKind::Action:
            default:
                if (st.tag && st.tag[0]) {
                    p.drawTextMidRight(st.tag, rx, cy, sel ? t.onAccent : t.textDim, FontRole::Micro);
                } else if (st.value && st.value[0]) {
                    p.drawTextMidRight(st.value, rx, cy, sel ? t.onAccent : t.textSecondary, FontRole::Micro);
                }
                break;
        }
    }

    if (showScroll) {
        const Rect panel = profile.panelRect();
        drawScrollbar(p, t, static_cast<int16_t>(profile.width - profile.padX),
                      static_cast<int16_t>(panel.y + 2), static_cast<int16_t>(panel.h - 4),
                      list_.count, list_.visibleRows, list_.scrollOffset, true);
    }
}

const KeyHint* FormView::footerHints(const UiHost& host, size_t& outCount) const {
    if (host.activeConfirmId() != 0xFFFF) {
        static constexpr KeyHint kConfirm[] = {{"Ent", "Confirm"}, {"Esc", "Cancel"}};
        outCount = 2;
        return kConfirm;
    }
    const FormRowDef* row = currentRow();
    if (!row) {
        outCount = 0;
        return nullptr;
    }
    switch (row->kind) {
        case FormRowKind::Toggle: {
            static constexpr KeyHint kToggle[] = {{"←→", "Off/On"}, {"Ent", "Toggle"}, {"Esc", "Back"}};
            outCount = 3;
            return kToggle;
        }
        case FormRowKind::Slider:
        case FormRowKind::Value: {
            static constexpr KeyHint kAdj[] = {{"←→", "Adj"}, {"Ent", "Edit"}, {"Esc", "Back"}};
            outCount = 3;
            return kAdj;
        }
        case FormRowKind::TextField: {
            static constexpr KeyHint kText[] = {{"Ent", "Edit"}, {"Esc", "Back"}};
            outCount = 2;
            return kText;
        }
        case FormRowKind::Cta: {
            static constexpr KeyHint kCta[] = {{"Ent", "Start"}, {"Esc", "Back"}};
            outCount = 2;
            return kCta;
        }
        default: {
            static constexpr KeyHint kAct[] = {{"Ent", "Select"}, {"Esc", "Back"}};
            outCount = 2;
            return kAct;
        }
    }
}

// =============================================================================
// TextEditorOverlay
// =============================================================================

void TextEditorOverlay::open(const TextEditorRequest& req) {
    req_ = req;
    maxLen_ = req.maxLen > 0 && req.maxLen <= 48 ? req.maxLen : 32;
    input_.set(req.initial ? req.initial : "");
    active_ = true;
}

void TextEditorOverlay::close() {
    active_ = false;
    req_ = {};
}

void TextEditorOverlay::handleAction(UiHost& host, const InputAction& action) {
    if (!active_) return;
    if (action.isAction() && action.isPress()) {
        input_.clear();
        host.invalidate(Dirty::Content);
        return;
    }
    if (!action.raw) return;

    const TextEditAction res = input_.handleKey(*action.raw, true);
    if (res == TextEditAction::Cancel) {
        close();
        host.toast("Cancelled", ToastTone::Info);
        host.invalidate(Dirty::All);
        return;
    }
    if (res == TextEditAction::Submit) {
        char buf[49]{};
        snprintf(buf, sizeof(buf), "%s", input_.c_str());
        buf[maxLen_] = '\0';
        const TextCommitFn fn = req_.onCommit;
        void* ctx = req_.ctx;
        close();
        if (fn) fn(ctx, buf);
        host.invalidate(Dirty::All);
        return;
    }
    if (res == TextEditAction::Changed) {
        // Enforce dynamic maxLen_ cap
        if (input_.length() > maxLen_) {
            char clipped[49]{};
            memcpy(clipped, input_.c_str(), maxLen_);
            clipped[maxLen_] = '\0';
            input_.set(clipped);
        }
        host.invalidate(Dirty::Content);
    }
}

void TextEditorOverlay::draw(BandPainter& p, const UiHost& host) const {
    if (!active_) return;
    const Theme& t = host.theme();
    const Rect panel = host.profile().panelRect();

    // Header row: title + length badge
    const int16_t hdrY = static_cast<int16_t>(panel.y + 8);
    if (p.intersects(panel.y, 18)) {
        p.drawTextMidLeft(req_.title ? req_.title : "Edit", static_cast<int16_t>(panel.x + 4),
                          hdrY, t.textPrimary, FontRole::Title);
        char lenBuf[16];
        snprintf(lenBuf, sizeof(lenBuf), "%u/%u",
                 static_cast<unsigned>(input_.length()),
                 static_cast<unsigned>(maxLen_));
        drawBadge(p, t, static_cast<int16_t>(panel.right() - 2), hdrY,
                  lenBuf, t.accentBright, t.accentSoft);
    }

    // Input box
    const Rect box{panel.x, static_cast<int16_t>(panel.y + 24), panel.w, 30};
    if (p.intersects(box.y, box.h)) {
        p.fillRoundRect(box, 6, t.surfaceHi);
        p.drawRoundRect(box, 6, t.accentBright);
        char display[52];
        snprintf(display, sizeof(display), "%s_", input_.c_str());
        const char* tail = display;
        const int16_t maxW = static_cast<int16_t>(box.w - 16);
        while (*tail && p.textWidth(tail, FontRole::Mono) > maxW) {
            ++tail;
        }
        p.drawTextMidLeft(tail, static_cast<int16_t>(box.x + 8), box.midY(),
                          t.textPrimary, FontRole::Mono);
    }

    // Optional live preview
    const Rect prevRect{panel.x, static_cast<int16_t>(panel.y + 62), panel.w, 30};
    if (p.intersects(prevRect.y, prevRect.h)) {
        drawCard(p, t, prevRect);
        if (req_.onPreview) {
            char prevBuf[64]{};
            req_.onPreview(req_.ctx, input_.c_str(), prevBuf, sizeof(prevBuf));
            p.drawTextEllipsized(prevBuf, static_cast<int16_t>(prevRect.x + 8), prevRect.midY(),
                                 static_cast<int16_t>(prevRect.w - 16), t.textSecondary, FontRole::Micro);
        } else if (req_.hint && req_.hint[0]) {
            p.drawTextEllipsized(req_.hint, static_cast<int16_t>(prevRect.x + 8), prevRect.midY(),
                                 static_cast<int16_t>(prevRect.w - 16), t.textDim, FontRole::Micro);
        }
    }
}

const KeyHint* TextEditorOverlay::footerHints(size_t& outCount) const {
    static constexpr KeyHint kHints[] = {{"Tab", "Clear"}, {"Ent", "Save"}, {"Esc", "Cancel"}};
    outCount = 3;
    return kHints;
}

} // namespace krax::ui
