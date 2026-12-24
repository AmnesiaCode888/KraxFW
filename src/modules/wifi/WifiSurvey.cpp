#include "WifiSurvey.hpp"
#include "core/Logger.hpp"
#include <WiFi.h>
#include <esp_wifi.h>

namespace krax {

void WifiSurvey::onEnter(AppContext& ctx) {
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);
    refresh(ctx);
}

void WifiSurvey::refresh(AppContext& ctx) {
    if (busy_) return;
    if (!ready_) {
        ready_ = WiFi.mode(WIFI_STA);
        if (ready_) WiFi.disconnect(false, false);
    }
    if (!ready_) {
        error_ = "WiFi unavailable";
        finish(ctx, WIFI_SCAN_FAILED);
        return;
    }

    // Arduino-ESP32 2.0.17 leaves home_chan_dwell_time and the unused
    // scan time uninitialized. Keep the same active timings with IDF defaults.
    WiFi.scanDelete();
    wifi_scan_config_t config{};
    config.show_hidden = true;
    config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    config.scan_time.active.min = 100;
    config.scan_time.active.max = live_ ? 120 : 300;
    const esp_err_t rc = esp_wifi_scan_start(&config, false);
    if (rc != ESP_OK) {
        error_ = rc == ESP_ERR_WIFI_STATE ? "WiFi busy" : "Cannot start WiFi scan";
        KRAX_LOGW("WiFi", "start: %s", esp_err_to_name(rc));
        finish(ctx, WIFI_SCAN_FAILED);
        return;
    }
    started_ = millis();
    busy_ = true;
    if (!live_ || !completed_) {
        failed_ = false;
        ctx.requestDirty(Dirty::All);
    } else {
        ctx.requestDirty(Dirty::StatusBar);
    }
}

void WifiSurvey::resetLive(AppContext& ctx) {
    completed_ = false;
    failed_ = false;
    total_ = 0;
    refresh(ctx);
    ctx.requestDirty(Dirty::All);
}

void WifiSurvey::finish(AppContext& ctx, int n) {
    const bool wasRunning = busy_;
    busy_ = false;
    completed_ = true;
    failed_ = n < 0;
    if (failed_) {
        if (wasRunning) esp_wifi_scan_stop();
        missed();
        if (!live_ && total_) ctx.showToastTone("Update failed. Last results shown", ToastTone::Warn);
    } else {
        total_ = static_cast<uint16_t>(n);
        collect(ctx, n);
    }
    if (ready_) WiFi.scanDelete();
    next_ = millis() + (failed_ ? 2000u : 250u);
    ctx.requestDirty(Dirty::All);
}

void WifiSurvey::onTick(AppContext& ctx, uint32_t now) {
    if (!busy_) {
        if (live_ && static_cast<int32_t>(now - next_) >= 0) refresh(ctx);
        return;
    }
    // Arduino's event handler publishes this flag after it owns the records.
    // Direct IDF starts do not set Arduino's WIFI_SCANNING_BIT.
    if (WiFi.getStatusBits() & WIFI_SCAN_DONE_BIT) {
        error_ = "WiFi result error";
        finish(ctx, WiFi.scanComplete());
    } else if (wifi::elapsed(now, started_) >= (live_ ? 8000u : 12000u)) {
        error_ = "WiFi scan timed out";
        KRAX_LOGW("WiFi", "timeout after %lu ms", static_cast<unsigned long>(now - started_));
        finish(ctx, WIFI_SCAN_FAILED);
    }
}

void WifiSurvey::onExit(AppContext&) {
    if (!ready_) return;
    if (busy_) esp_wifi_scan_stop();
    WiFi.scanDelete();
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
}

int8_t WifiSurvey::scanRailPhase(uint32_t now) const {
    if (!busy_) return -1;
    const uint32_t pos = wifi::elapsed(now, started_) / 10u % 200u;
    return static_cast<int8_t>(pos <= 100u ? pos : 200u - pos);
}

bool WifiSurvey::statusContext(const AppContext& ctx, char* out, size_t len, uint16_t& color) const {
    const auto& t = ctx.getTheme(ctx.config);
    color = failed_ ? t.warn : t.accentBright;
    if (failed_) snprintf(out, len, "%s", total_ ? "STALE" : "ERROR");
    else if (busy_) snprintf(out, len, "%s", total_ ? "UPDATE" : "SCAN");
    else snprintf(out, len, "%u AP", static_cast<unsigned>(total_));
    return true;
}

void WifiSurvey::empty(ui::BandPainter& p, const ui::Theme& t) const {
    const bool initial = busy_ && (!live_ || !completed_);
    ui::drawCategoryIcon(p, Category::WiFi, 120, 47, failed_ ? t.warn : t.accentBright, 1);
    p.drawTextMidCentered(failed_ ? error_ : initial ? "Scanning..." : "No networks",
                          120, 71, t.textPrimary, ui::FontRole::Title);
    p.drawTextMidCentered(initial ? "2.4 GHz" : live_ ? "Retrying automatically" : "Tab to try again",
                          120, 88, t.textSecondary, ui::FontRole::Micro);
}

const ui::KeyHint* WifiSurvey::emptyHints(size_t& count) const {
    static constexpr ui::KeyHint hints[] = {{"Tab", "Retry"}, {"Esc", "Back"}};
    count = busy_ || live_ ? 1 : 2;
    return hints + (2 - count);
}

void wifi::formatMac(char (&out)[18], const uint8_t* mac) {
    snprintf(out, sizeof(out), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void wifi::drawMetric(ui::BandPainter& p, const ui::Theme& t, int y, const char* label,
                      const char* value, bool highlight, bool mono) {
    p.drawTextMidLeft(label, 12, y, t.textSecondary, ui::FontRole::Body);
    p.drawTextMidRight(value, 228, y, highlight ? t.accentBright : t.textPrimary,
                       mono ? ui::FontRole::Mono : ui::FontRole::Title);
}

} // namespace krax
