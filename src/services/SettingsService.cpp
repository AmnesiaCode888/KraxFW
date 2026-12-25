#include "SettingsService.hpp"
#include "ui/Theme.hpp"

namespace krax {

namespace {
constexpr uint16_t kDimSteps[] = {0, 15, 30, 45, 60, 120, 300};
constexpr size_t kDimStepCount = sizeof(kDimSteps) / sizeof(kDimSteps[0]);

size_t findDimIdx(uint16_t sec) {
    for (size_t i = 0; i < kDimStepCount; ++i) {
        if (kDimSteps[i] >= sec) return i;
    }
    return kDimStepCount - 1;
}
} // namespace

uint8_t SettingsService::adjustBrightness(int8_t delta) {
    int16_t b = static_cast<int16_t>(config_.brightness) + delta;
    if (b < 15) b = 15;
    if (b > 100) b = 100;
    config_.brightness = static_cast<uint8_t>(b);
    hal_.display.setBrightness(config_.brightness);
    return config_.brightness;
}

uint16_t SettingsService::stepDimTimeout(int8_t dir) {
    const size_t di = findDimIdx(config_.dimTimeoutSec);
    int32_t next = static_cast<int32_t>(di) + dir;
    if (next < 0) next = static_cast<int32_t>(kDimStepCount - 1);
    if (next >= static_cast<int32_t>(kDimStepCount)) next = 0;
    config_.dimTimeoutSec = kDimSteps[next];
    return config_.dimTimeoutSec;
}

uint8_t SettingsService::stepTheme(int8_t dir) {
    int32_t next = static_cast<int32_t>(config_.themeIndex) + dir;
    if (next < 0) next = static_cast<int32_t>(ui::kThemeCount - 1);
    if (next >= static_cast<int32_t>(ui::kThemeCount)) next = 0;
    config_.themeIndex = static_cast<uint8_t>(next);
    return config_.themeIndex;
}

uint8_t SettingsService::stepHomeStyle(int8_t dir) {
    int32_t next = static_cast<int32_t>(config_.homeStyle) + dir;
    if (next < 0) next = static_cast<int32_t>(AppConfig::kHomeStyleCount - 1);
    if (next >= static_cast<int32_t>(AppConfig::kHomeStyleCount)) next = 0;
    config_.homeStyle = static_cast<uint8_t>(next);
    return config_.homeStyle;
}

void SettingsService::toggleHeapHud() {
    config_.showHeapHud = !config_.showHeapHud;
}

void SettingsService::setHeapHud(bool on) {
    config_.showHeapHud = on;
}

void SettingsService::toggleLegendNav() {
    config_.keyLegendNav = !config_.keyLegendNav;
}

void SettingsService::setLegendNav(bool on) {
    config_.keyLegendNav = on;
}

void SettingsService::resetDefaults() {
    hal_.settings.resetDefaults(config_);
    hal_.display.setBrightness(config_.brightness);
}

Error SettingsService::save() {
    return hal_.settings.save(config_);
}

void SettingsService::reboot() {
    hal_.settings.save(config_);
    hal_.power.reboot();
}

void SettingsService::deepSleep() {
    hal_.settings.save(config_);
    hal_.display.sleep();
    hal_.power.enterDeepSleep();
}

} // namespace krax
