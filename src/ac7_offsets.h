#pragma once

// UnifiedTargetMnK — Verified Steam Ace7Game.exe RVAs, exact instruction bytes,
// and minimal ABI-exact UE 4.18 / Nimbus layout definitions.
// Target build: 2022-11-02T13:45:50Z, PDB GUID BFEE1AE9FC774087834E9CCE6D7D07CA-1.

#include <cstddef>
#include <cstdint>

namespace ac7 {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using f32 = float;

static constexpr u32 kExpectedTimeDateStamp = 0x6362748Eu;
static constexpr u32 kExpectedSizeOfImage   = 0x0441A000u;
static constexpr u32 kExpectedPdbAge        = 1u;
static constexpr u8  kExpectedPdbGuid[16]   = {
    0xE9, 0x1A, 0xEE, 0xBF, 0x77, 0xFC, 0x87, 0x40,
    0x83, 0x4E, 0x9C, 0xCE, 0x6D, 0x7D, 0x07, 0xCA
};

// Device types passed to ApplyDeviceKeys (0x00605D60) and BindKeys (0x00600210).
static constexpr i32 kDeviceKeyboard = 1;
static constexpr i32 kDeviceMouse    = 2;

// INP_* table slots populated at 0x00601398..0x006015CC (g_InputSlotTable @ 0x03A62328).
static constexpr i32 kSlot_TrackTarget       = 3;    // Action: INP_TrackTarget (tap -> SwitchTarget)
static constexpr i32 kSlot_CameraTrackTarget = 0x12; // Axis:   INP_CameraTrackTarget (hold -> Focus/Highlight Target)

// FOptionsSaveData offsets (verified from 0x0362C1D8..0x0362D9D8 and 0x00605E90 / 0x006061C2).
static constexpr std::size_t kOpt_TrackTargetKey   = 0x20; // u8 EOptionsKey (primary Highlight/Track Target)
static constexpr std::size_t kOpt_SwitchTargetKey  = 0x23; // u8 EOptionsKey (primary Change Target)
static constexpr std::size_t kOpt_TrackTargetKey2  = 0x4D; // u8 EOptionsKey (secondary Highlight/Track Target)
static constexpr std::size_t kOpt_SwitchTargetKey2 = 0x50; // u8 EOptionsKey (secondary Change Target)

// GameEngine / GameViewport / NimbusGameInstance / SaveData offsets.
static constexpr std::size_t kEngine_GameViewport      = 0x720; // UGameViewportClient* (verified @ 0x006058B5)
static constexpr std::size_t kViewport_GameInstance    = 0x088; // UGameInstance* (verified @ 0x00E35FE0)
static constexpr std::size_t kViewport_VtblGetWorld    = 0x138; // UWorld* (__fastcall*)(UGameViewportClient*) (@ 0x0060598F)
static constexpr std::size_t kGameInst_SaveData        = 0x5F8; // UNimbusSaveData* (verified @ 0x0076A1A3)
static constexpr std::size_t kSaveData_OptionsOffset   = 0x090; // FOptionsSaveData embedded offset (@ 0x0076A1AA)
static constexpr std::size_t kPlayerCtrl_PlayerInput   = 0x488; // UPlayerInput* (verified @ 0x006059A1)

// APlayerPlane / UTargetSelectionComponent offsets (verified @ 0x00822A10, 0x004C90B6, 0x004211F3).
static constexpr std::size_t kPlane_bInputEnabled        = 0x0E14; // u8 bool
static constexpr std::size_t kPlane_TargetSelectionComp  = 0x1310; // UTargetSelectionComponent*
static constexpr std::size_t kTgtSel_SelectTargetTimeLim = 0x01E0; // float SelectTargetTimeLimit (switch-release & VR cam)
static constexpr std::size_t kTgtSel_HoldTimer           = 0x0360; // float current hold timer (reset to 0 on press)

// UCameraFocusTargetComponent offsets (verified @ 0x00420170..0x004207F6).
static constexpr std::size_t kFocus_TargetSelectionComp  = 0x00F8; // UTargetSelectionComponent*
static constexpr std::size_t kFocus_HoldTimer            = 0x010C; // float compared against hardcoded 0.25f @ 0x004202BC
static constexpr f32         kFocus_StockHoldSeconds     = 0.25f;  // [0x0257BEEC]

// FWindowsApplication offsets (verified @ 0x00A863F0..0x00A86E54, 0x00A8BBB0).
static constexpr std::size_t kWinApp_MessageHandler            = 0x0020; // FGenericApplicationMessageHandler*
static constexpr std::size_t kWinApp_WindowsNum                = 0x01D0; // i32 TArray<FWindowsWindow>::ArrayNum
static constexpr std::size_t kWinApp_CustomMouseButtonDelegate = 0x0350; // TBaseDelegate<void, EMouseButtons::Type, bool>
static constexpr std::size_t kMsgHandler_VtblShouldProcess     = 0x0008; // bool(void*, const TSharedPtr<FGenericWindow>*)
static constexpr std::size_t kDelegate_SecondaryData           = 0x0020; // void* heap instance if != inline
static constexpr std::size_t kDelegate_DelegateSize            = 0x0030; // i32 non-zero when bound
static constexpr std::size_t kDelegate_VtblExecute             = 0x0060; // void(void*, EMouseButtons::Type, bool)

// EObjectFlags bits indicating teardown/invalid objects.
static constexpr u32 kRF_PendingKillOrDestroy = 0x00001000u | 0x00002000u | 0x00008000u | 0x00010000u;

namespace rva {
    // Hooked functions (4 total, zero overlap with TrueOrdnance / AutoSpw / CustomSPW).
    static constexpr u32 UCameraFocusTarget_Tick        = 0x00420170u; // 19 B RIP-independent prologue
    static constexpr u32 Options_BindKeys               = 0x00600210u; // 15 B RIP-independent prologue
    static constexpr u32 APlayerPlane_OnTrackPressed    = 0x00822A10u; // 32 B full leaf function
    static constexpr u32 WinApp_ProcessDeferredMessage  = 0x00A863F0u; // 16 B RIP-independent prologue

    // Native helpers called directly (never hooked).
    static constexpr u32 Options_ApplyKeyboardKeyAssign  = 0x00605890u; // void(FOptionsSaveData*, bool bMouse, bool bRebuild)
    static constexpr u32 FDelegate_IsBound               = 0x006256C0u; // bool(const FDelegateBase*)
    static constexpr u32 UNimbusGameInstance_StaticClass = 0x00923E60u;
    static constexpr u32 FMemory_Free                    = 0x0099AF20u;
    static constexpr u32 FName_ToString                  = 0x00A61310u; // void(const FName*, FString* out)
    static constexpr u32 GetFirstPlayerController        = 0x017972D0u; // APlayerController*(UWorld*, int index)
    static constexpr u32 UPlayerInput_ForceRebuildMaps   = 0x01AF3FB0u; // void(UPlayerInput*, bool bRestoreDefaults)

    // Globals.
    static constexpr u32 g_KeyTable = 0x03A62318u; // TArray<FKeyTableEntry> (16 B per entry: u64 id, const FKey* key)
    static constexpr u32 g_Engine   = 0x03CBBC28u; // UEngine*
}

static_assert(rva::UCameraFocusTarget_Tick + 19u <= kExpectedSizeOfImage, "UCameraFocusTarget_Tick RVA within image");
static_assert(rva::Options_BindKeys + 15u <= kExpectedSizeOfImage, "Options_BindKeys RVA within image");
static_assert(rva::APlayerPlane_OnTrackPressed + 32u <= kExpectedSizeOfImage, "APlayerPlane_OnTrackPressed RVA within image");
static_assert(rva::WinApp_ProcessDeferredMessage + 16u <= kExpectedSizeOfImage, "WinApp_ProcessDeferredMessage RVA within image");
static_assert(rva::Options_ApplyKeyboardKeyAssign + 15u <= kExpectedSizeOfImage, "Options_ApplyKeyboardKeyAssign RVA within image");
static_assert(rva::FDelegate_IsBound + 13u <= kExpectedSizeOfImage, "FDelegate_IsBound RVA within image");
static_assert(rva::g_Engine + sizeof(void*) <= kExpectedSizeOfImage, "g_Engine RVA within image");

// 1. Options_BindKeys (0x00600210, 15 B, RIP-independent)
static constexpr u8 kPrologue_BindKeys[15] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, // mov qword ptr [rsp+8], rbx
    0x48, 0x89, 0x6C, 0x24, 0x10, // mov qword ptr [rsp+0x10], rbp
    0x48, 0x89, 0x74, 0x24, 0x18  // mov qword ptr [rsp+0x18], rsi
};

// Reference prologue check for Options_ApplyKeyboardKeyAssign (0x00605890, 15 B, called directly)
static constexpr u8 kPrologue_ApplyKeyboardKeyAssign[15] = {
    0x48, 0x89, 0x5C, 0x24, 0x08, // mov qword ptr [rsp+8], rbx
    0x48, 0x89, 0x6C, 0x24, 0x10, // mov qword ptr [rsp+0x10], rbp
    0x48, 0x89, 0x74, 0x24, 0x18  // mov qword ptr [rsp+0x18], rsi
};

// Reference prologue check for FDelegate::IsBound (0x006256C0, 13 B, called directly)
static constexpr u8 kPrologue_DelegateIsBound[13] = {
    0x48, 0x83, 0xEC, 0x28,       // sub rsp, 0x28
    0x83, 0x79, 0x30, 0x00,       // cmp dword ptr [rcx+0x30], 0
    0x4C, 0x8B, 0xC1,             // mov r8, rcx
    0x74, 0x2A                    // je +0x2a
};

// 2. APlayerPlane_OnTrackPressed (0x00822A10, complete 32 B leaf callback)
static constexpr u8 kFullFn_OnTrackTargetPressed[32] = {
    0x80, 0xB9, 0x14, 0x0E, 0x00, 0x00, 0x00,                   // cmp byte ptr [rcx+0xe14], 0
    0x74, 0x16,                                                 // je +0x16 (ret)
    0x48, 0x8B, 0x81, 0x10, 0x13, 0x00, 0x00,                   // mov rax, qword ptr [rcx+0x1310]
    0x48, 0x85, 0xC0,                                           // test rax, rax
    0x74, 0x0A,                                                 // je +0x0a (ret)
    0xC7, 0x80, 0x60, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, // mov dword ptr [rax+0x360], 0
    0xC3                                                        // ret
};

// 3. FWindowsApplication::ProcessDeferredMessage (0x00A863F0, 16 B, RIP-independent)
static constexpr u8 kPrologue_ProcessDeferredMessage[16] = {
    0x48, 0x89, 0x5C, 0x24, 0x18, // mov qword ptr [rsp+0x18], rbx
    0x55,                         // push rbp
    0x56,                         // push rsi
    0x57,                         // push rdi
    0x41, 0x54,                   // push r12
    0x41, 0x55,                   // push r13
    0x41, 0x56,                   // push r14
    0x41, 0x57                    // push r15
};

// 4. UCameraFocusTargetComponent::TickComponent (0x00420170, 19 B, RIP-independent)
static constexpr u8 kPrologue_FocusTargetTick[19] = {
    0x48, 0x89, 0x5C, 0x24, 0x18,       // mov qword ptr [rsp+0x18], rbx
    0x55,                               // push rbp
    0x48, 0x8B, 0xEC,                   // mov rbp, rsp
    0x48, 0x83, 0xEC, 0x70,             // sub rsp, 0x70
    0x44, 0x0F, 0x29, 0x44, 0x24, 0x40  // movaps xmmword ptr [rsp+0x40], xmm8
};

// Minimal UE 4.18 structs.
struct FRefControllerFast {
    void** VTable;
    i32    SharedReferenceCount;
    i32    WeakReferenceCount;
};
static_assert(offsetof(FRefControllerFast, SharedReferenceCount) == 0x08, "SharedReferenceCount");
static_assert(offsetof(FRefControllerFast, WeakReferenceCount)   == 0x0C, "WeakReferenceCount");

struct FSharedPtrArg {
    void*               Object;
    FRefControllerFast* SharedReferenceCount;
};
static_assert(sizeof(FSharedPtrArg) == 0x10, "FSharedPtrArg size");

// Verified at FWindowsApplication::ProcessDeferredMessage (0x00A86440..0x00A86477, stride 0x40 @ 0x00A8620B).
struct FDeferredWindowsMessage {
    void*               NativeWindow;  // +0x00 TWeakPtr<FWindowsWindow>::Object
    FRefControllerFast* RefController; // +0x08 TWeakPtr<FWindowsWindow>::WeakReferenceCount
    void*               HWnd;          // +0x10 HWND
    u32                 Message;       // +0x18 UINT
    u32                 Pad1C;         // +0x1C
    u64                 WParam;        // +0x20 WPARAM
    i64                 LParam;        // +0x28 LPARAM
};
static_assert(offsetof(FDeferredWindowsMessage, Message) == 0x18, "FDeferredWindowsMessage::Message");
static_assert(offsetof(FDeferredWindowsMessage, WParam)  == 0x20, "FDeferredWindowsMessage::WParam");
static_assert(offsetof(FDeferredWindowsMessage, LParam)  == 0x28, "FDeferredWindowsMessage::LParam");
struct FString {
    wchar_t* Data;
    i32      ArrayNum;
    i32      ArrayMax;
};
static_assert(sizeof(FString) == 0x10, "FString size");

struct FName {
    i32 ComparisonIndex;
    i32 Number;
};
static_assert(sizeof(FName) == 0x08, "FName size");

struct FKeySlice {
    FName KeyName;
};

struct FKeyTableEntry {
    u64              KeyCode;
    const FKeySlice* KeyPtr;
};
static_assert(sizeof(FKeyTableEntry) == 0x10, "FKeyTableEntry size");

struct FKeyTableArray {
    const FKeyTableEntry* Data;
    i32                   ArrayNum;
    i32                   ArrayMax;
};
static_assert(sizeof(FKeyTableArray) == 0x10, "FKeyTableArray size");

struct FStructBaseChain {
    FStructBaseChain** StructBaseChainArray;
    i32                NumStructBasesInChainMinusOne;
    i32                Pad0C;
};

struct UStructBase {
    u8               Pad00[0x88];
    FStructBaseChain BaseChain;
};
static_assert(offsetof(UStructBase, BaseChain) == 0x88, "UStructBase::BaseChain");

struct UObjectHeader {
    void**       VTable;
    u32          ObjectFlags;
    i32          InternalIndex;
    UStructBase* ClassPrivate;
    FName        NamePrivate;
    void*        OuterPrivate;
};
static_assert(offsetof(UObjectHeader, ObjectFlags)  == 0x08, "UObjectHeader::ObjectFlags");
static_assert(offsetof(UObjectHeader, ClassPrivate) == 0x10, "UObjectHeader::ClassPrivate");

inline bool IsValidUObject(const UObjectHeader* obj) {
    return obj != nullptr
        && obj->VTable != nullptr
        && obj->ClassPrivate != nullptr
        && (obj->ObjectFlags & kRF_PendingKillOrDestroy) == 0;
}

inline bool IsAObject(const UObjectHeader* obj, const UStructBase* targetClass) {
    if (!IsValidUObject(obj) || !targetClass) {
        return false;
    }
    const FStructBaseChain& self   = obj->ClassPrivate->BaseChain;
    const FStructBaseChain& parent = targetClass->BaseChain;
    const i32 parentIdx = parent.NumStructBasesInChainMinusOne;
    return parentIdx >= 0
        && parentIdx <= self.NumStructBasesInChainMinusOne
        && self.StructBaseChainArray != nullptr
        && self.StructBaseChainArray[parentIdx] == &parent;
}

// Returns true when TimeDateStamp and SizeOfImage match the supported Nov 2022 Ace7Game.exe build.
inline bool IsExpectedBuildPeInfo(u32 stamp, u32 sizeOfImage) {
    return stamp == kExpectedTimeDateStamp && sizeOfImage == kExpectedSizeOfImage;
}

// Reads TimeDateStamp and SizeOfImage from a bounded 64-bit PE header view.
inline bool ReadPe64ImageInfo(
    const u8* imageBase,
    std::size_t maxLen,
    u32* outStamp = nullptr,
    u32* outSizeOfImage = nullptr)
{
    if (!imageBase || maxLen < 0x40u || imageBase[0] != 'M' || imageBase[1] != 'Z') {
        return false;
    }
    u32 e_lfanew = 0;
    for (int i = 0; i < 4; ++i) {
        e_lfanew |= static_cast<u32>(imageBase[0x3C + i]) << (i * 8);
    }
    if (e_lfanew < 0x40u || e_lfanew > 0x1000u || static_cast<std::size_t>(e_lfanew) + 0x108u > maxLen) {
        return false;
    }
    const u8* nt = imageBase + e_lfanew;
    if (nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) {
        return false;
    }
    const u16 machine = static_cast<u16>(nt[4] | (static_cast<u16>(nt[5]) << 8));
    if (machine != 0x8664u) {
        return false;
    }
    u32 stamp = 0;
    for (int i = 0; i < 4; ++i) {
        stamp |= static_cast<u32>(nt[8 + i]) << (i * 8);
    }
    const u8* opt = nt + 24;
    const u16 optMagic = static_cast<u16>(opt[0] | (static_cast<u16>(opt[1]) << 8));
    if (optMagic != 0x020Bu) {
        return false;
    }
    u32 sizeOfImg = 0;
    for (int i = 0; i < 4; ++i) {
        sizeOfImg |= static_cast<u32>(opt[56 + i]) << (i * 8);
    }
    if (sizeOfImg < 0x1000u) {
        return false;
    }
    if (outStamp) {
        *outStamp = stamp;
    }
    if (outSizeOfImage) {
        *outSizeOfImage = sizeOfImg;
    }
    return true;
}

// Offline reference-image check: Steam Ace7Game.exe timestamp, SizeOfImage, and RSDS PDB GUID.
inline bool CheckPeIdentity(const u8* imageBase, std::size_t imageLen, bool isFileMapped, u32* outStamp = nullptr, u32* outSizeOfImage = nullptr) {
    if (!imageBase || imageLen < 0x100) {
        return false;
    }
    if (imageBase[0] != 'M' || imageBase[1] != 'Z') {
        return false;
    }
    u32 e_lfanew = 0;
    for (int i = 0; i < 4; ++i) {
        e_lfanew |= static_cast<u32>(imageBase[0x3C + i]) << (i * 8);
    }
    if (e_lfanew + 0x108 > imageLen) {
        return false;
    }
    const u8* nt = imageBase + e_lfanew;
    if (nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) {
        return false;
    }
    u16 machine = static_cast<u16>(nt[4] | (static_cast<u16>(nt[5]) << 8));
    if (machine != 0x8664u) {
        return false;
    }
    u32 stamp = 0;
    for (int i = 0; i < 4; ++i) {
        stamp |= static_cast<u32>(nt[8 + i]) << (i * 8);
    }
    const u8* opt = nt + 24;
    u16 optMagic = static_cast<u16>(opt[0] | (static_cast<u16>(opt[1]) << 8));
    if (optMagic != 0x020Bu) {
        return false;
    }
    u32 sizeOfImg = 0;
    for (int i = 0; i < 4; ++i) {
        sizeOfImg |= static_cast<u32>(opt[56 + i]) << (i * 8);
    }
    if (outStamp) *outStamp = stamp;
    if (outSizeOfImage) *outSizeOfImage = sizeOfImg;
    if (stamp != kExpectedTimeDateStamp || sizeOfImg != kExpectedSizeOfImage) {
        return false;
    }
    u32 numRvas = 0;
    for (int i = 0; i < 4; ++i) {
        numRvas |= static_cast<u32>(opt[108 + i]) << (i * 8);
    }
    if (numRvas <= 6) {
        return false;
    }
    // Debug directory (index 6 at opt + 112 + 6*8 = opt + 160).
    u32 dbgRva = 0, dbgSize = 0;
    for (int i = 0; i < 4; ++i) {
        dbgRva  |= static_cast<u32>(opt[160 + i]) << (i * 8);
        dbgSize |= static_cast<u32>(opt[164 + i]) << (i * 8);
    }
    if (!dbgRva || dbgSize < 28 || static_cast<std::size_t>(dbgRva) + dbgSize > imageLen) {
        return false;
    }
    (void)isFileMapped;
    const u32 count = dbgSize / 28;
    for (u32 idx = 0; idx < count; ++idx) {
        const u8* entry = imageBase + dbgRva + idx * 28;
        u32 type = 0, szData = 0, addrRaw = 0;
        for (int i = 0; i < 4; ++i) {
            type    |= static_cast<u32>(entry[12 + i]) << (i * 8);
            szData  |= static_cast<u32>(entry[16 + i]) << (i * 8);
            addrRaw |= static_cast<u32>(entry[20 + i]) << (i * 8); // AddressOfRawData (RVA)
        }
        if (type == 2 && szData >= 24 && static_cast<std::size_t>(addrRaw) + 24 <= imageLen) {
            const u8* cv = imageBase + addrRaw;
            if (cv[0] == 'R' && cv[1] == 'S' && cv[2] == 'D' && cv[3] == 'S') {
                bool guidOk = true;
                for (int i = 0; i < 16; ++i) {
                    if (cv[4 + i] != kExpectedPdbGuid[i]) {
                        guidOk = false;
                        break;
                    }
                }
                u32 age = 0;
                for (int i = 0; i < 4; ++i) {
                    age |= static_cast<u32>(cv[20 + i]) << (i * 8);
                }
                if (guidOk && age == kExpectedPdbAge) {
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace ac7
