#include "WifiSurvey.hpp"
#include "core/AnimMath.hpp"
#include "core/Logger.hpp"
#include "services/ServiceHub.hpp"
#include <WiFi.h>
#include <esp_wifi.h>

namespace krax {

WifiSurvey::~WifiSurvey() {
    freeRecords();
}

void WifiSurvey::freeRecords() {
    delete[] records_;
    records_ = nullptr;
    recordCount_ = 0;
}

const wifi_ap_record_t* WifiSurvey::scanRecord(int idx) const {
    if (!records_ || idx < 0 || static_cast<uint16_t>(idx) >= recordCount_) return nullptr;
    return &records_[idx];
}

void WifiSurvey::onEnter(AppContext& ctx) {
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);
    if (ctx.services) ctx.services->net.suspendAutoConnect(true);
    refresh(ctx);
}

void WifiSurvey::refresh(AppContext& ctx) {
    if (busy_) return;
    const wifi_mode_t curMode = WiFi.getMode();
    if (!ready_ || (curMode != WIFI_STA && curMode != WIFI_AP_STA)) {
        ready_ = WiFi.mode(WIFI_STA);
    }
    if (ready_) {
        ready_ = NetService::waitForStaReady();
    }
    if (!ready_) {
        error_ = "WiFi unavailable";
        finish(ctx, WIFI_SCAN_FAILED);
        return;
    }

    if (ctx.services) {
        if (WiFi.status() != WL_CONNECTED) {
            ctx.services->net.abortConnectingForScan();
        }
    } else if (WiFi.status() != WL_CONNECTED) {
        WiFi.disconnect(false, false);
    }

    // Arduino-ESP32 2.0.17 leaves home_chan_dwell_time and the unused
    // scan time uninitialized. Keep the same active timings with IDF defaults.
    freeRecords();
    WiFi.scanDelete();
    esp_wifi_clear_ap_list();
    NetService::clearScanDone();
    scanSeq_ = NetService::currentScanSeq() + 1u;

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
    sceneFrame_ = 0;
    started_ = millis();
    busy_ = true;
    const bool wasFailed = failed_;
    failed_ = false;
    if (!live_ || !completed_ || wasFailed) {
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
    freeRecords();
    if (ready_) {
        WiFi.scanDelete();
        esp_wifi_clear_ap_list();
    }
    next_ = millis() + (failed_ ? 2000u : 250u);
    ctx.requestDirty(Dirty::All);
}

void WifiSurvey::onTick(AppContext& ctx, uint32_t now) {
    if (!busy_) {
        if (live_ && static_cast<int32_t>(now - next_) >= 0) refresh(ctx);
        return;
    }
    uint8_t scanStatus = 0;
    if (NetService::isScanDone(scanSeq_, scanStatus)) {
        if (scanStatus != 0) {
            error_ = "WiFi result error";
            finish(ctx, WIFI_SCAN_FAILED);
            return;
        }
        // If _arduino_event_task hasn't drained IDF into WiFiScanClass yet, give it a brief slice
        // so subclasses still calling WiFi.getScanInfoByIndex() see coherent records.
        uint16_t driverNum = 0;
        if (esp_wifi_scan_get_ap_num(&driverNum) == ESP_OK && driverNum > 0 && !WiFi.getScanInfoByIndex(0)) {
            for (int w = 0; w < 4; ++w) {
                delay(1);
                if (esp_wifi_scan_get_ap_num(&driverNum) != ESP_OK || driverNum == 0 || WiFi.getScanInfoByIndex(0)) {
                    break;
                }
            }
        }
        freeRecords();
        recordCount_ = NetService::takeScanRecords(records_, false);
        if (recordCount_ > 0 && !WiFi.getScanInfoByIndex(0)) {
            NetService::populateArduinoScanCache(records_, recordCount_);
        }
        finish(ctx, static_cast<int>(recordCount_));
    } else if (wifi::elapsed(now, started_) >= (live_ ? 8000u : 12000u)) {
        error_ = "WiFi scan timed out";
        KRAX_LOGW("WiFi", "timeout after %lu ms", static_cast<unsigned long>(now - started_));
        finish(ctx, WIFI_SCAN_FAILED);
    } else if (!completed_ || !live_) {
        // Latch one pose across all 16px strips, even after a slow input tick.
        const auto frame = stepPhase(wifi::elapsed(now, started_), 90u, 12u);
        if (sceneFrame_ != frame) {
            sceneFrame_ = frame;
            ctx.requestDirty(Dirty::Content);
        }
    }
}

void WifiSurvey::onExit(AppContext& ctx) {
    if (ctx.services) ctx.services->net.suspendAutoConnect(false);
    freeRecords();
    if (!ready_) return;
    if (busy_) {
        esp_wifi_scan_stop();
        busy_ = false;
    }
    esp_wifi_clear_ap_list();
    WiFi.scanDelete();
    const bool online = ctx.services && ctx.services->net.isOnlineMode();
    if (online) {
        WiFi.mode(WIFI_STA);
    } else {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
    }
}

int8_t WifiSurvey::scanRailPhase(uint32_t now) const {
    if (!busy_) return -1;
    return pingPongPhase(wifi::elapsed(now, started_));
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
    if (initial) {
        ui::drawConnectScene(p, t, ui::ConnectScene::WifiScan,
                             "Scanning WiFi...", "2.4 GHz spectrum", nullptr,
                             sceneFrame_);
        return;
    }
    if (failed_) {
        ui::drawCard(p, t, ui::Layout::kPanel);
        p.fillCircle(120, 48, 13, t.accentSoft);
        ui::drawCategoryIcon(p, Category::WiFi, 120, 48, t.warn, 1);
        p.drawTextMidCentered(error_, 120, 72, t.textPrimary, ui::FontRole::Title);
        p.drawTextMidCentered(live_ ? "Retrying automatically" : "Tab to try again",
                              120, 89, t.textSecondary, ui::FontRole::Micro);
        return;
    }
    ui::drawEmptyState(p, t, "No networks", live_ ? "Retrying automatically" : "Tab to try again",
                       true, Category::WiFi);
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
