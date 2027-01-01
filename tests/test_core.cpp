// Offline unit tests + optional reference-image PE GUID & prologue verification
// for UnifiedTargetMnK.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../src/ac7_offsets.h"
#include "../src/config.h"
#ifdef AC7_ENABLE_PORTABLE
#include "../src/utm_resolver.h"
#include "../src/portable/hde64_reloc.h"
#include "../src/portable/trampoline_v2.h"
#endif

namespace {

int g_Passed = 0;
int g_Failed = 0;

void Expect(bool cond, const char* expr, const char* testName, int line) {
    if (!cond) {
        std::printf("[FAIL] %s (line %d): %s\n", testName, line, expr);
        ++g_Failed;
    }
}

#define CHECK(cond) Expect((cond), #cond, kTestName, __LINE__)

void TestDefaultsAndIniParsing() {
    const char* kTestName = "DefaultsAndIniParsing";
    const utm::Config def;
    CHECK(def.enabled == true);
    CHECK(def.keepSeparateTrackKey == true);
    CHECK(def.includeSecondaryKey == true);
    CHECK(def.fixMouseDoubleClickDrop == true);
    CHECK(def.holdThresholdSeconds == 0.0f);
    CHECK(def.verboseLogging == true);

    const std::string ini =
        "\xEF\xBB\xBF"
        "; comment line\n"
        "[General]\n"
        "Enabled = 1 ; inline comment\n"
        "KeepSeparateTrackKey = false\n"
        "IncludeSecondaryKey = 0 # hash comment\n"
        "FixMouseDoubleClickDrop = off\n"
        "HoldThresholdSeconds = 0.25\n"
        "VerboseLog = no\n"
        "[OtherSection]\n"
        "Enabled = 0\n";
    const utm::Config parsed = utm::ParseIniText(ini);
    CHECK(parsed.enabled == true);
    CHECK(parsed.keepSeparateTrackKey == false);
    CHECK(parsed.includeSecondaryKey == false);
    CHECK(parsed.fixMouseDoubleClickDrop == false);
    CHECK(std::fabs(parsed.holdThresholdSeconds - 0.25f) < 1e-5f);
    CHECK(parsed.verboseLogging == false);
    CHECK(parsed.hasOutdatedIni == false);

    // Clean break: legacy VerboseLogging warns and leaves verboseLogging at default.
    const utm::Config legacy = utm::ParseIniText("[General]\nVerboseLogging = 0\n");
    CHECK(legacy.verboseLogging == true);
    CHECK(legacy.hasOutdatedIni == true);

    // Invalid / boundary hold thresholds.
    CHECK(utm::ClampHoldThreshold(0.0f) == 0.0f);
    CHECK(utm::ClampHoldThreshold(-1.0f) == 0.0f);
    CHECK(std::fabs(utm::ClampHoldThreshold(0.01f) - utm::kMinHoldThreshold) < 1e-5f);
    CHECK(std::fabs(utm::ClampHoldThreshold(9.99f) - utm::kMaxHoldThreshold) < 1e-5f);

    const utm::Config badNum = utm::ParseIniText("HoldThresholdSeconds = nope\nEnabled = maybe\n");
    CHECK(badNum.holdThresholdSeconds == 0.0f);
    CHECK(badNum.enabled == true);

    // Shipped UnifiedTargetMnK.ini must parse cleanly without outdated-INI warnings.
    {
        std::string srcPath(__FILE__);
        const std::size_t s1 = srcPath.find_last_of("\\/");
        if (s1 != std::string::npos) srcPath.resize(s1);
        const std::size_t s2 = srcPath.find_last_of("\\/");
        const std::string rootDir = (s2 != std::string::npos) ? srcPath.substr(0, s2) : ".";
        std::ifstream f(rootDir + "/ue4ss/Mods/UnifiedTargetMnK/UnifiedTargetMnK.ini", std::ios::binary);
        CHECK(static_cast<bool>(f));
        const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        const utm::Config shipped = utm::ParseIniText(text);
        CHECK(shipped.enabled && shipped.keepSeparateTrackKey && shipped.includeSecondaryKey
            && shipped.fixMouseDoubleClickDrop && shipped.holdThresholdSeconds == 0.0f
            && shipped.verboseLogging && !shipped.hasOutdatedIni);
    }
    ++g_Passed;
}

void TestMirrorPlanAllCases() {
    const char* kTestName = "MirrorPlanAllCases";

    // 1. Disabled -> vanilla passthrough.
    {
        utm::Config c;
        c.enabled = false;
        const auto p = utm::ComputeMirrorPlan(c, 5, 6, 2, 15);
        CHECK(p.callOriginalTrack == true);
        CHECK(p.mirrorKey1 == 0 && p.mirrorKey2 == 0);
        CHECK(!p.HasMirrorKeys());
    }

    // 2. Enabled, keep separate track key, mirror both primary & secondary.
    {
        utm::Config c;
        const auto p = utm::ComputeMirrorPlan(c, 5, 0, 2, 15);
        CHECK(p.callOriginalTrack == true);
        CHECK(p.mirrorKey1 == 2 && p.mirrorKey2 == 15);
        CHECK(p.HasMirrorKeys());
    }

    // 3. Enabled, drop separate track key, mirror both.
    {
        utm::Config c;
        c.keepSeparateTrackKey = false;
        const auto p = utm::ComputeMirrorPlan(c, 5, 6, 2, 15);
        CHECK(p.callOriginalTrack == false);
        CHECK(p.mirrorKey1 == 2 && p.mirrorKey2 == 15);
    }

    // 4. Enabled, primary only (IncludeSecondaryKey = false).
    {
        utm::Config c;
        c.includeSecondaryKey = false;
        const auto p = utm::ComputeMirrorPlan(c, 5, 0, 2, 15);
        CHECK(p.callOriginalTrack == true);
        CHECK(p.mirrorKey1 == 2 && p.mirrorKey2 == 0);
    }

    // 5. Deduplicate against kept TrackTarget keys & collapse k2 -> k1.
    {
        utm::Config c;
        c.keepSeparateTrackKey = true;
        const auto p = utm::ComputeMirrorPlan(c, 2, 0, 2, 15);
        CHECK(p.callOriginalTrack == true);
        CHECK(p.mirrorKey1 == 15 && p.mirrorKey2 == 0);
    }

    // 6. Both switch keys already identical to track keys -> no redundant mirror call.
    {
        utm::Config c;
        const auto p = utm::ComputeMirrorPlan(c, 2, 15, 15, 2);
        CHECK(p.callOriginalTrack == true);
        CHECK(!p.HasMirrorKeys());
    }

    // 7. Identical switchKey1 == switchKey2 -> deduplicated.
    {
        utm::Config c;
        c.keepSeparateTrackKey = false;
        const auto p = utm::ComputeMirrorPlan(c, 0, 0, 2, 2);
        CHECK(p.callOriginalTrack == false);
        CHECK(p.mirrorKey1 == 2 && p.mirrorKey2 == 0);
    }

    // 8. Primary switch unbound (0), secondary bound (15) -> collapsed to mirrorKey1.
    {
        utm::Config c;
        const auto p = utm::ComputeMirrorPlan(c, 5, 0, 0, 15);
        CHECK(p.callOriginalTrack == true);
        CHECK(p.mirrorKey1 == 15 && p.mirrorKey2 == 0);
    }

    // 9. Both switch keys unbound -> no mirror call.
    {
        utm::Config c;
        const auto p = utm::ComputeMirrorPlan(c, 5, 0, 0, 0);
        CHECK(p.callOriginalTrack == true);
        CHECK(!p.HasMirrorKeys());
    }

    ++g_Passed;
}

void TestDoubleClickMappingAndFocusTracker() {
    const char* kTestName = "DoubleClickMappingAndFocusTracker";

    // EMouseButtons::Type mapping for WM_*BUTTONDBLCLK (matches 0x00A86C60..0x00A86CB8).
    CHECK(utm::MapDoubleClickToMouseButton(0x0203u, 0u) == 0); // WM_LBUTTONDBLCLK -> Left
    CHECK(utm::MapDoubleClickToMouseButton(0x0209u, 0u) == 1); // WM_MBUTTONDBLCLK -> Middle
    CHECK(utm::MapDoubleClickToMouseButton(0x0206u, 0u) == 2); // WM_RBUTTONDBLCLK -> Right
    CHECK(utm::MapDoubleClickToMouseButton(0x020Du, 0x00010000ull) == 3); // XBUTTON1 -> Thumb01
    CHECK(utm::MapDoubleClickToMouseButton(0x020Du, 0x00020000ull) == 4); // XBUTTON2 -> Thumb02
    CHECK(utm::MapDoubleClickToMouseButton(0x0204u, 0u) == -1); // WM_RBUTTONDOWN ignored
    CHECK(utm::MapDoubleClickToMouseButton(0x0205u, 0u) == -1); // WM_RBUTTONUP ignored
    CHECK(utm::MapDoubleClickToMouseButton(0x0200u, 0u) == -1); // WM_MOUSEMOVE ignored

    // FocusHoldTracker: simulate UCameraFocusTargetComponent::Tick (+0x10C vs hardcoded 0.25f).
    const int dummyCompA = 1;
    const int dummyCompB = 2;
    auto simTick = [](utm::FocusHoldTracker& tr, const void* comp, float& timer, float dt, float desired, bool axisDown) -> bool {
        float sentinel = 0.0f, candidate = 0.0f;
        const bool driving = tr.BeginTick(comp, timer, dt, desired, &sentinel, &candidate);
        if (driving) {
            timer = sentinel;
        }
        bool triggered = false;
        if (axisDown) {
            timer += dt;
            triggered = (timer > ac7::kFocus_StockHoldSeconds);
        } else {
            timer = 0.0f;
        }
        if (driving) {
            timer = tr.EndTick(timer, candidate);
        }
        return triggered;
    };

    // Faster-than-stock override (0.12s < 0.25s).
    {
        utm::FocusHoldTracker tr;
        float timer = 0.0f;
        CHECK(!simTick(tr, &dummyCompA, timer, 0.05f, 0.12f, true));
        CHECK(std::fabs(timer - 0.05f) < 1e-5f);
        CHECK(!simTick(tr, &dummyCompA, timer, 0.05f, 0.12f, true));
        CHECK(std::fabs(timer - 0.10f) < 1e-5f);
        CHECK(simTick(tr, &dummyCompA, timer, 0.05f, 0.12f, true));
        CHECK(std::fabs(timer - 0.15f) < 1e-5f);
        // Release resets cleanly to 0.
        CHECK(!simTick(tr, &dummyCompA, timer, 0.016f, 0.12f, false));
        CHECK(timer == 0.0f);
    }

    // Slower-than-stock override (0.40s > 0.25s), including a large 0.30s lag spike.
    {
        utm::FocusHoldTracker tr;
        float timer = 0.0f;
        CHECK(!simTick(tr, &dummyCompA, timer, 0.30f, 0.40f, true));
        CHECK(std::fabs(timer - 0.30f) < 1e-5f);
        CHECK(simTick(tr, &dummyCompA, timer, 0.15f, 0.40f, true));
        CHECK(std::fabs(timer - 0.45f) < 1e-5f);
        // External ResetFocusTarget zeroes timer between ticks.
        timer = 0.0f;
        CHECK(!simTick(tr, &dummyCompA, timer, 0.05f, 0.40f, true));
        CHECK(std::fabs(timer - 0.05f) < 1e-5f);
    }

    // Zero-dt tick, component switch, and stock passthrough (desired == 0).
    {
        utm::FocusHoldTracker tr;
        float timer = 0.0f;
        CHECK(!simTick(tr, &dummyCompA, timer, 0.0f, 0.15f, true));
        CHECK(timer == 0.0f);
        CHECK(!simTick(tr, &dummyCompA, timer, 0.10f, 0.15f, true));
        // Switch component pointer with zero timer -> starts fresh.
        float timerB = 0.0f;
        CHECK(!simTick(tr, &dummyCompB, timerB, 0.10f, 0.15f, true));
        CHECK(std::fabs(timerB - 0.10f) < 1e-5f);
        // Stock passthrough (0.0f) uses hardcoded 0.25f directly.
        float timerS = 0.0f;
        CHECK(!simTick(tr, &dummyCompB, timerS, 0.20f, 0.0f, true));
        CHECK(simTick(tr, &dummyCompB, timerS, 0.10f, 0.0f, true));
    }

    ++g_Passed;
}

void WriteLe16(std::vector<ac7::u8>& buf, std::size_t off, ac7::u16 v) {
    buf[off + 0] = static_cast<ac7::u8>(v & 0xFFu);
    buf[off + 1] = static_cast<ac7::u8>((v >> 8) & 0xFFu);
}

void WriteLe32(std::vector<ac7::u8>& buf, std::size_t off, ac7::u32 v) {
    buf[off + 0] = static_cast<ac7::u8>(v & 0xFFu);
    buf[off + 1] = static_cast<ac7::u8>((v >> 8) & 0xFFu);
    buf[off + 2] = static_cast<ac7::u8>((v >> 16) & 0xFFu);
    buf[off + 3] = static_cast<ac7::u8>((v >> 24) & 0xFFu);
}

void TestPeBuildCheck() {
    const char* kTestName = "PeBuildCheck";
    std::vector<ac7::u8> pe(0x200u, 0u);
    pe[0] = 'M';
    pe[1] = 'Z';
    const std::size_t lfanew = 0x80u;
    WriteLe32(pe, 0x3Cu, static_cast<ac7::u32>(lfanew));
    pe[lfanew + 0] = 'P';
    pe[lfanew + 1] = 'E';
    WriteLe16(pe, lfanew + 4u, 0x8664u);
    WriteLe32(pe, lfanew + 8u, ac7::kExpectedTimeDateStamp);
    WriteLe16(pe, lfanew + 24u, 0x020Bu);
    WriteLe32(pe, lfanew + 24u + 56u, ac7::kExpectedSizeOfImage);

    ac7::u32 stamp = 0;
    ac7::u32 soi = 0;
    CHECK(ac7::ReadPe64ImageInfo(pe.data(), pe.size(), &stamp, &soi));
    CHECK(ac7::IsExpectedBuildPeInfo(stamp, soi));

    CHECK(!ac7::ReadPe64ImageInfo(pe.data(), lfanew + 0x100u, &stamp, &soi));
    CHECK(!ac7::ReadPe64ImageInfo(pe.data(), 0x20u, &stamp, &soi));

    std::vector<ac7::u8> badStamp = pe;
    WriteLe32(badStamp, lfanew + 8u, ac7::kExpectedTimeDateStamp ^ 1u);
    CHECK(ac7::ReadPe64ImageInfo(badStamp.data(), badStamp.size(), &stamp, &soi));
    CHECK(!ac7::IsExpectedBuildPeInfo(stamp, soi));

    std::vector<ac7::u8> badSoi = pe;
    WriteLe32(badSoi, lfanew + 24u + 56u, ac7::kExpectedSizeOfImage - 0x1000u);
    CHECK(ac7::ReadPe64ImageInfo(badSoi.data(), badSoi.size(), &stamp, &soi));
    CHECK(!ac7::IsExpectedBuildPeInfo(stamp, soi));

    std::vector<ac7::u8> x86 = pe;
    WriteLe16(x86, lfanew + 4u, 0x014Cu);
    CHECK(!ac7::ReadPe64ImageInfo(x86.data(), x86.size(), &stamp, &soi));

    std::vector<ac7::u8> pe32 = pe;
    WriteLe16(pe32, lfanew + 24u, 0x010Bu);
    CHECK(!ac7::ReadPe64ImageInfo(pe32.data(), pe32.size(), &stamp, &soi));

    ++g_Passed;
}

void TestReferenceImage(const char* path) {
    const char* kTestName = "ReferenceImageCheck";
    std::ifstream ifs(path, std::ios::in | std::ios::binary | std::ios::ate);
    CHECK(ifs.is_open());
    if (!ifs.is_open()) {
        return;
    }
    const std::streamoff sz = ifs.tellg();
    CHECK(sz == static_cast<std::streamoff>(ac7::kExpectedSizeOfImage));
    ifs.seekg(0, std::ios::beg);
    std::vector<ac7::u8> img(static_cast<std::size_t>(sz));
    ifs.read(reinterpret_cast<char*>(img.data()), sz);
    CHECK(ifs.good());

    ac7::u32 stamp = 0, imgSize = 0;
    CHECK(ac7::ReadPe64ImageInfo(img.data(), img.size(), &stamp, &imgSize));
    CHECK(ac7::IsExpectedBuildPeInfo(stamp, imgSize));
    CHECK(ac7::CheckPeIdentity(img.data(), img.size(), false, &stamp, &imgSize));
    CHECK(std::memcmp(img.data() + ac7::rva::Options_BindKeys,
        ac7::kPrologue_BindKeys, sizeof(ac7::kPrologue_BindKeys)) == 0);
    CHECK(std::memcmp(img.data() + ac7::rva::Options_ApplyKeyboardKeyAssign,
        ac7::kPrologue_ApplyKeyboardKeyAssign, sizeof(ac7::kPrologue_ApplyKeyboardKeyAssign)) == 0);
    CHECK(std::memcmp(img.data() + ac7::rva::FDelegate_IsBound,
        ac7::kPrologue_DelegateIsBound, sizeof(ac7::kPrologue_DelegateIsBound)) == 0);
    CHECK(std::memcmp(img.data() + ac7::rva::APlayerPlane_OnTrackPressed,
        ac7::kFullFn_OnTrackTargetPressed, sizeof(ac7::kFullFn_OnTrackTargetPressed)) == 0);
    CHECK(std::memcmp(img.data() + ac7::rva::WinApp_ProcessDeferredMessage,
        ac7::kPrologue_ProcessDeferredMessage, sizeof(ac7::kPrologue_ProcessDeferredMessage)) == 0);
    CHECK(std::memcmp(img.data() + ac7::rva::UCameraFocusTarget_Tick,
        ac7::kPrologue_FocusTargetTick, sizeof(ac7::kPrologue_FocusTargetTick)) == 0);

    std::printf("[PASS] ReferenceImageCheck: GUID, 4 hook signatures (15B + 32B + 16B + 19B) & 2 helper prologues verified.\n");
    ++g_Passed;

#ifdef AC7_ENABLE_PORTABLE
    {
        kTestName = "ForcedPortableParityCheck";
        const utm::ResolvedSymbols sym = utm::ResolveSymbolsHybrid(img.data(), img.size(), true);
        CHECK(sym.valid && !sym.isFastPath);
        CHECK(sym.focusTargetTick == ac7::rva::UCameraFocusTarget_Tick);
        CHECK(sym.optionsBindKeys == ac7::rva::Options_BindKeys);
        CHECK(sym.onTrackPressed == ac7::rva::APlayerPlane_OnTrackPressed);
        CHECK(sym.processDeferredMessage == ac7::rva::WinApp_ProcessDeferredMessage);
        CHECK(sym.applyKeyboardKeyAssign == ac7::rva::Options_ApplyKeyboardKeyAssign);
        CHECK(sym.delegateIsBound == ac7::rva::FDelegate_IsBound);
        CHECK(sym.nimbusGameInstStaticCls == ac7::rva::UNimbusGameInstance_StaticClass);
        CHECK(sym.fmemoryFree == ac7::rva::FMemory_Free);
        CHECK(sym.fnameToString == ac7::rva::FName_ToString);
        CHECK(sym.getFirstPlayerController == ac7::rva::GetFirstPlayerController);
        CHECK(sym.forceRebuildKeyMaps == ac7::rva::UPlayerInput_ForceRebuildMaps);
        CHECK(sym.gKeyTable == ac7::rva::g_KeyTable);
        CHECK(sym.gEngine == ac7::rva::g_Engine);
        CHECK(sym.offPlaneInputEnabled == ac7::kPlane_bInputEnabled);
        CHECK(sym.offPlaneTargetSel == ac7::kPlane_TargetSelectionComp);
        CHECK(sym.offTgtSelHoldTimer == ac7::kTgtSel_HoldTimer);

        // Verify HDE64 stealLen on all 4 hook entries.
        const ac7::u32 hooks[4] = {
            sym.focusTargetTick, sym.optionsBindKeys, sym.onTrackPressed, sym.processDeferredMessage
        };
        for (int i = 0; i < 4; ++i) {
            std::size_t sl = 0u;
            CHECK(ac7p::ComputeSafeStealLen(img.data() + hooks[i], 32u, 14u, 32u, sl) && sl >= 14u);
        }

        // Chained-hook simulation on body-anchored hooks (FocusTick, BindKeys, DeferredMsg).
        const ac7::u32 bodyHooks[3] = { sym.focusTargetTick, sym.optionsBindKeys, sym.processDeferredMessage };
        ac7::u8 saved[3][16];
        for (int i = 0; i < 3; ++i) {
            std::memcpy(saved[i], img.data() + bodyHooks[i], 16u);
            ac7p::WriteAbsJump(img.data() + bodyHooks[i], reinterpret_cast<const void*>(0x123456789ABCDEF0ull));
            img[bodyHooks[i] + 14u] = 0x90u;
            img[bodyHooks[i] + 15u] = 0x90u;
        }
        const utm::ResolvedSymbols ch = utm::ResolveSymbolsHybrid(img.data(), img.size(), true);
        CHECK(ch.valid &&
              ch.focusTargetTick == ac7::rva::UCameraFocusTarget_Tick &&
              ch.optionsBindKeys == ac7::rva::Options_BindKeys &&
              ch.processDeferredMessage == ac7::rva::WinApp_ProcessDeferredMessage);
        for (int i = 0; i < 3; ++i) {
            std::memcpy(img.data() + bodyHooks[i], saved[i], 16u);
        }
        std::printf("[PASS] ForcedPortableParityCheck: 100%% match to Nov 2022 (13 RVAs + 3 offsets + chained-hook resilience).\n");
        ++g_Passed;
    }
#endif
}

} // namespace

int main(int argc, char** argv) {
    TestDefaultsAndIniParsing();
    TestMirrorPlanAllCases();
    TestDoubleClickMappingAndFocusTracker();
    TestPeBuildCheck();
    if (argc >= 2 && argv[1] && argv[1][0] != '\0') {
        TestReferenceImage(argv[1]);
    } else {
        std::printf("[INFO] Skipping PE reference-image verification (no image path passed).\n");
    }

    std::printf("Summary: %d test group(s) completed, %d assertion failure(s).\n", g_Passed, g_Failed);
    return g_Failed == 0 ? 0 : 1;
}
