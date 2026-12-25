#pragma once

#include "DeviceClassifier.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace krax::lan {

inline void formatIp(char (&out)[16], const uint8_t ip[4]) {
    snprintf(out, sizeof(out), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

inline void formatMac(char (&out)[18], const uint8_t mac[6]) {
    snprintf(out, sizeof(out), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

inline bool isZeroMac(const uint8_t mac[6]) {
    return (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) == 0;
}

// Compute a safe /24 sweep prefix (keeps sweep <= 254 hosts even on /16 networks).
inline void buildSubnetPrefix(const uint8_t selfIp[4], uint8_t outPrefix[3]) {
    outPrefix[0] = selfIp[0];
    outPrefix[1] = selfIp[1];
    outPrefix[2] = selfIp[2];
}

// Extract the value of an SSDP HTTP header (e.g. "SERVER", "ST", "USN") into out.
inline bool extractHeaderValue(const char* packet, const char* headerName, char* out, size_t maxLen) {
    if (!packet || !headerName || !out || maxLen == 0) return false;
    out[0] = '\0';
    const size_t hLen = strlen(headerName);
    const char* line = packet;
    while (*line) {
        const char* eol = line;
        while (*eol && *eol != '\r' && *eol != '\n') ++eol;

        bool match = static_cast<size_t>(eol - line) > hLen && line[hLen] == ':';
        for (size_t i = 0; match && i < hLen; ++i) {
            char a = line[i];
            char b = headerName[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) match = false;
        }
        if (match) {
            const char* val = line + hLen + 1;
            while (val < eol && (*val == ' ' || *val == '\t')) ++val;
            size_t n = static_cast<size_t>(eol - val);
            if (n >= maxLen) n = maxLen - 1;
            memcpy(out, val, n);
            out[n] = '\0';
            return n > 0;
        }

        line = eol;
        while (*line == '\r' || *line == '\n') ++line;
    }
    return false;
}

} // namespace krax::lan

namespace krax {

// Cross-module handoff when user picks "Join" from WifiScanModule -> WifiLanModule.
// Kept in core/ so WiFi modules never include each other's headers.
struct WifiConnectIntent {
    bool valid = false;
    char ssid[33]{};
    uint8_t auth = 0;
    uint8_t channel = 0;
    uint8_t bssid[6]{};

    static WifiConnectIntent& pending() {
        static WifiConnectIntent s_intent{};
        return s_intent;
    }
    static void clear() { pending() = WifiConnectIntent{}; }
};

} // namespace krax
