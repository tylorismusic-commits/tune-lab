# Changelog

## 0.1.2-alpha.1 — 2026-12-25

- Added a dedicated REAPER TCP mini display (`cockos.reaper_embedui`): a short,
  wide live strip with power, Key/Scale, CORRECT, detected note, tuning and
  correction meters, and draggable Amount / Retune / Tolerance / Mix controls.
  It reuses Tune Lab's palette, Jost font and `value_text` formatting, opens
  the full editor on double-click anywhere, keeps a compact two-row layout at
  narrow TCP widths, and falls back to a vertical layout for MCP slots.
- MIDI note control is now opt-in (a **MIDI** toggle, off by default).  Any
  note arriving on the track used to switch the plug-in to Manual and retarget
  it; it now ignores notes unless the toggle is on.

## Unreleased

- In-tune notes inside Tolerance now stay completely on the dry path; the
  shifter no longer chases vibrato just to keep up with its own smoothing.
- Shifter gain is crossfaded in and out with an 8 ms ramp, and grains run on
  a fractional lattice, removing the water-drop warbling.  The granular path
  stays primed while dry, so corrected notes keep their attack.
- The octave/subharmonic check now also tests simple ratios (2/3, 3/2, 4/3,
  3/4, 5/4, 4/5), which catches the fifth/subharmonic locks that a pure
  integer check missed.
- Added a proper 4th-order anti-aliasing filter before the 4x decimation.
  The old one-pole filter left enough energy above 6 kHz to fold back into
  the pitch range and create spurious high notes on bright/compressed vocals.
- Added onset settling: a new note after silence is left dry until the
  analysis window is full, instead of reporting a low, unrelated pitch for
  the first 100 ms.
- A median-of-five, 4-8 frame change confirmation and a 53 ms gap hold keep
  held, noisy notes on one pitch and reject short harmonic excursions.
- Weak-periodicity frames (fry screams, heavy distortion, noise) are left
  dry instead of being run through the granular shifter, and the granular
  wet fades to dry when its overlap correlation is poor.
- Kept the 12-cent note-name hysteresis.  Auto correction is capped at six
  semitones and manual at one octave; anything larger is treated as a
  detection error and left dry.
- Low-confidence frames hold the current note instead of pulling the tuner.
- Defaults are now Retune 40 ms / Tolerance 10 ct for a more natural first
  impression; the Natural preset remains the gentlest starting point.
- In/out meters reset each block and now follow the signal.
- Old project states migrate Key/Scale and force Amount back to 100.

## 0.1.0-alpha.1 — internal prototype

- Monophonic tuner with YIN-style detection, octave-jump confirmation, a
  relative noise gate and an HPS harmonic check for subharmonic rejection.
- Pitch-synchronous granular shifter with WSOLA overlap alignment.
- Amount zero bypasses the granular path and returns the delayed dry signal.
- CLAP state is versioned; incompatible old states reset to defaults.
- In/out meters are per-block instead of latching the loudest peak.
- Fractional grain resampling, a phase-locked analysis grid and local peak
  refinement for stable pitch across the full shift range.
- Manual target-note mode with keyboard and MIDI note input.
- Live pitch display, target note, cents and confidence.
- LIVE / MANUAL, CORRECT, key, scale, amount, retune, tolerance, transpose,
  mix and output controls.
- Internal factory presets for natural, pop, hard-tune and manual use.
- Bypass keeps the reported latency instead of dropping the delay.
- Scope history is drawn in the correct time order.
- Regression tests for a looped instrument phrase and latency-compensated
  bypass.
- Offline quality harnesses for synthetic tones and raw vocal files.
