#include "AppKernel.hpp"
#include "BoardConfig.hpp"
#include "core/Logger.hpp"
#include "core/MemoryStats.hpp"
#include "modules/ModuleRegistry.hpp"
#include "ui/Layout.hpp"
#include "ui/Theme.hpp"
#include "ui/Widgets.hpp"
#include <Arduino.h>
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
    : ctx_{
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
      } {}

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
    toastUntilMs_ = millis() + 1400u;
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
    dirty_ = Dirty::All;

    // Booting directly from a PC USB data host (not a dumb charger/power bank) opens Remote immediately.
    if (prevUsbMounted_) {
        const size_t remoteIdx = ModuleRegistry::findById("remote.hid");
        if (remoteIdx < ModuleRegistry::totalCount()) {
            bootAutoOpened_ = true;
            hal_.hid.setActiveTransport(HidTransport::Usb);
            launchModule(remoteIdx);
        }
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
    dirty_ = Dirty::All;
    KRAX_LOGI("MOD", "Enter '%s' (heap=%luB)", entry->desc.id,
               static_cast<unsigned long>(moduleEnterHeap_));
    mod->onEnter(ctx_);
}

void AppKernel::exitActiveModule() {
    flushPendingConfig(false);

    IModule* mod = ModuleRegistry::active();
    const auto* entry = ModuleRegistry::entryAt(activeModuleIdx_);
    if (mod) {
        mod->onExit(ctx_);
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
                mod->onEnter(ctx_);
            }
        }
    }
    dirty_ = Dirty::All;
}

void AppKernel::handleEvent(const KeyEvent& rawEv) {
    lastActivityMs_ = millis();
    userInteracted_ = true;

    // Wake immediately on any key without locking out or swallowing input
    if (hal_.display.isDimmed()) {
        hal_.display.setDimmed(false);
    }

    const auto* top = nav_.top();
    if (!top) return;

    if (top->kind == ScreenKind::Home) {
        const KeyEvent ev = translateLegendNav(rawEv, config_.keyLegendNav);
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
        const KeyEvent ev = mod->wantsRawKeys()
            ? rawEv
            : translateLegendNav(rawEv, config_.keyLegendNav);
        if (mod->onInput(ctx_, ev) == ModuleResult::Exit) {
            pendingModuleId_[0] = '\0';
            popNavigation();
        } else if (pendingModuleId_[0] != '\0') {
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
    }
}

void AppKernel::updateIdleDimmer(uint32_t nowMs) {
    if (config_.dimTimeoutSec == 0) {
        if (hal_.display.isDimmed()) hal_.display.setDimmed(false);
        return;
    }
    const uint32_t timeoutMs = static_cast<uint32_t>(config_.dimTimeoutSec) * 1000u;
    if (!hal_.display.isDimmed() && (nowMs - lastActivityMs_) >= timeoutMs) {
        hal_.display.setDimmed(true);
    }
}

void AppKernel::renderDirty(uint32_t nowMs) {
    const auto* top = nav_.top();
    if (!top) return;
    const bool homeDue = top->kind == ScreenKind::Home && home_.due(nowMs);
    if (dirty_ == Dirty::None && !homeDue) return;
    const auto& t = ui::themeByIndex(config_.themeIndex);

    const bool toastVisible = toastText_[0] != '\0' && static_cast<int32_t>(toastUntilMs_ - nowMs) > 0;

    if (dirty_ & Dirty::StatusBar) {
        ui::StatusBarModel sb{};
        sb.isHome = (top->kind == ScreenKind::Home);
        sb.title = sb.isHome ? "Krax" : FirmwareInfo::kName;
        char ctxBuf[16]{};
        uint16_t ctxCol = t.accentBright;

        if (top->kind == ScreenKind::Category) {
            sb.title = categoryTitle(static_cast<Category>(top->index));
            if (hal_.hid.isBleConnected()) {
                sb.contextLabel = "BT";
                sb.contextColor = t.ok;
            } else if (hal_.hid.isUsbMounted()) {
                sb.contextLabel = "USB";
                sb.contextColor = t.ok;
            }
        } else if (top->kind == ScreenKind::Home) {
            if (hal_.hid.isBleConnected()) {
                sb.contextLabel = "BT";
                sb.contextColor = t.ok;
            } else if (hal_.hid.isUsbMounted()) {
                sb.contextLabel = "USB";
                sb.contextColor = t.ok;
            }
        } else if (top->kind == ScreenKind::Module && ModuleRegistry::active()) {
            auto* mod = ModuleRegistry::active();
            if (const char* mt = mod->screenTitle()) sb.title = mt;
            if (mod->statusContext(ctx_, ctxBuf, sizeof(ctxBuf), ctxCol)) {
                sb.contextLabel = ctxBuf;
                sb.contextColor = ctxCol;
            }
            sb.scanRailPhase = mod->scanRailPhase(nowMs);
        }

        sb.batteryPct = hal_.power.getBatteryPercent();
        sb.powerState = hal_.power.state();
        sb.showHeapHud = config_.showHeapHud;
        sb.freeHeapBytes = currentFreeHeap();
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
        home_.paint(canvas_, t, nowMs, styleChanged || (dirty_ & Dirty::Content) != 0);
    } else if (dirty_ & Dirty::Content) {
        canvas_.render(ui::Layout::kContent, t.bg, [&](ui::BandPainter& p) {
            if (top->kind == ScreenKind::Category) {
                categoryView_.render(p, t);
            } else if (top->kind == ScreenKind::Module && ModuleRegistry::active()) {
                ModuleRegistry::active()->onRender(ctx_, p);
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
            hints = ModuleRegistry::active()->footerHints(hintCount);
        }

        static ui::KeyHint mergedHints[4]{};
        if ((top->kind == ScreenKind::Home || top->kind == ScreenKind::Category) &&
            (hal_.hid.isUsbMounted() || hal_.hid.isBleConnected())) {
            const size_t keep = hintCount > 2 ? 2 : hintCount;
            for (size_t i = 0; i < keep; ++i) mergedHints[i] = hints[i];
            mergedHints[keep] = {"R", hal_.hid.isBleConnected() ? "BT" : "USB"};
            hints = mergedHints;
            hintCount = keep + 1;
        }

        canvas_.render(ui::Layout::kFooter, t.bg, [&](ui::BandPainter& p) {
            ui::drawFooterHints(p, t, hints, hintCount,
                                toastVisible ? toastText_ : nullptr, toastTone_);
        });
    }

    dirty_ = Dirty::None;
}

void AppKernel::tick() {
    hal_.keyboard.poll(millis());

    KeyEvent ev{};
    uint8_t processed = 0;
    while (processed < 12 && hal_.keyboard.nextEvent(ev)) {
        handleEvent(ev);
        ++processed;
    }

    // Input can start a radio operation or reset idle time. Never subtract
    // those new timestamps from a sample taken before dispatch.
    const uint32_t nowMs = millis();

    // Debounced auto-save for settings changes
    if (configDirty_ && static_cast<int32_t>(nowMs - configSaveDueMs_) >= 0) {
        flushPendingConfig(true);
    }

    // Live USB / BLE hot-plug tracking (works on Home, Category, and after unplug/replug)
    if ((nowMs - lastUsbPollMs_) >= 150u) {
        lastUsbPollMs_ = nowMs;
        const bool usbNow = hal_.hid.isUsbMounted();
        const bool btNow = hal_.hid.isBleConnected();
        if (!bootAutoOpened_ && !userInteracted_ && nav_.depth() == 1 &&
            (nowMs - bootMs_) <= 3500u && usbNow) {
            const size_t remoteIdx = ModuleRegistry::findById("remote.hid");
            if (remoteIdx < ModuleRegistry::totalCount()) {
                bootAutoOpened_ = true;
                prevUsbMounted_ = usbNow;
                hal_.hid.setActiveTransport(HidTransport::Usb);
                launchModule(remoteIdx);
                return;
            }
        }
        if (usbNow != prevUsbMounted_) {
            prevUsbMounted_ = usbNow;
            dirty_ |= Dirty::StatusBar | Dirty::Footer;
            const auto* curTop = nav_.top();
            if (usbNow && curTop && curTop->kind != ScreenKind::Module) {
                showToastInternal("USB ready · R = Open", ToastTone::Ok);
            }
        }
        if (btNow != prevBtConnected_) {
            prevBtConnected_ = btNow;
            dirty_ |= Dirty::StatusBar | Dirty::Footer;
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

    // Active module background tick + smooth 1px scan rail animation (~18 FPS on 1 strip)
    if (const auto* top = nav_.top(); top && top->kind == ScreenKind::Module) {
        if (IModule* mod = ModuleRegistry::active()) {
            mod->onTick(ctx_, nowMs);
            const int8_t rail = mod->scanRailPhase(nowMs);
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

    updateIdleDimmer(nowMs);
    // Sample after input dispatch so a newly started reveal cannot predate its timestamp.
    renderDirty(millis());

    delay(5);
}

} // namespace krax
