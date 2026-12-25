#include "WifiProbeService.hpp"
#include "WifiRawRadio.hpp"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>

namespace krax {

namespace {
constexpr uint32_t kHopIntervalMs = 320;
constexpr uint8_t kMinChannel = 1;
constexpr uint8_t kMaxChannel = 13;

WifiProbeService* s_active = nullptr;
portMUX_TYPE s_probeMux = portMUX_INITIALIZER_UNLOCKED;

void lockProbe() { portENTER_CRITICAL(&s_probeMux); }
void unlockProbe() { portEXIT_CRITICAL(&s_probeMux); }

uint8_t currentHopChannel(uint8_t hopIndex) {
    return static_cast<uint8_t>(kMinChannel + (hopIndex % (kMaxChannel - kMinChannel + 1)));
}
} // namespace

bool WifiProbeService::start(NetService& net) {
    if (radio_) return true;
    auto* radio = new WifiRawRadio(net);
    if (!radio || !radio->acquire(kMinChannel)) {
        delete radio;
        return false;
    }
    radio_ = radio;
    channel_ = kMinChannel;
    lastHopMs_ = millis();
    lockProbe();
    table_.clear();
    unlockProbe();
    wifi_promiscuous_filter_t filter{};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
    s_active = this;
    if (!radio_->setPromiscuous(filter, &WifiProbeService::promiscuousCb)) {
        s_active = nullptr;
        delete radio_;
        radio_ = nullptr;
        return false;
    }
    return true;
}

void WifiProbeService::stop() {
    s_active = nullptr;
    delete radio_;
    radio_ = nullptr;
}

void WifiProbeService::poll(uint32_t nowMs) {
    if (!radio_) return;
    if ((nowMs - lastHopMs_) < kHopIntervalMs) return;
    lastHopMs_ = nowMs;
    channel_ = currentHopChannel(static_cast<uint8_t>(channel_));
    esp_wifi_set_channel(channel_, WIFI_SECOND_CHAN_NONE);
}

void WifiProbeService::promiscuousCb(void* buf, wifi_promiscuous_pkt_type_t type) {
    if (!s_active || type != WIFI_PKT_MGMT || !buf) return;
    const auto* pkt = static_cast<const wifi_promiscuous_pkt_t*>(buf);
    constexpr uint32_t kFcsLen = 4;
    if (pkt->rx_ctrl.sig_len < 24) return;
    size_t len = pkt->rx_ctrl.sig_len > kFcsLen ? pkt->rx_ctrl.sig_len - kFcsLen : 0;
    probe::Frame f{};
    if (!probe::parseProbeRequest(pkt->payload, len, static_cast<int8_t>(pkt->rx_ctrl.rssi), f)) return;
    f.channel = s_active->channel_;
    lockProbe();
    s_active->table_.add(f, millis());
    unlockProbe();
}

uint8_t WifiProbeService::count() const {
    lockProbe();
    const uint8_t n = table_.count();
    unlockProbe();
    return n;
}

uint16_t WifiProbeService::dropped() const {
    lockProbe();
    const uint16_t n = table_.dropped();
    unlockProbe();
    return n;
}

bool WifiProbeService::get(uint8_t index, probe::ProbeTable::Device& out) const {
    lockProbe();
    const auto* d = table_.at(index);
    if (d) out = *d;
    unlockProbe();
    return d != nullptr;
}

void WifiProbeService::clear() {
    lockProbe();
    table_.clear();
    unlockProbe();
}

} // namespace krax
