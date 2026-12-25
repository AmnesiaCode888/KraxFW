#pragma once

#include "core/Config.hpp"
#include "core/Types.hpp"
#include "hal/Hal.hpp"
#include "ui/DirtyCanvas.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"
#include <cstdint>

namespace krax {

namespace ui {
class Screen;
}

struct ServiceHub;

// Context passed into every module callback; keeps modules decoupled from AppKernel internals.
struct AppContext {
    Hal& hal;
    AppConfig& config;
    const ui::Theme& (*getTheme)(const AppConfig&);
    void (*showToast)(const char* msg);
    void (*showToastTone)(const char* msg, ToastTone tone);
    void (*requestDirty)(uint8_t flags);
    void (*applyTheme)(uint8_t index);
    void (*applyBrightness)(uint8_t pct);
    void (*markConfigDirty)();
    void (*openModule)(const char* moduleId);
    ServiceHub* services = nullptr;
};

enum class ModuleResult : uint8_t {
    Stay = 0,
    Exit,
};

struct ModuleDescriptor {
    const char* id;
    const char* title;
    const char* badge;      // Short tag shown in category list (e.g. "LIVE", "USB/BT", "HW")
    Category category;
    ui::ModuleIcon icon;
    bool isStub;
};

class IModule {
public:
    virtual ~IModule() = default;

    virtual void onEnter(AppContext& ctx) { (void)ctx; }
    virtual void onTick(AppContext& ctx, uint32_t nowMs) { (void)ctx; (void)nowMs; }
    virtual ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) = 0;
    virtual void onRender(AppContext& ctx, ui::BandPainter& p) = 0;
    virtual void onExit(AppContext& ctx) { (void)ctx; }

    virtual const char* screenTitle() const { return nullptr; }
    virtual bool wantsRawKeys() const { return false; }

    // Optional live context chip inside the status bar (e.g. "12", "USB", "BT", "INT")
    virtual bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
        (void)ctx; (void)out; (void)maxLen; (void)outColor;
        return false;
    }

    // Optional 1px animated scan rail under the status bar (-1 = hidden, 0..100 = segment pos)
    virtual int8_t scanRailPhase(uint32_t nowMs) const {
        (void)nowMs;
        return -1;
    }

    virtual const ui::KeyHint* footerHints(size_t& outCount) const {
        outCount = 0;
        return nullptr;
    }

    // Opt-in bridge for screens built on the new ui::Screen + ui::UiHost architecture.
    // Returns nullptr for legacy IModule implementations (backward compatible).
    virtual ui::Screen* asScreen() { return nullptr; }
    virtual const ui::Screen* asScreen() const { return nullptr; }
};

} // namespace krax
