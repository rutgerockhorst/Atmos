// Atmos parameter table. JUCE-free; the single source for host parameters, engine, presets and tests.
// IDs are stable: never rename or reuse one. A new parameter gets a higher `version`.
// Character stays a two-option choice for good: adding an option would shift the meaning of
// existing host automation (a choice is automated as a 0..1 position).
#pragma once

#include <array>
#include <cstring>

namespace atmos::params {

enum class Kind { Float, Choice, Bool };

struct Spec {
    const char* id;
    const char* name;
    Kind kind;
    float min, max, step, def;
    float skew;             // NormalisableRange skew (1 = linear)
    int version;            // juce::ParameterID version hint
    bool inPreset;          // sound-shaping controls are stored in presets; Freeze and Bypass stay global
};

// Defaults equal the start-up preset "Hall" (checked by the tests).
inline constexpr std::array<Spec, 11> table {{
    {"mix",       "Mix",       Kind::Float,  0.0f,   1.0f, 0.001f, 0.30f, 1.0f, 1, true},
    {"decay",     "Decay",     Kind::Float,  0.0f,   1.0f, 0.001f, 0.55f, 1.0f, 1, true},
    {"size",      "Size",      Kind::Float,  0.0f,   1.0f, 0.001f, 0.60f, 1.0f, 1, true},
    {"predelay",  "Pre-delay", Kind::Float,  0.0f, 250.0f, 0.1f,  20.0f, 0.4f, 1, true},
    {"tone",      "Tone",      Kind::Float,  0.0f,   1.0f, 0.001f, 0.60f, 1.0f, 1, true},
    {"diffusion", "Diffusion", Kind::Float,  0.0f,   1.0f, 0.001f, 0.70f, 1.0f, 1, true},
    {"mod",       "Mod",       Kind::Float,  0.0f,   1.0f, 0.001f, 0.20f, 1.0f, 1, true},
    {"shimmer",   "Shimmer",   Kind::Float,  0.0f,   1.0f, 0.001f, 0.00f, 1.0f, 2, true},
    {"character", "Character", Kind::Choice, 0.0f,   1.0f, 1.0f,   0.0f,  1.0f, 1, true},   // 0 Space, 1 Ambient
    {"freeze",    "Freeze",    Kind::Bool,   0.0f,   1.0f, 1.0f,   0.0f,  1.0f, 1, false},
    {"bypass",    "Bypass",    Kind::Bool,   0.0f,   1.0f, 1.0f,   0.0f,  1.0f, 2, false},  // host bypass; the panel's power pill
}};

inline constexpr const char* characterNames[] = {"Space", "Ambient"};
inline constexpr int stateVersion = 2;

inline constexpr int indexOf(const char* id) {
    for (std::size_t i = 0; i < table.size(); ++i) {
        const char* a = table[i].id; const char* b = id;
        while (*a && *a == *b) { ++a; ++b; }
        if (*a == *b) return static_cast<int>(i);
    }
    return -1;
}

} // namespace atmos::params
