// Tune Lab — controls
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace tune {

constexpr int kScopeSize = 160;

struct Controls {
  bool power = true;
  bool correct = true;
  bool manual = false;

  int key = 0;       // C
  int scale = 0;     // Chromatic
  float amount = 100.0f;
  float retuneMs = 20.0f;
  float toleranceCents = 0.0f;
  int transpose = 0;
  float mix = 100.0f;
  float outputDb = 0.0f;
  int note = 60;     // manual target MIDI note
};

struct Meters {
  float inPeakLDb = -120.0f;
  float inPeakRDb = -120.0f;
  float outPeakLDb = -120.0f;
  float outPeakRDb = -120.0f;
  float inPeakDb = -120.0f;
  float outPeakDb = -120.0f;
  float detectedHz = 0.0f;
  float detectedMidi = -1.0f;
  float targetMidi = -1.0f;
  float cents = 0.0f;
  float confidence = 0.0f;
  float correctionCents = 0.0f;
  bool active = false;
  bool unpitched = false;
  int note = -1;
};

} // namespace tune
