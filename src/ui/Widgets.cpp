#include "Widgets.hpp"
#include "Layout.hpp"
#include <cstdio>
#include <cstring>

namespace krax::ui {

void drawKraxMark(BandPainter& p, int16_t cx, int16_t cy, uint16_t color, int16_t s) {
    // Byte's 16x12 mark. Mirror its four stepped corners around the bridge.
    if (!p.intersects(static_cast<int16_t>(cy - 6 * s), static_cast<int16_t>(12 * s))) return;
    p.fillRect(static_cast<int16_t>(cx - 6 * s), static_cast<int16_t>(cy - 2 * s),
               static_cast<int16_t>(12 * s), static_cast<int16_t>(4 * s), color);
    for (int side : {-1, 1}) {
        const auto block = [&](int dx, int dy, int w, int h) {
            p.fillRect(static_cast<int16_t>(cx + (side < 0 ? -dx - w : dx) * s),
                       static_cast<int16_t>(cy + dy * s),
                       static_cast<int16_t>(w * s), static_cast<int16_t>(h * s), color);
        };
        block(6, -6, 2, 3);
        block(6,  3, 2, 3);
        block(5, -5, 1, 10);
        block(4, -4, 1, 8);
        block(6, -3, 1, 2);
        block(6,  1, 1, 2);
    }
}

void drawStatusBar(BandPainter& p, const Theme& t, const StatusBarModel& model) {
    p.fillRect(0, 0, Layout::kW, Layout::kStatusH, t.bg);

    const int16_t cy = Layout::kStatusH / 2; // 8

    // Draw right cluster first so left title can ellipsize cleanly without ever colliding.
    int16_t rx = Layout::kW - 7;

    // Minimal 14x7 battery icon with crisp charging indicator
    const int16_t batW = 14;
    const int16_t batH = 7;
    const int16_t batX = static_cast<int16_t>(rx - batW - 2);
    const int16_t batY = static_cast<int16_t>(cy - batH / 2);
    const bool charging = (model.powerState == PowerState::Charging || model.powerState == PowerState::UsbOrFull);
    uint16_t fillCol = t.ok;
    if (charging) {
        fillCol = t.accentBright;
    } else if (model.batteryPct <= 15) {
        fillCol = t.danger;
    } else if (model.batteryPct <= 30) {
        fillCol = t.warn;
    }

    p.drawRoundRect(batX, batY, batW, batH, 2, charging ? t.accentBright : t.textSecondary);
    p.fillRect(static_cast<int16_t>(batX + batW), static_cast<int16_t>(batY + 2), 2, 3,
               charging ? t.accentBright : t.textSecondary);

    const int16_t innerMax = batW - 4;
    int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(model.batteryPct) * innerMax + 50u) / 100u);
    if (fillW < 1 && model.batteryPct > 0) fillW = 1;
    if (fillW > innerMax) fillW = innerMax;
    if (fillW > 0) {
        p.fillRect(static_cast<int16_t>(batX + 2), static_cast<int16_t>(batY + 2), fillW, batH - 4, fillCol);
    }
    if (charging) {
        // Subtle 3px center spark highlight inside battery body (visible even at 0% fill)
        const uint16_t sparkCol = (fillW > 5) ? t.onAccent : t.accentBright;
        p.drawPixel(static_cast<int16_t>(batX + 7), static_cast<int16_t>(batY + 2), sparkCol);
        p.drawPixel(static_cast<int16_t>(batX + 6), static_cast<int16_t>(batY + 3), sparkCol);
        p.drawPixel(static_cast<int16_t>(batX + 7), static_cast<int16_t>(batY + 3), sparkCol);
        p.drawPixel(static_cast<int16_t>(batX + 6), static_cast<int16_t>(batY + 4), sparkCol);
    }

    rx = static_cast<int16_t>(batX - 4);

    char pctBuf[6];
    snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(model.batteryPct));
    p.drawTextMidRight(pctBuf, rx, cy, t.textSecondary, FontRole::Mono);
    rx = static_cast<int16_t>(rx - p.textWidth(pctBuf, FontRole::Mono) - 6);

    if (model.showHeapHud) {
        char hudBuf[18];
        snprintf(hudBuf, sizeof(hudBuf), "%u%% %luK",
                 static_cast<unsigned>(model.cpuLoadPct),
                 static_cast<unsigned long>(model.freeHeapBytes / 1024u));
        const uint16_t hudCol = model.cpuLoadPct >= 80 ? t.danger :
                                model.cpuLoadPct >= 50 ? t.warn : t.accentBright;
        p.drawTextMidRight(hudBuf, rx, cy, hudCol, FontRole::Mono);
        rx = static_cast<int16_t>(rx - p.textWidth(hudBuf, FontRole::Mono) - 6);
    }

    if (model.capsLock) {
        const int16_t cw = 11;
        const int16_t cx0 = static_cast<int16_t>(rx - cw);
        p.fillRoundRect(cx0, static_cast<int16_t>(cy - 5), cw, 11, 2, t.accent);
        p.drawTextMidCentered("A", static_cast<int16_t>(cx0 + cw / 2), cy, t.onAccent, FontRole::Micro);
        rx = static_cast<int16_t>(cx0 - 4);
    }

    if (model.contextLabel && model.contextLabel[0]) {
        const uint16_t dotCol = model.contextColor ? model.contextColor : t.accentBright;
        const int16_t lw = p.textWidth(model.contextLabel, FontRole::Micro);
        const int16_t pillW = static_cast<int16_t>(lw + 13);
        const int16_t pillX = static_cast<int16_t>(rx - pillW);
        p.fillRoundRect(pillX, static_cast<int16_t>(cy - 5), pillW, 11, 3, t.surface);
        p.fillCircle(static_cast<int16_t>(pillX + 4), cy, 2, dotCol);
        p.drawTextMidLeft(model.contextLabel, static_cast<int16_t>(pillX + 9), cy,
                          t.textPrimary, FontRole::Micro);
        rx = static_cast<int16_t>(pillX - 5);
    }

    // Left title safely clipped before right telemetry cluster
    const char* title = model.title ? model.title : "Krax";
    const int16_t titleX = 26;
    if (model.isHome) {
        drawKraxMark(p, 14, cy - model.lift, t.accentBright);
    } else if (model.category != Category::Count) {
        drawCategoryIcon(p, model.category, 13, cy - model.lift, t.accentBright);
    } else {
        drawModuleIcon(p, model.module, 13, cy - model.lift, t.accentBright);
    }
    const int16_t maxTitleW = static_cast<int16_t>(rx - titleX);
    if (maxTitleW > 12) {
        p.drawTextEllipsized(title, titleX, cy, maxTitleW, t.textPrimary, FontRole::Title);
        if (model.isHome && model.fwVersion && model.fwVersion[0]) {
            char verBuf[14]{};
            snprintf(verBuf, sizeof(verBuf), "v%s", model.fwVersion);
            const int16_t tw = p.textWidth(title, FontRole::Title);
            const int16_t vw = p.textWidth(verBuf, FontRole::Micro);
            const int16_t vx = static_cast<int16_t>(titleX + tw + 5);
            if (vx + vw + 4 <= rx) {
                p.drawTextMidLeft(verBuf, vx, static_cast<int16_t>(cy + 1), t.textSecondary, FontRole::Micro);
            }
        }
    }

    // Active 1px scan progress rail along bottom edge of status bar
    if (model.scanRailPhase >= 0) {
        const int16_t railY = Layout::kStatusH - 1;
        p.drawHLine(0, railY, Layout::kW, t.divider);
        const int16_t segW = 52;
        const int16_t travel = Layout::kW - segW;
        const int16_t sx = static_cast<int16_t>((static_cast<int32_t>(model.scanRailPhase) * travel) / 100);
        p.drawHLine(sx, railY, segW, t.accentBright);
    }
}

void drawFooterHints(BandPainter& p, const Theme& t, const KeyHint* hints, size_t count,
                     const char* toastMsg, ToastTone toastTone, uint8_t frame, const char* pressed) {
    const int16_t fy = Layout::kFooter.y;
    const int16_t cy = static_cast<int16_t>(fy + Layout::kFooterH / 2 + 1);

    p.fillRect(0, fy, Layout::kW, Layout::kFooterH, t.bg);

    // In-place footer morph toast: NEVER covers content rows
    if (toastMsg && toastMsg[0]) {
        uint16_t dotCol = t.accentBright;
        if (toastTone == ToastTone::Ok) dotCol = t.ok;
        else if (toastTone == ToastTone::Warn) dotCol = t.warn;
        else if (toastTone == ToastTone::Err) dotCol = t.danger;

        const int16_t maxTw = Layout::kW - 32;
        int16_t tw = p.textWidth(toastMsg, FontRole::Micro);
        if (tw > maxTw) tw = maxTw;
        const int16_t x = (Layout::kW - tw - 16) / 2;
        const int16_t y = cy - 1;
        p.fillRoundRect(x - 5, fy, tw + 26, Layout::kFooterH, 5, t.surface);
        const int16_t cx = x + 5;
        if (toastTone == ToastTone::Ok) {
            const int length = frame < 3 ? 2 * frame : 6;
            for (int dy = 0; dy < 2; ++dy) {
                p.drawLine(cx - 5, y + dy, cx - 2, y + 3 + dy, dotCol);
                p.drawLine(cx - 2, y + 3 + dy, cx - 2 + length, y + 3 + dy - length, dotCol);
            }
        } else if (toastTone == ToastTone::Err) {
            const int dx = frame == 1 ? -1 : frame == 2 ? 1 : 0;
            for (int d = 0; d < 2; ++d) {
                p.drawLine(cx - 4 + dx, y - 4 + d, cx + 4 + dx, y + 4 + d, dotCol);
                p.drawLine(cx - 4 + dx, y + 4 + d, cx + 4 + dx, y - 4 + d, dotCol);
            }
        } else {
            const int dy = frame == 1 ? -1 : 0;
            if (toastTone == ToastTone::Warn)
                p.fillTriangle(cx, y - 5 + dy, cx - 6, y + 5 + dy, cx + 6, y + 5 + dy, dotCol);
            else p.fillCircle(cx, y + dy, 5, dotCol);
            const bool info = toastTone == ToastTone::Info;
            p.fillRect(cx, y + dy + (info ? -1 : -2), 1, 4, t.bg);
            p.drawPixel(cx, y + dy + (info ? -3 : 3), t.bg);
        }
        p.drawTextEllipsized(toastMsg, x + 16, cy, maxTw, t.textPrimary, FontRole::Micro);
        return;
    }

    if (!hints || count == 0) return;

    // Keep the exit shortcut visible even when earlier labels are long.
    const KeyHint* slots[3]{};
    size_t n = 0;
    for (size_t i = 0; i < count; ++i) {
        const auto& h = hints[i];
        if (!h.key || !h.label) continue;
        if (n < 3) slots[n++] = &h;
        else if (!strcmp(h.key, "Esc") || !strcmp(h.key, "Fn+`")) slots[2] = &h;
    }
    if (!n) return;
    int16_t widths[3]{};
    int16_t available = Layout::kPanel.w - 6 * (n - 1);
    for (size_t i = 0; i < n; ++i) {
        widths[i] = p.textWidth(slots[i]->key, FontRole::Micro) + 9
                  + p.textWidth(slots[i]->label, FontRole::Micro);
        available -= widths[i];
    }
    while (available < 0) {
        size_t longest = 0;
        for (size_t i = 1; i < n; ++i)
            if (widths[i] > widths[longest]) longest = i;
        --widths[longest];
        ++available;
    }
    int16_t x = Layout::kPadX;
    for (size_t i = 0; i < n; ++i) {
        const auto& h = *slots[i];
        const int16_t cap = p.textWidth(h.key, FontRole::Micro) + 6;
        if (cap + 3 < widths[i]) {
            const bool down = pressed && strstr(h.key, pressed);
            p.fillRoundRect(x, cy - 5, cap, 10, 3, down ? t.accent : t.surfaceHi);
            p.drawTextMidCentered(h.key, x + cap / 2, cy, down ? t.onAccent : t.accentBright, FontRole::Micro);
            p.drawTextEllipsized(h.label, x + cap + 3, cy, widths[i] - cap - 3,
                                 t.textSecondary, FontRole::Micro);
        } else {
            p.drawTextEllipsized(h.key, x, cy, widths[i], t.accentBright, FontRole::Micro);
        }
        x += widths[i] + 6;
        if (n > 1) x += available / (n - 1);
    }
}

void drawSignalBars(BandPainter& p, const Theme& t, int16_t x, int16_t bottomY, int8_t rssi,
                    bool active, bool onAccent) {
    const uint8_t level = (rssi >= -55) ? 4 : (rssi >= -67) ? 3 : (rssi >= -80) ? 2 : 1;
    const uint16_t colOn = onAccent ? t.onAccent : (active ? t.accentBright : t.textSecondary);
    const uint16_t colOff = onAccent ? t.accentSoft : t.surfaceHi;
    for (uint8_t i = 0; i < 4; ++i) {
        const int16_t bh = static_cast<int16_t>(3 + i * 2);
        const uint16_t col = (i < level) ? colOn : colOff;
        p.fillRect(static_cast<int16_t>(x + i * 3), static_cast<int16_t>(bottomY - bh), 2, bh, col);
    }
}

void drawCard(BandPainter& p, const Theme& t, const Rect& r, bool highlighted, int16_t rad) {
    if (!p.intersects(r.y, r.h)) return;
    p.fillRoundRect(r, rad, highlighted ? t.surfaceHi : t.surface);
}

void drawListRow(BandPainter& p, const Theme& t, const Rect& r, const char* title,
                 const char* rightText, uint16_t rightColor, bool selected,
                 bool showChevron, int16_t leftPad, int16_t rightReserve) {
    if (!p.intersects(r.y, r.h)) return;
    const int16_t cy = r.midY();

    p.fillRoundRect(r, Layout::kRadius, selected ? t.accent : t.surface);

    int16_t rx = static_cast<int16_t>(r.right() - 7 - rightReserve);

    if (showChevron) {
        p.drawTextMidRight("→", rx, cy, selected ? t.onAccent : t.textDim, FontRole::Micro);
        rx = static_cast<int16_t>(rx - 10);
    }

    if (rightText && rightText[0]) {
        const uint16_t rc = selected ? t.onAccent : rightColor;
        p.drawTextMidRight(rightText, rx, cy, rc, FontRole::Micro);
        rx = static_cast<int16_t>(rx - p.textWidth(rightText, FontRole::Micro) - 7);
    }

    const int16_t maxTitleW = static_cast<int16_t>(rx - (r.x + leftPad));
    const uint16_t tc = selected ? t.onAccent : t.textPrimary;
    p.drawTextEllipsized(title, static_cast<int16_t>(r.x + leftPad), cy, maxTitleW, tc,
                         selected ? FontRole::Title : FontRole::Body);
}

void drawMenuRow(BandPainter& p, const Theme& t, const Rect& r, uint8_t number,
                 ModuleIcon icon, const char* title, const char* badge, bool selected) {
    if (!p.intersects(r.y, r.h)) return;
    const int16_t cy = r.midY();

    p.fillRoundRect(r, Layout::kRadius, selected ? t.accent : t.surface);

    // Shortcut digit 1..5
    char numStr[2] = {static_cast<char>('0' + (number % 10u)), 0};
    p.drawTextMidCentered(numStr, static_cast<int16_t>(r.x + 9), cy,
                          selected ? t.onAccent : t.textDim, FontRole::Mono);

    // Bespoke crisp 12x12 module icon (compile-time typed)
    drawModuleIcon(p, icon, static_cast<int16_t>(r.x + 24), cy,
                   selected ? t.onAccent : t.accentBright);

    int16_t rx = static_cast<int16_t>(r.right() - 7);
    if (badge && badge[0]) {
        drawBadge(p, t, rx, cy, badge, selected ? t.accent : t.textSecondary,
                  selected ? t.onAccent : t.surfaceHi);
        rx = static_cast<int16_t>(rx - p.textWidth(badge, FontRole::Micro) - 14);
    }

    const int16_t titleX = static_cast<int16_t>(r.x + 36);
    const int16_t maxTitleW = static_cast<int16_t>(rx - titleX);
    p.drawTextEllipsized(title, titleX, cy, maxTitleW,
                         selected ? t.onAccent : t.textPrimary,
                         selected ? FontRole::Title : FontRole::Body);
}

void drawKeyValueRow(BandPainter& p, const Theme& t, int16_t x, int16_t cy, int16_t w,
                     const char* key, const char* value, uint16_t valueColor) {
    if (w <= 0 || !p.intersects(static_cast<int16_t>(cy - 7), 14)) return;
    const int16_t maxKeyW = static_cast<int16_t>(w / 2);
    const int16_t rawKw = p.textWidth(key, FontRole::Micro);
    const int16_t kw = rawKw > maxKeyW ? maxKeyW : rawKw;
    if (rawKw > maxKeyW) {
        p.drawTextEllipsized(key, x, cy, maxKeyW, t.textSecondary, FontRole::Micro);
    } else {
        p.drawTextMidLeft(key, x, cy, t.textSecondary, FontRole::Micro);
    }
    const int16_t avail = static_cast<int16_t>(w - kw - 8);
    if (avail <= 0) return;
    const int16_t vw = p.textWidth(value, FontRole::Mono);
    if (vw <= avail) {
        p.drawTextMidRight(value, static_cast<int16_t>(x + w), cy, valueColor, FontRole::Mono);
    } else {
        p.drawTextEllipsized(value, static_cast<int16_t>(x + kw + 8), cy, avail, valueColor, FontRole::Mono);
    }
}

void drawProgressBar(BandPainter& p, const Theme& t, const Rect& r, uint8_t pct, uint16_t fillColor) {
    if (r.w <= 0 || r.h <= 0 || !p.intersects(r.y, r.h)) return;
    if (pct > 100) pct = 100;
    const int16_t rad = static_cast<int16_t>(r.h / 2);
    p.fillRoundRect(r, rad, t.surfaceHi);
    const int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(pct) * r.w + 50u) / 100u);
    if (fillW > 0) {
        const int16_t wClamp = fillW < r.h && fillW > 0 ? r.h : fillW;
        p.fillRoundRect(r.x, r.y, wClamp > r.w ? r.w : wClamp, r.h, rad, fillColor);
    }
}

void drawInlineSlider(BandPainter& p, const Theme& t, int16_t x, int16_t cy, int16_t w, uint8_t pct, bool focused) {
    if (pct > 100) pct = 100;
    const int16_t trackH = 3;
    const int16_t ty = static_cast<int16_t>(cy - 1);
    p.fillRoundRect(x, ty, w, trackH, 1, focused ? t.accentSoft : t.surfaceHi);
    const int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(pct) * w + 50u) / 100u);
    if (fillW > 0) {
        p.fillRoundRect(x, ty, fillW, trackH, 1, focused ? t.onAccent : t.accentBright);
    }
    const int16_t kx = static_cast<int16_t>(x + fillW);
    p.fillCircle(kx, cy, focused ? 3 : 2, focused ? t.onAccent : t.textPrimary);
}

void drawColorSwatch(BandPainter& p, int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    p.fillCircle(cx, cy, r, color);
}

void drawTogglePill(BandPainter& p, const Theme& t, int16_t rightX, int16_t cy, bool on, bool onAccent, uint8_t frame) {
    const int16_t w = 22;
    const int16_t h = 10;
    const int16_t x = static_cast<int16_t>(rightX - w);
    const int16_t y = static_cast<int16_t>(cy - h / 2);
    const uint16_t track = onAccent
        ? (on ? t.onAccent : t.accentSoft)
        : (on ? t.accent : t.surfaceHi);
    const uint16_t knob = onAccent
        ? (on ? t.accent : t.onAccent)
        : (on ? t.onAccent : t.textDim);
    p.fillRoundRect(x, y, w, h, 5, track);
    constexpr int16_t travel[] = {1, 5, 9, 11, 12};
    const int16_t delta = travel[frame < 4 ? frame : 4];
    const int16_t knobX = on ? x + 5 + delta : x + w - 5 - delta;
    p.fillCircle(knobX, cy, 3, knob);
}

void drawBadge(BandPainter& p, const Theme& t, int16_t rightX, int16_t cy, const char* label,
               uint16_t fg, uint16_t bg) {
    (void)t;
    if (!label || !label[0]) return;
    const int16_t tw = p.textWidth(label, FontRole::Micro);
    const int16_t bw = static_cast<int16_t>(tw + 8);
    const int16_t bh = 12;
    const int16_t bx = static_cast<int16_t>(rightX - bw);
    const int16_t by = static_cast<int16_t>(cy - bh / 2);
    p.fillRoundRect(bx, by, bw, bh, 3, bg);
    p.drawTextMidCentered(label, static_cast<int16_t>(bx + bw / 2), cy, fg, FontRole::Micro);
}

void drawScrollbar(BandPainter& p, const Theme& t, int16_t x, int16_t y, int16_t h,
                   uint16_t total, uint16_t visible, uint16_t offset, bool subtle) {
    if (total <= visible || visible == 0 || h <= 6) return;
    if (!p.intersects(y, h)) return;
    p.fillRect(x, y, 2, h, t.divider);
    int16_t thumbH = static_cast<int16_t>((static_cast<uint32_t>(h) * visible) / total);
    if (thumbH < 10) thumbH = 10;
    if (thumbH > h) thumbH = h;
    const uint16_t maxOffset = static_cast<uint16_t>(total - visible);
    const uint16_t clampedOffset = offset > maxOffset ? maxOffset : offset;
    const int16_t thumbY = static_cast<int16_t>(
        y + (static_cast<uint32_t>(h - thumbH) * clampedOffset) / maxOffset);
    p.fillRoundRect(x, thumbY, 2, thumbH, 1, subtle ? t.textDim : t.accentBright);
}

void drawHardwareCard(BandPainter& p, const Theme& t, const HwSpec& spec,
                         const char* statusOverride, uint8_t frame, const char* detail) {
    const Rect card = Layout::kPanel;
    drawCard(p, t, card);

    const int16_t x = static_cast<int16_t>(card.x + 11);
    const int16_t rx = static_cast<int16_t>(card.right() - 11);
    if (!p.intersects(card.y, card.h)) return;
    const bool ready = statusOverride && strcmp(statusOverride, "READY") == 0;
    const auto color = ready ? t.ok : t.warn;
    constexpr int lift[] = {0, 3, 5, 2, 0};
    drawByteMini(p, t, 32, 46 - lift[frame % 5], ready ? ByteMood::Happy : ByteMood::Curious, frame);
    p.drawTextMidLeft(ready ? "Detected" : "Required", 58, 33, color, FontRole::Micro);
    drawBadge(p, t, rx, 33, statusOverride ? statusOverride : "MISSING", t.bg, color);
    p.drawTextEllipsized(spec.component, 58, 52, rx - 58, t.textPrimary, FontRole::Title);

    p.drawHLine(x, static_cast<int16_t>(card.y + 47), static_cast<int16_t>(card.w - 22), t.divider);

    drawKeyValueRow(p, t, x, static_cast<int16_t>(card.y + 60),
                    static_cast<int16_t>(card.w - 22), "Bus", spec.busPins, t.accentBright);
    p.drawTextEllipsized(detail ? detail : spec.missingHint, x, static_cast<int16_t>(card.y + 79),
                         static_cast<int16_t>(card.w - 22), t.textSecondary, FontRole::Micro);
}

void drawEmptyState(BandPainter& p, const Theme& t, const char* title, const char* hint,
                    bool hasCat, Category cat, Rect bounds) {
    if (!p.intersects(bounds.y, bounds.h)) return;
    drawCard(p, t, bounds);
    const int16_t midX = bounds.midX();
    const int16_t baseY = bounds.midY();
    const int16_t faceY = baseY - 17;
    drawByteMini(p, t, midX, faceY, ByteMood::Sleep);
    p.drawTextMidLeft("z", midX + 19, faceY - 6, t.textDim, FontRole::Micro);
    p.drawTextMidLeft("Z", midX + 25, faceY - 13, t.accentBright, FontRole::Micro);
    if (hasCat) drawCategoryIcon(p, cat, midX - 29, faceY, t.accentBright);
    const auto centered = [&](const char* text, int16_t cy, uint16_t color, FontRole font) {
        if (!text || !text[0]) return;
        const int16_t w = bounds.w - 16;
        if (p.textWidth(text, font) > w) p.drawTextEllipsized(text, bounds.x + 8, cy, w, color, font);
        else p.drawTextMidCentered(text, midX, cy, color, font);
    };
    centered(title, baseY + 9, t.textPrimary, FontRole::Title);
    centered(hint, baseY + 25, t.textSecondary, FontRole::Micro);
}

} // namespace krax::ui
