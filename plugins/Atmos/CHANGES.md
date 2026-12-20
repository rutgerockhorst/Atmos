# Atmos changes

## v04 (0.4.0)
**Changed**
- **Panel**: the concept panel from "Reverb algo research pt 2": black card, SPACE / AMBIENT selector, two rows of four knobs (Mix, Decay, Size, Pre-delay / Tone, Diffusion, Mod, Shimmer), Freeze row with snowflake. Preset bar and power pill in the header. Window 760 × 520 (was 640 × 320).
- **Shimmer** (new control): octave up inside the reverb loop on 2 of 8 lines; it replaces part of their feedback, so it cannot run away. 100 % on the knob = 0.7 internally ("borderline too much" as the maximum, by ear). Works in both characters; fades out while Freeze is on.
- **Tone is now one macro for treble and bass decay.** Decay now reads true at 1 kHz for every Tone setting (v03: up to 31 % short). Turning right gives brighter treble and slightly less bass; Ambient always trims the bass more, so long tails do not turn to drone.
- **Freeze keeps its top end**: modulation off and whole-sample reads while frozen. 0.0 dB change at 8 kHz over 60 s (v03: −10 dB).
- **Diffusion works over the whole knob** (v03: top quarter did nothing). Ranges per character from the document: Space 0–85 %, Ambient 50–100 %.
- **Size now scales the early reflections and diffusers too**, not just the tail. Early reflections: 12 per side, different left/right patterns, low-passed, fixed level per character (no longer tied to Diffusion).
- **Bloom** in Ambient: two long input allpasses give a softer, swelling attack (no knob).
- **Bypass with trails**: the host's bypass (and the power pill) stops input reaching the reverb; the tail rings out. Bypass also releases Freeze so the tail can end.
- **Presets**: 11 factory presets (6 Space, 5 Ambient), previous / next, save and load user preset files. Start-up preset "Hall" = parameter defaults. Mix is stored in presets; Freeze and Bypass are not.
- Fixed: a smoother could stall one float step short of its target, so Freeze never became exactly lossless (also in v03).

**Verified** (Linux, GCC 13 / Clang / FMA build, JUCE 8.0.15): see HANDOFF.md for the numbers.
**Not verified**: MSVC and macOS compile (first CI run), AU validation, DAW loading, listening to the full plugin.

## v03 (0.3.0)
Build fixed (missing VERSION); Windows + macOS CI; engine rewritten (real decay times, live Size, smoothing, click-free Character switch, Freeze); parameter table; 41 + 8 tests.

## v02
Prototype from the previous AI; did not configure.
