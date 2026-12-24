#include "RemoteModule.hpp"
#include "ui/Layout.hpp"
#include <cstdio>
#include <cstring>

namespace krax {

namespace {

using remote::Page;

int8_t pingPongPhase(uint32_t elapsedMs) {
    const uint32_t p = (elapsedMs / 10u) % 200u;
    return static_cast<int8_t>(p <= 100u ? p : 200u - p);
}

} // namespace

void RemoteModule::onEnter(AppContext& ctx) {
    modeIdx_ = 0;
    actionGrid_.configure(4, 8, 0);
    linkingBt_ = false;
    btSettingsOpened_ = false;
    closeBtWinDueMs_ = 0;
    stopMacro();
    consoleLen_ = 0;
    consoleBuf_[0] = '\0';
    lastSent_[0] = '\0';
    urlLen_ = 0;
    urlBuf_[0] = '\0';
    urlCmdBuf_[0] = '\0';
    battery_ = ctx.hal.power.getBatteryPercent();
    prevUsbMounted_ = ctx.hal.hid.isUsbMounted();

    // Jump straight into Controls if caller already selected an active USB/BLE link.
    auto& hid = ctx.hal.hid;
    if ((hid.activeTransport() == HidTransport::Usb && hid.isUsbMounted()) ||
        (hid.activeTransport() == HidTransport::Ble && hid.isBleConnected())) {
        showPage(ctx, Page::Hub);
        return;
    }
    phase_ = Phase::ModeSelect;
    ctx.requestDirty(Dirty::All);
}

void RemoteModule::onExit(AppContext& ctx) {
    stopMacro();
    ctx.hal.hid.releaseAll();
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);
}

bool RemoteModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    const auto& t = ctx.getTheme(ctx.config);
    const auto& hid = ctx.hal.hid;
    if (phase_ == Phase::Hack) {
        outColor = show_.browser ? t.warn : t.ok;
        snprintf(out, maxLen, "%s", show_.browser ? "PC DEMO" : "LOCAL");
        return true;
    }
    if (phase_ == Phase::ModeSelect) {
        outColor = hid.isUsbMounted() ? t.ok : t.textDim;
        snprintf(out, maxLen, "%s", hid.isUsbMounted() ? "USB READY" : "OFF");
        return true;
    }
    if (phase_ == Phase::WaitUsb) {
        outColor = t.warn;
        snprintf(out, maxLen, "WAIT");
        return true;
    }
    if (phase_ == Phase::WaitBle) {
        outColor = t.accentBright;
        snprintf(out, maxLen, "ADV");
        return true;
    }
    if (hid.activeTransport() == HidTransport::Ble && hid.isBleConnected()) {
        outColor = t.ok;
        snprintf(out, maxLen, "BT");
        return true;
    }
    if (hid.activeTransport() == HidTransport::Usb && hid.isUsbMounted()) {
        outColor = linkingBt_ ? t.warn : t.ok;
        snprintf(out, maxLen, linkingBt_ ? "USB+ADV" : "USB");
        return true;
    }
    outColor = t.danger;
    snprintf(out, maxLen, "NO LINK");
    return true;
}

int8_t RemoteModule::scanRailPhase(uint32_t nowMs) const {
    if (phase_ == Phase::WaitUsb || phase_ == Phase::WaitBle || macro_ != MacroKind::None) {
        return pingPongPhase(nowMs);
    }
    return -1;
}

void RemoteModule::stopMacro() {
    macro_ = MacroKind::None;
    macroStep_ = 0;
    macroCmd_ = nullptr;
    macroToast_ = nullptr;
    macroPos_ = 0;
    macroF11_ = false;
}

void RemoteModule::disconnectAll(AppContext& ctx) {
    stopMacro();
    ctx.hal.hid.releaseAll();
    ctx.hal.hid.stopBle();
    ctx.hal.hid.setActiveTransport(HidTransport::None);
    linkingBt_ = btSettingsOpened_ = presenting_ = drag_ = consumerDown_ = false;
    closeBtWinDueMs_ = 0;
    buttons_ = 0;
    motion_ = {};
    phase_ = Phase::ModeSelect;
    ctx.showToastTone("Disconnected", ToastTone::Info);
    ctx.requestDirty(Dirty::All);
}

void RemoteModule::enterMode(AppContext& ctx, uint8_t mode) {
    modeIdx_ = mode & 1u;
    auto& hid = ctx.hal.hid;
    if (modeIdx_ && !hid.startBle(ctx.hal.power.getBatteryPercent())) {
        ctx.showToastTone("BLE init failed", ToastTone::Err);
        return;
    }
    hid.setActiveTransport(modeIdx_ ? HidTransport::Ble : HidTransport::Usb);
    phase_ = modeIdx_ ? Phase::WaitBle : Phase::WaitUsb;
    ctx.requestDirty(Dirty::All);
}

void RemoteModule::startCommand(AppContext& ctx, const char* cmd, bool fullscreen,
                                const char* toast, ToastTone tone) {
    if (!cmd || !ctx.hal.hid.isConnected()) {
        ctx.showToastTone("Not connected", ToastTone::Warn);
        return;
    }
    macro_ = MacroKind::RunCmd;
    macroStep_ = 0;
    macroCmd_ = cmd;
    macroPos_ = 0;
    macroF11_ = fullscreen;
    macroToast_ = toast;
    macroTone_ = tone;
    macroNextMs_ = millis();
    ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
}

void RemoteModule::sendLine(AppContext& ctx, const char* line) {
    if (!line || !ctx.hal.hid.isConnected()) return;
    for (size_t i = 0; line[i] != '\0'; ++i) {
        if (!ctx.hal.hid.sendChar(line[i])) {
            ctx.hal.hid.releaseAll();
            ctx.showToastTone("HID send failed", ToastTone::Warn);
            return;
        }
    }
    ctx.hal.hid.sendKey(HidMod::None, HidUsage::Enter, 16);
}

void RemoteModule::tickMacro(AppContext& ctx, uint32_t nowMs) {
    if (macro_ == MacroKind::None || static_cast<int32_t>(nowMs - macroNextMs_) < 0) {
        return;
    }

    auto& hid = ctx.hal.hid;
    if (!hid.isConnected()) {
        stopMacro();
        ctx.showToastTone("Link lost", ToastTone::Err);
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
        return;
    }

    if (macro_ != MacroKind::RunCmd || !macroCmd_) {
        stopMacro();
        return;
    }

    if (macroStep_ == 0) {
        if (!hid.sendKey(HidMod::LGui, HidUsage::R, 30)) {
            hid.releaseAll();
            stopMacro();
            ctx.showToastTone("HID send failed", ToastTone::Warn);
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            return;
        }
        macroStep_ = 1;
        macroNextMs_ = nowMs + 450u;
        return;
    }

    if (macroStep_ == 1) {
        // Smaller chunk keeps UI responsive and lets Esc cancel long Win+R commands promptly.
        constexpr uint8_t kChunk = 3;
        for (uint8_t i = 0; i < kChunk && macroCmd_[macroPos_] != '\0'; ++i, ++macroPos_) {
            if (!hid.sendChar(macroCmd_[macroPos_])) {
                hid.releaseAll();
                stopMacro();
                ctx.showToastTone("HID send failed", ToastTone::Warn);
                ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
                return;
            }
        }
        if (macroCmd_[macroPos_] != '\0') {
            macroNextMs_ = nowMs + 10u;
            return;
        }
        if (!hid.sendKey(HidMod::None, HidUsage::Enter, 16)) {
            hid.releaseAll();
            stopMacro();
            ctx.showToastTone("HID send failed", ToastTone::Warn);
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            return;
        }
        if (macroF11_) {
            macroStep_ = 2;
            macroNextMs_ = nowMs + 1500u;
            return;
        }
        const char* toast = macroToast_;
        const ToastTone tone = macroTone_;
        stopMacro();
        if (toast) ctx.showToastTone(toast, tone);
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
        return;
    }

    if (macroStep_ == 2) {
        constexpr uint8_t kF11Usage = 0x44;
        hid.sendKey(HidMod::None, kF11Usage, 30);
        const char* toast = macroToast_;
        const ToastTone tone = macroTone_;
        stopMacro();
        if (toast) ctx.showToastTone(toast, tone);
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
    }
}

void RemoteModule::executeAction(AppContext& ctx, uint8_t idx) {
    auto& hid = ctx.hal.hid;
    switch (idx) {
        case 0: // Lang switch
            if (hid.sendKey(HidMod::LAlt | HidMod::LShift, 0, 50)) {
                ctx.showToastTone("Alt+Shift sent", ToastTone::Info);
            } else {
                ctx.showToastTone("Not connected", ToastTone::Warn);
            }
            break;
        case 1: // Terminal
            startCommand(ctx, "cmd", false, "Terminal opened", ToastTone::Ok);
            break;
        case 2: // Hack tab
            showPage(ctx, Page::Hack);
            break;
        case 3: // Console
            consoleLen_ = 0;
            consoleBuf_[0] = '\0';
            phase_ = Phase::Console;
            ctx.requestDirty(Dirty::Content | Dirty::Footer);
            break;
        case 4: // Close Win
            if (hid.sendKey(HidMod::LAlt, HidUsage::F4, 40)) {
                ctx.showToastTone("Alt+F4 sent", ToastTone::Ok);
            } else {
                ctx.showToastTone("Not connected", ToastTone::Warn);
            }
            break;
        case 5: // Show Desk
            if (hid.sendKey(HidMod::LGui, HidUsage::D, 40)) {
                ctx.showToastTone("Win+D sent", ToastTone::Ok);
            } else {
                ctx.showToastTone("Not connected", ToastTone::Warn);
            }
            break;
        case 6: // Link BT
            if (hid.activeTransport() != HidTransport::Usb) {
                ctx.showToastTone("Already on BT", ToastTone::Info);
                break;
            }
            if (!hid.startBle(ctx.hal.power.getBatteryPercent())) {
                ctx.showToastTone("BLE init failed", ToastTone::Err);
                break;
            }
            linkingBt_ = true;
            if (hid.activeTransport() == HidTransport::Usb && hid.isUsbMounted()) {
                btSettingsOpened_ = true;
                startCommand(ctx, "ms-settings:bluetooth", false, "Pick Krax-Remote", ToastTone::Info);
            } else {
                ctx.showToastTone("BT advertising", ToastTone::Info);
            }
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            break;
        case 7: // Off
        default:
            disconnectAll(ctx);
            break;
    }
}

void RemoteModule::onTick(AppContext& ctx, uint32_t nowMs) {
    auto& hid = ctx.hal.hid;
    if (prevUsbMounted_ != hid.isUsbMounted()) {
        prevUsbMounted_ = hid.isUsbMounted();
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
    }
    if (hid.isBleActive() && battery_ != ctx.hal.power.getBatteryPercent()) {
        battery_ = ctx.hal.power.getBatteryPercent();
        hid.setBatteryLevel(battery_);
    }

    if (phase_ == Phase::Hack && (hid.activeTransport() == HidTransport::None || hid.isConnected())) {
        if (show_.update(nowMs)) {
            ctx.requestDirty(show_.state == remote::HackShow::State::Done
                             ? Dirty::Content | Dirty::Footer : Dirty::Content);
        }
        return;
    }
    if (linkingBt_ && hid.isBleConnected()) {
        stopMacro();
        // Close only the ms-settings:bluetooth window we opened ourselves on USB.
        if (btSettingsOpened_ && hid.isUsbMounted()) {
            if (closeBtWinDueMs_ == 0) {
                closeBtWinDueMs_ = nowMs + 350u;
                return;
            }
            if (static_cast<int32_t>(nowMs - closeBtWinDueMs_) < 0) return;
            hid.sendKey(HidMod::LAlt, HidUsage::F4, 40);
            btSettingsOpened_ = false;
            closeBtWinDueMs_ = 0;
        }
        hid.releaseAll();
        hid.setActiveTransport(HidTransport::Ble);
        linkingBt_ = false;
        showPage(ctx, Page::Hub);
        return;
    }
    if (phase_ == Phase::WaitUsb || phase_ == Phase::WaitBle) {
        if (!hid.isConnected()) return;
        hid.releaseAll();
        showPage(ctx, Page::Hub);
        return;
    }
    if (phase_ == Phase::ModeSelect) return;
    if (!hid.isConnected()) {
        stopMacro();
        motion_ = {};
        buttons_ = 0;
        drag_ = consumerDown_ = presenting_ = false;
        phase_ = hid.activeTransport() == HidTransport::Ble ? Phase::WaitBle : Phase::WaitUsb;
        ctx.showToastTone("Link lost", ToastTone::Warn);
        ctx.requestDirty(Dirty::All);
        return;
    }

    if (flashSlot_ != 0xff && int32_t(nowMs - flashUntil_) >= 0) {
        flashSlot_ = 0xff;
        ctx.requestDirty(Dirty::Content);
    }

    if ((consumerDown_ || buttons_) && int32_t(nowMs - releaseDue_) >= 0) {
        releasePending(hid);
        if (drag_) {
            drag_ = false;
            ctx.requestDirty(Dirty::Content);
        }
    }
    if (page_ == Page::Mouse && motion_.due(nowMs)) pointerMove(ctx, nowMs);
    if (presenting_ && (nowMs - slideStart_) / 1000 != slideSeconds_) {
        slideSeconds_ = (nowMs - slideStart_) / 1000;
        if (page_ == Page::Slides) ctx.requestDirty(Dirty::Content);
    }
    tickMacro(ctx, nowMs);
}

ModuleResult RemoteModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (phase_ == Phase::Hack) {
        showInput(ctx, ev);
        return ModuleResult::Stay;
    }
    if (ev.type == KeyEventType::Press && remote::lower(ev.ch) == 'h' &&
        (phase_ == Phase::ModeSelect || (phase_ == Phase::Panel && page_ == Page::Hub))) {
        if (phase_ == Phase::ModeSelect) openShow(ctx);
        else showPage(ctx, Page::Hack);
        return ModuleResult::Stay;
    }
    if (ev.type == KeyEventType::Press && remote::lower(ev.ch) == 'p' &&
        phase_ == Phase::Panel && page_ == Page::Hub) {
        showPage(ctx, Page::Pc);
        return ModuleResult::Stay;
    }
    if (macro_ != MacroKind::None && ev.isBack()) {
        stopMacro();
        ctx.hal.hid.releaseAll();
        if (linkingBt_) {
            linkingBt_ = false;
            btSettingsOpened_ = false;
            closeBtWinDueMs_ = 0;
            ctx.hal.hid.stopBle();
        }
        ctx.showToastTone("Canceled", ToastTone::Warn);
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
        return ModuleResult::Stay;
    }

    if (macro_ != MacroKind::None) return ModuleResult::Stay;

    if (phase_ == Phase::UrlInput) {
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Back) {
            const bool isG0 = (ev.rawByte == 0xFE);
            const bool isEsc = (ev.row == 0 && ev.col == 0);
            if (isG0 || isEsc) {
                phase_ = Phase::Panel;
                ctx.requestDirty(Dirty::Content | Dirty::Footer);
                return ModuleResult::Stay;
            }
            if (urlLen_ > 0) {
                urlBuf_[--urlLen_] = '\0';
                ctx.requestDirty(Dirty::Content);
            }
            return ModuleResult::Stay;
        }
        if (!ev.isPressOrRepeat()) return ModuleResult::Stay;
        if (ev.code == KeyCode::Enter) {
            if (urlLen_ > 0) {
                const bool hasScheme = (strncmp(urlBuf_, "http://", 7) == 0 ||
                                        strncmp(urlBuf_, "https://", 8) == 0);
                snprintf(urlCmdBuf_, sizeof(urlCmdBuf_), "%s%s", hasScheme ? "" : "https://", urlBuf_);
                snprintf(lastUrl_, sizeof(lastUrl_), "%.31s", urlBuf_);
                urlLen_ = 0;
                urlBuf_[0] = '\0';
                phase_ = Phase::Panel;
                startCommand(ctx, urlCmdBuf_, false, "Opening site", ToastTone::Ok);
                ctx.requestDirty(Dirty::Content | Dirty::Footer);
            }
            return ModuleResult::Stay;
        }
        if ((ev.code == KeyCode::Char || ev.code == KeyCode::Space) &&
            urlLen_ + 1 < sizeof(urlBuf_)) {
            const char c = (ev.code == KeyCode::Space) ? ' ' : ev.ch;
            if (c > 32 && c <= 126) {
                urlBuf_[urlLen_++] = c;
                urlBuf_[urlLen_] = '\0';
                ctx.requestDirty(Dirty::Content);
            }
        }
        return ModuleResult::Stay;
    }

    if (phase_ == Phase::Console) {
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Back) {
            const bool isG0 = (ev.rawByte == 0xFE);
            const bool isEsc = (ev.row == 0 && ev.col == 0);
            if (isG0 || isEsc) {
                phase_ = Phase::Panel;
                ctx.requestDirty(Dirty::Content | Dirty::Footer);
                return ModuleResult::Stay;
            }
            if (consoleLen_ > 0) {
                consoleBuf_[--consoleLen_] = '\0';
                ctx.requestDirty(Dirty::Content);
            }
            return ModuleResult::Stay;
        }
        if (!ev.isPressOrRepeat()) return ModuleResult::Stay;
        if (ev.code == KeyCode::Enter) {
            if (consoleLen_ > 0) {
                sendLine(ctx, consoleBuf_);
                snprintf(lastSent_, sizeof(lastSent_), "%.31s", consoleBuf_);
                consoleLen_ = 0;
                consoleBuf_[0] = '\0';
                ctx.showToastTone("Sent", ToastTone::Ok);
                ctx.requestDirty(Dirty::Content);
            }
            return ModuleResult::Stay;
        }
        if ((ev.code == KeyCode::Char || ev.code == KeyCode::Space) &&
            consoleLen_ + 1 < sizeof(consoleBuf_)) {
            const char c = (ev.code == KeyCode::Space) ? ' ' : ev.ch;
            if (c >= 32 && c <= 126) {
                consoleBuf_[consoleLen_++] = c;
                consoleBuf_[consoleLen_] = '\0';
                ctx.requestDirty(Dirty::Content);
            }
        }
        return ModuleResult::Stay;
    }

    if (ev.isBack()) {
        if (phase_ == Phase::Panel && page_ != Page::Hub) {
            showPage(ctx, page_ == Page::Companion ? Page::Pc
                        : page_ == Page::Prank ? Page::Hack : Page::Hub);
            return ModuleResult::Stay;
        }
        if (phase_ != Phase::ModeSelect) {
            disconnectAll(ctx);
            return ModuleResult::Stay;
        }
        return ModuleResult::Exit;
    }

    if (ev.type != KeyEventType::Repeat) repeatSlot_ = 0xff;
    if (phase_ == Phase::Panel && page_ == Page::Mouse) {
        pointerInput(ctx, ev);
        return ModuleResult::Stay;
    }
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (phase_ == Phase::ModeSelect) {
        if (ev.type != KeyEventType::Press) return ModuleResult::Stay;
        if (ev.code == KeyCode::Char && (ev.ch == '1' || ev.ch == '2')) {
            enterMode(ctx, static_cast<uint8_t>(ev.ch - '1'));
            return ModuleResult::Stay;
        }
        if (ev.code == KeyCode::Left || ev.code == KeyCode::Right || ev.code == KeyCode::Tab) {
            modeIdx_ ^= 1u;
            ctx.requestDirty(Dirty::Content);
        } else if (ev.code == KeyCode::Enter || ev.code == KeyCode::Space) {
            enterMode(ctx, modeIdx_);
        }
        return ModuleResult::Stay;
    }

    if (phase_ != Phase::Panel) return ModuleResult::Stay;
    const bool press = ev.type == KeyEventType::Press;
    const char key = remote::lower(ev.ch);
    const auto selected = actionGrid_.selected;
    if (ev.code == KeyCode::Char && key >= '1' && key <= '8') {
        const uint8_t slot = key - '1';
        const auto id = remote::actionId(page_, slot, ctx.config);
        if (press && id >= 5 && id <= 8) repeatSlot_ = slot;
        if (press || (slot == selected && slot == repeatSlot_)) activate(ctx, slot);
    } else if (ev.isSelect() && press) {
        activate(ctx, selected);
    } else if (press && page_ == Page::Pc && key == 'd') {
        showPage(ctx, Page::Companion);
    } else if (press && (page_ == Page::Pc || page_ == Page::Hack || page_ == Page::Prank) && key == 'x') {
        openShow(ctx);
    } else if (press && key == 'u' &&
               (page_ == Page::Hub || page_ == Page::Web || page_ == Page::Hack || page_ == Page::Prank)) {
        urlLen_ = 0;
        urlBuf_[0] = '\0';
        phase_ = Phase::UrlInput;
        ctx.requestDirty(Dirty::Content | Dirty::Footer);
    } else if (press && (page_ == Page::Hack || page_ == Page::Prank) && (key == 'n' || ev.code == KeyCode::Tab)) {
        showPage(ctx, page_ == Page::Hack ? Page::Prank : Page::Hack);
    } else if (press && key == 'o' && page_ != Page::Classic && page_ != Page::Companion &&
               page_ != Page::Hack && page_ != Page::Prank) {
        ctx.config.remoteProfile = (ctx.config.remoteProfile + 1) % 3;
        ctx.markConfigDirty();
        ctx.requestDirty(Dirty::Content);
    } else if (press && key == 'f' && page_ != Page::Pc && page_ != Page::Companion &&
               page_ != Page::Hack && page_ != Page::Prank) {
        const auto id = remote::actionId(page_, selected, ctx.config);
        const auto result = remote::togglePin(ctx.config, id);
        if (result == remote::Pin::Full) ctx.showToastTone("Favorites full", ToastTone::Warn);
        else if (result == remote::Pin::Invalid) ctx.showToast("Select a shortcut to pin");
        else {
            ctx.markConfigDirty();
            ctx.showToast(result == remote::Pin::Added ? "Pinned" : "Unpinned");
            ctx.requestDirty(Dirty::Content);
        }
    } else if (ev.code == KeyCode::Tab && press) {
        if (page_ == Page::Hub) showPage(ctx, Page::Favorites);
        else showPage(ctx, Page::Hub);
    } else if (actionGrid_.move(ev.isRight() - ev.isLeft(), ev.isDown() - ev.isUp())) {
        ctx.requestDirty(Dirty::Content);
    }
    return ModuleResult::Stay;
}

void RemoteModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);

    if (phase_ == Phase::Hack) {
        drawShow(ctx, p);
        return;
    }
    if (phase_ == Phase::ModeSelect) {
        // Two clean side-by-side borderless mode tiles (instant 1 / 2 launch)
        struct ModeOpt { const char* key; const char* title; const char* sub; Category icon; };
        const ModeOpt kModes[2] = {
            {"1", "USB",       "Wire · pair BT", Category::Remote},
            {"2", "Bluetooth", "Krax-Remote",   Category::Ble},
        };
        const int16_t tw = 109;
        const int16_t th = 78;
        const int16_t gy = ui::Layout::kContentY + 14;
        for (uint8_t i = 0; i < 2; ++i) {
            const ui::Rect r{static_cast<int16_t>(8 + i * (tw + 6)), gy, tw, th};
            const bool sel = (i == modeIdx_);
            const bool inv = sel && t.invertSelected;
            p.fillRoundRect(r, 8, inv ? t.accent : (sel ? t.surfaceHi : t.surface));
            p.drawTextMidRight(kModes[i].key, static_cast<int16_t>(r.right() - 8), static_cast<int16_t>(r.y + 11),
                               inv ? t.onAccent : (sel ? t.accentBright : t.textDim), ui::FontRole::Micro);
            ui::drawCategoryIcon(p, kModes[i].icon, r.midX(), static_cast<int16_t>(r.y + 27),
                                 inv ? t.onAccent : (sel ? t.accentBright : t.textSecondary), 1);
            p.drawTextMidCentered(kModes[i].title, r.midX(), static_cast<int16_t>(r.y + 47),
                                  inv ? t.onAccent : (sel ? t.textPrimary : t.textSecondary), ui::FontRole::Title);
            p.drawTextMidCentered(kModes[i].sub, r.midX(), static_cast<int16_t>(r.y + 62),
                                  inv ? t.onAccent : t.textSecondary, ui::FontRole::Micro);
        }
        return;
    }

    if (phase_ == Phase::WaitUsb || phase_ == Phase::WaitBle) {
        ui::drawEmptyState(
            p, t,
            phase_ == Phase::WaitUsb ? "Plug USB-C cable" : "Waiting for PC...",
            phase_ == Phase::WaitUsb ? "Host HID autodetect" : "Pair: Krax-Remote",
            true,
            phase_ == Phase::WaitUsb ? Category::Remote : Category::Ble);
        return;
    }

    if (phase_ == Phase::UrlInput) {
        const ui::Rect card{8, ui::Layout::kContentY + 10, ui::Layout::kW - 16, 86};
        ui::drawCard(p, t, card, false, 8);

        p.drawTextMidLeft("Open URL", static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 13),
                          t.textSecondary, ui::FontRole::Micro);
        p.drawTextMidRight("Win · EN layout", card.right() - 11, card.y + 13,
                           t.warn, ui::FontRole::Micro);
        const ui::Rect input{static_cast<int16_t>(card.x + 10), static_cast<int16_t>(card.y + 26),
                             static_cast<int16_t>(card.w - 20), 26};
        p.fillRoundRect(input, 5, t.bg);

        const int16_t maxTextW = static_cast<int16_t>(input.w - 14);
        char shown[72];
        snprintf(shown, sizeof(shown), "%s_", urlLen_ ? urlBuf_ : "example.com");
        const char* ptr = shown;
        while (*ptr && p.textWidth(ptr, ui::FontRole::Mono) > maxTextW) ++ptr;
        p.drawTextMidLeft(ptr, static_cast<int16_t>(input.x + 7), input.midY(),
                          urlLen_ ? t.textPrimary : t.textDim, ui::FontRole::Mono);

        p.drawTextMidLeft("Last", static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 68),
                          t.textDim, ui::FontRole::Micro);
        p.drawTextEllipsized(lastUrl_[0] ? lastUrl_ : "none",
                             static_cast<int16_t>(card.x + 42), static_cast<int16_t>(card.y + 68),
                             static_cast<int16_t>(card.w - 53), t.textSecondary, ui::FontRole::Mono);
        return;
    }

    if (phase_ == Phase::Console) {
        const ui::Rect card{8, ui::Layout::kContentY + 10, ui::Layout::kW - 16, 86};
        ui::drawCard(p, t, card, false, 8);

        p.drawTextMidLeft("Console", static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 13),
                          t.textSecondary, ui::FontRole::Micro);
        p.drawTextMidRight("Check US layout on PC", card.right() - 11, card.y + 13,
                           t.warn, ui::FontRole::Micro);
        const ui::Rect input{static_cast<int16_t>(card.x + 10), static_cast<int16_t>(card.y + 26),
                             static_cast<int16_t>(card.w - 20), 26};
        p.fillRoundRect(input, 5, t.bg);

        // Pixel-accurate tail clipping so text always fits inside input box
        const int16_t maxTextW = static_cast<int16_t>(input.w - 14);
        char shown[56];
        snprintf(shown, sizeof(shown), "> %s_", consoleBuf_);
        const char* ptr = shown;
        while (*ptr && p.textWidth(ptr, ui::FontRole::Mono) > maxTextW) {
            ++ptr;
        }
        p.drawTextMidLeft(ptr, static_cast<int16_t>(input.x + 7), input.midY(), t.textPrimary, ui::FontRole::Mono);

        p.drawTextMidLeft("Last", static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 68),
                          t.textDim, ui::FontRole::Micro);
        p.drawTextEllipsized(lastSent_[0] ? lastSent_ : "none",
                             static_cast<int16_t>(card.x + 42), static_cast<int16_t>(card.y + 68),
                             static_cast<int16_t>(card.w - 53), t.textSecondary, ui::FontRole::Mono);
        return;
    }

    renderPanel(ctx, p);
}

const ui::KeyHint* RemoteModule::footerHints(size_t& outCount) const {
    if (phase_ == Phase::Hack) {
        using State = remote::HackShow::State;
        static constexpr ui::KeyHint menu[] = {{"1-4","Play"},{"Tab","Output"},{"Esc","Back"}};
        static constexpr ui::KeyHint local[] = {{"1-4","Play"},{"Ent","Start"},{"Esc","Back"}};
        static constexpr ui::KeyHint playing[] = {{"Ent","Pause"},{"1-4","Play"},{"Esc","Stop"}};
        static constexpr ui::KeyHint paused[] = {{"Ent","Resume"},{"Esc","Stop"}};
        static constexpr ui::KeyHint done[] = {{"Ent","Replay"},{"Esc","Menu"}};
        outCount = 3;
        if (show_.state == State::Menu) return localShow_ ? local : menu;
        if (show_.state == State::Playing) return playing;
        outCount = 2;
        return show_.state == State::Paused ? paused : done;
    }
    if (phase_ == Phase::UrlInput) {
        static constexpr ui::KeyHint kUrl[] = {{"Ent", "Open"}, {"Fn+`", "Back"}};
        outCount = 2;
        return kUrl;
    }
    if (phase_ == Phase::Console) {
        static constexpr ui::KeyHint kCon[] = {{"Ent", "Send"}, {"Fn+`", "Panel"}};
        outCount = 2;
        return kCon;
    }
    if (phase_ == Phase::WaitUsb || phase_ == Phase::WaitBle) {
        static constexpr ui::KeyHint kWait[] = {{"Esc", "Cancel"}};
        outCount = 1;
        return kWait;
    }
    if (phase_ == Phase::ModeSelect) {
        static constexpr ui::KeyHint kMode[] = {{"1-2", "Start"}, {"H", "Hack"}, {"Esc", "Back"}};
        outCount = 3;
        return kMode;
    }
    static constexpr ui::KeyHint hub[] = {{"1-8","Open"}, {"U","URL"}, {"P","PC"}, {"Esc","Off"}};
    static constexpr ui::KeyHint web[] = {{"1-8","Send"}, {"U","URL"}, {"F","Pin"}, {"Esc","Back"}};
    static constexpr ui::KeyHint deck[] = {{"1-8","Send"}, {"F","Pin"}, {"Esc","Back"}};
    static constexpr ui::KeyHint classic[] = {{"1-8","Run"}, {"Esc","Back"}};
    static constexpr ui::KeyHint hack[] = {{"1-8","Run"}, {"Tab","More"}, {"X","FX"}, {"Esc","Back"}};
    static constexpr ui::KeyHint prank[] = {{"1-8","Run"}, {"Tab","Hack"}, {"X","FX"}, {"Esc","Back"}};
    static constexpr ui::KeyHint mouse[] = {{"Tab","Speed"}, {"G","Drag"}, {"Esc","Back"}};
    outCount = 3;
    if (page_ == Page::Mouse) return mouse;
    if (page_ == Page::Hack) { outCount = 4; return hack; }
    if (page_ == Page::Prank) { outCount = 4; return prank; }
    if (page_ == Page::Pc) {
        static constexpr ui::KeyHint pc[] = {{"1-8","Run"},{"D","App"},{"X","FX"},{"Esc","Back"}};
        outCount = 4;
        return pc;
    }
    if (page_ == Page::Classic || page_ == Page::Companion) { outCount = 2; return classic; }
    if (page_ == Page::Hub) { outCount = 4; return hub; }
    if (page_ == Page::Web) { outCount = 4; return web; }
    return deck;
}

} // namespace krax
