#include "WifiInfoModule.hpp"
#include "WifiSurvey.hpp"
#include "core/MemoryStats.hpp"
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
    wifi::drawMetric(p, t, 28, "Band", "2.4 GHz  b/g/n", true);
    wifi::drawMetric(p, t, 47, "Max TX power", power_);
    p.drawHLine(12, 57, 216, t.divider);
    wifi::drawMetric(p, t, 68, "Station MAC", staMac_, false, true);
    wifi::drawMetric(p, t, 87, "AP MAC", apMac_, false, true);
    p.drawHLine(12, 97, 216, t.divider);
    char buf[20];
    snprintf(buf, sizeof(buf), "%lu KiB", static_cast<unsigned long>(heapKiB_));
    wifi::drawMetric(p, t, 109, "Free heap", buf, true);
}

void WifiInfoModule::onExit(AppContext&) {
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
}

const ui::KeyHint* WifiInfoModule::footerHints(size_t& count) const {
    static constexpr ui::KeyHint hints[] = {{"Tab", "Refresh"}, {"Esc", "Back"}};
    count = 2;
    return hints;
}

} // namespace krax
