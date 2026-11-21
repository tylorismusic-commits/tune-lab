// Tune Lab — exact-state renderer
// SPDX-License-Identifier: GPL-3.0-or-later
//
// usage: tune_state in.f32 out.f32 amount retune mix key scale manual note
// Reads mono float32 at 48 kHz, writes stereo float32.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "dsp/engine.hpp"

using namespace tune;

int main(int argc, char** argv) {
  if (argc < 10) {
    std::printf("usage: %s in out amount retune mix key scale manual note\n", argv[0]);
    return 2;
  }
  FILE* in = std::fopen(argv[1], "rb");
  if (!in) return 1;
  std::fseek(in, 0, SEEK_END);
  const long bytes = std::ftell(in);
  std::fseek(in, 0, SEEK_SET);
  std::vector<float> mono(static_cast<size_t>(bytes) / sizeof(float));
  if (std::fread(mono.data(), sizeof(float), mono.size(), in) != mono.size()) return 1;
  std::fclose(in);

  const float sr = std::getenv("TUNE_SR") ? static_cast<float>(std::atof(std::getenv("TUNE_SR"))) : 48000.0f;
  Engine engine;
  engine.prepare(sr);
  Controls c;
  c.power = true;
  c.correct = true;
  c.amount = static_cast<float>(std::atof(argv[3]));
  c.retuneMs = static_cast<float>(std::atof(argv[4]));
  c.mix = static_cast<float>(std::atof(argv[5]));
  c.key = std::atoi(argv[6]);
  c.scale = std::atoi(argv[7]);
  c.manual = std::atoi(argv[8]) != 0;
  c.note = std::atoi(argv[9]);
  c.correct = argc > 10 ? std::atoi(argv[10]) != 0 : true;
  c.power = argc > 11 ? std::atoi(argv[11]) != 0 : true;
  c.toleranceCents = argc > 12 ? static_cast<float>(std::atof(argv[12])) : 0.0f;
  c.transpose = argc > 13 ? std::atoi(argv[13]) : 0;
  const double stepTime = argc > 14 ? std::atof(argv[14]) : 0.0;
  const int finalTranspose = c.transpose;
  if (stepTime > 0.0) c.transpose = 0;
  engine.setControls(c);
  std::fprintf(stderr, "controls amount=%.1f retune=%.1f mix=%.1f key=%d scale=%d manual=%d note=%d latency=%d\n",
               c.amount, c.retuneMs, c.mix, c.key, c.scale, c.manual ? 1 : 0,
               c.note, engine.latencySamples());
  std::fprintf(stderr, "power=%d correct=%d transpose=%d\n", c.power ? 1 : 0,
               c.correct ? 1 : 0, c.transpose);

  FILE* out = std::fopen(argv[2], "wb");
  if (!out) return 1;
  std::vector<float> l(256), r(256);
  Meters m;
  int logCountdown = 0;
  for (size_t pos = 0; pos < mono.size(); pos += 256) {
    const size_t n = std::min<size_t>(256, mono.size() - pos);
    if (stepTime > 0.0 && static_cast<double>(pos) / sr >= stepTime &&
        c.transpose != finalTranspose) {
      c.transpose = finalTranspose;
      engine.setControls(c);
    }
    for (size_t i = 0; i < n; ++i) l[i] = r[i] = mono[pos + i];
    engine.process(l.data(), r.data(), static_cast<int>(n), m);
    static int dbg = 0;
    if (pos + n > 2160 && dbg < 12) {
      for (size_t k = 0; k < n && dbg < 12; ++k) {
        const size_t ab = pos + k;
        if (ab >= 2150 && ab < 2180) {
          std::fprintf(stderr, "i=%zu in=%.5f out=%.5f\n", ab, mono[ab], l[k]);
          dbg++;
        }
      }
    }
    for (size_t k = 0; k < n; ++k) {
      std::fwrite(&l[k], sizeof(float), 1, out);
      std::fwrite(&r[k], sizeof(float), 1, out);
    }
    if (--logCountdown <= 0) {
      logCountdown = 48; // ~256 ms
      std::printf("%.3f,%.3f,%.3f,%.3f,%.3f\n",
                  static_cast<double>(pos + n) / 48000.0, m.detectedMidi,
                  m.targetMidi, m.cents, m.confidence);
    }
  }
  std::fclose(out);
  return 0;
}
