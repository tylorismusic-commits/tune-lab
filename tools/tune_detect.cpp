// Tune Lab — detection trace tool
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads mono float32 audio at 48 kHz and prints one detector result per
// analysis-sized block. Not part of the plugin build.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/engine.hpp"

using namespace tune;

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: %s in.f32 [controls]\n", argv[0]);
    return 2;
  }
  FILE* f = std::fopen(argv[1], "rb");
  if (!f) {
    std::printf("cannot open %s\n", argv[1]);
    return 1;
  }
  std::fseek(f, 0, SEEK_END);
  const long bytes = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  std::vector<float> mono(static_cast<size_t>(bytes) / sizeof(float));
  if (std::fread(mono.data(), sizeof(float), mono.size(), f) != mono.size()) {
    std::fclose(f);
    return 1;
  }
  std::fclose(f);

  Engine engine;
  engine.prepare(48000.0f);
  Controls c;
  c.power = true;
  c.correct = true;
  c.amount = 100.0f;
  c.toleranceCents = argc > 2 ? static_cast<float>(std::atof(argv[2])) : 10.0f;
  c.transpose = argc > 3 ? static_cast<int>(std::atof(argv[3])) : 0;
  c.retuneMs = argc > 4 ? static_cast<float>(std::atof(argv[4])) : 40.0f;
  c.key = argc > 5 ? std::atoi(argv[5]) : 0;
  c.scale = argc > 6 ? std::atoi(argv[6]) : 0;
  c.amount = argc > 7 ? static_cast<float>(std::atof(argv[7])) : 100.0f;
  engine.setControls(c);
  Meters m;
  std::vector<float> l(128), r(128);
  std::printf("time,midi,hz,conf,active,mlmidi,mlconf,corr,shift,scale,smooth,fade,flat\n");
  for (size_t pos = 0; pos < mono.size(); pos += 128) {
    const size_t n = std::min<size_t>(128, mono.size() - pos);
    for (size_t i = 0; i < n; ++i) l[i] = r[i] = mono[pos + i];
    engine.process(l.data(), r.data(), static_cast<int>(n), m);
    std::printf("%.4f,%.3f,%.2f,%.3f,%d,%.2f,%.2f,%.1f,%d,%.4f,%.2f,%.3f,%.4f\n",
                static_cast<double>(pos + n) / 48000.0, m.detectedMidi,
                m.detectedHz, m.confidence, m.active ? 1 : 0,
                engine.mlRealMidi(), engine.mlRealConfidence(),
                engine.correctionCentsNow(), engine.shiftingNow() ? 1 : 0,
                engine.shiftScaleNow(), engine.smoothMidiNow(),
                engine.shiftFadeNow(), engine.flatnessNow());
  }
  return 0;
}
