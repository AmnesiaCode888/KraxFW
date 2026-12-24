#include "SettingsStore.hpp"
#include "BoardConfig.hpp"
#include "core/Logger.hpp"
#include <cstring>
#include <nvs.h>
#include <nvs_flash.h>

namespace krax {

namespace {
constexpr const char* kNamespace = FirmwareInfo::kStorageNamespace;
constexpr const char* kKeyBlob   = "cfg_v1";

struct StoredBlob {
    uint32_t magic;
    AppConfig cfg;
    uint32_t checksum;
};

uint32_t fnv1a(const void* data, size_t len) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; ++i) {
        h ^= bytes[i];
        h *= 16777619u;
    }
    return h;
}

bool ensureNvsReady() {
    static bool s_inited = false;
    if (s_inited) return true;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    s_inited = (err == ESP_OK);
    return s_inited;
}
} // namespace

Result<AppConfig> SettingsStore::load() {
    AppConfig def{};
    def.sanitize();

    if (!ensureNvsReady()) {
        return Result<AppConfig>::failure(Error::NotReady);
    }

    nvs_handle_t handle = 0;
    const esp_err_t openErr = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (openErr == ESP_ERR_NVS_NOT_FOUND) {
        // Fresh device before first save — silent fallback to defaults
        return Result<AppConfig>::success(def);
    }
    if (openErr != ESP_OK) {
        return Result<AppConfig>::failure(Error::BusError);
    }

    StoredBlob blob{};
    size_t len = sizeof(blob);
    const esp_err_t getErr = nvs_get_blob(handle, kKeyBlob, &blob, &len);
    nvs_close(handle);

    if (getErr == ESP_ERR_NVS_NOT_FOUND) {
        return Result<AppConfig>::success(def);
    }
    // Schema 2 stored the same prefix including one trailing padding byte.
    // Validate the old checksum before copying any fields into the new config.
    struct LegacyBlob { uint32_t magic; uint8_t cfg[10]; uint16_t pad; uint32_t checksum; };
    static_assert(offsetof(AppConfig, remoteProfile) == 9, "Schema 2 prefix changed");
    if (getErr == ESP_OK && len == sizeof(LegacyBlob)) {
        LegacyBlob old{};
        memcpy(&old, &blob, sizeof(old));
        if (old.magic != FirmwareInfo::kBuildMagic || old.cfg[0] != 2 || old.cfg[1] != 0 ||
            old.checksum != fnv1a(old.cfg, sizeof(old.cfg))) {
            return Result<AppConfig>::failure(Error::CorruptData);
        }
        def.brightness = blob.cfg.brightness;
        def.dimTimeoutSec = blob.cfg.dimTimeoutSec;
        def.themeIndex = blob.cfg.themeIndex;
        def.showHeapHud = blob.cfg.showHeapHud;
        def.keyLegendNav = blob.cfg.keyLegendNav;
        def.sanitize();
        return Result<AppConfig>::success(def);
    }
    if (getErr != ESP_OK || len != sizeof(StoredBlob)) {
        KRAX_LOGW("NVS", "Config size mismatch, loading defaults");
        return Result<AppConfig>::failure(Error::CorruptData);
    }

    const uint32_t expect = fnv1a(&blob.cfg, sizeof(blob.cfg));
    // Schema 3 shared the exact same 20-byte layout (offset 19 was trailing pad).
    const bool isV3 = (blob.cfg.version == 3);
    if (blob.magic != FirmwareInfo::kBuildMagic ||
        (blob.cfg.version != AppConfig::kSchemaVersion && !isV3) ||
        blob.checksum != expect) {
        KRAX_LOGW("NVS", "Config magic/CRC invalid, loading defaults");
        return Result<AppConfig>::failure(Error::CorruptData);
    }

    if (isV3) blob.cfg.homeStyle = 0;
    blob.cfg.sanitize();
    return Result<AppConfig>::success(blob.cfg);
}

Error SettingsStore::save(const AppConfig& cfg) {
    if (!ensureNvsReady()) {
        return Error::NotReady;
    }

    nvs_handle_t handle = 0;
    if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) {
        return Error::BusError;
    }

    StoredBlob blob{};
    blob.magic = FirmwareInfo::kBuildMagic;
    // Copy field-by-field into zeroed storage so implicit struct padding stays deterministic for FNV-1a.
    blob.cfg = AppConfig{};
    blob.cfg.version = cfg.version;
    blob.cfg.brightness = cfg.brightness;
    blob.cfg.dimTimeoutSec = cfg.dimTimeoutSec;
    blob.cfg.themeIndex = cfg.themeIndex;
    blob.cfg.showHeapHud = cfg.showHeapHud;
    blob.cfg.keyLegendNav = cfg.keyLegendNav;
    blob.cfg.remoteProfile = cfg.remoteProfile;
    blob.cfg.pointerSpeed = cfg.pointerSpeed;
    memcpy(blob.cfg.favorites, cfg.favorites, sizeof(blob.cfg.favorites));
    blob.cfg.homeStyle = cfg.homeStyle;
    blob.cfg.sanitize();
    blob.checksum = fnv1a(&blob.cfg, sizeof(blob.cfg));

    const esp_err_t setErr = nvs_set_blob(handle, kKeyBlob, &blob, sizeof(blob));
    const esp_err_t comErr = (setErr == ESP_OK) ? nvs_commit(handle) : setErr;
    nvs_close(handle);

    if (comErr != ESP_OK) {
        KRAX_LOGE("NVS", "Save failed err=%d", static_cast<int>(comErr));
        return Error::NoSpace;
    }
    KRAX_LOGI("NVS", "Saved cfg (br=%u dim=%u theme=%u)",
               blob.cfg.brightness, blob.cfg.dimTimeoutSec, blob.cfg.themeIndex);
    return Error::None;
}

Error SettingsStore::resetDefaults(AppConfig& out) {
    out = AppConfig{};
    out.sanitize();
    return save(out);
}

} // namespace krax
