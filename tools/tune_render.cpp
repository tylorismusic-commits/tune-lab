// Tune Lab — offline file renderer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads mono float32 raw audio at 48 kHz, runs the tuner, writes stereo
// float32 raw plus a CSV trace of the detector. Not part of the plugin build.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "dsp/engine.hpp"
#include "presets.hpp"

using namespace tune;

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: %s in.f32 out.f32 [preset] [manual-note]\n", argv[0]);
    return 2;
  }
  const char* inPath = argv[1];
  const char* outPath = argv[2];
  const int preset = argc > 3 ? std::atoi(argv[3]) : 1;
  const int manualNote = argc > 4 ? std::atoi(argv[4]) : -1;

  FILE* in = std::fopen(inPath, "rb");
  if (!in) {
    std::printf("cannot open %s\n", inPath);
    return 1;
  }
  std::fseek(in, 0, SEEK_END);
  const long bytes = std::ftell(in);
  std::fseek(in, 0, SEEK_SET);
  std::vector<float> mono(static_cast<size_t>(bytes) / sizeof(float));
  if (std::fread(mono.data(), sizeof(float), mono.size(), in) != mono.size()) {
    std::fclose(in);
    return 1;
  }
  std::fclose(in);

  Engine engine;
  engine.prepare(48000.0f);
  Shared shared;
  const auto& presets = factoryPresets();
  if (preset >= 0 && preset < static_cast<int>(presets.size())) {
    for (uint32_t i = 0; i < P_COUNT; ++i) shared.set(i, presets[static_cast<size_t>(preset)].values[i]);
  }
  if (manualNote >= 0) {
    shared.set(P_MANUAL, 1.0);
    shared.set(P_NOTE, static_cast<double>(manualNote));
  }
  engine.setControls(controlsFrom(shared));

  FILE* out = std::fopen(outPath, "wb");
  if (!out) return 1;
  std::vector<float> l(256), r(256);
  Meters m;
  int traceCountdown = 0;
  for (size_t pos = 0; pos < mono.size(); pos += 256) {
    const size_t n = std::min<size_t>(256, mono.size() - pos);
    for (size_t i = 0; i < n; ++i) l[i] = r[i] = mono[pos + i];
    engine.process(l.data(), r.data(), static_cast<int>(n), m);
    for (size_t i = 0; i < n; ++i) {
      std::fwrite(&l[i], sizeof(float), 1, out);
      std::fwrite(&r[i], sizeof(float), 1, out);
    }
    if (--traceCountdown <= 0) {
      traceCountdown = 24;
      std::printf("%.3f,%.2f,%.2f,%.2f,%.3f,%.1f\n",
                  static_cast<double>(pos + n) / 48000.0, m.detectedHz,
                  m.detectedMidi, m.targetMidi, m.confidence, m.correctionCents);
    }
  }
  std::fclose(out);
  return 0;
}
