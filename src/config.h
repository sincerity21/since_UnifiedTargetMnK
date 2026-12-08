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
    bool  enabled              = true;
    bool  keepSeparateTrackKey = true;
    bool  includeSecondaryKey  = true;
    float holdThresholdSeconds = 0.0f; // 0.0f = keep AC7 stock SelectTargetTimeLimit
    bool  verboseLogging       = true;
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
        } else if (key == "holdthresholdseconds") {
            cfg.holdThresholdSeconds = ClampHoldThreshold(detail::ParseFloat(val, cfg.holdThresholdSeconds));
        } else if (key == "verboselogging") {
            cfg.verboseLogging = detail::ParseBool(val, cfg.verboseLogging);
        }
    }
    return cfg;
}

} // namespace utm
