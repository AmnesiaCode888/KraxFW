#pragma once

#include "core/Types.hpp"
#include "services/ServiceHub.hpp"
#include <cstddef>
#include <cstdint>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

namespace krax {

/// Pure USB-C CDC NDJSON protocol v2 handler (WiFi config, LittleFS addons, and USB-OTA).
class UsbProvisioner {
public:
    using ToastFn = void (*)(const char* msg, ToastTone tone);
    using OpenModuleFn = void (*)(const char* moduleId);

    ~UsbProvisioner();

    void poll(ServiceHub& services, ToastFn onToast, OpenModuleFn onOpenModule = nullptr);
    bool isOtaActive() const { return otaActive_; }

private:
    static constexpr size_t kLineBufSize = 2048;
    static constexpr size_t kMaxAddonBytes = 32768;
    static constexpr size_t kMaxChunkBytes = 1024;
    static constexpr size_t kMinOtaBytes = 65536;
    static constexpr size_t kAddonListPageSize = 8;

    void handleLine(const char* line, ServiceHub& services, ToastFn onToast, OpenModuleFn onOpenModule);
    void sendHello(const ServiceHub& services);
    void sendError(const char* msg) const;

    void handleWifiSet(const char* line, ServiceHub& services, ToastFn onToast);
    void handleWifiList(const ServiceHub& services) const;
    void handleWifiDel(const char* line, ServiceHub& services);
    void handleModeSet(const char* line, ServiceHub& services);

    void handleAddonList(const char* line);
    void handleAddonBegin(const char* line);
    void handleAddonChunk(const char* line);
    void handleAddonCommit(const char* line, ToastFn onToast);
    void handleAddonDel(const char* line);
    void handleAddonRun(const char* line, OpenModuleFn onOpenModule);

    void handleOtaBegin(const char* line, ToastFn onToast);
    void handleOtaChunk(const char* line);
    void handleOtaCommit(const char* line, ToastFn onToast);
    void handleOtaAbort();
    void handleRebootBootloader();

    bool ensureLittleFs();
    void cleanupAddonTmp();
    void resetOtaState();
    void abortOta();

    char lineBuf_[kLineBufSize]{};
    size_t lineLen_ = 0;
    bool overflow_ = false;
    bool fsReady_ = false;

    bool addonUploadOpen_ = false;
    bool addonHasExpectedSize_ = false;
    char addonSlug_[41]{};
    char addonExt_[4]{};
    size_t addonBytes_ = 0;
    size_t addonExpectedBytes_ = 0;
    uint32_t addonCrc_ = 0;

    bool otaActive_ = false;
    esp_ota_handle_t otaHandle_ = 0;
    const esp_partition_t* otaPart_ = nullptr;
    size_t otaBytes_ = 0;
    size_t otaExpectedBytes_ = 0;
    bool otaHasExpectedSha_ = false;
    char otaExpectedSha_[65]{};
    mbedtls_sha256_context otaShaCtx_{};
};

} // namespace krax
