// Tune Lab — offline pitch-quality harness
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Renders a few synthetic voices through the tuner and writes raw stereo
// float32 files for analysis. Not part of the plugin build.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "dsp/engine.hpp"

using namespace tune;

namespace {

constexpr int kRate = 48000;

float midiToHz(float midi) { return 440.0f * std::pow(2.0f, (midi - 69.0f) / 12.0f); }

float saw(float phase) {
  phase -= std::floor(phase);
  return 2.0f * phase - 1.0f;
}

struct Scenario {
  const char* name;
  float sourceHz;
  bool manual;
  int note;
  float amount;
  float retuneMs;
  bool vibrato;
};

} // namespace

int main(int argc, char** argv) {
  const std::string outDir = argc > 1 ? argv[1] : "/tmp/opencode";
  const Scenario scenarios[] = {
      {"live_instant", 224.5f, false, 60, 100.0f, 0.0f, false},
      {"live_retune12", 224.5f, false, 60, 100.0f, 12.0f, false},
      {"live_natural", 224.5f, false, 60, 65.0f, 32.0f, false},
      {"manual_c4_up", 220.0f, true, 60, 100.0f, 0.0f, false},
      {"manual_f3_down", 220.0f, true, 53, 100.0f, 0.0f, false},
      {"manual_a2_down", 220.0f, true, 45, 100.0f, 0.0f, false},
      {"manual_d3_down", 220.0f, true, 50, 100.0f, 0.0f, false},
      {"vibrato_natural", 220.0f, false, 60, 65.0f, 32.0f, true},
      {"amount0", 220.0f, false, 60, 0.0f, 0.0f, false},
  };

  for (const Scenario& sc : scenarios) {
    Engine engine;
    engine.prepare(static_cast<float>(kRate));
    Controls c;
    c.power = true;
    c.correct = true;
    c.manual = sc.manual;
    c.note = sc.note;
    c.key = 0;
    c.scale = 0;
    c.amount = sc.amount;
    c.retuneMs = sc.retuneMs;
    c.toleranceCents = 0.0f;
    c.transpose = 0;
    c.mix = 100.0f;
    c.outputDb = 0.0f;
    engine.setControls(c);

    const int seconds = 4;
    const int block = 256;
    std::vector<float> l(block), r(block);
    std::vector<float> all;
    all.reserve(static_cast<size_t>(kRate) * seconds);
    Meters m;
    double phase = 0.0;
    double phase2 = 0.0;
    for (int n = 0; n < kRate * seconds; n += block) {
      float hz = sc.sourceHz;
      if (sc.vibrato) {
        const double t = static_cast<double>(n) / kRate;
        hz = sc.sourceHz * std::pow(2.0f, 0.35f *
             static_cast<float>(std::sin(2.0 * 3.141592653589793 * 5.0 * t)));
      }
      for (int i = 0; i < block; ++i) {
        const float inc = hz / kRate;
        phase += inc;
        if (phase >= 1.0) phase -= 1.0;
        float s = 0.0f;
        for (int h = 1; h <= 16; ++h) {
          s += std::sin(2.0f * 3.141592653589793f * h * static_cast<float>(phase)) /
               static_cast<float>(h);
        }
        // A little breath noise so the detector is not fed a perfect signal.
        phase2 += 0.37;
        const float noise = 0.01f * std::sin(static_cast<float>(phase2) * 7.13f);
        l[i] = r[i] = 0.18f * s + noise;
      }
      engine.process(l.data(), r.data(), block, m);
      for (int i = 0; i < block; ++i) {
        all.push_back(l[i]);
        all.push_back(r[i]);
      }
    }
    const std::string path = outDir + "/tune_" + sc.name + ".raw";
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
      std::printf("cannot write %s\n", path.c_str());
      return 1;
    }
    std::fwrite(all.data(), sizeof(float), all.size(), f);
    std::fclose(f);
    std::printf("%-18s detected %7.2f Hz  midi %6.2f  target %6.2f  conf %.2f\n",
                sc.name, m.detectedHz, m.detectedMidi, m.targetMidi, m.confidence);
  }
  return 0;
}
