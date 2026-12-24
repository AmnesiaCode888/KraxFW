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
    if (p.intersects(20, 21)) {
        const unsigned n = map_.count[cursor_ - 1];
        snprintf(buf, sizeof(buf), "CH %u   %u %s", static_cast<unsigned>(cursor_), n, n == 1 ? "AP" : "APs");
        p.drawTextMidLeft(buf, 11, 31, t.textPrimary, FontRole::Title);
        snprintf(buf, sizeof(buf), "Suggested  %u", static_cast<unsigned>(suggested_));
        p.drawTextMidRight(buf, 229, 31, t.accentBright, FontRole::Body);
    }
    for (int ch = 1; ch <= 13; ++ch) {
        const int x = 18 + (ch - 1) * 17;
        const bool focus = ch == cursor_;
        const int h = (map_.count[ch - 1] * 49 + map_.highest - 1) / map_.highest;
        p.fillRoundRect(x - 5, 46, 11, 49, 3, focus ? t.accentSoft : t.surface);
        if (h) {
            const int height = h < 4 ? 4 : h;
            p.fillRoundRect(x - 5, 95 - height, 11, height, 2, focus ? t.accent : t.accentBright);
        }
        if (p.intersects(99, 18)) {
            if (focus) p.fillRoundRect(x - 8, 100, 17, 16, 5, t.accent);
            snprintf(buf, sizeof(buf), "%d", ch);
            p.drawTextMidCentered(buf, x, 108, focus ? t.onAccent : t.textSecondary, FontRole::Micro);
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
