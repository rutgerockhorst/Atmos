# Atmos changes

## v03 (0.3.0)
**Changed**
- Build fixed: `VERSION` was missing, so CMake stopped at configure on every platform.
- CI: Windows and macOS (universal, VST3 + AU + Standalone); JUCE 8.0.15 fetched by CMake, so no submodules are needed; tests run before the plugin builds.
- Reverb engine rewritten with the same parameter IDs: Decay now sets the real decay time (it was stuck at about 0.3 s); Size works live; smooth modulation; input diffusion; all controls smoothed; click-free Character switch; Freeze holds.
- Parameter table in one JUCE-free header; Pre-delay knob skewed so short times are usable; value text in s / ms / kHz.
- Mono-in/stereo-out layout supported.
- Tests: 41 DSP + 8 plugin-level.

**Verified**: tests pass on Linux (GCC, Clang, FMA build); VST3 and Standalone link on Linux; editor renders headless.
**Not verified**: MSVC/macOS compile (first CI run), AU validation, DAW loading, listening.

## v02
Prototype from the previous AI; did not configure (see HANDOFF.md).
