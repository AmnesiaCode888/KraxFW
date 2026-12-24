#include "Widgets.hpp"
#include "Layout.hpp"
#include <cstdio>

namespace krax::ui {

void drawKraxMark(BandPainter& p, int16_t cx, int16_t cy, uint16_t color, int16_t s) {
    // Byte's 16x12 mark. Mirror its four stepped corners around the bridge.
    if (!p.intersects(cy - 6*s, 12*s)) return;
    p.fillRect(cx - 6*s, cy - 2*s, 12*s, 4*s, color);
    for (int side : {-1, 1}) {
        const auto block = [&](int dx, int dy, int w, int h) {
            p.fillRect(cx + (side < 0 ? -dx-w : dx)*s, cy + dy*s, w*s, h*s, color);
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
    // Open borderless canvas header — pure background + crisp bottom 1px rail
    p.fillRect(0, 0, Layout::kW, Layout::kStatusH, t.bg);

    const int16_t cy = Layout::kStatusH / 2; // 8

    if (model.isHome) {
        drawKraxMark(p, 14, cy, t.accentBright);
        p.drawTextMidLeft(model.title ? model.title : "Krax", 26, cy, t.textPrimary, FontRole::Title);
    } else {
        p.drawTextMidLeft(model.title ? model.title : "Krax", 8, cy, t.textPrimary, FontRole::Title);
    }

    // Right cluster: [context •] [heapK] [CAPS •] [pct] [mini battery]
    int16_t rx = Layout::kW - 7;

    // Minimal 14x7 battery icon (zero overlapping lightning soup)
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
    p.fillRect(batX + batW, batY + 2, 2, 3, charging ? t.accentBright : t.textSecondary);

    const int16_t innerMax = batW - 4;
    int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(model.batteryPct) * innerMax + 50u) / 100u);
    if (fillW < 1 && model.batteryPct > 0) fillW = 1;
    if (fillW > innerMax) fillW = innerMax;
    if (fillW > 0) {
        p.fillRect(batX + 2, batY + 2, fillW, batH - 4, fillCol);
    }

    rx = static_cast<int16_t>(batX - 4);

    char pctBuf[6];
    snprintf(pctBuf, sizeof(pctBuf), "%u", static_cast<unsigned>(model.batteryPct));
    p.drawTextMidRight(pctBuf, rx, cy, t.textSecondary, FontRole::Micro);
    rx = static_cast<int16_t>(rx - p.textWidth(pctBuf, FontRole::Micro) - 7);

    if (model.showHeapHud) {
        char heapBuf[12];
        snprintf(heapBuf, sizeof(heapBuf), "%luK", static_cast<unsigned long>(model.freeHeapBytes / 1024u));
        p.drawTextMidRight(heapBuf, rx, cy, t.accentBright, FontRole::Mono);
        rx = static_cast<int16_t>(rx - p.textWidth(heapBuf, FontRole::Mono) - 7);
    }

    if (model.capsLock) {
        p.drawTextMidRight("A", rx, cy, t.accentBright, FontRole::Title);
        rx = static_cast<int16_t>(rx - p.textWidth("A", FontRole::Title) - 7);
    }

    if (model.contextLabel && model.contextLabel[0]) {
        p.fillCircle(static_cast<int16_t>(rx - 2), cy, 2, model.contextColor ? model.contextColor : t.accentBright);
        p.drawTextMidRight(model.contextLabel, static_cast<int16_t>(rx - 6), cy, t.textSecondary, FontRole::Micro);
    }

    // Clean open header — only show scan progress segment when actively scanning
    if (model.scanRailPhase >= 0) {
        const int16_t railY = Layout::kStatusH - 1;
        const int16_t segW = 48;
        const int16_t travel = Layout::kW - segW;
        const int16_t sx = static_cast<int16_t>((static_cast<int32_t>(model.scanRailPhase) * travel) / 100);
        p.drawHLine(sx, railY, segW, t.accentBright);
    }
}

void drawFooterHints(BandPainter& p, const Theme& t, const KeyHint* hints, size_t count,
                     const char* toastMsg, ToastTone toastTone) {
    const int16_t fy = Layout::kFooter.y;
    const int16_t cy = static_cast<int16_t>(fy + Layout::kFooterH / 2 + 1);

    p.fillRect(0, fy, Layout::kW, Layout::kFooterH, t.bg);

    // In-place footer morph toast: NEVER covers content rows!
    if (toastMsg && toastMsg[0]) {
        uint16_t dotCol = t.accentBright;
        if (toastTone == ToastTone::Ok) dotCol = t.ok;
        else if (toastTone == ToastTone::Warn) dotCol = t.warn;
        else if (toastTone == ToastTone::Err) dotCol = t.danger;

        const int16_t maxTw = Layout::kW - 28;
        int16_t tw = p.textWidth(toastMsg, FontRole::Micro);
        if (tw > maxTw) tw = maxTw;
        const int16_t startX = static_cast<int16_t>((Layout::kW - (tw + 8)) / 2);
        p.fillCircle(static_cast<int16_t>(startX + 2), cy, 2, dotCol);
        p.drawTextEllipsized(toastMsg, static_cast<int16_t>(startX + 8), cy, maxTw, t.textPrimary, FontRole::Micro);
        return;
    }

    if (!hints || count == 0) return;

    int16_t x = 8;
    for (size_t i = 0; i < count; ++i) {
        if (!hints[i].key || !hints[i].label) continue;
        p.drawTextMidLeft(hints[i].key, x, cy, t.accentBright, FontRole::Micro);
        x = static_cast<int16_t>(x + p.textWidth(hints[i].key, FontRole::Micro) + 3);

        p.drawTextMidLeft(hints[i].label, x, cy, t.textDim, FontRole::Micro);
        x = static_cast<int16_t>(x + p.textWidth(hints[i].label, FontRole::Micro) + 11);
        if (x > Layout::kW - 14) break;
    }
}

void drawCategoryIcon(BandPainter& p, Category cat, int16_t cx, int16_t cy, uint16_t color, uint8_t scale) {
    const int16_t s = scale > 1 ? 2 : 1;
    switch (cat) {
        case Category::WiFi:
            // Balanced 1.5-2px arc weight matching BLE / Remote / System icons
            p.drawArc(cx, static_cast<int16_t>(cy + 4 * s), static_cast<int16_t>(9 * s),
                      static_cast<int16_t>(9 * s - (s > 1 ? 2 : 1)), 222.0f, 318.0f, color);
            p.drawArc(cx, static_cast<int16_t>(cy + 4 * s), static_cast<int16_t>(5 * s),
                      static_cast<int16_t>(5 * s - (s > 1 ? 2 : 1)), 222.0f, 318.0f, color);
            p.fillCircle(cx, static_cast<int16_t>(cy + 4 * s), s > 1 ? 2 : 1, color);
            break;

        case Category::Ble: {
            const int16_t h = static_cast<int16_t>(6 * s);
            const int16_t w = static_cast<int16_t>(4 * s);
            p.drawVLine(cx, static_cast<int16_t>(cy - h), static_cast<int16_t>(h * 2 + 1), color);
            p.drawLine(cx, static_cast<int16_t>(cy - h), static_cast<int16_t>(cx + w), static_cast<int16_t>(cy - h / 2), color);
            p.drawLine(static_cast<int16_t>(cx + w), static_cast<int16_t>(cy - h / 2), static_cast<int16_t>(cx - w + 1), static_cast<int16_t>(cy + h / 2), color);
            p.drawLine(cx, static_cast<int16_t>(cy + h), static_cast<int16_t>(cx + w), static_cast<int16_t>(cy + h / 2), color);
            p.drawLine(static_cast<int16_t>(cx + w), static_cast<int16_t>(cy + h / 2), static_cast<int16_t>(cx - w + 1), static_cast<int16_t>(cy - h / 2), color);
            break;
        }

        case Category::Remote:
            // Minimalist rounded keyboard outline + 3 keys + spacebar
            p.drawRoundRect(static_cast<int16_t>(cx - 7 * s), static_cast<int16_t>(cy - 5 * s),
                            static_cast<int16_t>(14 * s), static_cast<int16_t>(10 * s),
                            static_cast<int16_t>(2 * s), color);
            p.fillRect(static_cast<int16_t>(cx - 4 * s), static_cast<int16_t>(cy - 2 * s), static_cast<int16_t>(2 * s), s, color);
            p.fillRect(static_cast<int16_t>(cx - 1 * s), static_cast<int16_t>(cy - 2 * s), static_cast<int16_t>(2 * s), s, color);
            p.fillRect(static_cast<int16_t>(cx + 2 * s), static_cast<int16_t>(cy - 2 * s), static_cast<int16_t>(2 * s), s, color);
            p.fillRect(static_cast<int16_t>(cx - 4 * s), static_cast<int16_t>(cy + 1 * s), static_cast<int16_t>(8 * s), s, color);
            break;

        case Category::Signals:
            p.drawRoundRect(cx - 7*s, cy - 5*s, 15*s, 10*s, 2*s, color);
            p.drawVLine(cx, cy + 5*s, 2*s, color);
            p.drawHLine(cx - 4*s, cy + 7*s, 9*s, color);
            break;

        case Category::Addons:
            // Minimalist IC / expansion module outline with pin ticks
            p.drawRoundRect(cx - 5*s, cy - 5*s, 11*s, 11*s, 2*s, color);
            p.fillRect(cx - 2*s, cy - 2*s, 5*s, 5*s, color);
            for (int d = -3; d <= 3; d += 3) {
                p.drawVLine(cx + d*s, cy - 7*s, 2*s, color);
                p.drawVLine(cx + d*s, cy + 6*s, 2*s, color);
                p.drawHLine(cx - 7*s, cy + d*s, 2*s, color);
                p.drawHLine(cx + 6*s, cy + d*s, 2*s, color);
            }
            break;

        case Category::System:
        default: {
            // Proper 8-tooth minimalist gear (replaces 4-prong crosshair)
            const int16_t r = static_cast<int16_t>(4 * s);
            const int16_t d = static_cast<int16_t>(5 * s);
            const int16_t diag = static_cast<int16_t>(3 * s + (s > 1 ? 1 : 0));
            p.drawCircle(cx, cy, r, color);
            if (s > 1) p.drawCircle(cx, cy, static_cast<int16_t>(r - 1), color);
            p.fillRect(static_cast<int16_t>(cx - s), static_cast<int16_t>(cy - d - s), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            p.fillRect(static_cast<int16_t>(cx - s), static_cast<int16_t>(cy + d - s + 1), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            p.fillRect(static_cast<int16_t>(cx - d - s), static_cast<int16_t>(cy - s), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            p.fillRect(static_cast<int16_t>(cx + d - s + 1), static_cast<int16_t>(cy - s), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            // Diagonal teeth
            p.fillRect(static_cast<int16_t>(cx - diag - s), static_cast<int16_t>(cy - diag - s), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            p.fillRect(static_cast<int16_t>(cx + diag - s + 1), static_cast<int16_t>(cy - diag - s), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            p.fillRect(static_cast<int16_t>(cx - diag - s), static_cast<int16_t>(cy + diag - s + 1), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            p.fillRect(static_cast<int16_t>(cx + diag - s + 1), static_cast<int16_t>(cy + diag - s + 1), static_cast<int16_t>(2 * s), static_cast<int16_t>(2 * s), color);
            break;
        }
    }
}

void drawSignalBars(BandPainter& p, const Theme& t, int16_t x, int16_t bottomY, int8_t rssi, bool active) {
    const uint8_t level = (rssi >= -55) ? 4 : (rssi >= -67) ? 3 : (rssi >= -80) ? 2 : 1;
    const uint16_t colOn = active ? t.accentBright : t.textSecondary;
    for (uint8_t i = 0; i < 4; ++i) {
        const int16_t bh = static_cast<int16_t>(3 + i * 2);
        const uint16_t col = (i < level) ? colOn : t.surfaceHi;
        p.fillRect(static_cast<int16_t>(x + i * 3), static_cast<int16_t>(bottomY - bh), 2, bh, col);
    }
}

void drawCard(BandPainter& p, const Theme& t, const Rect& r, bool highlighted, int16_t rad) {
    // Borderless tonal elevation: zero hairline cage
    p.fillRoundRect(r, rad, highlighted ? t.surfaceHi : t.surface);
}

void drawListRow(BandPainter& p, const Theme& t, const Rect& r, const char* title,
                 const char* rightText, uint16_t rightColor, bool selected,
                 bool showChevron, int16_t leftPad, int16_t rightReserve) {
    const int16_t cy = r.midY();

    if (selected) {
        const uint16_t fill = t.invertSelected ? t.accent : t.surfaceAlt;
        p.fillRoundRect(r, 5, fill);
    }

    const bool inv = selected && t.invertSelected;
    int16_t rx = static_cast<int16_t>(r.right() - 7 - rightReserve);

    if (showChevron) {
        p.drawTextMidRight(">", rx, cy, inv ? t.onAccent : (selected ? t.accentBright : t.textDim), FontRole::Micro);
        rx = static_cast<int16_t>(rx - 9);
    }

    if (rightText && rightText[0]) {
        const uint16_t rc = inv ? t.onAccent : rightColor;
        p.drawTextMidRight(rightText, rx, cy, rc, FontRole::Micro);
        rx = static_cast<int16_t>(rx - p.textWidth(rightText, FontRole::Micro) - 8);
    }

    const int16_t maxTitleW = static_cast<int16_t>(rx - (r.x + leftPad));
    const uint16_t tc = inv ? t.onAccent : (selected ? t.textPrimary : t.textSecondary);
    p.drawTextEllipsized(title, static_cast<int16_t>(r.x + leftPad), cy, maxTitleW, tc,
                         selected ? FontRole::Title : FontRole::Body);
}

void drawKeyValueRow(BandPainter& p, const Theme& t, int16_t x, int16_t cy, int16_t w,
                     const char* key, const char* value, uint16_t valueColor) {
    p.drawTextMidLeft(key, x, cy, t.textSecondary, FontRole::Micro);
    const int16_t kw = p.textWidth(key, FontRole::Micro);
    const int16_t avail = static_cast<int16_t>(w - kw - 8);
    const int16_t vw = p.textWidth(value, FontRole::Mono);
    if (vw <= avail) {
        p.drawTextMidRight(value, static_cast<int16_t>(x + w), cy, valueColor, FontRole::Mono);
    } else {
        p.drawTextEllipsized(value, static_cast<int16_t>(x + kw + 8), cy, avail, valueColor, FontRole::Mono);
    }
}

void drawProgressBar(BandPainter& p, const Theme& t, const Rect& r, uint8_t pct, uint16_t fillColor) {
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
    const bool inv = focused && t.invertSelected;
    p.fillRoundRect(x, ty, w, trackH, 1, inv ? t.textDim : t.surfaceHi);
    const int16_t fillW = static_cast<int16_t>((static_cast<uint16_t>(pct) * w + 50u) / 100u);
    if (fillW > 0) {
        p.fillRoundRect(x, ty, fillW, trackH, 1, inv ? t.onAccent : t.accentBright);
    }
    const int16_t kx = static_cast<int16_t>(x + fillW);
    p.fillCircle(kx, cy, focused ? 3 : 2, inv ? t.onAccent : t.textPrimary);
}

void drawColorSwatch(BandPainter& p, int16_t cx, int16_t cy, int16_t r, uint16_t color) {
    p.fillCircle(cx, cy, r, color);
}

void drawTogglePill(BandPainter& p, const Theme& t, int16_t rightX, int16_t cy, bool on) {
    const int16_t w = 22;
    const int16_t h = 10;
    const int16_t x = static_cast<int16_t>(rightX - w);
    const int16_t y = static_cast<int16_t>(cy - h / 2);
    p.fillRoundRect(x, y, w, h, 5, on ? t.accent : t.surfaceHi);
    const int16_t knobX = on ? static_cast<int16_t>(x + w - 5) : static_cast<int16_t>(x + 5);
    p.fillCircle(knobX, cy, 3, on ? t.onAccent : t.textDim);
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
                   uint16_t total, uint16_t visible, uint16_t offset) {
    if (total <= visible || visible == 0 || h <= 6) return;
    p.fillRect(x, y, 2, h, t.divider);
    int16_t thumbH = static_cast<int16_t>((static_cast<uint32_t>(h) * visible) / total);
    if (thumbH < 10) thumbH = 10;
    const uint16_t maxOffset = static_cast<uint16_t>(total - visible);
    const int16_t thumbY = static_cast<int16_t>(
        y + (static_cast<uint32_t>(h - thumbH) * offset) / maxOffset);
    p.fillRoundRect(x, thumbY, 2, thumbH, 1, t.accentBright);
}

void drawEmptyState(BandPainter& p, const Theme& t, const char* title, const char* hint,
                    bool hasCat, Category cat) {
    const int16_t midX = Layout::kW / 2;
    const int16_t baseY = static_cast<int16_t>(Layout::kContentY + Layout::kContentH / 2);
    if (hasCat) {
        drawCategoryIcon(p, cat, midX, static_cast<int16_t>(baseY - 18), t.textDim, 1);
        p.drawTextMidCentered(title, midX, static_cast<int16_t>(baseY + 2), t.textSecondary, FontRole::Body);
        if (hint && hint[0]) {
            p.drawTextMidCentered(hint, midX, static_cast<int16_t>(baseY + 18), t.textDim, FontRole::Micro);
        }
    } else {
        p.drawTextMidCentered(title, midX, static_cast<int16_t>(baseY - 6), t.textSecondary, FontRole::Body);
        if (hint && hint[0]) {
            p.drawTextMidCentered(hint, midX, static_cast<int16_t>(baseY + 10), t.textDim, FontRole::Micro);
        }
    }
}

} // namespace krax::ui
