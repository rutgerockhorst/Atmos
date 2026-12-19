# HANDOFF: Atmos v03 (for the next AI working on this)

Read `PLUGIN_PLAYBOOK.md` first, then this file. Track B (original design): a stereo algorithmic reverb inside the Noizefield APC repo.

## What was wrong in v02, and how v03 fixes it
| # | Problem in v02 | Effect | Fix in v03 |
|---|---|---|---|
| 1 | `juce_add_plugin` had no `VERSION`, and `ci/AtmosBuild` had no `project(... VERSION)` | **CMake configure stops** ("Target Atmos must have its VERSION argument set"), so nothing ever compiled, on any OS | `VERSION 0.3.0` on both |
| 2 | CI needed `submodules: recursive` (JUCE, visage, pluginval, clap-juce-extensions plus their nested submodules) and failed hard if `_tools/JUCE` was empty | slow or failing checkout; depends on the submodule gitlinks being in the user's repo | CMake uses `_tools/JUCE` if initialised, otherwise fetches JUCE **8.0.15** by tag. CI checks out with `submodules: false` |
| 3 | Hadamard mix normalised by 1/8 instead of 1/√8 | loop lost about 9 dB per pass: tail was 0.24 to 0.47 s **whatever Decay was set to** | orthonormal 1/√8; per-line gain set exactly from RT60 |
| 4 | Feedback from an ad-hoc formula, clamped at 0.985 | Decay knob almost inert; the 60 s Ambient setting was impossible | `g_i = 10^(-3·L_i / T60)` per line, at control rate |
| 5 | Size applied only in `prepare()`, using default params (before the host's values were read) | Size knob did nothing | Size scales delay lengths live, smoothed, read with cubic interpolation |
| 6 | Modulated delay read truncated to whole samples; 3–10 ms delay lines | zipper noise, metallic ringing | cubic Hermite fractional reads; 31–72 ms lines × size; 4-stage input allpass diffusion |
| 7 | `std::pow` + 16 × `std::sin` per sample; no smoothing of any parameter | CPU waste; clicks on automation | no transcendentals per sample (LFO by rotation recurrence); all controls smoothed at a fixed 32-sample interval |
| 8 | Character switch jumped instantly | click | fade out 20 ms, clear, switch, fade in |
| 9 | Mac: `AU_MAIN_TYPE` passed empty on Windows; no macOS job | fragile; no Mac build | AU args only on Apple; macOS universal job (VST3, AU, Standalone), ad-hoc signed, zipped with `ditto` |
| 10 | Whole 1,200-file APC repo zipped as the "delivery" | user could not see what changed | delivery holds only the Atmos files (15) |

The pinned action SHAs in v02 were real (checked with `git ls-remote`: checkout v7.0.1, upload-artifact v7.0.2). They were not the problem.

## Layout (all Atmos files)
```
.github/workflows/atmos-windows-vst3.yml   Windows + macOS build, tests, artifacts
ci/AtmosBuild/CMakeLists.txt               isolated build entry (Atmos only), JUCE source selection
plugins/Atmos/Source/AtmosParams.h         parameter table (JUCE-free), single source of IDs/ranges
plugins/Atmos/Source/dsp/AtmosReverb.h     engine (header-only, JUCE-free)
plugins/Atmos/Source/PluginProcessor.*     JUCE processor
plugins/Atmos/Source/PluginEditor.*        native JUCE editor, 640×320
plugins/Atmos/tests/AtmosTests.cpp         DSP tests (plain g++)
plugins/Atmos/tests/AtmosStateTest.cpp     JUCE tests: state, layouts, block sizes, headless editor render
```

## Verified (Linux, GCC 13, JUCE 8.0.15)
- DSP tests 41/41: orthonormal matrix; silence gives exact zeros; mix 0 is bit-identical to the input; RT60 (Schroeder T20, 1 kHz octave) within 7 % of the Decay setting for Space/Ambient at 48 and 96 kHz; bit-identical output for block sizes 1/7/64/4096; pre-delay onset; freeze holds (within 1.5 dB over 8 s) and releases; hot +12 dBFS input at max decay is bounded at 44.1–192 kHz; random automation of every parameter; no step on size jumps or character switch; L-only input spreads to both sides (correlation 0.04).
- The suite fails on a planted bug: putting the v02 1/8 normalisation back fails 11 tests.
- The same 41 pass with Clang and with an FMA-contracting build (`-march=x86-64-v3 -ffp-contract=fast`, like Apple silicon).
- State tests 8/8: round trip; partial old state (missing parameter goes to its default, unknown ID ignored); processBlock finite at 44.1/48/96/192 kHz with blocks 1/7/64; layouts stereo→stereo and mono→stereo; the editor renders headless.
- VST3 and Standalone link on Linux. Workflow YAML parses.
- CPU about 100 ns per stereo frame, about 0.5 % of one core at 48 kHz (under the playbook's 1 % budget).

## Not verified
MSVC and macOS compile (the first CI run is the first real check), AU validation, DAW loading, listening.

## Estimates (chosen numbers, not measured; replace by ear)
Delay lengths 31.3–71.9 ms; size scale Space 0.5–1.3, Ambient 0.9–1.7; decay ranges Space 0.3–8 s, Ambient 2–60 s (exponential); tone 1–16 kHz; diffuser lengths and gain 0.30–0.72; early reflection taps and level; modulation depth 0.45 ms (Space) / 2.5 ms (Ambient); wet loudness compensation `(1-ḡ²)^0.25` (wet sits 2.6–5.4 dB below dry for noise across all decays); pre-delay knob skew 0.4.

## Rules for the next change
- Parameter IDs are fixed: `mix decay size predelay tone diffusion mod character freeze`. A new parameter goes in `AtmosParams.h` with `version` 2. Never reuse an ID.
- The engine stays JUCE-free; run `g++ -std=c++17 -O2 plugins/Atmos/tests/AtmosTests.cpp -o t && ./t` after every DSP change.
- Do not touch the APC framework files outside the paths listed above.
- Build only when the user says "build" (playbook §0).

## Open questions for the user (ask with defaults)
1. Bit-identical output between versions: required? (default: no)
2. Minimum macOS: 11.0 (default, set in `ci/AtmosBuild`).
3. Company name "Atmos Audio" and codes `Atmo`/`Atm1` came from v02: keep? (They identify the plugin to hosts; change only before anyone saves projects with it.)
4. Shimmer: v02 planned it. Add as a third Character or a separate control?
5. Preset bar and factory presets (playbook §3): next stage?

## Next stage
Listening round on the CI artifacts → corrections to the estimates above → presets → panel styling (playbook §6).
