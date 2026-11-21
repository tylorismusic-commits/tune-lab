// Tune Lab — DSP smoke tests
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/engine.hpp"

using namespace tune;

namespace {

constexpr float kRate = 48000.0f;

float midiToHz(float midi) { return 440.0f * std::pow(2.0f, (midi - 69.0f) / 12.0f); }

// Render a steady harmonic tone for `seconds` and keep the last quarter second.
std::vector<float> renderTone(Engine& engine, Controls controls, float hz,
                              float seconds) {
  engine.setControls(controls);
  Meters meters;
  std::vector<float> left(256), right(256);
  const int total = static_cast<int>(kRate * seconds);
  std::vector<float> tail;
  for (int n = 0; n < total; n += 256) {
    for (int i = 0; i < 256; ++i) {
      const float t = static_cast<float>(n + i) / kRate;
      float s = 0.0f;
      for (int h = 1; h <= 8; ++h) {
        s += std::sin(2.0f * 3.14159265f * h * hz * t) / static_cast<float>(h);
      }
      left[i] = right[i] = 0.15f * s;
    }
    engine.process(left.data(), right.data(), 256, meters);
    for (int i = 0; i < 256; ++i) {
      if (std::isfinite(left[i]) && std::isfinite(right[i])) {
        tail.push_back(left[i]);
      } else {
        return {};
      }
    }
  }
  const size_t keep = static_cast<size_t>(kRate * 0.25f);
  if (tail.size() > keep) tail.erase(tail.begin(), tail.end() - keep);
  return tail;
}

float measureF0(const std::vector<float>& x) {
  if (x.size() < 1024) return 0.0f;
  double mean = 0.0;
  for (float v : x) mean += v;
  mean /= static_cast<double>(x.size());
  const int lo = 48, hi = 800; // 60 Hz .. 1 kHz
  std::vector<float> corr(static_cast<size_t>(hi + 1), 0.0f);
  float best = -1.0f;
  for (int lag = lo; lag <= hi && lag < static_cast<int>(x.size()) - 1; ++lag) {
    double ac = 0.0, n1 = 0.0, n2 = 0.0;
    const int count = static_cast<int>(x.size()) - lag;
    for (int i = 0; i < count; ++i) {
      const double a = x[static_cast<size_t>(i)] - mean;
      const double b = x[static_cast<size_t>(i + lag)] - mean;
      ac += a * b;
      n1 += a * a;
      n2 += b * b;
    }
    corr[static_cast<size_t>(lag)] =
        static_cast<float>(ac / std::sqrt(n1 * n2 + 1.0e-20));
    best = std::max(best, corr[static_cast<size_t>(lag)]);
  }
  if (best < 0.5f) return 0.0f;
  // Pick the earliest strong peak: a strong second harmonic can make twice
  // the true period correlate better, which would report an octave down.
  int bestLag = lo;
  const float threshold = 0.9f * best;
  for (int lag = lo + 1; lag < hi; ++lag) {
    if (corr[static_cast<size_t>(lag)] >= threshold &&
        corr[static_cast<size_t>(lag)] >= corr[static_cast<size_t>(lag - 1)] &&
        corr[static_cast<size_t>(lag)] >= corr[static_cast<size_t>(lag + 1)]) {
      bestLag = lag;
      break;
    }
  }
  if (bestLag <= lo) return 0.0f;
  return kRate / static_cast<float>(bestLag);
}

bool closeTo(float measured, float expected, float tolerance) {
  return std::fabs(measured - expected) <= tolerance;
}

} // namespace

int main() {
  Engine engine;
  engine.prepare(kRate);

  Controls live;
  live.correct = true;
  live.amount = 100.0f;
  live.retuneMs = 0.0f;
  live.scale = 0;

  // A tone 35 cents sharp should land on the nearest semitone.
  auto tail = renderTone(engine, live, 224.5f, 2.0f);
  if (tail.empty()) {
    std::printf("non-finite live output\n");
    return 1;
  }
  const float liveHz = measureF0(tail);
  if (!closeTo(liveHz, 220.0f, 3.0f)) {
    std::printf("live correction missed: %.2f Hz\n", liveHz);
    return 1;
  }

  // Manual mode must honour the held note, including far transpositions.
  Controls manual = live;
  manual.manual = true;
  manual.note = 60;
  tail = renderTone(engine, manual, 220.0f, 2.0f);
  const float manualHz = measureF0(tail);
  if (!closeTo(manualHz, midiToHz(60.0f), 4.0f)) {
    std::printf("manual up missed: %.2f Hz (want %.2f)\n", manualHz,
                midiToHz(60.0f));
    return 1;
  }

  manual.note = 50;
  tail = renderTone(engine, manual, 220.0f, 2.0f);
  const float lowHz = measureF0(tail);
  if (!closeTo(lowHz, midiToHz(50.0f), 4.0f)) {
    std::printf("manual down missed: %.2f Hz (want %.2f)\n", lowHz,
                midiToHz(50.0f));
    return 1;
  }

  // Amount zero should reconstruct the input pitch.
  Controls through = live;
  through.amount = 0.0f;
  tail = renderTone(engine, through, 220.0f, 2.0f);
  const float throughHz = measureF0(tail);
  if (!closeTo(throughHz, 220.0f, 2.0f)) {
    std::printf("amount zero missed: %.2f Hz\n", throughHz);
    return 1;
  }


  // A looped, harmonically rich instrument phrase should track without
  // octave jumps.  This is the regression case that used to flap.
  {
    const int notes[] = {45, 48, 52, 57, 55, 52, 48, 45};
    const int noteCount = static_cast<int>(sizeof(notes) / sizeof(notes[0]));
    const double noteDur = 0.40;
    const int loops = 3;
    const int total = static_cast<int>(kRate * noteDur * noteCount * loops);
    std::vector<float> mono(static_cast<size_t>(total), 0.0f);
    std::vector<float> truth(static_cast<size_t>(total), 0.0f);
    for (int k = 0; k < loops; ++k) {
      for (int j = 0; j < noteCount; ++j) {
        const int i0 = static_cast<int>((k * noteCount + j) * noteDur * kRate);
        const int i1 = static_cast<int>((k * noteCount + j + 1) * noteDur * kRate);
        const float f0 = midiToHz(static_cast<float>(notes[j]));
        double phase = 0.0;
        for (int i = i0; i < i1; ++i) {
          const float tt = static_cast<float>(i - i0) / kRate;
          const float vib = std::pow(2.0f, 0.08f / 12.0f *
                     std::sin(2.0f * 3.14159265f * 5.0f * tt));
          phase += 2.0 * 3.141592653589793 * f0 * vib / kRate;
          float sig = 0.0f;
          const float amps[] = {0.25f, 1.0f, 0.55f, 0.35f, 0.2f, 0.1f};
          for (int h = 0; h < 6; ++h) {
            sig += amps[h] * std::sin(static_cast<float>(phase) * (h + 1) +
                                      0.3f * (h + 1));
          }
          const float env = std::min(1.0f, tt / 0.008f) * std::exp(-tt * 1.6f);
          mono[static_cast<size_t>(i)] = 0.10f * env * sig;
          truth[static_cast<size_t>(i)] = static_cast<float>(notes[j]);
        }
      }
    }
    Engine loopEngine;
    loopEngine.prepare(kRate);
    loopEngine.setControls(live);
    Meters m;
    std::vector<float> l(128), r(128);
    int evaluated = 0, errors = 0, octaveErrors = 0;
    for (int pos = 0; pos + 128 <= total; pos += 128) {
      for (int i = 0; i < 128; ++i) l[i] = r[i] = mono[static_cast<size_t>(pos + i)];
      loopEngine.process(l.data(), r.data(), 128, m);
      const float t = static_cast<float>(pos + 128) / kRate;
      const int centre = std::clamp(static_cast<int>((t - 0.04f) * kRate), 0, total - 1);
      const int lo = std::clamp(centre - static_cast<int>(0.10f * kRate), 0, total - 1);
      const int hi = std::clamp(centre + static_cast<int>(0.10f * kRate), 0, total - 1);
      const float gt = truth[static_cast<size_t>(centre)];
      if (gt <= 0.0f || !m.active || m.confidence < 0.6f) continue;
      if (std::fabs(truth[static_cast<size_t>(lo)] - gt) > 0.5f ||
          std::fabs(truth[static_cast<size_t>(hi)] - gt) > 0.5f) {
        continue;
      }
      ++evaluated;
      const float err = m.detectedMidi - gt;
      if (std::fabs(err) > 0.6f) ++errors;
      if (std::fabs(err) > 6.0f) ++octaveErrors;
    }
    if (evaluated < 500 || octaveErrors != 0 || errors * 100 > evaluated) {
      std::printf("loop detection: evaluated %d, errors %d, octave %d\n",
                  evaluated, errors, octaveErrors);
      return 1;
    }
  }

  // Power-off is a latency-compensated bypass: the dry signal must still be
  // delayed by the reported latency, otherwise hosts shift it early.
  {
    Engine bypass;
    bypass.prepare(kRate);
    Controls off;
    off.power = false;
    bypass.setControls(off);
    Meters m;
    std::vector<float> l(256), r(256);
    std::vector<float> rendered;
    for (int n = 0; n < static_cast<int>(kRate * 0.25f); n += 256) {
      for (int i = 0; i < 256; ++i) l[i] = r[i] = 0.5f;
      bypass.process(l.data(), r.data(), 256, m);
      for (int i = 0; i < 256; ++i) rendered.push_back(l[i]);
    }
    const int lat = bypass.latencySamples();
    if (lat < 10 || lat + 64 >= static_cast<int>(rendered.size())) {
      std::printf("bad bypass latency\n");
      return 1;
    }
    if (std::fabs(rendered[lat - 2]) > 0.02f ||
        std::fabs(rendered[lat + 32] - 0.5f) > 0.02f) {
      std::printf("bypass latency missed: %.3f / %.3f\n", rendered[lat - 2],
                  rendered[lat + 32]);
      return 1;
    }
  }


  // Meters must follow the current block, not hold the loudest peak forever.
  {
    Engine meterEngine;
    meterEngine.prepare(kRate);
    Controls c;
    c.power = true;
    c.correct = false;
    meterEngine.setControls(c);
    Meters m;
    std::vector<float> l(256, 0.5f), r(256, 0.5f);
    const int flush = meterEngine.latencySamples() + 512;
    for (int n = 0; n < flush; n += 256) {
      std::fill(l.begin(), l.end(), 0.5f);
      std::fill(r.begin(), r.end(), 0.5f);
      meterEngine.process(l.data(), r.data(), 256, m);
    }
    if (m.inPeakDb < -12.0f || m.outPeakDb < -12.0f) {
      std::printf("meter did not register signal: %.1f / %.1f\n", m.inPeakDb,
                  m.outPeakDb);
      return 1;
    }
    for (int n = 0; n < flush; n += 256) {
      std::fill(l.begin(), l.end(), 0.0f);
      std::fill(r.begin(), r.end(), 0.0f);
      meterEngine.process(l.data(), r.data(), 256, m);
    }
    if (m.inPeakDb > -80.0f || m.outPeakDb > -80.0f) {
      std::printf("meter stuck after silence: %.1f / %.1f\n", m.inPeakDb,
                  m.outPeakDb);
      return 1;
    }
  }

  {
    // A held, distorted fry-style note with heavy noise and amplitude
    // modulation must stay on one pitch.  This is the case that used to jump
    // between harmonics every few frames.
    Engine fry;
    fry.prepare(kRate);
    Controls c;
    c.power = true;
    c.correct = true;
    c.amount = 100.0f;
    c.key = 0;
    c.scale = 0;
    c.retuneMs = 40.0f;
    fry.setControls(c);
    std::vector<float> l(256), r(256);
    Meters m;
    std::vector<float> detected;
    const int total = kRate * 3;
    unsigned seed = 1;
    for (int pos = 0; pos < total; pos += 256) {
      const int count = std::min(256, total - pos);
      for (int i = 0; i < count; ++i) {
        const double t = static_cast<double>(pos + i) / kRate;
        seed = seed * 1664525u + 1013904223u;
        const float noise =
            (static_cast<float>((seed >> 9) & 0xffff) / 32768.0f - 1.0f) * 0.08f;
        const float am = static_cast<float>(
            0.55 + 0.45 * std::sin(2.0 * 3.141592653589793 * 30.0 * t));
        float v = 0.25f * std::sin(2.0 * 3.141592653589793 * 220.0 * t);
        v += 0.9f * std::sin(2.0 * 3.141592653589793 * 440.0 * t + 0.3f);
        v += 0.5f * std::sin(2.0 * 3.141592653589793 * 660.0 * t + 1.1f);
        l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] =
            0.12f * (v * am + noise);
      }
      fry.process(l.data(), r.data(), count, m);
      if (pos > kRate / 2 && m.active) detected.push_back(m.detectedMidi);
    }
    float lo = 1.0e9f, hi = -1.0e9f;
    for (float v : detected) {
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
    if (detected.empty() || hi - lo > 1.0f ||
        std::fabs(detected[detected.size() / 2] - 57.0f) > 1.0f) {
      std::printf("fry note did not hold: range %.2f..%.2f\n", lo, hi);
      return 1;
    }
  }

  {
    // A noisy yell/scream has no reliable pitch.  The voicing gate must mark
    // it unpitched instead of tuning a stale note.
    Engine bypass;
    bypass.prepare(kRate);
    Controls c;
    c.power = true;
    c.correct = true;
    c.amount = 100.0f;
    c.key = 0;
    c.scale = 0;
    c.retuneMs = 40.0f;
    bypass.setControls(c);
    std::vector<float> l(256), r(256);
    Meters m;
    unsigned seed = 99;
    for (int pos = 0; pos < kRate; pos += 256) {
      const int count = std::min(256, static_cast<int>(kRate) - pos);
      for (int i = 0; i < count; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const float noise =
            (static_cast<float>((seed >> 9) & 0xffff) / 32768.0f - 1.0f) * 0.5f;
        const double t = static_cast<double>(pos + i) / kRate;
        l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] =
            0.25f * noise + 0.05f * std::sin(2.0 * 3.141592653589793 * 220.0 * t);
      }
      bypass.process(l.data(), r.data(), count, m);
    }
    if (m.active || m.detectedMidi >= 0.0f) {
      std::printf("yell was not bypassed: active=%d midi=%.1f\n",
                  m.active ? 1 : 0, m.detectedMidi);
      return 1;
    }
  }

  {
    // After silence, a new note must not report a low subharmonic while the
    // analysis window is only partly filled.
    Engine onset;
    onset.prepare(kRate);
    Controls c;
    c.power = true;
    c.correct = true;
    c.amount = 100.0f;
    c.key = 0;
    c.scale = 0;
    c.retuneMs = 40.0f;
    onset.setControls(c);
    std::vector<float> l(256), r(256);
    Meters m;
    const int silence = kRate / 2;
    const int total = silence + kRate;
    float firstNote = -1.0f;
    for (int pos = 0; pos < total; pos += 256) {
      const int count = std::min(256, total - pos);
      for (int i = 0; i < count; ++i) {
        const int at = pos + i;
        l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] =
            at < silence
                ? 0.0f
                : 0.2f * std::sin(2.0f * 3.14159265f * 220.0f *
                                  static_cast<float>(at - silence) / kRate);
      }
      onset.process(l.data(), r.data(), count, m);
      if (pos >= silence + 3200 && firstNote < 0.0f && m.active) {
        firstNote = m.detectedMidi;
      }
    }
    if (firstNote < 0.0f || std::fabs(firstNote - 57.0f) > 2.0f) {
      std::printf("onset reported wrong pitch: %.2f\n", firstNote);
      return 1;
    }
  }

  {
    // A steady note with a strong second harmonic and noise must not jitter
    // between octaves or neighbouring notes.
    Engine steady;
    steady.prepare(kRate);
    Controls c;
    c.power = true;
    c.correct = true;
    c.amount = 100.0f;
    c.key = 0;
    c.scale = 0;
    c.retuneMs = 30.0f;
    steady.setControls(c);
    std::vector<float> l(256), r(256);
    Meters m;
    double phase = 0.0;
    double noisePhase = 0.0;
    std::vector<float> midis;
    const int total = kRate * 2;
    for (int pos = 0; pos < total; pos += 256) {
      const int count = std::min(256, total - pos);
      for (int i = 0; i < count; ++i) {
        phase += 220.0 / kRate;
        if (phase >= 1.0) phase -= 1.0;
        noisePhase += 0.37;
        const float v =
            std::sin(2.0f * 3.141592653589793f * static_cast<float>(phase)) +
            0.8f * std::sin(4.0f * 3.141592653589793f *
                            static_cast<float>(phase)) +
            0.02f * std::sin(static_cast<float>(noisePhase) * 11.3f);
        l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = 0.12f * v;
      }
      steady.process(l.data(), r.data(), count, m);
      if (pos > kRate / 2 && m.active) midis.push_back(m.detectedMidi);
    }
    int jumps = 0;
    for (size_t i = 1; i < midis.size(); ++i) {
      if (std::fabs(midis[i] - midis[i - 1]) > 1.0f) ++jumps;
    }
    const double jumpRate =
        midis.empty() ? 1.0 : static_cast<double>(jumps) / midis.size();
    if (jumpRate > 0.02) {
      std::printf("steady note jittered: %.1f%% of frames\n", jumpRate * 100.0);
      return 1;
    }
  }

  {
    // A sustained jump of several octaves must be accepted once it is real.
    // The old tracker folded it back into the previous octave and stayed on
    // the wrong note indefinitely.
    Engine octaveEngine;
    octaveEngine.prepare(kRate);
    Controls c;
    c.power = true;
    c.correct = true;
    c.amount = 100.0f;
    c.key = 0;
    c.scale = 0;
    c.retuneMs = 0.0f;
    octaveEngine.setControls(c);
    const int lowFrames = kRate / 2;
    const int highFrames = kRate;
    std::vector<float> l(256), r(256);
    Meters m;
    double phase = 0.0;
    float lastHigh = -1.0f;
    for (int pos = 0; pos < lowFrames + highFrames; pos += 256) {
      const int count = std::min(256, lowFrames + highFrames - pos);
      const float hz = pos < lowFrames ? 110.0f : 880.0f;
      for (int i = 0; i < count; ++i) {
        phase += hz / kRate;
        if (phase >= 1.0) phase -= 1.0;
        float v = 0.0f;
        for (int h = 1; h <= 10; ++h) {
          v += std::sin(2.0f * 3.141592653589793f * h *
                        static_cast<float>(phase)) / h;
        }
        l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = 0.16f * v;
      }
      octaveEngine.process(l.data(), r.data(), count, m);
      if (pos + count > lowFrames + kRate / 2) {
        lastHigh = m.detectedMidi;
      }
    }
    if (lastHigh < 0.0f || std::fabs(lastHigh - 81.0f) > 1.5f) {
      std::printf("octave jump not tracked: %.2f (want 81)\n", lastHigh);
      return 1;
    }
  }

  {
    // A note inside the tolerance window must pass through untouched.  This
    // is what makes a mostly in-tune vocal sound natural instead of processed.
    Engine inTune;
    inTune.prepare(kRate);
    Controls c;
    c.power = true;
    c.correct = true;
    c.amount = 100.0f;
    c.retuneMs = 50.0f;
    c.toleranceCents = 40.0f;
    c.key = 0;
    c.scale = 0;
    c.mix = 100.0f;
    inTune.setControls(c);
    const int n = kRate;
    std::vector<float> input(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
      double v = 0.0;
      for (int h = 1; h <= 8; ++h) {
        v += std::sin(2.0 * 3.141592653589793 * 220.0 * h * i / kRate) / h;
      }
      input[static_cast<size_t>(i)] = 0.18f * static_cast<float>(v);
    }
    std::vector<float> out(static_cast<size_t>(n), 0.0f);
    Meters m;
    std::vector<float> l(256), r(256);
    for (int pos = 0; pos < n; pos += 256) {
      const int count = std::min(256, n - pos);
      for (int i = 0; i < count; ++i) {
        l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] =
            input[static_cast<size_t>(pos + i)];
      }
      inTune.process(l.data(), r.data(), count, m);
      for (int i = 0; i < count; ++i) {
        out[static_cast<size_t>(pos + i)] = l[static_cast<size_t>(i)];
      }
    }
    const int lat = inTune.latencySamples();
    float maxErr = 0.0f;
    for (int i = lat + 4096; i < n; ++i) {
      maxErr = std::max(maxErr,
                        std::fabs(out[static_cast<size_t>(i)] -
                                  input[static_cast<size_t>(i - lat)]));
    }
    if (maxErr > 1.0e-4f) {
      std::printf("in-tune note was processed: max error %.5f\n", maxErr);
      return 1;
    }
  }

  if (engine.latencySamples() <= 0) {
    std::printf("bad latency\n");
    return 1;
  }
  std::printf("tune dsp ok: live %.1f, manual %.1f/%.1f, through %.1f Hz\n",
              liveHz, manualHz, lowHz, throughHz);
  return 0;
}
