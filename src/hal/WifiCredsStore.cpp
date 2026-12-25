#include "WifiCredsStore.hpp"
#include "BoardConfig.hpp"
#include <cstring>
#include <nvs.h>
#include <nvs_flash.h>

namespace krax {

namespace {
constexpr const char* kNamespace = FirmwareInfo::kStorageNamespace;
constexpr const char* kKeyBlob = "wifi_v1";

struct StoredWifiBlob {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;
    WifiCredsStore::List list;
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
} // namespace

Result<WifiCredsStore::List> WifiCredsStore::load() const {
    List empty{};
    nvs_handle_t handle = 0;
    const esp_err_t openErr = nvs_open(kNamespace, NVS_READONLY, &handle);
    if (openErr == ESP_ERR_NVS_NOT_FOUND) return Result<List>::success(empty);
    if (openErr != ESP_OK) return Result<List>::failure(Error::BusError);

    StoredWifiBlob blob{};
    size_t len = sizeof(blob);
    const esp_err_t getErr = nvs_get_blob(handle, kKeyBlob, &blob, &len);
    nvs_close(handle);

    if (getErr == ESP_ERR_NVS_NOT_FOUND) return Result<List>::success(empty);
    if (getErr != ESP_OK || len != sizeof(blob)) return Result<List>::failure(Error::CorruptData);
    if (blob.magic != FirmwareInfo::kBuildMagic || blob.version != 1 ||
        blob.checksum != fnv1a(&blob.list, sizeof(blob.list)) ||
        blob.list.count > kMaxSaved) {
        return Result<List>::failure(Error::CorruptData);
    }
    return Result<List>::success(blob.list);
}

Error WifiCredsStore::save(const List& list) const {
    nvs_handle_t handle = 0;
    if (nvs_open(kNamespace, NVS_READWRITE, &handle) != ESP_OK) {
        return Error::BusError;
    }
    StoredWifiBlob blob{};
    blob.magic = FirmwareInfo::kBuildMagic;
    blob.version = 1;
    blob.list = list;
    blob.checksum = fnv1a(&blob.list, sizeof(blob.list));

    const esp_err_t setErr = nvs_set_blob(handle, kKeyBlob, &blob, sizeof(blob));
    const esp_err_t comErr = (setErr == ESP_OK) ? nvs_commit(handle) : setErr;
    nvs_close(handle);
    return comErr == ESP_OK ? Error::None : Error::NoSpace;
}

Error WifiCredsStore::upsert(const char* ssid, const char* password) const {
    if (!ssid || !ssid[0]) return Error::InvalidArg;
    auto res = load();
    if (res.err != Error::None && res.err != Error::CorruptData) {
        return res.err;
    }
    List list = res.ok() ? res.value : List{};

    // Move existing or new entry to index 0 (most recently used).
    int found = -1;
    for (uint8_t i = 0; i < list.count; ++i) {
        if (strcmp(list.entries[i].ssid, ssid) == 0) {
            found = i;
            break;
        }
    }
    if (found > 0) {
        for (int i = found; i > 0; --i) list.entries[i] = list.entries[i - 1];
    } else if (found < 0) {
        const uint8_t shiftEnd = list.count < kMaxSaved ? list.count : static_cast<uint8_t>(kMaxSaved - 1);
        for (int i = shiftEnd; i > 0; --i) list.entries[i] = list.entries[i - 1];
        if (list.count < kMaxSaved) ++list.count;
    }
    snprintf(list.entries[0].ssid, sizeof(list.entries[0].ssid), "%s", ssid);
    snprintf(list.entries[0].password, sizeof(list.entries[0].password), "%s", password ? password : "");
    return save(list);
}

Error WifiCredsStore::remove(const char* ssid) const {
    if (!ssid || !ssid[0]) return Error::InvalidArg;
    auto res = load();
    if (!res.ok()) return res.err;
    List list = res.value;
    for (uint8_t i = 0; i < list.count; ++i) {
        if (strcmp(list.entries[i].ssid, ssid) == 0) {
            for (uint8_t j = i; j + 1 < list.count; ++j) list.entries[j] = list.entries[j + 1];
            --list.count;
            list.entries[list.count] = WifiCredential{};
            return save(list);
        }
    }
    return Error::NotFound;
}

bool WifiCredsStore::find(const char* ssid, char (&outPass)[65]) const {
    outPass[0] = '\0';
    if (!ssid || !ssid[0]) return false;
    auto res = load();
    if (!res.ok()) return false;
    for (uint8_t i = 0; i < res.value.count; ++i) {
        if (strcmp(res.value.entries[i].ssid, ssid) == 0) {
            snprintf(outPass, sizeof(outPass), "%s", res.value.entries[i].password);
            return true;
        }
    }
    return false;
}

} // namespace krax
