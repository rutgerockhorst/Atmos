# HANDOFF: Atmos v04 (for the next AI working on this)

Read `PLUGIN_PLAYBOOK.md` first, then this file, `DECISIONS.md` and `TODO.md`. Track B (original design), inside the Noizefield APC repo. Product direction: `Reverb algo research pt 2` (user's PDF): one reverb, two characters (Space natural, Ambient creative), eight knobs, Freeze, no extra engines.

## Stage
Done: engine v04, parameters, presets, panel (the document's concept layout), tests. Next: **listening round on the CI artifacts**, then correct estimates (presets, shimmer, tone mapping) and confirm the panel.

## Files (all Atmos files; nothing outside these paths is touched)
```
.github/workflows/atmos-windows-vst3.yml   Windows + macOS build, tests, artifacts (unchanged from v03)
ci/AtmosBuild/CMakeLists.txt               isolated build entry, JUCE source selection
plugins/Atmos/Source/AtmosParams.h         parameter table (JUCE-free): IDs, ranges, defaults, preset membership
plugins/Atmos/Source/AtmosPresets.h        factory presets (JUCE-free), by name
plugins/Atmos/Source/dsp/AtmosReverb.h     engine (header-only, JUCE-free)
plugins/Atmos/Source/PresetManager.*       factory + user preset files, modified flag
plugins/Atmos/Source/PluginProcessor.*     JUCE processor; host bypass = "bypass"
plugins/Atmos/Source/PluginEditor.*        native JUCE editor, 760 x 520, all drawn in code
plugins/Atmos/tests/AtmosTests.cpp         DSP + preset-data tests (plain g++)
plugins/Atmos/tests/AtmosStateTest.cpp     JUCE tests: state, presets, bypass, block sizes, headless renders
plugins/Atmos/docs/TESTING.html            setup guide and listening checklist for testers
```

## Engine (v04)
Pre-delay → early reflections (12 per side, × Size, low-passed) → 4 allpass diffusers per side (× Size) → Ambient: 2 bloom allpasses → 8-line FDN (cubic modulated reads; per line a treble shelf at 4 kHz and a bass shelf at 250 Hz; shimmer on lines 1 and 5; orthonormal Hadamard).
- Decay per line from RT60. The shelves' gains come from Tone (`toneTrebleRatio`, `toneBassRatio`); the mid gain and bass shelf are solved (3 fixed-point steps, control rate) so the loop gain is exact at 1 kHz and 100 Hz. Both shelves ≤ 1 and gain < 1, so the loop is stable.
- Freeze: gains → exactly 1, modulation → 0, shimmer → 0, then whole-sample reads (`exactLoop`): lossless.
- Shimmer: two Hann heads crossing a 60 ms window at double speed (Hann from a table), input band-limited 180 Hz–9 kHz; `s2 += shim * (shifted - s2)`. Replacing, not adding, keeps loop gain ≤ g.
- Control values every 32 samples, skipped when nothing changed; smoothers snap when a step stops changing the value.

## Verified (Linux, GCC 13, JUCE 8.0.15)
- DSP tests **94/94**, same with Clang and an FMA-contracting build (`-march=x86-64-v3 -ffp-contract=fast`). Planted bugs caught: no bass solve (4 failures), v03 smoother snap (2), shimmer adding instead of replacing (2).
- Decay at 1 kHz within 10 % of the setting for Tone 0 / 0.6 / 1 in both characters at 48 and 96 kHz (measured within 3 %); bass ratio within 0.15 of `toneBassRatio` (measured within 0.06); Tone 0 treble at 8 kHz ≈ ×0.2 of the 1 kHz decay.
- Freeze over 60 s with modulation and shimmer on: within 0.1 dB at 1 kHz and 8 kHz.
- Diffusion: time to density 400 → 240 → 135 ms for Diffusion 0 / 0.5 / 1 (Space, Size 0.8).
- Shimmer: octaves above a 300 Hz band +10 dB at full shimmer (both characters, mean of 3 sizes); bounded at max decay, max shimmer, +12 dBFS noise at 44.1–192 kHz; never lengthens the tail; at 0 the output is unchanged.
- Bypass: tail keeps ringing; new input passes dry and unchanged (error < 1e-6); bypass releases Freeze.
- Preset data: every factory preset sets each preset parameter once; defaults = "Hall" = engine defaults.
- State tests (JUCE) **19/19** (round trip incl. shimmer, bypass, preset name; v03 state loads with shimmer 0 and bypass off; presets by name, user file round trip, older preset file, modified flag, wrap; host bypass parameter; processBlockBypassed keeps the tail; finite at 44.1–192 kHz with blocks 1/7/64; layouts; two headless renders).
- VST3 and Standalone build and link on Linux; ctest 2/2. Headless renders: `docs/panel_preview.png` (2x).
- CPU: 0.84 % (Space) / 0.86 % (Ambient) of one core at 48 kHz.

## Not verified
MSVC and macOS compile (first CI run is the first check), AU validation, DAW loading, listening to the full plugin (shimmer was heard in the offline prototype only).

## Estimates (chosen numbers; replace by ear)
Line lengths 31.3–71.9 ms; size scale Space 0.5–1.3, Ambient 0.9–1.7; decay Space 0.3–8 s, Ambient 2–60 s; Tone: treble ratio 0.05–1 (shelf at 4 kHz), bass ratio Space 1.0–0.75, Ambient 0.9–0.5 (shelf at 250 Hz); diffuser gain 0.8 × amount; bloom gain 0.3–0.7, bloom lengths 37–59 ms × size; early reflection taps, gains (0.9 / (1 + t/12 ms)), cross-feed 0.3, level Space 0.32 / Ambient 0.08, low-pass 6.5 kHz; shimmer window 60 ms, band 180 Hz–9 kHz, knob max 0.7; modulation depth 0.45 / 2.5 ms; wet compensation `1.6 (1-ḡ²)^0.25`; all factory preset values.

## Measurement note
Decay per band must be measured with steep octave filters (the tests cascade three band-passes). A single 2nd-order band-pass lets slower-decaying neighbouring energy leak in: on a single comb with a known answer it overstated bass decay by 1.7×. The v03 critique's 125 Hz figure used the leaky filter.

## Rules for the next change
- Parameter IDs fixed: `mix decay size predelay tone diffusion mod shimmer character freeze bypass`. New parameter → `AtmosParams.h` with `version` 3; never reuse an ID; decide `inPreset`.
- Character stays two options (automation positions).
- Engine stays JUCE-free; `g++ -std=c++17 -O2 plugins/Atmos/tests/AtmosTests.cpp -o t && ./t` after every DSP change.
- Build only when the user says "build" (playbook §0).
