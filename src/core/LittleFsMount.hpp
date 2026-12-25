#pragma once

#include <LittleFS.h>
extern "C" {
#include <esp_littlefs.h>
#include <esp_partition.h>
}

namespace krax {

/// Mounts the on-flash LittleFS partition using the exact partition label declared
/// in partitions_8MB.csv ("littlefs"), with fallbacks for stock tables ("spiffs"
/// or any DATA/SPIFFS partition). Arduino-ESP32 defaults partitionLabel to "spiffs",
/// which fails with ESP_ERR_NOT_FOUND when the partition table names it "littlefs".
inline bool ensureLittleFsMounted(bool formatOnFail = true) {
    static const char* s_activeLabel = nullptr;
    if (s_activeLabel && esp_littlefs_mounted(s_activeLabel)) {
        return true;
    }

    const char* label = nullptr;
    if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "littlefs")) {
        label = "littlefs";
    } else if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs")) {
        label = "spiffs";
    } else {
        const esp_partition_t* anySpiffs = esp_partition_find_first(
            ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
        label = (anySpiffs && anySpiffs->label[0] != '\0') ? anySpiffs->label : "spiffs";
    }

    if (LittleFS.begin(formatOnFail, "/littlefs", 10, label)) {
        s_activeLabel = label;
        return true;
    }
    return false;
}

} // namespace krax
