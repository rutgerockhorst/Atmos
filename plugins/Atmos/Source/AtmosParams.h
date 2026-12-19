// Atmos parameter table. JUCE-free; the single source for host parameters, engine and tests.
// IDs are stable: never rename or reuse one. A new parameter gets a higher `version`.
#pragma once

#include <array>

namespace atmos::params {

enum class Kind { Float, Choice, Bool };

struct Spec {
    const char* id;
    const char* name;
    Kind kind;
    float min, max, step, def;
    float skew;             // NormalisableRange skew (1 = linear)
    int version;            // juce::ParameterID version hint
};

inline constexpr std::array<Spec, 9> table {{
    {"mix",       "Mix",       Kind::Float,  0.0f,   1.0f, 0.001f, 0.30f, 1.0f, 1},
    {"decay",     "Decay",     Kind::Float,  0.0f,   1.0f, 0.001f, 0.35f, 1.0f, 1},
    {"size",      "Size",      Kind::Float,  0.0f,   1.0f, 0.001f, 0.55f, 1.0f, 1},
    {"predelay",  "Pre-delay", Kind::Float,  0.0f, 250.0f, 0.1f,  18.0f, 0.4f, 1},
    {"tone",      "Tone",      Kind::Float,  0.0f,   1.0f, 0.001f, 0.65f, 1.0f, 1},
    {"diffusion", "Diffusion", Kind::Float,  0.0f,   1.0f, 0.001f, 0.75f, 1.0f, 1},
    {"mod",       "Mod",       Kind::Float,  0.0f,   1.0f, 0.001f, 0.18f, 1.0f, 1},
    {"character", "Character", Kind::Choice, 0.0f,   1.0f, 1.0f,   0.0f,  1.0f, 1},   // 0 Space, 1 Ambient
    {"freeze",    "Freeze",    Kind::Bool,   0.0f,   1.0f, 1.0f,   0.0f,  1.0f, 1},
}};

inline constexpr const char* characterNames[] = {"Space", "Ambient"};
inline constexpr int stateVersion = 1;

} // namespace atmos::params
