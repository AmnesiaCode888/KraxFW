#pragma once

#include "ui/Components.hpp"
#include "ui/Screen.hpp"
#include "vm/KraxVm.hpp"
#include <cstddef>
#include <cstdint>

namespace krax {

class AddonsModule final : public ui::Screen {
public:
    void onMount(ui::UiHost& host) override;
    void onUnmount(ui::UiHost& host) override;
    void onTick(ui::UiHost& host, uint32_t nowMs) override;
    ui::ScreenResult onAction(ui::UiHost& host, const ui::InputAction& action) override;
    void onDraw(const ui::UiHost& host, ui::BandPainter& p) override;

    const char* title() const override;
    bool wantsRawKeys() const override;
    bool statusChip(const ui::UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const override;
    const ui::KeyHint* footerHints(size_t& outCount) const override;

    // Queues an addon slug to run automatically when AddonsModule mounts (or on next tick).
    static void prepareDebug(uint32_t session, uint16_t breakpoint);
    static void handleDebug(const char* line);
    static void requestAutoLaunch(const char* slug);

private:
    enum class View : uint8_t { List = 0, Inspect, Running };

    struct AddonFile {
        char     slug[41];
        uint32_t sizeBytes;
    };

    struct RenderCtx {
        const AddonsModule* self = nullptr;
        const ui::Theme* theme = nullptr;
    };

    static constexpr size_t   kMaxFiles = 20;
    static constexpr uint16_t kConfirmDeleteId = 1;
    static constexpr uint32_t kVmTickMs = 33;
    static constexpr uint32_t kBackHoldExitMs = 450;

    void scanLittleFs(ui::UiHost& host);
    void inspectSelected();
    void loadKbcMeta(const char* slug);
    void deleteSelected(ui::UiHost& host);
    bool launchVm(ui::UiHost& host, const char* slug);
    void stopVm(ui::UiHost& host, bool showToast = true);
    void tryAutoLaunch(ui::UiHost& host);

    static ui::ListItem provideItem(const void* ctx, uint16_t index);

    AddonFile    files_[kMaxFiles]{};
    size_t       count_ = 0;
    ui::ListView list_{};
    View         view_ = View::List;

    char         kbcTitle_[40]{};
    char         kbcDesc_[48]{};
    char         kbcPerms_[44]{};
    char         kbcStats_[32]{};
    bool         kbcValid_ = false;
    bool         kbcRawKeys_ = false;

    vm::KraxVm*  vm_ = nullptr;
    uint32_t     lastVmTickMs_ = 0;
    uint32_t     lastLoadChipMs_ = 0;
    bool         backHeld_ = false;
    uint32_t     backPressMs_ = 0;
    bool         fsReady_ = false;
    bool         confirmingSnap_ = false;

    static char        s_autoSlug[41];
    static vm::KraxVm* s_activeVm_;
    static uint32_t    s_pendingSession_;
    static uint16_t    s_pendingBreakpoint_;
};

static_assert(sizeof(AddonsModule) <= 3500, "AddonsModule must fit in ScreenModuleAdapter arena");
static_assert(alignof(AddonsModule) <= 8, "AddonsModule alignment exceeds arena alignment");

} // namespace krax
