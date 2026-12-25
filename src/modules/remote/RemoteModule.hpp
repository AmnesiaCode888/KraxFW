#pragma once

#include "core/HackShow.hpp"
#include "core/NavModel.hpp"
#include "core/RemoteModel.hpp"
#include "core/TextInput.hpp"
#include "modules/IModule.hpp"
#include <cstdint>

namespace krax {

// A single module owns each Remote session, including the active transport.
class RemoteModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return "Remote"; }
    bool wantsRawKeys() const override { return phase_ == Phase::Console || phase_ == Phase::UrlInput; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    enum class Phase : uint8_t {
        ModeSelect = 0, // Side-by-side: 1 USB | 2 BLE
        WaitUsb,        // Listening for USB-C cable mount
        WaitBle,        // Advertising as Krax-Remote until PC pairs
        Panel,          // 2x4 instant action deck (hotkeys 1..8)
        Hack,
        Console,        // Direct buffered command typing
        UrlInput,       // Type website domain/URL -> open in PC browser
    };

    enum class MacroKind : uint8_t {
        None = 0,
        RunCmd,
    };

    void enterMode(AppContext& ctx, uint8_t mode);
    void startCommand(AppContext& ctx, const char* cmd, bool fullscreen,
                      const char* toast, ToastTone tone);
    void stopMacro();
    void tickMacro(AppContext& ctx, uint32_t nowMs);
    void showPage(AppContext& ctx, remote::Page page);
    void activate(AppContext& ctx, uint8_t slot);
    void pointerInput(AppContext& ctx, const KeyEvent& ev);
    void pointerMove(AppContext& ctx, uint32_t now);
    void releasePending(HidRemote& hid);
    void renderPanel(AppContext& ctx, ui::BandPainter& p) const;
    void executeAction(AppContext& ctx, uint8_t actionIdx);
    void disconnectAll(AppContext& ctx);
    bool sendLine(AppContext& ctx, const char* line);

    Phase phase_ = Phase::ModeSelect;
    uint8_t modeIdx_ = 0;   // 0 = USB, 1 = BLE
    GridNav actionGrid_{};  // 4x2 grid (8 actions)

    remote::Page page_ = remote::Page::Hub;
    uint8_t cursors_[uint8_t(remote::Page::Prank) + 1]{};
    uint8_t repeatSlot_ = 0xff;
    uint8_t flashSlot_ = 0xff;
    uint32_t flashUntil_ = 0;
    remote::Motion motion_{};
    uint8_t buttons_ = 0;
    bool consumerDown_ = false;
    bool drag_ = false;
    uint32_t releaseDue_ = 0;
    uint32_t slideStart_ = 0;
    uint32_t slideSeconds_ = 0;
    bool presenting_ = false;
    uint8_t battery_ = 0;

    // Command macro runner (Win+R + chunked ASCII typing)
    MacroKind macro_ = MacroKind::None;
    uint8_t macroStep_ = 0;
    uint32_t macroNextMs_ = 0;
    const char* macroCmd_ = nullptr;
    const char* macroToast_ = nullptr;
    uint16_t macroPos_ = 0;
    ToastTone macroTone_ = ToastTone::Ok;
    bool macroF11_ = false;
    remote::HackShow show_{};
    bool localShow_ = false;
    void openShow(AppContext& ctx);
    void showInput(AppContext& ctx, const KeyEvent& ev);
    void drawShow(AppContext& ctx, ui::BandPainter& p) const;

    // Live console buffer
    TextInput<47> consoleInput_{};
    char lastSent_[32]{};

    // URL launcher buffer (auto-prefixes https://)
    TextInput<63> urlInput_{};
    char urlCmdBuf_[80]{};
    char lastUrl_[32]{};

    bool prevUsbMounted_ = false;
    bool linkingBt_ = false;
    bool btSettingsOpened_ = false;
    uint32_t closeBtWinDueMs_ = 0;
    uint32_t animLastMs_ = 0;
    uint8_t animPhase_ = 0;
};

} // namespace krax
