#pragma once

#include "CategoryView.hpp"
#include "HomeView.hpp"
#include "core/Config.hpp"
#include "core/NavModel.hpp"
#include "hal/Hal.hpp"
#include "modules/IModule.hpp"
#include "ui/DirtyCanvas.hpp"
#include <cstdint>

namespace krax {

// Central firmware kernel: owns HAL, DirtyCanvas, navigation stack, idle dimmer,
// dirty-region rendering, footer-morph toasts, debounced NVS auto-save, and leak watchdog.
class AppKernel {
public:
    AppKernel();

    bool begin();
    void tick();

    static AppKernel* instance() { return s_instance_; }

private:
    void handleEvent(const KeyEvent& rawEv);
    void enterCategory(Category cat);
    void launchModule(size_t regIdx);
    void exitActiveModule();
    void popNavigation();

    void flushPendingConfig(bool notify);
    void renderDirty(uint32_t nowMs);
    void updateIdleDimmer(uint32_t nowMs);
    void showToastInternal(const char* msg, ToastTone tone);

    static const ui::Theme& themeCallback(const AppConfig& cfg);
    static void toastCallback(const char* msg);
    static void toastToneCallback(const char* msg, ToastTone tone);
    static void dirtyCallback(uint8_t flags);
    static void applyThemeCallback(uint8_t idx);
    static void applyBrightnessCallback(uint8_t pct);
    static void markConfigDirtyCallback();
    static void openModuleCallback(const char* moduleId);

    Hal hal_;
    AppConfig config_{};
    ui::DirtyCanvas canvas_;
    AppContext ctx_;

    HomeView home_;
    CategoryView categoryView_;
    NavStack<6> nav_;

    size_t activeModuleIdx_ = 0;
    uint32_t moduleEnterHeap_ = 0;
    char pendingModuleId_[24]{};

    uint8_t dirty_ = Dirty::All;
    uint32_t bootMs_ = 0;
    uint32_t lastUsbPollMs_ = 0;
    uint32_t lastActivityMs_ = 0;
    uint32_t lastHudTickMs_ = 0;
    uint32_t lastRailTickMs_ = 0;
    int8_t prevRailPhase_ = -1;
    bool prevCaps_ = false;
    bool prevUsbMounted_ = false;
    bool prevBtConnected_ = false;
    bool userInteracted_ = false;
    bool bootAutoOpened_ = false;

    bool configDirty_ = false;
    uint32_t configSaveDueMs_ = 0;

    char toastText_[40]{};
    ToastTone toastTone_ = ToastTone::Info;
    uint32_t toastUntilMs_ = 0;

    static AppKernel* s_instance_;
};

} // namespace krax
