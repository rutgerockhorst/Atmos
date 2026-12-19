# Atmos

Stereo algorithmic reverb (8-line feedback delay network) built inside the Noizefield APC repository.

Controls: Mix, Decay (Space 0.3–8 s, Ambient 2–60 s), Size, Pre-delay (0–250 ms), Tone (loop damping 1–16 kHz), Diffusion, Mod, Character (Space / Ambient), Freeze.

## Getting a build
Push to `main`/`master` (or run **Actions → Atmos build → Run workflow**). The run builds Windows and macOS, runs the tests first, and uploads:
- **Atmos-Windows-x64**: `Atmos.vst3` folder and `Atmos.exe` (standalone)
- **Atmos-macOS-universal**: `Atmos-vst3.zip`, `Atmos-au.zip`, `Atmos-standalone.zip`

## Installing for testing
- **Windows**: copy the whole `Atmos.vst3` folder to `C:\Program Files\Common Files\VST3\`.
- **macOS**: unzip, copy `Atmos.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and `Atmos.component` to `~/Library/Audio/Plug-Ins/Components/`, then in Terminal:
  `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Atmos.vst3 ~/Library/Audio/Plug-Ins/Components/Atmos.component`
  The build is unsigned (ad hoc), so Logic may reject the AU until it is signed.

## Building locally (optional)
```
cmake -S ci/AtmosBuild -B build-atmos -DCMAKE_BUILD_TYPE=Release
cmake --build build-atmos --config Release --target Atmos_VST3 AtmosTests AtmosStateTest
ctest --test-dir build-atmos -C Release --output-on-failure
```
CMake uses `_tools/JUCE` if that submodule is initialised, otherwise downloads JUCE 8.0.15.

DSP tests alone, without JUCE: `g++ -std=c++17 -O2 plugins/Atmos/tests/AtmosTests.cpp -o t && ./t`

See `HANDOFF.md` for design notes, what is verified, and open questions.
