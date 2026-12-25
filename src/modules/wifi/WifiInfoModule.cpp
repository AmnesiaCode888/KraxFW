#include "WifiInfoModule.hpp"
#include "WifiSurvey.hpp"
#include "core/MemoryStats.hpp"
#include "services/ServiceHub.hpp"
#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>

namespace krax {

void WifiInfoModule::onEnter(AppContext& ctx) {
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);
    refresh(ctx);
}

void WifiInfoModule::refresh(AppContext& ctx) {
    uint8_t mac[6]{};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) == ESP_OK) wifi::formatMac(staMac_, mac);
    else snprintf(staMac_, sizeof(staMac_), "--");
    if (esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP) == ESP_OK) wifi::formatMac(apMac_, mac);
    else snprintf(apMac_, sizeof(apMac_), "--");
    int8_t power = 0;
    if (WiFi.mode(WIFI_STA) && esp_wifi_get_max_tx_power(&power) == ESP_OK) {
        wifi::formatPower(power_, sizeof(power_), power);
    } else {
        snprintf(power_, sizeof(power_), "--");
    }
    // Power radio right back down after reading TX power when offline (~50 KB heap & ~50 mA saved).
    const bool online = ctx.services && ctx.services->net.isOnlineMode();
    if (online) {
        WiFi.mode(WIFI_STA);
    } else {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
    }
    heapKiB_ = currentFreeHeap() / 1024u;
    lastTick_ = millis();
    ctx.requestDirty(Dirty::Content);
}

void WifiInfoModule::onTick(AppContext& ctx, uint32_t now) {
    if (wifi::elapsed(now, lastTick_) < 1000u) return;
    lastTick_ = now;
    const auto heap = currentFreeHeap() / 1024u;
    if (heap == heapKiB_) return;
    heapKiB_ = heap;
    ctx.requestDirty(Dirty::Content);
}

ModuleResult WifiInfoModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (ev.type == KeyEventType::Press && (ev.code == KeyCode::Tab || ev.isSelect())) {
        refresh(ctx);
        const bool ok = staMac_[0] != '-' && apMac_[0] != '-' && strcmp(power_, "--") != 0;
        ctx.showToastTone(ok ? "Updated" : "Some values unavailable", ok ? ToastTone::Ok : ToastTone::Warn);
    }
    return ModuleResult::Stay;
}

void WifiInfoModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const int16_t topY = static_cast<int16_t>(ui::Layout::kContentY + 6);

    const ui::Rect radioCard{6, topY, ui::Layout::kW - 12, 40};
    if (p.intersects(radioCard.y, radioCard.h)) {
        ui::drawCard(p, t, radioCard);
        const int16_t x = static_cast<int16_t>(radioCard.x + 11);
        const int16_t w = static_cast<int16_t>(radioCard.w - 22);
        p.drawTextMidLeft("2.4 GHz  b/g/n", x, static_cast<int16_t>(radioCard.y + 13),
                          t.textPrimary, ui::FontRole::Title);
        ui::drawBadge(p, t, static_cast<int16_t>(radioCard.right() - 11),
                      static_cast<int16_t>(radioCard.y + 13), "RADIO", t.onAccent, t.accent);
        ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(radioCard.y + 29), w,
                            "Max TX power", power_, t.accentBright);
    }

    const ui::Rect idCard{6, static_cast<int16_t>(topY + 46), ui::Layout::kW - 12, 49};
    if (p.intersects(idCard.y, idCard.h)) {
        ui::drawCard(p, t, idCard);
        const int16_t x = static_cast<int16_t>(idCard.x + 11);
        const int16_t w = static_cast<int16_t>(idCard.w - 22);
        ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(idCard.y + 11), w,
                            "Station MAC", staMac_, t.textPrimary);
        ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(idCard.y + 25), w,
                            "AP MAC", apMac_, t.textSecondary);
        char buf[20];
        snprintf(buf, sizeof(buf), "%lu KiB", static_cast<unsigned long>(heapKiB_));
        ui::drawKeyValueRow(p, t, x, static_cast<int16_t>(idCard.y + 39), w,
                            "Free heap", buf, t.ok);
    }
}

void WifiInfoModule::onExit(AppContext& ctx) {
    const bool online = ctx.services && ctx.services->net.isOnlineMode();
    if (online) {
        WiFi.mode(WIFI_STA);
    } else {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
    }
}

const ui::KeyHint* WifiInfoModule::footerHints(size_t& count) const {
    static constexpr ui::KeyHint hints[] = {{"Tab", "Refresh"}, {"Esc", "Back"}};
    count = 2;
    return hints;
}

} // namespace krax
