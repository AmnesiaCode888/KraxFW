#include "AddonsModule.hpp"
#include "core/LittleFsMount.hpp"
#include "core/JsonMini.hpp"
#include "hal/BoardPins.hpp"
#include "services/ServiceHub.hpp"
#include "ui/Layout.hpp"
#include <Arduino.h>
#include <LittleFS.h>
#include <cstdio>
#include <cstring>
#include <new>

namespace krax {

char AddonsModule::s_autoSlug[41]{};
static vm::KraxVm* activeVm = nullptr;
static uint32_t pendingSession = 0;
static uint16_t pendingBreakpoint = 0xffff;

void AddonsModule::prepareDebug(uint32_t session, uint16_t breakpoint) {
    pendingSession = session;
    pendingBreakpoint = breakpoint;
}

void AddonsModule::handleDebug(const char* line) {
    size_t session = 0, slot = 0;
    char command[20]{};
    json_mini::extractUInt(line, "session", session);
    json_mini::extractString(line, "cmd", command, sizeof(command));
    if (!session || !activeVm || activeVm->debug.session != session) {
        Serial.println("{\"v\":1,\"ok\":false,\"error\":\"debug_inactive\"}");
        return;
    }
    auto& d = activeVm->debug;
    d.lastPoll = millis();
    if (!strcmp(command,"stop")) activeVm->requestStop();
    else if (!strcmp(command,"pause")) { d.from = d.until = 0; d.step = true; }
    else if (!strcmp(command,"step") || !strcmp(command,"continue")) {
        if (d.paused) {
            size_t from = 0, until = 0;
            json_mini::extractUInt(line, "from", from);
            json_mini::extractUInt(line, "until", until);
            d.from = from <= d.pc ? from : 0;
            d.until = until <= 32768 ? until : 0;
            d.step = !strcmp(command,"step");
            d.resume = true;
        }
    }
    char value[64]{}, escaped[160]{}, error[100]{};
    if (json_mini::extractUInt(line,"slot",slot) && slot < 256)
        activeVm->readDebugSlot(!strcmp(command,"local"), slot, value, sizeof(value));
    json_mini::jsonEscape(value,escaped,sizeof(escaped));
    json_mini::jsonEscape(activeVm->errorMsg(),error,sizeof(error));
    Serial.printf("{\"v\":1,\"op\":\"debug\",\"ok\":true,\"session\":%lu,\"pc\":%u,\"paused\":%s,\"value\":\"%s\",\"fault\":\"%s\"}\n",
        static_cast<unsigned long>(session),d.pc,d.paused && !d.resume ? "true":"false",escaped,error);
}

namespace {

constexpr ui::KeyHint kEmptyHints[] = {
    {"R",   "Refresh"},
    {"Esc", "Back"},
};

constexpr ui::KeyHint kListKbcHints[] = {
    {"Ent", "Run"},
    {"Tab", "Info"},
    {"Esc", "Back"},
};

constexpr ui::KeyHint kListLuaHints[] = {
    {"Ent", "View"},
    {"X",   "Del"},
    {"Esc", "Back"},
};

constexpr ui::KeyHint kInspectKbcHints[] = {
    {"Ent", "Run"},
    {"X",   "Del"},
    {"Esc", "Back"},
};

constexpr ui::KeyHint kInspectLuaHints[] = {
    {"X",   "Del"},
    {"Esc", "Back"},
};

constexpr ui::KeyHint kConfirmDelHints[] = {
    {"Ent", "Delete"},
    {"Esc", "Cancel"},
};

constexpr ui::KeyHint kRunDefaultHints[] = {
    {"G0",  "Stop"},
    {"Esc", "Hold Exit"},
};

void formatPermSummary(uint16_t mask, char* out, size_t maxLen) {
    if (!out || maxLen == 0) return;
    struct PermName {
        uint16_t bit;
        const char* label;
    };
    static constexpr PermName kNames[] = {
        {vm::KbcPerm::Storage, "KV"},
        {vm::KbcPerm::Led,     "LED"},
        {vm::KbcPerm::Audio,   "AUD"},
        {vm::KbcPerm::Mic,     "MIC"},
        {vm::KbcPerm::Ir,      "IR"},
        {vm::KbcPerm::Imu,     "IMU"},
        {vm::KbcPerm::Power,   "PWR"},
        {vm::KbcPerm::Bus,     "BUS"},
        {vm::KbcPerm::Wifi,    "WIFI"},
        {vm::KbcPerm::Ble,     "BLE"},
        {vm::KbcPerm::Hid,     "HID"},
    };
    out[0] = '\0';
    size_t pos = 0;
    for (const auto& p : kNames) {
        if ((mask & p.bit) == 0) continue;
        const int n = snprintf(out + pos, maxLen - pos, "%s%s", pos ? " " : "", p.label);
        if (n <= 0 || pos + static_cast<size_t>(n) >= maxLen) break;
        pos += static_cast<size_t>(n);
    }
    if (pos == 0) {
        snprintf(out, maxLen, (mask & vm::KbcPerm::Ui) ? "UI only" : "None");
    }
}

void buildAddonPath(char* out, size_t outSize, const char* slug, bool isKbc) {
    snprintf(out, outSize, "/addons/%.40s.%s", slug ? slug : "", isKbc ? "kbc" : "lua");
}

bool isG0Action(const ui::InputAction& action) {
    return action.raw != nullptr && action.raw->rawByte == 0xFEu;
}

bool isBackReleaseAction(const ui::InputAction& action) {
    if (action.pressed) return false;
    if (action.kind == ui::ActionKind::Back) return true;
    if (action.raw && action.raw->row == 0 && action.raw->col == 0) return true;
    return false;
}

} // namespace

void AddonsModule::requestAutoLaunch(const char* slug) {
    if (!slug || !slug[0]) {
        s_autoSlug[0] = '\0';
        return;
    }
    snprintf(s_autoSlug, sizeof(s_autoSlug), "%s", slug);
}

void AddonsModule::onMount(ui::UiHost& host) {
    view_ = View::List;
    backHeld_ = false;
    confirmingSnap_ = false;
    scanLittleFs(host);
    tryAutoLaunch(host);
}

void AddonsModule::onUnmount(ui::UiHost& host) {
    stopVm(host, false);
}

void AddonsModule::tryAutoLaunch(ui::UiHost& host) {
    if (s_autoSlug[0] == '\0') return;
    char target[41]{};
    snprintf(target, sizeof(target), "%s", s_autoSlug);
    s_autoSlug[0] = '\0';

    if (view_ == View::Running) {
        stopVm(host, false);
    }
    scanLittleFs(host);
    for (size_t i = 0; i < count_; ++i) {
        if (files_[i].isKbc && strcmp(files_[i].slug, target) == 0) {
            list_.configure(static_cast<uint16_t>(count_), host.profile().visibleRows, static_cast<uint16_t>(i));
            launchVm(host, target);
            pendingSession = 0;
            return;
        }
    }
    pendingSession = 0;
    host.toast("KBC add-on not found", ToastTone::Err);
}

void AddonsModule::scanLittleFs(ui::UiHost& host) {
    count_ = 0;
    fsReady_ = ensureLittleFsMounted(true);
    if (fsReady_ && LittleFS.exists("/addons")) {
        File dir = LittleFS.open("/addons");
        if (dir && dir.isDirectory()) {
            File f = dir.openNextFile();
            while (f && count_ < kMaxFiles) {
                if (!f.isDirectory()) {
                    const char* rawName = f.name();
                    const char* base = rawName ? strrchr(rawName, '/') : nullptr;
                    const char* name = base ? base + 1 : (rawName ? rawName : "");
                    const size_t nlen = strlen(name);
                    const bool isKbc = (nlen > 4 && strcmp(name + nlen - 4, ".kbc") == 0);
                    const bool isLua = (!isKbc && nlen > 4 && strcmp(name + nlen - 4, ".lua") == 0);
                    if (isKbc || isLua) {
                        const size_t slugLen = (nlen - 4 < 40) ? (nlen - 4) : 40;
                        memcpy(files_[count_].slug, name, slugLen);
                        files_[count_].slug[slugLen] = '\0';
                        files_[count_].sizeBytes = static_cast<uint32_t>(f.size());
                        files_[count_].isKbc = isKbc;
                        ++count_;
                    }
                }
                f.close();
                f = dir.openNextFile();
            }
            dir.close();
        }
    }

    // Prioritize .kbc over .lua, sorted alphabetically within each group.
    for (size_t i = 1; i < count_; ++i) {
        const AddonFile key = files_[i];
        size_t j = i;
        while (j > 0) {
            const AddonFile& prev = files_[j - 1];
            const bool outOfOrder = (key.isKbc != prev.isKbc)
                ? key.isKbc
                : (strcmp(key.slug, prev.slug) < 0);
            if (!outOfOrder) break;
            files_[j] = files_[j - 1];
            --j;
        }
        files_[j] = key;
    }

    list_.configure(static_cast<uint16_t>(count_), host.profile().visibleRows, list_.selected());
    host.invalidate(Dirty::All);
}

void AddonsModule::loadLuaPreview(const char* slug) {
    previewCount_ = 0;
    if (!fsReady_ || !slug || !slug[0]) return;
    char path[64]{};
    buildAddonPath(path, sizeof(path), slug, false);
    File f = LittleFS.open(path, FILE_READ);
    if (!f) return;

    while (f.available() && previewCount_ < 4) {
        char buf[44]{};
        size_t pos = 0;
        while (f.available()) {
            const int ch = f.read();
            if (ch < 0 || ch == '\n') break;
            if (ch == '\r') continue;
            if (pos + 1 < sizeof(buf)) {
                buf[pos++] = (ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch) : ' ';
            }
        }
        buf[pos] = '\0';
        snprintf(previewLines_[previewCount_++], sizeof(previewLines_[0]), "%s", buf);
    }
    f.close();
}

void AddonsModule::loadKbcMeta(const char* slug) {
    kbcValid_ = false;
    kbcRawKeys_ = false;
    snprintf(kbcTitle_, sizeof(kbcTitle_), "%s", slug ? slug : "Add-on");
    kbcDesc_[0] = '\0';
    snprintf(kbcPerms_, sizeof(kbcPerms_), "Unknown");
    snprintf(kbcStats_, sizeof(kbcStats_), "Invalid KBC");

    if (!fsReady_ || !slug || !slug[0]) return;
    char path[64]{};
    buildAddonPath(path, sizeof(path), slug, true);
    File f = LittleFS.open(path, FILE_READ);
    if (!f) return;

    vm::KbcHeader hdr{};
    const size_t fsize = f.size();
    if (fsize < sizeof(vm::KbcHeader) || f.read(reinterpret_cast<uint8_t*>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
        f.close();
        return;
    }
    if (memcmp(hdr.magic, vm::kKbcMagic, 4) != 0 || hdr.version != vm::kKbcVersion ||
        hdr.funcCount == 0 || hdr.funcCount > vm::kKbcMaxFuncs || hdr.globalCount > vm::kKbcMaxGlobals) {
        f.close();
        return;
    }

    kbcValid_ = true;
    kbcRawKeys_ = (hdr.flags & vm::KbcFlag::WantsRawKeys) != 0;
    formatPermSummary(hdr.permMask, kbcPerms_, sizeof(kbcPerms_));
    snprintf(kbcStats_, sizeof(kbcStats_), "%ufn · %ugl · %luB",
             static_cast<unsigned>(hdr.funcCount),
             static_cast<unsigned>(hdr.globalCount),
             static_cast<unsigned long>(hdr.codeBytes));

    // Read str[0] (title) and str[1] (description) directly from file without loading full binary.
    if (hdr.strCount > 0 && hdr.strPoolBytes > 0 && fsize >= sizeof(hdr) + hdr.strCount * 2u) {
        uint16_t offs[2]{0xFFFFu, 0xFFFFu};
        const size_t wantOffs = hdr.strCount >= 2 ? 2 : 1;
        f.read(reinterpret_cast<uint8_t*>(offs), wantOffs * sizeof(uint16_t));
        const size_t poolBase = sizeof(vm::KbcHeader) +
                                static_cast<size_t>(hdr.strCount) * sizeof(uint16_t) +
                                static_cast<size_t>(hdr.funcCount) * sizeof(vm::KbcFuncDesc);
        auto readPoolStr = [&](uint16_t off, char* dst, size_t maxLen) {
            if (off >= hdr.strPoolBytes || poolBase + off >= fsize) return;
            if (!f.seek(poolBase + off)) return;
            size_t pos = 0;
            while (f.available() && pos + 1 < maxLen) {
                const int c = f.read();
                if (c <= 0) break;
                dst[pos++] = static_cast<char>(c);
            }
            dst[pos] = '\0';
        };
        if (offs[0] < hdr.strPoolBytes) {
            char tmp[40]{};
            readPoolStr(offs[0], tmp, sizeof(tmp));
            if (tmp[0]) snprintf(kbcTitle_, sizeof(kbcTitle_), "%s", tmp);
        }
        if (wantOffs >= 2 && offs[1] < hdr.strPoolBytes) {
            readPoolStr(offs[1], kbcDesc_, sizeof(kbcDesc_));
        }
    }
    f.close();
}

void AddonsModule::inspectSelected() {
    if (count_ == 0 || list_.selected() >= count_) return;
    const auto& f = files_[list_.selected()];
    if (f.isKbc) loadKbcMeta(f.slug);
    else loadLuaPreview(f.slug);
    view_ = View::Inspect;
}

void AddonsModule::deleteSelected(ui::UiHost& host) {
    if (count_ == 0 || list_.selected() >= count_ || !fsReady_) return;
    const auto& item = files_[list_.selected()];
    char path[64]{};
    buildAddonPath(path, sizeof(path), item.slug, item.isKbc);
    if (LittleFS.remove(path)) {
        if (item.isKbc) {
            char kvPath[64]{};
            snprintf(kvPath, sizeof(kvPath), "/addons/%.40s.kv", item.slug);
            if (LittleFS.exists(kvPath)) LittleFS.remove(kvPath);
        }
        host.toast("Removed", ToastTone::Ok);
    } else {
        host.toast("Delete failed", ToastTone::Err);
    }
    view_ = View::List;
    confirmingSnap_ = false;
    scanLittleFs(host);
}

bool AddonsModule::launchVm(ui::UiHost& host, const char* slug) {
    stopVm(host, false);
    if (!slug || !slug[0]) return false;

    vm_ = new (std::nothrow) vm::KraxVm();
    if (!vm_) {
        host.toast("Low memory", ToastTone::Err);
        return false;
    }
    char path[64]{};
    buildAddonPath(path, sizeof(path), slug, true);
    if (!vm_->loadFromFile(path, slug)) {
        host.toast(vm_->errorMsg()[0] ? vm_->errorMsg() : "Bad KBC", ToastTone::Err);
        delete vm_;
        vm_ = nullptr;
        return false;
    }

    view_ = View::Running;
    backHeld_ = false;
    lastVmTickMs_ = host.nowMs();
    confirmingSnap_ = false;
    host.clearConfirm();

    activeVm = vm_;
    vm_->debug.session = pendingSession;
    vm_->debug.lastPoll = millis();
    vm_->debug.breakpoint = pendingBreakpoint;
    pendingSession = 0;
    vm_->mount(host, slug);
    if (vm_->stopRequested()) {
        stopVm(host, false);
        return true;
    }
    if (vm_->hasError()) {
        host.toast(vm_->errorMsg(), ToastTone::Err);
    }
    host.invalidate(Dirty::All);
    return true;
}

void AddonsModule::stopVm(ui::UiHost& host, bool showToast) {
    if (vm_) {
        activeVm = nullptr;
        vm_->unload(&host);
        delete vm_;
        vm_ = nullptr;
    }
    backHeld_ = false;
    if (view_ == View::Running) {
        view_ = View::List;
        if (showToast) host.toast("Stopped", ToastTone::Info);
        host.invalidate(Dirty::All);
    }
}

void AddonsModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    if (s_autoSlug[0] != '\0') {
        tryAutoLaunch(host);
        return;
    }

    const bool confNow = host.isConfirming(kConfirmDeleteId);
    if (confNow != confirmingSnap_) {
        confirmingSnap_ = confNow;
        host.invalidate(Dirty::Content | Dirty::Footer);
    }

    if (view_ == View::List) {
        if (list_.advance(nowMs)) host.invalidate(Dirty::Content);
        return;
    }

    if (view_ != View::Running || !vm_) return;

    if (backHeld_) {
        if (host.services().hal.keyboard.heldCount() == 0 && digitalRead(BoardPins::kBtnG0) != LOW) {
            backHeld_ = false;
        } else if ((nowMs - backPressMs_) > kBackHoldExitMs) {
            stopVm(host, true);
            return;
        }
    }

    if (vm_->debug.session && static_cast<uint32_t>(millis() - vm_->debug.lastPoll) > 10000u) {
        if (vm_->debug.paused) { stopVm(host, true); return; }
        vm_->debug.session = 0;
        vm_->debug.step = false;
    }
    if (vm_->keepAwake()) {
        auto& disp = host.services().hal.display;
        if (disp.isDimmed()) disp.setDimmed(false);
        if (disp.isSleeping()) disp.wakeup();
    }
    host.services().hal.audio.tick(nowMs);

    if ((nowMs - lastVmTickMs_) >= kVmTickMs) {
        lastVmTickMs_ = nowMs;
        vm_->tick(host, nowMs);
        if (vm_->stopRequested()) {
            stopVm(host, false);
            return;
        }
        if (vm_->hasError()) {
            host.toast(vm_->errorMsg(), ToastTone::Err);
            host.invalidate(Dirty::All);
            return;
        }
        if (vm_->consumeDirty()) {
            host.invalidate(Dirty::Content);
        }
    }
}

ui::ScreenResult AddonsModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    if (view_ == View::Running) {
        if (!vm_) {
            view_ = View::List;
            host.invalidate(Dirty::All);
            return ui::ScreenResult::Stay;
        }
        if (isG0Action(action) && action.isPress()) {
            stopVm(host, true);
            return ui::ScreenResult::Stay;
        }
        if (action.kind == ui::ActionKind::Back) {
            if (isBackReleaseAction(action)) {
                backHeld_ = false;
                return ui::ScreenResult::Stay;
            }
            if (action.isPress()) {
                backHeld_ = true;
                backPressMs_ = host.nowMs();
                if (vm_->hasError()) {
                    stopVm(host, false);
                    return ui::ScreenResult::Stay;
                }
            } else if (backHeld_ && (host.nowMs() - backPressMs_) > kBackHoldExitMs) {
                stopVm(host, true);
                return ui::ScreenResult::Stay;
            } else {
                return ui::ScreenResult::Stay;
            }
        } else if (isBackReleaseAction(action)) {
            backHeld_ = false;
            return ui::ScreenResult::Stay;
        }

        if (action.pressed) {
            vm_->dispatchAction(host, action);
            if (vm_->stopRequested()) {
                stopVm(host, false);
                return ui::ScreenResult::Stay;
            }
            if (vm_->hasError()) {
                host.toast(vm_->errorMsg(), ToastTone::Err);
                host.invalidate(Dirty::All);
                return ui::ScreenResult::Stay;
            }
            if (vm_->consumeDirty()) {
                host.invalidate(Dirty::Content);
            }
        }
        return ui::ScreenResult::Stay;
    }

    if (view_ == View::Inspect) {
        if (action.isBack()) {
            if (host.isConfirming(kConfirmDeleteId)) {
                host.clearConfirm();
                confirmingSnap_ = false;
                host.invalidate(Dirty::Content | Dirty::Footer);
                return ui::ScreenResult::Stay;
            }
            view_ = View::List;
            host.invalidate(Dirty::All);
            return ui::ScreenResult::Stay;
        }
        if (count_ == 0 || list_.selected() >= count_) {
            view_ = View::List;
            host.invalidate(Dirty::All);
            return ui::ScreenResult::Stay;
        }
        const auto& item = files_[list_.selected()];
        const bool isDelKey = action.isPress() &&
            (action.kind == ui::ActionKind::Delete || action.ch == 'x' || action.ch == 'X');
        if (isDelKey) {
            if (!host.isConfirming(kConfirmDeleteId)) {
                host.requestConfirm(kConfirmDeleteId, 2500u);
                confirmingSnap_ = true;
                host.invalidate(Dirty::Content | Dirty::Footer);
            } else {
                host.clearConfirm();
                deleteSelected(host);
            }
            return ui::ScreenResult::Stay;
        }
        if (action.isSelect() && action.isPress()) {
            if (host.isConfirming(kConfirmDeleteId)) {
                host.clearConfirm();
                deleteSelected(host);
            } else if (item.isKbc) {
                launchVm(host, item.slug);
            }
            return ui::ScreenResult::Stay;
        }
        return ui::ScreenResult::Stay;
    }

    // View::List
    if (action.isBack()) {
        if (host.isConfirming(kConfirmDeleteId)) {
            host.clearConfirm();
            confirmingSnap_ = false;
            host.invalidate(Dirty::Content | Dirty::Footer);
            return ui::ScreenResult::Stay;
        }
        return ui::ScreenResult::Pop;
    }

    if (action.isPress() && (action.ch == 'r' || action.ch == 'R')) {
        host.clearConfirm();
        confirmingSnap_ = false;
        scanLittleFs(host);
        host.toast("Refreshed", ToastTone::Info);
        return ui::ScreenResult::Stay;
    }

    if (count_ == 0) return ui::ScreenResult::Stay;

    const bool isDelKey = action.isPress() &&
        (action.kind == ui::ActionKind::Delete || action.ch == 'x' || action.ch == 'X');
    if (isDelKey) {
        if (!host.isConfirming(kConfirmDeleteId)) {
            host.requestConfirm(kConfirmDeleteId, 2500u);
            confirmingSnap_ = true;
            host.invalidate(Dirty::Content | Dirty::Footer);
        } else {
            host.clearConfirm();
            deleteSelected(host);
        }
        return ui::ScreenResult::Stay;
    }

    if (host.isConfirming(kConfirmDeleteId) && action.isSelect() && action.isPress()) {
        host.clearConfirm();
        deleteSelected(host);
        return ui::ScreenResult::Stay;
    }

    if (action.isPress() && (action.isAction() || action.ch == 'i' || action.ch == 'I')) {
        host.clearConfirm();
        confirmingSnap_ = false;
        inspectSelected();
        host.invalidate(Dirty::All);
        return ui::ScreenResult::Stay;
    }

    uint16_t activated = 0xFFFFu;
    bool back = false;
    if (list_.handleAction(action, activated, back)) {
        host.clearConfirm();
        confirmingSnap_ = false;
        list_.pulse(host.nowMs());
        host.invalidate(Dirty::Content | Dirty::Footer);
    }
    if (activated != 0xFFFFu && activated < count_) {
        host.clearConfirm();
        confirmingSnap_ = false;
        const auto& item = files_[activated];
        if (item.isKbc) {
            launchVm(host, item.slug);
        } else {
            inspectSelected();
            host.invalidate(Dirty::All);
        }
    }
    return ui::ScreenResult::Stay;
}

ui::ListItem AddonsModule::provideItem(const void* ctx, uint16_t index) {
    const auto* rctx = static_cast<const RenderCtx*>(ctx);
    ui::ListItem item{};
    if (!rctx || !rctx->self || index >= rctx->self->count_) return item;
    const auto& f = rctx->self->files_[index];
    item.title = f.slug;
    item.badge = f.isKbc ? "VM" : "TXT";
    item.icon = ui::ModuleIcon::Script;
    item.showNumber = false;
    item.showChevron = f.isKbc;
    if (rctx->theme) {
        item.badgeColor = f.isKbc ? rctx->theme->accentBright : rctx->theme->textDim;
    }
    return item;
}

void AddonsModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    if (view_ == View::Running && vm_) {
        vm_->renderDisplayList(host, p);
        return;
    }

    const auto& t = host.theme();
    const auto& panel = host.profile().panelRect();

    if (view_ == View::Inspect && list_.selected() < count_) {
        const auto& item = files_[list_.selected()];
        const bool confirming = host.isConfirming(kConfirmDeleteId);

        const ui::Rect hdrRect{panel.x, panel.y, panel.w, 30};
        if (p.intersects(hdrRect.y, hdrRect.h)) {
            ui::drawCard(p, t, hdrRect, confirming);
            const char* badge = confirming ? "CONFIRM?" : (item.isKbc ? "VM" : "TXT");
            const uint16_t bFg = confirming ? t.bg : (item.isKbc ? t.onAccent : t.textSecondary);
            const uint16_t bBg = confirming ? t.danger : (item.isKbc ? t.accent : t.surfaceHi);
            ui::drawBadge(p, t, static_cast<int16_t>(hdrRect.right() - 8),
                          static_cast<int16_t>(hdrRect.y + 10), badge, bFg, bBg);

            const char* headTitle = item.isKbc ? kbcTitle_ : item.slug;
            p.drawTextEllipsized(headTitle, static_cast<int16_t>(hdrRect.x + 9),
                                 static_cast<int16_t>(hdrRect.y + 10),
                                 static_cast<int16_t>(hdrRect.w - 64), t.textPrimary, ui::FontRole::Title);

            char sub[40]{};
            snprintf(sub, sizeof(sub), "%s · %lu B", item.slug, static_cast<unsigned long>(item.sizeBytes));
            p.drawTextEllipsized(sub, static_cast<int16_t>(hdrRect.x + 9),
                                 static_cast<int16_t>(hdrRect.y + 23),
                                 static_cast<int16_t>(hdrRect.w - 18), t.textSecondary, ui::FontRole::Micro);
        }

        const ui::Rect bodyRect{panel.x, static_cast<int16_t>(panel.y + 34), panel.w,
                                static_cast<int16_t>(panel.h - 34)};
        ui::drawCard(p, t, bodyRect);

        if (item.isKbc) {
            ui::drawKeyValueRow(p, t, static_cast<int16_t>(bodyRect.x + 9),
                                static_cast<int16_t>(bodyRect.y + 14),
                                static_cast<int16_t>(bodyRect.w - 18),
                                "Perms", kbcPerms_, kbcValid_ ? t.accentBright : t.danger);
            ui::drawKeyValueRow(p, t, static_cast<int16_t>(bodyRect.x + 9),
                                static_cast<int16_t>(bodyRect.y + 31),
                                static_cast<int16_t>(bodyRect.w - 18),
                                "Stats", kbcStats_, t.textPrimary);
            if (kbcDesc_[0]) {
                p.drawTextEllipsized(kbcDesc_, static_cast<int16_t>(bodyRect.x + 9),
                                     static_cast<int16_t>(bodyRect.y + 49),
                                     static_cast<int16_t>(bodyRect.w - 18),
                                     t.textSecondary, ui::FontRole::Micro);
            } else {
                ui::drawKeyValueRow(p, t, static_cast<int16_t>(bodyRect.x + 9),
                                    static_cast<int16_t>(bodyRect.y + 49),
                                    static_cast<int16_t>(bodyRect.w - 18),
                                    "Input", kbcRawKeys_ ? "RawKeys" : "Standard", t.textSecondary);
            }
        } else {
            int16_t y = static_cast<int16_t>(bodyRect.y + 11);
            for (size_t i = 0; i < previewCount_ && i < 4; ++i) {
                p.drawTextEllipsized(previewLines_[i], static_cast<int16_t>(bodyRect.x + 9), y,
                                     static_cast<int16_t>(bodyRect.w - 18),
                                     t.textSecondary, ui::FontRole::Mono);
                y = static_cast<int16_t>(y + 12);
            }
            p.drawTextEllipsized("Compile to .kbc on krax.app",
                                 static_cast<int16_t>(bodyRect.x + 9),
                                 static_cast<int16_t>(bodyRect.bottom() - 9),
                                 static_cast<int16_t>(bodyRect.w - 18),
                                 t.textDim, ui::FontRole::Micro);
        }
        return;
    }

    RenderCtx rctx{this, &t};
    list_.draw(p, t, host.profile(), &AddonsModule::provideItem, &rctx,
               "No add-ons yet", "Connect USB-C -> Update on krax.app");
}

const char* AddonsModule::title() const {
    if (view_ == View::Running && vm_) return vm_->title();
    if (view_ == View::Inspect && list_.selected() < count_) return files_[list_.selected()].slug;
    return "Add-ons";
}

bool AddonsModule::wantsRawKeys() const {
    return view_ == View::Running && vm_ && vm_->wantsRawKeys();
}

bool AddonsModule::statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const {
    if (!out || maxLen == 0) return false;
    const auto& t = host.theme();
    if (view_ == View::Running && vm_) {
        if (vm_->hasError()) {
            outColor = t.danger;
            snprintf(out, maxLen, "ERR");
        } else {
            outColor = t.ok;
            snprintf(out, maxLen, "VM");
        }
        return true;
    }
    if (view_ == View::Inspect && list_.selected() < count_) {
        const bool kbc = files_[list_.selected()].isKbc;
        outColor = kbc ? t.accentBright : t.textDim;
        snprintf(out, maxLen, "%s", kbc ? "VM" : "TXT");
        return true;
    }
    if (count_ > 0) {
        outColor = t.accentBright;
        snprintf(out, maxLen, "%u", static_cast<unsigned>(count_));
        return true;
    }
    return false;
}

const ui::KeyHint* AddonsModule::footerHints(size_t& outCount) const {
    if (view_ == View::Running) {
        if (vm_ && vm_->hasCustomFooter()) {
            return vm_->customFooterHints(outCount);
        }
        outCount = sizeof(kRunDefaultHints) / sizeof(kRunDefaultHints[0]);
        return kRunDefaultHints;
    }
    if (confirmingSnap_) {
        outCount = sizeof(kConfirmDelHints) / sizeof(kConfirmDelHints[0]);
        return kConfirmDelHints;
    }
    if (view_ == View::Inspect) {
        const bool isKbc = (list_.selected() < count_) && files_[list_.selected()].isKbc;
        if (isKbc) {
            outCount = sizeof(kInspectKbcHints) / sizeof(kInspectKbcHints[0]);
            return kInspectKbcHints;
        }
        outCount = sizeof(kInspectLuaHints) / sizeof(kInspectLuaHints[0]);
        return kInspectLuaHints;
    }
    if (count_ == 0) {
        outCount = sizeof(kEmptyHints) / sizeof(kEmptyHints[0]);
        return kEmptyHints;
    }
    const bool isKbc = (list_.selected() < count_) && files_[list_.selected()].isKbc;
    if (isKbc) {
        outCount = sizeof(kListKbcHints) / sizeof(kListKbcHints[0]);
        return kListKbcHints;
    }
    outCount = sizeof(kListLuaHints) / sizeof(kListLuaHints[0]);
    return kListLuaHints;
}

} // namespace krax
