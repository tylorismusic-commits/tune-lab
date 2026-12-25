# Third-party notices

Tune Lab is GPL-3.0-or-later.

## Included in this repository

| Component | Licence | Use |
|---|---|---|
| **CLAP** headers (`third_party/clap`) | MIT | Plugin API |
| **Jost** ExtraBold (`assets/fonts/Jost-ExtraBold.ttf`) | SIL Open Font License 1.1 | Panel typography |
| **hearth-dsp** (`third_party/hearth-dsp`) | GPL-3.0-or-later | Filters, envelopes and utility DSP |

## Dynamically linked system libraries

| Component | Licence | Use |
|---|---|---|
| **Rubber Band Library** (`librubberband`) | GPL-2.0-or-later | Real-time pitch shifting. Linked as a system shared library and not bundled with Tune Lab. |
| **FFTW** (`libfftw3`) and **libsamplerate** | GPL-2.0-or-later / BSD-2-Clause | Dependencies of the system Rubber Band library. |

## Not included

Tune Lab does not use neural pitch models or separately licensed model
weights. The pitch detector and shifter are self-contained C++.
