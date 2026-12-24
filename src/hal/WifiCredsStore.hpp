#pragma once

#include "core/Types.hpp"
#include <cstddef>
#include <cstdint>

namespace krax {

struct WifiCredential {
    char ssid[33]{};
    char password[65]{};
};

// Separate NVS record ("wifi_v1" in the firmware namespace) so AppConfig schema v3 stays untouched.
class WifiCredsStore {
public:
    static constexpr size_t kMaxSaved = 6;

    struct List {
        uint8_t count = 0;
        WifiCredential entries[kMaxSaved]{};
    };

    Result<List> load() const;
    Error save(const List& list) const;

    Error upsert(const char* ssid, const char* password) const;
    Error remove(const char* ssid) const;
    bool find(const char* ssid, char (&outPass)[65]) const;
};

} // namespace krax
