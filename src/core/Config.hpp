#pragma once

#include <cstdint>

namespace krax {

struct AppConfig {
    static constexpr uint16_t kSchemaVersion = 4;
    static constexpr uint8_t kThemeCount = 12;
    static constexpr uint8_t kHomeStyleCount = 4;

    uint16_t version = kSchemaVersion;
    uint8_t brightness = 90;      // 15..100 %
    uint16_t dimTimeoutSec = 0;   // 0 = disabled by default (15..300 s optional)
    uint8_t themeIndex = 0;       // 0 = Krax Blue (default) .. 10 = Mono, 11 = Light
    bool showHeapHud = false;     // Compact free KB indicator in status bar
    bool keyLegendNav = true;     // Allow bare ; . , / keys for menu navigation

    uint8_t remoteProfile = 0;   // Windows, macOS, Linux
    uint8_t pointerSpeed = 1;    // Fine, normal, fast
    uint8_t favorites[8]{};      // Stable Remote action IDs, zero = empty
    uint8_t homeStyle = 0;       // 0 = Krax, 1 = Deck, 2 = Cyber, 3 = Orbit

    void sanitize() {
        if (brightness < 15) brightness = 15;
        if (brightness > 100) brightness = 100;
        if (dimTimeoutSec > 300) dimTimeoutSec = 300;
        if (themeIndex >= kThemeCount) themeIndex = 0;
        if (remoteProfile >= 3) remoteProfile = 0;
        if (pointerSpeed >= 3) pointerSpeed = 1;
        if (homeStyle >= kHomeStyleCount) homeStyle = 0;
        version = kSchemaVersion;
    }
};

} // namespace krax
