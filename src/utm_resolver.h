#pragma once

// UnifiedTargetMnK portable Post-Top Gun symbol resolver (Hybrid Fast-Path + Fail-Closed Fallback).
// Vendored headers only (100% standalone repo). Pure C++14 (MSVC 14.0 /MT /W4 /WX), KERNEL32.dll-only.

#include "ac7_offsets.h"
#include "portable/ac7_common_symbols.h"
#include "portable/aob_scan.h"
#include "portable/pdata_unwind.h"
#include "portable/pe_sections.h"

#include <cstddef>
#include <cstdint>

namespace utm {

struct ResolvedSymbols {
    ac7::u32 focusTargetTick          = 0u;
    ac7::u32 optionsBindKeys          = 0u;
    ac7::u32 onTrackPressed           = 0u;
    ac7::u32 processDeferredMessage   = 0u;
    ac7::u32 applyKeyboardKeyAssign   = 0u;
    ac7::u32 delegateIsBound          = 0u;
    ac7::u32 nimbusGameInstStaticCls  = 0u;
    ac7::u32 fmemoryFree              = 0u;
    ac7::u32 fnameToString            = 0u;
    ac7::u32 getFirstPlayerController = 0u;
    ac7::u32 forceRebuildKeyMaps      = 0u;
    ac7::u32 gKeyTable                = 0u;
    ac7::u32 gEngine                  = 0u;
    ac7::u32 offPlaneInputEnabled     = 0u;
    ac7::u32 offPlaneTargetSel        = 0u;
    ac7::u32 offTgtSelHoldTimer       = 0u;
    bool     isFastPath               = false;
    bool     valid                    = false;
    const char* failReason            = nullptr;
};

inline ResolvedSymbols MakeNov2022Symbols() {
    ResolvedSymbols s;
    s.focusTargetTick          = ac7::rva::UCameraFocusTarget_Tick;
    s.optionsBindKeys          = ac7::rva::Options_BindKeys;
    s.onTrackPressed           = ac7::rva::APlayerPlane_OnTrackPressed;
    s.processDeferredMessage   = ac7::rva::WinApp_ProcessDeferredMessage;
    s.applyKeyboardKeyAssign   = ac7::rva::Options_ApplyKeyboardKeyAssign;
    s.delegateIsBound          = ac7::rva::FDelegate_IsBound;
    s.nimbusGameInstStaticCls  = ac7::rva::UNimbusGameInstance_StaticClass;
    s.fmemoryFree              = ac7::rva::FMemory_Free;
    s.fnameToString            = ac7::rva::FName_ToString;
    s.getFirstPlayerController = ac7::rva::GetFirstPlayerController;
    s.forceRebuildKeyMaps      = ac7::rva::UPlayerInput_ForceRebuildMaps;
    s.gKeyTable                = ac7::rva::g_KeyTable;
    s.gEngine                  = ac7::rva::g_Engine;
    s.offPlaneInputEnabled     = static_cast<ac7::u32>(ac7::kPlane_bInputEnabled);
    s.offPlaneTargetSel        = static_cast<ac7::u32>(ac7::kPlane_TargetSelectionComp);
    s.offTgtSelHoldTimer       = static_cast<ac7::u32>(ac7::kTgtSel_HoldTimer);
    s.isFastPath               = true;
    s.valid                    = true;
    return s;
}

inline ResolvedSymbols ResolveSymbolsDynamic(const ac7p::PeImageInfo& pe) {
    ResolvedSymbols out;
    if (!ac7p::LooksLikeAce7Image(pe)) {
        out.failReason = "host does not resemble Ace7Game.exe shipping image";
        return out;
    }

    // 1. UCameraFocusTargetComponent::TickComponent — body-anchored at +0x1F.
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "48 83 BB F8 00 00 00 00 0F 84 ?? ?? ?? ?? 48 8B 83 F0 00 00 00 "
            "48 89 B4 24 80 00 00 00 0F 29 74 24 60 0F 29 7C 24 50 0F 57 FF "
            "80 B8 12 0E 00 00 00");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.focusTargetTick)) {
            out.failReason = "failed to uniquely locate UCameraFocusTarget_Tick";
            return out;
        }
    }

    // 2. Options_BindKeys — body-anchored at +0x29; extracts g_KeyTable.
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "84 C0 74 31 44 0F B6 C8 8B CD 48 8B 05 ?? ?? ?? ?? 4D 03 C9 "
            "4A 8B 74 C8 08 48 8B D6 E8 ?? ?? ?? ??");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.optionsBindKeys)) {
            out.failReason = "failed to uniquely locate Options_BindKeys";
            return out;
        }
        if (!ac7p::DecodeRipRel32(pe, hit.firstRva + 10u, 3u, 7u, out.gKeyTable)) {
            out.failReason = "failed to decode g_KeyTable from Options_BindKeys";
            return out;
        }
    }

    // 3. APlayerPlane_OnTrackPressed (complete 32-byte leaf function); extracts field offsets.
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "80 B9 ?? ?? ?? ?? 00 74 16 48 8B 81 ?? ?? ?? ?? 48 85 C0 74 0A "
            "C7 80 ?? ?? ?? ?? 00 00 00 00 C3");
        if (!hit.IsUnique()) {
            out.failReason = "failed to uniquely locate APlayerPlane_OnTrackPressed";
            return out;
        }
        out.onTrackPressed = hit.firstRva;
        if (!ac7p::ReadU32At(pe, hit.firstRva + 2u, out.offPlaneInputEnabled) ||
            !ac7p::ReadU32At(pe, hit.firstRva + 12u, out.offPlaneTargetSel) ||
            !ac7p::ReadU32At(pe, hit.firstRva + 23u, out.offTgtSelHoldTimer))
        {
            out.failReason = "failed to extract offsets from APlayerPlane_OnTrackPressed";
            return out;
        }
    }

    // 4. FWindowsApplication::ProcessDeferredMessage — body-anchored at +0x43.
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "44 39 B1 D0 01 00 00 0F 84 ?? ?? ?? ?? 4C 39 32 0F 84 ?? ?? ?? ?? "
            "48 8B 4A 08 48 85 C9 0F 84 ?? ?? ?? ?? 44 39 71 08 0F 8E ?? ?? ?? ??");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.processDeferredMessage)) {
            out.failReason = "failed to uniquely locate WinApp_ProcessDeferredMessage";
            return out;
        }
    }

    // 5. Options_ApplyKeyboardKeyAssign — extracts g_Engine, UNimbusGameInstance_StaticClass,
    //    GetFirstPlayerController, and UPlayerInput_ForceRebuildMaps.
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "48 8B 0D ?? ?? ?? ?? 0F B6 F2 48 8B 89 20 07 00 00 E8 ?? ?? ?? ?? "
            "48 8B F8 48 85 C0 74 2D E8 ?? ?? ?? ??");
        if (!hit.IsUnique() || !ac7p::ResolveFunctionRootRva(pe, hit.firstRva, out.applyKeyboardKeyAssign)) {
            out.failReason = "failed to uniquely locate Options_ApplyKeyboardKeyAssign";
            return out;
        }
        if (!ac7p::DecodeRipRel32(pe, hit.firstRva, 3u, 7u, out.gEngine) ||
            !ac7p::DecodeRipRel32(pe, hit.firstRva + 30u, 1u, 5u, out.nimbusGameInstStaticCls))
        {
            out.failReason = "failed to decode g_Engine / UNimbusGameInstance::StaticClass";
            return out;
        }

        const ac7p::FunctionBounds fb = ac7p::ResolveFunctionBounds(pe, out.applyKeyboardKeyAssign);
        if (!fb.valid) {
            out.failReason = "failed to resolve ApplyKeyboardKeyAssign bounds";
            return out;
        }
        const ac7p::Pattern tailPat = ac7p::ParsePattern(
            "48 8B 05 ?? ?? ?? ?? 48 8B 88 20 07 00 00 48 8B 01 FF 90 38 01 00 00 "
            "48 8B C8 33 D2 E8 ?? ?? ?? ?? 33 D2 48 8B 88 88 04 00 00 E8 ?? ?? ?? ??");
        const ac7p::ScanResult tHit = ac7p::ScanRange(pe, fb.rootBeginRva, fb.spanEndRva - fb.rootBeginRva, tailPat, 2u);
        if (!tHit.IsUnique()) {
            out.failReason = "failed to locate rebuild tail inside Options_ApplyKeyboardKeyAssign";
            return out;
        }
        ac7::u32 gEngCheck = 0u;
        if (!ac7p::DecodeRipRel32(pe, tHit.firstRva, 3u, 7u, gEngCheck) || gEngCheck != out.gEngine ||
            !ac7p::DecodeRipRel32(pe, tHit.firstRva + 28u, 1u, 5u, out.getFirstPlayerController) ||
            !ac7p::DecodeRipRel32(pe, tHit.firstRva + 42u, 1u, 5u, out.forceRebuildKeyMaps))
        {
            out.failReason = "failed to decode GetFirstPlayerController / ForceRebuildKeyMaps";
            return out;
        }
    }

    // 6. FDelegate::IsBound.
    {
        const ac7p::ScanResult hit = ac7p::ScanTextUnique(
            pe,
            "48 83 EC 28 83 79 30 00 4C 8B C1 74 2A 48 8B 41 20 48 F7 D8 "
            "48 1B C9 48 F7 D9 48 FF C9 49 23 C8 49 0B 48 20 74 11");
        if (!hit.IsUnique()) {
            out.failReason = "failed to uniquely locate FDelegate_IsBound";
            return out;
        }
        out.delegateIsBound = hit.firstRva;
    }

    // 7. Common UE 4.18 helpers: FMemory::Free & FName::ToString.
    if (!ac7p::ResolveFMemoryFree(pe, out.fmemoryFree)) {
        out.failReason = "failed to resolve FMemory_Free";
        return out;
    }
    if (!ac7p::ResolveFNameToString(pe, out.fnameToString)) {
        out.failReason = "failed to resolve FName_ToString";
        return out;
    }

    out.isFastPath = false;
    out.valid      = true;
    return out;
}

inline ResolvedSymbols ResolveSymbolsHybrid(const ac7::u8* gameBase, std::size_t maxBytes = 0u, bool forcePortable = false) {
    ResolvedSymbols out;
    ac7p::PeImageInfo pe;
    if (!ac7p::ParsePeImage(gameBase, maxBytes, pe)) {
        out.failReason = "invalid 64-bit PE image";
        return out;
    }
    if (!forcePortable && ac7p::IsNov2022Build(pe, false)) {
        return MakeNov2022Symbols();
    }
    return ResolveSymbolsDynamic(pe);
}

} // namespace utm
