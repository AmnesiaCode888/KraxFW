#pragma once

#include "core/Config.hpp"
#include "core/Types.hpp"

namespace krax {

// Versioned, checksum-guarded NVS persistence layer (shared firmware namespace).
class SettingsStore {
public:
    Result<AppConfig> load();
    Error save(const AppConfig& cfg);
    Error resetDefaults(AppConfig& out);
};

} // namespace krax
