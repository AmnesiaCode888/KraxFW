#pragma once

#include <cstddef>
#include <cstdint>

namespace krax::vm {

constexpr char     kKbcMagic[4]    = {'K', 'B', 'C', '1'};
constexpr uint8_t  kKbcVersion     = 1;
constexpr size_t   kKbcMaxFileSize = 32768;
constexpr size_t   kKbcMaxGlobals  = 128;
constexpr size_t   kKbcMaxFuncs    = 64;
constexpr uint16_t kKbcInvalidFunc = 0xFFFFu;

namespace KbcFlag {
constexpr uint8_t WantsRawKeys = 0x01;
} // namespace KbcFlag

namespace KbcPerm {
constexpr uint16_t Ui      = 0x0001;
constexpr uint16_t Storage = 0x0002;
constexpr uint16_t Led     = 0x0004;
constexpr uint16_t Audio   = 0x0008;
constexpr uint16_t Mic     = 0x0010;
constexpr uint16_t Ir      = 0x0020;
constexpr uint16_t Imu     = 0x0040;
constexpr uint16_t Power   = 0x0080;
constexpr uint16_t Bus     = 0x0100;
constexpr uint16_t Wifi    = 0x0200;
constexpr uint16_t Ble     = 0x0400;
constexpr uint16_t Hid     = 0x0800;
} // namespace KbcPerm

struct KbcHeader {
    char     magic[4];
    uint8_t  version;
    uint8_t  flags;
    uint16_t permMask;
    uint16_t globalCount;
    uint16_t strCount;
    uint16_t strPoolBytes;
    uint16_t funcCount;
    uint16_t fnMount;
    uint16_t fnTick;
    uint16_t fnAction;
    uint16_t fnDraw;
    uint16_t fnUnmount;
    uint16_t initFn;
    uint32_t codeBytes;
};
static_assert(sizeof(KbcHeader) == 32, "KbcHeader must be 32 bytes");

struct KbcFuncDesc {
    uint16_t nameStrIdx;
    uint8_t  argCount;
    uint8_t  localCount;
    uint16_t entryPc;
    uint16_t codeLen;
};
static_assert(sizeof(KbcFuncDesc) == 8, "KbcFuncDesc must be 8 bytes");

enum class KbcOp : uint8_t {
    Nop        = 0x00,
    Halt       = 0x01,
    Pop        = 0x02,
    Dup        = 0x03,
    PushNil    = 0x04,
    PushTrue   = 0x05,
    PushFalse  = 0x06,
    PushI8     = 0x07,
    PushI32    = 0x08,
    PushF32    = 0x09,
    PushStr    = 0x0A,
    LoadL      = 0x0B,
    StoreL     = 0x0C,
    LoadG      = 0x0D,
    StoreG     = 0x0E,
    NewArr     = 0x0F,
    GetIdx     = 0x10,
    SetIdx     = 0x11,
    Add        = 0x12,
    Sub        = 0x13,
    Mul        = 0x14,
    Div        = 0x15,
    Mod        = 0x16,
    Neg        = 0x17,
    Eq         = 0x18,
    Neq        = 0x19,
    Lt         = 0x1A,
    Le         = 0x1B,
    Gt         = 0x1C,
    Ge         = 0x1D,
    Not        = 0x1E,
    Concat     = 0x1F,
    Band       = 0x20,
    Bor        = 0x21,
    Bxor       = 0x22,
    Bnot       = 0x23,
    Shl        = 0x24,
    Shr        = 0x25,
    Jmp        = 0x26,
    Jz         = 0x27,
    Jnz        = 0x28,
    Call       = 0x29,
    Ret        = 0x2A,
    Sys        = 0x2B,
};

namespace KbcSys {
// GFX (0x0001..0x000D)
constexpr uint16_t GfxClear      = 0x0001;
constexpr uint16_t GfxFillRect   = 0x0002;
constexpr uint16_t GfxDrawRect   = 0x0003;
constexpr uint16_t GfxFillRound  = 0x0004;
constexpr uint16_t GfxDrawRound  = 0x0005;
constexpr uint16_t GfxFillCircle = 0x0006;
constexpr uint16_t GfxDrawCircle = 0x0007;
constexpr uint16_t GfxLine       = 0x0008;
constexpr uint16_t GfxPixel      = 0x0009;
constexpr uint16_t GfxText       = 0x000A;
constexpr uint16_t GfxBar        = 0x000B;
constexpr uint16_t GfxQr         = 0x000C;
constexpr uint16_t GfxRgb565     = 0x000D;

// UI (0x0010..0x0017)
constexpr uint16_t UiToast       = 0x0010;
constexpr uint16_t UiInvalidate  = 0x0011;
constexpr uint16_t UiHero        = 0x0012;
constexpr uint16_t UiCard        = 0x0013;
constexpr uint16_t UiFooter      = 0x0014;
constexpr uint16_t UiTheme       = 0x0015;
constexpr uint16_t UiWidth       = 0x0016;
constexpr uint16_t UiHeight      = 0x0017;

// Input (0x001A..0x001D)
constexpr uint16_t InputKind     = 0x001A;
constexpr uint16_t InputCh       = 0x001B;
constexpr uint16_t InputRepeat   = 0x001C;
constexpr uint16_t InputG0       = 0x001D;

// LED (0x0020..0x0022)
constexpr uint16_t LedSet        = 0x0020;
constexpr uint16_t LedHsv        = 0x0021;
constexpr uint16_t LedOff        = 0x0022;

// Audio & Mic (0x0024..0x0028)
constexpr uint16_t AudioTone     = 0x0024;
constexpr uint16_t AudioStop     = 0x0025;
constexpr uint16_t MicStart      = 0x0026;
constexpr uint16_t MicLevel      = 0x0027;
constexpr uint16_t MicStop       = 0x0028;

// IR TX (0x002A..0x002C)
constexpr uint16_t IrNec         = 0x002A;
constexpr uint16_t IrSamsung     = 0x002B;
constexpr uint16_t IrSony        = 0x002C;

// IMU BMI270 (0x0030..0x0038)
constexpr uint16_t ImuOk         = 0x0030;
constexpr uint16_t ImuAx         = 0x0031;
constexpr uint16_t ImuAy         = 0x0032;
constexpr uint16_t ImuAz         = 0x0033;
constexpr uint16_t ImuPitch      = 0x0034;
constexpr uint16_t ImuRoll       = 0x0035;
constexpr uint16_t ImuGx         = 0x0036;
constexpr uint16_t ImuGy         = 0x0037;
constexpr uint16_t ImuGz         = 0x0038;

// Power (0x003A..0x003D)
constexpr uint16_t PowerPct      = 0x003A;
constexpr uint16_t PowerMv       = 0x003B;
constexpr uint16_t PowerCharging = 0x003C;
constexpr uint16_t PowerKeepAwake= 0x003D;

// Sys & Store (0x0040..0x0045)
constexpr uint16_t SysMillis     = 0x0040;
constexpr uint16_t SysHeapFree   = 0x0041;
constexpr uint16_t SysFw         = 0x0042;
constexpr uint16_t SysExit       = 0x0043;
constexpr uint16_t StoreGet      = 0x0044;
constexpr uint16_t StoreSet      = 0x0045;

// Math & Str (0x0048..0x0053)
constexpr uint16_t MathSin       = 0x0048;
constexpr uint16_t MathCos       = 0x0049;
constexpr uint16_t MathSqrt      = 0x004A;
constexpr uint16_t MathAbs       = 0x004B;
constexpr uint16_t MathMin       = 0x004C;
constexpr uint16_t MathMax       = 0x004D;
constexpr uint16_t MathRand      = 0x004E;
constexpr uint16_t MathFloor     = 0x004F;
constexpr uint16_t StrLen        = 0x0050;
constexpr uint16_t StrSub        = 0x0051;
constexpr uint16_t StrNum        = 0x0052;
constexpr uint16_t StrStr        = 0x0053;

// Grove GPIO & I2C (0x0058..0x005E)
constexpr uint16_t GpioMode      = 0x0058;
constexpr uint16_t GpioRead      = 0x0059;
constexpr uint16_t GpioWrite     = 0x005A;
constexpr uint16_t GpioAdc       = 0x005B;
constexpr uint16_t I2cProbe      = 0x005C;
constexpr uint16_t I2cRead       = 0x005D;
constexpr uint16_t I2cWrite      = 0x005E;

// Radio & HID (0x0060..0x006D)
constexpr uint16_t WifiConnected = 0x0060;
constexpr uint16_t WifiRssi      = 0x0061;
constexpr uint16_t WifiIp        = 0x0062;
constexpr uint16_t WifiScan      = 0x0063;
constexpr uint16_t WifiSsid      = 0x0064;
constexpr uint16_t WifiApRssi    = 0x0065;
constexpr uint16_t BleAdv        = 0x0068;
constexpr uint16_t BleStop       = 0x0069;
constexpr uint16_t HidReady      = 0x006A;
constexpr uint16_t HidType       = 0x006B;
constexpr uint16_t HidKey        = 0x006C;
constexpr uint16_t HidMouse      = 0x006D;
} // namespace KbcSys

} // namespace krax::vm
