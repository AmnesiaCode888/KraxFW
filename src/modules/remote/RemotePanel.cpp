#include "RemoteModule.hpp"
#include <Arduino.h>
#include <cstdio>

namespace krax {

using remote::Page;
using ui::FontRole;

void RemoteModule::releasePending(HidRemote& hid) {
    if (consumerDown_ && hid.sendConsumer(0)) consumerDown_ = false;
    if (buttons_ && hid.sendMouse(0, 0, 0, 0)) buttons_ = 0;
}

void RemoteModule::showPage(AppContext& ctx, Page page) {
    releasePending(ctx.hal.hid);
    releaseDue_ = millis();
    motion_ = {};
    repeatSlot_ = flashSlot_ = 0xff;
    drag_ = false;
    cursors_[uint8_t(page_)] = actionGrid_.selected;
    page_ = page;
    phase_ = Phase::Panel;
    actionGrid_.configure(4, 8, cursors_[uint8_t(page)]);
    ctx.requestDirty(Dirty::All);
}

void RemoteModule::activate(AppContext& ctx, uint8_t slot) {
    auto& hid = ctx.hal.hid;
    if (!hid.isConnected()) return;
    if (actionGrid_.select(slot)) ctx.requestDirty(Dirty::Content);
    if (page_ == Page::Hub) {
        showPage(ctx, remote::hubPages[slot]);
        return;
    }
    if (page_ == Page::Classic) {
        executeAction(ctx, slot);
        return;
    }
    if (page_ == Page::Hack || page_ == Page::Prank) {
        const bool isPrank = (page_ == Page::Prank);
        const auto& tool = (isPrank ? remote::prankTools : remote::hackTools)[slot];
        if (!tool.cmd) {
            if (isPrank) showPage(ctx, Page::Hack);
            else openShow(ctx);
            return;
        }
        startCommand(ctx, tool.cmd, tool.fullscreen, tool.toast, ToastTone::Ok);
        return;
    }
    if (page_ == Page::Pc || page_ == Page::Companion) {
        const bool native = page_ == Page::Pc;
        if (!native && slot == 7) {
            openShow(ctx);
            return;
        }
        const auto key = native ? remote::nativeTools[slot].shortcut(ctx.config.remoteProfile)
                                : remote::pcTools[slot].pc;
        if (!hid.sendKey(key.mods, key.key)) {
            hid.releaseAll();
            ctx.showToastTone("HID send failed", ToastTone::Warn);
            return;
        }
        if (native && slot == 7) ctx.showToast("Check input on PC");
        flashSlot_ = slot;
        flashUntil_ = millis() + 150;
        ctx.requestDirty(Dirty::Content);
        return;
    }
    const auto id = remote::actionId(page_, slot, ctx.config);
    if (!id) {
        ctx.showToast("Press F on a shortcut to pin");
        return;
    }
    const auto& action = remote::lookup(id);
    const auto shortcut = action.shortcut(ctx.config.remoteProfile);
    releasePending(hid);
    if (consumerDown_ || buttons_) {
        ctx.showToastTone("HID busy", ToastTone::Warn);
        return;
    }
    if (id <= 8) {
        consumerDown_ = hid.sendConsumer(shortcut.key);
        releaseDue_ = millis() + 22;
        if (!consumerDown_) {
            ctx.showToastTone("Media unavailable", ToastTone::Warn);
            return;
        }
    } else if (!hid.sendKey(shortcut.mods, shortcut.key)) {
        hid.releaseAll();
        ctx.showToastTone("Key send failed", ToastTone::Warn);
        return;
    } else if (id == remote::actionId(Page::Slides, 0, ctx.config) ||
               id == remote::actionId(Page::Slides, 7, ctx.config)) {
        presenting_ = shortcut.key != HidUsage::Esc;
        slideSeconds_ = 0;
        slideStart_ = millis();
    }
    flashSlot_ = slot;
    flashUntil_ = millis() + 150;
    ctx.requestDirty(Dirty::Content);
}

void RemoteModule::pointerMove(AppContext& ctx, uint32_t now) {
    const auto step = motion_.step(ctx.config.pointerSpeed, now);
    if (!ctx.hal.hid.sendMouse(motion_.x * step, motion_.y * step, 0, buttons_)) {
        motion_ = {};
        ctx.showToastTone("Mouse unavailable", ToastTone::Warn);
    } else if (drag_) {
        releaseDue_ = now + 5000;
    }
}

void RemoteModule::pointerInput(AppContext& ctx, const KeyEvent& ev) {
    const auto now = millis();
    auto& hid = ctx.hal.hid;
    const auto key = remote::lower(ev.ch);
    const bool press = ev.type == KeyEventType::Press;
    if (motion_.input(ev, now)) {
        if (press) pointerMove(ctx, now);
        return;
    }
    if (!ev.isPressOrRepeat()) return;
    if (key == 'q' || key == 'e') {
        if (!hid.sendMouse(0, 0, key == 'q' ? 1 : -1, buttons_))
            ctx.showToastTone("Mouse unavailable", ToastTone::Warn);
        return;
    }
    if (!press) return;
    if (ev.code == KeyCode::Tab) {
        ctx.config.pointerSpeed = (ctx.config.pointerSpeed + 1) % 3;
        ctx.markConfigDirty();
        ctx.requestDirty(Dirty::Content);
        return;
    }
    const uint8_t mask = ev.code == KeyCode::Enter || key == 'g' ? 1 :
                         ev.code == KeyCode::Space ? 2 : key == 'm' ? 4 : 0;
    if (!mask) return;
    releasePending(hid);
    releaseDue_ = now;
    if (drag_) {
        drag_ = false;
        ctx.requestDirty(Dirty::Content);
        return;
    }
    if (buttons_ || !hid.sendMouse(0, 0, 0, mask)) {
        ctx.showToastTone("Mouse unavailable", ToastTone::Warn);
        return;
    }
    buttons_ = mask;
    drag_ = key == 'g';
    releaseDue_ = now + (drag_ ? 5000 : 28);
    if (drag_) ctx.requestDirty(Dirty::Content);
}

namespace {

void drawIcon(ui::BandPainter& p, Page page, int x, int y, uint16_t color) {
    switch (page) {
        case Page::Media:
            p.fillTriangle(x-4,y-6,x-4,y+6,x+6,y,color);
            break;
        case Page::Mouse:
            p.drawRoundRect(x-5,y-7,11,15,5,color);
            p.drawVLine(x,y-4,4,color);
            break;
        case Page::Slides:
            p.drawRoundRect(x-7,y-6,15,10,2,color);
            p.drawVLine(x,y+3,4,color);
            p.drawHLine(x-3,y+6,7,color);
            p.fillTriangle(x-2,y-4,x-2,y+2,x+3,y-1,color);
            break;
        case Page::Web:
            p.drawCircle(x,y,7,color);
            p.drawRoundRect(x-3,y-7,7,15,3,color);
            p.drawHLine(x-7,y,15,color);
            break;
        case Page::Edit:
            p.drawRoundRect(x-6,y-6,10,11,2,color);
            p.drawRoundRect(x-3,y-3,10,11,2,color);
            break;
        case Page::Desktop:
            p.drawRoundRect(x-7,y-6,15,13,2,color);
            p.drawHLine(x-7,y-2,15,color);
            p.drawVLine(x-1,y-2,9,color);
            break;
        case Page::Classic:
            ui::drawCategoryIcon(p, Category::Remote, x, y, color, 1);
            break;
        case Page::Favorites:
            p.fillCircle(x-3,y-2,4,color);
            p.fillCircle(x+3,y-2,4,color);
            p.fillTriangle(x-6,y,x+6,y,x,y+7,color);
            break;
        case Page::Hack:
            p.drawRoundRect(x-7,y-6,15,13,2,color);
            p.drawLine(x-4,y-2,x-1,y,color);
            p.drawLine(x-1,y,x-4,y+2,color);
            p.drawHLine(x+1,y+3,4,color);
            break;
        default: break;
    }
}

void drawMouse(ui::BandPainter& p, const ui::Theme& t, const AppConfig& cfg, bool drag) {
    p.fillRoundRect(6,21,89,96,7,t.surface);
    p.drawTextMidCentered(remote::speeds[cfg.pointerSpeed],50,34,t.textPrimary,FontRole::Title);
    for (int i = 0; i < 3; ++i)
        p.fillRoundRect(20+i*21,45,18,3,1,i <= cfg.pointerSpeed ? t.accentBright : t.divider);
    for (int i = 0; i < 4; ++i) {
        const int x = i == 0 ? 50 : 50 + (i-2)*24;
        const int y = i == 0 ? 68 : 92;
        p.fillRoundRect(x-10,y-10,21,21,4,t.surfaceHi);
        const char key[2] = {"WASD"[i],0};
        p.drawTextMidCentered(key,x,y,t.accentBright,FontRole::Title);
    }
    const char* labels[] = {"Left click", "Right click", "Middle", "Scroll", drag ? "Release" : "Drag"};
    constexpr const char* keys[] = {"Enter","Space","M","Q / E","G"};
    for (int i = 0; i < 5; ++i) {
        p.drawTextMidLeft(keys[i],105,32+i*18,t.textSecondary,FontRole::Micro);
        p.drawTextMidRight(labels[i],232,32+i*18,i == 4 && drag ? t.warn : t.textPrimary,FontRole::Body);
    }
}

} // namespace

void RemoteModule::renderPanel(AppContext& ctx, ui::BandPainter& p) const {
    const auto& cfg = ctx.config;
    const auto& t = ctx.getTheme(cfg);
    if (page_ == Page::Mouse) {
        drawMouse(p, t, cfg, drag_);
        return;
    }
    const bool hub = page_ == Page::Hub;
    const bool pc = page_ == Page::Pc;
    const bool companion = page_ == Page::Companion;
    const bool classic = page_ == Page::Classic;
    const bool hack = page_ == Page::Hack;
    const bool prank = page_ == Page::Prank;
    p.drawTextMidLeft(hub ? "Controls" : remote::titles[uint8_t(page_)], 8, 25, t.textPrimary, FontRole::Title);
    if (page_ == Page::Slides && presenting_) {
        char timer[16];
        snprintf(timer, sizeof(timer), "%02lu:%02lu", static_cast<unsigned long>(slideSeconds_/60),
                 static_cast<unsigned long>(slideSeconds_%60));
        p.drawTextMidCentered(timer, 120, 25, t.accentBright, FontRole::Mono);
    }
    if (classic || companion || hack || prank) {
        const char* right = companion ? "Run KraxDesk.exe"
                          : (hack || prank) ? (prank ? "2/2 · Win US" : "1/2 · Win US")
                          : "Windows";
        p.drawTextMidRight(right, 232, 25, (hack || prank) ? t.ok : t.textSecondary, FontRole::Micro);
    } else {
        p.drawTextMidRight("O  Profile", 194, 25, t.textSecondary, FontRole::Micro);
        p.drawTextMidRight(remote::profiles[cfg.remoteProfile], 232, 25, t.accentBright, FontRole::Title);
    }
    if (page_ == Page::Favorites) {
        bool empty = true;
        for (int i = 0; i < 8; ++i) if (remote::actionId(page_, i, cfg)) empty = false;
        if (empty) {
            drawIcon(p, page_, 120, 53, t.accentBright);
            p.drawTextMidCentered("Pin up to 8 shortcuts",120,78,t.textPrimary,FontRole::Title);
            p.drawTextMidCentered("Select an action and press F",120,98,t.textSecondary,FontRole::Micro);
            return;
        }
    }
    constexpr const char* labels[] = {"Media","Mouse","Slides","Web","Edit","Desk","Classic","Hack"};
    for (uint8_t i = 0; i < 8; ++i) {
        const int x = 6 + (i%4)*58, y = 35 + (i/4)*44;
        if (!p.intersects(y,40)) continue;
        const bool active = actionGrid_.selected == i;
        const auto color = active ? t.onAccent : t.textPrimary;
        const auto sub = active ? t.onAccent : t.textSecondary;
        p.fillRoundRect(x, y, 54, 40, 6, active ? t.accent : t.surface);
        if (i == flashSlot_) p.fillRoundRect(x+16, y+5, 22, 2, 1, color);
        const char number[2] = {char('1'+i),0};
        p.drawTextMidLeft(number,x+5,y+8,sub,FontRole::Micro);
        if (hub) {
            drawIcon(p,remote::hubPages[i],x+27,y+13,active ? color : t.accentBright);
            p.drawTextMidCentered(labels[i],x+27,y+30,color,FontRole::Title);
            continue;
        }
        if (hack || prank) {
            const auto& tool = (prank ? remote::prankTools : remote::hackTools)[i];
            const char* subLabel = active && macro_ != MacroKind::None ? "Running" : tool.label;
            p.drawTextMidCentered(tool.name,x+27,y+17,color,FontRole::Title);
            p.drawTextMidCentered(subLabel,x+27,y+31,sub,FontRole::Micro);
            continue;
        }
        const uint8_t id = remote::actionId(page_,i,cfg);
        if (!classic && !pc && !companion && !id) {
            p.drawTextMidCentered("Empty",x+27,y+21,sub,FontRole::Micro);
            continue;
        }
        const auto& action = pc ? remote::nativeTools[i] : companion ? remote::pcTools[i] :
                             classic ? remote::classic[i] : remote::lookup(id);
        if (remote::pinned(cfg,id)) p.fillCircle(x+46,y+8,2,active ? color : t.accentBright);
        const char* label = active && macro_ != MacroKind::None ? "Running" : action.shortcut(cfg.remoteProfile).label;
        p.drawTextMidCentered(action.name,x+27,y+17,color,FontRole::Title);
        p.drawTextMidCentered(label,x+27,y+31,sub,FontRole::Micro);
    }
}

} // namespace krax
