#include "WifiApModule.hpp"
#include "core/AnimMath.hpp"
#include "services/ServiceHub.hpp"
#include <cstdio>
#include <cstring>

namespace krax {

namespace {

constexpr uint32_t kAnimStepMs = 240;

struct WifiApCtx {
    WifiApModule* self = nullptr;
    ui::UiHost* host = nullptr;
    uint8_t* count = nullptr;
    uint8_t* channel = nullptr;
    char buf[36]{};
};

static WifiApCtx s_ctx{};

void onNameCommit(void* rawCtx, const char* text) {
    auto* c = static_cast<WifiApCtx*>(rawCtx);
    if (!c || !c->self || !c->host) return;
    if (text && text[0]) {
        c->self->setBaseName(text);
        c->host->services().wifiSpoof.setBaseName(text);
        c->host->toast("SSID saved", ToastTone::Ok);
    }
}

void onNamePreview(void* rawCtx, const char* text, char* out, size_t maxLen) {
    auto* c = static_cast<WifiApCtx*>(rawCtx);
    const uint8_t n = (c && c->count) ? *c->count : 1;
    WifiSpoofService::previewName(text, n, out, maxLen);
}

void readCount(const void*, ui::FormRowState& out) {
    const uint8_t n = s_ctx.self->count();
    snprintf(s_ctx.buf, sizeof(s_ctx.buf), "%u AP", static_cast<unsigned>(n));
    out.value = s_ctx.buf;
    out.percent = static_cast<uint8_t>((static_cast<uint16_t>(n) * 100u) / WifiSpoofService::kMaxCount);
}

void adjCount(void*, int8_t dir, bool repeat) {
    const int8_t step = repeat ? static_cast<int8_t>(dir * 5) : dir;
    int16_t next = static_cast<int16_t>(*s_ctx.count) + step;
    if (next < 1) next = 1;
    if (next > WifiSpoofService::kMaxCount) next = WifiSpoofService::kMaxCount;
    *s_ctx.count = static_cast<uint8_t>(next);
    s_ctx.host->services().wifiSpoof.setCount(*s_ctx.count);
}

void readChannel(const void*, ui::FormRowState& out) {
    const uint8_t ch = s_ctx.self->channel();
    snprintf(s_ctx.buf, sizeof(s_ctx.buf), "CH %u", static_cast<unsigned>(ch));
    out.value = s_ctx.buf;
    out.hasChannelStrip = true;
    out.channel = ch;
    out.maxChannel = WifiSpoofService::kMaxChannel;
}

void adjChannel(void*, int8_t dir, bool) {
    int16_t next = static_cast<int16_t>(*s_ctx.channel) + dir;
    if (next < 1) next = WifiSpoofService::kMaxChannel;
    if (next > WifiSpoofService::kMaxChannel) next = 1;
    *s_ctx.channel = static_cast<uint8_t>(next);
    s_ctx.host->services().wifiSpoof.setChannel(*s_ctx.channel);
}

void readName(const void*, ui::FormRowState& out) {
    out.value = s_ctx.self->baseName();
}

void adjName(void*, int8_t dir, bool) {
    char tmp[33]{};
    snprintf(tmp, sizeof(tmp), "%s", s_ctx.self->baseName());
    WifiSpoofService::cyclePreset(tmp, sizeof(tmp), dir);
    s_ctx.self->setBaseName(tmp);
    s_ctx.host->services().wifiSpoof.setBaseName(tmp);
}

void selName(void*, ui::UiHost& host) {
    s_ctx.self->openNameEditor(host);
}

void selStart(void*, ui::UiHost& host) {
    s_ctx.self->toggleRun(host);
}

const ui::FormRowDef kRows[] = {
    {0, ui::FormRowKind::Slider,    "Networks",       readCount,   adjCount,   nullptr,  0},
    {1, ui::FormRowKind::Value,     "Channel",        readChannel, adjChannel, nullptr,  0},
    {2, ui::FormRowKind::TextField, "SSID Name",      readName,    adjName,    selName,  0},
    {3, ui::FormRowKind::Cta,       "Start Broadcast",nullptr,     nullptr,    selStart, 0},
};

} // namespace

void WifiApModule::setBaseName(const char* name) {
    if (!name || !name[0]) return;
    strncpy(baseName_, name, sizeof(baseName_) - 1);
    baseName_[sizeof(baseName_) - 1] = '\0';
}

void WifiApModule::openNameEditor(ui::UiHost& host) {
    s_ctx.self = this;
    s_ctx.host = &host;
    s_ctx.count = &count_;
    s_ctx.channel = &channel_;
    ui::TextEditorRequest req{};
    req.title = "Base SSID";
    req.initial = baseName_;
    req.maxLen = WifiSpoofService::kMaxSsidLen;
    req.ctx = &s_ctx;
    req.onCommit = onNameCommit;
    req.onPreview = onNamePreview;
    host.openTextEditor(req);
}

bool WifiApModule::toggleRun(ui::UiHost& host) {
    auto& svc = host.services().wifiSpoof;
    if (running_) {
        svc.stop(host.services().net.isOnlineMode());
        host.services().net.suspendAutoConnect(false);
        running_ = false;
        mode_ = Mode::Config;
        host.toast("Broadcast stopped", ToastTone::Info);
        host.invalidate(Dirty::All);
        return false;
    }
    host.services().net.suspendAutoConnect(true);
    if (!svc.start(baseName_, count_, channel_)) {
        host.services().net.suspendAutoConnect(false);
        host.toast("WiFi start failed", ToastTone::Err);
        host.invalidate(Dirty::Footer);
        return false;
    }
    running_ = true;
    mode_ = Mode::Run;
    txStartMs_ = host.nowMs();
    lastAnimMs_ = txStartMs_;
    host.toast("Broadcasting", ToastTone::Ok);
    host.invalidate(Dirty::All);
    return true;
}

void WifiApModule::onMount(ui::UiHost& host) {
    host_ = &host;
    mode_ = Mode::Config;
    running_ = false;
    s_ctx.self = this;
    s_ctx.host = &host;
    s_ctx.count = &count_;
    s_ctx.channel = &channel_;
    form_.configure(kRows, sizeof(kRows) / sizeof(kRows[0]), 4, 3);
    host.invalidate(Dirty::All);
}

void WifiApModule::onUnmount(ui::UiHost& host) {
    host.services().wifiSpoof.stop(host.services().net.isOnlineMode());
    if (running_) host.services().net.suspendAutoConnect(false);
    running_ = false;
    mode_ = Mode::Config;
}

void WifiApModule::onTick(ui::UiHost& host, uint32_t nowMs) {
    if (mode_ != Mode::Run) return;
    if ((nowMs - lastAnimMs_) >= kAnimStepMs) {
        lastAnimMs_ = nowMs;
        host.invalidate(Dirty::Content);
    }
}

int8_t WifiApModule::scanRailPhase(uint32_t nowMs) const {
    if (mode_ != Mode::Run) return -1;
    return pingPongPhase(nowMs - txStartMs_);
}

bool WifiApModule::statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const {
    if (mode_ == Mode::Run) {
        outColor = host.theme().ok;
        snprintf(out, maxLen, "LIVE %u", static_cast<unsigned>(count_));
        return true;
    }
    outColor = host.theme().accentBright;
    snprintf(out, maxLen, "CH %u", static_cast<unsigned>(channel_));
    return true;
}

ui::ScreenResult WifiApModule::onAction(ui::UiHost& host, const ui::InputAction& action) {
    host_ = &host;
    s_ctx.self = this;
    s_ctx.host = &host;
    s_ctx.count = &count_;
    s_ctx.channel = &channel_;

    if (action.isAction() && action.isPress()) {
        toggleRun(host);
        return ui::ScreenResult::Stay;
    }

    if (mode_ == Mode::Run) {
        if (action.isBack() || (action.isSelect() && action.isPress())) {
            toggleRun(host);
            return ui::ScreenResult::Stay;
        }
        if (action.isLeft() || action.isRight()) {
            adjChannel(nullptr, action.isRight() ? 1 : -1, action.repeat);
            host.invalidate(Dirty::Content | Dirty::StatusBar);
            return ui::ScreenResult::Stay;
        }
        if (action.isUp() || action.isDown()) {
            adjCount(nullptr, action.isUp() ? 1 : -1, action.repeat);
            host.invalidate(Dirty::Content | Dirty::StatusBar);
            return ui::ScreenResult::Stay;
        }
        return ui::ScreenResult::Stay;
    }

    bool back = false;
    form_.handleAction(host, &s_ctx, action, back);
    return back ? ui::ScreenResult::Pop : ui::ScreenResult::Stay;
}

void WifiApModule::onDraw(const ui::UiHost& host, ui::BandPainter& p) {
    s_ctx.self = this;
    s_ctx.host = const_cast<ui::UiHost*>(&host);
    s_ctx.count = &count_;
    s_ctx.channel = &channel_;

    if (mode_ == Mode::Config) {
        form_.draw(p, host, &s_ctx);
        return;
    }

    const auto& t = host.theme();
    const auto& panel = host.profile().panelRect();
    const auto& svc = host.services().wifiSpoof;

    char sub[40];
    snprintf(sub, sizeof(sub), "%u AP · CH %u (%u MHz)",
             static_cast<unsigned>(count_),
             static_cast<unsigned>(channel_),
             static_cast<unsigned>(WifiSpoofService::channelFreqMhz(channel_)));
    char txBuf[24];
    snprintf(txBuf, sizeof(txBuf), "TX %lu", static_cast<unsigned long>(svc.txPackets()));

    ui::PulseSceneSpec scene{};
    scene.icon = ui::ModuleIcon::Portal;
    scene.accentColor = t.ok;
    scene.badgeText = "LIVE";
    scene.title = baseName_;
    scene.subtitle = sub;
    scene.telemetryLeft = "↑↓ AP · ←→ CH";
    scene.telemetryRight = txBuf;
    scene.pulsePhase = stepPhase(host.nowMs() - txStartMs_, kAnimStepMs, 3u);

    ui::drawPulseScene(p, t, panel, scene);
}

const ui::KeyHint* WifiApModule::footerHints(size_t& outCount) const {
    if (mode_ == Mode::Run) {
        static constexpr ui::KeyHint kRun[] = {{"←→", "CH"}, {"Tab", "Stop"}, {"Esc", "Stop"}};
        outCount = 3;
        return kRun;
    }
    if (host_) return form_.footerHints(*host_, outCount);
    static constexpr ui::KeyHint kCfg[] = {{"←→", "Adj"}, {"Tab", "Start"}, {"Esc", "Back"}};
    outCount = 3;
    return kCfg;
}

} // namespace krax
