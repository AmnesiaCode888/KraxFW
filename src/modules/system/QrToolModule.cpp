#include "QrToolModule.hpp"
#include "ui/Layout.hpp"
#include <cstdio>
#include <cstring>

namespace krax {

namespace {
constexpr const char* kDefaultUrl = "https://kraxfw.local";
constexpr const char* kHelloText = "Hello from Cardputer-Adv!";

constexpr int16_t kQrBoxX = 6;
constexpr int16_t kQrBoxY = ui::Layout::kContentY + 5;
constexpr int16_t kQrBoxSize = 96;
constexpr int16_t kQrBoxRad = 6;
constexpr int16_t kQrMinQuietPx = 4;

constexpr int16_t kInfoX = kQrBoxX + kQrBoxSize + 12;
constexpr int16_t kInfoW = ui::Layout::kW - kInfoX - 14;

void drawEditor(ui::BandPainter& p, const ui::Theme& t, const char* text, unsigned limit) {
    using ui::FontRole;
    const ui::Rect field{6, 43, 228, 30};
    char count[12];
    snprintf(count, sizeof(count), "%u/%u", static_cast<unsigned>(strlen(text)), limit);
    ui::drawCard(p, t, {6, 20, 228, 20});
    p.drawTextMidLeft("QR text", 14, 30, t.textPrimary, FontRole::Title);
    ui::drawBadge(p, t, 226, 30, count, t.accentBright, t.surfaceHi);
    if (p.intersects(field.y, field.h)) {
        ui::drawCard(p, t, field);
        p.drawRoundRect(field, 6, t.accentBright);
        const char* tail = text;
        while (*tail && p.textWidth(tail, FontRole::Mono) > field.w - 20) ++tail;
        p.drawTextMidLeft(tail, 14, field.midY(), t.textPrimary, FontRole::Mono);
        p.fillRect(15 + p.textWidth(tail, FontRole::Mono), field.midY() - 6, 2, 12, t.accentBright);
    }
    ui::drawCard(p, t, {6, 76, 228, 42});
    p.drawTextMidLeft("Preview", 14, 87, t.textSecondary, FontRole::Micro);
    p.drawTextEllipsized(*text ? text : "(empty)", 14, 104, 212, t.textPrimary, FontRole::Body);
}
} // namespace

void QrToolModule::onEnter(AppContext& ctx) {
    preset_ = 0;
    prevNonWifiPreset_ = 0;
    editing_ = false;
    editInput_.clear();

    if (customText_[0] == '\0') {
        snprintf(customText_, sizeof(customText_), "%s", kDefaultUrl);
    }

    loadWifiPreset(ctx);
    regenerate();
    ctx.requestDirty(Dirty::All);
}

void QrToolModule::loadWifiPreset(AppContext& ctx) {
    hasWifi_ = false;
    wifiPayload_[0] = '\0';

    const auto res = ctx.hal.wifiCreds.load();
    if (!res.ok() || res.value.count == 0) return;

    const auto& cred = res.value.entries[0];
    if (cred.ssid[0] == '\0') return;

    auto appendEscaped = [](char* dst, size_t maxLen, size_t& pos, const char* src) -> bool {
        for (size_t i = 0; src[i] != '\0'; ++i) {
            const char c = src[i];
            const bool needEsc = (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"');
            if (pos + (needEsc ? 2u : 1u) >= maxLen) return false;
            if (needEsc) dst[pos++] = '\\';
            dst[pos++] = c;
        }
        dst[pos] = '\0';
        return true;
    };

    size_t pos = 0;
    bool ok = false;
    if (cred.password[0] != '\0') {
        const int h = snprintf(wifiPayload_, sizeof(wifiPayload_), "WIFI:T:WPA;S:");
        if (h > 0 && static_cast<size_t>(h) < sizeof(wifiPayload_)) {
            pos = static_cast<size_t>(h);
            ok = appendEscaped(wifiPayload_, sizeof(wifiPayload_), pos, cred.ssid);
            if (ok && pos + 3 < sizeof(wifiPayload_)) {
                memcpy(wifiPayload_ + pos, ";P:", 3);
                pos += 3;
                ok = appendEscaped(wifiPayload_, sizeof(wifiPayload_), pos, cred.password);
            } else ok = false;
            if (ok && pos + 2 < sizeof(wifiPayload_)) {
                memcpy(wifiPayload_ + pos, ";;", 3);
                pos += 2;
            } else ok = false;
        }
    } else {
        const int h = snprintf(wifiPayload_, sizeof(wifiPayload_), "WIFI:T:nopass;S:");
        if (h > 0 && static_cast<size_t>(h) < sizeof(wifiPayload_)) {
            pos = static_cast<size_t>(h);
            ok = appendEscaped(wifiPayload_, sizeof(wifiPayload_), pos, cred.ssid);
            if (ok && pos + 2 < sizeof(wifiPayload_)) {
                memcpy(wifiPayload_ + pos, ";;", 3);
                pos += 2;
            } else ok = false;
        }
    }
    if (ok) {
        hasWifi_ = true;
    } else {
        wifiPayload_[0] = '\0';
    }
}

const char* QrToolModule::activePayload() const {
    switch (preset_) {
        case 0:  return kDefaultUrl;
        case 1:  return hasWifi_ ? wifiPayload_ : "";
        case 2:  return kHelloText;
        default: return customText_;
    }
}

const char* QrToolModule::presetTitle() const {
    switch (preset_) {
        case 0:  return "KraxFW URL";
        case 1:  return "Saved WiFi";
        case 2:  return "Hello World";
        default: return "Custom";
    }
}

void QrToolModule::regenerate() {
    const char* data = activePayload();
    if (!data || data[0] == '\0') {
        qrStatus_ = QrStatus::Empty;
        qr_ = QRCode{};
        return;
    }

    for (uint8_t ver = 1; ver <= kMaxQrVersion; ++ver) {
        if (lgfx_qrcode_getBufferSize(ver) > kQrBufSize) break;
        memset(qrBuf_, 0, sizeof(qrBuf_));
        QRCode candidate{};
        if (lgfx_qrcode_initText(&candidate, qrBuf_, ver, ECC_LOW, data) == 0) {
            qr_ = candidate;
            qrStatus_ = QrStatus::Ok;
            return;
        }
    }

    qr_ = QRCode{};
    qrStatus_ = QrStatus::TooLong;
}

void QrToolModule::beginEdit() {
    editInput_.set(activePayload());
    editing_ = true;
}

ModuleResult QrToolModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (editing_) {
        if (ev.type == KeyEventType::Press && ev.code == KeyCode::Tab) {
            editInput_.clear();
            ctx.requestDirty(Dirty::Content);
            return ModuleResult::Stay;
        }
        const TextEditAction act = editInput_.handleKey(ev, true);
        if (act == TextEditAction::Changed) {
            ctx.requestDirty(Dirty::Content);
        } else if (act == TextEditAction::Cancel) {
            editing_ = false;
            ctx.requestDirty(Dirty::All);
        } else if (act == TextEditAction::Submit) {
            const uint8_t n = editInput_.length();
            memcpy(customText_, editInput_.c_str(), n);
            customText_[n] = '\0';
            preset_ = 3; // Switch to Custom preset
            prevNonWifiPreset_ = 3;
            editing_ = false;
            regenerate();
            if (qrStatus_ == QrStatus::Ok) {
                ctx.showToastTone("QR updated", ToastTone::Ok);
            } else if (qrStatus_ == QrStatus::TooLong) {
                ctx.showToastTone("Text too long for v4", ToastTone::Warn);
            } else {
                ctx.showToastTone("Text is empty", ToastTone::Warn);
            }
            ctx.requestDirty(Dirty::All);
        }
        return ModuleResult::Stay;
    }

    if (ev.isBack()) return ModuleResult::Exit;
    if (!ev.isPressOrRepeat()) return ModuleResult::Stay;

    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '4') {
        preset_ = ev.ch - '1';
        if (preset_ == 1) loadWifiPreset(ctx);
        else prevNonWifiPreset_ = preset_;
        regenerate();
        ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        return ModuleResult::Stay;
    }
    if (ev.isLeft()) {
        preset_ = static_cast<uint8_t>((preset_ + kPresetCount - 1u) % kPresetCount);
        if (preset_ != 1) prevNonWifiPreset_ = preset_;
        else loadWifiPreset(ctx);
        regenerate();
        ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        return ModuleResult::Stay;
    }

    if (ev.isRight()) {
        preset_ = static_cast<uint8_t>((preset_ + 1u) % kPresetCount);
        if (preset_ != 1) prevNonWifiPreset_ = preset_;
        else loadWifiPreset(ctx);
        regenerate();
        ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        return ModuleResult::Stay;
    }

    if (ev.code == KeyCode::Tab) {
        if (preset_ == 1) {
            preset_ = prevNonWifiPreset_;
        } else {
            prevNonWifiPreset_ = preset_;
            preset_ = 1;
            loadWifiPreset(ctx);
        }
        regenerate();
        ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        return ModuleResult::Stay;
    }

    if (ev.type == KeyEventType::Press && ev.isSelect()) {
        beginEdit();
        ctx.requestDirty(Dirty::All);
        return ModuleResult::Stay;
    }

    return ModuleResult::Stay;
}

void QrToolModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    const auto& t = ctx.getTheme(ctx.config);

    if (editing_) {
        drawEditor(p, t, editInput_.c_str(), kTextMaxLen);
        return;
    }
    const ui::Rect qrBox{kQrBoxX, kQrBoxY, kQrBoxSize, kQrBoxSize};
    p.fillRoundRect(qrBox, kQrBoxRad, t.qrPaper());

    if (qrStatus_ == QrStatus::Ok && qr_.size > 0) {
        const int16_t avail = static_cast<int16_t>(kQrBoxSize - kQrMinQuietPx * 2);
        const int16_t modPx = static_cast<int16_t>(avail / qr_.size);
        if (modPx >= 1) {
            const int16_t drawnSize = static_cast<int16_t>(qr_.size * modPx);
            const int16_t ox = static_cast<int16_t>(kQrBoxX + (kQrBoxSize - drawnSize) / 2);
            const int16_t oy = static_cast<int16_t>(kQrBoxY + (kQrBoxSize - drawnSize) / 2);

            for (uint_fast8_t my = 0; my < qr_.size; ++my) {
                const int16_t py = static_cast<int16_t>(oy + my * modPx);
                if (!p.intersects(py, modPx)) continue;
                for (uint_fast8_t mx = 0; mx < qr_.size; ++mx) {
                    if (lgfx_qrcode_getModule(&qr_, mx, my)) {
                        const int16_t px = static_cast<int16_t>(ox + mx * modPx);
                        p.fillRect(px, py, modPx, modPx, t.qrInk());
                    }
                }
            }
        }
    } else {
        const char* msg = (qrStatus_ == QrStatus::TooLong) ? "Too long" : (preset_ == 1 ? "No WiFi" : "No data");
        p.drawTextMidCentered(msg, qrBox.midX(), static_cast<int16_t>(qrBox.midY() - 5),
                              t.qrInk(), ui::FontRole::Title);
        p.drawTextMidCentered(preset_ == 1 ? "Save in WiFi" : "Press Ent", qrBox.midX(),
                              static_cast<int16_t>(qrBox.midY() + 8), t.qrInk(),
                              ui::FontRole::Micro);
    }

    ui::drawCard(p, t, {106, 21, 128, 96});
    p.drawTextEllipsized(presetTitle(), kInfoX, 34, kInfoW, t.textPrimary, ui::FontRole::Title);
    const char* preview = preset_ == 1 && hasWifi_ ? "WiFi QR" : activePayload();
    for (int row = 0; row < 3 && *preview; ++row) {
        char line[24]{};
        size_t n = 0;
        while (preview[n] && n + 1 < sizeof(line)) {
            line[n] = preview[n];
            if (p.textWidth(line, ui::FontRole::Mono) > kInfoW) break;
            ++n;
        }
        line[n] = 0;
        p.drawTextEllipsized(row == 2 ? preview : line, kInfoX, 50 + row * 13,
                             kInfoW, t.textSecondary, ui::FontRole::Mono);
        preview += n;
    }

    // QR version / ECC metadata line
    char meta[28]{};
    if (qrStatus_ == QrStatus::Ok && qr_.size > 0) {
        snprintf(meta, sizeof(meta), "v%u · %ux%u · ECC L",
                 static_cast<unsigned>(qr_.version),
                 static_cast<unsigned>(qr_.size),
                 static_cast<unsigned>(qr_.size));
    } else if (qrStatus_ == QrStatus::TooLong) {
        snprintf(meta, sizeof(meta), "Max v%u (33x33)", static_cast<unsigned>(kMaxQrVersion));
    } else {
        snprintf(meta, sizeof(meta), "Empty payload");
    }
    p.drawTextEllipsized(meta, kInfoX, static_cast<int16_t>(ui::Layout::kContentY + 74),
                         kInfoW, t.textDim, ui::FontRole::Micro);

    const bool ready = qrStatus_ == QrStatus::Ok;
    ui::drawBadge(p, t, 226, 106, ready ? "READY" : qrStatus_ == QrStatus::TooLong ? "LIMIT" : "EMPTY",
                  ready ? t.ok : t.warn, t.surfaceHi);
    char idxStr[8]{};
    snprintf(idxStr, sizeof(idxStr), "%u/%u",
             static_cast<unsigned>(preset_ + 1u), static_cast<unsigned>(kPresetCount));
    p.drawTextMidLeft(idxStr, kInfoX, 106, t.textSecondary, ui::FontRole::Mono);
}

bool QrToolModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    if (!out || maxLen == 0) return false;
    const auto& t = ctx.getTheme(ctx.config);
    if (editing_) {
        snprintf(out, maxLen, "EDIT");
        outColor = t.accentBright;
        return true;
    }
    if (preset_ == 1) {
        snprintf(out, maxLen, "WIFI");
        outColor = hasWifi_ ? t.ok : t.warn;
        return true;
    }
    snprintf(out, maxLen, (preset_ == 0) ? "URL" : "TXT");
    outColor = t.accentBright;
    return true;
}

const ui::KeyHint* QrToolModule::footerHints(size_t& outCount) const {
    if (editing_) {
        static constexpr ui::KeyHint kEditHints[] = {
            {"Tab", "Clear"}, {"Ent", "Save"}, {"Esc", "Cancel"},
        };
        outCount = 3;
        return kEditHints;
    }
    static constexpr ui::KeyHint kViewHints[] = {
        {"←→", "Preset"},
        {"Ent", "Edit"},
        {"Esc", "Back"},
    };
    outCount = 3;
    return kViewHints;
}

} // namespace krax
