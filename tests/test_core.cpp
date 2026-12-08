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
    CHECK(def.holdThresholdSeconds == 0.0f);
    CHECK(def.verboseLogging == true);

    const std::string ini =
        "\xEF\xBB\xBF"
        "; comment line\n"
        "[General]\n"
        "Enabled = 1 ; inline comment\n"
        "KeepSeparateTrackKey = false\n"
        "IncludeSecondaryKey = 0 # hash comment\n"
        "HoldThresholdSeconds = 0.25\n"
        "VerboseLogging = no\n"
        "[OtherSection]\n"
        "Enabled = 0\n";
    const utm::Config parsed = utm::ParseIniText(ini);
    CHECK(parsed.enabled == true);
    CHECK(parsed.keepSeparateTrackKey == false);
    CHECK(parsed.includeSecondaryKey == false);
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
    CHECK(std::memcmp(img.data() + ac7::rva::APlayerPlane_OnTrackPressed,
        ac7::kFullFn_OnTrackTargetPressed, sizeof(ac7::kFullFn_OnTrackTargetPressed)) == 0);

    std::printf("[PASS] ReferenceImageCheck: GUID, 2 hook signatures (15B + 32B) & helper prologue verified.\n");
    ++g_Passed;
}

} // namespace

int main(int argc, char** argv) {
    TestDefaultsAndIniParsing();
    TestMirrorPlanAllCases();
    if (argc >= 2 && argv[1] && argv[1][0] != '\0') {
        TestReferenceImage(argv[1]);
    } else {
        std::printf("[INFO] Skipping PE reference-image verification (no image path passed).\n");
    }

    std::printf("Summary: %d test group(s) completed, %d assertion failure(s).\n", g_Passed, g_Failed);
    return g_Failed == 0 ? 0 : 1;
}
