#include "PortalSubmissionStore.hpp"
#include <cstring>

namespace krax {

namespace {
PortalSubmissionStore::Entry s_entries[PortalSubmissionStore::kMaxEntries]{};
uint8_t s_count = 0;

bool fits(const char* s, size_t maxLen) {
    if (!s) return true;
    size_t i = 0;
    while (s[i] && i <= maxLen) ++i;
    return i <= maxLen;
}
} // namespace

bool PortalSubmissionStore::add(const char* ssid, const char* pass) {
    if (!ssid || !ssid[0] || !fits(ssid, 32) || !fits(pass, 63)) return false;
    if (s_count >= kMaxEntries) {
        // Ring: drop the oldest entry to keep memory bounded.
        for (uint8_t i = 1; i < kMaxEntries; ++i) s_entries[i - 1] = s_entries[i];
        --s_count;
    }
    Entry& e = s_entries[s_count++];
    e = Entry{};
    if (ssid) strncpy(e.ssid, ssid, sizeof(e.ssid) - 1);
    if (pass) strncpy(e.pass, pass, sizeof(e.pass) - 1);
    return true;
}

void PortalSubmissionStore::clear() {
    for (auto& e : s_entries) e = Entry{};
    s_count = 0;
}

uint8_t PortalSubmissionStore::count() {
    return s_count;
}

bool PortalSubmissionStore::get(uint8_t index, Entry& out) {
    if (index >= s_count) return false;
    out = s_entries[index];
    return true;
}

} // namespace krax
