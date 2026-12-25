#include "IrRemoteModule.hpp"
#include "core/HwReq.hpp"
#include "hal/BoardPins.hpp"
#include <Arduino.h>
#include <cstdio>

namespace krax {
namespace {
using ui::FontRole;
using Mode = ir::Sweep::Mode;

const char* modeName(Mode mode) {
    if (mode == Mode::OffOnly) return "Off only";
    if (mode == Mode::Fallback) return "Power x4";
    return "All brands";
}

// Unified 8-slot deck layout (TV/PROJ/AC/AUD/LED/FAN):
// Row 0: [0] POWER (hero), [1] OFF, [2] ON
// Row 1: [3..7] 5 context actions for the selected device class
constexpr uint8_t kTvSlotKey[8] = {0, 6, 7, 1, 2, 3, 4, 5};

struct SlotRect {
    int16_t x, y, w, h;
};
constexpr SlotRect kTvRects[8] = {
    {6,   35, 135, 32}, // 0: POWER hero (flush with cols 0..2)
    {144, 35, 43,  32}, // 1: OFF (flush with col 3)
    {190, 35, 43,  32}, // 2: ON (flush with col 4)
    {6,   71, 43,  43}, // 3: Vol+
    {52,  71, 43,  43}, // 4: Vol-
    {98,  71, 43,  43}, // 5: Mute
    {144, 71, 43,  43}, // 6: CH+
    {190, 71, 43,  43}, // 7: CH-
};
} // namespace

void IrRemoteModule::onEnter(AppContext& ctx) {
    if (!tx_.begin(BoardPins::kIrTx)) ctx.showToastTone("IR init failed", ToastTone::Err);
    if (isTvDeck()) {
        allBrands_ = true;
        brand_ = 0;
        boost_ = true;
        grid_.configure(4, 8, 0); // Start ready on Hero POWER in ALL MAX mode
    }
    ctx.requestDirty(Dirty::All);
}

void IrRemoteModule::onExit(AppContext&) {
    sweep_.running = false;
    burst_.running = false;
    devBurst_.running = false;
    tx_.end();
}

const ir::Profile& IrRemoteModule::profile() const {
    if (tool_ == Tool::Led) return ir::kLed;
    if (brand_ < ir::kTvCount) return ir::kTv[brand_];
    if (brand_ == ir::kTvCount) return ir::kPhilips;
    return ir::kLed;
}

const char* IrRemoteModule::screenTitle() const {
    switch (tool_) {
        case Tool::Sweep: return "TV Off";
        case Tool::Tv:
        case Tool::Legacy: return ir::deviceTitle(kind_);
        case Tool::Led: return "LED strip";
        case Tool::Custom: return "Custom IR";
        default: return "IR control";
    }
}

bool IrRemoteModule::statusContext(const AppContext& ctx, char* out, size_t n, uint16_t& color) const {
    const auto& t = ctx.getTheme(ctx.config);
    color = tx_.isReady() ? t.accentBright : t.danger;
    if (!tx_.isReady()) snprintf(out, n, "NO IR");
    else if (tool_ == Tool::Sweep) snprintf(out, n, "%s", modeName(sweep_.mode));
    else if (tool_ == Tool::Custom || tool_ == Tool::Led)
        snprintf(out, n, "%u kHz", tool_ == Tool::Led ? 38 : custom_.carrierKhz());
    else if (isAllMode()) {
        color = boost_ ? t.ok : t.accentBright;
        snprintf(out, n, boost_ ? "ALL MAX" : "ALL STD");
    } else {
        color = boost_ ? t.ok : t.accentBright;
        snprintf(out, n, "%s%s", ir::deviceBrandName(kind_, brand_), boost_ ? "+" : "");
    }
    return true;
}

void IrRemoteModule::onTick(AppContext& ctx, uint32_t now) {
    if (devBurst_.due(now)) {
        const auto code = devBurst_.at(devBurst_.sent);
        if (code.command != 0xFF) {
            const bool pwr = (devBurst_.slot <= 2);
            const uint8_t frames = (boost_ && pwr) ? 2 : 1;
            if (!tx_.send(code, frames, boost_)) {
                devBurst_.running = false;
                failed_ = true;
                ctx.showToastTone("IR send failed", ToastTone::Err);
                ctx.requestDirty(Dirty::Content | Dirty::Footer);
                return;
            }
        }
        devBurst_.delivered(millis());
        if (!devBurst_.running) {
            char msg[32];
            const char* lbl = ir::kSlotLabels[static_cast<uint8_t>(devBurst_.kind)][devBurst_.slot];
            snprintf(msg, sizeof(msg), "%s %s (%u)", ir::deviceShortName(devBurst_.kind),
                     lbl, static_cast<unsigned>(devBurst_.sent));
            ctx.showToastTone(msg, ToastTone::Ok);
        }
        ctx.requestDirty(Dirty::Content | Dirty::Footer);
        return;
    }
    if (burst_.due(now)) {
        const uint8_t idx = burst_.sent;
        const auto code = burst_.at(idx);
        const bool powerKey = (burst_.key == 0 || burst_.key == 7);
        const uint8_t frames = (boost_ && powerKey && idx <= ir::kTvCount) ? 3 : 1;
        if (!tx_.send(code, frames, boost_)) {
            burst_.running = false;
            failed_ = true;
            ctx.showToastTone("IR send failed", ToastTone::Err);
        } else {
            burst_.delivered(millis());
            if (!burst_.running) {
                char msg[32];
                snprintf(msg, sizeof(msg), "%s sent (%u)",
                         burst_.key == 0 ? "POWER" : ir::kKeys[burst_.key],
                         static_cast<unsigned>(burst_.sent));
                ctx.showToastTone(msg, ToastTone::Ok);
            }
        }
        ctx.requestDirty(Dirty::Content | Dirty::Footer);
        return;
    }
    if (!sweep_.due(now)) return;
    const uint8_t idx = sweep_.sent;
    const uint8_t frames = (boost_ && idx <= ir::kTvCount) ? 3 : 1;
    if (!tx_.send(sweep_.at(idx), frames, boost_)) {
        sweep_.running = false;
        failed_ = true;
        ctx.showToastTone("IR send failed", ToastTone::Err);
    } else {
        sweep_.delivered(millis());
        if (!sweep_.running) {
            char msg[32];
            snprintf(msg, sizeof(msg), "OFF sent (%u)", static_cast<unsigned>(sweep_.sent));
            ctx.showToastTone(msg, ToastTone::Ok);
        }
    }
    ctx.requestDirty(Dirty::Content | Dirty::Footer);
}

void IrRemoteModule::moveTv(int dx, int dy) {
    uint8_t s = grid_.selected;
    if (dx != 0) {
        s = static_cast<uint8_t>((s + dx + 8) % 8);
    } else if (dy > 0) {
        if (s == 0) s = 3;
        else if (s == 1) s = 6;
        else if (s == 2) s = 7;
        else if (s <= 5) s = 0;
        else if (s == 6) s = 1;
        else s = 2;
    } else if (dy < 0) {
        if (s <= 2) s = (s == 0) ? 4 : (s == 1 ? 6 : 7);
        else if (s <= 5) s = 0;
        else if (s == 6) s = 1;
        else s = 2;
    }
    grid_.select(s);
}

void IrRemoteModule::triggerTvSlot(AppContext& ctx, uint8_t slot) {
    if (slot >= 8) return;
    grid_.select(slot);
    const uint8_t kindIdx = static_cast<uint8_t>(kind_);
    const char* slotLabel = ir::kSlotLabels[kindIdx][slot];

    if (isAllMode()) {
        failed_ = false;
        if (kind_ == ir::DeviceKind::Tv) {
            const uint8_t irKey = kTvSlotKey[slot];
            if (slot == 1) {
                // Safe all-brands OFF sweep: discrete Off for Big 4 + other Power codes
                sweep_.mode = Mode::All;
                sweep_.start(millis());
            } else {
                burst_.start(irKey, millis(), boost_ ? 2 : 1);
            }
        } else {
            devBurst_.start(kind_, slot, millis());
        }
        ctx.requestDirty(Dirty::Content | Dirty::Footer);
        return;
    }

    const auto code = ir::deviceSlotCode(kind_, brand_, slot);
    if (code.command == 0xFF) {
        ctx.showToastTone("No discrete code", ToastTone::Warn);
        return;
    }
    const bool pwr = (slot <= 2);
    const uint8_t frames = !boost_ ? 1 : (pwr ? 3 : 1);
    const bool isSony = (code.protocol == ir::Protocol::Sony || code.protocol == ir::Protocol::Sony15);
    if (tx_.send(code, frames, boost_)) {
        char msg[32];
        snprintf(msg, sizeof(msg), "%s %s x%u", slotLabel, ir::deviceBrandName(kind_, brand_),
                 static_cast<unsigned>(isSony ? 3 : frames));
        ctx.showToastTone(msg, ToastTone::Ok);
    } else {
        ctx.showToastTone("IR send failed", ToastTone::Err);
    }
    ctx.requestDirty(Dirty::Content);
}

void IrRemoteModule::edit(const KeyEvent& e) {
    if (e.isUp() || e.isDown() || e.code == KeyCode::Tab) {
        field_ = (field_ + (e.isUp() ? 2 : 1)) % 3;
        return;
    }
    const int delta = e.isLeft() ? -1 : e.isRight() ? 1 : 0;
    if (!field_) {
        custom_.protocol = static_cast<ir::Protocol>((static_cast<int>(custom_.protocol) + delta + 7) % 7);
        custom_.address &= custom_.maxAddress();
        custom_.command &= custom_.maxCommand();
        return;
    }
    int value = field_ == 1 ? custom_.address : custom_.command;
    if (e.code == KeyCode::Back && e.rawByte != 0xFE) {
        value >>= 4;
    } else if (e.code == KeyCode::Char) {
        if (e.ch >= '0' && e.ch <= '9') value = value * 16 + (e.ch - '0');
        else if (e.ch >= 'a' && e.ch <= 'f') value = value * 16 + (e.ch - 'a' + 10);
        else if (e.ch >= 'A' && e.ch <= 'F') value = value * 16 + (e.ch - 'A' + 10);
    }
    if (field_ == 1) custom_.address = (value + delta) & custom_.maxAddress();
    else custom_.command = (value + delta) & custom_.maxCommand();
}

ModuleResult IrRemoteModule::onInput(AppContext& ctx, const KeyEvent& e) {
    if (!e.isPressOrRepeat()) return ModuleResult::Stay;
    if (sweep_.running || burst_.running || devBurst_.running) {
        if (e.isBack() || (e.isSelect() && e.type == KeyEventType::Press)) {
            sweep_.running = false;
            burst_.running = false;
            devBurst_.running = false;
            ctx.requestDirty(Dirty::Content | Dirty::Footer);
        }
        return ModuleResult::Stay;
    }
    if (e.isBack()) {
        // In Custom editor, Backspace (not Esc/Fn+` or BtnG0) deletes a hex nibble.
        if (tool_ == Tool::Custom && field_ != 0 && e.rawByte != 0xFE && !(e.mods & KeyMod::Fn)) {
            edit(e);
            ctx.requestDirty(Dirty::Content);
            return ModuleResult::Stay;
        }
        return ModuleResult::Exit;
    }
    if (!tx_.isReady()) {
        if (e.isSelect() && e.type == KeyEventType::Press) {
            if (tx_.begin(BoardPins::kIrTx)) ctx.showToastTone("IR ready", ToastTone::Ok);
            else ctx.showToastTone("IR still missing", ToastTone::Err);
            ctx.requestDirty(Dirty::All);
        }
        return ModuleResult::Stay;
    }
    // A held launch key must never send a command or restart a finished sweep.
    if (e.type == KeyEventType::Repeat && !(e.isLeft() || e.isRight() || e.isUp() || e.isDown()))
        return ModuleResult::Stay;

    if (tool_ == Tool::Sweep) {
        if (e.isSelect() && tx_.isReady()) {
            failed_ = false;
            sweep_.start(millis());
        } else if (e.code == KeyCode::Tab || e.isLeft() || e.isRight()) {
            const int next = (static_cast<int>(sweep_.mode) + (e.isLeft() ? 2 : 1)) % 3;
            sweep_ = {};
            sweep_.mode = static_cast<Mode>(next);
            failed_ = false;
        }
        ctx.requestDirty(Dirty::All);
        return ModuleResult::Stay;
    }

    if (isTvDeck()) {
        if (e.code == KeyCode::Char && e.ch >= '1' && e.ch <= '8') {
            triggerTvSlot(ctx, static_cast<uint8_t>(e.ch - '1'));
            return ModuleResult::Stay;
        }
        if (e.code == KeyCode::Space) {
            // Instant Turbo POWER from anywhere in TV Control
            triggerTvSlot(ctx, 0);
            return ModuleResult::Stay;
        }
        if (e.code == KeyCode::Char && (e.ch == 'r' || e.ch == 'R')) {
            boost_ = !boost_;
            ctx.showToastTone(boost_ ? "TX MAX (multi-frame)" : "TX STD (fast x1)", ToastTone::Info);
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            return ModuleResult::Stay;
        }
        if (e.code == KeyCode::Char && (e.ch == 'd' || e.ch == 'D' || e.ch == 'e' || e.ch == 'E' || e.ch == 'q' || e.ch == 'Q')) {
            const int step = (e.ch == 'q' || e.ch == 'Q') ? -1 : 1;
            const int next = (static_cast<int>(kind_) + step + ir::kDeviceKindCount) % ir::kDeviceKindCount;
            kind_ = static_cast<ir::DeviceKind>(next);
            allBrands_ = true;
            brand_ = 0;
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content | Dirty::Footer);
            return ModuleResult::Stay;
        }
        if (e.code == KeyCode::Tab) {
            const uint8_t singleCount = ir::deviceProfileCount(kind_);
            if (allBrands_) {
                allBrands_ = false;
                brand_ = 0;
            } else if (brand_ + 1 < singleCount) {
                ++brand_;
            } else {
                allBrands_ = true;
                brand_ = 0;
            }
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            return ModuleResult::Stay;
        }
        if (e.isSelect()) {
            triggerTvSlot(ctx, grid_.selected);
            return ModuleResult::Stay;
        }
        if (e.isLeft() || e.isRight() || e.isUp() || e.isDown()) {
            moveTv(e.isRight() - e.isLeft(), e.isDown() - e.isUp());
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    ir::Code code = custom_;
    const char* label = "Custom";
    if (tool_ == Tool::Custom) {
        if (!e.isSelect()) {
            edit(e);
            ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
            return ModuleResult::Stay;
        }
    } else {
        const bool direct = e.code == KeyCode::Char && e.ch >= '1' && e.ch <= '8';
        if (direct) {
            grid_.select(e.ch - '1');
        } else if (!e.isSelect()) {
            grid_.move(e.isRight() - e.isLeft(), e.isDown() - e.isUp());
            ctx.requestDirty(Dirty::Content);
            return ModuleResult::Stay;
        }
        ctx.requestDirty(Dirty::Content);
        code = profile().key(grid_.selected);
        label = ir::kLedKeys[grid_.selected];
    }
    if (tx_.send(code, 1)) {
        char msg[30];
        snprintf(msg, sizeof(msg), "TX %s  %04X / %02X", label, code.address, code.command);
        ctx.showToastTone(msg, ToastTone::Ok);
    } else ctx.showToastTone("IR send failed", ToastTone::Err);
    return ModuleResult::Stay;
}

void IrRemoteModule::renderSweep(ui::BandPainter& p, const ui::Theme& t) const {
    const auto& s = sweep_;
    const bool done = s.sent == s.count();
    const char* action = !tx_.isReady() ? "IR unavailable" : failed_ ? "Retry" :
        s.running ? "Stop" : done ? "Send again" : s.sent ? "Restart" :
        s.mode == Mode::Fallback ? "Send Power" : "Turn off";
    char line[48];
    if (s.sent) {
        const auto code = s.at(s.sent - 1);
        const char* brand = s.sent <= ir::kTvCount ? ir::kTv[s.sent - 1].brand : ir::name(code.protocol);
        snprintf(line, sizeof(line), "%s  %s  %04X / %02X",
                 s.running ? "TX" : done ? "Sent" : "Stopped", brand, code.address, code.command);
    } else snprintf(line, sizeof(line), "Aim IR at the TV");
    p.drawTextMidLeft(line, 9, 29, t.textPrimary, FontRole::Body);
    snprintf(line, sizeof(line), "%u / %u", s.sent, s.count());
    p.drawTextMidRight(line, 231, 29, t.accentBright, FontRole::Mono);
    p.fillRoundRect(9, 42, 222, 4, 2, t.surfaceHi);
    if (s.sent) p.fillRect(9, 42, 222 * s.sent / s.count(), 4, t.accentBright);
    p.fillRoundRect(8, 54, 224, 36, 9, t.accent);
    p.drawArc(32, 72, 8, 6, 300, 240, t.onAccent);
    p.fillRect(31, 62, 2, 10, t.onAccent);
    p.drawTextMidCentered(action, 120, 72, t.onAccent, FontRole::Title);
    p.drawTextMidRight("Ent", 222, 72, t.onAccent, FontRole::Micro);
    const bool off = s.mode == Mode::OffOnly;
    p.drawTextMidCentered(off ? "Samsung / LG / Sony / Toshiba" :
                         s.mode == Mode::Fallback ? "Power toggles the four TV brands" :
                         "Includes Power. May turn TVs on.", 120, 106,
                         off ? t.textSecondary : t.warn, FontRole::Body);
}

void IrRemoteModule::renderTv(ui::BandPainter& p, const ui::Theme& t) const {
    const uint8_t kindIdx = static_cast<uint8_t>(kind_);
    const auto* labels = ir::kSlotLabels[kindIdx];
    char info[40];
    if (burst_.running || sweep_.running || devBurst_.running) {
        const uint8_t sent = devBurst_.running ? devBurst_.sent : (burst_.running ? burst_.sent : sweep_.sent);
        const uint8_t total = devBurst_.running ? devBurst_.total : (burst_.running ? burst_.count() : sweep_.count());
        const ir::Code cur = devBurst_.running ? devBurst_.at(sent) : (burst_.running ? burst_.at(sent) : sweep_.at(sent));
        const char* act = sweep_.running ? "OFF" :
                          devBurst_.running ? ir::kSlotLabels[static_cast<uint8_t>(devBurst_.kind)][devBurst_.slot] :
                          (burst_.key == 0 ? "PWR" : ir::kKeys[burst_.key]);
        snprintf(info, sizeof(info), "TX %s  %u/%u", act, static_cast<unsigned>(sent + 1),
                 static_cast<unsigned>(total));
        p.drawTextMidLeft(info, 8, 25, sweep_.running ? t.warn : t.ok, FontRole::Micro);
        snprintf(info, sizeof(info), "%s %02X", ir::name(cur.protocol), cur.command);
        p.drawTextMidRight(info, 232, 25, t.accentBright, FontRole::Mono);
        p.fillRoundRect(6, 30, 228, 3, 1, t.surfaceHi);
        p.fillRect(6, 30, 228 * (sent + 1) / (total ? total : 1), 3, sweep_.running ? t.warn : t.ok);
    } else if (p.intersects(19, 14)) {
        // Compact 6-device pill strip (228 px wide total)
        constexpr int16_t kPillW = 36;
        constexpr int16_t kPillGap = 2;
        for (uint8_t k = 0; k < ir::kDeviceKindCount; ++k) {
            const int16_t x = 6 + k * (kPillW + kPillGap);
            const bool active = (k == kindIdx);
            p.fillRoundRect(x, 20, kPillW, 13, 3, active ? t.accent : t.surface);
            p.drawTextMidCentered(ir::deviceShortName(static_cast<ir::DeviceKind>(k)),
                                  x + kPillW / 2, 26, active ? t.onAccent : t.textSecondary, FontRole::Micro);
        }
    }

    // Slot 0: Hero POWER button (high-contrast white text on crimson in ALL themes incl. Light)
    {
        const auto& r = kTvRects[0];
        if (p.intersects(r.y, r.h)) {
            const bool active = grid_.selected == 0;
            const bool txPwr = (burst_.running && burst_.key == 0) || (devBurst_.running && devBurst_.slot == 0);
            const uint16_t onDanger = t.textPrimary;
            const uint16_t fill = (active || txPwr) ? t.danger : t.surface;
            const uint16_t ink = (active || txPwr) ? onDanger : t.textPrimary;
            const uint16_t accentInk = (active || txPwr) ? onDanger : t.danger;
            p.fillRoundRect(r.x, r.y, r.w, r.h, 6, fill);
            p.drawTextMidLeft("1", r.x + 6, r.y + 8, accentInk, FontRole::Mono);
            p.drawArc(r.x + 26, r.y + 16, 7, 5, 300, 240, accentInk);
            p.fillRect(r.x + 25, r.y + 7, 2, 9, accentInk);
            if (txPwr) {
                // Live IR transmit wave pulse beside power glyph
                const uint8_t s = devBurst_.running ? devBurst_.sent : burst_.sent;
                p.drawArc(r.x + 36, r.y + 16, static_cast<int16_t>(4 + (s & 1u) * 2),
                          static_cast<int16_t>(3 + (s & 1u) * 2), 315.0f, 45.0f, onDanger);
            }
            p.drawTextMidCentered(txPwr ? "STOP" : labels[0], r.x + 76, r.y + 16, ink, FontRole::Title);
            p.drawTextMidRight(boost_ ? "MAX" : "STD", r.x + r.w - 7, r.y + 16, accentInk, FontRole::Micro);
        }
    }

    // Slots 1..7: context-specific actions for the selected device class
    for (uint8_t i = 1; i < 8; ++i) {
        const auto& r = kTvRects[i];
        if (!p.intersects(r.y, r.h)) continue;
        const bool active = grid_.selected == i;
        const bool txOff = (i == 1 && sweep_.running);
        const bool txThis = txOff || (burst_.running && burst_.key == kTvSlotKey[i]) ||
                            (devBurst_.running && devBurst_.slot == i);
        const uint16_t fill = txOff ? t.warn : (active || txThis) ? t.accent : t.surface;
        const uint16_t ink = txOff ? t.bg : ((active || txThis) ? t.onAccent : t.textPrimary);
        const uint16_t numInk = txOff ? t.bg : ((active || txThis) ? t.onAccent : t.textDim);
        p.fillRoundRect(r.x, r.y, r.w, r.h, 6, fill);
        const char number[] = {static_cast<char>('1' + i), 0};
        p.drawTextMidLeft(number, r.x + 5, r.y + 8, numInk, FontRole::Mono);
        p.drawTextMidCentered(txOff ? "STOP" : labels[i], r.x + r.w / 2, r.y + (i <= 2 ? 20 : 25),
                              ink, FontRole::Body);
    }
}

void IrRemoteModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);
    if (!tx_.isReady()) {
        ui::drawHardwareCard(p, t, hwSpecFor(HwKind::IrTx), "ERROR");
        return;
    }
    if (tool_ == Tool::Sweep) return renderSweep(p, t);
    if (isTvDeck()) return renderTv(p, t);
    if (tool_ == Tool::Custom) {
        char addr[8], cmd[8];
        snprintf(addr, sizeof(addr), "0x%04X", custom_.address);
        snprintf(cmd, sizeof(cmd), "0x%02X", custom_.command);
        const char* fields[] = {"Protocol", "Address", "Command"};
        const char* values[] = {ir::name(custom_.protocol), addr, cmd};
        for (int i = 0; i < 3; ++i) {
            const int y = 20 + i * 27;
            const auto ink = field_ == i ? t.onAccent : t.textPrimary;
            if (!p.intersects(y, 24)) continue;
            p.fillRoundRect(6, y, 228, 24, 6, field_ == i ? t.accent : t.surface);
            p.drawTextMidLeft(fields[i], 15, y + 12, ink, FontRole::Title);
            p.drawTextMidRight(values[i], 223, y + 12, ink, FontRole::Mono);
        }
        p.drawTextMidCentered("Tab  Field     ← →  Edit     0-F  Hex", 120, 110, t.textSecondary, FontRole::Body);
        return;
    }
    const auto& prof = profile();
    const auto labels = ir::kLedKeys;
    char info[36];
    const auto code = prof.key(grid_.selected);
    snprintf(info, sizeof(info), "%s   %u kHz", ir::name(code.protocol), code.carrierKhz());
    p.drawTextMidLeft(info, 8, 27, t.textSecondary, FontRole::Micro);
    snprintf(info, sizeof(info), "%02X / %02X", code.address, code.command);
    p.drawTextMidRight(info, 232, 27, t.accentBright, FontRole::Mono);
    for (uint8_t i = 0; i < grid_.count; ++i) {
        const int x = 6 + (i % 4) * 58, y = 38 + (i / 4) * 42;
        if (!p.intersects(y, 38)) continue;
        const bool active = grid_.selected == i;
        p.fillRoundRect(x, y, 54, 38, 6, active ? t.accent : t.surface);
        const char number[] = {static_cast<char>('1' + i), 0};
        p.drawTextMidLeft(number, x + 6, y + 8, active ? t.onAccent : t.textDim, FontRole::Mono);
        if (i >= 2 && i <= 5) {
            constexpr uint16_t kSwatches[4] = {
                ui::rgb565(0xEF, 0x44, 0x44), ui::rgb565(0x22, 0xC5, 0x5E),
                ui::rgb565(0x3B, 0x82, 0xF6), ui::rgb565(0xF8, 0xFA, 0xFC)
            };
            p.fillCircle(x + 45, y + 9, 4, active ? t.onAccent : t.surfaceHi);
            p.fillCircle(x + 45, y + 9, 3, kSwatches[i - 2]);
        }
        p.drawTextMidCentered(labels[i], x + 27, y + 25, active ? t.onAccent : t.textPrimary, FontRole::Body);
    }
}

const ui::KeyHint* IrRemoteModule::footerHints(size_t& count) const {
    static constexpr ui::KeyHint retry[] = {{"Ent", "Retry"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint sweep[] = {{"Ent", "Start"}, {"Tab", "Mode"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint stop[] = {{"Esc", "Stop"}, {"Ent", "Stop"}};
    static constexpr ui::KeyHint tvAll[] = {{"1-8", "ALL"}, {"D", "Type"}, {"Tab", "Brand"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint tvBrand[] = {{"1-8", "Send"}, {"D", "Type"}, {"Tab", "Brand"}, {"Esc", "Back"}};
    static constexpr ui::KeyHint single[] = {{"Ent", "Send"}, {"Esc", "Back"}};
    count = 2;
    if (!tx_.isReady()) return retry;
    if (sweep_.running || burst_.running || devBurst_.running) return stop;
    if (tool_ == Tool::Custom || tool_ == Tool::Led) return single;
    if (tool_ == Tool::Sweep) { count = 3; return sweep; }
    count = 4;
    return isAllMode() ? tvAll : tvBrand;
}

} // namespace krax
