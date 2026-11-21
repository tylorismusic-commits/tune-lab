// Tune Lab — factory presets
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <initializer_list>
#include <vector>

#include "params.hpp"

namespace tune {

struct Preset {
  const char* name = "";
  const char* category = "";
  const char* blurb = "";
  std::array<float, P_COUNT> values{};
};

struct PresetValue {
  int param = -1;
  float value = 0.0f;
};

inline Preset makePreset(const char* name, const char* category,
                         const char* blurb,
                         std::initializer_list<PresetValue> overrides) {
  Preset p;
  p.name = name;
  p.category = category;
  p.blurb = blurb;
  for (uint32_t i = 0; i < P_COUNT; ++i) {
    p.values[i] = static_cast<float>(kParamSpecs[i].def);
  }
  for (const PresetValue& v : overrides) {
    if (v.param >= 0 && v.param < static_cast<int>(P_COUNT)) {
      p.values[v.param] = v.value;
    }
  }
  return p;
}

#define V(p, x) PresetValue { static_cast<int>(p), static_cast<float>(x) }

inline const std::vector<Preset>& factoryPresets() {
  static const std::vector<Preset> presets = {
      makePreset("Natural", "Real-Time", "Gentle scale correction with a relaxed retune.", {V(P_AMOUNT, 65), V(P_RETUNE, 32), V(P_TOLERANCE, 8)}),
      makePreset("Pop Tight", "Real-Time", "Modern pop tuning with a fast but musical retune.", {V(P_KEY, 0), V(P_SCALE, 1), V(P_AMOUNT, 100), V(P_RETUNE, 12), V(P_TOLERANCE, 0)}),
      makePreset("Modern Pop", "Real-Time", "Bright pop correction with a little tolerance for vibrato.", {V(P_KEY, 9), V(P_SCALE, 1), V(P_AMOUNT, 92), V(P_RETUNE, 20), V(P_TOLERANCE, 4)}),
      makePreset("Hard Tune", "Real-Time", "Instant correction for the obvious effect.", {V(P_SCALE, 0), V(P_AMOUNT, 100), V(P_RETUNE, 0), V(P_TOLERANCE, 0)}),
      makePreset("Metal Lead", "Real-Time", "Fast chromatic correction for aggressive cleans.", {V(P_SCALE, 0), V(P_AMOUNT, 100), V(P_RETUNE, 5), V(P_MIX, 100)}),
      makePreset("Rap Talk", "Real-Time", "Light correction that keeps speech movement.", {V(P_AMOUNT, 35), V(P_RETUNE, 45), V(P_TOLERANCE, 12)}),
      makePreset("Ballad", "Real-Time", "Slow, transparent correction for long notes.", {V(P_KEY, 2), V(P_SCALE, 2), V(P_AMOUNT, 75), V(P_RETUNE, 50), V(P_TOLERANCE, 10)}),
      makePreset("Chromatic", "Real-Time", "Snap to the nearest semitone with no key.", {V(P_SCALE, 0), V(P_AMOUNT, 100), V(P_RETUNE, 0)}),
      makePreset("Manual A4", "Manual", "Manual target mode centred on A4.", {V(P_MANUAL, 1), V(P_NOTE, 69), V(P_AMOUNT, 100), V(P_RETUNE, 10)}),
      makePreset("Manual Root", "Manual", "Manual mode with a slow glide for held notes.", {V(P_MANUAL, 1), V(P_NOTE, 48), V(P_AMOUNT, 85), V(P_RETUNE, 35)}),
  };
  return presets;
}

inline int presetCount() { return static_cast<int>(factoryPresets().size()); }

#undef V

} // namespace tune
