#pragma once

#include "Widgets.hpp"
#include "core/SignalMap.hpp"
#include <cstdio>

namespace krax::ui {

inline void drawSignalMap(BandPainter& p, const Theme& t, const SignalMap& m,
                          const char* name, bool pulse) {
    constexpr Rect board{6, 20, 138, 98};
    constexpr Rect stats{147, 20, 87, 98};
    drawCard(p, t, board);
    drawCard(p, t, stats);
    const bool lost = m.state() == SignalMap::State::Lost;
    const bool saved = m.state() == SignalMap::State::Saved;
    for (int j = 0; j < SignalMap::rows; ++j) {
        const int cy = 29 + j * 10;
        if (!p.intersects(cy - 5, 10)) continue;
        for (int i = 0; i < SignalMap::cols; ++i) {
            const int cx = 15 + i * 10;
            const int value = m.value(i, j);
            const bool here = i == m.x() && j == m.y();
            const bool best = i == m.bestX() && j == m.bestY();
            if (value != SignalMap::empty) {
                const auto color = value >= -55 ? t.ok : value >= -68 ? t.accentBright :
                                   value >= -80 ? t.accent : t.textDim;
                p.fillRoundRect(cx - 4, cy - 4, 9, 9, 2, color);
            } else {
                p.fillRect(cx - 1, cy - 1, 2, 2, t.surfaceHi);
            }
            if (best && !here) {
                p.drawHLine(cx - 2, cy, 5, t.bg);
                p.drawVLine(cx, cy - 2, 5, t.bg);
            }
            if (here) {
                p.fillCircle(cx, cy, 4, t.bg);
                p.drawCircle(cx, cy, 4, lost ? t.warn : saved ? t.ok : t.textPrimary);
                p.fillCircle(cx, cy, saved || pulse ? 2 : 1, t.textPrimary);
            }
        }
    }

    p.drawTextEllipsized(name, 153, 31, 75, t.textPrimary, FontRole::Title);
    p.drawHLine(153, 41, 75, t.divider);
    char text[32];
    if (!saved) {
        if (lost) {
            p.drawTextMidCentered("No signal", 190, 55, t.warn, FontRole::Body);
            p.drawTextMidCentered("Waiting...", 190, 74, t.textSecondary, FontRole::Micro);
        } else {
            snprintf(text, sizeof(text), "%u / %u", static_cast<unsigned>(m.progress()),
                     static_cast<unsigned>(SignalMap::required));
            p.drawTextMidCentered(text, 190, 55, t.accentBright, FontRole::Mono);
            for (int i = 0; i < SignalMap::required; ++i) {
                const auto color = i < m.progress() ? t.ok :
                                   i == m.progress() && pulse ? t.accentBright : t.surfaceHi;
                p.fillRoundRect(156 + i * 24, 67, 20, 4, 2, color);
            }
            p.drawTextMidCentered("Hold still", 190, 85, t.textPrimary, FontRole::Body);
        }
        p.drawTextMidCentered("Space retry", 190, 106, t.textSecondary, FontRole::Micro);
        return;
    }
    snprintf(text, sizeof(text), "%d dBm", m.value(m.x(), m.y()));
    p.drawTextMidCentered(text, 190, 52, t.textPrimary, FontRole::Mono);
    if (m.bestX() >= 0) {
        snprintf(text, sizeof(text), "+ Best %d", m.value(m.bestX(), m.bestY()));
        p.drawTextMidCentered(text, 190, 70, t.ok, FontRole::Micro);
        const int dx = m.bestX() - m.x(), dy = m.bestY() - m.y();
        if (dx && dy) snprintf(text, sizeof(text), "%s%d  %s%d", dx < 0 ? "←" : "→",
                              dx < 0 ? -dx : dx, dy < 0 ? "↑" : "↓", dy < 0 ? -dy : dy);
        else if (dx) snprintf(text, sizeof(text), "%s%d", dx < 0 ? "←" : "→", dx < 0 ? -dx : dx);
        else if (dy) snprintf(text, sizeof(text), "%s%d", dy < 0 ? "↑" : "↓", dy < 0 ? -dy : dy);
        else snprintf(text, sizeof(text), "Best here");
        p.drawTextMidCentered(text, 190, 86, t.accentBright, FontRole::Title);
    }
    p.drawTextMidCentered("Space retry", 190, 106, t.textSecondary, FontRole::Micro);
}

} // namespace krax::ui
