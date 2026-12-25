#pragma once

#include "KbcFormat.hpp"
#include "hal/I2cBus.hpp"
#include "hal/Imu.hpp"
#include "hal/IrTx.hpp"
#include "ui/DirtyCanvas.hpp"
#include "ui/Screen.hpp"
#include <cstddef>
#include <cstdint>
#include <lgfx/utility/lgfx_qrcode.h>

namespace krax::vm {

struct Value {
    enum Type : uint8_t {
        Nil = 0,
        Bool,
        Int,
        Float,
        StrRef,
        ArrRef,
    };

    Type type = Nil;
    uint8_t pad_[3]{};
    union {
        int32_t  i;
        float    f;
        uint32_t u;
    };

    static constexpr Value nil() {
        Value v{};
        v.type = Nil;
        v.u = 0;
        return v;
    }
    static constexpr Value boolean(bool b) {
        Value v{};
        v.type = Bool;
        v.i = b ? 1 : 0;
        return v;
    }
    static constexpr Value integer(int32_t x) {
        Value v{};
        v.type = Int;
        v.i = x;
        return v;
    }
    static constexpr Value floating(float x) {
        Value v{};
        v.type = Float;
        v.f = x;
        return v;
    }
    static constexpr Value strRef(uint32_t idx) {
        Value v{};
        v.type = StrRef;
        v.u = idx;
        return v;
    }
    static constexpr Value arrRef(uint32_t idx) {
        Value v{};
        v.type = ArrRef;
        v.u = idx;
        return v;
    }
};
static_assert(sizeof(Value) == 8, "VM Value must be 8 bytes");

enum class DrawOp : uint8_t {
    Clear = 0,
    FillRect,
    DrawRect,
    FillRound,
    DrawRound,
    FillCircle,
    DrawCircle,
    Line,
    Pixel,
    Text,
    Bar,
    Qr,
    Hero,
    Card,
};

struct DrawCmd {
    DrawOp   op = DrawOp::Clear;
    uint8_t  flags = 0;
    int16_t  x = 0;
    int16_t  y = 0;
    int16_t  w = 0;
    int16_t  h = 0;
    int16_t  p1 = 0;
    uint16_t color = 0;
    uint16_t bgColor = 0;
    uint16_t textOff = 0xFFFFu;
};

struct DisplayList {
    static constexpr size_t kMaxCmds = 128;
    static constexpr size_t kTextPoolBytes = 768;
    static constexpr size_t kQrBufSize = 144;

    DrawCmd  cmds[kMaxCmds]{};
    uint16_t count = 0;
    char     textPool[kTextPoolBytes]{};
    uint16_t textUsed = 0;
    QRCode   qr{};
    uint8_t  qrBuf[kQrBufSize]{};
    bool     qrValid = false;

    void clear();
    uint16_t internText(const char* s);
    bool push(const DrawCmd& cmd);
    bool setQr(const char* payload);
    uint32_t digest() const;
};

// Bounded native bytecode runtime for ESP32-S3FN8 (0 PSRAM).
// Instantiate dynamically on heap while addon is running; delete unconditionally on exit.
class KraxVm {
public:
    static constexpr size_t   kMaxStack      = 128;
    static constexpr size_t   kMaxFrames     = 16;
    static constexpr size_t   kMaxLocals     = 256;
    static constexpr size_t   kDynStrPoolLen = 2048;
    static constexpr size_t   kMaxDynStrs    = 64;
    static constexpr size_t   kMaxArrays     = 16;
    static constexpr size_t   kMaxArrayLen   = 32;
    static constexpr uint32_t kGasLimit      = 48000;

    KraxVm() = default;
    ~KraxVm();
    KraxVm(const KraxVm&) = delete;
    KraxVm& operator=(const KraxVm&) = delete;

    bool loadFromFile(const char* path, const char* slug);
    bool load(const uint8_t* bytes, size_t size, const char* slug = "app");
    void unload(ui::UiHost* host = nullptr);

    bool mount(ui::UiHost& host, const char* slug);
    void tick(ui::UiHost& host, uint32_t nowMs);
    void dispatchAction(ui::UiHost& host, const ui::InputAction& action);
    void unmount(ui::UiHost& host);

    void renderDisplayList(const ui::UiHost& host, ui::BandPainter& p) const;
    void releaseAllHardware(ui::UiHost& host);

    struct DebugState {
        uint32_t session = 0, lastPoll = 0, gas = 0;
        uint32_t pauseStart = 0, pauseTime = 0;
        uint16_t from = 0, until = 0;
        uint16_t pc = 0, breakpoint = kKbcInvalidFunc;
        bool paused = false, step = false, resume = false;
    } debug;
    bool readDebugSlot(bool local, uint16_t slot, char* out, size_t size) const;
    bool isLoaded() const { return bin_ != nullptr; }
    bool isMounted() const { return mounted_; }
    bool hasError() const { return error_[0] != '\0'; }
    const char* errorMsg() const { return error_; }
    bool stopRequested() const { return stopRequested_; }
    bool keepAwake() const { return keepAwake_; }
    bool wantsRawKeys() const { return (header_.flags & KbcFlag::WantsRawKeys) != 0; }
    bool consumeDirty();

    const char* title() const;
    const char* description() const;
    uint16_t permMask() const { return header_.permMask; }
    const KbcHeader& header() const { return header_; }

    uint32_t lastGasUsed() const { return lastGasUsed_; }
    uint32_t peakGas() const { return peakGas_; }
    uint32_t lastFrameUs() const { return lastFrameUs_; }
    uint8_t  loadPct() const { return vmLoadPct_; }

    bool hasCustomFooter() const { return customFooterCount_ > 0; }
    const ui::KeyHint* customFooterHints(size_t& outCount) const;

    // Helpers shared with KraxVmBridge.cpp
    const char* resolveStr(const Value& v) const;
    Value allocDynStr(const char* s, size_t len);
    Value allocDynStr(const char* s);
    void valueToStr(const Value& v, char* out, size_t maxLen) const;
    static int32_t asInt(const Value& v);
    static float asFloat(const Value& v);
    static bool isTruthy(const Value& v);

    DisplayList& displayList() { return dl_; }
    const char* slug() const { return slug_; }

    void setDirty(bool dirty = true) { dirty_ = dirty; }
    void requestStop() { stopRequested_ = true; halted_ = true; }
    void setKeepAwake(bool on) { keepAwake_ = on; }
    void setCustomFooter(const char* k0, const char* l0,
                         const char* k1, const char* l1,
                         const char* k2, const char* l2, uint8_t count);

    uint8_t lastActionKind() const { return lastActionKind_; }
    char lastActionCh() const { return lastActionCh_; }
    bool lastActionRepeat() const { return lastActionRepeat_; }

    // Bridge hardware state owned per running VM instance (released on exit)
    struct BridgeHw {
        Imu imu;
        bool imuAttempted = false;
        uint32_t lastImuMs = 0;
        ImuSample imuSample{};

        IrTx irTx;
        bool ledAcquired = false;
        bool audioAcquired = false;
        bool micActive = false;

        I2cBus groveBus;
        bool groveBusReady = false;
        uint8_t groveGpioMask = 0; // bit 0 = G1, bit 1 = G2

        bool wifiAcquired = false;
        bool wifiScanBusy = false;
        uint32_t wifiScanSeq = 0;
        struct WifiAp {
            char ssid[33];
            int8_t rssi;
        };
        WifiAp wifiAps[16]{};
        uint8_t wifiApCount = 0;

        bool bleSpoofAcquired = false;
        bool bleCustomActive = false;
        bool hidUsed = false;
    };
    BridgeHw& hw() { return hw_; }

    struct VmArray {
        Value   items[kMaxArrayLen]{};
        uint8_t len = 0;
        bool    used = false;
    };
    VmArray* getArray(const Value& v);
    const VmArray* getArray(const Value& v) const;
    Value allocArray(uint8_t initialLen = 0);

private:
    struct CallFrame {
        uint16_t funcIdx = 0;
        uint16_t returnPc = 0;
        uint16_t baseStack = 0;
        uint16_t localBase = 0;
        uint8_t  localCount = 0;
    };

    bool execute(ui::UiHost& host, uint16_t pc, uint32_t gas, bool resumed);
    void continueDebug(ui::UiHost& host);
    bool parseAndValidate();
    bool invokeHook(ui::UiHost& host, uint16_t funcIdx, const Value* args, uint8_t argc);
    bool runDrawHook(ui::UiHost& host);
    Value dispatchSyscall(ui::UiHost& host, uint16_t sysId, const Value* args, uint8_t argc);

    void setError(const char* msg);
    void compactDynStrings();
    void gcArrays();
    void markLive(bool* liveStrs, bool* liveArrs) const;

    bool push(const Value& v);
    bool pop(Value& out);
    Value binaryArith(KbcOp op, const Value& a, const Value& b);
    Value binaryCmp(KbcOp op, const Value& a, const Value& b) const;
    Value binaryBit(KbcOp op, const Value& a, const Value& b) const;

    uint8_t*           bin_ = nullptr;
    size_t             binSize_ = 0;
    KbcHeader          header_{};
    const uint16_t*    strOffsets_ = nullptr;
    const KbcFuncDesc* funcs_ = nullptr;
    const uint8_t*     strPool_ = nullptr;
    const uint8_t*     code_ = nullptr;

    Value     globals_[kKbcMaxGlobals]{};
    Value     stack_[kMaxStack]{};
    Value     locals_[kMaxLocals]{};
    CallFrame frames_[kMaxFrames]{};
    uint16_t  sp_ = 0;
    uint16_t  localTop_ = 0;
    uint8_t   frameDepth_ = 0;

    char      dynStrPool_[kDynStrPoolLen]{};
    uint16_t  dynStrOffsets_[kMaxDynStrs]{};
    uint16_t  dynStrUsed_ = 0;
    VmArray   arrays_[kMaxArrays]{};

    DisplayList dl_{};
    uint32_t    lastDlDigest_ = 0;

    char        slug_[41]{};
    char        error_[48]{};
    bool        mounted_ = false;
    bool        dirty_ = false;
    bool        halted_ = false;
    bool        stopRequested_ = false;
    bool        keepAwake_ = false;

    uint8_t     lastActionKind_ = 0;
    char        lastActionCh_ = 0;
    bool        lastActionRepeat_ = false;

    uint32_t    lastGasUsed_ = 0;
    uint32_t    peakGas_ = 0;
    uint32_t    lastFrameUs_ = 0;
    uint8_t     vmLoadPct_ = 0;

    char        footerKeys_[3][12]{};
    char        footerLbls_[3][16]{};
    ui::KeyHint footerHints_[3]{};
    uint8_t     customFooterCount_ = 0;

    BridgeHw    hw_{};
};

} // namespace krax::vm
