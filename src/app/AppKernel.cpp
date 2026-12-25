#include "AppKernel.hpp"
#include "BoardConfig.hpp"
#include "core/Logger.hpp"
#include "core/MemoryStats.hpp"
#include "modules/ModuleRegistry.hpp"
#include "ui/Layout.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"
#include <Arduino.h>
#include <WiFi.h>
#include <esp32-hal-cpu.h>
#include <esp_timer.h>
#include <cstdio>
#include <cstring>

namespace krax {

AppKernel* AppKernel::s_instance_ = nullptr;

static KeyEvent translateLegendNav(KeyEvent ev, bool allowLegend) {
    if (!allowLegend || ev.code != KeyCode::Char) return ev;
    switch (ev.ch) {
        case ';': ev.code = KeyCode::Up;    break;
        case '.': ev.code = KeyCode::Down;  break;
        case ',': ev.code = KeyCode::Left;  break;
        case '/': ev.code = KeyCode::Right; break;
        default: break;
    }
    return ev;
}

AppKernel::AppKernel()
    : services_(hal_, config_),
      ctx_{
          hal_,
          config_,
          &AppKernel::themeCallback,
          &AppKernel::toastCallback,
          &AppKernel::toastToneCallback,
          &AppKernel::dirtyCallback,
          &AppKernel::applyThemeCallback,
          &AppKernel::applyBrightnessCallback,
          &AppKernel::markConfigDirtyCallback,
          &AppKernel::openModuleCallback,
          &services_,
      } {}

const ui::Theme& AppKernel::theme() const {
    return ui::themeByIndex(config_.themeIndex);
}

uint32_t AppKernel::nowMs() const {
    return millis();
}

void AppKernel::invalidate(uint8_t dirtyFlags) {
    dirty_ |= dirtyFlags;
}

void AppKernel::toast(const char* msg, ToastTone tone) {
    showToastInternal(msg, tone);
}

void AppKernel::openModule(const char* moduleId) {
    if (!moduleId || !moduleId[0]) return;
    snprintf(pendingModuleId_, sizeof(pendingModuleId_), "%s", moduleId);
}

void AppKernel::applyTheme(uint8_t themeIndex) {
    config_.themeIndex = themeIndex < ui::kThemeCount ? themeIndex : 0;
    dirty_ = Dirty::All;
}

void AppKernel::applyBrightness(uint8_t pct) {
    hal_.display.setBrightness(pct);
}

void AppKernel::markConfigDirty() {
    configDirty_ = true;
    configSaveDueMs_ = millis() + 1500u;
}

void AppKernel::openTextEditor(const ui::TextEditorRequest& req) {
    textEditor_.open(req);
    dirty_ = Dirty::All;
}

bool AppKernel::isConfirming(uint16_t actionId) const {
    if (confirmId_ == 0xFFFF || confirmId_ != actionId) return false;
    return static_cast<int32_t>(confirmUntilMs_ - millis()) > 0;
}

void AppKernel::requestConfirm(uint16_t actionId, uint32_t durationMs) {
    confirmId_ = actionId;
    confirmUntilMs_ = millis() + durationMs;
}

void AppKernel::clearConfirm() {
    confirmId_ = 0xFFFF;
}

uint16_t AppKernel::activeConfirmId() const {
    if (confirmId_ == 0xFFFF) return 0xFFFF;
    return static_cast<int32_t>(confirmUntilMs_ - millis()) > 0 ? confirmId_ : 0xFFFF;
}

const ui::Theme& AppKernel::themeCallback(const AppConfig& cfg) {
    return ui::themeByIndex(cfg.themeIndex);
}

void AppKernel::toastCallback(const char* msg) {
    if (s_instance_) s_instance_->showToastInternal(msg, ToastTone::Info);
}

void AppKernel::toastToneCallback(const char* msg, ToastTone tone) {
    if (s_instance_) s_instance_->showToastInternal(msg, tone);
}

void AppKernel::dirtyCallback(uint8_t flags) {
    if (s_instance_) s_instance_->dirty_ |= flags;
}

void AppKernel::applyThemeCallback(uint8_t idx) {
    if (!s_instance_) return;
    s_instance_->config_.themeIndex = idx < ui::kThemeCount ? idx : 0;
    s_instance_->dirty_ = Dirty::All;
}

void AppKernel::applyBrightnessCallback(uint8_t pct) {
    if (!s_instance_) return;
    s_instance_->hal_.display.setBrightness(pct);
}

void AppKernel::markConfigDirtyCallback() {
    if (!s_instance_) return;
    s_instance_->configDirty_ = true;
    s_instance_->configSaveDueMs_ = millis() + 1500u;
}

void AppKernel::openModuleCallback(const char* moduleId) {
    if (!s_instance_ || !moduleId || !moduleId[0]) return;
    snprintf(s_instance_->pendingModuleId_, sizeof(s_instance_->pendingModuleId_), "%s", moduleId);
}

void AppKernel::processPendingModule() {
    if (pendingModuleId_[0] == '\0') return;
    if (deepSleeping_) {
        deepSleeping_ = false;
        setCpuFrequencyMhz(240);
        if (WiFi.getMode() != WIFI_OFF) {
            WiFi.setSleep(false);
        }
        hal_.display.wakeup();
        dirty_ = Dirty::All;
    }
    if (hal_.display.isDimmed()) {
        hal_.display.setDimmed(false);
    }
    lastActivityMs_ = millis();

    char targetId[sizeof(pendingModuleId_)]{};
    snprintf(targetId, sizeof(targetId), "%s", pendingModuleId_);
    pendingModuleId_[0] = '\0';
    const size_t regIdx = ModuleRegistry::findById(targetId);
    if (regIdx < ModuleRegistry::totalCount()) {
        launchModule(regIdx);
    } else {
        showToastInternal("Module missing", ToastTone::Err);
    }
}

void AppKernel::flushPendingConfig(bool notify) {
    if (!configDirty_) return;
    configDirty_ = false;
    const Error err = hal_.settings.save(config_);
    if (notify) {
        if (err == Error::None) {
            showToastInternal("Saved", ToastTone::Ok);
        } else {
            showToastInternal("Save failed", ToastTone::Err);
        }
    }
}

void AppKernel::showToastInternal(const char* msg, ToastTone tone) {
    if (!msg) return;
    snprintf(toastText_, sizeof(toastText_), "%s", msg);
    toastTone_ = tone;
    toastPulse_.start(millis());
    toastUntilMs_ = toastPulse_.started + 1400u;
    // In-place footer morph: never obscures content rows or requires content SPI redraw
    dirty_ |= Dirty::Footer;
}

bool AppKernel::begin() {
    s_instance_ = this;

    const bool ok = hal_.begin(config_);
    if (!ok) {
        KRAX_LOGE("APP", "HAL init failed");
        return false;
    }

    canvas_.begin(hal_.display);
    services_.net.begin(hal_);
    home_.setStyle(config_.homeStyle);
    home_.setSelected(static_cast<uint8_t>(Category::Remote));
    nav_.clear();
    nav_.push({ScreenKind::Home, 0, 0});

    lastActivityMs_ = millis();
    bootMs_ = lastActivityMs_;
    lastUsbPollMs_ = lastActivityMs_;
    lastHudTickMs_ = lastActivityMs_;
    lastRailTickMs_ = lastActivityMs_;
    prevUsbMounted_ = hal_.hid.isUsbMounted();
    prevBtConnected_ = hal_.hid.isBleConnected();
    userInteracted_ = false;
    bootAutoOpened_ = false;
    navPulse_.start(millis());
    dirty_ = Dirty::All;

    // Always boot to Home cleanly; press R anytime for USB Remote or W for WiFi setup.
    if (prevUsbMounted_) {
        showToastInternal("USB ready · R = Remote", ToastTone::Info);
    }

    const auto mem = captureMemorySnapshot();
    const auto& pw = hal_.power.telemetry();
    KRAX_LOGI("BOOT", "%s v%s (%s)", FirmwareInfo::kName, FirmwareInfo::kVersion, FirmwareInfo::kBoardName);
    KRAX_LOGI("BOOT", "Chip=%s r%u %uMHz Flash=%luMB PSRAM=%luKB",
               mem.chipModel, mem.chipRevision, mem.cpuFreqMhz,
               static_cast<unsigned long>(mem.flashSize / (1024u * 1024u)),
               static_cast<unsigned long>(mem.psramSize / 1024u));
    KRAX_LOGI("BOOT", "Heap free=%luB min=%luB maxBlk=%luB app=%luKB",
               static_cast<unsigned long>(mem.freeHeap),
               static_cast<unsigned long>(mem.minFreeHeap),
               static_cast<unsigned long>(mem.maxAllocBlock),
               static_cast<unsigned long>(mem.sketchUsed / 1024u));
    KRAX_LOGI("BOOT", "Battery=%umV (%u%%) state=%s modules=%u",
               pw.filteredMv, pw.percent, powerStateLabel(pw.state),
               static_cast<unsigned>(ModuleRegistry::totalCount()));

    renderDirty(lastActivityMs_);
    return true;
}

void AppKernel::enterCategory(Category cat) {
    if (auto* top = nav_.top()) {
        top->savedCursor = home_.selected();
    }
    // Single-module categories launch directly — zero extra tap
    if (ModuleRegistry::countInCategory(cat, true) == 1) {
        const size_t regIdx = ModuleRegistry::findByCategory(cat, 0);
        if (regIdx < ModuleRegistry::totalCount()) {
            launchModule(regIdx);
            return;
        }
    }
    categoryView_.enter(cat, 0);
    nav_.push({ScreenKind::Category, static_cast<uint8_t>(cat), 0});
    navPulse_.start(millis());
    dirty_ = Dirty::All;
}

void AppKernel::launchModule(size_t regIdx) {
    const auto* entry = ModuleRegistry::entryAt(regIdx);
    if (!entry) return;

    if (auto* top = nav_.top(); top && top->kind == ScreenKind::Category) {
        top->savedCursor = categoryView_.selected();
    } else if (top && top->kind == ScreenKind::Module) {
        // Defer exit of current module until caller returns from onInput().
        exitActiveModule();
    }

    moduleEnterHeap_ = currentFreeHeap();
    IModule* mod = ModuleRegistry::constructActive(regIdx);
    if (!mod) {
        showToastInternal("Launch error", ToastTone::Err);
        return;
    }

    if (!nav_.push({ScreenKind::Module, static_cast<uint8_t>(regIdx), 0})) {
        KRAX_LOGW("NAV", "Stack full launching '%s', replacing top", entry->desc.id);
        if (auto* top = nav_.top()) {
            top->kind = ScreenKind::Module;
            top->index = static_cast<uint8_t>(regIdx);
            top->savedCursor = 0;
        }
    }
    activeModuleIdx_ = regIdx;
    textEditor_.close();
    clearConfirm();
    popRequested_ = false;
    navPulse_.start(millis());
    dirty_ = Dirty::All;
    KRAX_LOGI("MOD", "Enter '%s' (heap=%luB)", entry->desc.id,
               static_cast<unsigned long>(moduleEnterHeap_));
    if (ui::Screen* scr = mod->asScreen()) {
        scr->onMount(*this);
    } else {
        mod->onEnter(ctx_);
    }
}

void AppKernel::exitActiveModule() {
    flushPendingConfig(false);
    textEditor_.close();
    clearConfirm();
    popRequested_ = false;

    IModule* mod = ModuleRegistry::active();
    const auto* entry = ModuleRegistry::entryAt(activeModuleIdx_);
    if (mod) {
        if (ui::Screen* scr = mod->asScreen()) {
            scr->onUnmount(*this);
        } else {
            mod->onExit(ctx_);
        }
        ModuleRegistry::destroyActive();
    }

    const uint32_t afterHeap = currentFreeHeap();
    const int32_t delta = static_cast<int32_t>(afterHeap) - static_cast<int32_t>(moduleEnterHeap_);
    if (delta < -128) {
        KRAX_LOGW("MOD", "Exit '%s' heap delta=%ldB (LEAK?)",
                   entry ? entry->desc.id : "?", static_cast<long>(delta));
    } else {
        KRAX_LOGI("MOD", "Exit '%s' heap delta=%ldB free=%luB",
                   entry ? entry->desc.id : "?", static_cast<long>(delta),
                   static_cast<unsigned long>(afterHeap));
    }
}

void AppKernel::popNavigation() {
    const auto* top = nav_.top();
    if (!top || nav_.depth() <= 1) return;

    if (top->kind == ScreenKind::Module) {
        exitActiveModule();
    }

    NavEntry popped{};
    nav_.pop(popped);

    if (const auto* nowTop = nav_.top()) {
        if (nowTop->kind == ScreenKind::Category) {
            categoryView_.enter(static_cast<Category>(nowTop->index), nowTop->savedCursor);
        } else if (nowTop->kind == ScreenKind::Home) {
            home_.setSelected(static_cast<uint8_t>(nowTop->savedCursor));
        } else if (nowTop->kind == ScreenKind::Module) {
            const size_t regIdx = nowTop->index;
            const auto* entry = ModuleRegistry::entryAt(regIdx);
            moduleEnterHeap_ = currentFreeHeap();
            IModule* mod = ModuleRegistry::constructActive(regIdx);
            if (mod) {
                activeModuleIdx_ = regIdx;
                KRAX_LOGI("MOD", "Resume '%s' (heap=%luB)", entry ? entry->desc.id : "?",
                           static_cast<unsigned long>(moduleEnterHeap_));
                if (ui::Screen* scr = mod->asScreen()) {
                    scr->onMount(*this);
                } else {
                    mod->onEnter(ctx_);
                }
            }
        }
    }
    navPulse_.start(millis());
    dirty_ = Dirty::All;
}

void AppKernel::handleEvent(const KeyEvent& rawEv) {
    lastActivityMs_ = millis();
    userInteracted_ = true;

    // Wake from deep idle power-save mode on any keypress (consume wake key safely)
    if (deepSleeping_) {
        deepSleeping_ = false;
        setCpuFrequencyMhz(240);
        if (WiFi.getMode() != WIFI_OFF) {
            WiFi.setSleep(false);
        }
        hal_.display.wakeup();
        dirty_ = Dirty::All;
        return;
    }

    // Wake immediately from dimmer on any key without swallowing input
    if (hal_.display.isDimmed()) {
        hal_.display.setDimmed(false);
    }

    const auto* top = nav_.top();
    if (!top) return;

    if (top->kind == ScreenKind::Home) {
        const KeyEvent ev = translateLegendNav(rawEv, config_.keyLegendNav);
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
            (ev.ch == 'w' || ev.ch == 'W')) {
            const size_t wifiIdx = ModuleRegistry::findById("krax.wifi");
            if (wifiIdx < ModuleRegistry::totalCount()) {
                launchModule(wifiIdx);
            }
            return;
        }
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
            (ev.ch == 'r' || ev.ch == 'R') &&
            (hal_.hid.isUsbMounted() || hal_.hid.isBleConnected())) {
            const size_t remoteIdx = ModuleRegistry::findById("remote.hid");
            if (remoteIdx < ModuleRegistry::totalCount()) {
                hal_.hid.setActiveTransport(hal_.hid.isBleConnected() ? HidTransport::Ble : HidTransport::Usb);
                launchModule(remoteIdx);
            }
            return;
        }
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
            (ev.ch == 'v' || ev.ch == 'V')) {
            config_.homeStyle = static_cast<uint8_t>((config_.homeStyle + 1u) % AppConfig::kHomeStyleCount);
            home_.setStyle(config_.homeStyle);
            markConfigDirtyCallback();
            showToastInternal(HomeModel::kStyleNames[config_.homeStyle], ToastTone::Info);
            dirty_ |= Dirty::Content | Dirty::Footer;
            return;
        }
        const bool wasExpanded = home_.expanded();
        const bool openCat = home_.handleInput(ev, lastActivityMs_);
        if (wasExpanded != home_.expanded()) dirty_ |= Dirty::Footer;
        if (openCat) {
            enterCategory(kCategories[home_.selected()].id);
        }
        return;
    }

    if (top->kind == ScreenKind::Category) {
        const KeyEvent ev = translateLegendNav(rawEv, config_.keyLegendNav);
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
            (ev.ch == 'w' || ev.ch == 'W')) {
            const size_t wifiIdx = ModuleRegistry::findById("krax.wifi");
            if (wifiIdx < ModuleRegistry::totalCount()) {
                launchModule(wifiIdx);
            }
            return;
        }
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Char &&
            (ev.ch == 'r' || ev.ch == 'R') &&
            (hal_.hid.isUsbMounted() || hal_.hid.isBleConnected())) {
            const size_t remoteIdx = ModuleRegistry::findById("remote.hid");
            if (remoteIdx < ModuleRegistry::totalCount()) {
                hal_.hid.setActiveTransport(hal_.hid.isBleConnected() ? HidTransport::Ble : HidTransport::Usb);
                launchModule(remoteIdx);
            }
            return;
        }
        bool back = false;
        size_t launchIdx = ModuleRegistry::totalCount();
        if (categoryView_.handleInput(ev, back, launchIdx)) {
            categoryView_.animate(lastActivityMs_);
            dirty_ |= Dirty::Content;
        }
        if (back) {
            popNavigation();
        } else if (launchIdx < ModuleRegistry::totalCount()) {
            launchModule(launchIdx);
        }
        return;
    }

    if (top->kind == ScreenKind::Module) {
        IModule* mod = ModuleRegistry::active();
        if (!mod) {
            popNavigation();
            return;
        }
        if (textEditor_.active()) {
            const ui::InputAction action = ui::InputAction::fromKeyEvent(rawEv, false);
            textEditor_.handleAction(*this, action);
            return;
        }
        if (ui::Screen* scr = mod->asScreen()) {
            const ui::InputAction action = ui::InputAction::fromKeyEvent(
                rawEv, !scr->wantsRawKeys() && config_.keyLegendNav);
            const ui::ScreenResult res = scr->onAction(*this, action);
            if (res == ui::ScreenResult::Pop || popRequested_) {
                popRequested_ = false;
                pendingModuleId_[0] = '\0';
                popNavigation();
                return;
            }
        } else {
            const KeyEvent ev = mod->wantsRawKeys()
                ? rawEv
                : translateLegendNav(rawEv, config_.keyLegendNav);
            if (mod->onInput(ctx_, ev) == ModuleResult::Exit || popRequested_) {
                popRequested_ = false;
                pendingModuleId_[0] = '\0';
                popNavigation();
                return;
            }
        }
        processPendingModule();
    }
}

void AppKernel::updateIdleDimmer(uint32_t nowMs) {
    const uint32_t idleMs = nowMs - lastActivityMs_;

    // Stage 1: backlight dim after configured dimTimeoutSec
    if (config_.dimTimeoutSec == 0) {
        if (hal_.display.isDimmed() && !deepSleeping_) hal_.display.setDimmed(false);
    } else {
        const uint32_t dimMs = static_cast<uint32_t>(config_.dimTimeoutSec) * 1000u;
        if (!hal_.display.isDimmed() && !deepSleeping_ && idleMs >= dimMs) {
            hal_.display.setDimmed(true);
        }
    }

    // Stage 2: aggressive deep power-save after 5 min of inactivity (unless SoftAP portal is open)
    constexpr uint32_t kDeepSleepTimeoutMs = 5u * 60u * 1000u;
    const wifi_mode_t wm = WiFi.getMode();
    const bool portalActive = (wm == WIFI_AP || wm == WIFI_AP_STA);
    if (!deepSleeping_ && !portalActive && idleMs >= kDeepSleepTimeoutMs) {
        deepSleeping_ = true;
        hal_.display.sleep();
        if (wm != WIFI_OFF) {
            WiFi.setSleep(true);
        }
        setCpuFrequencyMhz(80);
    }
}

void AppKernel::renderDirty(uint32_t nowMs) {
    const auto* top = nav_.top();
    if (!top) return;
    const bool homeDue = top->kind == ScreenKind::Home && home_.due(nowMs);
    const bool rowDue = top->kind == ScreenKind::Category && categoryView_.advance(nowMs);
    if (dirty_ == Dirty::None && !homeDue && !rowDue) return;
    const auto& t = ui::themeByIndex(config_.themeIndex);

    const bool toastVisible = toastText_[0] != '\0' && static_cast<int32_t>(toastUntilMs_ - nowMs) > 0;

    if (dirty_ & Dirty::StatusBar) {
        ui::StatusBarModel sb{};
        sb.lift = navPulse_.frame == 1 || navPulse_.frame == 2 ? 1 : 0;
        sb.isHome = (top->kind == ScreenKind::Home);
        sb.title = sb.isHome ? "Krax" : FirmwareInfo::kName;
        if (sb.isHome) sb.fwVersion = FirmwareInfo::kVersion;
        char ctxBuf[16]{};
        uint16_t ctxCol = t.accentBright;

        if (top->kind == ScreenKind::Category) {
            sb.category = categoryView_.category();
            sb.title = categoryTitle(static_cast<Category>(top->index));
            if (hal_.hid.isBleConnected()) {
                sb.contextLabel = "BT";
                sb.contextColor = t.ok;
            } else if (hal_.hid.isUsbMounted()) {
                sb.contextLabel = "USB";
                sb.contextColor = t.ok;
            } else if (services_.net.state() == NetState::WpsListening) {
                sb.contextLabel = "WPS";
                sb.contextColor = t.accentBright;
            } else if (services_.net.isConnected()) {
                sb.contextLabel = "WiFi";
                sb.contextColor = t.ok;
            }
        } else if (top->kind == ScreenKind::Home) {
            if (hal_.hid.isBleConnected()) {
                sb.contextLabel = "BT";
                sb.contextColor = t.ok;
            } else if (hal_.hid.isUsbMounted()) {
                sb.contextLabel = "USB";
                sb.contextColor = t.ok;
            } else if (services_.net.state() == NetState::WpsListening) {
                sb.contextLabel = "WPS";
                sb.contextColor = t.accentBright;
            } else if (services_.net.isConnected()) {
                sb.contextLabel = "WiFi";
                sb.contextColor = t.ok;
            }
        } else if (top->kind == ScreenKind::Module && ModuleRegistry::active()) {
            auto* mod = ModuleRegistry::active();
            if (const auto* item = ModuleRegistry::entryAt(activeModuleIdx_)) sb.module = item->desc.icon;
            if (const ui::Screen* scr = mod->asScreen()) {
                if (const char* mt = scr->title()) sb.title = mt;
                if (scr->statusChip(*this, ctxBuf, sizeof(ctxBuf), ctxCol)) {
                    sb.contextLabel = ctxBuf;
                    sb.contextColor = ctxCol;
                }
                sb.scanRailPhase = scr->scanRailPhase(nowMs);
            } else {
                if (const char* mt = mod->screenTitle()) sb.title = mt;
                if (mod->statusContext(ctx_, ctxBuf, sizeof(ctxBuf), ctxCol)) {
                    sb.contextLabel = ctxBuf;
                    sb.contextColor = ctxCol;
                }
                sb.scanRailPhase = mod->scanRailPhase(nowMs);
            }
        }

        sb.batteryPct = hal_.power.getBatteryPercent();
        sb.powerState = hal_.power.state();
        sb.showHeapHud = config_.showHeapHud;
        sb.freeHeapBytes = currentFreeHeap();
        sb.cpuLoadPct = currentLoadStats().cpuPct;
        sb.capsLock = (hal_.keyboard.modifiers() & KeyMod::Caps) != 0;

        // StatusBar height is 16px = exactly one single strip transfer (<1 ms SPI)
        canvas_.render(ui::Layout::kStatusBar, t.bg, [&](ui::BandPainter& p) {
            ui::drawStatusBar(p, t, sb);
        });
    }

    if (top->kind == ScreenKind::Home && (homeDue || (dirty_ & Dirty::Content) ||
                                          home_.style() != config_.homeStyle)) {
        const bool styleChanged = (home_.style() != config_.homeStyle);
        if (styleChanged) home_.setStyle(config_.homeStyle);
        const auto pwState = hal_.power.state();
        const HomeStatus hst{
            hal_.hid.isUsbMounted(),
            hal_.hid.isBleConnected(),
            hal_.power.getBatteryPercent(),
            pwState == PowerState::Charging || pwState == PowerState::UsbOrFull,
        };
        home_.paint(canvas_, t, nowMs, styleChanged || (dirty_ & Dirty::Content) != 0, hst);
    } else if ((dirty_ & Dirty::Content) || rowDue) {
        auto region = ui::Layout::kContent;
        if (rowDue && !(dirty_ & Dirty::Content)) {
            const auto row = categoryView_.selectedRow();
            region.y = row.y;
            region.h = row.h;
        }
        canvas_.render(region, t.bg, [&](ui::BandPainter& p) {
            if (top->kind == ScreenKind::Category) {
                categoryView_.render(p, t);
            } else if (top->kind == ScreenKind::Module && ModuleRegistry::active()) {
                if (textEditor_.active()) {
                    textEditor_.draw(p, *this);
                } else if (ui::Screen* scr = ModuleRegistry::active()->asScreen()) {
                    scr->onDraw(*this, p);
                } else {
                    ModuleRegistry::active()->onRender(ctx_, p);
                }
            }
        });
    }

    if (dirty_ & Dirty::Footer) {
        size_t hintCount = 0;
        const ui::KeyHint* hints = nullptr;
        if (top->kind == ScreenKind::Home) {
            hints = home_.footerHints(hintCount);
        } else if (top->kind == ScreenKind::Category) {
            hints = categoryView_.footerHints(hintCount);
        } else if (top->kind == ScreenKind::Module && ModuleRegistry::active()) {
            if (textEditor_.active()) {
                hints = textEditor_.footerHints(hintCount);
            } else if (const ui::Screen* scr = ModuleRegistry::active()->asScreen()) {
                hints = scr->footerHints(hintCount);
            } else {
                hints = ModuleRegistry::active()->footerHints(hintCount);
            }
        }

        canvas_.render(ui::Layout::kFooter, t.bg, [&](ui::BandPainter& p) {
            ui::drawFooterHints(p, t, hints, hintCount,
                                toastVisible ? toastText_ : nullptr, toastTone_,
                                toastPulse_.frame, pressedKey_);
        });
    }

    dirty_ = Dirty::None;
}

void AppKernel::tick() {
    static int64_t s_prevTickUs = 0;
    const int64_t tickStartUs = esp_timer_get_time();

    usbProvisioner_.poll(services_, &AppKernel::toastToneCallback, &AppKernel::openModuleCallback);
    processPendingModule();
    hal_.keyboard.poll(millis());

    KeyEvent ev{};
    uint8_t processed = 0;
    while (processed < 12 && hal_.keyboard.nextEvent(ev)) {
        if (ev.type == KeyEventType::Press) {
            const KeyEvent key = translateLegendNav(ev, config_.keyLegendNav);
            const char* cap = key.isBack() ? "Esc" : key.isSelect() ? "Ent" :
                              key.isUp() ? "↑" : key.isDown() ? "↓" :
                              key.isLeft() ? "←" : key.isRight() ? "→" :
                              key.code == KeyCode::Tab ? "Tab" : nullptr;
            if (cap || pressedKey_) {
                pressedKey_ = cap;
                keyPulse_.start(millis());
                dirty_ |= Dirty::Footer;
            }
        }
        handleEvent(ev);
        ++processed;
    }

    // Input can start a radio operation or reset idle time. Never subtract
    // those new timestamps from a sample taken before dispatch.
    const uint32_t nowMs = millis();
    services_.net.tick(nowMs);
    if (services_.net.takeStateChanged()) {
        dirty_ |= Dirty::StatusBar;
    }

    if (toastPulse_.advance(nowMs)) dirty_ |= Dirty::Footer;
    if (navPulse_.advance(nowMs)) dirty_ |= Dirty::StatusBar;
    if (keyPulse_.advance(nowMs) && keyPulse_.frame == 4) {
        pressedKey_ = nullptr;
        dirty_ |= Dirty::Footer;
    }

    // Debounced auto-save for settings changes
    if (configDirty_ && static_cast<int32_t>(nowMs - configSaveDueMs_) >= 0) {
        flushPendingConfig(true);
    }

    // Live USB / BLE hot-plug tracking (works on Home, Category, and after unplug/replug)
    if ((nowMs - lastUsbPollMs_) >= 150u) {
        lastUsbPollMs_ = nowMs;
        const bool usbNow = hal_.hid.isUsbMounted();
        const bool btNow = hal_.hid.isBleConnected();
        if (usbNow != prevUsbMounted_) {
            prevUsbMounted_ = usbNow;
            dirty_ |= Dirty::StatusBar | Dirty::Footer;
            const auto* curTop = nav_.top();
            if (curTop && curTop->kind == ScreenKind::Home) dirty_ |= Dirty::Content;
            if (usbNow && curTop && curTop->kind != ScreenKind::Module) {
                showToastInternal("USB ready · R = Remote", ToastTone::Ok);
            }
        }
        if (btNow != prevBtConnected_) {
            prevBtConnected_ = btNow;
            dirty_ |= Dirty::StatusBar | Dirty::Footer;
            if (const auto* curTop = nav_.top(); curTop && curTop->kind == ScreenKind::Home) {
                dirty_ |= Dirty::Content;
            }
        }
    }

    // Track CAPS indicator transitions on status bar
    const bool capsNow = (hal_.keyboard.modifiers() & KeyMod::Caps) != 0;
    if (capsNow != prevCaps_) {
        prevCaps_ = capsNow;
        dirty_ |= Dirty::StatusBar;
    }

    // Non-blocking battery sampling
    if (hal_.power.update(nowMs)) {
        dirty_ |= Dirty::StatusBar;
    }

    // Periodic heap HUD refresh
    if (config_.showHeapHud && (nowMs - lastHudTickMs_) >= 1000u) {
        lastHudTickMs_ = nowMs;
        dirty_ |= Dirty::StatusBar;
    }

    // Clear expired footer-morph toast overlay
    if (toastText_[0] != '\0' && static_cast<int32_t>(nowMs - toastUntilMs_) >= 0) {
        toastText_[0] = '\0';
        dirty_ |= Dirty::Footer;
    }

    // Auto-expire host confirm timer
    if (confirmId_ != 0xFFFF && static_cast<int32_t>(nowMs - confirmUntilMs_) >= 0) {
        confirmId_ = 0xFFFF;
        dirty_ |= Dirty::Content | Dirty::Footer;
    }

    // Active module background tick + smooth 1px scan rail animation (~18 FPS on 1 strip)
    if (const auto* top = nav_.top(); top && top->kind == ScreenKind::Module) {
        if (IModule* mod = ModuleRegistry::active()) {
            int8_t rail = -1;
            if (ui::Screen* scr = mod->asScreen()) {
                scr->onTick(*this, nowMs);
                rail = scr->scanRailPhase(nowMs);
            } else {
                mod->onTick(ctx_, nowMs);
                rail = mod->scanRailPhase(nowMs);
            }
            if (rail >= 0) {
                if ((nowMs - lastRailTickMs_) >= 55u) {
                    lastRailTickMs_ = nowMs;
                    dirty_ |= Dirty::StatusBar;
                }
            } else if (prevRailPhase_ >= 0) {
                dirty_ |= Dirty::StatusBar;
            }
            prevRailPhase_ = rail;
        }
    } else if (prevRailPhase_ >= 0) {
        prevRailPhase_ = -1;
        dirty_ |= Dirty::StatusBar;
    }

    processPendingModule();
    updateIdleDimmer(nowMs);
    // Sample after input dispatch so a newly started reveal cannot predate its timestamp.
    renderDirty(millis());

    const int64_t tickEndUs = esp_timer_get_time();
    const uint32_t busyUs = tickEndUs > tickStartUs ? static_cast<uint32_t>(tickEndUs - tickStartUs) : 0;
    const uint32_t periodUs = (s_prevTickUs > 0 && tickStartUs > s_prevTickUs)
        ? static_cast<uint32_t>(tickStartUs - s_prevTickUs)
        : busyUs;
    s_prevTickUs = tickStartUs;
    recordLoopTick(busyUs, periodUs);

    delay(deepSleeping_ ? 100 : 5);
}

} // namespace krax
