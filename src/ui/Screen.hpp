#pragma once

#include "DirtyCanvas.hpp"
#include "InputAction.hpp"
#include "Theme.hpp"
#include "UiProfile.hpp"
#include "Widgets.hpp"
#include "core/Types.hpp"
#include <cstddef>
#include <cstdint>

namespace krax {
struct ServiceHub;
}

namespace krax::ui {

enum class ScreenResult : uint8_t {
    Stay = 0,
    Pop,
};

// Optional callback signature for the host-managed full-width text editor overlay.
using TextCommitFn = void (*)(void* ctx, const char* text);
using TextPreviewFn = void (*)(void* ctx, const char* text, char* out, size_t maxLen);

struct TextEditorRequest {
    const char* title = "Edit";
    const char* initial = "";
    size_t maxLen = 32;
    void* ctx = nullptr;
    TextCommitFn onCommit = nullptr;
    TextPreviewFn onPreview = nullptr;
    const char* hint = nullptr;
};

// Unified facade passed to screens and components.
// Keeps screens completely decoupled from AppKernel, HAL internals, and raw callback pointers.
class UiHost {
public:
    virtual ~UiHost() = default;

    virtual const Theme& theme() const = 0;
    virtual const UiProfile& profile() const = 0;
    virtual uint32_t nowMs() const = 0;

    virtual void invalidate(uint8_t dirtyFlags) = 0;
    virtual void toast(const char* msg, ToastTone tone = ToastTone::Info) = 0;
    virtual void openModule(const char* moduleId) = 0;
    virtual void pop() = 0;

    virtual void applyTheme(uint8_t themeIndex) = 0;
    virtual void applyBrightness(uint8_t pct) = 0;
    virtual void markConfigDirty() = 0;

    // Built-in host overlays so screens never duplicate text editors or confirm timers.
    virtual void openTextEditor(const TextEditorRequest& req) = 0;
    virtual bool isTextEditorOpen() const = 0;

    virtual bool isConfirming(uint16_t actionId) const = 0;
    virtual void requestConfirm(uint16_t actionId, uint32_t durationMs = 2500u) = 0;
    virtual void clearConfirm() = 0;
    virtual uint16_t activeConfirmId() const = 0;

    virtual ServiceHub& services() = 0;
    virtual const ServiceHub& services() const = 0;
};

// Unified lifecycle for any UI screen (Home, Category, Settings, tools, custom apps).
class Screen {
public:
    virtual ~Screen() = default;

    virtual void onMount(UiHost& host) { (void)host; }
    virtual void onUnmount(UiHost& host) { (void)host; }
    virtual void onTick(UiHost& host, uint32_t nowMs) { (void)host; (void)nowMs; }
    virtual ScreenResult onAction(UiHost& host, const InputAction& action) = 0;
    virtual void onDraw(const UiHost& host, BandPainter& p) = 0;

    virtual const char* title() const { return nullptr; }
    virtual bool wantsRawKeys() const { return false; }

    virtual bool statusChip(const UiHost& host, char* out, size_t maxLen, uint16_t& outColor) const {
        (void)host; (void)out; (void)maxLen; (void)outColor;
        return false;
    }

    virtual int8_t scanRailPhase(uint32_t nowMs) const {
        (void)nowMs;
        return -1;
    }

    virtual const KeyHint* footerHints(size_t& outCount) const {
        outCount = 0;
        return nullptr;
    }
};

} // namespace krax::ui
