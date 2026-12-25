#include "WifiChannelModule.hpp"
#include <WiFi.h>
#include <esp_wifi.h>

namespace krax {

void WifiChannelModule::collect(AppContext&, int n) {
    map_ = {};
    for (int i = 0; i < n; ++i) {
        const auto* ap = static_cast<const wifi_ap_record_t*>(WiFi.getScanInfoByIndex(i));
        if (ap) map_.add(ap->primary);
    }
    total_ = map_.total;
    suggested_ = map_.suggestion();
    if (!total_) manual_ = false;
    if (!manual_) cursor_ = suggested_;
}

ModuleResult WifiChannelModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (ev.type == KeyEventType::Press && (ev.code == KeyCode::Tab || ev.isSelect())) {
        refresh(ctx);
    } else if (total_ && (ev.isLeft() || ev.isRight() || ev.isUp() || ev.isDown())) {
        const int step = ev.isLeft() || ev.isUp() ? -1 : 1;
        cursor_ = 1 + (cursor_ - 1 + step + 13) % 13;
        manual_ = true;
        ctx.requestDirty(Dirty::Content);
    }
    return ModuleResult::Stay;
}

void WifiChannelModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    using ui::FontRole;
    const auto& t = ctx.getTheme(ctx.config);
    if (!total_) return empty(p, t);

    char buf[24];
    if (p.intersects(ui::Layout::kContentY + 3, 21)) {
        const unsigned n = map_.count[cursor_ - 1];
        snprintf(buf, sizeof(buf), "CH %u   %u %s", static_cast<unsigned>(cursor_), n, n == 1 ? "AP" : "APs");
        p.drawTextMidLeft(buf, 11, static_cast<int16_t>(ui::Layout::kContentY + 13), t.textPrimary, FontRole::Title);
        snprintf(buf, sizeof(buf), "BEST CH %u", static_cast<unsigned>(suggested_));
        ui::drawBadge(p, t, ui::Layout::kW - 10, static_cast<int16_t>(ui::Layout::kContentY + 13),
                      buf, t.bg, t.ok);
    }
    const ui::Rect chartCard{6, static_cast<int16_t>(ui::Layout::kContentY + 25),
                             static_cast<int16_t>(ui::Layout::kW - 12), 77};
    if (p.intersects(chartCard.y, chartCard.h)) {
        ui::drawCard(p, t, chartCard);
    }
    for (int ch = 1; ch <= 13; ++ch) {
        const int x = 18 + (ch - 1) * 17;
        const bool focus = ch == cursor_;
        const bool isSug = ch == suggested_;
        const uint16_t cnt = map_.count[ch - 1];
        const int h = (cnt * 47 + map_.highest - 1) / map_.highest;
        if (p.intersects(45, 47)) {
            p.fillRoundRect(x - 5, 45, 11, 47, 3, focus ? t.accentSoft : t.bg);
            if (h) {
                const int height = h < 4 ? 4 : h;
                uint16_t barCol = isSug ? t.ok
                                : (cnt >= 5 ? t.danger : (cnt >= 3 ? t.warn : t.accentBright));
                if (focus) barCol = t.accent;
                p.fillRoundRect(x - 5, 92 - height, 11, height, 2, barCol);
            }
        }
        if (p.intersects(96, 22)) {
            if (focus) p.fillRoundRect(x - 8, 98, 17, 15, 5, t.accent);
            snprintf(buf, sizeof(buf), "%d", ch);
            p.drawTextMidCentered(buf, x, 105,
                                  focus ? t.onAccent : (isSug ? t.ok : t.textSecondary), FontRole::Micro);
            // Subtle dot anchoring non-overlapping 2.4 GHz channels 1, 6, 11
            if (ch == 1 || ch == 6 || ch == 11) {
                p.fillCircle(x, 116, 1, isSug ? t.ok : t.textDim);
            }
        }
    }
}

const ui::KeyHint* WifiChannelModule::footerHints(size_t& count) const {
    if (!total_) return emptyHints(count);
    static constexpr ui::KeyHint hints[] = {{"← →", "Channel"}, {"Esc", "Back"}, {"Tab", "Refresh"}};
    count = busy_ ? 2 : 3;
    return hints;
}

} // namespace krax
