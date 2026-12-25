#include "UsbProvisioner.hpp"
#include "BoardConfig.hpp"
#include "core/JsonMini.hpp"
#include "core/LittleFsMount.hpp"
#include "core/MemoryStats.hpp"
#include "modules/addons/AddonsModule.hpp"
#include <Arduino.h>
#include <LittleFS.h>
#include <esp32-hal-tinyusb.h>
#include <esp_system.h>
#include <cstdio>
#include <cstring>

namespace krax {

namespace {

const char* netStateLabel(NetState st) {
    switch (st) {
        case NetState::OfflineMode:  return "offline";
        case NetState::Disconnected: return "disconnected";
        case NetState::Connecting:   return "connecting";
        case NetState::Connected:    return "connected";
        case NetState::WpsListening: return "wps_listening";
        case NetState::WpsFailed:    return "wps_failed";
        default:                     return "unknown";
    }
}

bool isValidAddonSlug(const char* s) {
    if (!s || !s[0] || !s[1]) return false;
    size_t n = 0;
    for (const char* p = s; *p; ++p, ++n) {
        if (n >= 40) return false;
        const char c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        if (!ok) return false;
    }
    return (s[0] >= 'a' && s[0] <= 'z') || (s[0] >= '0' && s[0] <= '9');
}

char toLowerAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isValidHexLen(const char* s, size_t expectedLen) {
    if (!s) return false;
    size_t i = 0;
    for (; s[i] != '\0'; ++i) {
        const char c = s[i];
        const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return i == expectedLen;
}

bool equalsIgnoreCase(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (toLowerAscii(*a) != toLowerAscii(*b)) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

void copyLowerHex(const char* src, char* dst, size_t dstSize) {
    if (!dst || dstSize == 0) return;
    size_t i = 0;
    if (src) {
        for (; src[i] != '\0' && i + 1 < dstSize; ++i) {
            dst[i] = toLowerAscii(src[i]);
        }
    }
    dst[i] = '\0';
}

// Keeps the 1400 B base64 scratch buffer in its own frame so LittleFS / OTA flash writes
// do not share stack depth with it.
__attribute__((noinline)) bool decodeB64Field(const char* line, uint8_t* out, size_t maxOut,
                                            size_t& outLen, const char*& errOut) {
    outLen = 0;
    char b64[1400]{};
    if (!json_mini::extractString(line, "data", b64, sizeof(b64))) {
        errOut = "invalid_chunk";
        return false;
    }
    if (b64[0] == '\0') {
        return true;
    }
    const size_t n = json_mini::decodeBase64(b64, out, maxOut);
    if (n == 0) {
        errOut = "bad_base64";
        return false;
    }
    outLen = n;
    return true;
}

struct AddonListEntry {
    char slug[41];
    char ext[4];
    size_t size;
    uint32_t crc;
};

} // namespace

UsbProvisioner::~UsbProvisioner() {
    abortOta();
}

bool UsbProvisioner::ensureLittleFs() {
    if (!fsReady_) {
        fsReady_ = ensureLittleFsMounted(true);
    }
    return fsReady_;
}

void UsbProvisioner::cleanupAddonTmp() {
    if (!addonUploadOpen_) return;
    if (ensureLittleFs() && addonSlug_[0] != '\0' && addonExt_[0] != '\0') {
        char tmpPath[64]{};
        snprintf(tmpPath, sizeof(tmpPath), "/addons/%s.%s.tmp", addonSlug_, addonExt_);
        if (LittleFS.exists(tmpPath)) {
            LittleFS.remove(tmpPath);
        }
    }
    addonUploadOpen_ = false;
    addonHasExpectedSize_ = false;
    addonSlug_[0] = '\0';
    addonExt_[0] = '\0';
    addonBytes_ = 0;
    addonExpectedBytes_ = 0;
    addonCrc_ = 0;
}

void UsbProvisioner::resetOtaState() {
    otaHandle_ = 0;
    otaPart_ = nullptr;
    otaBytes_ = 0;
    otaExpectedBytes_ = 0;
    otaHasExpectedSha_ = false;
    otaExpectedSha_[0] = '\0';
    otaActive_ = false;
}

void UsbProvisioner::abortOta() {
    if (!otaActive_) return;
    esp_ota_abort(otaHandle_);
    mbedtls_sha256_free(&otaShaCtx_);
    resetOtaState();
}

void UsbProvisioner::sendError(const char* msg) const {
    char esc[96]{};
    json_mini::jsonEscape(msg ? msg : "error", esc, sizeof(esc));
    Serial.printf("{\"v\":1,\"ok\":false,\"error\":\"%s\"}\n", esc);
}

void UsbProvisioner::sendHello(const ServiceHub& services) {
    char uid[13]{};
    json_mini::getHwUid(uid);

    const bool fsOk = ensureLittleFs();
    const size_t fsTotal = fsOk ? LittleFS.totalBytes() : 0u;
    const size_t fsUsed = fsOk ? LittleFS.usedBytes() : 0u;

    char escSsid[80]{};
    if (services.net.isConnected()) {
        json_mini::jsonEscape(services.net.currentSsid(), escSsid, sizeof(escSsid));
    }

    char escErr[96]{};
    json_mini::jsonEscape(services.net.statusText(), escErr, sizeof(escErr));

    const auto mem = currentFreeHeap();
    const auto& load = currentLoadStats();
    Serial.printf(
        "{\"v\":1,\"ok\":true,\"hw_uid\":\"%s\",\"board\":\"cardputer-adv\",\"fw_version\":\"%s\","
        "\"app_mode\":\"%s\",\"supports_usb_ota\":true,\"supports_kbc\":true,\"supports_debug\":true,\"max_chunk\":%u,"
        "\"heap_free\":%lu,\"cpu_pct\":%u,\"vm_load_pct\":%u,\"fs_total\":%lu,\"fs_used\":%lu,\"wifi_saved_count\":%u,"
        "\"wifi_connected\":%s,\"wifi_ssid\":\"%s\",\"wifi_ip\":\"%s\","
        "\"wifi_status\":\"%s\",\"wifi_err\":\"%s\",\"wifi_reason\":%u}\n",
        uid,
        FirmwareInfo::kVersion,
        services.net.isOnlineMode() ? "online" : "offline",
        static_cast<unsigned>(kMaxChunkBytes),
        static_cast<unsigned long>(mem),
        static_cast<unsigned>(load.cpuPct),
        static_cast<unsigned>(load.vmLoadPct),
        static_cast<unsigned long>(fsTotal),
        static_cast<unsigned long>(fsUsed),
        static_cast<unsigned>(services.net.savedCount()),
        services.net.isConnected() ? "true" : "false",
        escSsid,
        services.net.isConnected() ? services.net.currentIp() : "",
        netStateLabel(services.net.state()),
        escErr,
        static_cast<unsigned>(services.net.lastDisconnectReason()));
}

void UsbProvisioner::handleWifiSet(const char* line, ServiceHub& services, ToastFn onToast) {
    char ssid[33]{};
    char pass[65]{};
    if (!json_mini::extractString(line, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        sendError("invalid_ssid");
        return;
    }
    bool passPresent = false;
    if (!json_mini::extractOptionalPass(line, pass, sizeof(pass), passPresent)) {
        sendError("invalid_pass");
        return;
    }
    (void)passPresent;

    if (!services.net.connectManual(ssid, pass, true)) {
        const Error saveErr = services.net.lastSaveError();
        if (saveErr == Error::NoSpace) {
            sendError("nvs_full");
        } else if (saveErr == Error::InvalidArg) {
            sendError("invalid_wifi_args");
        } else if (saveErr != Error::None) {
            sendError("wifi_save_failed");
        } else {
            sendError("wifi_connect_failed");
        }
        return;
    }

    char escSsid[80]{};
    json_mini::jsonEscape(ssid, escSsid, sizeof(escSsid));
    Serial.printf(
        "{\"v\":1,\"ok\":true,\"saved_wifi\":%s,\"wifi_saved_count\":%u,"
        "\"wifi_connected\":%s,\"wifi_ssid\":\"%s\",\"app_mode\":\"online\"}\n",
        (services.net.lastSaveError() == Error::None) ? "true" : "false",
        static_cast<unsigned>(services.net.savedCount()),
        services.net.isConnected() ? "true" : "false",
        escSsid);

    if (onToast) {
        char msg[40]{};
        snprintf(msg, sizeof(msg), "WiFi: %.32s", ssid);
        onToast(msg, ToastTone::Ok);
    }
}

void UsbProvisioner::handleWifiList(const ServiceHub& services) const {
    const auto res = services.net.loadSaved();
    Serial.print("{\"v\":1,\"ok\":true,\"ssids\":[");
    bool first = true;
    char esc[80]{};
    for (uint8_t i = 0; i < res.count; ++i) {
        if (res.entries[i].ssid[0] == '\0') continue;
        if (!first) Serial.print(',');
        first = false;
        json_mini::jsonEscape(res.entries[i].ssid, esc, sizeof(esc));
        Serial.printf("\"%s\"", esc);
    }
    Serial.print("]}\n");
}

void UsbProvisioner::handleWifiDel(const char* line, ServiceHub& services) {
    char ssid[33]{};
    if (!json_mini::extractString(line, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        sendError("invalid_ssid");
        return;
    }
    const Error err = services.net.forgetNetwork(ssid);
    if (err != Error::None) {
        sendError(err == Error::NotFound ? "ssid_not_found" : "wifi_del_failed");
        return;
    }
    Serial.printf("{\"v\":1,\"ok\":true,\"wifi_saved_count\":%u}\n",
                  static_cast<unsigned>(services.net.savedCount()));
}

void UsbProvisioner::handleModeSet(const char* line, ServiceHub& services) {
    char mode[16]{};
    if (!json_mini::extractString(line, "mode", mode, sizeof(mode))) {
        sendError("invalid_mode");
        return;
    }
    if (strcmp(mode, "offline") == 0) {
        services.net.setMode(AppMode::Offline);
    } else if (strcmp(mode, "online") == 0) {
        services.net.setMode(AppMode::Online);
    } else {
        sendError("invalid_mode");
        return;
    }
    Serial.printf("{\"v\":1,\"ok\":true,\"app_mode\":\"%s\"}\n",
                  services.net.isOnlineMode() ? "online" : "offline");
}

void UsbProvisioner::handleAddonList(const char* line) {
    if (!ensureLittleFs()) {
        sendError("littlefs_mount_failed");
        return;
    }

    size_t offset = 0;
    if (json_mini::findKeyValue(line, "offset")) {
        if (!json_mini::extractUInt(line, "offset", offset)) {
            sendError("invalid_offset");
            return;
        }
    }

    AddonListEntry entries[kAddonListPageSize]{};
    size_t pageCount = 0;
    size_t total = 0;

    if (LittleFS.exists("/addons")) {
        File dir = LittleFS.open("/addons");
        if (dir && dir.isDirectory()) {
            uint8_t crcBuf[256]{};
            File f = dir.openNextFile();
            while (f) {
                if (!f.isDirectory()) {
                    const char* rawName = f.name();
                    const char* slash = rawName ? strrchr(rawName, '/') : nullptr;
                    const char* name = slash ? (slash + 1) : (rawName ? rawName : "");
                    const size_t nlen = strlen(name);
                    const char* ext = nullptr;
                    if (nlen > 4 && strcmp(name + nlen - 4, ".kbc") == 0) {
                        ext = "kbc";
                    }

                    if (ext && nlen - 4 <= 40) {
                        if (total >= offset && pageCount < kAddonListPageSize) {
                            AddonListEntry& item = entries[pageCount++];
                            const size_t slugLen = nlen - 4;
                            memcpy(item.slug, name, slugLen);
                            item.slug[slugLen] = '\0';
                            snprintf(item.ext, sizeof(item.ext), "%s", ext);
                            item.size = f.size();

                            uint32_t crc = 0;
                            while (true) {
                                const size_t rd = f.read(crcBuf, sizeof(crcBuf));
                                if (rd == 0) break;
                                crc = json_mini::crc32Update(crc, crcBuf, rd);
                            }
                            item.crc = crc;
                        }
                        ++total;
                    }
                }
                f.close();
                f = dir.openNextFile();
            }
            dir.close();
        } else if (dir) {
            dir.close();
        }
    }

    const bool hasMore = (offset < total) && (pageCount < (total - offset));
    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"addon_list\",\"offset\":%u,\"total\":%u,"
                  "\"has_more\":%s,\"addons\":[",
                  static_cast<unsigned>(offset),
                  static_cast<unsigned>(total),
                  hasMore ? "true" : "false");

    char escSlug[88]{};
    char crcHex[9]{};
    for (size_t i = 0; i < pageCount; ++i) {
        if (i > 0) Serial.print(',');
        json_mini::jsonEscape(entries[i].slug, escSlug, sizeof(escSlug));
        json_mini::crc32Hex(entries[i].crc, crcHex);
        Serial.printf("{\"slug\":\"%s\",\"ext\":\"%s\",\"size\":%u,\"crc32\":\"%s\"}",
                      escSlug,
                      entries[i].ext,
                      static_cast<unsigned>(entries[i].size),
                      crcHex);
    }
    Serial.print("]}\n");
}

void UsbProvisioner::handleAddonBegin(const char* line) {
    if (otaActive_) {
        sendError("ota_in_progress");
        return;
    }

    char slug[41]{};
    if (!json_mini::extractString(line, "slug", slug, sizeof(slug)) || !isValidAddonSlug(slug)) {
        sendError("invalid_slug");
        return;
    }

    size_t expectedSize = 0;
    bool hasExpectedSize = false;
    const char* sizeVal = json_mini::findKeyValue(line, "size");
    if (sizeVal && !json_mini::detail::isJsonNull(sizeVal)) {
        if (!json_mini::extractUInt(line, "size", expectedSize)) {
            sendError("invalid_size");
            return;
        }
        if (expectedSize > kMaxAddonBytes) {
            sendError("addon_too_large");
            return;
        }
        hasExpectedSize = true;
    }

    char ext[8] = "kbc";
    const char* extVal = json_mini::findKeyValue(line, "ext");
    if (extVal && !json_mini::detail::isJsonNull(extVal)) {
        if (!json_mini::extractString(line, "ext", ext, sizeof(ext)) || strcmp(ext, "kbc") != 0) {
            sendError(strcmp(ext, "lua") == 0 ? "kbc_required" : "invalid_ext");
            return;
        }
    }

    if (!ensureLittleFs()) {
        sendError("littlefs_mount_failed");
        return;
    }
    if (!LittleFS.exists("/addons")) {
        LittleFS.mkdir("/addons");
    }

    cleanupAddonTmp();

    char tmpPath[64]{};
    snprintf(tmpPath, sizeof(tmpPath), "/addons/%s.%s.tmp", slug, ext);
    File f = LittleFS.open(tmpPath, FILE_WRITE);
    if (!f) {
        sendError("addon_open_failed");
        return;
    }
    f.close();

    snprintf(addonSlug_, sizeof(addonSlug_), "%s", slug);
    memcpy(addonExt_, (strcmp(ext, "lua") == 0) ? "lua" : "kbc", 4);
    addonBytes_ = 0;
    addonExpectedBytes_ = expectedSize;
    addonHasExpectedSize_ = hasExpectedSize;
    addonCrc_ = 0;
    addonUploadOpen_ = true;

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"addon_begin\",\"slug\":\"%s\",\"ext\":\"%s\"}\n",
                  addonSlug_, addonExt_);
}

void UsbProvisioner::handleAddonChunk(const char* line) {
    if (!addonUploadOpen_) {
        sendError("no_active_upload");
        return;
    }

    char reqSlug[41]{};
    if (json_mini::findKeyValue(line, "slug")) {
        if (!json_mini::extractString(line, "slug", reqSlug, sizeof(reqSlug)) ||
            strcmp(reqSlug, addonSlug_) != 0) {
            sendError("slug_mismatch");
            return;
        }
    }

    uint8_t raw[kMaxChunkBytes]{};
    size_t n = 0;
    const char* err = nullptr;
    if (!decodeB64Field(line, raw, sizeof(raw), n, err)) {
        sendError(err);
        return;
    }

    if (addonBytes_ + n > kMaxAddonBytes) {
        cleanupAddonTmp();
        sendError("addon_too_large");
        return;
    }
    if (addonHasExpectedSize_ && addonBytes_ + n > addonExpectedBytes_) {
        cleanupAddonTmp();
        sendError("size_mismatch");
        return;
    }

    if (n > 0) {
        char tmpPath[64]{};
        snprintf(tmpPath, sizeof(tmpPath), "/addons/%s.%s.tmp", addonSlug_, addonExt_);
        File f = LittleFS.open(tmpPath, FILE_APPEND);
        if (!f || f.write(raw, n) != n) {
            if (f) f.close();
            cleanupAddonTmp();
            sendError("addon_write_failed");
            return;
        }
        f.close();
        addonBytes_ += n;
        addonCrc_ = json_mini::crc32Update(addonCrc_, raw, n);
    }

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"addon_chunk\",\"bytes\":%u}\n",
                  static_cast<unsigned>(addonBytes_));
}

void UsbProvisioner::handleAddonCommit(const char* line, ToastFn onToast) {
    if (!addonUploadOpen_) {
        sendError("no_active_upload");
        return;
    }

    char reqSlug[41]{};
    if (json_mini::findKeyValue(line, "slug")) {
        if (!json_mini::extractString(line, "slug", reqSlug, sizeof(reqSlug)) ||
            strcmp(reqSlug, addonSlug_) != 0) {
            cleanupAddonTmp();
            sendError("slug_mismatch");
            return;
        }
    }

    if (addonHasExpectedSize_ && addonBytes_ != addonExpectedBytes_) {
        cleanupAddonTmp();
        sendError("size_mismatch");
        return;
    }

    char crcHex[9]{};
    json_mini::crc32Hex(addonCrc_, crcHex);

    const char* crcVal = json_mini::findKeyValue(line, "crc32");
    if (!crcVal || json_mini::detail::isJsonNull(crcVal)) {
        cleanupAddonTmp();
        sendError("crc32_required");
        return;
    }
    char expectedCrc[16]{};
    if (!json_mini::extractString(line, "crc32", expectedCrc, sizeof(expectedCrc)) ||
        !isValidHexLen(expectedCrc, 8)) {
        cleanupAddonTmp();
        sendError("invalid_crc32");
        return;
    }
    if (!equalsIgnoreCase(crcHex, expectedCrc)) {
        cleanupAddonTmp();
        sendError("crc32_mismatch");
        return;
    }

    char tmpPath[64]{};
    char finalPath[64]{};
    char siblingPath[64]{};
    const char* otherExt = (strcmp(addonExt_, "kbc") == 0) ? "lua" : "kbc";
    snprintf(tmpPath, sizeof(tmpPath), "/addons/%s.%s.tmp", addonSlug_, addonExt_);
    snprintf(finalPath, sizeof(finalPath), "/addons/%s.%s", addonSlug_, addonExt_);
    snprintf(siblingPath, sizeof(siblingPath), "/addons/%s.%s", addonSlug_, otherExt);

    if (LittleFS.exists(finalPath)) {
        LittleFS.remove(finalPath);
    }
    const bool ok = LittleFS.rename(tmpPath, finalPath);
    if (!ok) {
        cleanupAddonTmp();
        sendError("addon_commit_failed");
        return;
    }

    // Remove stale sibling extension only after atomic rename succeeds.
    if (LittleFS.exists(siblingPath)) {
        LittleFS.remove(siblingPath);
    }

    char committedSlug[41]{};
    char committedExt[4]{};
    const size_t committedBytes = addonBytes_;
    snprintf(committedSlug, sizeof(committedSlug), "%s", addonSlug_);
    snprintf(committedExt, sizeof(committedExt), "%s", addonExt_);

    addonUploadOpen_ = false;
    addonHasExpectedSize_ = false;
    addonSlug_[0] = '\0';
    addonExt_[0] = '\0';
    addonBytes_ = 0;
    addonExpectedBytes_ = 0;
    addonCrc_ = 0;

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"addon_commit\",\"slug\":\"%s\",\"ext\":\"%s\","
                  "\"bytes\":%u,\"crc32\":\"%s\"}\n",
                  committedSlug,
                  committedExt,
                  static_cast<unsigned>(committedBytes),
                  crcHex);

    if (onToast) {
        char msg[40]{};
        snprintf(msg, sizeof(msg), "USB: %.34s", committedSlug);
        onToast(msg, ToastTone::Ok);
    }
}

void UsbProvisioner::handleAddonDel(const char* line) {
    char slug[41]{};
    if (!json_mini::extractString(line, "slug", slug, sizeof(slug)) || !isValidAddonSlug(slug)) {
        sendError("invalid_slug");
        return;
    }
    if (!ensureLittleFs()) {
        sendError("littlefs_mount_failed");
        return;
    }

    if (addonUploadOpen_ && strcmp(addonSlug_, slug) == 0) {
        cleanupAddonTmp();
    }

    static constexpr const char* kExts[] = {"kbc", "lua", "kv"};
    char path[64]{};
    unsigned removed = 0;
    for (const char* ext : kExts) {
        snprintf(path, sizeof(path), "/addons/%s.%s", slug, ext);
        if (LittleFS.exists(path)) {
            if (!LittleFS.remove(path)) {
                sendError("addon_del_failed");
                return;
            }
            ++removed;
        }
    }

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"addon_del\",\"slug\":\"%s\",\"removed\":%u}\n",
                  slug, removed);
}

void UsbProvisioner::handleAddonRun(const char* line, OpenModuleFn onOpenModule) {
    char slug[41]{};
    if (!json_mini::extractString(line, "slug", slug, sizeof(slug)) || !isValidAddonSlug(slug)) {
        sendError("invalid_slug");
        return;
    }
    if (!ensureLittleFs()) {
        sendError("littlefs_mount_failed");
        return;
    }

    char kbcPath[64]{};
    snprintf(kbcPath, sizeof(kbcPath), "/addons/%s.kbc", slug);
    File f = LittleFS.open(kbcPath, FILE_READ);
    if (!f || f.isDirectory()) {
        if (f) f.close();
        sendError("addon_not_found");
        return;
    }
    f.close();

    size_t session = 0, breakpoint = 65535;
    json_mini::extractUInt(line, "session", session);
    if (!json_mini::extractUInt(line, "breakpoint", breakpoint) || breakpoint > 65535) breakpoint = 65535;
    AddonsModule::prepareDebug(session, breakpoint);
    AddonsModule::requestAutoLaunch(slug);
    if (onOpenModule) {
        onOpenModule("addons.list");
    }

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"addon_run\",\"slug\":\"%s\"}\n", slug);
}

void UsbProvisioner::handleOtaBegin(const char* line, ToastFn onToast) {
    abortOta();
    cleanupAddonTmp();

    const esp_partition_t* part = esp_ota_get_next_update_partition(nullptr);
    if (!part) {
        sendError("no_ota_partition");
        return;
    }

    size_t expectedSize = 0;
    if (!json_mini::extractUInt(line, "size", expectedSize) || expectedSize < kMinOtaBytes) {
        sendError("invalid_ota_size");
        return;
    }
    if (expectedSize > part->size) {
        sendError("ota_too_large");
        return;
    }

    const char* shaVal = json_mini::findKeyValue(line, "sha256");
    if (!shaVal || json_mini::detail::isJsonNull(shaVal)) {
        sendError("sha256_required");
        return;
    }
    char sha[65]{};
    if (!json_mini::extractString(line, "sha256", sha, sizeof(sha)) || !isValidHexLen(sha, 64)) {
        sendError("invalid_sha256");
        return;
    }
    const bool hasSha = true;

    esp_ota_handle_t handle = 0;
    if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) {
        sendError("ota_begin_failed");
        return;
    }

    mbedtls_sha256_init(&otaShaCtx_);
    if (mbedtls_sha256_starts_ret(&otaShaCtx_, 0) != 0) {
        mbedtls_sha256_free(&otaShaCtx_);
        esp_ota_abort(handle);
        sendError("sha256_init_failed");
        return;
    }

    otaPart_ = part;
    otaHandle_ = handle;
    otaBytes_ = 0;
    otaExpectedBytes_ = expectedSize;
    otaHasExpectedSha_ = hasSha;
    if (hasSha) {
        copyLowerHex(sha, otaExpectedSha_, sizeof(otaExpectedSha_));
    } else {
        otaExpectedSha_[0] = '\0';
    }
    otaActive_ = true;

    if (onToast) {
        onToast("USB OTA...", ToastTone::Info);
    }

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"ota_begin\",\"size\":%u,\"max_chunk\":%u}\n",
                  static_cast<unsigned>(otaExpectedBytes_),
                  static_cast<unsigned>(kMaxChunkBytes));
}

void UsbProvisioner::handleOtaChunk(const char* line) {
    if (!otaActive_) {
        sendError("no_active_ota");
        return;
    }

    uint8_t raw[kMaxChunkBytes]{};
    size_t n = 0;
    const char* err = nullptr;
    if (!decodeB64Field(line, raw, sizeof(raw), n, err)) {
        sendError(err);
        return;
    }

    if (otaBytes_ + n > otaExpectedBytes_) {
        abortOta();
        sendError("ota_size_overflow");
        return;
    }

    if (n > 0) {
        if (esp_ota_write(otaHandle_, raw, n) != ESP_OK) {
            abortOta();
            sendError("ota_write_failed");
            return;
        }
        if (mbedtls_sha256_update_ret(&otaShaCtx_, raw, n) != 0) {
            abortOta();
            sendError("ota_hash_failed");
            return;
        }
        otaBytes_ += n;
    }

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"ota_chunk\",\"bytes\":%u}\n",
                  static_cast<unsigned>(otaBytes_));
}

void UsbProvisioner::handleOtaCommit(const char* line, ToastFn onToast) {
    if (!otaActive_) {
        sendError("no_active_ota");
        return;
    }

    if (otaBytes_ != otaExpectedBytes_) {
        abortOta();
        sendError("ota_size_mismatch");
        return;
    }

    char commitSha[65]{};
    bool hasCommitSha = false;
    const char* shaVal = json_mini::findKeyValue(line, "sha256");
    if (shaVal && !json_mini::detail::isJsonNull(shaVal)) {
        if (!json_mini::extractString(line, "sha256", commitSha, sizeof(commitSha)) ||
            !isValidHexLen(commitSha, 64)) {
            abortOta();
            sendError("invalid_sha256");
            return;
        }
        hasCommitSha = true;
    }

    uint8_t digest[32]{};
    const int shaRc = mbedtls_sha256_finish_ret(&otaShaCtx_, digest);
    mbedtls_sha256_free(&otaShaCtx_);

    const esp_ota_handle_t handle = otaHandle_;
    const esp_partition_t* bootPart = otaPart_;
    const size_t committedBytes = otaBytes_;
    const bool hadExpectedSha = otaHasExpectedSha_;
    char expectedSha[65]{};
    memcpy(expectedSha, otaExpectedSha_, sizeof(expectedSha));

    if (shaRc != 0) {
        esp_ota_abort(handle);
        resetOtaState();
        sendError("ota_hash_failed");
        return;
    }

    char actualSha[65]{};
    for (size_t i = 0; i < 32; ++i) {
        snprintf(actualSha + (i * 2), 3, "%02x", digest[i]);
    }

    if ((hadExpectedSha && !equalsIgnoreCase(actualSha, expectedSha)) ||
        (hasCommitSha && !equalsIgnoreCase(actualSha, commitSha))) {
        esp_ota_abort(handle);
        resetOtaState();
        sendError("sha256_mismatch");
        return;
    }

    // esp_ota_end() frees `handle` regardless of its return status; do not call esp_ota_abort() afterwards.
    const esp_err_t endErr = esp_ota_end(handle);
    resetOtaState();
    if (endErr != ESP_OK) {
        sendError(endErr == ESP_ERR_OTA_VALIDATE_FAILED ? "ota_invalid_image" : "ota_end_failed");
        return;
    }
    if (esp_ota_set_boot_partition(bootPart) != ESP_OK) {
        sendError("ota_set_boot_failed");
        return;
    }

    if (onToast) {
        onToast("OTA OK, reboot", ToastTone::Ok);
    }

    Serial.printf("{\"v\":1,\"ok\":true,\"op\":\"ota_commit\",\"bytes\":%u,"
                  "\"sha256\":\"%s\",\"rebooting\":true}\n",
                  static_cast<unsigned>(committedBytes),
                  actualSha);
    Serial.flush();
    delay(150);
    esp_restart();
}

void UsbProvisioner::handleOtaAbort() {
    abortOta();
    Serial.print("{\"v\":1,\"ok\":true,\"op\":\"ota_abort\"}\n");
}

void UsbProvisioner::handleRebootBootloader() {
    abortOta();
    cleanupAddonTmp();
    Serial.print("{\"v\":1,\"ok\":true,\"op\":\"reboot_bootloader\",\"rebooting_bootloader\":true}\n");
    Serial.flush();
    delay(150);
    usb_persist_restart(RESTART_BOOTLOADER);
}

void UsbProvisioner::handleLine(const char* line, ServiceHub& services, ToastFn onToast,
                                OpenModuleFn onOpenModule) {
    if (!line) return;
    while (*line == ' ' || *line == '\t') ++line;
    if (*line != '{') return;

    char op[32]{};
    if (!json_mini::extractString(line, "op", op, sizeof(op))) return;

    if (strcmp(op, "hello") == 0) {
        sendHello(services);
    } else if (strcmp(op, "wifi_set") == 0) {
        handleWifiSet(line, services, onToast);
    } else if (strcmp(op, "wifi_list") == 0) {
        handleWifiList(services);
    } else if (strcmp(op, "wifi_del") == 0) {
        handleWifiDel(line, services);
    } else if (strcmp(op, "mode_set") == 0) {
        handleModeSet(line, services);
    } else if (strcmp(op, "addon_list") == 0) {
        handleAddonList(line);
    } else if (strcmp(op, "addon_begin") == 0) {
        handleAddonBegin(line);
    } else if (strcmp(op, "addon_chunk") == 0) {
        handleAddonChunk(line);
    } else if (strcmp(op, "addon_commit") == 0) {
        handleAddonCommit(line, onToast);
    } else if (strcmp(op, "addon_del") == 0) {
        handleAddonDel(line);
    } else if (strcmp(op, "debug") == 0) {
        AddonsModule::handleDebug(line);
    } else if (strcmp(op, "addon_run") == 0) {
        handleAddonRun(line, onOpenModule);
    } else if (strcmp(op, "ota_begin") == 0) {
        handleOtaBegin(line, onToast);
    } else if (strcmp(op, "ota_chunk") == 0) {
        handleOtaChunk(line);
    } else if (strcmp(op, "ota_commit") == 0) {
        handleOtaCommit(line, onToast);
    } else if (strcmp(op, "ota_abort") == 0) {
        handleOtaAbort();
    } else if (strcmp(op, "reboot_bootloader") == 0) {
        handleRebootBootloader();
    } else {
        sendError("unknown_op");
    }
}

void UsbProvisioner::poll(ServiceHub& services, ToastFn onToast, OpenModuleFn onOpenModule) {
    while (Serial.available() > 0) {
        const int c = Serial.read();
        if (c < 0) break;
        if (c == '\r') continue;
        if (c == '\n') {
            if (overflow_) {
                sendError("line_too_long");
            } else if (lineLen_ > 0) {
                lineBuf_[lineLen_] = '\0';
                handleLine(lineBuf_, services, onToast, onOpenModule);
            }
            lineLen_ = 0;
            overflow_ = false;
            continue;
        }
        if (overflow_) continue;
        if (lineLen_ + 1 < kLineBufSize) {
            lineBuf_[lineLen_++] = static_cast<char>(c);
        } else {
            overflow_ = true;
        }
    }
}

} // namespace krax
