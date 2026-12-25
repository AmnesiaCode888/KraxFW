#include "WifiRssiModule.hpp"
#include <WiFi.h>
#include <esp_wifi.h>

namespace krax {

void WifiRssiModule::missed() {
    if (history_.size) history_.push(wifi::SignalHistory::gap);
}

void WifiRssiModule::collect(AppContext&, int n) {
    const wifi_ap_record_t* current = nullptr;
    for (int i = 0; i < n; ++i) {
        const auto* ap = static_cast<const wifi_ap_record_t*>(WiFi.getScanInfoByIndex(i));
        if (!ap) continue;
        if (locked_) {
            if (memcmp(bssid_, ap->bssid, 6) != 0) continue;
            current = ap;
            break;
        }
        if (!current || ap->rssi > current->rssi) current = ap;
    }
    if (!current) return missed();

    if (memcmp(bssid_, current->bssid, 6) != 0) history_ = {};
    memcpy(bssid_, current->bssid, 6);
    memcpy(ssid_, current->ssid, sizeof(ssid_) - 1);
    channel_ = current->primary;
    history_.push(current->rssi);
}

bool WifiRssiModule::statusContext(const AppContext& ctx, char* out, size_t len, uint16_t& color) const {
    const auto& t = ctx.getTheme(ctx.config);
    color = failed_ ? t.warn : locked_ ? t.ok : t.accentBright;
    snprintf(out, len, "%s", failed_ ? "RETRY" : locked_ ? "LOCK" : "AUTO");
    return true;
}

ModuleResult WifiRssiModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (ev.type != KeyEventType::Press) return ModuleResult::Stay;
    if (ev.isSelect() && history_.size) {
        locked_ = !locked_;
        ctx.requestDirty(Dirty::StatusBar | Dirty::Footer);
    } else if (ev.code == KeyCode::Tab) {
        locked_ = false;
        history_ = {};
        resetLive(ctx);
    }
    return ModuleResult::Stay;
}

void WifiRssiModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    using ui::FontRole;
    const auto& t = ctx.getTheme(ctx.config);
    if (!history_.size) return empty(p, t);

    constexpr int gap = wifi::SignalHistory::gap;
    char buf[32];
    if (p.intersects(18, 38)) {
        const int latest = history_.latest();
        if (latest == gap) snprintf(buf, sizeof(buf), "--");
        else snprintf(buf, sizeof(buf), "%d", latest);
        p.drawTextMidLeft(buf, 10, 36, latest == gap ? t.warn : t.textPrimary, FontRole::Hero);
        p.drawTextMidLeft("dBm", 14 + p.textWidth(buf, FontRole::Hero), 40, t.textSecondary, FontRole::Micro);
        ui::drawBadge(p, t, 230, 29, locked_ ? "LOCK" : "AUTO",
                      locked_ ? t.bg : t.accentBright, locked_ ? t.ok : t.accentSoft);
        p.drawTextEllipsized(ssid_[0] ? ssid_ : "Hidden network", 102, 29, 92, t.textPrimary, FontRole::Title);
        if (latest == gap) snprintf(buf, sizeof(buf), "%s", failed_ ? "Retrying..." : "Signal lost");
        else snprintf(buf, sizeof(buf), "CH %u   Peak %d dBm", static_cast<unsigned>(channel_), history_.peak);
        p.drawTextMidLeft(buf, 102, 46, latest == gap ? t.warn : t.accentBright, FontRole::Micro);
    }

    const ui::Rect chartCard{6, 55, static_cast<int16_t>(ui::Layout::kW - 12), 64};
    if (!p.intersects(chartCard.y, chartCard.h)) return;
    ui::drawCard(p, t, chartCard);
    for (int i = 0; i < 3; ++i) {
        const int y = 64 + i * 24;
        p.drawTextMidRight(i == 0 ? "-30" : i == 1 ? "-60" : "-90", 28, y, t.textSecondary, FontRole::Mono);
        p.drawHLine(33, y, 193, t.divider);
    }
    constexpr int span = wifi::SignalHistory::capacity - 1;
    int prevX = 0, prevY = 0;
    for (int i = 0; i < history_.size; ++i) {
        const int sample = history_.samples[i];
        if (sample == gap) {
            prevX = 0;
            continue;
        }
        const int x = 224 - ((history_.size - 1 - i) * 188 + span / 2) / span;
        const int y = sample > -30 ? 64 : sample < -90 ? 112 : 64 + (-30 - sample) * 48 / 60;
        // Subtle vertical area shading under live RSSI trace
        if (y < 111) {
            p.drawVLine(x, static_cast<int16_t>(y + 2), static_cast<int16_t>(112 - (y + 2)), t.accentSoft);
        }
        if (prevX) {
            p.drawLine(prevX, prevY, x, y, t.accentBright);
            p.drawLine(prevX, prevY + 1, x, y + 1, t.accentBright);
        } else {
            p.fillCircle(x, y, 1, t.accentBright);
        }
        if (i + 1 == history_.size) {
            p.fillCircle(x, y, 3, t.accent);
            p.fillCircle(x, y, 1, t.onAccent);
        }
        prevX = x;
        prevY = y;
    }
}

const ui::KeyHint* WifiRssiModule::footerHints(size_t& count) const {
    if (!history_.size) return emptyHints(count);
    static constexpr ui::KeyHint automatic[] = {{"Ent", "Lock"}, {"Tab", "Reset"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint locked[] = {{"Ent", "Unlock"}, {"Tab", "Reset"}, {"Esc", "Back"}};
    count = 3;
    return locked_ ? locked : automatic;
}

} // namespace krax
