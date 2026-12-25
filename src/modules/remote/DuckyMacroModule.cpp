#include "DuckyMacroModule.hpp"

#include "core/AnimMath.hpp"
#include "core/LittleFsMount.hpp"
#include "ui/Layout.hpp"
#include <LittleFS.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace krax {

namespace {

constexpr const char* kDuckyDir = "/ducky";

constexpr ui::KeyHint kListHints[] = {
    {"Ent", "Run"},
    {"Tab", "Reload"},
    {"Esc", "Back"},
};

constexpr ui::KeyHint kRunHints[] = {
    {"Esc", "Stop"},
};

constexpr char kMacroNotepadHi[] =
    "REM Open Notepad and type greeting\n"
    "GUI r\n"
    "DELAY 450\n"
    "STRING notepad\n"
    "ENTER\n"
    "DELAY 800\n"
    "STRINGLN Hello from KraxFW on Cardputer-Adv!\n";

constexpr char kMacroOpenUrl[] =
    "REM Open KraxFW portal/site\n"
    "GUI r\n"
    "DELAY 450\n"
    "STRING https://kraxfw.local\n"
    "ENTER\n";

constexpr char kMacroWinInfo[] =
    "REM Quick Windows version info\n"
    "GUI r\n"
    "DELAY 450\n"
    "STRING cmd /k ver\n"
    "ENTER\n";

bool hasTxtExtension(const char* name) {
    if (!name) return false;
    const size_t len = std::strlen(name);
    if (len < 5) return false; // at least "a.txt"
    const char* ext = name + (len - 4);
    return ext[0] == '.' &&
           std::tolower(static_cast<unsigned char>(ext[1])) == 't' &&
           std::tolower(static_cast<unsigned char>(ext[2])) == 'x' &&
           std::tolower(static_cast<unsigned char>(ext[3])) == 't';
}

const char* baseName(const char* path) {
    if (!path) return "";
    const char* slash = std::strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

bool tokenEqualsIgnoreCase(const char* tok, size_t tokLen, const char* lit) {
    const size_t litLen = std::strlen(lit);
    if (tokLen != litLen) return false;
    for (size_t i = 0; i < tokLen; ++i) {
        if (std::toupper(static_cast<unsigned char>(tok[i])) !=
            std::toupper(static_cast<unsigned char>(lit[i]))) {
            return false;
        }
    }
    return true;
}

bool writeSeedFile(const char* path, const char* body) {
    File f = LittleFS.open(path, "w");
    if (!f) return false;
    const size_t len = std::strlen(body);
    const size_t written = f.write(reinterpret_cast<const uint8_t*>(body), len);
    f.close();
    return written == len;
}

uint8_t mapKeyToken(const char* tok, size_t len) {
    if (len == 0) return 0;

    // Single printable letter or digit
    if (len == 1) {
        const unsigned char uc = static_cast<unsigned char>(tok[0]);
        const char lc = static_cast<char>(std::tolower(uc));
        if (lc >= 'a' && lc <= 'z') {
            return static_cast<uint8_t>(0x04u + (lc - 'a'));
        }
        if (lc >= '1' && lc <= '9') {
            return static_cast<uint8_t>(0x1Eu + (lc - '1'));
        }
        if (lc == '0') {
            return 0x27u;
        }
        return 0;
    }

    // F1..F12
    if ((tok[0] == 'F' || tok[0] == 'f') && len >= 2 && len <= 3) {
        if (std::isdigit(static_cast<unsigned char>(tok[1])) &&
            (len == 2 || std::isdigit(static_cast<unsigned char>(tok[2])))) {
            int num = tok[1] - '0';
            if (len == 3) num = num * 10 + (tok[2] - '0');
            if (num >= 1 && num <= 12) {
                return static_cast<uint8_t>(0x3Au + (num - 1));
            }
        }
    }

    if (tokenEqualsIgnoreCase(tok, len, "ENTER") ||
        tokenEqualsIgnoreCase(tok, len, "RETURN")) {
        return HidUsage::Enter;
    }
    if (tokenEqualsIgnoreCase(tok, len, "ESC") ||
        tokenEqualsIgnoreCase(tok, len, "ESCAPE")) {
        return HidUsage::Esc;
    }
    if (tokenEqualsIgnoreCase(tok, len, "BACKSPACE")) {
        return HidUsage::Back;
    }
    if (tokenEqualsIgnoreCase(tok, len, "TAB")) {
        return HidUsage::Tab;
    }
    if (tokenEqualsIgnoreCase(tok, len, "SPACE")) {
        return HidUsage::Space;
    }
    if (tokenEqualsIgnoreCase(tok, len, "HOME")) {
        return 0x4Au;
    }
    if (tokenEqualsIgnoreCase(tok, len, "PAGEUP")) {
        return 0x4Bu;
    }
    if (tokenEqualsIgnoreCase(tok, len, "DELETE") ||
        tokenEqualsIgnoreCase(tok, len, "DEL")) {
        return 0x4Cu;
    }
    if (tokenEqualsIgnoreCase(tok, len, "END")) {
        return 0x4Du;
    }
    if (tokenEqualsIgnoreCase(tok, len, "PAGEDOWN")) {
        return 0x4Eu;
    }
    if (tokenEqualsIgnoreCase(tok, len, "RIGHT") ||
        tokenEqualsIgnoreCase(tok, len, "RIGHTARROW")) {
        return 0x4Fu;
    }
    if (tokenEqualsIgnoreCase(tok, len, "LEFT") ||
        tokenEqualsIgnoreCase(tok, len, "LEFTARROW")) {
        return 0x50u;
    }
    if (tokenEqualsIgnoreCase(tok, len, "DOWN") ||
        tokenEqualsIgnoreCase(tok, len, "DOWNARROW")) {
        return 0x51u;
    }
    if (tokenEqualsIgnoreCase(tok, len, "UP") ||
        tokenEqualsIgnoreCase(tok, len, "UPARROW")) {
        return 0x52u;
    }

    return 0;
}

uint8_t mapModifierToken(const char* tok, size_t len) {
    if (tokenEqualsIgnoreCase(tok, len, "GUI") ||
        tokenEqualsIgnoreCase(tok, len, "WINDOWS") ||
        tokenEqualsIgnoreCase(tok, len, "SUPER")) {
        return HidMod::LGui;
    }
    if (tokenEqualsIgnoreCase(tok, len, "CTRL") ||
        tokenEqualsIgnoreCase(tok, len, "CONTROL")) {
        return HidMod::LCtrl;
    }
    if (tokenEqualsIgnoreCase(tok, len, "ALT")) {
        return HidMod::LAlt;
    }
    if (tokenEqualsIgnoreCase(tok, len, "SHIFT")) {
        return HidMod::LShift;
    }
    return HidMod::None;
}

} // namespace

void DuckyMacroModule::onEnter(AppContext& ctx) {
    view_ = View::List;
    typingActive_ = false;
    typingAppendEnter_ = false;
    cmdPreview_[0] = '\0';
    activeName_[0] = '\0';

    if (ensureFsReady()) {
        seedDefaultsIfEmpty();
        scanMacros();
    } else {
        fileCount_ = 0;
        list_.configure(0, kVisibleRows);
        ctx.showToastTone("LittleFS mount failed", ToastTone::Err);
    }

    ctx.requestDirty(Dirty::All);
}

void DuckyMacroModule::onExit(AppContext& ctx) {
    if (file_) {
        file_.close();
    }
    if (view_ == View::Running) {
        ctx.hal.hid.releaseAll();
    }
    typingActive_ = false;
    typingAppendEnter_ = false;
    view_ = View::List;
}

bool DuckyMacroModule::ensureFsReady() {
    if (!fsMounted_) {
        fsMounted_ = ensureLittleFsMounted(true);
    }
    if (!fsMounted_) return false;

    if (!LittleFS.exists(kDuckyDir)) {
        LittleFS.mkdir(kDuckyDir);
    }
    return true;
}

void DuckyMacroModule::seedDefaultsIfEmpty() {
    scanMacros();
    if (fileCount_ > 0) return;

    writeSeedFile("/ducky/notepad_hi.txt", kMacroNotepadHi);
    writeSeedFile("/ducky/open_url.txt", kMacroOpenUrl);
    writeSeedFile("/ducky/win_info.txt", kMacroWinInfo);
}

void DuckyMacroModule::scanMacros() {
    fileCount_ = 0;
    for (size_t i = 0; i < kMaxFiles; ++i) {
        files_[i][0] = '\0';
    }

    if (!fsMounted_) {
        list_.configure(0, kVisibleRows);
        return;
    }

    File dir = LittleFS.open(kDuckyDir, "r");
    if (!dir || !dir.isDirectory()) {
        if (dir) dir.close();
        list_.configure(0, kVisibleRows);
        return;
    }

    File entry = dir.openNextFile();
    while (entry && fileCount_ < kMaxFiles) {
        if (!entry.isDirectory()) {
            const char* name = baseName(entry.name());
            if (hasTxtExtension(name)) {
                std::strncpy(files_[fileCount_], name, kMaxNameLen - 1);
                files_[fileCount_][kMaxNameLen - 1] = '\0';
                ++fileCount_;
            }
        }
        entry.close();
        entry = dir.openNextFile();
    }
    if (entry) entry.close();
    dir.close();

    list_.configure(fileCount_, kVisibleRows);
}

bool DuckyMacroModule::startMacro(AppContext& ctx, uint32_t nowMs) {
    if (fileCount_ == 0 || list_.selected >= fileCount_) {
        ctx.showToastTone("No macro selected", ToastTone::Warn);
        return false;
    }

    if (ctx.hal.hid.isUsbMounted()) {
        ctx.hal.hid.setActiveTransport(HidTransport::Usb);
    } else if (ctx.hal.hid.isBleConnected()) {
        ctx.hal.hid.setActiveTransport(HidTransport::Ble);
    } else {
        ctx.showToastTone("Connect USB or BLE", ToastTone::Warn);
        return false;
    }

    char path[48];
    std::snprintf(path, sizeof(path), "%s/%s", kDuckyDir, files_[list_.selected]);
    file_ = LittleFS.open(path, "r");
    if (!file_) {
        ctx.showToastTone("Failed to open macro", ToastTone::Err);
        return false;
    }

    std::strncpy(activeName_, files_[list_.selected], kMaxNameLen - 1);
    activeName_[kMaxNameLen - 1] = '\0';
    fileSize_ = static_cast<uint32_t>(file_.size());
    filePos_ = 0;
    lineNumber_ = 0;
    defaultDelayMs_ = 0;
    nextStepMs_ = nowMs;
    animStartMs_ = nowMs;
    lastAnimDirtyMs_ = nowMs;
    typePos_ = 0;
    typingActive_ = false;
    typingAppendEnter_ = false;
    lineBuf_[0] = '\0';
    setPreview("Starting...");

    view_ = View::Running;
    ctx.requestDirty(Dirty::All);
    return true;
}

void DuckyMacroModule::stopMacro(AppContext& ctx, const char* toastMsg, ToastTone tone) {
    if (file_) {
        file_.close();
    }
    ctx.hal.hid.releaseAll();
    typingActive_ = false;
    typingAppendEnter_ = false;
    view_ = View::List;
    if (toastMsg) {
        ctx.showToastTone(toastMsg, tone);
    }
    ctx.requestDirty(Dirty::All);
}

void DuckyMacroModule::onTick(AppContext& ctx, uint32_t nowMs) {
    if (view_ != View::Running) return;

    tickRunner(ctx, nowMs);

    // Refresh scan rail and progress pulse smoothly without saturating SPI.
    if (view_ == View::Running && static_cast<uint32_t>(nowMs - lastAnimDirtyMs_) >= 80u) {
        lastAnimDirtyMs_ = nowMs;
        ctx.requestDirty(Dirty::StatusBar | Dirty::Content);
    }
}

void DuckyMacroModule::tickRunner(AppContext& ctx, uint32_t nowMs) {
    if (!ctx.hal.hid.isConnected()) {
        stopMacro(ctx, "HID disconnected", ToastTone::Warn);
        return;
    }
    if (static_cast<int32_t>(nowMs - nextStepMs_) < 0) {
        return;
    }

    if (typingActive_) {
        size_t sent = 0;
        while (sent < kCharsPerTick && lineBuf_[typePos_] != '\0') {
            if (!ctx.hal.hid.sendChar(lineBuf_[typePos_++])) {
                stopMacro(ctx, "HID send failed", ToastTone::Err);
                return;
            }
            ++sent;
        }
        if (lineBuf_[typePos_] == '\0') {
            typingActive_ = false;
            if (typingAppendEnter_) {
                typingAppendEnter_ = false;
                if (!ctx.hal.hid.sendKey(HidMod::None, HidUsage::Enter)) {
                    stopMacro(ctx, "HID send failed", ToastTone::Err);
                    return;
                }
            }
            if (defaultDelayMs_ > 0) {
                nextStepMs_ = nowMs + defaultDelayMs_;
            }
            ctx.requestDirty(Dirty::Content);
        }
        return;
    }

    if (!file_) {
        stopMacro(ctx, "Macro done", ToastTone::Ok);
        return;
    }

    // Skip blank/REM lines in a bounded loop so comments don't add artificial stalls.
    for (uint8_t step = 0; step < 8; ++step) {
        if (!readNextLine()) {
            stopMacro(ctx, "Macro done", ToastTone::Ok);
            return;
        }

        bool handledDelay = false;
        bool startedTyping = false;
        const bool executed = executeLine(ctx, nowMs, handledDelay, startedTyping);
        if (!executed) {
            continue;
        }

        if (!handledDelay && !startedTyping && defaultDelayMs_ > 0) {
            nextStepMs_ = nowMs + defaultDelayMs_;
        }
        ctx.requestDirty(Dirty::Content);
        return;
    }
}

bool DuckyMacroModule::readNextLine() {
    if (!file_ || !file_.available()) {
        return false;
    }

    size_t pos = 0;
    bool gotAny = false;
    while (file_.available()) {
        const int c = file_.read();
        if (c < 0) break;
        gotAny = true;
        if (c == '\r') continue;
        if (c == '\n') break;
        if (pos + 1 < kLineBufLen) {
            lineBuf_[pos++] = static_cast<char>(c);
        }
    }
    lineBuf_[pos] = '\0';
    filePos_ = static_cast<uint32_t>(file_.position());
    if (!gotAny && pos == 0) {
        return false;
    }
    ++lineNumber_;
    return true;
}

bool DuckyMacroModule::executeLine(AppContext& ctx, uint32_t nowMs,
                                   bool& outHandledDelay, bool& outStartedTyping) {
    outHandledDelay = false;
    outStartedTyping = false;

    const char* s = lineBuf_;
    while (*s == ' ' || *s == '\t') ++s;
    if (*s == '\0') return false;

    const char* cmdStart = s;
    while (*s != '\0' && *s != ' ' && *s != '\t') ++s;
    const size_t cmdLen = static_cast<size_t>(s - cmdStart);

    // Argument pointer (skips spaces/tabs after command token).
    const char* arg = s;
    while (*arg == ' ' || *arg == '\t') ++arg;

    if (tokenEqualsIgnoreCase(cmdStart, cmdLen, "REM")) {
        setPreview(cmdStart);
        return false;
    }

    if (tokenEqualsIgnoreCase(cmdStart, cmdLen, "DEFAULT_DELAY") ||
        tokenEqualsIgnoreCase(cmdStart, cmdLen, "DEFAULTDELAY")) {
        const long parsed = (*arg == '-') ? 0L : std::strtol(arg, nullptr, 10);
        defaultDelayMs_ = (parsed <= 0) ? 0u : (parsed > 60000L ? 60000u : static_cast<uint32_t>(parsed));
        setPreview(cmdStart);
        return true;
    }

    if (tokenEqualsIgnoreCase(cmdStart, cmdLen, "DELAY")) {
        const long parsed = (*arg == '-') ? 0L : std::strtol(arg, nullptr, 10);
        const uint32_t ms = (parsed <= 0) ? 0u : (parsed > 600000L ? 600000u : static_cast<uint32_t>(parsed));
        nextStepMs_ = nowMs + ms;
        outHandledDelay = true;
        setPreview(cmdStart);
        return true;
    }

    if (tokenEqualsIgnoreCase(cmdStart, cmdLen, "STRING") ||
        tokenEqualsIgnoreCase(cmdStart, cmdLen, "STRINGLN")) {
        const bool appendEnter = (cmdLen == 8); // "STRINGLN"
        setPreview(cmdStart);

        // Preserve exact text after single space separator (if present).
        const char* text = (*s == ' ' || *s == '\t') ? (s + 1) : s;
        if (*text == '\0') {
            if (appendEnter && !ctx.hal.hid.sendKey(HidMod::None, HidUsage::Enter)) {
                ctx.hal.hid.releaseAll();
                stopMacro(ctx, "HID send failed", ToastTone::Err);
                return false;
            }
            return true;
        }

        typePos_ = static_cast<uint16_t>(text - lineBuf_);
        typingActive_ = true;
        typingAppendEnter_ = appendEnter;
        outStartedTyping = true;
        return true;
    }

    setPreview(cmdStart);
    if (!executeKeyCombo(ctx, cmdStart)) {
        stopMacro(ctx, "HID send failed", ToastTone::Err);
        return false;
    }
    return true;
}

bool DuckyMacroModule::executeKeyCombo(AppContext& ctx, const char* expr) {
    uint8_t mods = HidMod::None;
    uint8_t usage = 0;

    const char* p = expr;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '\0') break;
        const char* tok = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') ++p;
        const size_t tokLen = static_cast<size_t>(p - tok);

        const uint8_t m = mapModifierToken(tok, tokLen);
        if (m != HidMod::None) {
            mods |= m;
            continue;
        }
        const uint8_t k = mapKeyToken(tok, tokLen);
        if (k != 0) {
            usage = k;
        }
    }

    if (mods == HidMod::None && usage == 0) {
        return false;
    }
    return ctx.hal.hid.sendKey(mods, usage);
}

void DuckyMacroModule::setPreview(const char* text) {
    if (!text) {
        cmdPreview_[0] = '\0';
        return;
    }
    std::strncpy(cmdPreview_, text, kPreviewLen - 1);
    cmdPreview_[kPreviewLen - 1] = '\0';
}

ModuleResult DuckyMacroModule::onInput(AppContext& ctx, const KeyEvent& ev) {
    if (view_ == View::Running) {
        if (ev.isBack()) {
            stopMacro(ctx, "Stopped", ToastTone::Warn);
            return ModuleResult::Stay;
        }
        return ModuleResult::Stay;
    }

    if (ev.isBack()) {
        return ModuleResult::Exit;
    }

    if (ev.isPressOrRepeat() && ev.code == KeyCode::Tab) {
        if (ensureFsReady()) {
            scanMacros();
            ctx.showToastTone("Macros reloaded", ToastTone::Ok);
        } else {
            ctx.showToastTone("LittleFS unavailable", ToastTone::Err);
        }
        ctx.requestDirty(Dirty::Content | Dirty::StatusBar);
        return ModuleResult::Stay;
    }

    if (ev.isUp()) {
        if (list_.move(-1)) {
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    if (ev.isDown()) {
        if (list_.move(1)) {
            ctx.requestDirty(Dirty::Content);
        }
        return ModuleResult::Stay;
    }

    if (ev.isSelect()) {
        startMacro(ctx, millis());
        return ModuleResult::Stay;
    }

    return ModuleResult::Stay;
}

void DuckyMacroModule::onRender(AppContext& ctx, ui::BandPainter& p) {
    if (view_ == View::Running) {
        renderRunning(ctx, p);
    } else {
        renderList(ctx, p);
    }
}

void DuckyMacroModule::renderList(AppContext& ctx, ui::BandPainter& p) const {
    const ui::Theme& t = ctx.getTheme(ctx.config);

    // Top metadata line: hint + live HID transport pill
    const int16_t topCy = ui::Layout::kContentY + 8;
    if (p.intersects(ui::Layout::kContentY, 18)) {
        p.drawTextMidLeft("Upload via Web Portal", 8, topCy, t.textDim, ui::FontRole::Micro);

        const char* label = "NO HID";
        uint16_t fg = t.warn;
        uint16_t bg = t.surfaceHi;
        if (ctx.hal.hid.isUsbMounted()) {
            label = "USB";
            fg = t.onAccent;
            bg = t.ok;
        } else if (ctx.hal.hid.isBleConnected()) {
            label = "BT";
            fg = t.onAccent;
            bg = t.accentBright;
        }
        ui::drawBadge(p, t, static_cast<int16_t>(ui::Layout::kW - 6), topCy, label, fg, bg);
    }

    if (fileCount_ == 0) {
        ui::drawEmptyState(p, t, "No macros", "Add .txt to /ducky", true, Category::Remote, {6, 36, 228, 82});
        return;
    }

    const bool hasScroll = fileCount_ > kVisibleRows;
    const int16_t rowX = 6;
    const int16_t rowW = hasScroll ? 222 : 228;
    const int16_t rowH = 20;
    const int16_t rowGap = 2;
    const int16_t startY = ui::Layout::kContentY + 18;

    for (uint16_t i = 0; i < kVisibleRows; ++i) {
        const uint16_t idx = static_cast<uint16_t>(list_.scrollOffset + i);
        if (idx >= fileCount_) break;
        const ui::Rect r{rowX, static_cast<int16_t>(startY + i * (rowH + rowGap)), rowW, rowH};
        const bool selected = (idx == list_.selected);
        ui::drawListRow(p, t, r, files_[idx],
                        selected ? "RUN" : ".TXT",
                        selected ? t.onAccent : t.textDim,
                        selected, false, 8, 0);
    }

    if (hasScroll) {
        ui::drawScrollbar(p, t, 232, startY, static_cast<int16_t>(kVisibleRows * (rowH + rowGap) - rowGap),
                          fileCount_, kVisibleRows, list_.scrollOffset, true);
    }
}

void DuckyMacroModule::renderRunning(AppContext& ctx, ui::BandPainter& p) const {
    const ui::Theme& t = ctx.getTheme(ctx.config);
    const ui::Rect card{6, ui::Layout::kContentY + 6, 228, 94};
    ui::drawCard(p, t, card, false);

    // Header: pulsing dot + filename + live line number
    const uint32_t nowMs = millis();
    const uint8_t pulse = stepPhase(nowMs - animStartMs_, 220u, 2u);
    const int16_t headCy = static_cast<int16_t>(card.y + 15);
    p.fillCircle(static_cast<int16_t>(card.x + 12), headCy, 3, pulse ? t.ok : t.accentBright);

    char lineTag[16];
    std::snprintf(lineTag, sizeof(lineTag), "L%lu", static_cast<unsigned long>(lineNumber_));
    const int16_t tagW = p.textWidth(lineTag, ui::FontRole::Mono);
    p.drawTextMidRight(lineTag, static_cast<int16_t>(card.right() - 10), headCy,
                       t.accentBright, ui::FontRole::Mono);

    const int16_t maxNameW = static_cast<int16_t>(card.w - 38 - tagW);
    p.drawTextEllipsized(activeName_, static_cast<int16_t>(card.x + 20), headCy,
                         maxNameW, t.textPrimary, ui::FontRole::Title);

    // Current command preview pill
    const ui::Rect previewBox{static_cast<int16_t>(card.x + 8),
                              static_cast<int16_t>(card.y + 30),
                              static_cast<int16_t>(card.w - 16),
                              24};
    p.fillRoundRect(previewBox, 4, t.surfaceHi);
    const char* prevText = cmdPreview_[0] ? cmdPreview_ : "...";
    p.drawTextEllipsized(prevText, static_cast<int16_t>(previewBox.x + 8),
                         previewBox.midY(), static_cast<int16_t>(previewBox.w - 16),
                         t.textPrimary, ui::FontRole::Mono);

    // Progress bar + animated pulse fallback when file size is unknown
    uint8_t pct = 0;
    if (fileSize_ > 0) {
        const uint32_t clamped = filePos_ > fileSize_ ? fileSize_ : filePos_;
        pct = static_cast<uint8_t>((clamped * 100u) / fileSize_);
    } else {
        pct = static_cast<uint8_t>(pingPongPhase(nowMs - animStartMs_));
    }
    const ui::Rect bar{static_cast<int16_t>(card.x + 8),
                       static_cast<int16_t>(card.y + 62),
                       static_cast<int16_t>(card.w - 16),
                       6};
    ui::drawProgressBar(p, t, bar, pct, t.accentBright);

    // Footer inside card: Esc = STOP and percentage
    const int16_t footCy = static_cast<int16_t>(card.y + 81);
    p.drawTextMidLeft("Esc = STOP", static_cast<int16_t>(card.x + 10), footCy,
                      t.warn, ui::FontRole::Micro);

    char pctBuf[8];
    std::snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pct));
    p.drawTextMidRight(pctBuf, static_cast<int16_t>(card.right() - 10), footCy,
                       t.textSecondary, ui::FontRole::Mono);
}

bool DuckyMacroModule::statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const {
    if (!out || maxLen == 0) return false;
    const ui::Theme& t = ctx.getTheme(ctx.config);
    if (view_ == View::Running) {
        std::strncpy(out, "RUN", maxLen - 1);
        out[maxLen - 1] = '\0';
        outColor = t.ok;
        return true;
    }

    if (ctx.hal.hid.isUsbMounted()) {
        std::strncpy(out, "USB", maxLen - 1);
        outColor = t.ok;
    } else if (ctx.hal.hid.isBleConnected()) {
        std::strncpy(out, "BT", maxLen - 1);
        outColor = t.accentBright;
    } else {
        std::strncpy(out, "OFF", maxLen - 1);
        outColor = t.textDim;
    }
    out[maxLen - 1] = '\0';
    return true;
}

int8_t DuckyMacroModule::scanRailPhase(uint32_t nowMs) const {
    if (view_ != View::Running) return -1;
    return pingPongPhase(nowMs - animStartMs_);
}

const ui::KeyHint* DuckyMacroModule::footerHints(size_t& outCount) const {
    if (view_ == View::Running) {
        outCount = sizeof(kRunHints) / sizeof(kRunHints[0]);
        return kRunHints;
    }
    outCount = sizeof(kListHints) / sizeof(kListHints[0]);
    return kListHints;
}

} // namespace krax
