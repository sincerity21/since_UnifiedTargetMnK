#pragma once

// UnifiedTargetMnK — Pure header-only config parser and key-mirror planning logic.
// Zero Unreal / Win32 runtime dependency so offline unit tests exercise the exact code.

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>

namespace utm {

static constexpr float kMinHoldThreshold = 0.05f;
static constexpr float kMaxHoldThreshold = 2.00f;

struct Config {
    bool  enabled                 = true;
    bool  keepSeparateTrackKey    = true;
    bool  includeSecondaryKey     = true;
    bool  fixMouseDoubleClickDrop = true; // Fix AC7 omitting CKM mouse-down callback on WM_*BUTTONDBLCLK
    float holdThresholdSeconds    = 0.0f; // 0.0f = keep AC7 stock thresholds (0.25s focus / 0.50s switch)
    bool  verboseLogging          = true;
    bool  hasOutdatedIni          = false;
    std::string outdatedDetail;
};

// Maps Win32 WM_*BUTTONDBLCLK messages to UE4 EMouseButtons::Type, matching
// FWindowsApplication::ProcessDeferredMessage (0x00A86C60..0x00A86CB8).
// Returns -1 for any message other than WM_{L,R,M,X}BUTTONDBLCLK.
inline int MapDoubleClickToMouseButton(std::uint32_t msg, std::uint64_t wParam) {
    switch (msg) {
        case 0x0203u: return 0; // WM_LBUTTONDBLCLK -> EMouseButtons::Left
        case 0x0209u: return 1; // WM_MBUTTONDBLCLK -> EMouseButtons::Middle
        case 0x0206u: return 2; // WM_RBUTTONDBLCLK -> EMouseButtons::Right
        case 0x020Du:           // WM_XBUTTONDBLCLK -> Thumb01 (XBUTTON1=1) / Thumb02 (XBUTTON2=2)
            return (((wParam >> 16) & 1u) != 0u) ? 3 : 4;
        default:
            return -1;
    }
}

// Drives UCameraFocusTargetComponent::focusHoldTimer (+0x10C) around its hardcoded 0.25f gate
// (0x004202BC) without patching shared .rdata constants.
// AC7 Tick semantics (0x00420273..0x004202C4):
//   - If axis > 1e-8 (and camera input enabled & unpaused):  +0x10C = old + dt; transition if > 0.25f
//   - Otherwise:                                             +0x10C = 0.0f
//   - ResetFocusTarget (0x00420130) sets +0x10C = 0.0f between ticks.
struct FocusHoldTracker {
    const void* lastComp  = nullptr;
    float       trueTimer = 0.0f;
    bool        wasCustom = false;

    void Reset() {
        lastComp  = nullptr;
        trueTimer = 0.0f;
        wasCustom = false;
    }

    // Prepares sentinel value to write to *pHoldTimer before calling orig TickComponent.
    // Returns candidate timer to pass to EndTick() if active, and sets outSentinel.
    bool BeginTick(const void* comp, float curTimer, float dt, float desiredHold, float* outSentinel, float* outCandidate) {
        if (!comp || !(desiredHold > 0.0f) || !(dt >= 0.0f && dt < 100.0f)) {
            if (comp != lastComp) {
                lastComp = comp;
                trueTimer = 0.0f;
            }
            wasCustom = false;
            return false;
        }
        if (comp != lastComp) {
            lastComp  = comp;
            trueTimer = (curTimer > 0.0f) ? curTimer : 0.0f;
        } else if (!wasCustom) {
            trueTimer = (curTimer > 0.0f) ? curTimer : 0.0f;
        } else if (curTimer == 0.0f) {
            // ResetFocusTarget or inactive previous tick cleared +0x10C.
            trueTimer = 0.0f;
        }
        wasCustom = true;
        const float candidate = trueTimer + dt;
        // Choose sentinel such that (sentinel + dt) is strictly non-zero and crosses 0.25f
        // if and only if (candidate > desiredHold).
        *outSentinel  = (candidate > desiredHold) ? 1.25f : (-2.0f - dt);
        *outCandidate = candidate;
        return true;
    }

    // Reconciles *pHoldTimer after orig TickComponent returns; returns clean value to restore.
    float EndTick(float postTimer, float candidate) {
        if (postTimer == 0.0f) {
            trueTimer = 0.0f;
            return 0.0f;
        }
        trueTimer = candidate;
        return candidate;
    }
};

struct MirrorPlan {
    bool         callOriginalTrack = true;
    std::uint8_t mirrorKey1        = 0;
    std::uint8_t mirrorKey2        = 0;

    bool HasMirrorKeys() const {
        return mirrorKey1 != 0 || mirrorKey2 != 0;
    }
};

inline float ClampHoldThreshold(float seconds) {
    if (!(seconds > 0.0f) || seconds != seconds) {
        return 0.0f;
    }
    if (seconds < kMinHoldThreshold) {
        return kMinHoldThreshold;
    }
    if (seconds > kMaxHoldThreshold) {
        return kMaxHoldThreshold;
    }
    return seconds;
}

// Plans the exact BindKeys calls for slot 0x12 (INP_CameraTrackTarget).
// Deduplicates keys so identical codes are never submitted twice.
inline MirrorPlan ComputeMirrorPlan(
    const Config& cfg,
    std::uint8_t trackKey1,
    std::uint8_t trackKey2,
    std::uint8_t switchKey1,
    std::uint8_t switchKey2)
{
    MirrorPlan plan;
    if (!cfg.enabled) {
        plan.callOriginalTrack = true;
        return plan;
    }

    plan.callOriginalTrack = cfg.keepSeparateTrackKey;

    std::uint8_t k1 = switchKey1;
    std::uint8_t k2 = cfg.includeSecondaryKey ? switchKey2 : 0;

    if (k2 == k1) {
        k2 = 0;
    }
    if (plan.callOriginalTrack) {
        if (k1 != 0 && (k1 == trackKey1 || k1 == trackKey2)) {
            k1 = 0;
        }
        if (k2 != 0 && (k2 == trackKey1 || k2 == trackKey2)) {
            k2 = 0;
        }
    }
    if (k1 == 0 && k2 != 0) {
        k1 = k2;
        k2 = 0;
    }

    plan.mirrorKey1 = k1;
    plan.mirrorKey2 = k2;
    return plan;
}

namespace detail {

inline std::string Trim(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) {
        ++a;
    }
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) {
        --b;
    }
    return s.substr(a, b - a);
}

inline std::string ToLower(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(s[i]))));
    }
    return out;
}

inline std::string StripInlineComment(const std::string& s) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == ';' || s[i] == '#') {
            return s.substr(0, i);
        }
    }
    return s;
}

inline bool ParseBool(const std::string& v, bool fallback) {
    const std::string l = ToLower(Trim(v));
    if (l == "1" || l == "true" || l == "yes" || l == "on") {
        return true;
    }
    if (l == "0" || l == "false" || l == "no" || l == "off") {
        return false;
    }
    return fallback;
}

inline float ParseFloat(const std::string& v, float fallback) {
    const std::string t = Trim(v);
    if (t.empty()) {
        return fallback;
    }
    char* endPtr = nullptr;
    const float parsed = std::strtof(t.c_str(), &endPtr);
    if (endPtr == t.c_str() || *endPtr != '\0' || !std::isfinite(parsed)) {
        return fallback;
    }
    return parsed;
}

} // namespace detail

inline Config ParseIniText(const std::string& text) {
    Config cfg;
    std::istringstream iss(text);
    std::string line;
    std::string section = "general";

    bool firstLine = true;
    while (std::getline(iss, line)) {
        if (firstLine) {
            firstLine = false;
            // Strip UTF-8 BOM if present.
            if (line.size() >= 3
                && static_cast<unsigned char>(line[0]) == 0xEF
                && static_cast<unsigned char>(line[1]) == 0xBB
                && static_cast<unsigned char>(line[2]) == 0xBF)
            {
                line.erase(0, 3);
            }
        }
        std::string clean = detail::Trim(detail::StripInlineComment(line));
        if (clean.empty()) {
            continue;
        }
        if (clean.front() == '[' && clean.back() == ']') {
            section = detail::ToLower(detail::Trim(clean.substr(1, clean.size() - 2)));
            continue;
        }
        if (!section.empty() && section != "general") {
            continue;
        }
        const std::size_t eq = clean.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = detail::ToLower(detail::Trim(clean.substr(0, eq)));
        const std::string val = detail::Trim(clean.substr(eq + 1));

        if (key == "enabled") {
            cfg.enabled = detail::ParseBool(val, cfg.enabled);
        } else if (key == "keepseparatetrackkey") {
            cfg.keepSeparateTrackKey = detail::ParseBool(val, cfg.keepSeparateTrackKey);
        } else if (key == "includesecondarykey") {
            cfg.includeSecondaryKey = detail::ParseBool(val, cfg.includeSecondaryKey);
        } else if (key == "fixmousedoubleclickdrop") {
            cfg.fixMouseDoubleClickDrop = detail::ParseBool(val, cfg.fixMouseDoubleClickDrop);
        } else if (key == "holdthresholdseconds") {
            cfg.holdThresholdSeconds = ClampHoldThreshold(detail::ParseFloat(val, cfg.holdThresholdSeconds));
        } else if (key == "verboselog") {
            cfg.verboseLogging = detail::ParseBool(val, cfg.verboseLogging);
        } else if (key == "verboselogging") {
            cfg.hasOutdatedIni = true;
            if (!cfg.outdatedDetail.empty()) {
                cfg.outdatedDetail += ", ";
            }
            cfg.outdatedDetail += "VerboseLogging (renamed to VerboseLog)";
        }
    }
    return cfg;
}

} // namespace utm
