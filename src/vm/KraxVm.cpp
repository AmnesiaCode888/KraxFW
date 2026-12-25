#include "KraxVm.hpp"
#include "core/LittleFsMount.hpp"
#include "core/Logger.hpp"
#include "core/MemoryStats.hpp"
#include "ui/Components.hpp"
#include "ui/Layout.hpp"
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_timer.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace krax::vm {

namespace {

inline uint16_t readU16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline int16_t readI16(const uint8_t* p) {
    return static_cast<int16_t>(readU16(p));
}

inline uint32_t readU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline int32_t readI32(const uint8_t* p) {
    return static_cast<int32_t>(readU32(p));
}

inline float readF32(const uint8_t* p) {
    const uint32_t u = readU32(p);
    float f = 0.0f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

inline uint32_t fnvMix(uint32_t h, const void* data, size_t len) {
    const auto* b = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; ++i) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}

} // namespace

// =============================================================================
// DisplayList
// =============================================================================

void DisplayList::clear() {
    count = 0;
    textUsed = 0;
    qrValid = false;
    qr = QRCode{};
}

uint16_t DisplayList::internText(const char* s) {
    if (!s) s = "";
    const size_t avail = kTextPoolBytes - textUsed;
    if (avail == 0) return 0xFFFFu;

    size_t len = strnlen(s, avail - 1u);
    const uint16_t off = textUsed;
    memcpy(textPool + off, s, len);
    textPool[off + len] = '\0';
    textUsed = static_cast<uint16_t>(off + len + 1u);
    return off;
}

bool DisplayList::push(const DrawCmd& cmd) {
    if (count >= kMaxCmds) return false;
    cmds[count++] = cmd;
    return true;
}

bool DisplayList::setQr(const char* payload) {
    qrValid = false;
    qr = QRCode{};
    if (!payload || !payload[0]) return false;
    for (uint8_t ver = 1; ver <= 4; ++ver) {
        if (lgfx_qrcode_getBufferSize(ver) > kQrBufSize) break;
        memset(qrBuf, 0, sizeof(qrBuf));
        QRCode cand{};
        if (lgfx_qrcode_initText(&cand, qrBuf, ver, ECC_LOW, payload) == 0) {
            qr = cand;
            qrValid = true;
            return true;
        }
    }
    return false;
}

uint32_t DisplayList::digest() const {
    uint32_t h = 2166136261u;
    h = fnvMix(h, &count, sizeof(count));
    if (count > 0) h = fnvMix(h, cmds, count * sizeof(DrawCmd));
    if (textUsed > 0) h = fnvMix(h, textPool, textUsed);
    h = fnvMix(h, &qrValid, sizeof(qrValid));
    if (qrValid) h = fnvMix(h, qrBuf, sizeof(qrBuf));
    return h;
}

// =============================================================================
// KraxVm Lifecycle & Validation
// =============================================================================

KraxVm::~KraxVm() {
    unload(nullptr);
}

void KraxVm::unload(ui::UiHost* host) {
    debug = {};
    if (mounted_ && host) {
        unmount(*host);
    } else if (host) {
        releaseAllHardware(*host);
    }
    delete[] bin_;
    bin_ = nullptr;
    binSize_ = 0;
    strOffsets_ = nullptr;
    funcs_ = nullptr;
    strPool_ = nullptr;
    code_ = nullptr;
    header_ = {};
    mounted_ = false;
    halted_ = false;
    stopRequested_ = false;
    keepAwake_ = false;
    dirty_ = false;
    customFooterCount_ = 0;
    dl_.clear();
}

bool KraxVm::loadFromFile(const char* path, const char* slug) {
    unload(nullptr);
    if (!path || !path[0]) {
        setError("Bad path");
        return false;
    }
    if (!ensureLittleFsMounted(true)) {
        setError("FS error");
        return false;
    }
    File f = LittleFS.open(path, FILE_READ);
    if (!f || f.isDirectory()) {
        if (f) f.close();
        setError("Open failed");
        return false;
    }
    const size_t sz = f.size();
    if (sz < sizeof(KbcHeader) || sz > kKbcMaxFileSize) {
        f.close();
        setError(sz > kKbcMaxFileSize ? "Too large (>32K)" : "Truncated KBC");
        return false;
    }
    uint8_t* buf = new (std::nothrow) uint8_t[sz];
    if (!buf) {
        f.close();
        setError("Out of memory");
        return false;
    }
    const size_t rd = f.read(buf, sz);
    f.close();
    if (rd != sz) {
        delete[] buf;
        setError("Read error");
        return false;
    }

    bin_ = buf;
    binSize_ = sz;
    snprintf(slug_, sizeof(slug_), "%s", (slug && slug[0]) ? slug : "app");
    if (!parseAndValidate()) {
        delete[] bin_;
        bin_ = nullptr;
        binSize_ = 0;
        return false;
    }
    return true;
}

bool KraxVm::load(const uint8_t* bytes, size_t size, const char* slug) {
    unload(nullptr);
    if (!bytes || size < sizeof(KbcHeader) || size > kKbcMaxFileSize) {
        setError("Bad size");
        return false;
    }
    uint8_t* buf = new (std::nothrow) uint8_t[size];
    if (!buf) {
        setError("Out of memory");
        return false;
    }
    memcpy(buf, bytes, size);
    bin_ = buf;
    binSize_ = size;
    snprintf(slug_, sizeof(slug_), "%s", (slug && slug[0]) ? slug : "app");
    if (!parseAndValidate()) {
        delete[] bin_;
        bin_ = nullptr;
        binSize_ = 0;
        return false;
    }
    return true;
}

bool KraxVm::parseAndValidate() {
    error_[0] = '\0';
    memcpy(&header_, bin_, sizeof(KbcHeader));

    if (memcmp(header_.magic, kKbcMagic, 4) != 0 || header_.version != kKbcVersion) {
        setError("Bad KBC header");
        return false;
    }
    if (header_.globalCount > kKbcMaxGlobals) {
        setError("Too many globals");
        return false;
    }
    if (header_.funcCount == 0 || header_.funcCount > kKbcMaxFuncs) {
        setError("Bad func count");
        return false;
    }

    const size_t offStrTable = sizeof(KbcHeader);
    const size_t offFuncs    = offStrTable + static_cast<size_t>(header_.strCount) * sizeof(uint16_t);
    const size_t offStrPool  = offFuncs + static_cast<size_t>(header_.funcCount) * sizeof(KbcFuncDesc);
    const size_t offCode     = offStrPool + static_cast<size_t>(header_.strPoolBytes);
    const size_t totalBytes  = offCode + static_cast<size_t>(header_.codeBytes);

    if (offFuncs < offStrTable || offStrPool < offFuncs || offCode < offStrPool ||
        totalBytes < offCode || totalBytes > binSize_) {
        setError("Corrupt KBC layout");
        return false;
    }

    strOffsets_ = header_.strCount ? reinterpret_cast<const uint16_t*>(bin_ + offStrTable) : nullptr;
    funcs_      = reinterpret_cast<const KbcFuncDesc*>(bin_ + offFuncs);
    strPool_    = header_.strPoolBytes ? (bin_ + offStrPool) : nullptr;
    code_       = header_.codeBytes ? (bin_ + offCode) : nullptr;

    for (uint16_t i = 0; i < header_.strCount; ++i) {
        const uint16_t off = strOffsets_[i];
        if (off >= header_.strPoolBytes) {
            setError("Bad string offset");
            return false;
        }
        const uint8_t* p = strPool_ + off;
        const size_t maxLen = static_cast<size_t>(header_.strPoolBytes) - off;
        if (memchr(p, '\0', maxLen) == nullptr) {
            setError("Unterminated str");
            return false;
        }
    }

    for (uint16_t i = 0; i < header_.funcCount; ++i) {
        const KbcFuncDesc& fn = funcs_[i];
        if (fn.nameStrIdx != kKbcInvalidFunc && fn.nameStrIdx >= header_.strCount) {
            setError("Bad func name");
            return false;
        }
        const uint32_t endPc = static_cast<uint32_t>(fn.entryPc) + static_cast<uint32_t>(fn.codeLen);
        if (endPc > header_.codeBytes) {
            setError("Bad func bounds");
            return false;
        }
    }

    auto validHook = [&](uint16_t idx) {
        return idx == kKbcInvalidFunc || idx < header_.funcCount;
    };
    if (!validHook(header_.fnMount) || !validHook(header_.fnTick) ||
        !validHook(header_.fnAction) || !validHook(header_.fnDraw) ||
        !validHook(header_.fnUnmount) || !validHook(header_.initFn)) {
        setError("Bad hook index");
        return false;
    }

    for (auto& g : globals_) g = Value::nil();
    for (auto& s : stack_) s = Value::nil();
    for (auto& l : locals_) l = Value::nil();
    for (auto& off : dynStrOffsets_) off = 0xFFFFu;
    for (auto& a : arrays_) {
        a.len = 0;
        a.used = false;
    }
    dynStrUsed_ = 0;
    sp_ = 0;
    localTop_ = 0;
    frameDepth_ = 0;
    halted_ = false;
    stopRequested_ = false;
    keepAwake_ = false;
    dirty_ = false;
    customFooterCount_ = 0;
    lastGasUsed_ = 0;
    peakGas_ = 0;
    lastFrameUs_ = 0;
    vmLoadPct_ = 0;
    clearVmLoad();
    dl_.clear();
    lastDlDigest_ = dl_.digest();
    return true;
}

const char* KraxVm::title() const {
    if (header_.strCount > 0 && strOffsets_ && strPool_) {
        const char* s = reinterpret_cast<const char*>(strPool_ + strOffsets_[0]);
        if (s && s[0]) return s;
    }
    return slug_[0] ? slug_ : "Add-on";
}

const char* KraxVm::description() const {
    if (header_.strCount > 1 && strOffsets_ && strPool_) {
        const char* s = reinterpret_cast<const char*>(strPool_ + strOffsets_[1]);
        if (s && s[0]) return s;
    }
    return "";
}

bool KraxVm::consumeDirty() {
    const bool d = dirty_;
    dirty_ = false;
    return d;
}

const ui::KeyHint* KraxVm::customFooterHints(size_t& outCount) const {
    outCount = customFooterCount_;
    return customFooterCount_ > 0 ? footerHints_ : nullptr;
}

void KraxVm::setCustomFooter(const char* k0, const char* l0,
                             const char* k1, const char* l1,
                             const char* k2, const char* l2, uint8_t count) {
    const char* ks[3] = {k0, k1, k2};
    const char* ls[3] = {l0, l1, l2};
    uint8_t n = 0;
    for (uint8_t i = 0; i < count && i < 3; ++i) {
        if (!ks[i] || !ls[i]) continue;
        snprintf(footerKeys_[n], sizeof(footerKeys_[n]), "%s", ks[i]);
        snprintf(footerLbls_[n], sizeof(footerLbls_[n]), "%s", ls[i]);
        footerHints_[n] = {footerKeys_[n], footerLbls_[n]};
        ++n;
    }
    customFooterCount_ = n;
}

// =============================================================================
// Value / Dynamic String / Array Pools
// =============================================================================

void KraxVm::setError(const char* msg) {
    snprintf(error_, sizeof(error_), "%s", msg ? msg : "VM error");
    halted_ = true;
    KRAX_LOGW("VM", "%s: %s", slug_, error_);
}

const char* KraxVm::resolveStr(const Value& v) const {
    if (v.type != Value::StrRef) return "";
    if (v.u < 0x8000u) {
        if (v.u < header_.strCount && strOffsets_ && strPool_) {
            return reinterpret_cast<const char*>(strPool_ + strOffsets_[v.u]);
        }
        return "";
    }
    const uint32_t slot = v.u - 0x8000u;
    if (slot < kMaxDynStrs && dynStrOffsets_[slot] != 0xFFFFu) {
        return dynStrPool_ + dynStrOffsets_[slot];
    }
    return "";
}

void KraxVm::markLive(bool* liveStrs, bool* liveArrs) const {
    uint8_t queue[kMaxArrays]{};
    uint8_t qHead = 0;
    uint8_t qTail = 0;

    auto mark = [&](const Value& v) {
        if (v.type == Value::StrRef && v.u >= 0x8000u) {
            const uint32_t slot = v.u - 0x8000u;
            if (slot < kMaxDynStrs) liveStrs[slot] = true;
        } else if (v.type == Value::ArrRef && v.u < kMaxArrays) {
            if (!liveArrs[v.u]) {
                liveArrs[v.u] = true;
                if (qTail < kMaxArrays) queue[qTail++] = static_cast<uint8_t>(v.u);
            }
        }
    };

    for (uint16_t i = 0; i < header_.globalCount; ++i) mark(globals_[i]);
    for (uint16_t i = 0; i < sp_; ++i) mark(stack_[i]);
    for (uint16_t i = 0; i < localTop_; ++i) mark(locals_[i]);

    while (qHead < qTail) {
        const auto& arr = arrays_[queue[qHead++]];
        for (uint8_t i = 0; i < arr.len; ++i) {
            mark(arr.items[i]);
        }
    }
}

void KraxVm::compactDynStrings() {
    bool liveStrs[kMaxDynStrs]{};
    bool liveArrs[kMaxArrays]{};
    markLive(liveStrs, liveArrs);

    uint8_t order[kMaxDynStrs]{};
    uint8_t count = 0;
    for (uint8_t s = 0; s < kMaxDynStrs; ++s) {
        if (!liveStrs[s] || dynStrOffsets_[s] == 0xFFFFu) {
            dynStrOffsets_[s] = 0xFFFFu;
        } else {
            order[count++] = s;
        }
    }
    // Sort active slots by current offset so in-place memmove never overlaps forward.
    for (uint8_t i = 1; i < count; ++i) {
        const uint8_t key = order[i];
        int j = static_cast<int>(i) - 1;
        while (j >= 0 && dynStrOffsets_[order[j]] > dynStrOffsets_[key]) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = key;
    }

    uint16_t writePos = 0;
    for (uint8_t i = 0; i < count; ++i) {
        const uint8_t s = order[i];
        const uint16_t oldOff = dynStrOffsets_[s];
        const size_t len = strnlen(dynStrPool_ + oldOff, kDynStrPoolLen - oldOff);
        const size_t bytes = len + 1u;
        if (writePos != oldOff) {
            memmove(dynStrPool_ + writePos, dynStrPool_ + oldOff, bytes);
            dynStrOffsets_[s] = writePos;
        }
        writePos = static_cast<uint16_t>(writePos + bytes);
    }
    dynStrUsed_ = writePos;
}

void KraxVm::gcArrays() {
    bool liveStrs[kMaxDynStrs]{};
    bool liveArrs[kMaxArrays]{};
    markLive(liveStrs, liveArrs);

    for (uint8_t i = 0; i < kMaxArrays; ++i) {
        if (!liveArrs[i]) {
            arrays_[i].used = false;
            arrays_[i].len = 0;
        }
    }
}

Value KraxVm::allocDynStr(const char* s, size_t len) {
    if (!s) s = "";
    if (len > kDynStrPoolLen / 2u) len = kDynStrPoolLen / 2u;

    auto findFreeSlot = [&]() -> int {
        for (uint8_t i = 0; i < kMaxDynStrs; ++i) {
            if (dynStrOffsets_[i] == 0xFFFFu) return i;
        }
        return -1;
    };

    int slot = findFreeSlot();
    if (slot < 0 || static_cast<size_t>(dynStrUsed_) + len + 1u > kDynStrPoolLen) {
        compactDynStrings();
        slot = findFreeSlot();
    }
    if (slot < 0 || static_cast<size_t>(dynStrUsed_) + len + 1u > kDynStrPoolLen) {
        setError("Str pool full");
        return Value::strRef(0xFFFFu);
    }

    const uint16_t off = dynStrUsed_;
    if (len > 0) memcpy(dynStrPool_ + off, s, len);
    dynStrPool_[off + len] = '\0';
    dynStrUsed_ = static_cast<uint16_t>(off + len + 1u);
    dynStrOffsets_[slot] = off;
    return Value::strRef(0x8000u | static_cast<uint32_t>(slot));
}

Value KraxVm::allocDynStr(const char* s) {
    if (!s) s = "";
    return allocDynStr(s, strlen(s));
}

KraxVm::VmArray* KraxVm::getArray(const Value& v) {
    if (v.type != Value::ArrRef || v.u >= kMaxArrays || !arrays_[v.u].used) return nullptr;
    return &arrays_[v.u];
}

const KraxVm::VmArray* KraxVm::getArray(const Value& v) const {
    if (v.type != Value::ArrRef || v.u >= kMaxArrays || !arrays_[v.u].used) return nullptr;
    return &arrays_[v.u];
}

Value KraxVm::allocArray(uint8_t initialLen) {
    auto findFree = [&]() -> int {
        for (uint8_t i = 0; i < kMaxArrays; ++i) {
            if (!arrays_[i].used) return i;
        }
        return -1;
    };
    int idx = findFree();
    if (idx < 0) {
        gcArrays();
        idx = findFree();
    }
    if (idx < 0) {
        setError("Array pool full");
        return Value::nil();
    }
    if (initialLen > kMaxArrayLen) initialLen = kMaxArrayLen;
    arrays_[idx].used = true;
    arrays_[idx].len = initialLen;
    for (uint8_t i = 0; i < initialLen; ++i) arrays_[idx].items[i] = Value::nil();
    return Value::arrRef(static_cast<uint32_t>(idx));
}

int32_t KraxVm::asInt(const Value& v) {
    switch (v.type) {
        case Value::Int:   return v.i;
        case Value::Float: return static_cast<int32_t>(v.f);
        case Value::Bool:  return v.i ? 1 : 0;
        default:           return 0;
    }
}

float KraxVm::asFloat(const Value& v) {
    switch (v.type) {
        case Value::Float: return v.f;
        case Value::Int:   return static_cast<float>(v.i);
        case Value::Bool:  return v.i ? 1.0f : 0.0f;
        default:           return 0.0f;
    }
}

bool KraxVm::isTruthy(const Value& v) {
    switch (v.type) {
        case Value::Nil:   return false;
        case Value::Bool:  return v.i != 0;
        case Value::Int:   return v.i != 0;
        case Value::Float: return v.f != 0.0f && !isnan(v.f);
        default:           return true;
    }
}

void KraxVm::valueToStr(const Value& v, char* out, size_t maxLen) const {
    if (!out || maxLen == 0) return;
    switch (v.type) {
        case Value::Nil:
            snprintf(out, maxLen, "nil");
            break;
        case Value::Bool:
            snprintf(out, maxLen, "%s", v.i ? "true" : "false");
            break;
        case Value::Int:
            snprintf(out, maxLen, "%ld", static_cast<long>(v.i));
            break;
        case Value::Float:
            if (isnan(v.f)) snprintf(out, maxLen, "nan");
            else if (isinf(v.f)) snprintf(out, maxLen, "%s", v.f < 0 ? "-inf" : "inf");
            else if (fabsf(v.f) < 2147483520.0f && fabsf(v.f - roundf(v.f)) < 1e-5f) {
                snprintf(out, maxLen, "%ld", static_cast<long>(lroundf(v.f)));
            } else {
                snprintf(out, maxLen, "%.4g", static_cast<double>(v.f));
            }
            break;
        case Value::StrRef:
            snprintf(out, maxLen, "%s", resolveStr(v));
            break;
        case Value::ArrRef:
            snprintf(out, maxLen, "[arr:%lu]", static_cast<unsigned long>(v.u));
            break;
    }
}

// =============================================================================
// Bytecode Execution Engine
// =============================================================================

bool KraxVm::push(const Value& v) {
    if (sp_ >= kMaxStack) {
        setError("Stack overflow");
        return false;
    }
    stack_[sp_++] = v;
    return true;
}

bool KraxVm::pop(Value& out) {
    if (sp_ == 0 || (frameDepth_ > 0 && sp_ <= frames_[frameDepth_ - 1].baseStack)) {
        setError("Stack underflow");
        return false;
    }
    out = stack_[--sp_];
    return true;
}

Value KraxVm::binaryArith(KbcOp op, const Value& a, const Value& b) {
    if (op == KbcOp::Div) {
        const float fb = asFloat(b);
        return Value::floating(fb == 0.0f ? 0.0f : (asFloat(a) / fb));
    }
    if (a.type == Value::Float || b.type == Value::Float) {
        const float fa = asFloat(a);
        const float fb = asFloat(b);
        switch (op) {
            case KbcOp::Add: return Value::floating(fa + fb);
            case KbcOp::Sub: return Value::floating(fa - fb);
            case KbcOp::Mul: return Value::floating(fa * fb);
            case KbcOp::Mod: return Value::floating(fb == 0.0f ? 0.0f : fmodf(fa, fb));
            default:         return Value::nil();
        }
    }
    const int64_t ia = asInt(a);
    const int64_t ib = asInt(b);
    switch (op) {
        case KbcOp::Add: return Value::integer(static_cast<int32_t>(ia + ib));
        case KbcOp::Sub: return Value::integer(static_cast<int32_t>(ia - ib));
        case KbcOp::Mul: return Value::integer(static_cast<int32_t>(ia * ib));
        case KbcOp::Mod: return Value::integer(ib == 0 ? 0 : static_cast<int32_t>(ia % ib));
        default:         return Value::nil();
    }
}

Value KraxVm::binaryCmp(KbcOp op, const Value& a, const Value& b) const {
    auto isNum = [](const Value& v) { return v.type == Value::Int || v.type == Value::Float; };
    if (op == KbcOp::Eq || op == KbcOp::Neq) {
        bool eq = false;
        if (a.type == Value::Nil && b.type == Value::Nil) {
            eq = true;
        } else if (a.type == Value::Bool && b.type == Value::Bool) {
            eq = (a.i == b.i);
        } else if (isNum(a) && isNum(b)) {
            const double da = (a.type == Value::Int) ? static_cast<double>(a.i) : static_cast<double>(a.f);
            const double db = (b.type == Value::Int) ? static_cast<double>(b.i) : static_cast<double>(b.f);
            eq = (da == db);
        } else if (a.type == Value::StrRef && b.type == Value::StrRef) {
            eq = (strcmp(resolveStr(a), resolveStr(b)) == 0);
        } else if (a.type == Value::ArrRef && b.type == Value::ArrRef) {
            eq = (a.u == b.u);
        }
        return Value::boolean(op == KbcOp::Eq ? eq : !eq);
    }

    if (a.type == Value::StrRef && b.type == Value::StrRef) {
        const int cmp = strcmp(resolveStr(a), resolveStr(b));
        switch (op) {
            case KbcOp::Lt: return Value::boolean(cmp < 0);
            case KbcOp::Le: return Value::boolean(cmp <= 0);
            case KbcOp::Gt: return Value::boolean(cmp > 0);
            case KbcOp::Ge: return Value::boolean(cmp >= 0);
            default:        return Value::boolean(false);
        }
    }

    const double da = (a.type == Value::Int) ? static_cast<double>(a.i) : static_cast<double>(asFloat(a));
    const double db = (b.type == Value::Int) ? static_cast<double>(b.i) : static_cast<double>(asFloat(b));
    switch (op) {
        case KbcOp::Lt: return Value::boolean(da < db);
        case KbcOp::Le: return Value::boolean(da <= db);
        case KbcOp::Gt: return Value::boolean(da > db);
        case KbcOp::Ge: return Value::boolean(da >= db);
        default:        return Value::boolean(false);
    }
}

Value KraxVm::binaryBit(KbcOp op, const Value& a, const Value& b) const {
    const int32_t ia = asInt(a);
    const int32_t ib = asInt(b);
    const uint32_t sh = static_cast<uint32_t>(ib) & 31u;
    switch (op) {
        case KbcOp::Band: return Value::integer(ia & ib);
        case KbcOp::Bor:  return Value::integer(ia | ib);
        case KbcOp::Bxor: return Value::integer(ia ^ ib);
        case KbcOp::Shl:  return Value::integer(static_cast<int32_t>(static_cast<uint32_t>(ia) << sh));
        case KbcOp::Shr:  return Value::integer(static_cast<int32_t>(static_cast<uint32_t>(ia) >> sh));
        default:          return Value::integer(0);
    }
}

bool KraxVm::invokeHook(ui::UiHost& host, uint16_t funcIdx, const Value* args, uint8_t argc) {
    if (!bin_ || hasError() || stopRequested_ || funcIdx == kKbcInvalidFunc) return false;
    if (funcIdx >= header_.funcCount) {
        setError("Bad hook");
        return false;
    }

    const KbcFuncDesc& entryFn = funcs_[funcIdx];
    const uint8_t slotCount = entryFn.localCount >= entryFn.argCount ? entryFn.localCount : entryFn.argCount;
    static_assert(kMaxLocals >= 256u, "kMaxLocals must fit uint8_t slotCount");

    sp_ = 0;
    localTop_ = 0;
    frameDepth_ = 1;
    frames_[0] = {funcIdx, 0, 0, 0, slotCount};
    for (uint8_t i = 0; i < slotCount; ++i) {
        locals_[i] = (i < argc && i < entryFn.argCount && args) ? args[i] : Value::nil();
    }
    localTop_ = slotCount;

    return execute(host, entryFn.entryPc, 0, false);
}

bool KraxVm::readDebugSlot(bool local, uint16_t slot, char* out, size_t size) const {
    if (!debug.paused || !frameDepth_) return false;
    const auto& f = frames_[frameDepth_ - 1];
    if (slot >= (local ? f.localCount : header_.globalCount)) return false;
    valueToStr(local ? locals_[f.localBase + slot] : globals_[slot], out, size);
    return true;
}

void KraxVm::continueDebug(ui::UiHost& host) {
    if (!debug.resume || !frameDepth_) return;
    debug.pauseTime += millis() - debug.pauseStart;
    debug.resume = debug.paused = false;
    const uint16_t root = frames_[0].funcIdx;
    if (!execute(host, debug.pc, debug.gas, true) || debug.paused || stopRequested_) return;
    if (root == header_.initFn && header_.fnMount != kKbcInvalidFunc) {
        if (!invokeHook(host, header_.fnMount, nullptr, 0) || debug.paused || stopRequested_) return;
    }
    if (root != header_.fnDraw && root != header_.fnUnmount) {
        runDrawHook(host);
        dirty_ = true;
    }
}

bool KraxVm::execute(ui::UiHost& host, uint16_t pc, uint32_t gas, bool resumed) {
    halted_ = false;

    while (!halted_ && !stopRequested_ && !hasError() && frameDepth_ > 0) {
        debug.pc = pc;
        const bool stepStop = debug.step && (pc < debug.from || pc >= debug.until);
        if (debug.session && !resumed && (stepStop || debug.breakpoint == pc)) {
            debug.pauseStart = millis();
            debug.paused = true;
            debug.step = false;
            debug.gas = gas;
            return true;
        }
        resumed = false;
        if (++gas > kGasLimit) {
            lastGasUsed_ = gas;
            if (gas > peakGas_) peakGas_ = gas;
            setError("Gas limit");
            break;
        }

        CallFrame& frame = frames_[frameDepth_ - 1];
        const KbcFuncDesc& fn = funcs_[frame.funcIdx];
        const uint32_t fnStart = fn.entryPc;
        const uint32_t fnEnd   = fnStart + fn.codeLen;

        if (pc >= fnEnd) {
            // Implicit RET at end of function
            Value ret = (sp_ > frame.baseStack) ? stack_[sp_ - 1] : Value::nil();
            sp_ = frame.baseStack;
            localTop_ = frame.localBase;
            const uint16_t retPc = frame.returnPc;
            --frameDepth_;
            if (frameDepth_ == 0) break;
            if (!push(ret)) break;
            pc = retPc;
            continue;
        }

        const auto op = static_cast<KbcOp>(code_[pc++]);
        auto needBytes = [&](uint32_t n) -> bool {
            if (static_cast<uint32_t>(pc) + n > fnEnd) {
                setError("Truncated op");
                return false;
            }
            return true;
        };

        switch (op) {
            case KbcOp::Nop:
                break;
            case KbcOp::Halt:
                halted_ = true;
                frameDepth_ = 0;
                break;
            case KbcOp::Pop: {
                Value dummy;
                if (!pop(dummy)) break;
                break;
            }
            case KbcOp::Dup: {
                if (sp_ <= frame.baseStack) {
                    setError("Stack underflow");
                    break;
                }
                push(stack_[sp_ - 1]);
                break;
            }
            case KbcOp::PushNil:
                push(Value::nil());
                break;
            case KbcOp::PushTrue:
                push(Value::boolean(true));
                break;
            case KbcOp::PushFalse:
                push(Value::boolean(false));
                break;
            case KbcOp::PushI8:
                if (!needBytes(1)) break;
                push(Value::integer(static_cast<int8_t>(code_[pc++])));
                break;
            case KbcOp::PushI32:
                if (!needBytes(4)) break;
                push(Value::integer(readI32(code_ + pc)));
                pc += 4;
                break;
            case KbcOp::PushF32:
                if (!needBytes(4)) break;
                push(Value::floating(readF32(code_ + pc)));
                pc += 4;
                break;
            case KbcOp::PushStr: {
                if (!needBytes(2)) break;
                const uint16_t idx = readU16(code_ + pc);
                pc += 2;
                if (idx >= header_.strCount) {
                    setError("Bad str idx");
                    break;
                }
                push(Value::strRef(idx));
                break;
            }
            case KbcOp::LoadL: {
                if (!needBytes(1)) break;
                const uint8_t slot = code_[pc++];
                if (slot >= frame.localCount) {
                    setError("Bad local");
                    break;
                }
                push(locals_[frame.localBase + slot]);
                break;
            }
            case KbcOp::StoreL: {
                if (!needBytes(1)) break;
                const uint8_t slot = code_[pc++];
                if (slot >= frame.localCount) {
                    setError("Bad local");
                    break;
                }
                Value v;
                if (!pop(v)) break;
                locals_[frame.localBase + slot] = v;
                break;
            }
            case KbcOp::LoadG: {
                if (!needBytes(2)) break;
                const uint16_t idx = readU16(code_ + pc);
                pc += 2;
                if (idx >= header_.globalCount) {
                    setError("Bad global");
                    break;
                }
                push(globals_[idx]);
                break;
            }
            case KbcOp::StoreG: {
                if (!needBytes(2)) break;
                const uint16_t idx = readU16(code_ + pc);
                pc += 2;
                if (idx >= header_.globalCount) {
                    setError("Bad global");
                    break;
                }
                Value v;
                if (!pop(v)) break;
                globals_[idx] = v;
                break;
            }
            case KbcOp::NewArr: {
                if (!needBytes(1)) break;
                const uint8_t cnt = code_[pc++];
                if (cnt > kMaxArrayLen) {
                    setError("Array limit");
                    break;
                }
                if (sp_ < frame.baseStack + cnt) {
                    setError("Stack underflow");
                    break;
                }
                Value arrVal = allocArray(cnt);
                if (hasError()) break;
                VmArray* arr = getArray(arrVal);
                if (!arr) {
                    setError("Array alloc");
                    break;
                }
                for (int i = static_cast<int>(cnt) - 1; i >= 0; --i) {
                    pop(arr->items[i]);
                }
                push(arrVal);
                break;
            }
            case KbcOp::GetIdx: {
                Value idxVal, objVal;
                if (!pop(idxVal) || !pop(objVal)) break;
                const int32_t idx = asInt(idxVal);
                if (objVal.type == Value::ArrRef) {
                    const VmArray* arr = getArray(objVal);
                    if (arr && idx >= 0 && static_cast<uint32_t>(idx) < arr->len) {
                        push(arr->items[idx]);
                    } else {
                        push(Value::nil());
                    }
                } else if (objVal.type == Value::StrRef) {
                    const char* s = resolveStr(objVal);
                    const size_t len = strlen(s);
                    if (idx >= 0 && static_cast<size_t>(idx) < len) {
                        push(allocDynStr(&s[idx], 1));
                    } else {
                        push(Value::nil());
                    }
                } else {
                    push(Value::nil());
                }
                break;
            }
            case KbcOp::SetIdx: {
                Value val, idxVal, objVal;
                if (!pop(val) || !pop(idxVal) || !pop(objVal)) break;
                const int32_t idx = asInt(idxVal);
                VmArray* arr = getArray(objVal);
                if (arr && idx >= 0 && static_cast<size_t>(idx) < kMaxArrayLen) {
                    while (arr->len <= static_cast<uint8_t>(idx)) {
                        arr->items[arr->len++] = Value::nil();
                    }
                    arr->items[idx] = val;
                }
                break;
            }
            case KbcOp::Add:
            case KbcOp::Sub:
            case KbcOp::Mul:
            case KbcOp::Div:
            case KbcOp::Mod: {
                Value b, a;
                if (!pop(b) || !pop(a)) break;
                push(binaryArith(op, a, b));
                break;
            }
            case KbcOp::Neg: {
                Value a;
                if (!pop(a)) break;
                if (a.type == Value::Float) push(Value::floating(-a.f));
                else push(Value::integer(-asInt(a)));
                break;
            }
            case KbcOp::Eq:
            case KbcOp::Neq:
            case KbcOp::Lt:
            case KbcOp::Le:
            case KbcOp::Gt:
            case KbcOp::Ge: {
                Value b, a;
                if (!pop(b) || !pop(a)) break;
                push(binaryCmp(op, a, b));
                break;
            }
            case KbcOp::Not: {
                Value a;
                if (!pop(a)) break;
                push(Value::boolean(!isTruthy(a)));
                break;
            }
            case KbcOp::Concat: {
                Value b, a;
                if (!pop(b) || !pop(a)) break;
                char bufA[96]{};
                char bufB[96]{};
                valueToStr(a, bufA, sizeof(bufA));
                valueToStr(b, bufB, sizeof(bufB));
                char joined[192]{};
                snprintf(joined, sizeof(joined), "%s%s", bufA, bufB);
                push(allocDynStr(joined));
                break;
            }
            case KbcOp::Band:
            case KbcOp::Bor:
            case KbcOp::Bxor:
            case KbcOp::Shl:
            case KbcOp::Shr: {
                Value b, a;
                if (!pop(b) || !pop(a)) break;
                push(binaryBit(op, a, b));
                break;
            }
            case KbcOp::Bnot: {
                Value a;
                if (!pop(a)) break;
                push(Value::integer(~asInt(a)));
                break;
            }
            case KbcOp::Jmp:
            case KbcOp::Jz:
            case KbcOp::Jnz: {
                if (!needBytes(2)) break;
                const int16_t rel = readI16(code_ + pc);
                pc += 2;
                bool take = true;
                if (op != KbcOp::Jmp) {
                    Value cond;
                    if (!pop(cond)) break;
                    const bool tr = isTruthy(cond);
                    take = (op == KbcOp::Jnz) ? tr : !tr;
                }
                if (take) {
                    const int32_t target = static_cast<int32_t>(pc) + static_cast<int32_t>(rel);
                    if (target < static_cast<int32_t>(fnStart) || target > static_cast<int32_t>(fnEnd)) {
                        setError("Bad jump");
                        break;
                    }
                    pc = static_cast<uint16_t>(target);
                }
                break;
            }
            case KbcOp::Call: {
                if (!needBytes(3)) break;
                const uint16_t calleeIdx = readU16(code_ + pc);
                const uint8_t callArgc = code_[pc + 2];
                pc += 3;
                if (calleeIdx >= header_.funcCount) {
                    setError("Bad call");
                    break;
                }
                if (frameDepth_ >= kMaxFrames) {
                    setError("Call overflow");
                    break;
                }
                if (sp_ < frame.baseStack + callArgc) {
                    setError("Stack underflow");
                    break;
                }
                const KbcFuncDesc& callee = funcs_[calleeIdx];
                const uint8_t calleeSlots = callee.localCount >= callee.argCount
                    ? callee.localCount : callee.argCount;
                if (localTop_ + calleeSlots > kMaxLocals) {
                    setError("Local overflow");
                    break;
                }
                const uint16_t argStart = static_cast<uint16_t>(sp_ - callArgc);
                const uint16_t newLocalBase = localTop_;
                for (uint8_t i = 0; i < calleeSlots; ++i) {
                    locals_[newLocalBase + i] =
                        (i < callArgc && i < callee.argCount) ? stack_[argStart + i] : Value::nil();
                }
                sp_ = argStart;
                localTop_ = static_cast<uint16_t>(newLocalBase + calleeSlots);
                frames_[frameDepth_++] = {calleeIdx, pc, sp_, newLocalBase, calleeSlots};
                pc = callee.entryPc;
                break;
            }
            case KbcOp::Ret: {
                Value ret = (sp_ > frame.baseStack) ? stack_[sp_ - 1] : Value::nil();
                sp_ = frame.baseStack;
                localTop_ = frame.localBase;
                const uint16_t retPc = frame.returnPc;
                --frameDepth_;
                if (frameDepth_ == 0) {
                    halted_ = true;
                    break;
                }
                push(ret);
                pc = retPc;
                break;
            }
            case KbcOp::Sys: {
                if (!needBytes(3)) break;
                const uint16_t sysId = readU16(code_ + pc);
                const uint8_t sysArgc = code_[pc + 2];
                pc += 3;
                if (sp_ < frame.baseStack + sysArgc) {
                    setError("Stack underflow");
                    break;
                }
                Value sysArgs[12]{};
                const uint8_t copyN = sysArgc <= 12 ? sysArgc : 12;
                const uint16_t argStart = static_cast<uint16_t>(sp_ - sysArgc);
                for (uint8_t i = 0; i < copyN; ++i) {
                    sysArgs[i] = stack_[argStart + i];
                }
                sp_ = argStart;
                const uint16_t reqPerm = requiredPermForSyscall(sysId);
                if (reqPerm == 0) {
                    setError("Bad syscall");
                    break;
                }
                if ((header_.permMask & reqPerm) == 0) {
                    setError("Perm denied");
                    break;
                }
                const Value ret = dispatchSyscall(host, sysId, sysArgs, copyN);
                if (!stopRequested_ && !hasError()) {
                    push(ret);
                }
                break;
            }
            default:
                setError("Bad opcode");
                break;
        }
    }

    sp_ = 0;
    localTop_ = 0;
    frameDepth_ = 0;
    lastGasUsed_ = gas;
    if (gas > peakGas_) peakGas_ = gas;
    return !hasError();
}

bool KraxVm::runDrawHook(ui::UiHost& host) {
    if (header_.fnDraw == kKbcInvalidFunc || hasError() || stopRequested_) return false;
    dl_.clear();
    const KbcFuncDesc& fn = funcs_[header_.fnDraw];
    Value args[2] = {Value::nil(), Value::nil()};
    const uint8_t n = fn.argCount <= 2 ? fn.argCount : 2;
    const bool ok = invokeHook(host, header_.fnDraw, args, n);
    const uint32_t d = dl_.digest();
    if (d != lastDlDigest_) {
        lastDlDigest_ = d;
        dirty_ = true;
    }
    return ok;
}

bool KraxVm::mount(ui::UiHost& host, const char* slug) {
    if (!bin_) return false;
    if (slug && slug[0]) snprintf(slug_, sizeof(slug_), "%s", slug);
    mounted_ = true;
    dirty_ = true;

    if (header_.initFn != kKbcInvalidFunc) {
        if (!invokeHook(host, header_.initFn, nullptr, 0)) {
            releaseAllHardware(host);
            return false;
        }
    }
    if (debug.paused) return true;
    if (!stopRequested_ && !hasError() && header_.fnMount != kKbcInvalidFunc) {
        const KbcFuncDesc& fn = funcs_[header_.fnMount];
        Value arg = Value::nil();
        if (!invokeHook(host, header_.fnMount, &arg, fn.argCount > 0 ? 1 : 0)) {
            releaseAllHardware(host);
            return false;
        }
    }
    if (debug.paused) return true;
    if (!stopRequested_ && !hasError() && header_.fnDraw != kKbcInvalidFunc) {
        runDrawHook(host);
    } else {
        lastDlDigest_ = dl_.digest();
    }
    if (hasError() || stopRequested_) {
        releaseAllHardware(host);
    }
    return !hasError();
}

void KraxVm::tick(ui::UiHost& host, uint32_t nowMs) {
    if (!mounted_ || hasError() || stopRequested_) return;
    if (debug.paused) { continueDebug(host); return; }
    const int64_t t0 = esp_timer_get_time();
    if (header_.fnTick != kKbcInvalidFunc) {
        const KbcFuncDesc& fn = funcs_[header_.fnTick];
        Value args[2]{};
        uint8_t argc = 0;
        if (fn.argCount == 1) {
            args[0] = Value::integer(static_cast<int32_t>(nowMs));
            argc = 1;
        } else if (fn.argCount >= 2) {
            args[0] = Value::nil();
            args[1] = Value::integer(static_cast<int32_t>(nowMs));
            argc = 2;
        }
        invokeHook(host, header_.fnTick, args, argc);
    }
    if (debug.paused) return;
    if (!hasError() && !stopRequested_ && header_.fnDraw != kKbcInvalidFunc) {
        runDrawHook(host);
    } else if (header_.fnDraw == kKbcInvalidFunc) {
        const uint32_t d = dl_.digest();
        if (d != lastDlDigest_) {
            lastDlDigest_ = d;
            dirty_ = true;
        }
    }
    const int64_t t1 = esp_timer_get_time();
    lastFrameUs_ = t1 > t0 ? static_cast<uint32_t>(t1 - t0) : 0;
    const uint32_t gasPct = (lastGasUsed_ * 100u) / kGasLimit;
    const uint32_t timePct = (lastFrameUs_ * 100u) / 33000u; // 33 ms tick budget
    const uint8_t rawLoad = static_cast<uint8_t>((gasPct > timePct ? gasPct : timePct) > 100u
        ? 100u : (gasPct > timePct ? gasPct : timePct));
    vmLoadPct_ = static_cast<uint8_t>((vmLoadPct_ * 2u + rawLoad) / 3u);
    recordVmLoad(true, lastGasUsed_, peakGas_, lastFrameUs_, vmLoadPct_);
    if (hasError() || stopRequested_) {
        releaseAllHardware(host);
    }
}

void KraxVm::dispatchAction(ui::UiHost& host, const ui::InputAction& action) {
    if (!mounted_ || hasError() || stopRequested_) return;

    if (debug.paused) return;
    lastActionKind_ = static_cast<uint8_t>(action.kind);
    lastActionCh_ = action.ch;
    lastActionRepeat_ = action.repeat;

    if (header_.fnAction != kKbcInvalidFunc) {
        const KbcFuncDesc& fn = funcs_[header_.fnAction];
        Value args[3]{};
        uint8_t argc = 0;
        if (fn.argCount == 1) {
            args[0] = Value::integer(static_cast<int32_t>(action.kind));
            argc = 1;
        } else if (fn.argCount == 2) {
            args[0] = Value::nil();
            args[1] = Value::integer(static_cast<int32_t>(action.kind));
            argc = 2;
        } else if (fn.argCount >= 3) {
            char chStr[2] = {action.ch, '\0'};
            args[0] = Value::integer(static_cast<int32_t>(action.kind));
            args[1] = action.ch ? allocDynStr(chStr, 1) : allocDynStr("", 0);
            args[2] = Value::boolean(action.repeat);
            argc = 3;
        }
        invokeHook(host, header_.fnAction, args, argc);
    }

    if (debug.paused) return;
    if (!hasError() && !stopRequested_ && header_.fnDraw != kKbcInvalidFunc) {
        runDrawHook(host);
    } else if (header_.fnDraw == kKbcInvalidFunc) {
        const uint32_t d = dl_.digest();
        if (d != lastDlDigest_) {
            lastDlDigest_ = d;
            dirty_ = true;
        }
    }
    if (hasError() || stopRequested_) {
        releaseAllHardware(host);
    }
}

void KraxVm::unmount(ui::UiHost& host) {
    if (!mounted_) {
        releaseAllHardware(host);
        return;
    }
    if (!hasError() && header_.fnUnmount != kKbcInvalidFunc) {
        const KbcFuncDesc& fn = funcs_[header_.fnUnmount];
        Value arg = Value::nil();
        invokeHook(host, header_.fnUnmount, &arg, fn.argCount > 0 ? 1 : 0);
    }
    mounted_ = false;
    releaseAllHardware(host);
}

// =============================================================================
// Native Retained DisplayList Renderer (Zero VM execution in onDraw)
// =============================================================================

void KraxVm::renderDisplayList(const ui::UiHost& host, ui::BandPainter& p) const {
    const auto& t = host.theme();
    const auto& panel = host.profile().panelRect();
    const int16_t oy = ui::Layout::kContentY;

    if (hasError()) {
        ui::drawCard(p, t, panel);
        p.drawTextMidCentered("VM Stopped", panel.midX(), static_cast<int16_t>(panel.midY() - 12),
                              t.danger, ui::FontRole::Title);
        p.drawTextMidCentered(error_, panel.midX(), static_cast<int16_t>(panel.midY() + 6),
                              t.textPrimary, ui::FontRole::Mono);
        p.drawTextMidCentered("Press Esc / G0", panel.midX(), static_cast<int16_t>(panel.midY() + 24),
                              t.textDim, ui::FontRole::Micro);
        return;
    }

    for (uint16_t i = 0; i < dl_.count; ++i) {
        const DrawCmd& c = dl_.cmds[i];
        switch (c.op) {
            case DrawOp::Clear:
                if (c.flags & 0x01u) {
                    p.fillRect(0, oy, ui::Layout::kW, ui::Layout::kContentH, c.color);
                }
                break;
            case DrawOp::FillRect:
                p.fillRect(c.x, static_cast<int16_t>(oy + c.y), c.w, c.h, c.color);
                break;
            case DrawOp::DrawRect:
                p.drawRect(c.x, static_cast<int16_t>(oy + c.y), c.w, c.h, c.color);
                break;
            case DrawOp::FillRound:
                p.fillRoundRect(c.x, static_cast<int16_t>(oy + c.y), c.w, c.h, c.p1, c.color);
                break;
            case DrawOp::DrawRound:
                p.drawRoundRect(c.x, static_cast<int16_t>(oy + c.y), c.w, c.h, c.p1, c.color);
                break;
            case DrawOp::FillCircle:
                p.fillCircle(c.x, static_cast<int16_t>(oy + c.y), c.w, c.color);
                break;
            case DrawOp::DrawCircle:
                p.drawCircle(c.x, static_cast<int16_t>(oy + c.y), c.w, c.color);
                break;
            case DrawOp::Line:
                p.drawLine(c.x, static_cast<int16_t>(oy + c.y),
                           c.w, static_cast<int16_t>(oy + c.h), c.color);
                break;
            case DrawOp::Pixel:
                p.drawPixel(c.x, static_cast<int16_t>(oy + c.y), c.color);
                break;
            case DrawOp::Text: {
                if (c.textOff >= dl_.textUsed) break;
                const char* txt = dl_.textPool + c.textOff;
                const uint8_t roleIdx = c.flags & 0x07u;
                const auto role = static_cast<ui::FontRole>(roleIdx <= 5u ? roleIdx : 1u);
                const uint8_t align = (c.flags >> 4) & 0x03u;
                const uint16_t fg = (c.flags & 0x80u) ? t.textPrimary : c.color;
                const int16_t ty = static_cast<int16_t>(oy + c.y);
                if (align == 1u) {
                    p.drawTextCentered(txt, c.x, ty, fg, role);
                } else if (align == 2u) {
                    p.drawTextRight(txt, c.x, ty, fg, role);
                } else {
                    p.drawText(txt, c.x, ty, fg, role);
                }
                break;
            }
            case DrawOp::Bar: {
                const uint8_t pct = c.p1 < 0 ? 0 : (c.p1 > 100 ? 100 : static_cast<uint8_t>(c.p1));
                const uint16_t col = (c.flags & 0x80u) ? t.accentBright : c.color;
                const ui::Rect barR{c.x, static_cast<int16_t>(oy + c.y), c.w, c.h};
                if (c.flags & 0x40u) {
                    const int16_t rad = static_cast<int16_t>(barR.h / 2);
                    p.fillRoundRect(barR, rad, c.bgColor);
                    if (pct > 0) {
                        const int16_t fillW = static_cast<int16_t>((barR.w * pct) / 100);
                        if (fillW > 0) {
                            p.fillRoundRect({barR.x, barR.y, fillW, barR.h}, rad, col);
                        }
                    }
                } else {
                    ui::drawProgressBar(p, t, barR, pct, col);
                }
                break;
            }
            case DrawOp::Qr: {
                const int16_t qy = static_cast<int16_t>(oy + c.y);
                const ui::Rect box{c.x, qy, c.w, c.w};
                if (!p.intersects(box.y, box.h)) break;
                const uint16_t paper = (c.flags & 0x01u) ? c.bgColor : t.qrPaper();
                const uint16_t ink = (c.flags & 0x02u) ? c.color : t.qrInk();
                p.fillRoundRect(box, 4, paper);
                if (dl_.qrValid && dl_.qr.size > 0) {
                    const int16_t avail = static_cast<int16_t>(box.w - 8);
                    const int16_t modPx = static_cast<int16_t>(avail / dl_.qr.size);
                    if (modPx >= 1) {
                        const int16_t drawn = static_cast<int16_t>(dl_.qr.size * modPx);
                        const int16_t ox = static_cast<int16_t>(box.x + (box.w - drawn) / 2);
                        const int16_t qoy = static_cast<int16_t>(box.y + (box.w - drawn) / 2);
                        for (uint_fast8_t my = 0; my < dl_.qr.size; ++my) {
                            const int16_t py = static_cast<int16_t>(qoy + my * modPx);
                            if (!p.intersects(py, modPx)) continue;
                            for (uint_fast8_t mx = 0; mx < dl_.qr.size; ++mx) {
                                if (lgfx_qrcode_getModule(const_cast<QRCode*>(&dl_.qr), mx, my)) {
                                    p.fillRect(static_cast<int16_t>(ox + mx * modPx), py, modPx, modPx, ink);
                                }
                            }
                        }
                    }
                }
                break;
            }
            case DrawOp::Hero: {
                ui::HeroBannerSpec spec{};
                spec.valueText = (c.textOff < dl_.textUsed) ? (dl_.textPool + c.textOff) : "";
                spec.subText = (c.p1 >= 0 && static_cast<uint16_t>(c.p1) < dl_.textUsed)
                    ? (dl_.textPool + static_cast<uint16_t>(c.p1))
                    : "";
                if (c.w >= 0) {
                    spec.hasProgress = true;
                    spec.progressPct = c.w > 100 ? 100 : static_cast<uint8_t>(c.w);
                }
                if (c.flags & 0x04u) {
                    spec.hasByteMood = true;
                    spec.mood = static_cast<ui::ByteMood>(c.flags & 0x03u);
                }
                ui::drawHeroBanner(p, t, {panel.x, panel.y, panel.w, 48}, spec);
                break;
            }
            case DrawOp::Card: {
                const ui::Rect cardR{c.x, static_cast<int16_t>(oy + c.y), c.w, c.h};
                ui::drawCard(p, t, cardR, (c.flags & 0x01u) != 0);
                if (c.flags & 0x02u) {
                    const char* titleTxt = (c.textOff < dl_.textUsed) ? (dl_.textPool + c.textOff) : "";
                    const char* bodyTxt = (c.p1 >= 0 && static_cast<uint16_t>(c.p1) < dl_.textUsed)
                        ? (dl_.textPool + static_cast<uint16_t>(c.p1))
                        : "";
                    if (titleTxt[0]) {
                        p.drawTextEllipsized(titleTxt, static_cast<int16_t>(cardR.x + 8),
                                             static_cast<int16_t>(cardR.y + 6),
                                             static_cast<int16_t>(cardR.w - 16), t.textPrimary, ui::FontRole::Title);
                    }
                    if (bodyTxt[0]) {
                        p.drawTextEllipsized(bodyTxt, static_cast<int16_t>(cardR.x + 8),
                                             static_cast<int16_t>(cardR.y + 22),
                                             static_cast<int16_t>(cardR.w - 16), t.textSecondary, ui::FontRole::Body);
                    }
                }
                break;
            }
        }
    }
}

} // namespace krax::vm
