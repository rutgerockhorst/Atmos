# Atmos TODO (open items only)

## Questions for the user
1. Panel: does the screenshot match the document's look closely enough? Placement of preset bar and power pill OK?
2. Shimmer fading out during Freeze: keep, or let a frozen pad keep shimmering (needs its own damping)?
3. Company name "Atmos Audio" and plugin codes: keep? Change only before projects are saved with it.

## After the first listening round
- Factory preset values (estimates).
- Shimmer shortens the tail by about 30 % at maximum (energy leaves through the shifter's crossfades and band limits). Heard in the prototype and accepted; revisit if long shimmer pads die too soon.
- Shimmer strength varies with pitch: a two-head shifter partly cancels at its crossfades on a 33 Hz grid of input frequencies. A third head or pitch-synchronous splicing would even it out if some notes shimmer noticeably less.
- Treble at Tone 100 % is not fully flat at 44.1 kHz (about x0.7 at 8 kHz in Ambient, x1.0 at 96 kHz): interpolation loss in the modulated reads.
- Ambient echo density: about 170-200 ms to fill in at large sizes (onset smeared further by Bloom). Listen for flutter on drums.

## Later
- Tester setup guide: add screenshots once the CI build has run.
- CPU: 0.84-0.86 % of a core at 48 kHz (Linux, GCC -O2); recheck on Apple silicon.
