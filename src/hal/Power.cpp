#include "Power.hpp"
#include "BoardPins.hpp"
#include "core/Logger.hpp"
#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_system.h>

namespace krax {

static constexpr uint32_t kSampleIntervalMs = 2000;
static constexpr uint32_t kTrendWindowMs    = 15000;
static constexpr uint8_t  kBurstSamples     = 4;

void Power::begin() {
    analogReadResolution(12);
    analogSetPinAttenuation(BoardPins::kBatAdc, ADC_11db);
    pinMode(BoardPins::kBatAdc, INPUT);
    update(millis(), true);
    KRAX_LOGI("PWR", "Battery %u mV (%u%%) state=%s",
               data_.filteredMv, data_.percent, powerStateLabel(data_.state));
}

uint16_t Power::sampleBatteryMvRaw() {
    uint16_t samples[kBurstSamples]{};
    for (uint8_t i = 0; i < kBurstSamples; ++i) {
        const uint32_t pinMv = analogReadMilliVolts(BoardPins::kBatAdc);
        samples[i] = static_cast<uint16_t>(pinMv * BoardPins::kBatDividerMul);
    }
    return power_math::trimmedMean(samples, kBurstSamples);
}

bool Power::update(uint32_t nowMs, bool force) {
    if (!force && data_.initialized && (nowMs - lastSampleMs_) < kSampleIntervalMs) {
        return false;
    }
    lastSampleMs_ = nowMs;

    const uint16_t raw = sampleBatteryMvRaw();
    const uint16_t filt = ema_.update(raw);
    const uint8_t pct = power_math::mvToPercent(filt);

    const uint8_t prevPct = data_.percent;
    const PowerState prevState = data_.state;

    data_.rawMv = raw;
    data_.filteredMv = filt;
    data_.percent = pct;

    if (!data_.initialized) {
        data_.initialized = true;
        data_.minMv = filt;
        data_.maxMv = filt;
        baselineMv_ = filt;
        windowStartMs_ = nowMs;
        windowSamples_ = 1;
        data_.deltaMv = 0;
        data_.state = power_math::estimatePowerState(filt, 0, 1);
        return true;
    }

    if (filt < data_.minMv) data_.minMv = filt;
    if (filt > data_.maxMv) data_.maxMv = filt;

    ++windowSamples_;
    data_.deltaMv = static_cast<int16_t>(static_cast<int32_t>(filt) - static_cast<int32_t>(baselineMv_));
    const PowerState nextState = power_math::estimatePowerState(filt, data_.deltaMv, windowSamples_);
    // Avoid flickering back to Unknown after each 15s trend window rollover
    if (nextState != PowerState::Unknown || data_.state == PowerState::Unknown) {
        data_.state = nextState;
    }

    if ((nowMs - windowStartMs_) >= kTrendWindowMs) {
        baselineMv_ = filt;
        windowStartMs_ = nowMs;
        windowSamples_ = 1;
    }

    return (pct != prevPct) || (data_.state != prevState);
}

void Power::resetMinMax() {
    if (data_.initialized) {
        data_.minMv = data_.filteredMv;
        data_.maxMv = data_.filteredMv;
        baselineMv_ = data_.filteredMv;
        data_.deltaMv = 0;
        windowStartMs_ = millis();
        windowSamples_ = 1;
    }
}

void Power::enterDeepSleep() {
    KRAX_LOGI("PWR", "Entering deep sleep (wake on BtnG0 LOW)");
    delay(20);
    // Wake on side/boot button G0 pulled LOW
    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(BoardPins::kBtnG0), 0);
    esp_deep_sleep_start();
}

void Power::reboot() {
    KRAX_LOGI("PWR", "Rebooting...");
    delay(20);
    esp_restart();
}

} // namespace krax
