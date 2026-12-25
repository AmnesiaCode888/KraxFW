#pragma once

#include <cstddef>
#include <cstdint>

namespace krax {

// RAM-only bounded store for captive-portal submissions.
// Secrets are never printed to Serial and disappear on reboot.
class PortalSubmissionStore {
public:
    static constexpr uint8_t kMaxEntries = 8;

    struct Entry {
        char ssid[33]{};
        char pass[64]{};
    };

    static bool add(const char* ssid, const char* pass);
    static void clear();
    static uint8_t count();
    static bool get(uint8_t index, Entry& out);
};

} // namespace krax
