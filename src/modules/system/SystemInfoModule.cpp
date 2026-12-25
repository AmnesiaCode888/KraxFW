#include "SystemInfoModule.hpp"
#include "BoardConfig.hpp"
#include "ui/Layout.hpp"
#include <cstdio>

namespace krax {

void SystemInfoModule::onEnter(AppContext& ctx) {
    snap_ = captureMemorySnapshot();
    tab_ = 0;
    lastRefreshMs_ = millis();
    ctx.requestDirty(Dirty::Content | Dirty::Footer);
}

void SystemInfoModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if ((nowMs - lastRefreshMs_) >= 1000u) {
        lastRefreshMs_ = nowMs;
        snap_ = captureMemorySnapshot();
        ctx.requestDirty(Dirty::Content);
    }
}

ModuleResult SystemInfoModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (ev.isBack()) return ModuleResult::Exit;
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '3') {
        const uint8_t next = static_cast<uint8_t>(ev.ch - '1');
        if (next != tab_) {
            tab_ = next;
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    if (ev.isLeft() || ev.isUp()) {
        tab_ = static_cast<uint8_t>((tab_ + kTabCount - 1u) % kTabCount);
        ctx.requestDirty(Dirty::Content);
    } else if (ev.isRight() || ev.isDown() || ev.code == KeyCode::Tab) {
        tab_ = static_cast<uint8_t>((tab_ + 1u) % kTabCount);
        ctx.requestDirty(Dirty::Content);
    }
    return ModuleResult::Stay;
}

void SystemInfoModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    const auto& hw = ctx.hal.probes;

    static constexpr const char* kTabs[kTabCount] = {"1 Core", "2 Memory", "3 Hardware"};
    if (p.intersects(20, 19)) {
        for (uint8_t i = 0; i < kTabCount; ++i) {
            const ui::Rect tab{static_cast<int16_t>(6 + i * 77), 20, 74, 19};
            const bool active = i == tab_;
            p.fillRoundRect(tab, 6, active ? t.accent : t.surface);
            p.drawTextMidCentered(kTabs[i], tab.midX(), tab.midY(),
                                  active ? t.onAccent : t.textSecondary, ui::FontRole::Body);
        }
    }
    const ui::Rect card{6, 42, 228, 76};
    ui::drawCard(p, t, card);
    char val[32];

    if (tab_ == 0) {
        const auto& load = currentLoadStats();
        snprintf(val, sizeof(val), "%s v%s", FirmwareInfo::kName, FirmwareInfo::kVersion);
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 11, card.w - 22, "Firmware", val, t.accentBright);

        snprintf(val, sizeof(val), "%s r%u · %luMHz", snap_.chipModel, snap_.chipRevision,
                 static_cast<unsigned long>(snap_.cpuFreqMhz));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 26, card.w - 22, "Chip", val, t.textPrimary);

        const uint16_t cpuCol = load.cpuPct >= 80 ? t.danger : (load.cpuPct >= 50 ? t.warn : t.ok);
        const uint32_t busyTenths = (load.loopBusyUs + 50u) / 100u;
        snprintf(val, sizeof(val), "%u%% · %lu.%lums",
                 static_cast<unsigned>(load.cpuPct),
                 static_cast<unsigned long>(busyTenths / 10u),
                 static_cast<unsigned long>(busyTenths % 10u));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 42, card.w - 22, "CPU Load", val, cpuCol);
        ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 51),
                                   static_cast<int16_t>(card.w - 22), 4}, load.cpuPct, cpuCol);

        snprintf(val, sizeof(val), "%lu s%s", static_cast<unsigned long>(snap_.uptimeSec),
                 load.vmActive ? " · VM ON" : "");
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 64, card.w - 22, "Uptime", val, t.textSecondary);
        return;
    }

    if (tab_ == 1) {
        const uint8_t heapUsedPct = snap_.totalHeap > 0
            ? static_cast<uint8_t>(((snap_.totalHeap - snap_.freeHeap) * 100u) / snap_.totalHeap)
            : 0;
        snprintf(val, sizeof(val), "%luK free", static_cast<unsigned long>(snap_.freeHeap / 1024u));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 11, card.w - 22, "Heap", val, t.ok);
        ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 20),
                                   static_cast<int16_t>(card.w - 22), 4}, heapUsedPct, t.ok);

        const uint32_t appCap = snap_.sketchUsed + snap_.sketchFree;
        const uint8_t appPct = appCap > 0
            ? static_cast<uint8_t>((snap_.sketchUsed * 100u) / appCap)
            : 0;
        snprintf(val, sizeof(val), "%luK / %luK",
                 static_cast<unsigned long>(snap_.sketchUsed / 1024u),
                 static_cast<unsigned long>(appCap / 1024u));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 34, card.w - 22, "App0", val, t.accentBright);
        ui::drawProgressBar(p, t, {static_cast<int16_t>(card.x + 11), static_cast<int16_t>(card.y + 43),
                                   static_cast<int16_t>(card.w - 22), 4}, appPct, t.accentBright);

        snprintf(val, sizeof(val), "%luK · blk %luK",
                 static_cast<unsigned long>(snap_.minFreeHeap / 1024u),
                 static_cast<unsigned long>(snap_.maxAllocBlock / 1024u));
        ui::drawKeyValueRow(p, t, card.x + 11, card.y + 58, card.w - 22, "Min / Max", val, t.textSecondary);
        return;
    }

    // Tab 2: Hardware probe status rows
    snprintf(val, sizeof(val), hw.tca8418 ? "OK · 0x34" : "MISSING");
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 15, card.w - 22, "TCA8418 KB", val,
                        hw.tca8418 ? t.ok : t.danger);

    snprintf(val, sizeof(val), hw.bmi270 ? "OK · ID %02X" : "MISSING", hw.bmi270ChipId);
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 32, card.w - 22, "BMI270 IMU", val,
                        hw.bmi270 ? t.ok : t.warn);

    snprintf(val, sizeof(val), hw.es8311 ? "OK · ID %02X" : "MISSING", hw.es8311ChipId);
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 49, card.w - 22, "ES8311 Audio", val,
                        hw.es8311 ? t.ok : t.warn);

    snprintf(val, sizeof(val), snap_.psramSize ? "%lu KB" : "None (S3FN8)",
             static_cast<unsigned long>(snap_.psramSize / 1024u));
    ui::drawKeyValueRow(p, t, card.x + 11, card.y + 64, card.w - 22, "PSRAM", val, t.textDim);
}

const ui::KeyHint* SystemInfoModule::footerHints(size_t& outCount) const {
    static constexpr ui::KeyHint kHints[] = {{"1-3", "Tab"}, {"Tab", "Next"}, {"Esc", "Back"}};
    outCount = 3;
    return kHints;
}

} // namespace krax
