#pragma once

#include "modules/IModule.hpp"
#include <cstddef>
#include <cstdint>
#include <lgfx/utility/lgfx_qrcode.h>

namespace krax {

// Captive-portal Wi-Fi configuration & DuckyScript manager with scannable QR codes.
// WebServer and DNSServer live behind file-scope static pointers so this module stays
// tiny inside ModuleRegistry's 4 KB placement-new arena.
class WebPortalModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return "Web Portal"; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    static constexpr uint8_t kMaxQrVersion = 4; // Up to 33x33 modules
    static constexpr size_t kQrBufSize = 144;   // >= lgfx_qrcode_getBufferSize(4) = 137

    enum class QrMode : uint8_t {
        Wifi = 0,
        Url = 1,
    };

    void regenerateQr();

    QRCode qr_{};
    uint8_t qrBuf_[kQrBufSize]{};
    uint32_t lastPollMs_ = 0;
    uint8_t clients_ = 0;
    QrMode qrMode_ = QrMode::Wifi;
    bool qrOk_ = false;
    bool apActive_ = false;
};

static_assert(sizeof(WebPortalModule) <= 4096, "WebPortalModule must fit in 4 KB module arena");
static_assert(alignof(WebPortalModule) <= 8, "WebPortalModule alignment must be <= 8");

} // namespace krax
