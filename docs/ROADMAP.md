# Tune Lab — roadmap

## Later: Melodyne-style piano-roll editor

Recorded vocals should get a dedicated editing view, separate from the live
path. The live 95 ms engine stays exactly as it is; this is the "best possible
on a recorded take" mode, where latency does not matter.

Planned shape:

- Detect notes (F0 plus a note segmenter) and show them as regions on a
  pitch/time grid, with the sung pitch curve drawn inside each note.
- Drag a note to retune it, drag its edges to change length, and edit the
  curve directly for vibrato, scoops and drift — not just a note-level target.
- Undo/redo, zoom and scroll, and A/B against the dry take.
- Uses the offline/high-quality shifter and the full analysis window rather
  than the live constraints.

What it needs first:

- A note segmenter that holds up on real, noisy takes (the frame-level
  detector is good; the note layer is the missing piece).
- A canvas/widget layer for the piano roll; the current panel is immediate
  mode cairo, so this can reuse it, but it is a substantial new view.
- Editing state that is independent of the live tuning state, so a live
  instance and an editor instance can coexist on the same take.

Why it matters: this is the Melodyne/Vocalign workflow, and it is where the
remaining quality gap on recorded vocals actually lives.
