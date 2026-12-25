#pragma once

#include "core/TextInput.hpp"
#include "modules/IModule.hpp"
#include <cstddef>
#include <cstdint>
#include <lgfx/utility/lgfx_qrcode.h>

namespace krax {

// Live zero-heap QR Code Generator using LovyanGFX's built-in lgfx_qrcode C API.
// Supports presets (KraxFW URL, Saved WiFi, Hello World, Custom) and inline editing.
class QrToolModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;

    const char* screenTitle() const override { return "QR Code"; }
    bool wantsRawKeys() const override { return editing_; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    static constexpr uint8_t kPresetCount = 4;
    static constexpr uint8_t kMaxQrVersion = 4;         // Up to 33x33 modules
    static constexpr size_t kQrBufSize = 144;           // >= lgfx_qrcode_getBufferSize(4) = 137
    static constexpr size_t kTextMaxLen = 64;
    static constexpr size_t kWifiPayloadSize = 128;

    enum class QrStatus : uint8_t {
        Ok = 0,
        Empty,
        TooLong,
    };

    void loadWifiPreset(AppContext& ctx);
    const char* activePayload() const;
    const char* presetTitle() const;
    void regenerate();
    void beginEdit();

    QRCode qr_{};
    uint8_t qrBuf_[kQrBufSize]{};
    TextInput<kTextMaxLen> editInput_{};
    char customText_[kTextMaxLen + 1]{};
    char wifiPayload_[kWifiPayloadSize]{};

    uint8_t preset_ = 0;
    uint8_t prevNonWifiPreset_ = 0;
    QrStatus qrStatus_ = QrStatus::Empty;
    bool editing_ = false;
    bool hasWifi_ = false;
};

static_assert(sizeof(QrToolModule) <= 4096, "QrToolModule must fit in 4 KB module arena");
static_assert(alignof(QrToolModule) <= 8, "QrToolModule alignment must be <= 8");

} // namespace krax
