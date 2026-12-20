// Atmos factory presets. JUCE-free data; looked up by name, never by index.
// Values are in parameter units (pre-delay in ms, character 0 = Space, 1 = Ambient).
// Every preset sets every parameter marked inPreset in AtmosParams.h (checked by the tests).
// The values are estimates chosen for this version; replace them by ear.
#pragma once

#include "AtmosParams.h"
#include <array>
#include <cstring>

namespace atmos::presets {

struct Value { const char* id; float value; };
struct Preset { const char* name; std::array<Value, 9> values; };

inline constexpr const char* startupPreset = "Hall";

#define ATMOS_PRESET(name, mix, decay, size, pre, tone, diff, mod, shim, ch) \
    Preset{name, {{{"mix", mix}, {"decay", decay}, {"size", size}, {"predelay", pre}, {"tone", tone}, \
                   {"diffusion", diff}, {"mod", mod}, {"shimmer", shim}, {"character", ch}}}}

inline constexpr std::array<Preset, 11> factory {{
    //            name               mix   decay size  pre   tone  diff  mod   shim  char
    ATMOS_PRESET("Studio Room",      0.25f, 0.25f, 0.25f,  8.0f, 0.55f, 0.55f, 0.10f, 0.00f, 0.0f),
    ATMOS_PRESET("Hall",             0.30f, 0.55f, 0.60f, 20.0f, 0.60f, 0.70f, 0.20f, 0.00f, 0.0f),
    ATMOS_PRESET("Concert Hall",     0.32f, 0.68f, 0.85f, 28.0f, 0.50f, 0.80f, 0.20f, 0.00f, 0.0f),
    ATMOS_PRESET("Cathedral",        0.35f, 0.85f, 1.00f, 40.0f, 0.45f, 0.85f, 0.25f, 0.00f, 0.0f),
    ATMOS_PRESET("Vocal Space",      0.22f, 0.50f, 0.45f, 45.0f, 0.85f, 0.75f, 0.25f, 0.00f, 0.0f),
    ATMOS_PRESET("Space Shimmer",    0.30f, 0.70f, 0.70f, 25.0f, 0.70f, 0.80f, 0.25f, 0.35f, 0.0f),
    ATMOS_PRESET("Ambient Wash",     0.45f, 0.45f, 0.60f, 30.0f, 0.55f, 0.80f, 0.45f, 0.00f, 1.0f),
    ATMOS_PRESET("Bloom Pad",        0.50f, 0.60f, 0.80f, 60.0f, 0.50f, 0.90f, 0.50f, 0.00f, 1.0f),
    ATMOS_PRESET("Shimmer Pad",      0.50f, 0.60f, 0.75f, 40.0f, 0.70f, 0.85f, 0.40f, 0.50f, 1.0f),
    ATMOS_PRESET("Deep Space",       0.55f, 0.85f, 1.00f, 80.0f, 0.35f, 1.00f, 0.60f, 0.15f, 1.0f),
    ATMOS_PRESET("Crystal Cloud",    0.50f, 0.75f, 0.90f, 20.0f, 0.90f, 0.90f, 0.35f, 0.80f, 1.0f),
}};

#undef ATMOS_PRESET

inline const Preset* find(const char* name) {
    for (const auto& p : factory)
        if (std::strcmp(p.name, name) == 0) return &p;
    return nullptr;
}

} // namespace atmos::presets
