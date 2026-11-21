// Tune Lab — parameters
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

#include "dsp/controls.hpp"

namespace tune {

enum ParamId : uint32_t {
  P_POWER = 0,
  P_CORRECT,
  P_MANUAL,
  P_KEY,
  P_SCALE,
  P_AMOUNT,
  P_RETUNE,
  P_TOLERANCE,
  P_TRANSPOSE,
  P_MIX,
  P_OUTPUT,
  P_NOTE,
  // Appended so existing indices and saved states keep their meaning.
  P_MIDI_NOTE,
  P_COUNT
};

struct Labels {
  const char* const* names = nullptr;
  int count = 0;
};

template <size_t N>
constexpr Labels labels(const char* const (&arr)[N]) noexcept {
  return Labels{arr, static_cast<int>(N)};
}

struct ParamSpec {
  const char* symbol;
  const char* name;
  const char* module;
  double min;
  double max;
  double def;
  bool stepped;
  bool hidden;
  bool toggled;
  const char* unit;
  Labels labels;
};

inline constexpr const char* kKeyLabels[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                             "F#", "G",  "G#", "A",  "A#", "B"};
inline constexpr const char* kScaleLabels[] = {
    "Chromatic", "Major", "Minor", "Harmonic Minor", "Pentatonic Major",
    "Pentatonic Minor"};
inline constexpr const char* kNoteLabels[] = {
    "C-1", "C#-1", "D-1", "D#-1", "E-1", "F-1", "F#-1", "G-1", "G#-1", "A-1",
    "A#-1", "B-1", "C0",  "C#0",  "D0",  "D#0",  "E0",  "F0",  "F#0",  "G0",
    "G#0", "A0",  "A#0",  "B0",  "C1",  "C#1",  "D1",  "D#1",  "E1",  "F1",
    "F#1", "G1",  "G#1",  "A1",  "A#1",  "B1",  "C2",  "C#2",  "D2",  "D#2",
    "E2",  "F2",  "F#2",  "G2",  "G#2",  "A2",  "A#2",  "B2",  "C3",  "C#3",
    "D3",  "D#3",  "E3",  "F3",  "F#3",  "G3",  "G#3",  "A3",  "A#3",  "B3",
    "C4",  "C#4",  "D4",  "D#4",  "E4",  "F4",  "F#4",  "G4",  "G#4",  "A4",
    "A#4", "B4",  "C5",  "C#5",  "D5",  "D#5",  "E5",  "F5",  "F#5",  "G5",
    "G#5", "A5",  "A#5",  "B5",  "C6",  "C#6",  "D6",  "D#6",  "E6",  "F6",
    "F#6", "G6",  "G#6",  "A6",  "A#6",  "B6",  "C7",  "C#7",  "D7",  "D#7",
    "E7",  "F7",  "F#7",  "G7",  "G#7",  "A7",  "A#7",  "B7",  "C8",  "C#8",
    "D8",  "D#8",  "E8",  "F8",  "F#8",  "G8",  "G#8",  "A8",  "A#8",  "B8",
    "C9",  "C#9",  "D9",  "D#9",  "E9",  "F9",  "F#9",  "G9",  "G#9",  "A9",
    "A#9", "B9"};

inline constexpr ParamSpec kParamSpecs[P_COUNT] = {
    {"power", "Power", "Global", 0.0, 1.0, 1.0, true, false, true, nullptr, {}},
    {"correct", "Correct", "Global", 0.0, 1.0, 1.0, true, false, true, nullptr,
     {}},
    {"manual", "Manual Note", "Global", 0.0, 1.0, 0.0, true, false, true,
     nullptr, {}},
    {"key", "Key", "Tuning", 0.0, 11.0, 0.0, true, false, false, nullptr,
     labels(kKeyLabels)},
    {"scale", "Scale", "Tuning", 0.0, 5.0, 0.0, true, false, false, nullptr,
     labels(kScaleLabels)},
    {"amount", "Amount", "Tuning", 0.0, 100.0, 100.0, false, false, false, "%",
     {}},
    {"retune", "Retune", "Tuning", 0.0, 100.0, 40.0, false, false, false, "ms",
     {}},
    {"tolerance", "Tolerance", "Tuning", 0.0, 50.0, 0.0, false, false, false,
     "ct", {}},
    {"transpose", "Transpose", "Tuning", -12.0, 12.0, 0.0, true, false, false,
     "st", {}},
    {"mix", "Mix", "Output", 0.0, 100.0, 100.0, false, false, false, "%", {}},
    {"output", "Output", "Output", -18.0, 18.0, 0.0, false, false, false, "dB",
     {}},
    {"note", "Target Note", "Manual", 0.0, 127.0, 60.0, true, false, false,
     nullptr, labels(kNoteLabels)},
    {"midi_note", "MIDI Note", "Global", 0.0, 1.0, 0.0, true, false, true,
     nullptr, {}},
};

class Shared {
public:
  Shared() {
    for (uint32_t p = 0; p < P_COUNT; ++p) {
      values_[p].store(kParamSpecs[p].def, std::memory_order_relaxed);
      dirty_[p].store(false, std::memory_order_relaxed);
    }
    inPeakLDb.store(-120.0f);
    inPeakRDb.store(-120.0f);
    outPeakLDb.store(-120.0f);
    outPeakRDb.store(-120.0f);
    inPeakDb.store(-120.0f);
    outPeakDb.store(-120.0f);
    detectedHz.store(0.0f);
    detectedMidi.store(-1.0f);
    unpitched.store(0);
    targetMidi.store(-1.0f);
    cents.store(0.0f);
    confidence.store(0.0f);
    correctionCents.store(0.0f);
    note.store(-1);
    for (auto& v : scopePitch) v.store(-1.0f);
    scopeHead.store(0);
  }

  double get(uint32_t p) const noexcept {
    return values_[p].load(std::memory_order_relaxed);
  }
  void set(uint32_t p, double v) noexcept {
    if (!std::isfinite(v)) return;
    const ParamSpec& s = kParamSpecs[p];
    v = std::min(std::max(v, s.min), s.max);
    if (s.stepped) v = static_cast<double>(static_cast<int>(v + (v >= 0 ? 0.5 : -0.5)));
    values_[p].store(v, std::memory_order_relaxed);
    dirty_[p].store(true, std::memory_order_release);
  }
  void setFromHost(uint32_t p, double v) noexcept {
    if (!std::isfinite(v)) return;
    const ParamSpec& s = kParamSpecs[p];
    v = std::min(std::max(v, s.min), s.max);
    if (s.stepped) v = static_cast<double>(static_cast<int>(v + (v >= 0 ? 0.5 : -0.5)));
    values_[p].store(v, std::memory_order_relaxed);
  }
  bool takeDirty(uint32_t p) noexcept {
    return dirty_[p].exchange(false, std::memory_order_acquire);
  }
  bool isDirty(uint32_t p) const noexcept {
    return dirty_[p].load(std::memory_order_acquire);
  }
  bool anyDirty() const noexcept {
    for (uint32_t p = 0; p < P_COUNT; ++p) {
      if (dirty_[p].load(std::memory_order_acquire)) return true;
    }
    return false;
  }

  std::atomic<float> inPeakLDb, inPeakRDb, outPeakLDb, outPeakRDb;
  std::atomic<float> inPeakDb, outPeakDb;
  std::atomic<float> detectedHz, detectedMidi, targetMidi, cents, confidence;
  std::atomic<float> correctionCents;
  std::atomic<int> note;
  std::atomic<int> unpitched;
  std::atomic<float> scopePitch[kScopeSize];
  std::atomic<int> scopeHead;

private:
  std::atomic<double> values_[P_COUNT];
  std::atomic<bool> dirty_[P_COUNT];
};

inline Controls controlsFrom(const Shared& s) noexcept {
  Controls c;
  c.power = s.get(P_POWER) > 0.5;
  c.correct = s.get(P_CORRECT) > 0.5;
  c.manual = s.get(P_MANUAL) > 0.5;
  c.key = static_cast<int>(s.get(P_KEY) + 0.5);
  c.scale = static_cast<int>(s.get(P_SCALE) + 0.5);
  c.amount = static_cast<float>(s.get(P_AMOUNT));
  c.retuneMs = static_cast<float>(s.get(P_RETUNE));
  c.toleranceCents = static_cast<float>(s.get(P_TOLERANCE));
  c.transpose = static_cast<int>(s.get(P_TRANSPOSE) + 0.5);
  c.mix = static_cast<float>(s.get(P_MIX));
  c.outputDb = static_cast<float>(s.get(P_OUTPUT));
  c.note = static_cast<int>(s.get(P_NOTE) + 0.5);
  return c;
}

} // namespace tune
