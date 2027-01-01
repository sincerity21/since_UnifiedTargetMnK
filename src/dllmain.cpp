// UnifiedTargetMnK v1.3.0 by sincerity2103 — Native Win64 C++ mod for Ace Combat 7: Skies Unknown.
//
// Combines Change Target (tap) and Highlight/Track Target (hold) onto a single
// Mouse & Keyboard key — matching gamepad Y/Triangle, Ace Combat 6, and Ace Combat 8.
//
// Hooks (4 total, zero overlap with TrueOrdnance / AutoSpw / CustomSPW):
//   1. Options_BindKeys (0x00600210, 15 B RIP-independent)
//        When slot 0x12 (INP_CameraTrackTarget) is registered for keyboard or mouse,
//        mirrors FOptionsSaveData::SwitchTargetKey (+0x23) and optional SwitchTargetKey2
//        (+0x50) through AC7's own BindKeys routine (full FKey + KeyDetails refcounting).
//   2. APlayerPlane_OnTrackPressed (0x00822A10, 32 B full leaf replacement)
//        Applies or restores the optional HoldThresholdSeconds override on
//        UTargetSelectionComponent::SelectTargetTimeLimit (+0x1E0) and resets HoldTimer.
//   3. FWindowsApplication::ProcessDeferredMessage (0x00A863F0, 16 B RIP-independent)
//        Fixes an AC7 engine omission where WM_{L,R,M,X}BUTTONDBLCLK (0x0203/0x0206/
//        0x0209/0x020D, emitted on rapid mouse clicks because UnrealWindow uses CS_DBLCLKS)
//        dispatches Slate OnMouseDoubleClick without invoking CustomMouseButtonDelegate
//        ([this+0x350] -> CKM::SetMouseButton(btn, true)), dropping every 2nd rapid click
//        and any hold-to-highlight started within Windows' double-click window.
//   4. UCameraFocusTargetComponent::TickComponent (0x00420170, 19 B RIP-independent)
//        Synchronizes standard 3rd-person/Cockpit/HUD focus-camera hold gating (hardcoded
//        0.25f at 0x004202BC) with HoldThresholdSeconds without patching shared .rdata,
//        and applies live-reloaded SelectTargetTimeLimit immediately on the next tick.
//
// Static CRT (/MT), imports ONLY KERNEL32.dll, ABI-neutral luaopen_UnifiedTargetMnK.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <share.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "ac7_offsets.h"
#include "config.h"
#include "trampoline.h"
#ifdef AC7_ENABLE_PORTABLE
#include "utm_resolver.h"
#include "portable/trampoline_v2.h"
#endif

namespace {

constexpr const char* kVersion = "1.3.0";
constexpr const char* kAuthor  = "sincerity2103";

using FnBindKeys = void(__fastcall*)(
    void*    options,
    ac7::i32 deviceType,
    ac7::i32 slot,
    float    scale,
    ac7::u8  key1,
    ac7::u8  key2);

using FnApplyKeyboardKeyAssign = void(__fastcall*)(
    void* options,
    bool  bIncludeMouse,
    bool  bForceRebuild);

using FnProcessDeferredMessage = ac7::i32(__fastcall*)(
    void*                              winApp,
    const ac7::FDeferredWindowsMessage* msg);

using FnFocusTargetTick = void(__fastcall*)(
    void*    comp,
    float    deltaTime,
    ac7::i32 tickType,
    void*    thisTickFunction);

using FnDelegateIsBound = ac7::u8(__fastcall*)(const void* delegateBase);
using FnMouseButtonDelegateExec = void(__fastcall*)(void* instance, ac7::i32 button, ac7::u8 bPressed);
using FnShouldProcessUserInput = ac7::u8(__fastcall*)(void* msgHandler, const ac7::FSharedPtrArg* window);
using FnRefDestroyObject = void(__fastcall*)(ac7::FRefControllerFast* rc);
using FnRefDestroySelf = void(__fastcall*)(ac7::FRefControllerFast* rc, ac7::u32 bDelete);

using FnStaticClass = ac7::UStructBase*(__fastcall*)();
using FnFNameToString = void(__fastcall*)(const ac7::FName* name, ac7::FString* outStr);
using FnFMemoryFree = void(__fastcall*)(void* ptr);
using FnGetFirstPlayerController = void*(__fastcall*)(void* world, ac7::i32 index);
using FnForceRebuildingKeyMaps = void(__fastcall*)(void* playerInput, bool bRestoreDefaults);
using FnViewportGetWorld = void*(__fastcall*)(void* viewport);

struct State {
    CRITICAL_SECTION cs;
    bool             csReady       = false;
    HMODULE          selfModule    = nullptr;
    ac7::u8*         gameBase      = nullptr;
    std::wstring     modDir;
    std::wstring     iniPath;
    std::wstring     logPath;
    FILE*            logFile       = nullptr;

    bool             initialized   = false;
    bool             active        = false;
    int              hooksCount    = 0;

    utm::Config      cfg;
    ac7::u32         cfgGeneration = 1;
#ifdef AC7_ENABLE_PORTABLE
    utm::ResolvedSymbols     syms = utm::MakeNov2022Symbols();
    ac7p::NearTrampolinePool pool;
    ac7p::PortableDetour     detBindKeys;
    ac7p::PortableDetour     detTrackPressed;
    ac7p::PortableDetour     detProcessDeferredMsg;
    ac7p::PortableDetour     detFocusTargetTick;
#else
    hook::TrampolinePool pool;
    hook::Detour     detBindKeys;
    hook::Detour     detTrackPressed;
    hook::Detour     detProcessDeferredMsg;
    hook::Detour     detFocusTargetTick;
#endif
    std::atomic<ac7::i32> inFlight{ 0 };

    void*            lastOptions      = nullptr;
    ac7::u32         mirrorCount      = 0;
    ac7::u32         dblClkFixedCount = 0;
    ac7::u8          lastSwKey1       = 0;
    ac7::u8          lastSwKey2       = 0;
    ac7::u8          lastTrKey1       = 0;
    ac7::u8          lastTrKey2       = 0;

    // Hold-threshold tracking for live reload/restore without losing stock Blueprint value.
    void*                 lastTgtComp     = nullptr;
    ac7::u32              appliedTgtGen   = 0;
    float                 stockLimit      = 0.0f;
    float                 appliedLimit    = 0.0f;
    bool                  hasStockLimit   = false;
    bool                  limitOverridden = false;
    utm::FocusHoldTracker focusTracker;
};

State g_State;

#ifdef AC7_ENABLE_PORTABLE
inline ac7::u32 RvaApplyKeyboard()    { return g_State.syms.applyKeyboardKeyAssign; }
inline ac7::u32 RvaDelegateIsBound()  { return g_State.syms.delegateIsBound; }
inline ac7::u32 RvaNimbusGiStatic()   { return g_State.syms.nimbusGameInstStaticCls; }
inline ac7::u32 RvaFMemoryFree()      { return g_State.syms.fmemoryFree; }
inline ac7::u32 RvaFNameToString()    { return g_State.syms.fnameToString; }
inline ac7::u32 RvaGetFirstPC()       { return g_State.syms.getFirstPlayerController; }
inline ac7::u32 RvaForceRebuildMaps() { return g_State.syms.forceRebuildKeyMaps; }
inline ac7::u32 RvaKeyTable()         { return g_State.syms.gKeyTable; }
inline ac7::u32 RvaEngine()           { return g_State.syms.gEngine; }
inline std::size_t OffPlaneInput()    { return g_State.syms.offPlaneInputEnabled; }
inline std::size_t OffPlaneTgtSel()   { return g_State.syms.offPlaneTargetSel; }
inline std::size_t OffTgtHoldTimer()  { return g_State.syms.offTgtSelHoldTimer; }
#else
inline ac7::u32 RvaApplyKeyboard()    { return ac7::rva::Options_ApplyKeyboardKeyAssign; }
inline ac7::u32 RvaDelegateIsBound()  { return ac7::rva::FDelegate_IsBound; }
inline ac7::u32 RvaNimbusGiStatic()   { return ac7::rva::UNimbusGameInstance_StaticClass; }
inline ac7::u32 RvaFMemoryFree()      { return ac7::rva::FMemory_Free; }
inline ac7::u32 RvaFNameToString()    { return ac7::rva::FName_ToString; }
inline ac7::u32 RvaGetFirstPC()       { return ac7::rva::GetFirstPlayerController; }
inline ac7::u32 RvaForceRebuildMaps() { return ac7::rva::UPlayerInput_ForceRebuildMaps; }
inline ac7::u32 RvaKeyTable()         { return ac7::rva::g_KeyTable; }
inline ac7::u32 RvaEngine()           { return ac7::rva::g_Engine; }
inline std::size_t OffPlaneInput()    { return ac7::kPlane_bInputEnabled; }
inline std::size_t OffPlaneTgtSel()   { return ac7::kPlane_TargetSelectionComp; }
inline std::size_t OffTgtHoldTimer()  { return ac7::kTgtSel_HoldTimer; }
#endif

struct CsLock {
    explicit CsLock(CRITICAL_SECTION& c) : cs(c) { ::EnterCriticalSection(&cs); }
    ~CsLock() { ::LeaveCriticalSection(&cs); }
    CsLock(const CsLock&) = delete;
    CsLock& operator=(const CsLock&) = delete;
    CRITICAL_SECTION& cs;
};

struct InFlightGuard {
    explicit InFlightGuard(std::atomic<ac7::i32>& c) : counter(c) {
        counter.fetch_add(1, std::memory_order_acquire);
    }
    ~InFlightGuard() {
        counter.fetch_sub(1, std::memory_order_release);
    }
    InFlightGuard(const InFlightGuard&) = delete;
    InFlightGuard& operator=(const InFlightGuard&) = delete;
    std::atomic<ac7::i32>& counter;
};

bool ReadLoadedPe64Info(const ac7::u8* base, ac7::u32* outStamp, ac7::u32* outSizeOfImage) {
    if (!base || !hook::IsCommittedReadable(base, 0x40u)) {
        return false;
    }
    ac7::u32 e_lfanew = 0;
    for (int i = 0; i < 4; ++i) {
        e_lfanew |= static_cast<ac7::u32>(base[0x3C + i]) << (i * 8);
    }
    if (e_lfanew < 0x40u || e_lfanew > 0x1000u) {
        return false;
    }
    const std::size_t headerEnd = static_cast<std::size_t>(e_lfanew) + 0x108u;
    if (!hook::IsCommittedReadable(base + e_lfanew, 0x108u)) {
        return false;
    }
    return ac7::ReadPe64ImageInfo(base, headerEnd, outStamp, outSizeOfImage);
}

void InitPaths(HMODULE mod) {
    wchar_t buf[MAX_PATH * 4] = {};
    const DWORD len = ::GetModuleFileNameW(mod, buf, static_cast<DWORD>(_countof(buf)));
    std::wstring full(buf, len);
    const std::size_t slash = full.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        g_State.modDir = full.substr(0, slash);
    } else {
        g_State.modDir = L".";
    }
    g_State.iniPath = g_State.modDir + L"\\UnifiedTargetMnK.ini";
    g_State.logPath = g_State.modDir + L"\\UnifiedTargetMnK.log";
}

void OpenLog() {
    if (g_State.logFile) {
        std::fclose(g_State.logFile);
        g_State.logFile = nullptr;
    }
    // Shared read access (_SH_DENYWR) so users can read/tail UnifiedTargetMnK.log live while AC7 runs.
    g_State.logFile = ::_wfsopen(g_State.logPath.c_str(), L"w", _SH_DENYWR);
}

void CloseLog() {
    if (g_State.logFile) {
        std::fflush(g_State.logFile);
        std::fclose(g_State.logFile);
        g_State.logFile = nullptr;
    }
}

void LogLineV(const char* fmt, std::va_list args) {
    if (!g_State.logFile) {
        return;
    }
    SYSTEMTIME st = {};
    ::GetLocalTime(&st);
    char msg[1024] = {};
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    std::fprintf(g_State.logFile, "[%02u:%02u:%02u.%03u] %s\n",
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);
    std::fflush(g_State.logFile);
}

void LogInfo(const char* fmt, ...) {
    std::va_list args;
    va_start(args, fmt);
    LogLineV(fmt, args);
    va_end(args);
}

void LogVerbose(const char* fmt, ...) {
    if (!g_State.cfg.verboseLogging) {
        return;
    }
    std::va_list args;
    va_start(args, fmt);
    LogLineV(fmt, args);
    va_end(args);
}

bool LoadConfigFromDisk() {
    std::ifstream ifs(g_State.iniPath.c_str(), std::ios::in | std::ios::binary);
    if (!ifs.is_open()) {
        g_State.cfg = utm::Config();
        LogInfo("UnifiedTargetMnK.ini not found; using built-in defaults.");
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    g_State.cfg = utm::ParseIniText(oss.str());
    if (g_State.cfg.hasOutdatedIni) {
        LogInfo("WARN: Outdated UnifiedTargetMnK.ini detected (%s) — please replace UnifiedTargetMnK.ini with v%s.",
            g_State.cfg.outdatedDetail.c_str(), kVersion);
    }
    return true;
}

std::string FormatKeyCode(ac7::u8 code) {
    if (code == 0) {
        return "None(0)";
    }
    char fallback[32] = {};
    std::snprintf(fallback, sizeof(fallback), "Key(%u)", static_cast<unsigned>(code));
    if (!g_State.gameBase) {
        return fallback;
    }
    const auto* tbl = reinterpret_cast<const ac7::FKeyTableArray*>(g_State.gameBase + RvaKeyTable());
    if (!tbl || !tbl->Data || static_cast<ac7::i32>(code) >= tbl->ArrayNum) {
        return fallback;
    }
    const ac7::FKeySlice* keyPtr = tbl->Data[code].KeyPtr;
    if (!keyPtr) {
        return fallback;
    }
    const auto fnToStr = reinterpret_cast<FnFNameToString>(g_State.gameBase + RvaFNameToString());
    const auto fnFree  = reinterpret_cast<FnFMemoryFree>(g_State.gameBase + RvaFMemoryFree());
    ac7::FString fs = { nullptr, 0, 0 };
    fnToStr(&keyPtr->KeyName, &fs);
    std::string out;
    if (fs.Data && fs.ArrayNum > 1) {
        const int len = fs.ArrayNum - 1;
        out.reserve(static_cast<std::size_t>(len) + 12);
        for (int i = 0; i < len; ++i) {
            const wchar_t ch = fs.Data[i];
            out.push_back((ch >= 32 && ch < 127) ? static_cast<char>(ch) : '?');
        }
        char suffix[16] = {};
        std::snprintf(suffix, sizeof(suffix), "(%u)", static_cast<unsigned>(code));
        out += suffix;
    } else {
        out = fallback;
    }
    if (fs.Data) {
        fnFree(fs.Data);
    }
    return out;
}

const char* DeviceLabel(ac7::i32 dev) {
    if (dev == ac7::kDeviceKeyboard) return "Keyboard";
    if (dev == ac7::kDeviceMouse)    return "Mouse";
    return "Other";
}

// Safely reads live FOptionsSaveData* via GEngine -> GameViewport -> UNimbusGameInstance -> SaveData + 0x90.
void* ResolveOptionsSaveData() {
    if (!g_State.gameBase) {
        return nullptr;
    }
    auto* engine = *reinterpret_cast<ac7::u8* const*>(g_State.gameBase + RvaEngine());
    if (!engine) {
        return nullptr;
    }
    auto* viewport = *reinterpret_cast<ac7::u8* const*>(engine + ac7::kEngine_GameViewport);
    if (!viewport) {
        return nullptr;
    }
    auto* gameInst = *reinterpret_cast<ac7::UObjectHeader* const*>(viewport + ac7::kViewport_GameInstance);
    if (!gameInst) {
        return nullptr;
    }
    const auto fnStaticClass = reinterpret_cast<FnStaticClass>(
        g_State.gameBase + RvaNimbusGiStatic());
    const ac7::UStructBase* nimbusGiCls = fnStaticClass();
    if (!ac7::IsAObject(gameInst, nimbusGiCls)) {
        return nullptr;
    }
    auto* saveData = *reinterpret_cast<ac7::u8* const*>(
        reinterpret_cast<const ac7::u8*>(gameInst) + ac7::kGameInst_SaveData);
    if (!saveData) {
        return nullptr;
    }
    return saveData + ac7::kSaveData_OptionsOffset;
}

void SafeForceRebuildLivePlayerInput() {
    if (!g_State.gameBase) {
        return;
    }
    auto* engine = *reinterpret_cast<ac7::u8* const*>(g_State.gameBase + RvaEngine());
    if (!engine) {
        return;
    }
    auto* viewport = *reinterpret_cast<ac7::u8* const*>(engine + ac7::kEngine_GameViewport);
    if (!viewport) {
        return;
    }
    void** vtbl = *reinterpret_cast<void***>(viewport);
    if (!vtbl) {
        return;
    }
    const auto fnGetWorld = reinterpret_cast<FnViewportGetWorld>(vtbl[ac7::kViewport_VtblGetWorld / sizeof(void*)]);
    if (!fnGetWorld) {
        return;
    }
    void* world = fnGetWorld(viewport);
    if (!world) {
        return;
    }
    const auto fnGetPC = reinterpret_cast<FnGetFirstPlayerController>(
        g_State.gameBase + RvaGetFirstPC());
    auto* pc = static_cast<ac7::u8*>(fnGetPC(world, 0));
    if (!pc) {
        return;
    }
    void* playerInput = *reinterpret_cast<void* const*>(pc + ac7::kPlayerCtrl_PlayerInput);
    if (!playerInput) {
        return;
    }
    const auto fnRebuild = reinterpret_cast<FnForceRebuildingKeyMaps>(
        g_State.gameBase + RvaForceRebuildMaps());
    fnRebuild(playerInput, false);
}

void ApplyHoldThresholdToComponent(void* tgtComp, float* pLimit) {
    CsLock lock(g_State.cs);
    const float cur = *pLimit;
    const bool isNewComp = (tgtComp != g_State.lastTgtComp)
        || (g_State.limitOverridden && std::fabs(cur - g_State.appliedLimit) > 1e-4f);

    if (isNewComp || !g_State.hasStockLimit) {
        g_State.lastTgtComp = tgtComp;
        g_State.stockLimit = cur;
        g_State.hasStockLimit = true;
        g_State.limitOverridden = false;
        LogVerbose("Observed stock SelectTargetTimeLimit=%.3fs on TargetSelectionComponent=%p.",
            static_cast<double>(cur), tgtComp);
    }

    const float desired = g_State.cfg.enabled ? g_State.cfg.holdThresholdSeconds : 0.0f;
    g_State.appliedTgtGen = g_State.cfgGeneration;
    if (desired > 0.0f) {
        if (!g_State.limitOverridden || std::fabs(cur - desired) > 1e-4f) {
            *pLimit = desired;
            g_State.appliedLimit = desired;
            g_State.limitOverridden = true;
            LogVerbose("Applied SelectTargetTimeLimit=%.3fs (stock=%.3fs).",
                static_cast<double>(desired), static_cast<double>(g_State.stockLimit));
        }
    } else if (g_State.limitOverridden) {
        *pLimit = g_State.stockLimit;
        g_State.limitOverridden = false;
        LogVerbose("Restored stock SelectTargetTimeLimit=%.3fs.",
            static_cast<double>(g_State.stockLimit));
    }
}

const char* MouseButtonLabel(int button) {
    switch (button) {
        case 0: return "Left";
        case 1: return "Middle";
        case 2: return "Right";
        case 3: return "Thumb01";
        case 4: return "Thumb02";
        default: return "Unknown";
    }
}

// Mirrors FWindowsApplication::ProcessDeferredMessage (0x00A86433..0x00A86513) input-gate checks
// so we only dispatch the missed CKM button-down callback when AC7 actually accepts the message.
bool ShouldProcessDeferredMouseMessage(ac7::u8* winApp, const ac7::FDeferredWindowsMessage* msg) {
    if (*reinterpret_cast<const ac7::i32*>(winApp + ac7::kWinApp_WindowsNum) == 0) {
        return false;
    }
    if (!msg->NativeWindow || !msg->RefController || msg->RefController->SharedReferenceCount <= 0) {
        return false;
    }
    auto* msgHandler = *reinterpret_cast<void* const*>(winApp + ac7::kWinApp_MessageHandler);
    if (!msgHandler) {
        return false;
    }
    void** mhVtbl = *reinterpret_cast<void***>(msgHandler);
    if (!mhVtbl) {
        return false;
    }
    const auto fnShould = reinterpret_cast<FnShouldProcessUserInput>(
        mhVtbl[ac7::kMsgHandler_VtblShouldProcess / sizeof(void*)]);
    if (!fnShould) {
        return false;
    }

    ac7::FRefControllerFast* rc = msg->RefController;
    ac7::FSharedPtrArg pinned = { msg->NativeWindow, rc };
    ++rc->SharedReferenceCount;
    const bool allow = (fnShould(msgHandler, &pinned) != 0);
    if (--rc->SharedReferenceCount == 0 && rc->VTable) {
        reinterpret_cast<FnRefDestroyObject>(rc->VTable[0])(rc);
        if (--rc->WeakReferenceCount == 0) {
            reinterpret_cast<FnRefDestroySelf>(rc->VTable[1])(rc, 1u);
        }
    }
    return allow;
}

// Mirrors FWindowsApplication::ProcessDeferredMessage (0x00A86DFC..0x00A86E3B):
//   CustomMouseButtonDelegate.ExecuteIfBound(button, true);
void InvokeCustomMouseButtonDown(ac7::u8* winApp, ac7::i32 mouseButton) {
    if (!g_State.gameBase) {
        return;
    }
    ac7::u8* dlg = winApp + ac7::kWinApp_CustomMouseButtonDelegate;
    const auto fnIsBound = reinterpret_cast<FnDelegateIsBound>(
        g_State.gameBase + RvaDelegateIsBound());
    if (fnIsBound(dlg) == 0) {
        return;
    }
    if (*reinterpret_cast<const ac7::i32*>(dlg + ac7::kDelegate_DelegateSize) == 0) {
        return;
    }
    ac7::u8* heapInst = *reinterpret_cast<ac7::u8* const*>(dlg + ac7::kDelegate_SecondaryData);
    ac7::u8* inst = heapInst ? heapInst : dlg;
    void** instVtbl = *reinterpret_cast<void***>(inst);
    if (!instVtbl) {
        return;
    }
    const auto fnExec = reinterpret_cast<FnMouseButtonDelegateExec>(
        instVtbl[ac7::kDelegate_VtblExecute / sizeof(void*)]);
    if (fnExec) {
        fnExec(inst, mouseButton, 1u);
    }
}

// Hook #1: Options_BindKeys (0x00600210)
void __fastcall Hook_BindKeys(
    void*    options,
    ac7::i32 deviceType,
    ac7::i32 slot,
    float    scale,
    ac7::u8  key1,
    ac7::u8  key2)
{
    InFlightGuard guard(g_State.inFlight);
    const auto orig = g_State.detBindKeys.Original<FnBindKeys>();
    if (!options || slot != ac7::kSlot_CameraTrackTarget
        || (deviceType != ac7::kDeviceKeyboard && deviceType != ac7::kDeviceMouse))
    {
        if (options && (deviceType == ac7::kDeviceKeyboard || deviceType == ac7::kDeviceMouse)) {
            CsLock lock(g_State.cs);
            g_State.lastOptions = options;
        }
        orig(options, deviceType, slot, scale, key1, key2);
        return;
    }

    const auto* optBytes = static_cast<const ac7::u8*>(options);
    const ac7::u8 swKey1 = optBytes[ac7::kOpt_SwitchTargetKey];
    const ac7::u8 swKey2 = optBytes[ac7::kOpt_SwitchTargetKey2];

    utm::Config cfgCopy;
    {
        CsLock lock(g_State.cs);
        g_State.lastOptions = options;
        g_State.lastSwKey1  = swKey1;
        g_State.lastSwKey2  = swKey2;
        g_State.lastTrKey1  = key1;
        g_State.lastTrKey2  = key2;
        cfgCopy = g_State.cfg;
    }

    const utm::MirrorPlan plan = utm::ComputeMirrorPlan(cfgCopy, key1, key2, swKey1, swKey2);

    if (plan.callOriginalTrack) {
        orig(options, deviceType, slot, scale, key1, key2);
    }
    if (plan.HasMirrorKeys()) {
        orig(options, deviceType, slot, scale, plan.mirrorKey1, plan.mirrorKey2);
        CsLock lock(g_State.cs);
        ++g_State.mirrorCount;
    }

    if (cfgCopy.verboseLogging) {
        const std::string sTr1 = FormatKeyCode(key1);
        const std::string sTr2 = FormatKeyCode(key2);
        const std::string sMk1 = FormatKeyCode(plan.mirrorKey1);
        const std::string sMk2 = FormatKeyCode(plan.mirrorKey2);
        CsLock lock(g_State.cs);
        LogVerbose("BindKeys[%s] INP_CameraTrackTarget: keepSeparate=%d orig=(%s, %s) mirrored=(%s, %s)",
            DeviceLabel(deviceType),
            plan.callOriginalTrack ? 1 : 0,
            sTr1.c_str(), sTr2.c_str(),
            sMk1.c_str(), sMk2.c_str());
    }
}

// Hook #2: APlayerPlane_OnTrackPressed (0x00822A10, complete 32-byte leaf replacement)
void __fastcall Hook_OnTrackTargetPressed(void* plane) {
    InFlightGuard guard(g_State.inFlight);
    if (!plane) {
        return;
    }
    const auto* p = static_cast<const ac7::u8*>(plane);
    if (p[OffPlaneInput()] == 0) {
        return;
    }
    auto* tgt = *reinterpret_cast<ac7::u8* const*>(p + OffPlaneTgtSel());
    if (!tgt) {
        return;
    }
    auto* pLimit = reinterpret_cast<float*>(tgt + ac7::kTgtSel_SelectTargetTimeLim);
    ApplyHoldThresholdToComponent(tgt, pLimit);
    *reinterpret_cast<float*>(tgt + OffTgtHoldTimer()) = 0.0f;
}

// Hook #3: FWindowsApplication::ProcessDeferredMessage (0x00A863F0)
ac7::i32 __fastcall Hook_ProcessDeferredMessage(void* winApp, const ac7::FDeferredWindowsMessage* msg) {
    InFlightGuard guard(g_State.inFlight);
    const auto orig = g_State.detProcessDeferredMsg.Original<FnProcessDeferredMessage>();
    if (!winApp || !msg) {
        return orig(winApp, msg);
    }

    // Fast path: skip non-double-click messages with zero lock overhead.
    const int mouseBtn = utm::MapDoubleClickToMouseButton(msg->Message, msg->WParam);
    if (mouseBtn < 0) {
        return orig(winApp, msg);
    }

    bool shouldFix = false;
    {
        CsLock lock(g_State.cs);
        shouldFix = g_State.cfg.enabled && g_State.cfg.fixMouseDoubleClickDrop;
    }

    auto* appBytes = static_cast<ac7::u8*>(winApp);
    const bool accepted = shouldFix && ShouldProcessDeferredMouseMessage(appBytes, msg);
    const ac7::u32 rawMsg = msg->Message;

    const ac7::i32 result = orig(winApp, msg);

    if (accepted) {
        InvokeCustomMouseButtonDown(appBytes, static_cast<ac7::i32>(mouseBtn));
        CsLock lock(g_State.cs);
        const ac7::u32 count = ++g_State.dblClkFixedCount;
        // Log first 5 recoveries to avoid per-click disk flushes during combat; full count in unifiedtarget_status.
        if (count <= 5u) {
            LogVerbose("Recovered dropped WM_*BUTTONDBLCLK (msg=0x%04X button=%s, total=%u).",
                rawMsg, MouseButtonLabel(mouseBtn), count);
        }
    }
    return result;
}

// Hook #4: UCameraFocusTargetComponent::TickComponent (0x00420170)
void __fastcall Hook_FocusTargetTick(void* comp, float deltaTime, ac7::i32 tickType, void* thisTickFunction) {
    InFlightGuard guard(g_State.inFlight);
    const auto orig = g_State.detFocusTargetTick.Original<FnFocusTargetTick>();
    if (!comp) {
        orig(comp, deltaTime, tickType, thisTickFunction);
        return;
    }

    auto* c = static_cast<ac7::u8*>(comp);
    auto* tgt = *reinterpret_cast<ac7::u8* const*>(c + ac7::kFocus_TargetSelectionComp);
    if (!tgt) {
        orig(comp, deltaTime, tickType, thisTickFunction);
        return;
    }

    float desiredHold = 0.0f;
    bool needSyncTgtLimit = false;
    {
        CsLock lock(g_State.cs);
        desiredHold = g_State.cfg.enabled ? g_State.cfg.holdThresholdSeconds : 0.0f;
        needSyncTgtLimit = (tgt != g_State.lastTgtComp) || (g_State.appliedTgtGen != g_State.cfgGeneration);
    }
    if (needSyncTgtLimit) {
        ApplyHoldThresholdToComponent(tgt, reinterpret_cast<float*>(tgt + ac7::kTgtSel_SelectTargetTimeLim));
    }

    auto* pFocusTimer = reinterpret_cast<float*>(c + ac7::kFocus_HoldTimer);
    float sentinel = 0.0f;
    float candidate = 0.0f;
    bool driving = false;
    {
        CsLock lock(g_State.cs);
        driving = g_State.focusTracker.BeginTick(comp, *pFocusTimer, deltaTime, desiredHold, &sentinel, &candidate);
    }

    if (driving) {
        *pFocusTimer = sentinel;
    }

    orig(comp, deltaTime, tickType, thisTickFunction);

    if (driving) {
        const float post = *pFocusTimer;
        CsLock lock(g_State.cs);
        *pFocusTimer = g_State.focusTracker.EndTick(post, candidate);
    }
}

bool RebuildBindingsNow(const char* trigger) {
    void* options = nullptr;
    {
        CsLock lock(g_State.cs);
        if (!g_State.active || !g_State.gameBase) {
            return false;
        }
        options = g_State.lastOptions;
    }
    if (!options) {
        options = ResolveOptionsSaveData();
    }
    if (!options) {
        CsLock lock(g_State.cs);
        LogVerbose("Sync(%s): OptionsSaveData not ready yet; will auto-apply when AC7 loads keybinds.", trigger);
        return false;
    }

    const auto fnApply = reinterpret_cast<FnApplyKeyboardKeyAssign>(
        g_State.gameBase + RvaApplyKeyboard());
    // Pass bForceRebuild=false and invoke SafeForceRebuildLivePlayerInput with full null checks.
    fnApply(options, true, false);
    SafeForceRebuildLivePlayerInput();

    CsLock lock(g_State.cs);
    LogInfo("Rebuilt M&K target keybinds via %s (options=%p).", trigger, options);
    return true;
}

void LogConfigSummary(const char* prefix) {
    LogInfo("%s: Enabled=%d KeepSeparateTrackKey=%d IncludeSecondaryKey=%d FixMouseDoubleClickDrop=%d HoldThresholdSeconds=%.3f%s VerboseLog=%d",
        prefix,
        g_State.cfg.enabled ? 1 : 0,
        g_State.cfg.keepSeparateTrackKey ? 1 : 0,
        g_State.cfg.includeSecondaryKey ? 1 : 0,
        g_State.cfg.fixMouseDoubleClickDrop ? 1 : 0,
        static_cast<double>(g_State.cfg.holdThresholdSeconds),
        (g_State.cfg.holdThresholdSeconds <= 0.0f) ? " (stock 0.25s focus / 0.50s switch)" : "",
        g_State.cfg.verboseLogging ? 1 : 0);
}

void LogStatusNow() {
    std::string sSw1, sSw2, sTr1, sTr2;
    ac7::u8 sw1 = 0, sw2 = 0, tr1 = 0, tr2 = 0;
    {
        CsLock lock(g_State.cs);
        sw1 = g_State.lastSwKey1;
        sw2 = g_State.lastSwKey2;
        tr1 = g_State.lastTrKey1;
        tr2 = g_State.lastTrKey2;
    }
    sSw1 = FormatKeyCode(sw1);
    sSw2 = FormatKeyCode(sw2);
    sTr1 = FormatKeyCode(tr1);
    sTr2 = FormatKeyCode(tr2);

    CsLock lock(g_State.cs);
    LogInfo("Status: active=%d hooks=%d mirrorCalls=%u dblClkFixed=%u SwitchTarget=(%s, %s) TrackTarget=(%s, %s) stockHold=%.3fs%s",
        g_State.active ? 1 : 0,
        g_State.hooksCount,
        g_State.mirrorCount,
        g_State.dblClkFixedCount,
        sSw1.c_str(), sSw2.c_str(),
        sTr1.c_str(), sTr2.c_str(),
        static_cast<double>(g_State.stockLimit),
        g_State.hasStockLimit ? "" : " (unobserved)");
    LogConfigSummary("Config");
}

} // namespace

extern "C" {

int __stdcall UnifiedTargetMnK_Init() {
    CsLock lock(g_State.cs);
    if (g_State.initialized) {
        return g_State.active ? 1 : 0;
    }
    g_State.initialized = true;

    InitPaths(g_State.selfModule);
    OpenLog();
#ifdef AC7_ENABLE_PORTABLE
    LogInfo("=== UnifiedTargetMnK v%s (Portable) by %s initializing ===", kVersion, kAuthor);
#else
    LogInfo("=== UnifiedTargetMnK v%s by %s initializing ===", kVersion, kAuthor);
#endif

    if (LoadConfigFromDisk()) {
        LogInfo("Loaded UnifiedTargetMnK.ini.");
    }
    LogConfigSummary("Config");

    HMODULE exeMod = ::GetModuleHandleW(nullptr);
    if (!exeMod) {
        LogInfo("ERROR: GetModuleHandleW(nullptr) returned null.");
        return 0;
    }
    auto* base = reinterpret_cast<ac7::u8*>(exeMod);
    ac7::u32 stamp = 0, imgSize = 0;
    if (!ReadLoadedPe64Info(base, &stamp, &imgSize)) {
        LogInfo("ERROR: Host executable is not a readable 64-bit PE; 0 hooks installed.");
        return 0;
    }
    LogInfo("Host executable @ %p (TimeDateStamp=0x%08X SizeOfImage=0x%08X).", base, stamp, imgSize);

#ifdef AC7_ENABLE_PORTABLE
    const utm::ResolvedSymbols resolved = utm::ResolveSymbolsHybrid(base, 0u, false);
    if (!resolved.valid) {
        LogInfo("ERROR: Portable resolver refused host executable (%s); 0 hooks installed.",
            resolved.failReason ? resolved.failReason : "unknown");
        return 0;
    }
    g_State.syms = resolved;
    g_State.gameBase = base;
    if (resolved.isFastPath) {
        LogInfo("Verified Nov 2022 fast path (TDS=0x%08X Size=0x%08X).", stamp, imgSize);
    } else {
        LogInfo("Portable resolver matched Ace7Game.exe: BindKeys=0x%08X TrackPressed=0x%08X DeferredMsg=0x%08X FocusTick=0x%08X gKeyTable=0x%08X gEngine=0x%08X.",
            resolved.optionsBindKeys, resolved.onTrackPressed, resolved.processDeferredMessage,
            resolved.focusTargetTick, resolved.gKeyTable, resolved.gEngine);
    }

    if (!g_State.pool.InitNear(base, 6)) {
        LogInfo("ERROR: NearTrampolinePool InitNear failed.");
        return 0;
    }
    const auto discardAllPrepared = []() {
        g_State.detFocusTargetTick.DiscardPrepared();
        g_State.detProcessDeferredMsg.DiscardPrepared();
        g_State.detTrackPressed.DiscardPrepared();
        g_State.detBindKeys.DiscardPrepared();
        g_State.pool.Destroy();
    };
    const bool okBind = resolved.isFastPath
        ? g_State.detBindKeys.PrepareVerified(g_State.pool, base + resolved.optionsBindKeys, reinterpret_cast<void*>(&Hook_BindKeys), ac7::kPrologue_BindKeys, sizeof(ac7::kPrologue_BindKeys))
        : g_State.detBindKeys.PrepareDynamic(g_State.pool, base + resolved.optionsBindKeys, reinterpret_cast<void*>(&Hook_BindKeys));
    const bool okTrack = resolved.isFastPath
        ? g_State.detTrackPressed.PrepareVerified(g_State.pool, base + resolved.onTrackPressed, reinterpret_cast<void*>(&Hook_OnTrackTargetPressed), ac7::kFullFn_OnTrackTargetPressed, 16u)
        : g_State.detTrackPressed.PrepareDynamic(g_State.pool, base + resolved.onTrackPressed, reinterpret_cast<void*>(&Hook_OnTrackTargetPressed));
    const bool okMsg = resolved.isFastPath
        ? g_State.detProcessDeferredMsg.PrepareVerified(g_State.pool, base + resolved.processDeferredMessage, reinterpret_cast<void*>(&Hook_ProcessDeferredMessage), ac7::kPrologue_ProcessDeferredMessage, sizeof(ac7::kPrologue_ProcessDeferredMessage))
        : g_State.detProcessDeferredMsg.PrepareDynamic(g_State.pool, base + resolved.processDeferredMessage, reinterpret_cast<void*>(&Hook_ProcessDeferredMessage));
    const bool okFocus = resolved.isFastPath
        ? g_State.detFocusTargetTick.PrepareVerified(g_State.pool, base + resolved.focusTargetTick, reinterpret_cast<void*>(&Hook_FocusTargetTick), ac7::kPrologue_FocusTargetTick, sizeof(ac7::kPrologue_FocusTargetTick))
        : g_State.detFocusTargetTick.PrepareDynamic(g_State.pool, base + resolved.focusTargetTick, reinterpret_cast<void*>(&Hook_FocusTargetTick));

    if (!okBind || !okTrack || !okMsg || !okFocus) {
        LogInfo("ERROR: Failed preparing detours (bind=%d track=%d msg=%d focus=%d); aborting.",
            okBind ? 1 : 0, okTrack ? 1 : 0, okMsg ? 1 : 0, okFocus ? 1 : 0);
        discardAllPrepared();
        return 0;
    }
    if (!g_State.pool.LockReadExec()) {
        LogInfo("ERROR: VirtualProtect(PAGE_EXECUTE_READ) failed on trampoline pool; aborting.");
        discardAllPrepared();
        return 0;
    }
    const auto rollbackCommitted = []() {
        g_State.detFocusTargetTick.Uninstall();
        g_State.detFocusTargetTick.DiscardPrepared();
        g_State.detProcessDeferredMsg.Uninstall();
        g_State.detProcessDeferredMsg.DiscardPrepared();
        g_State.detTrackPressed.Uninstall();
        g_State.detTrackPressed.DiscardPrepared();
        g_State.detBindKeys.Uninstall();
        g_State.detBindKeys.DiscardPrepared();
        g_State.hooksCount = 0;
        g_State.pool.Destroy();
    };
    if (!g_State.detBindKeys.Commit() ||
        !g_State.detTrackPressed.Commit() ||
        !g_State.detProcessDeferredMsg.Commit() ||
        !g_State.detFocusTargetTick.Commit())
    {
        LogInfo("ERROR: Failed committing hooks; rolling back.");
        rollbackCommitted();
        return 0;
    }
    g_State.hooksCount = 4;
    g_State.active = true;
    LogInfo("Installed 4 hooks (mode=%s): Options_BindKeys (0x%08X), APlayerPlane_OnTrackPressed (0x%08X), WinApp_ProcessDeferredMessage (0x%08X), UCameraFocusTarget_Tick (0x%08X).",
        resolved.isFastPath ? "fast" : "portable",
        resolved.optionsBindKeys, resolved.onTrackPressed,
        resolved.processDeferredMessage, resolved.focusTargetTick);
    LogInfo("=== UnifiedTargetMnK v%s active (tap Change Target = switch, hold = highlight/track) ===", kVersion);
    return 1;
#else
    if (!ac7::IsExpectedBuildPeInfo(stamp, imgSize)) {
        LogInfo("ERROR: Host executable does not match supported Nov 2022 Ace7Game.exe build (expected TimeDateStamp=0x%08X SizeOfImage=0x%08X); 0 hooks installed.",
            ac7::kExpectedTimeDateStamp, ac7::kExpectedSizeOfImage);
        return 0;
    }
    g_State.gameBase = base;

    const auto prologueMatches = [&](ac7::u32 site, const ac7::u8* expected, std::size_t len) -> bool {
        if (static_cast<ac7::u64>(site) + len > imgSize) {
            return false;
        }
        return hook::IsCommittedReadable(base + site, len) && std::memcmp(base + site, expected, len) == 0;
    };

    // Pre-verify direct-call helper prologues before installing any hooks.
    if (!prologueMatches(ac7::rva::Options_ApplyKeyboardKeyAssign,
            ac7::kPrologue_ApplyKeyboardKeyAssign,
            sizeof(ac7::kPrologue_ApplyKeyboardKeyAssign)))
    {
        LogInfo("ERROR: Prologue mismatch at Options_ApplyKeyboardKeyAssign (0x%08X); aborting.",
            ac7::rva::Options_ApplyKeyboardKeyAssign);
        return 0;
    }
    if (!prologueMatches(ac7::rva::FDelegate_IsBound,
            ac7::kPrologue_DelegateIsBound,
            sizeof(ac7::kPrologue_DelegateIsBound)))
    {
        LogInfo("ERROR: Prologue mismatch at FDelegate_IsBound (0x%08X); aborting.",
            ac7::rva::FDelegate_IsBound);
        return 0;
    }

    if (!g_State.pool.Init(6)) {
        LogInfo("ERROR: VirtualAlloc failed for trampoline pool.");
        return 0;
    }

    // Phase 1 (strict W^X): emit all trampoline stubs while pool is PAGE_READWRITE.
    const auto discardAllPrepared = []() {
        g_State.detFocusTargetTick.DiscardPrepared();
        g_State.detProcessDeferredMsg.DiscardPrepared();
        g_State.detBindKeys.DiscardPrepared();
        g_State.pool.Destroy();
    };

    if (!g_State.detBindKeys.Prepare(
            g_State.pool,
            base + ac7::rva::Options_BindKeys,
            reinterpret_cast<void*>(&Hook_BindKeys),
            ac7::kPrologue_BindKeys,
            sizeof(ac7::kPrologue_BindKeys)))
    {
        LogInfo("ERROR: Prologue mismatch at Options_BindKeys (0x%08X); aborting.",
            ac7::rva::Options_BindKeys);
        discardAllPrepared();
        return 0;
    }

    if (!g_State.detProcessDeferredMsg.Prepare(
            g_State.pool,
            base + ac7::rva::WinApp_ProcessDeferredMessage,
            reinterpret_cast<void*>(&Hook_ProcessDeferredMessage),
            ac7::kPrologue_ProcessDeferredMessage,
            sizeof(ac7::kPrologue_ProcessDeferredMessage)))
    {
        LogInfo("ERROR: Prologue mismatch at WinApp_ProcessDeferredMessage (0x%08X); aborting.",
            ac7::rva::WinApp_ProcessDeferredMessage);
        discardAllPrepared();
        return 0;
    }

    if (!g_State.detFocusTargetTick.Prepare(
            g_State.pool,
            base + ac7::rva::UCameraFocusTarget_Tick,
            reinterpret_cast<void*>(&Hook_FocusTargetTick),
            ac7::kPrologue_FocusTargetTick,
            sizeof(ac7::kPrologue_FocusTargetTick)))
    {
        LogInfo("ERROR: Prologue mismatch at UCameraFocusTarget_Tick (0x%08X); aborting.",
            ac7::rva::UCameraFocusTarget_Tick);
        discardAllPrepared();
        return 0;
    }

    // Phase 2: switch trampoline pool to PAGE_EXECUTE_READ before patching any target.
    if (!g_State.pool.LockReadExec()) {
        LogInfo("ERROR: VirtualProtect(PAGE_EXECUTE_READ) failed on trampoline pool; aborting.");
        discardAllPrepared();
        return 0;
    }

    // Phase 3: patch target entry points (roll back all committed hooks on any failure).
    const auto rollbackCommitted = []() {
        g_State.detFocusTargetTick.Uninstall();
        g_State.detFocusTargetTick.DiscardPrepared();
        g_State.detProcessDeferredMsg.Uninstall();
        g_State.detProcessDeferredMsg.DiscardPrepared();
        g_State.detTrackPressed.Uninstall();
        g_State.detBindKeys.Uninstall();
        g_State.detBindKeys.DiscardPrepared();
        g_State.hooksCount = 0;
        g_State.pool.Destroy();
    };

    if (!g_State.detBindKeys.Commit()) {
        LogInfo("ERROR: Failed patching Options_BindKeys (0x%08X).", ac7::rva::Options_BindKeys);
        rollbackCommitted();
        return 0;
    }
    ++g_State.hooksCount;

    if (!g_State.detTrackPressed.InstallReplace(
            base + ac7::rva::APlayerPlane_OnTrackPressed,
            reinterpret_cast<void*>(&Hook_OnTrackTargetPressed),
            ac7::kFullFn_OnTrackTargetPressed,
            sizeof(ac7::kFullFn_OnTrackTargetPressed),
            16))
    {
        LogInfo("ERROR: Failed installing OnTrackTargetPressed hook @ 0x%08X; rolling back.",
            ac7::rva::APlayerPlane_OnTrackPressed);
        rollbackCommitted();
        return 0;
    }
    ++g_State.hooksCount;

    if (!g_State.detProcessDeferredMsg.Commit()) {
        LogInfo("ERROR: Failed patching WinApp_ProcessDeferredMessage (0x%08X); rolling back.",
            ac7::rva::WinApp_ProcessDeferredMessage);
        rollbackCommitted();
        return 0;
    }
    ++g_State.hooksCount;

    if (!g_State.detFocusTargetTick.Commit()) {
        LogInfo("ERROR: Failed patching UCameraFocusTarget_Tick (0x%08X); rolling back.",
            ac7::rva::UCameraFocusTarget_Tick);
        rollbackCommitted();
        return 0;
    }
    ++g_State.hooksCount;

    g_State.active = true;
    LogInfo("Installed 4 hooks: Options_BindKeys (0x%08X), APlayerPlane_OnTrackPressed (0x%08X), WinApp_ProcessDeferredMessage (0x%08X), UCameraFocusTarget_Tick (0x%08X).",
        ac7::rva::Options_BindKeys,
        ac7::rva::APlayerPlane_OnTrackPressed,
        ac7::rva::WinApp_ProcessDeferredMessage,
        ac7::rva::UCameraFocusTarget_Tick);
    LogInfo("=== UnifiedTargetMnK v%s active (tap Change Target = switch, hold = highlight/track) ===", kVersion);
    return 1;
#endif
}

void __stdcall UnifiedTargetMnK_Shutdown() {
    if (!g_State.csReady) {
        return;
    }
    CsLock lock(g_State.cs);
    if (g_State.active) {
        LogInfo("Shutting down UnifiedTargetMnK (removing %d hook(s), dblClkFixed=%u)...",
            g_State.hooksCount, g_State.dblClkFixedCount);
        g_State.detFocusTargetTick.Uninstall();
        g_State.detProcessDeferredMsg.Uninstall();
        g_State.detTrackPressed.Uninstall();
        g_State.detBindKeys.Uninstall();
        for (int attempt = 0; attempt < 100 && g_State.inFlight.load(std::memory_order_acquire) > 0; ++attempt) {
            ::Sleep(1);
        }
        if (g_State.inFlight.load(std::memory_order_acquire) == 0) {
            g_State.pool.Destroy();
        } else {
            LogInfo("WARN: Hook invocation still in flight during shutdown; leaving trampoline pool mapped.");
        }
        g_State.hooksCount = 0;
        g_State.active = false;
        g_State.focusTracker.Reset();
    }
    g_State.initialized = false;
    CloseLog();
}

int __stdcall UnifiedTargetMnK_Sync() {
    // Only trigger a manual rebuild if AC7 hasn't already passed through our BindKeys hook
    // (covers mid-game UE4SS mod hot-reloads; cold boots apply automatically on save load).
    {
        CsLock lock(g_State.cs);
        if (!g_State.active) {
            return 0;
        }
        if (g_State.lastOptions != nullptr) {
            return 1;
        }
    }
    return RebuildBindingsNow("startup:hotreload") ? 1 : 0;
}

int __stdcall UnifiedTargetMnK_Reload() {
    {
        CsLock lock(g_State.cs);
        if (!g_State.initialized) {
            return 0;
        }
        LogInfo("Reloading UnifiedTargetMnK.ini...");
        LoadConfigFromDisk();
        ++g_State.cfgGeneration;
        LogConfigSummary("Config");
        if (!g_State.active) {
            return 0;
        }
    }
    return RebuildBindingsNow("console:reload") ? 1 : 0;
}

int __stdcall UnifiedTargetMnK_GetStatus() {
    if (!g_State.csReady) {
        return 0;
    }
    LogStatusNow();
    CsLock lock(g_State.cs);
    return g_State.active ? g_State.hooksCount : 0;
}

// ABI-neutral Lua 5.x entry points (return 0 stack results without touching lua_State*).
int __cdecl luaopen_UnifiedTargetMnK(void* /*luaState*/) {
    UnifiedTargetMnK_Init();
    return 0;
}

int __cdecl lua_UnifiedTargetMnK_Sync(void* /*luaState*/) {
    UnifiedTargetMnK_Sync();
    return 0;
}

int __cdecl lua_UnifiedTargetMnK_Reload(void* /*luaState*/) {
    UnifiedTargetMnK_Reload();
    return 0;
}

int __cdecl lua_UnifiedTargetMnK_Status(void* /*luaState*/) {
    UnifiedTargetMnK_GetStatus();
    return 0;
}

} // extern "C"

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        ::DisableThreadLibraryCalls(hinstDLL);
        g_State.selfModule = hinstDLL;
        ::InitializeCriticalSection(&g_State.cs);
        g_State.csReady = true;
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        if (lpvReserved == nullptr) {
            // Dynamic unload (FreeLibrary): restore bytes cleanly.
            UnifiedTargetMnK_Shutdown();
            if (g_State.csReady) {
                ::DeleteCriticalSection(&g_State.cs);
                g_State.csReady = false;
            }
        } else {
            // Process terminating: flush/close log only (skip touching game threads/pages).
            CloseLog();
        }
    }
    return TRUE;
}
