#pragma once

#include "core/NavModel.hpp"
#include "modules/IModule.hpp"
#include <FS.h>
#include <cstdint>

namespace krax {

// Zero-heap DuckyScript HID macro runner backed by LittleFS (/ducky/*.txt).
// Executes non-blockingly inside onTick so Esc always aborts immediately.
class DuckyMacroModule final : public IModule {
public:
    void onEnter(AppContext& ctx) override;
    void onTick(AppContext& ctx, uint32_t nowMs) override;
    ModuleResult onInput(AppContext& ctx, const KeyEvent& ev) override;
    void onRender(AppContext& ctx, ui::BandPainter& p) override;
    void onExit(AppContext& ctx) override;

    const char* screenTitle() const override { return "Ducky Macros"; }
    bool statusContext(const AppContext& ctx, char* out, size_t maxLen, uint16_t& outColor) const override;
    int8_t scanRailPhase(uint32_t nowMs) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

private:
    static constexpr size_t kMaxFiles = 12;
    static constexpr size_t kMaxNameLen = 36;
    static constexpr size_t kLineBufLen = 128;
    static constexpr size_t kPreviewLen = 40;
    static constexpr uint16_t kVisibleRows = 4;
    static constexpr size_t kCharsPerTick = 3;

    enum class View : uint8_t {
        List = 0,
        Running,
    };

    bool ensureFsReady();
    void seedDefaultsIfEmpty();
    void scanMacros();
    bool startMacro(AppContext& ctx, uint32_t nowMs);
    void stopMacro(AppContext& ctx, const char* toastMsg, ToastTone tone);
    void tickRunner(AppContext& ctx, uint32_t nowMs);
    bool readNextLine();
    bool executeLine(AppContext& ctx, uint32_t nowMs, bool& outHandledDelay, bool& outStartedTyping);
    bool executeKeyCombo(AppContext& ctx, const char* expr);
    void setPreview(const char* text);
    void renderList(AppContext& ctx, ui::BandPainter& p) const;
    void renderRunning(AppContext& ctx, ui::BandPainter& p) const;

    View view_ = View::List;
    bool fsMounted_ = false;

    char files_[kMaxFiles][kMaxNameLen]{};
    uint8_t fileCount_ = 0;
    ListWindow list_{};

    File file_{};
    char lineBuf_[kLineBufLen]{};
    char activeName_[kMaxNameLen]{};
    char cmdPreview_[kPreviewLen]{};

    uint32_t fileSize_ = 0;
    uint32_t filePos_ = 0;
    uint32_t lineNumber_ = 0;
    uint32_t defaultDelayMs_ = 0;
    uint32_t nextStepMs_ = 0;
    uint32_t animStartMs_ = 0;
    uint32_t lastAnimDirtyMs_ = 0;

    uint16_t typePos_ = 0;
    bool typingActive_ = false;
    bool typingAppendEnter_ = false;
};

static_assert(sizeof(DuckyMacroModule) <= 4096,
              "DuckyMacroModule must fit inside ModuleRegistry 4 KB static arena");
static_assert(alignof(DuckyMacroModule) <= 8,
              "DuckyMacroModule alignment must not exceed 8 bytes");

} // namespace krax
