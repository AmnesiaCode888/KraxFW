#include "SettingsModule.hpp"
#include "core/HomeModel.hpp"
#include "services/ServiceHub.hpp"
#include "ui/Theme.hpp"
#include <cstdio>

namespace krax {

namespace {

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

struct SettingsCtx {
    ServiceHub* svc = nullptr;
    ui::UiHost* host = nullptr;
    SettingsModule* self = nullptr;
    char buf[24]{};
};

static SettingsCtx s_ctx{};

void readBrightness(const void*, ui::FormRowState& out) {
    const auto& cfg = s_ctx.svc->config;
    snprintf(s_ctx.buf, sizeof(s_ctx.buf), "%u%%", cfg.brightness);
    out.value = s_ctx.buf;
    out.percent = cfg.brightness;
}

void adjBrightness(void*, int8_t dir, bool repeat) {
    const int8_t step = repeat ? static_cast<int8_t>(dir * 5) : dir;
    s_ctx.svc->settings.adjustBrightness(step);
    s_ctx.host->markConfigDirty();
}

void readDim(const void*, ui::FormRowState& out) {
    const uint16_t sec = s_ctx.svc->config.dimTimeoutSec;
    if (sec == 0) snprintf(s_ctx.buf, sizeof(s_ctx.buf), "Off");
    else snprintf(s_ctx.buf, sizeof(s_ctx.buf), "%us", sec);
    out.value = s_ctx.buf;
}

void adjDim(void*, int8_t dir, bool) {
    s_ctx.svc->settings.stepDimTimeout(dir);
    s_ctx.host->markConfigDirty();
}

void readTheme(const void*, ui::FormRowState& out) {
    const auto& cfg = s_ctx.svc->config;
    const auto& t = ui::themeByIndex(cfg.themeIndex);
    snprintf(s_ctx.buf, sizeof(s_ctx.buf), "%s %u/%u", t.name,
             static_cast<unsigned>(cfg.themeIndex + 1),
             static_cast<unsigned>(ui::kThemeCount));
    out.value = s_ctx.buf;
    out.hasSwatch = true;
    out.swatchColor = t.accentBright;
}

void adjTheme(void*, int8_t dir, bool) {
    const uint8_t idx = s_ctx.svc->settings.stepTheme(dir);
    s_ctx.host->applyTheme(idx);
    s_ctx.host->markConfigDirty();
}

void readInterface(const void*, ui::FormRowState& out) {
    const uint8_t s = s_ctx.svc->config.homeStyle < HomeModel::kStyleCount
        ? s_ctx.svc->config.homeStyle : 0;
    out.value = HomeModel::kStyleNames[s];
    out.valueColor = s_ctx.host->theme().accentBright;
}

void adjInterface(void*, int8_t dir, bool) {
    s_ctx.svc->settings.stepHomeStyle(dir);
    s_ctx.host->markConfigDirty();
}

void readHeapHud(const void*, ui::FormRowState& out) {
    out.toggled = s_ctx.svc->config.showHeapHud;
}

void adjHeapHud(void*, int8_t dir, bool) {
    s_ctx.svc->settings.setHeapHud(dir > 0);
    s_ctx.host->markConfigDirty();
    s_ctx.host->invalidate(Dirty::StatusBar);
}

void selHeapHud(void*, ui::UiHost& host) {
    s_ctx.svc->settings.toggleHeapHud();
    host.markConfigDirty();
    host.invalidate(Dirty::StatusBar);
}

void readLegendNav(const void*, ui::FormRowState& out) {
    out.toggled = s_ctx.svc->config.keyLegendNav;
}

void adjLegendNav(void*, int8_t dir, bool) {
    s_ctx.svc->settings.setLegendNav(dir > 0);
    s_ctx.host->markConfigDirty();
}

void selLegendNav(void*, ui::UiHost& host) {
    s_ctx.svc->settings.toggleLegendNav();
    host.markConfigDirty();
}

void readReset(const void*, ui::FormRowState& out) { out.tag = "CLEAR"; }
void selReset(void*, ui::UiHost& host) {
    s_ctx.svc->settings.resetDefaults();
    host.applyTheme(s_ctx.svc->config.themeIndex);
    host.toast("Defaults restored", ToastTone::Ok);
}

void readReboot(const void*, ui::FormRowState& out) { out.tag = "EXEC"; }
void selReboot(void*, ui::UiHost&) {
    s_ctx.svc->settings.reboot();
}

void readSleep(const void*, ui::FormRowState& out) { out.tag = "G0 WAKE"; }
void selSleep(void*, ui::UiHost&) {
    s_ctx.svc->settings.deepSleep();
}

void openPickerFromRow(void*, ui::UiHost& host) {
    if (s_ctx.self) {
        ui::InputAction fake{};
        fake.kind = ui::ActionKind::Action;
        fake.pressed = true;
        s_ctx.self->onAction(host, fake);
    }
}

const ui::FormRowDef kRows[] = {
    {kBrightness,    ui::FormRowKind::Slider,        "Brightness",     readBrightness, adjBrightness, nullptr,           0},
    {kDimTimeout,    ui::FormRowKind::Value,         "Auto-Dim",       readDim,        adjDim,        nullptr,           0},
    {kTheme,         ui::FormRowKind::Value,         "Theme",          readTheme,      adjTheme,      openPickerFromRow, 0},
    {kInterface,     ui::FormRowKind::Value,         "Interface",      readInterface,  adjInterface,  nullptr,           0},
    {kHeapHud,       ui::FormRowKind::Toggle,        "Heap HUD",       readHeapHud,    adjHeapHud,    selHeapHud,        0},
    {kLegendNav,     ui::FormRowKind::Toggle,        "Legend Nav",     readLegendNav,  adjLegendNav,  selLegendNav,      0},
    {kResetDefaults, ui::FormRowKind::ConfirmAction, "Reset Defaults", readReset,      nullptr,       selReset,          0},
    {kReboot,        ui::FormRowKind::ConfirmAction, "Reboot",         readReboot,     nullptr,       selReboot,         0},
    {kDeepSleep,     ui::FormRowKind::ConfirmAction, "Deep Sleep",     readSleep,      nullptr,       selSleep,          0},
};

} // namespace

void SettingsModule::onMount(ui::UiHost& host) {
    host_ = &host;
    s_ctx.svc = &host.services();
    s_ctx.host = &host;
    s_ctx.self = this;
    themePicker_ = false;
    savedThemeIdx_ = host.services().config.themeIndex;
    form_.configure(kRows, sizeof(kRows) / sizeof(kRows[0]), host.profile().visibleRows, 0);
    host.invalidate(Dirty::All);
}

void SettingsModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    if (form_.advance(nowMs)) host.invalidate(Dirty::Content);
}

void SettingsModule::openThemePicker(ui::UiHost& host) {
    savedThemeIdx_ = host.services().config.themeIndex;
    themePicker_ = true;
    host.clearConfirm();
    host.invalidate(Dirty::All);
}

bool SettingsModule::statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const {
    if (!themePicker_) return false;
    outColor = host.theme().accentBright;
    snprintf(out, maxLen, "%u/%u",
             static_cast<unsigned>(host.services().config.themeIndex + 1),
             static_cast<unsigned>(ui::kThemeCount));
    return true;
}

ui::ScreenResult SettingsModule::handleThemePicker(ui::UiHost& host, const ui::InputAction& action) {
    const uint8_t count = static_cast<uint8_t>(ui::kThemeCount);
    constexpr uint8_t kCols = 3;
    auto& cfg = host.services().config;

    if (action.isBack()) {
        cfg.themeIndex = savedThemeIdx_;
        host.applyTheme(savedThemeIdx_);
        themePicker_ = false;
        host.toast("Reverted", ToastTone::Info);
        host.invalidate(Dirty::All);
        return ui::ScreenResult::Stay;
    }
    if (action.isSelect() && action.isPress()) {
        themePicker_ = false;
        host.markConfigDirty();
        host.toast(ui::themeByIndex(cfg.themeIndex).name, ToastTone::Ok);
        host.invalidate(Dirty::All);
        return ui::ScreenResult::Stay;
    }
    if (action.isShortcut() && action.index < count) {
        cfg.themeIndex = action.index;
        host.applyTheme(cfg.themeIndex);
        host.invalidate(Dirty::All);
        return ui::ScreenResult::Stay;
    }

    int32_t cur = static_cast<int32_t>(cfg.themeIndex);
    bool moved = false;
    if (action.isRight() || action.isAction()) {
        cur = (cur + 1) % count;
        moved = true;
    } else if (action.isLeft()) {
        cur = (cur + count - 1) % count;
        moved = true;
    } else if (action.isDown()) {
        cur = (cur + kCols < count) ? (cur + kCols) : (cur % kCols);
        moved = true;
    } else if (action.isUp()) {
        if (cur >= kCols) {
            cur -= kCols;
        } else {
            const int32_t rows = (count + kCols - 1) / kCols;
            int32_t target = (rows - 1) * kCols + cur;
            while (target >= count) target -= kCols;
            cur = target;
        }
        moved = true;
    }
    if (moved) {
        cfg.themeIndex = static_cast<uint8_t>(cur);
        host.applyTheme(cfg.themeIndex);
        host.invalidate(Dirty::All);
    }
    return ui::ScreenResult::Stay;
}

ui::ScreenResult SettingsModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    host_ = &host;
    s_ctx.svc = &host.services();
    s_ctx.host = &host;
    s_ctx.self = this;

    if (themePicker_) {
        return handleThemePicker(host, action);
    }
    if (action.isAction() && action.isPress()) {
        openThemePicker(host);
        return ui::ScreenResult::Stay;
    }

    bool back = false;
    form_.handleAction(host, &s_ctx, action, back);
    return back ? ui::ScreenResult::Pop : ui::ScreenResult::Stay;
}

void SettingsModule::drawThemePicker(const ui::UiHost& host, ui::BandPainter& p) const {
    const auto& cur = host.theme();
    const auto& cfg = host.services().config;
    const auto& panel = host.profile().panelRect();
    constexpr uint8_t kCols = 3;
    constexpr uint8_t kRows = 4;
    constexpr int16_t kGapX = 4;
    constexpr int16_t kGapY = 3;
    const int16_t tileW = static_cast<int16_t>((panel.w - kGapX * (kCols - 1)) / kCols);
    const int16_t tileH = static_cast<int16_t>((panel.h - kGapY * (kRows - 1)) / kRows);

    for (uint8_t i = 0; i < ui::kThemeCount && i < kCols * kRows; ++i) {
        const auto& th = ui::kThemes[i];
        const uint8_t col = static_cast<uint8_t>(i % kCols);
        const uint8_t row = static_cast<uint8_t>(i / kCols);
        const ui::Rect r{
            static_cast<int16_t>(panel.x + col * (tileW + kGapX)),
            static_cast<int16_t>(panel.y + row * (tileH + kGapY)),
            tileW,
            tileH,
        };
        if (!p.intersects(r.y, r.h)) continue;

        const bool sel = (i == cfg.themeIndex);
        p.fillRoundRect(r, 6, sel ? cur.accentBright : th.surface);
        const ui::Rect inner = r.inset(1, 1);
        p.fillRoundRect(inner, 4, th.surface);
        p.fillRoundRect(static_cast<int16_t>(inner.x + 3), static_cast<int16_t>(inner.y + 3),
                        6, static_cast<int16_t>(inner.h - 6), 2, th.bg);
        p.fillRoundRect(static_cast<int16_t>(inner.x + 5), static_cast<int16_t>(inner.y + 5),
                        6, static_cast<int16_t>(inner.h - 10), 2, th.accent);
        p.drawTextEllipsized(th.name, static_cast<int16_t>(inner.x + 15), inner.midY(),
                             static_cast<int16_t>(inner.w - 18),
                             sel ? th.accentBright : th.textPrimary,
                             sel ? ui::FontRole::Title : ui::FontRole::Micro);
    }
}

void SettingsModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    s_ctx.svc = const_cast<ServiceHub*>(&host.services());
    s_ctx.host = const_cast<ui::UiHost*>(&host);
    s_ctx.self = this;
    if (themePicker_) {
        drawThemePicker(host, p);
        return;
    }
    form_.draw(p, host, &s_ctx);
}

const ui::KeyHint* SettingsModule::footerHints(size_t& outCount) const {
    if (themePicker_) {
        static constexpr ui::KeyHint kPicker[] = {{"←→↑↓", "Try"}, {"Ent", "Keep"}, {"Esc", "Revert"}};
        outCount = 3;
        return kPicker;
    }
    if (host_) {
        if (host_->activeConfirmId() != 0xFFFF) {
            return form_.footerHints(*host_, outCount);
        }
        const auto* row = form_.currentRow();
        if (row && row->id == kTheme) {
            static constexpr ui::KeyHint kThemes[] = {{"←→", "Try"}, {"Ent", "Palette"}, {"Esc", "Back"}};
            outCount = 3;
            return kThemes;
        }
        if (row && row->id < kHeapHud) {
            static constexpr ui::KeyHint kHints[] = {{"←→", "Adj"}, {"Tab", "Themes"}, {"Esc", "Back"}};
            outCount = 3;
            return kHints;
        }
        return form_.footerHints(*host_, outCount);
    }
    static constexpr ui::KeyHint kFallback[] = {{"←→", "Adj"}, {"Tab", "Themes"}, {"Esc", "Back"}};
    outCount = 3;
    return kFallback;
}

} // namespace krax
