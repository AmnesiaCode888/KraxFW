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
        p.drawTextEllipsized(ssid_[0] ? ssid_ : "Hidden network", 102, 29, 128, t.textPrimary, FontRole::Title);
        if (latest == gap) snprintf(buf, sizeof(buf), "%s", failed_ ? "Retrying..." : "Signal lost");
        else snprintf(buf, sizeof(buf), "CH %u   Peak %d dBm", static_cast<unsigned>(channel_), history_.peak);
        p.drawTextMidLeft(buf, 102, 46, latest == gap ? t.warn : t.accentBright, FontRole::Micro);
    }

    if (!p.intersects(55, 66)) return;
    for (int i = 0; i < 3; ++i) {
        const int y = 62 + i * 26;
        p.drawTextMidRight(i == 0 ? "-30" : i == 1 ? "-60" : "-90", 26, y, t.textSecondary, FontRole::Mono);
        p.drawHLine(32, y, 197, t.divider);
    }
    constexpr int span = wifi::SignalHistory::capacity - 1;
    int prevX = 0, prevY = 0;
    for (int i = 0; i < history_.size; ++i) {
        const int sample = history_.samples[i];
        if (sample == gap) {
            prevX = 0;
            continue;
        }
        const int x = 226 - ((history_.size - 1 - i) * 192 + span / 2) / span;
        const int y = sample > -30 ? 62 : sample < -90 ? 114 : 62 + (-30 - sample) * 52 / 60;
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
