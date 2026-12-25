#include "WifiSpoofService.hpp"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#include <freertos/semphr.h>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace krax {

namespace {

constexpr uint32_t kBeaconIntervalMs = 80;
constexpr const char* kSsidPresets[] = {
    "KraxAP",
    "Free_WiFi",
    "Guest_Net",
    "Starbucks",
    "Airport_WiFi",
};
constexpr size_t kPresetCount = sizeof(kSsidPresets) / sizeof(kSsidPresets[0]);

portMUX_TYPE s_cfgMux = portMUX_INITIALIZER_UNLOCKED;
std::atomic<TaskHandle_t> s_task{nullptr};
SemaphoreHandle_t s_doneSem = nullptr;
StaticSemaphore_t s_doneSemBuf{};
std::atomic<bool> s_run{false};
std::atomic<uint8_t> s_count{10};
std::atomic<uint8_t> s_channel{1};
std::atomic<uint32_t> s_txPackets{0};
char s_baseName[33] = "KraxAP";

uint8_t s_beacon[128]{};
size_t s_beaconLen = 0;
uint8_t s_macPrefix[5] = {0x2A, 0xC4, 0x9E, 0x11, 0x22};
uint16_t s_seq[WifiSpoofService::kMaxCount]{};

void randomizeMacPrefix() {
    esp_fill_random(s_macPrefix, sizeof(s_macPrefix));
    s_macPrefix[0] = static_cast<uint8_t>((s_macPrefix[0] & 0xFCu) | 0x02u);
    memset(s_seq, 0, sizeof(s_seq));
}

void buildBeaconHeader() {
    size_t i = 0;
    s_beacon[i++] = 0x80;
    s_beacon[i++] = 0x00;
    s_beacon[i++] = 0x00; s_beacon[i++] = 0x00;
    for (uint8_t d = 0; d < 6; ++d) s_beacon[i++] = 0xFF;
    for (uint8_t b = 0; b < 5; ++b) s_beacon[i++] = s_macPrefix[b];
    s_beacon[i++] = 0x00;
    for (uint8_t b = 0; b < 5; ++b) s_beacon[i++] = s_macPrefix[b];
    s_beacon[i++] = 0x00;
    s_beacon[i++] = 0x00; s_beacon[i++] = 0x00;
    for (uint8_t d = 0; d < 8; ++d) s_beacon[i++] = 0x00;
    s_beacon[i++] = 0x64; s_beacon[i++] = 0x00;
    s_beacon[i++] = 0x01; s_beacon[i++] = 0x00;
}

void buildBeaconFrame(const char* ssid, uint8_t len, uint8_t channel, uint8_t apIdx) {
    s_beacon[15] = apIdx;
    s_beacon[21] = apIdx;

    const uint16_t seq = static_cast<uint16_t>((s_seq[apIdx]++ & 0x0FFFu) << 4);
    s_beacon[22] = static_cast<uint8_t>(seq & 0xFFu);
    s_beacon[23] = static_cast<uint8_t>(seq >> 8);

    const uint64_t tsf = static_cast<uint64_t>(esp_timer_get_time());
    for (uint8_t b = 0; b < 8; ++b) {
        s_beacon[24 + b] = static_cast<uint8_t>((tsf >> (b * 8)) & 0xFFu);
    }

    size_t i = 36;
    s_beacon[i++] = 0x00;
    s_beacon[i++] = len;
    memcpy(&s_beacon[i], ssid, len);
    i += len;
    s_beacon[i++] = 0x01; s_beacon[i++] = 0x08;
    s_beacon[i++] = 0x82; s_beacon[i++] = 0x84;
    s_beacon[i++] = 0x8B; s_beacon[i++] = 0x96;
    s_beacon[i++] = 0x0C; s_beacon[i++] = 0x12;
    s_beacon[i++] = 0x18; s_beacon[i++] = 0x24;
    s_beacon[i++] = 0x03; s_beacon[i++] = 0x01; s_beacon[i++] = channel;
    s_beacon[i++] = 0x32; s_beacon[i++] = 0x04;
    s_beacon[i++] = 0x30; s_beacon[i++] = 0x48;
    s_beacon[i++] = 0x60; s_beacon[i++] = 0x6C;
    s_beaconLen = i;
}

void beaconTaskLoop(void*) {
    buildBeaconHeader();
    uint8_t curChan = s_channel;
    esp_wifi_set_channel(curChan, WIFI_SECOND_CHAN_NONE);

    while (s_run.load(std::memory_order_acquire)) {
        const uint8_t ch = s_channel.load(std::memory_order_relaxed);
        if (ch != curChan && ch >= 1 && ch <= WifiSpoofService::kMaxChannel) {
            curChan = ch;
            esp_wifi_set_channel(curChan, WIFI_SECOND_CHAN_NONE);
        }
        const uint8_t n = s_count.load(std::memory_order_relaxed);
        if (n > 0) {
            char baseCopy[WifiSpoofService::kMaxSsidLen + 1]{};
            portENTER_CRITICAL(&s_cfgMux);
            memcpy(baseCopy, s_baseName, sizeof(baseCopy) - 1);
            portEXIT_CRITICAL(&s_cfgMux);
            baseCopy[sizeof(baseCopy) - 1] = '\0';

            for (uint8_t idx = 0; idx < n && s_run.load(std::memory_order_acquire); ++idx) {
                char ssid[WifiSpoofService::kMaxSsidLen + 1];
                const size_t blen = strnlen(baseCopy, WifiSpoofService::kMaxSsidLen);
                if (idx == 0) {
                    memcpy(ssid, baseCopy, blen);
                    ssid[blen] = '\0';
                } else {
                    snprintf(ssid, sizeof(ssid), "%.*s-%u",
                             static_cast<int>(WifiSpoofService::kMaxSsidLen - 5), baseCopy,
                             static_cast<unsigned>(idx + 1));
                }
                const size_t slen = strnlen(ssid, WifiSpoofService::kMaxSsidLen);
                buildBeaconFrame(ssid, static_cast<uint8_t>(slen), curChan, idx);

                esp_err_t rc = esp_wifi_80211_tx(WIFI_IF_STA, s_beacon,
                                                 static_cast<int32_t>(s_beaconLen), false);
                if (rc == ESP_ERR_NO_MEM || rc == ESP_ERR_WIFI_WOULD_BLOCK) {
                    vTaskDelay(1);
                    if (s_run.load(std::memory_order_acquire)) {
                        rc = esp_wifi_80211_tx(WIFI_IF_STA, s_beacon,
                                               static_cast<int32_t>(s_beaconLen), false);
                    }
                }
                if (rc == ESP_OK) {
                    s_txPackets.fetch_add(1, std::memory_order_relaxed);
                }
                if ((idx & 0x03u) == 0x03u && s_run.load(std::memory_order_acquire)) {
                    vTaskDelay(1);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(kBeaconIntervalMs));
    }
    s_task.store(nullptr, std::memory_order_release);
    if (s_doneSem) xSemaphoreGive(s_doneSem);
    vTaskDelete(nullptr);
}

} // namespace

bool WifiSpoofService::start(const char* baseName, uint8_t count, uint8_t channel) {
    if (s_run.load(std::memory_order_acquire) || s_task.load(std::memory_order_acquire) != nullptr) return true;

    if (!s_doneSem) {
        s_doneSem = xSemaphoreCreateBinaryStatic(&s_doneSemBuf);
    }
    if (s_doneSem) xSemaphoreTake(s_doneSem, 0);

    setBaseName(baseName && baseName[0] ? baseName : "KraxAP");
    setCount(count);
    setChannel(channel);
    s_txPackets.store(0, std::memory_order_relaxed);
    randomizeMacPrefix();

    if (!WiFi.mode(WIFI_STA)) return false;
    WiFi.scanDelete();
    WiFi.disconnect(false);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_channel(s_channel.load(std::memory_order_relaxed), WIFI_SECOND_CHAN_NONE);

    s_run.store(true, std::memory_order_release);
    TaskHandle_t handle = nullptr;
    if (xTaskCreatePinnedToCore(beaconTaskLoop, "beacon", 4096, nullptr,
                                5, &handle, 1) != pdPASS) {
        s_run.store(false, std::memory_order_release);
        s_task.store(nullptr, std::memory_order_release);
        WiFi.mode(WIFI_OFF);
        return false;
    }
    s_task.store(handle, std::memory_order_release);
    return true;
}

void WifiSpoofService::stop(bool keepWifiOn) {
    s_run.store(false, std::memory_order_release);
    if (s_task.load(std::memory_order_acquire) != nullptr) {
        if (s_doneSem) {
            xSemaphoreTake(s_doneSem, pdMS_TO_TICKS(1000));
        }
        while (s_task.load(std::memory_order_acquire) != nullptr) {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
    if (keepWifiOn) {
        WiFi.mode(WIFI_STA);
    } else {
        WiFi.disconnect(false);
        WiFi.mode(WIFI_OFF);
    }
}

bool WifiSpoofService::isRunning() const {
    return s_run.load(std::memory_order_acquire);
}

void WifiSpoofService::setCount(uint8_t count) {
    if (count < 1) count = 1;
    if (count > kMaxCount) count = kMaxCount;
    s_count.store(count, std::memory_order_relaxed);
}

void WifiSpoofService::setChannel(uint8_t channel) {
    if (channel < 1) channel = 1;
    if (channel > kMaxChannel) channel = kMaxChannel;
    s_channel.store(channel, std::memory_order_relaxed);
}

void WifiSpoofService::setBaseName(const char* name) {
    if (!name || !name[0]) return;
    portENTER_CRITICAL(&s_cfgMux);
    strncpy(s_baseName, name, sizeof(s_baseName) - 1);
    s_baseName[sizeof(s_baseName) - 1] = '\0';
    portEXIT_CRITICAL(&s_cfgMux);
}

uint8_t WifiSpoofService::count() const { return s_count.load(std::memory_order_relaxed); }
uint8_t WifiSpoofService::channel() const { return s_channel.load(std::memory_order_relaxed); }
const char* WifiSpoofService::baseName() const { return s_baseName; }
uint32_t WifiSpoofService::txPackets() const { return s_txPackets.load(std::memory_order_relaxed); }

void WifiSpoofService::cyclePreset(char* outName, size_t maxLen, int8_t dir) {
    if (!outName || maxLen < 2) return;
    int curIdx = -1;
    for (size_t i = 0; i < kPresetCount; ++i) {
        if (strcmp(outName, kSsidPresets[i]) == 0) {
            curIdx = static_cast<int>(i);
            break;
        }
    }
    int next = 0;
    if (curIdx >= 0) {
        next = (curIdx + dir + static_cast<int>(kPresetCount)) % static_cast<int>(kPresetCount);
    }
    strncpy(outName, kSsidPresets[next], maxLen - 1);
    outName[maxLen - 1] = '\0';
}

uint16_t WifiSpoofService::channelFreqMhz(uint8_t channel) {
    return static_cast<uint16_t>(2407u + static_cast<uint16_t>(channel) * 5u);
}

const char* WifiSpoofService::previewName(const char* base, uint8_t count, char* out, size_t maxLen) {
    const char* b = (base && base[0]) ? base : "KraxAP";
    if (count <= 1) {
        snprintf(out, maxLen, "Preview: %s", b);
    } else {
        snprintf(out, maxLen, "Preview: %s, %s-2 .. %s-%u", b, b, b, static_cast<unsigned>(count));
    }
    return out;
}

} // namespace krax
