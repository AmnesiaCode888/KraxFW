#pragma once

#include "modules/IModule.hpp"
#include <cstddef>
#include <cstdint>

namespace krax {

// Dedicated Internet & Offline/Online Mode setup screen (decoupled from krax.app accounts).
// Gives users effortless, passwordless ways to get online:
//   1. WPS Push-Button (press router WPS button -> zero password typing)
//   2. Phone / Mac QR portal (KraxFW-Setup, plain-text password + Wi-Fi QR paste)
//   3. Scan & join (plain-text password entry by default)
//   4. Saved pairs (1-tap reconnect or delete)
//   5. Explicit Offline / Online mode switch
class WifiSetupModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override;
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    enum class View : uint8_t {
        Menu = 0,
        Saved,
        Wps,
    };

    static constexpr uint8_t kMenuItems = 5;

    View view_ = View::Menu;
    uint8_t cursor_ = 0;
    uint8_t savedCursor_ = 0;
    uint8_t animPhase_ = 0;
    uint32_t lastAnimMs_ = 0;
};

static_assert(sizeof(WifiSetupModule) <= 4096, "WifiSetupModule must fit in 4 KB module arena");
static_assert(alignof(WifiSetupModule) <= 8, "WifiSetupModule alignment must be <= 8");

} // namespace krax
