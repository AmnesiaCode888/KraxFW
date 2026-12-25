#include "WifiRawRadio.hpp"
#include "NetService.hpp"
#include <WiFi.h>
#include <esp_wifi.h>

namespace krax {

bool WifiRawRadio::acquire(uint8_t channel, bool ap) {
    if (active_) return false;
    if (channel < 1 || channel > 13) return false;
    // Legacy and UI-based Wi-Fi tools own the global promiscuous callback.
    // Refuse to steal it from an already active receiver.
    bool receiving = false;
    if (esp_wifi_get_promiscuous(&receiving) != ESP_OK || receiving) return false;

    net_.suspendAutoConnect(true);
    suspended_ = true;
    WiFi.scanDelete();
    esp_wifi_clear_ap_list();
    WiFi.disconnect(false, false);
    WiFi.mode(ap ? WIFI_AP_STA : WIFI_STA);
    const bool ready = NetService::waitForStaReady();
    active_ = ready;
    if (!ready) {
        release();
        return false;
    }
    WiFi.setSleep(false);
    esp_wifi_set_ps(WIFI_PS_NONE);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
        release();
        return false;
    }
    active_ = true;
    return true;
}

void WifiRawRadio::clearPromiscuous() {
    if (!promiscuous_) return;
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    promiscuous_ = false;
}

bool WifiRawRadio::setPromiscuous(wifi_promiscuous_filter_t filter, wifi_promiscuous_cb_t cb) {
    if (!active_ || promiscuous_ || !cb) return false;
    if (esp_wifi_set_promiscuous_rx_cb(cb) != ESP_OK ||
        esp_wifi_set_promiscuous_filter(&filter) != ESP_OK ||
        esp_wifi_set_promiscuous(true) != ESP_OK) {
        esp_wifi_set_promiscuous(false);
        esp_wifi_set_promiscuous_rx_cb(nullptr);
        return false;
    }
    promiscuous_ = true;
    return true;
}

void WifiRawRadio::release() {
    clearPromiscuous();
    if (active_) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        WiFi.scanDelete();
        WiFi.disconnect(false, false);
        WiFi.mode(WIFI_OFF);
        active_ = false;
    }
    if (suspended_) {
        net_.suspendAutoConnect(false);
        suspended_ = false;
    }
}

} // namespace krax
