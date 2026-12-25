#pragma once

#include "CategoryView.hpp"
#include "HomeView.hpp"
#include "core/AnimMath.hpp"
#include "core/Config.hpp"
#include "core/NavModel.hpp"
#include "core/UsbProvisioner.hpp"
#include "hal/Hal.hpp"
#include "modules/IModule.hpp"
#include "services/ServiceHub.hpp"
#include "ui/Components.hpp"
#include "ui/DirtyCanvas.hpp"
#include "ui/Screen.hpp"
#include "ui/UiProfile.hpp"
#include <cstdint>

namespace krax {

// Central firmware kernel: owns HAL, ServiceHub, DirtyCanvas, navigation stack,
// idle dimmer, dirty-region rendering, footer-morph toasts, host overlays (text editor & confirm),
// debounced NVS auto-save, and leak watchdog.
class AppKernel final : public ui::UiHost {
public:
    AppKernel();

    bool begin();
    void tick();

    static AppKernel* instance() { return s_instance_; }

    // ui::UiHost implementation
    const ui::Theme& theme() const override;
    const ui::UiProfile& profile() const override { return ui::kCardputerProfile; }
    uint32_t nowMs() const override;
    void invalidate(uint8_t dirtyFlags) override;
    void toast(const char* msg, ToastTone tone = ToastTone::Info) override;
    void openModule(const char* moduleId) override;
    void pop() override { popRequested_ = true; }
    void applyTheme(uint8_t themeIndex) override;
    void applyBrightness(uint8_t pct) override;
    void markConfigDirty() override;

    void openTextEditor(const ui::TextEditorRequest& req) override;
    bool isTextEditorOpen() const override { return textEditor_.active(); }

    bool isConfirming(uint16_t actionId) const override;
    void requestConfirm(uint16_t actionId, uint32_t durationMs = 2500u) override;
    void clearConfirm() override;
    uint16_t activeConfirmId() const override;

    ServiceHub& services() override { return services_; }
    const ServiceHub& services() const override { return services_; }

private:
    void handleEvent(const KeyEvent& rawEv);
    void enterCategory(Category cat);
    void launchModule(size_t regIdx);
    void processPendingModule();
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
    UsbProvisioner usbProvisioner_{};
    ServiceHub services_;
    ui::DirtyCanvas canvas_;
    AppContext ctx_;

    HomeView home_;
    CategoryView categoryView_;
    NavStack<6> nav_;

    ui::TextEditorOverlay textEditor_{};
    uint16_t confirmId_ = 0xFFFF;
    uint32_t confirmUntilMs_ = 0;
    bool popRequested_ = false;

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
    bool deepSleeping_ = false;
    bool userInteracted_ = false;
    bool bootAutoOpened_ = false;

    bool configDirty_ = false;
    uint32_t configSaveDueMs_ = 0;

    ActionPulse toastPulse_{};
    ActionPulse navPulse_{};
    ActionPulse keyPulse_{};
    const char* pressedKey_ = nullptr;
    char toastText_[40]{};
    ToastTone toastTone_ = ToastTone::Info;
    uint32_t toastUntilMs_ = 0;

    static AppKernel* s_instance_;
};

} // namespace krax
