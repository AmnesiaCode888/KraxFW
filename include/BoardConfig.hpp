#pragma once

#include <cstdint>

namespace krax {

struct FirmwareInfo {
    static constexpr const char* kName = "KraxFW";
    static constexpr const char* kVersion = "0.2.1";
    static constexpr const char* kBoardName = "Cardputer-Adv";
    static constexpr const char* kStorageNamespace = "kraxfw";
    static constexpr uint32_t kBuildMagic = 0x4B524158u; // "KRAX"
};

struct DisplayMetrics {
    static constexpr int16_t kWidth = 240;
    static constexpr int16_t kHeight = 135;
    static constexpr int16_t kStripHeight = 16; // 240 * 16 * 2B = 7,680 B static SRAM
};

#ifndef KRAX_LOG_LEVEL
#define KRAX_LOG_LEVEL 3
#endif

} // namespace krax
