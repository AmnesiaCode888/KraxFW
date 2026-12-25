#include "BleHeadphonesModule.hpp"
#include "core/AnimMath.hpp"
#include "services/ServiceHub.hpp"
#include "ui/Components.hpp"
#include <cstdio>

namespace krax {

namespace {
constexpr uint32_t kAdvRotateMs = 2500;
constexpr uint32_t kAnimStepMs = 240;

uint16_t batteryColor(const ui::Theme& t, uint8_t pct) {
    if (pct >= 50u) return t.ok;
    if (pct >= 20u) return t.warn;
    return t.danger;
}
} // namespace

void BleHeadphonesModule::onMount(ui::UiHost& host) {
    mode_ = Mode::Config;
    editIdx_ = 2;
    const uint32_t now = host.nowMs();
    advStartMs_ = now;
    lastRotateMs_ = now;
    lastAnimMs_ = now;
    host.invalidate(Dirty::All);
}

void BleHeadphonesModule::onUnmount(ui::UiHost& host) {
    host.services().bleSpoof.stop();
    mode_ = Mode::Config;
}

bool BleHeadphonesModule::toggleRun(ui::UiHost& host) {
    auto& svc = host.services().bleSpoof;
    if (mode_ == Mode::Run) {
        svc.stop();
        mode_ = Mode::Config;
        host.toast("Broadcast stopped", ToastTone::Info);
        host.invalidate(Dirty::All);
        return false;
    }
    if (!svc.start(profile_, battery_, androidModel_)) {
        host.toast("BLE start failed", ToastTone::Err);
        host.invalidate(Dirty::Footer);
        return false;
    }
    mode_ = Mode::Run;
    const uint32_t now = host.nowMs();
    advStartMs_ = now;
    lastRotateMs_ = now;
    lastAnimMs_ = now;
    host.toast(profile_ == BleSpoofProfile::Apple ? "Apple LIVE" : "Fast Pair LIVE", ToastTone::Ok);
    host.invalidate(Dirty::All);
    return true;
}

void BleHeadphonesModule::setProfile(ui::UiHost& host, BleSpoofProfile next) {
    if (profile_ == next) return;
    profile_ = next;
    if (mode_ == Mode::Run) {
        host.services().bleSpoof.apply(profile_, battery_, androidModel_);
    }
    host.invalidate(Dirty::Content | Dirty::StatusBar | Dirty::Footer);
}

void BleHeadphonesModule::stepParam(ui::UiHost& host, int8_t dir, bool repeat) {
    if (profile_ == BleSpoofProfile::Apple) {
        const int8_t step = repeat ? static_cast<int8_t>(dir * 5) : dir;
        int16_t next = static_cast<int16_t>(battery_) + step;
        if (next < 0) next = 0;
        if (next > 100) next = 100;
        if (static_cast<uint8_t>(next) != battery_) {
            battery_ = static_cast<uint8_t>(next);
            if (mode_ == Mode::Run) host.services().bleSpoof.apply(profile_, battery_, androidModel_);
            host.invalidate(Dirty::Content);
        }
    } else {
        const uint8_t total = static_cast<uint8_t>(BleSpoofService::androidModelCount() + 1u);
        androidModel_ = static_cast<uint8_t>((androidModel_ + total + dir) % total);
        if (mode_ == Mode::Run) host.services().bleSpoof.apply(profile_, battery_, androidModel_);
        host.invalidate(Dirty::Content);
    }
}

void BleHeadphonesModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    if (mode_ != Mode::Run) return;
    if ((nowMs - lastRotateMs_) >= kAdvRotateMs) {
        lastRotateMs_ = nowMs;
        lastAnimMs_ = nowMs;
        host.services().bleSpoof.rotate(profile_, battery_, androidModel_);
        host.invalidate(Dirty::Content);
    } else if ((nowMs - lastAnimMs_) >= kAnimStepMs) {
        lastAnimMs_ = nowMs;
        host.invalidate(Dirty::Content);
    }
}

int8_t BleHeadphonesModule::scanRailPhase(uint32_t nowMs) const {
    if (mode_ != Mode::Run) return -1;
    return pingPongPhase(nowMs - advStartMs_);
}

bool BleHeadphonesModule::statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const {
    if (mode_ == Mode::Run) {
        outColor = host.theme().ok;
        snprintf(out, maxLen, "%s LIVE", profile_ == BleSpoofProfile::Apple ? "APL" : "AND");
        return true;
    }
    outColor = host.theme().accentBright;
    snprintf(out, maxLen, "%s", profile_ == BleSpoofProfile::Apple ? "APPLE" : "ANDROID");
    return true;
}

ui::ScreenResult BleHeadphonesModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    if (action.isAction() && action.isPress()) {
        toggleRun(host);
        return ui::ScreenResult::Stay;
    }

    if (action.isShortcut()) {
        if (action.index == 0) setProfile(host, BleSpoofProfile::Apple);
        else if (action.index == 1) setProfile(host, BleSpoofProfile::Android);
        return ui::ScreenResult::Stay;
    }

    if (mode_ == Mode::Run) {
        if (action.isBack() || (action.isSelect() && action.isPress())) {
            toggleRun(host);
            return ui::ScreenResult::Stay;
        }
        if (action.isLeft() || action.isRight()) {
            stepParam(host, action.isRight() ? 1 : -1, action.repeat);
        } else if (action.isUp() || action.isDown()) {
            setProfile(host, profile_ == BleSpoofProfile::Apple ? BleSpoofProfile::Android : BleSpoofProfile::Apple);
        }
        return ui::ScreenResult::Stay;
    }

    if (action.isBack()) return ui::ScreenResult::Pop;

    if (action.isUp() || action.isDown()) {
        const int8_t dir = action.isUp() ? -1 : 1;
        editIdx_ = static_cast<uint8_t>((editIdx_ + 3 + dir) % 3);
        host.invalidate(Dirty::Content | Dirty::Footer);
        return ui::ScreenResult::Stay;
    }

    if (action.isLeft() || action.isRight()) {
        if (editIdx_ == 0) {
            setProfile(host, action.isLeft() ? BleSpoofProfile::Apple : BleSpoofProfile::Android);
        } else if (editIdx_ == 1) {
            stepParam(host, action.isRight() ? 1 : -1, action.repeat);
        }
        return ui::ScreenResult::Stay;
    }

    if (action.isSelect() && action.isPress()) {
        if (editIdx_ == 0) {
            setProfile(host, profile_ == BleSpoofProfile::Apple ? BleSpoofProfile::Android : BleSpoofProfile::Apple);
        } else if (editIdx_ == 1) {
            stepParam(host, 1, false);
        } else {
            toggleRun(host);
        }
    }
    return ui::ScreenResult::Stay;
}

void BleHeadphonesModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    const auto& t = host.theme();
    const auto& panel = host.profile().panelRect();
    const auto& svc = host.services().bleSpoof;

    if (mode_ == Mode::Run) {
        char sub[40];
        if (profile_ == BleSpoofProfile::Apple) {
            snprintf(sub, sizeof(sub), "Battery %u%% · Rotating", static_cast<unsigned>(battery_));
        } else {
            snprintf(sub, sizeof(sub), "Fast Pair · %s", svc.androidModelLabel(androidModel_));
        }
        char txBuf[24];
        snprintf(txBuf, sizeof(txBuf), "PKT %u", static_cast<unsigned>(svc.ticks()));

        ui::PulseSceneSpec scene{};
        scene.icon = ui::ModuleIcon::Ble;
        scene.accentColor = t.ok;
        scene.badgeText = "LIVE";
        scene.title = svc.activeModelName(profile_, androidModel_);
        scene.subtitle = sub;
        scene.telemetryLeft = "↑↓ OS · ←→ Param";
        scene.telemetryRight = txBuf;
        scene.pulsePhase = stepPhase(host.nowMs() - advStartMs_, kAnimStepMs, 3u);
        ui::drawPulseScene(p, t, panel, scene);
        return;
    }

    // Row 0: Segmented profile tiles (Apple / Android)
    const char* const kProfiles[2] = {"Apple", "Android"};
    ui::drawSegmentedRow(p, t, {panel.x, panel.y, panel.w, 28},
                         kProfiles, 2, static_cast<size_t>(profile_), editIdx_ == 0, 4);

    // Row 1: Battery slider (Apple) or Fast Pair model selector (Android)
    const ui::Rect paramRect{panel.x, static_cast<int16_t>(panel.y + 34), panel.w, 28};
    if (p.intersects(paramRect.y, paramRect.h)) {
        const bool sel = (editIdx_ == 1);
        p.fillRoundRect(paramRect, 6, sel ? t.accent : t.surface);
        if (profile_ == BleSpoofProfile::Apple) {
            p.drawTextMidLeft("Battery", static_cast<int16_t>(paramRect.x + 10), paramRect.midY(),
                              sel ? t.onAccent : t.textPrimary, sel ? ui::FontRole::Title : ui::FontRole::Body);
            char val[10];
            snprintf(val, sizeof(val), "%u%%", static_cast<unsigned>(battery_));
            p.drawTextMidRight(val, static_cast<int16_t>(paramRect.right() - 8), paramRect.midY(),
                               sel ? t.onAccent : batteryColor(t, battery_), ui::FontRole::Mono);
            ui::drawInlineSlider(p, t, static_cast<int16_t>(paramRect.right() - 102), paramRect.midY(),
                                 56, battery_, sel);
        } else {
            p.drawTextMidLeft("Model", static_cast<int16_t>(paramRect.x + 10), paramRect.midY(),
                              sel ? t.onAccent : t.textPrimary, sel ? ui::FontRole::Title : ui::FontRole::Body);
            p.drawTextMidRight(svc.androidModelLabel(androidModel_),
                               static_cast<int16_t>(paramRect.right() - 8), paramRect.midY(),
                               sel ? t.onAccent : t.accentBright, ui::FontRole::Micro);
        }
    }

    // Row 2: Green CTA button
    const ui::Rect ctaRect{panel.x, static_cast<int16_t>(panel.y + 68), panel.w, 28};
    if (p.intersects(ctaRect.y, ctaRect.h)) {
        const bool sel = (editIdx_ == 2);
        p.fillRoundRect(ctaRect, 6, sel ? t.ok : t.surfaceHi);
        p.drawTextMidCentered("Start Broadcast", ctaRect.midX(), ctaRect.midY(),
                              sel ? t.bg : t.ok, ui::FontRole::Title);
    }
}

const ui::KeyHint* BleHeadphonesModule::footerHints(size_t& outCount) const {
    if (mode_ == Mode::Run) {
        static constexpr ui::KeyHint kRun[] = {{"←→", "Param"}, {"Tab", "Stop"}, {"Esc", "Stop"}};
        outCount = 3;
        return kRun;
    }
    static constexpr ui::KeyHint kCfg[] = {{"←→", "Adj"}, {"Tab", "Start"}, {"Esc", "Back"}};
    outCount = 3;
    return kCfg;
}

} // namespace krax
