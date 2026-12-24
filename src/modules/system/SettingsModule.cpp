#include "SettingsModule.hpp"
#include "core/HomeModel.hpp"
#include "ui/Layout.hpp"
#include "ui/Theme.hpp"
#include <cstdio>

namespace krax {

namespace {
constexpr uint16_t kDimSteps[] = {0, 15, 30, 45, 60, 120, 300};
constexpr size_t kDimStepCount = sizeof(kDimSteps) / sizeof(kDimSteps[0]);

enum SettingId : uint16_t {
    kBrightness = 0,
    kDimTimeout,
    kTheme,
    kInterface,
    kHeapHud,
    kLegendNav,
    kResetDefaults,
    kReboot,
    kDeepSleep,
};

size_t findDimIdx(uint16_t sec) {
    for (size_t i = 0; i < kDimStepCount; ++i) {
        if (kDimSteps[i] >= sec) return i;
    }
    return kDimStepCount - 1;
}
} // namespace

void SettingsModule::onEnter(AppContext& ctx) {
    list_.selected = 0;
    list_.scrollOffset = 0;
    list_.configure(kItemCount, kVisibleRows);
    pendingConfirmIdx_ = 0xFFFF;
    ctx.requestDirty(Dirty::Content | Dirty::Footer);
}

void SettingsModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (pendingConfirmIdx_ != 0xFFFF && static_cast<int32_t>(nowMs - confirmUntilMs_) >= 0) {
        pendingConfirmIdx_ = 0xFFFF;
        ctx.requestDirty(Dirty::Content);
    }
}

void SettingsModule::adjustItem(AppContext& ctx, uint16_t idx, int8_t dir) {
    auto& cfg = ctx.config;
    switch (idx) {
        case kBrightness: {
            int16_t b = static_cast<int16_t>(cfg.brightness) + dir * 5;
            if (b < 15) b = 15;
            if (b > 100) b = 100;
            cfg.brightness = static_cast<uint8_t>(b);
            ctx.applyBrightness(cfg.brightness);
            ctx.markConfigDirty();
            ctx.requestDirty(Dirty::Content);
            break;
        }
        case kDimTimeout: {
            size_t di = findDimIdx(cfg.dimTimeoutSec);
            int32_t next = static_cast<int32_t>(di) + dir;
            if (next < 0) next = static_cast<int32_t>(kDimStepCount - 1);
            if (next >= static_cast<int32_t>(kDimStepCount)) next = 0;
            cfg.dimTimeoutSec = kDimSteps[next];
            ctx.markConfigDirty();
            ctx.requestDirty(Dirty::Content);
            break;
        }
        case kTheme: {
            int32_t next = static_cast<int32_t>(cfg.themeIndex) + dir;
            if (next < 0) next = static_cast<int32_t>(ui::kThemeCount - 1);
            if (next >= static_cast<int32_t>(ui::kThemeCount)) next = 0;
            cfg.themeIndex = static_cast<uint8_t>(next);
            ctx.applyTheme(cfg.themeIndex);
            ctx.markConfigDirty();
            break;
        }
        case kInterface: {
            int32_t next = static_cast<int32_t>(cfg.homeStyle) + dir;
            if (next < 0) next = static_cast<int32_t>(AppConfig::kHomeStyleCount - 1);
            if (next >= static_cast<int32_t>(AppConfig::kHomeStyleCount)) next = 0;
            cfg.homeStyle = static_cast<uint8_t>(next);
            ctx.markConfigDirty();
            ctx.requestDirty(Dirty::Content);
            break;
        }
        case kHeapHud:
            cfg.showHeapHud = !cfg.showHeapHud;
            ctx.markConfigDirty();
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            break;
        case kLegendNav:
            cfg.keyLegendNav = !cfg.keyLegendNav;
            ctx.markConfigDirty();
            ctx.requestDirty(Dirty::Content);
            break;
        case kResetDefaults:
        case kReboot:
        case kDeepSleep:
            if (dir >= 0) {
                const uint32_t now = millis();
                if (pendingConfirmIdx_ != idx || static_cast<int32_t>(now - confirmUntilMs_) >= 0) {
                    pendingConfirmIdx_ = idx;
                    confirmUntilMs_ = now + 2500u;
                    ctx.requestDirty(Dirty::Content);
                    break;
                }
                pendingConfirmIdx_ = 0xFFFF;
                if (idx == kResetDefaults) {
                    ctx.hal.settings.resetDefaults(cfg);
                    ctx.applyBrightness(cfg.brightness);
                    ctx.applyTheme(cfg.themeIndex);
                    ctx.showToastTone("Defaults restored", ToastTone::Ok);
                } else if (idx == kReboot) {
                    ctx.hal.power.reboot();
                } else {
                    ctx.hal.display.sleep();
                    ctx.hal.power.enterDeepSleep();
                }
            }
            break;
        default:
            break;
    }
}

ModuleResult SettingsModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) {
        if (pendingConfirmIdx_ != 0xFFFF) {
            pendingConfirmIdx_ = 0xFFFF;
            ctx.requestDirty(Dirty::Content);
            return ModuleResult::Stay;
        }
        return ModuleResult::Exit;
    }

    if (ev.isUp() || ev.isDown()) {
        pendingConfirmIdx_ = 0xFFFF;
        if (list_.move(ev.isUp() ? -1 : 1, true)) {
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }
    if (ev.isLeft() || ev.isRight()) {
        if (list_.selected <= kLegendNav) {
            adjustItem(ctx, list_.selected, ev.isRight() ? 1 : -1);
        }
        return ModuleResult::Stay;
    }
    if (ev.isSelect()) {
        adjustItem(ctx, list_.selected, 1);
    }
    return ModuleResult::Stay;
}

void SettingsModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const auto& cfg = ctx.config;

    const int16_t startY = ui::Layout::kContentY + 3; // 19
    const int16_t rowH = 19;
    const int16_t gap = 1;
    const int16_t rowW = ui::Layout::kW - 16;

    for (uint16_t v = 0; v < list_.visibleRows; ++v) {
        const uint16_t idx = static_cast<uint16_t>(list_.scrollOffset + v);
        if (idx >= kItemCount) break;
        const bool sel = (idx == list_.selected);
        const bool inv = sel && t.invertSelected;
        const bool confirming = (pendingConfirmIdx_ == idx);
        const ui::Rect r{6, static_cast<int16_t>(startY + v * (rowH + gap)), rowW, rowH};
        const int16_t cy = r.midY();

        if (sel) {
            p.fillRoundRect(r, 5, inv ? t.accent : t.surfaceAlt);
            if (!inv) {
                p.fillRoundRect(static_cast<int16_t>(r.x + 1), static_cast<int16_t>(r.y + 4),
                                2, static_cast<int16_t>(r.h - 8), 1,
                                confirming ? t.warn : t.accentBright);
            }
        }

        const uint16_t lblCol = inv ? t.onAccent : (sel ? t.textPrimary : t.textSecondary);

        switch (idx) {
            case kBrightness: {
                p.drawTextMidLeft("Brightness", static_cast<int16_t>(r.x + 10), cy, lblCol,
                                  sel ? ui::FontRole::Title : ui::FontRole::Body);
                char val[8];
                snprintf(val, sizeof(val), "%u%%", cfg.brightness);
                p.drawTextMidRight(val, static_cast<int16_t>(r.right() - 7), cy,
                                   inv ? t.onAccent : (sel ? t.accentBright : t.textSecondary),
                                   ui::FontRole::Mono);
                ui::drawInlineSlider(p, t, static_cast<int16_t>(r.right() - 94), cy, 52, cfg.brightness, sel);
                break;
            }
            case kDimTimeout: {
                p.drawTextMidLeft("Auto-Dim", static_cast<int16_t>(r.x + 10), cy, lblCol,
                                  sel ? ui::FontRole::Title : ui::FontRole::Body);
                char val[10];
                if (cfg.dimTimeoutSec == 0) snprintf(val, sizeof(val), "Off");
                else snprintf(val, sizeof(val), "%us", cfg.dimTimeoutSec);
                p.drawTextMidRight(val, static_cast<int16_t>(r.right() - 7), cy,
                                   inv ? t.onAccent : (sel ? t.accentBright : t.textSecondary),
                                   ui::FontRole::Mono);
                break;
            }
            case kTheme: {
                p.drawTextMidLeft("Theme", static_cast<int16_t>(r.x + 10), cy, lblCol,
                                  sel ? ui::FontRole::Title : ui::FontRole::Body);
                const int16_t rx = static_cast<int16_t>(r.right() - 7);
                p.drawTextMidRight(t.name, rx, cy,
                                   inv ? t.onAccent : (sel ? t.textPrimary : t.textSecondary),
                                   ui::FontRole::Micro);
                const int16_t tw = p.textWidth(t.name, ui::FontRole::Micro);
                ui::drawColorSwatch(p, static_cast<int16_t>(rx - tw - 8), cy, 3,
                                    inv ? t.onAccent : t.accentBright);
                break;
            }
            case kInterface: {
                p.drawTextMidLeft("Interface", static_cast<int16_t>(r.x + 10), cy, lblCol,
                                  sel ? ui::FontRole::Title : ui::FontRole::Body);
                const uint8_t s = cfg.homeStyle < HomeModel::kStyleCount ? cfg.homeStyle : 0;
                p.drawTextMidRight(HomeModel::kStyleNames[s], static_cast<int16_t>(r.right() - 7), cy,
                                   inv ? t.onAccent : (sel ? t.accentBright : t.textSecondary),
                                   ui::FontRole::Micro);
                break;
            }
            case kHeapHud:
            case kLegendNav: {
                const bool on = (idx == kHeapHud) ? cfg.showHeapHud : cfg.keyLegendNav;
                p.drawTextMidLeft(idx == kHeapHud ? "Heap HUD" : "Legend Nav",
                                  static_cast<int16_t>(r.x + 10), cy, lblCol,
                                  sel ? ui::FontRole::Title : ui::FontRole::Body);
                ui::drawTogglePill(p, t, static_cast<int16_t>(r.right() - 7), cy, on);
                break;
            }
            case kResetDefaults:
            case kReboot:
            case kDeepSleep:
            default: {
                const char* label = (idx == kResetDefaults) ? "Reset Defaults"
                                  : (idx == kReboot) ? "Reboot" : "Deep Sleep";
                const char* idleTag = (idx == kResetDefaults) ? "CLEAR"
                                    : (idx == kReboot) ? "EXEC" : "G0 WAKE";
                p.drawTextMidLeft(label, static_cast<int16_t>(r.x + 10), cy,
                                  confirming ? (inv ? t.onAccent : t.warn) : lblCol,
                                  sel ? ui::FontRole::Title : ui::FontRole::Body);
                if (confirming) {
                    const uint16_t fg = (idx == kDeepSleep) ? t.danger : t.warn;
                    ui::drawBadge(p, t, static_cast<int16_t>(r.right() - 7), cy, "CONFIRM?",
                                  inv ? t.textPrimary : fg, t.bg);
                } else {
                    p.drawTextMidRight(idleTag, static_cast<int16_t>(r.right() - 7), cy,
                                       inv ? t.onAccent : t.textDim, ui::FontRole::Micro);
                }
                break;
            }
        }
    }

    ui::drawScrollbar(p, t, ui::Layout::kW - 6, static_cast<int16_t>(startY + 2), 95,
                      list_.count, list_.visibleRows, list_.scrollOffset);
}

const ui::KeyHint* SettingsModule::footerHints(size_t& outCount) const {
    if (pendingConfirmIdx_ != 0xFFFF) {
        static constexpr ui::KeyHint kConfirm[] = {
            {"Ent", "Confirm"}, {"Esc", "Cancel"}
        };
        outCount = 2;
        return kConfirm;
    }
    static constexpr ui::KeyHint kHints[] = {
        {", /", "Adj"}, {"Ent", "Act"}, {"Esc", "Back"}
    };
    outCount = 3;
    return kHints;
}

} // namespace krax
