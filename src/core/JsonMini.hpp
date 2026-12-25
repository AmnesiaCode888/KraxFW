#pragma once

#if defined(ARDUINO)
#include <Arduino.h>
#endif

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace krax::json_mini {

namespace detail {

inline int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

inline bool parseHex4(const char* p, uint16_t& out) {
    uint16_t v = 0;
    for (int i = 0; i < 4; ++i) {
        if (p[i] == '\0') return false;
        const int h = hexVal(p[i]);
        if (h < 0) return false;
        v = static_cast<uint16_t>((v << 4) | static_cast<uint16_t>(h));
    }
    out = v;
    return true;
}

inline bool appendUtf8(char* out, size_t outSize, size_t& len, uint32_t cp) {
    if (cp <= 0x7Fu) {
        if (len + 1 >= outSize) return false;
        out[len++] = static_cast<char>(cp);
        return true;
    }
    if (cp <= 0x7FFu) {
        if (len + 2 >= outSize) return false;
        out[len++] = static_cast<char>(0xC0u | (cp >> 6));
        out[len++] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return true;
    }
    if (cp <= 0xFFFFu) {
        if (len + 3 >= outSize) return false;
        out[len++] = static_cast<char>(0xE0u | (cp >> 12));
        out[len++] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        out[len++] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return true;
    }
    if (cp <= 0x10FFFFu) {
        if (len + 4 >= outSize) return false;
        out[len++] = static_cast<char>(0xF0u | (cp >> 18));
        out[len++] = static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu));
        out[len++] = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
        out[len++] = static_cast<char>(0x80u | (cp & 0x3Fu));
        return true;
    }
    return false;
}

inline const char* skipWs(const char* p) {
    while (p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
    return p;
}

inline bool isJsonDelim(char c) {
    return c == '\0' || c == ',' || c == '}' || c == ']' ||
           c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool isJsonNull(const char* p) {
    return p && strncmp(p, "null", 4) == 0 && isJsonDelim(p[4]);
}

inline int b64Val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
    if (c >= '0' && c <= '9') return 52 + (c - '0');
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

} // namespace detail

/// Formats the 6-byte eFuse MAC address into a 12-character uppercase hex UID.
inline void getHwUid(char (&out)[13]) {
#if defined(ARDUINO)
    const uint64_t mac = ESP.getEfuseMac();
#else
    const uint64_t mac = 0;
#endif
    snprintf(out, sizeof(out), "%02X%02X%02X%02X%02X%02X",
             static_cast<unsigned>((mac >> 0) & 0xFFu),
             static_cast<unsigned>((mac >> 8) & 0xFFu),
             static_cast<unsigned>((mac >> 16) & 0xFFu),
             static_cast<unsigned>((mac >> 24) & 0xFFu),
             static_cast<unsigned>((mac >> 32) & 0xFFu),
             static_cast<unsigned>((mac >> 40) & 0xFFu));
}

/// Escapes `in` into `out` for safe embedding inside a JSON string literal.
inline void jsonEscape(const char* in, char* out, size_t maxLen) {
    if (!out || maxLen == 0) return;
    size_t pos = 0;
    if (in) {
        for (size_t i = 0; in[i] != '\0' && pos + 1 < maxLen; ++i) {
            const unsigned char c = static_cast<unsigned char>(in[i]);
            char esc = 0;
            if (c == '"' || c == '\\') esc = static_cast<char>(c);
            else if (c == '\b') esc = 'b';
            else if (c == '\f') esc = 'f';
            else if (c == '\n') esc = 'n';
            else if (c == '\r') esc = 'r';
            else if (c == '\t') esc = 't';

            if (esc != 0) {
                if (pos + 2 >= maxLen) break;
                out[pos++] = '\\';
                out[pos++] = esc;
            } else if (c >= 0x20u) {
                out[pos++] = static_cast<char>(c);
            }
        }
    }
    out[pos] = '\0';
}

/// Finds the start of the top-level JSON value for `key`, or nullptr if absent.
inline const char* findKeyValue(const char* json, const char* key) {
    if (!json || !key) return nullptr;
    const char* p = detail::skipWs(json);
    if (!p || *p != '{') return nullptr;
    ++p;

    const size_t targetLen = strlen(key);
    int depth = 0;
    bool inStr = false;
    while (*p != '\0') {
        const char c = *p;
        if (inStr) {
            if (c == '\\' && p[1] != '\0') {
                p += 2;
                continue;
            }
            if (c == '"') inStr = false;
            ++p;
            continue;
        }
        if (c == '{' || c == '[') {
            ++depth;
            ++p;
            continue;
        }
        if (c == '}' || c == ']') {
            if (depth == 0) return nullptr;
            --depth;
            ++p;
            continue;
        }
        if (c == '"') {
            if (depth == 0) {
                const char* keyStart = p + 1;
                const char* q = keyStart;
                while (*q != '\0' && *q != '"') {
                    if (*q == '\\' && q[1] != '\0') q += 2;
                    else ++q;
                }
                if (*q == '"') {
                    const size_t klen = static_cast<size_t>(q - keyStart);
                    const char* after = detail::skipWs(q + 1);
                    if (*after == ':' && targetLen == klen && memcmp(keyStart, key, klen) == 0) {
                        return detail::skipWs(after + 1);
                    }
                    p = q + 1;
                    continue;
                }
                return nullptr;
            }
            inStr = true;
            ++p;
            continue;
        }
        ++p;
    }
    return nullptr;
}

/// Extracts and unescapes a top-level JSON string value for `key` into `out`.
inline bool extractString(const char* json, const char* key, char* out, size_t outSize) {
    if (!json || !key || !out || outSize == 0) return false;
    out[0] = '\0';

    const char* p = findKeyValue(json, key);
    if (!p || *p != '"') return false;
    ++p;

    size_t len = 0;
    while (*p != '\0' && *p != '"') {
        if (*p == '\\' && p[1] != '\0') {
            ++p;
            const char esc = *p;
            if (esc == 'u') {
                uint16_t u1 = 0;
                if (!detail::parseHex4(p + 1, u1)) {
                    out[0] = '\0';
                    return false;
                }
                p += 5;
                uint32_t cp = u1;
                if (u1 >= 0xD800u && u1 <= 0xDBFFu && p[0] == '\\' && p[1] == 'u') {
                    uint16_t u2 = 0;
                    if (detail::parseHex4(p + 2, u2) && u2 >= 0xDC00u && u2 <= 0xDFFFu) {
                        cp = 0x10000u + (((static_cast<uint32_t>(u1) - 0xD800u) << 10) |
                                         (static_cast<uint32_t>(u2) - 0xDC00u));
                        p += 6;
                    }
                }
                if (!detail::appendUtf8(out, outSize, len, cp)) {
                    out[0] = '\0';
                    return false;
                }
                continue;
            }
            char ch = esc;
            if (esc == 'n') ch = '\n';
            else if (esc == 'r') ch = '\r';
            else if (esc == 't') ch = '\t';
            else if (esc == 'b') ch = '\b';
            else if (esc == 'f') ch = '\f';
            if (len + 1 >= outSize) {
                out[0] = '\0';
                return false;
            }
            out[len++] = ch;
            ++p;
            continue;
        }
        if (len + 1 >= outSize) {
            out[0] = '\0';
            return false;
        }
        out[len++] = *p++;
    }
    if (*p != '"') {
        out[0] = '\0';
        return false;
    }
    out[len] = '\0';
    return true;
}

/// Extracts optional `"pass"` string; allows omitted or `null` (presentOut=false) and rejects non-string/non-null values.
inline bool extractOptionalPass(const char* json, char* out, size_t outSize, bool& presentOut) {
    presentOut = false;
    if (!out || outSize == 0) return false;
    out[0] = '\0';

    const char* passVal = findKeyValue(json, "pass");
    if (!passVal || detail::isJsonNull(passVal)) return true;
    if (*passVal == '"') {
        const bool ok = extractString(json, "pass", out, outSize);
        presentOut = ok;
        return ok;
    }
    return false;
}

/// Extracts an unsigned integer JSON field for `key`, rejecting negative/non-integer values and overflow.
inline bool extractUInt(const char* json, const char* key, size_t& out) {
    const char* val = findKeyValue(json, key);
    if (!val || *val < '0' || *val > '9') return false;
    size_t acc = 0;
    while (*val >= '0' && *val <= '9') {
        const size_t d = static_cast<size_t>(*val - '0');
        if (acc > (SIZE_MAX - d) / 10u) return false;
        acc = acc * 10u + d;
        ++val;
    }
    if (!detail::isJsonDelim(*val)) return false;
    out = acc;
    return true;
}

/// Extracts a boolean JSON field for `key`, or `fallback` if missing/invalid.
inline bool extractBool(const char* json, const char* key, bool fallback) {
    const char* val = findKeyValue(json, key);
    if (!val) return fallback;
    if (strncmp(val, "true", 4) == 0 && detail::isJsonDelim(val[4])) return true;
    if (strncmp(val, "false", 5) == 0 && detail::isJsonDelim(val[5])) return false;
    return fallback;
}

/// Decodes base64 `b64` into `out` (up to `maxOut` bytes); returns bytes written (0 on empty or invalid).
inline size_t decodeBase64(const char* b64, uint8_t* out, size_t maxOut) {
    if (!b64 || !out) return 0;
    size_t written = 0;
    uint32_t buf = 0;
    int bits = 0;
    bool seenPad = false;

    int padCount = 0;

    for (const char* p = b64; *p != '\0'; ++p) {
        const char c = *p;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '=') {
            seenPad = true;
            if (++padCount > 2) return 0;
            continue;
        }
        if (seenPad) return 0;
        const int v = detail::b64Val(c);
        if (v < 0) return 0;
        buf = (buf << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (written >= maxOut) return 0;
            out[written++] = static_cast<uint8_t>((buf >> bits) & 0xFFu);
        }
    }
    if (bits == 6) return 0;
    if ((bits == 0 && padCount != 0) || (bits == 2 && padCount != 1) || (bits == 4 && padCount != 2)) {
        return 0;
    }
    return written;
}

/// Updates an IEEE 802.3 CRC-32 value incrementally (initial `crc` should be 0).
inline uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    if (!data || len == 0) return crc;
    crc ^= 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

/// Formats a CRC-32 value as 8 lowercase hexadecimal digits.
inline void crc32Hex(uint32_t crc, char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    snprintf(out, outSize, "%08lx", static_cast<unsigned long>(crc));
}

/// Formats a CRC-32 value into a fixed 9-byte hex buffer.
inline void crc32Hex(uint32_t crc, char (&out)[9]) {
    crc32Hex(crc, out, sizeof(out));
}

} // namespace krax::json_mini
