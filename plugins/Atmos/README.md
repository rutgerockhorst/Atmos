# Atmos

Stereo algorithmic reverb with two characters, built inside the Noizefield APC repository.
**Space**: natural rooms and halls. **Ambient**: diffuse, slowly blooming, long tails.

Controls: Mix, Decay (Space 0.3–8 s, Ambient 2–60 s), Size, Pre-delay (0–250 ms), Tone (treble and bass decay), Diffusion, Mod, Shimmer (octave up in the tail), Character (Space / Ambient), Freeze, power (bypass with trails). Preset bar with 11 factory presets plus your own.

## Getting a build
Push to `main`/`master` (or run **Actions → Atmos build → Run workflow**). The run builds Windows and macOS, runs the tests first, and uploads:
- **Atmos-Windows-x64**: `Atmos.vst3` folder and `Atmos.exe` (standalone)
- **Atmos-macOS-universal**: `Atmos-vst3.zip`, `Atmos-au.zip`, `Atmos-standalone.zip`

## Installing for testing
See `docs/TESTING.html` (copy paths, the macOS quarantine step, troubleshooting, listening checklist).

## Building locally (optional)
```
cmake -S ci/AtmosBuild -B build-atmos -DCMAKE_BUILD_TYPE=Release
cmake --build build-atmos --config Release --target Atmos_VST3 AtmosTests AtmosStateTest
ctest --test-dir build-atmos -C Release --output-on-failure
```
CMake uses `_tools/JUCE` if that submodule is initialised, otherwise downloads JUCE 8.0.15.

DSP tests alone, without JUCE: `g++ -std=c++17 -O2 plugins/Atmos/tests/AtmosTests.cpp -o t && ./t`

User presets are stored in: Windows `%APPDATA%\Atmos Audio\Atmos\Presets`, macOS `~/Library/Audio/Presets/Atmos Audio/Atmos`.

See `HANDOFF.md` for design notes, what is verified, and open questions.
