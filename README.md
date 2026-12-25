# Tune Lab

**Version 0.1.2-alpha.1** · GPL-3.0-or-later · internal prototype.

A small monophonic vocal tuner built in the Suite visual language. It is a
test bed for the tuning engine planned for Vocal Suite.

## Modes

- **LIVE** — automatic scale correction. Key, scale, amount, retune speed and
  tolerance are user controls.
- **MANUAL** — hold a target note with MIDI or click the on-screen keyboard.
  The detector still tracks the input; the shifter targets the chosen note.

## DSP

- YIN-style pitch detection at ~12 kHz with a 60–1000 Hz range, a relative
  noise gate, octave-jump confirmation and a harmonic-product check that
  rejects octave/subharmonic locks.
- Pitch-synchronous granular shifter with a WSOLA-style overlap search. Each
  grain is resampled at a fractional rate, then its source position is chosen
  by correlating the upcoming overlap with the previous grain. That keeps
  polarity and phase continuous on real voices.
- At Amount = 0 the granular path is bypassed and the output stays on the
  latency-compensated dry path.
- Fixed 45 ms latency so live monitoring and manual note changes stay stable.
- Stereo-safe: linked detection, independent left/right grain reads.
- The detector is monophonic by design. Chords and polyphonic loops are
  ambiguous and can produce octave jumps; feed it a single voice or a
  monophonic instrument line.

Formants are not explicitly preserved. Small real-time corrections keep them
close to the source; large manual transpositions behave like a pitch-shift
effect, which is the intended trade-off for a self-contained GPL engine.

## Controls

- LIVE / MANUAL
- CORRECT on/off
- Key and scale
- Amount
- Retune speed
- Tolerance in cents
- Transpose
- Mix
- Output trim
- Target note keyboard and MIDI note input

## Measured so far

Offline checks on synthetic tones and a 20 s 48 kHz vocal take:

- Live correction of a 35-cent-flat note lands within about 6 cents of the
  scale target.
- Manual targets from −12 to +5 semitones land within about 5 cents.
- Steady-note output is stable across the full shift range; pitch movement
  and vibrato are retained.
- A synthetic looped instrument phrase (strong harmonics, repeated notes)
  tracks with no octave jumps and a 95th-percentile error under 0.1 semitone.
- The wet/dry level stays within a few dB on sustained material.
- Bypass stays latency-compensated, and the pitch history is drawn in
  chronological order.
- Incompatible project states from the old scaffold are reset to Tune Lab
  defaults instead of loading misaligned parameters.
- In/out meters track the current block instead of holding the loudest peak
  forever.

Listening files are in `demos/`. Each file plays dry first, then wet, with a
short gap. The `.wav` files are 48 kHz stereo.

## REAPER TCP mini display

In REAPER, right-click Tune Lab in the FX list (or its title bar) and choose
**Show embedded UI in TCP** for a short, wide live strip in the track panel.
The strip requests an 8:1 slot (minimum 220 × 56 px, up to 1800 × 220 px) and
shows, left to right: power, Key and Scale pills, CORRECT, the large detected
note with its tuning readout, live pitch and correction-shift meters, and the
four core macros (Amount, Retune, Tolerance, Mix).  Key/Scale/CORRECT pills
cycle or toggle on click; drag the macro knobs or use the wheel to adjust them.
The labels and readouts come from Tune Lab's own `value_text` formatters and
the same Jost ExtraBold face, palette and pill/knob styling as the main panel.
Double-click anywhere on the strip to open the full editor in a floating
window (on X11 it is a root-window editor; on macOS REAPER opens it).

If REAPER places the plug-in in the mixer instead (**Show embedded UI in
MCP**), or the slot is taller than it is wide, a compact vertical fallback
with the same controls is used rather than a broken strip.  Very narrow TCP
widths use a compact two-row horizontal arrangement before falling back to
vertical.

## Status

Internal prototype; no public release. Factory presets are intended for quick
starting points, not final voicings. The next step is a listening pass, then a
manual pitch-curve edit mode if the real-time engine justifies a Vocal Suite
page.
