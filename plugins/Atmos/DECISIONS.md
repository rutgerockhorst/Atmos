# Atmos decisions

Build status: v04 compiles and passes all tests on Linux (GCC 13, JUCE 8.0.15); VST3 and Standalone link on Linux. MSVC, macOS and AU not yet compiled (first CI run). Not yet heard as a plugin.

| Date | Decision | Who | Status |
|---|---|---|---|
| 2026-12-20 | Product: one reverb architecture, two characters (Space natural, Ambient creative); no extra engines, about 8 knobs | user (research doc) | confirmed |
| 2026-12-20 | Character stays two options for good; Shimmer is its own parameter (a third option would shift host automation) | me, user agreed | confirmed |
| 2026-12-20 | Shimmer: octave up in the loop on 2 of 8 lines (A2 preferred over all 8, A4), replaces feedback; knob max = 0.7 internal | user by ear | confirmed |
| 2026-12-20 | Shimmer active in Space too ("a bit of shimmer in Space is ok") | user | confirmed |
| 2026-12-20 | Shimmer fades out while frozen (a frozen pad would otherwise climb to the top) | me | open (check by ear) |
| 2026-12-20 | Switching Character cuts the tail cleanly (no crossfade between two engines) | user | confirmed |
| 2026-12-20 | Mix is stored in presets | user | confirmed |
| 2026-12-20 | Tone is one macro for treble and bass decay (no separate Low knob) | inferred from doc, user ambivalent | confirmed |
| 2026-12-20 | Panel: the research document's concept layout; preset bar and power pill in the header where the mock had its "Concept UI" pill | user asked for the doc's graphics; placement me | open (check screenshot) |
| 2026-12-20 | Power pill = host bypass parameter `bypass`; tails ring out; bypass releases Freeze | me (playbook: power = bypass) | open |
| 2026-12-20 | Bloom built into Ambient, no knob | doc | confirmed |
| 2026-12-20 | In-loop allpass for Ambient density tried and removed: it held bass too long and weakened shimmer, for little density gain | me (measured) | confirmed |
| 2026-12-20 | Pre-delay range stays 0–250 ms in both characters (doc suggested 0–150 in Space) | me | open |
| 2026-12-20 | Start-up preset "Hall"; factory preset values are estimates | me | open (by ear) |
| 2026-12-20 | Bit-identical output between versions not required | default (v03 question 1) | open |
| 2026-12-20 | Company "Atmos Audio", codes Atmo/Atm1 kept from v02 | default (v03 question 3) | open |
