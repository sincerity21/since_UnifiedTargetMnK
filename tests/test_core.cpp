// Offline unit tests + optional reference-image PE GUID & prologue verification
// for UnifiedTargetMnK.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "../src/ac7_offsets.h"
#include "../src/config.h"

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
        "VerboseLogging = no\n"
        "[OtherSection]\n"
        "Enabled = 0\n";
    const utm::Config parsed = utm::ParseIniText(ini);
    CHECK(parsed.enabled == true);
    CHECK(parsed.keepSeparateTrackKey == false);
    CHECK(parsed.includeSecondaryKey == false);
    CHECK(parsed.fixMouseDoubleClickDrop == false);
    CHECK(std::fabs(parsed.holdThresholdSeconds - 0.25f) < 1e-5f);
    CHECK(parsed.verboseLogging == false);

    // Invalid / boundary hold thresholds.
    CHECK(utm::ClampHoldThreshold(0.0f) == 0.0f);
    CHECK(utm::ClampHoldThreshold(-1.0f) == 0.0f);
    CHECK(std::fabs(utm::ClampHoldThreshold(0.01f) - utm::kMinHoldThreshold) < 1e-5f);
    CHECK(std::fabs(utm::ClampHoldThreshold(9.99f) - utm::kMaxHoldThreshold) < 1e-5f);

    const utm::Config badNum = utm::ParseIniText("HoldThresholdSeconds = nope\nEnabled = maybe\n");
    CHECK(badNum.holdThresholdSeconds == 0.0f);
    CHECK(badNum.enabled == true);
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
}

} // namespace

int main(int argc, char** argv) {
    TestDefaultsAndIniParsing();
    TestMirrorPlanAllCases();
    TestDoubleClickMappingAndFocusTracker();
    if (argc >= 2 && argv[1] && argv[1][0] != '\0') {
        TestReferenceImage(argv[1]);
    } else {
        std::printf("[INFO] Skipping PE reference-image verification (no image path passed).\n");
    }

    std::printf("Summary: %d test group(s) completed, %d assertion failure(s).\n", g_Passed, g_Failed);
    return g_Failed == 0 ? 0 : 1;
}
