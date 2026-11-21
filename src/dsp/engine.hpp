// Tune Lab — monophonic PSOLA vocal tuner
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include <rubberband/RubberBandLiveShifter.h>

#include <hdsp/biquad.hpp>

#include "common.hpp"
#include "controls.hpp"
#include "ml_model_real.hpp"
#include "ml_octave.hpp"
#include "params.hpp"

namespace tune {

class Engine {
public:
  void prepare(float sampleRate) noexcept {
    sr_ = sampleRate > 0.0f ? sampleRate : 48000.0f;
    // The spectral shifter's start delay depends on the ratio; report a fixed
    // latency that covers the whole manual range and pad the wet path to it.
    rbMaxDelay_ = static_cast<int>(sr_ * 0.085f);
    latency_ = std::max(1024, static_cast<int>(sr_ * 0.095f));
    ringSize_ = 32768;
    while (ringSize_ < latency_ * 4) ringSize_ *= 2;
    ringL_.assign(static_cast<size_t>(ringSize_), 0.0f);
    ringR_.assign(static_cast<size_t>(ringSize_), 0.0f);
    decimation_ = std::max(1, static_cast<int>(std::lround(sr_ / 12000.0f)));
    srDec_ = sr_ / static_cast<float>(decimation_);
    // Proper anti-aliasing before the 4x decimation.  A single one-pole at
    // 1.8 kHz left enough energy above 6 kHz to fold back into the pitch
    // range, which produced spurious harmonics on bright/compressed vocals.
    aa1_.lowPass(2000.0f, 0.707f, sr_);
    aa2_.lowPass(2000.0f, 0.707f, sr_);
    shiftFadeCoeff_ = 1.0f - std::exp(-1.0f / (0.008f * sr_));
    window_.assign(kWindow, 0.0f);
    work_.assign(kWindow, 0.0f);
    corr_.assign(static_cast<size_t>(maxLag()) + 2, 0.0f);
    dpCount_ = 0;
    for (float m = 31.0f; m <= 83.5f && dpCount_ < kDpStates; m += 0.5f) {
      dpMidi_[dpCount_] = m;
      dpHz_[dpCount_] = 440.0f * std::pow(2.0f, (m - 69.0f) / 12.0f);
      ++dpCount_;
    }
    dpValid_ = false;
    dpPrevBest_ = -1;
    fineHzSmoothed_ = -1.0f;
    fftRe_.assign(kFftSize, 0.0);
    fftIm_.assign(kFftSize, 0.0);
    fftHann_.assign(kWindow, 0.0);
    for (int i = 0; i < kWindow; ++i) {
      fftHann_[static_cast<size_t>(i)] =
          0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * i / (kWindow - 1));
    }
    if (!rb_) {
      rb_ = std::make_unique<RubberBand::RubberBandLiveShifter>(
          static_cast<size_t>(sr_), 2,
          RubberBand::RubberBandLiveShifter::OptionWindowShort |
              RubberBand::RubberBandLiveShifter::OptionFormantPreserved |
              RubberBand::RubberBandLiveShifter::OptionChannelsTogether);
      rb_->setPitchScale(1.0f);
      rbBlock_ = rb_->getBlockSize();
      rbInL_.assign(rbBlock_, 0.0f);
      rbInR_.assign(rbBlock_, 0.0f);
      rbOutL_.assign(rbBlock_, 0.0f);
      rbOutR_.assign(rbBlock_, 0.0f);
      rbInPtrs_[0] = rbInL_.data();
      rbInPtrs_[1] = rbInR_.data();
      rbOutPtrs_[0] = rbOutL_.data();
      rbOutPtrs_[1] = rbOutR_.data();
    }
    rbInPos_ = rbBlock_;
    rbOutPos_ = rbBlock_;
    rbLatency_ = static_cast<int>(rb_->getStartDelay());
    wetDelay_ = std::max(0, latency_ - rbLatency_);
    wetRingL_.assign(static_cast<size_t>(ringSize_), 0.0f);
    wetRingR_.assign(static_cast<size_t>(ringSize_), 0.0f);
    wetWrite_ = 0;
    reset();
    setControls(Controls{});
  }

  void setControls(const Controls& c) noexcept {
    controls_ = c;
  }

  int latencySamples() const noexcept { return latency_; }
  bool shiftingNow() const noexcept { return shifting_; }
  float shiftScaleNow() const noexcept { return rbScale_; }
  float shiftFadeNow() const noexcept { return shiftFade_; }
  float flatnessNow() const noexcept { return lastFlatness_; }
  float smoothMidiNow() const noexcept { return smoothMidi_; }
  float correctionCentsNow() const noexcept { return correctionCents_; }
  float mlRealMidi() const noexcept { return mlRealMidi_; }
  float mlRealConfidence() const noexcept { return mlRealConfidence_; }

  void reset() noexcept {
    std::fill(ringL_.begin(), ringL_.end(), 0.0f);
    std::fill(ringR_.begin(), ringR_.end(), 0.0f);
    std::fill(wetRingL_.begin(), wetRingL_.end(), 0.0f);
    std::fill(wetRingR_.begin(), wetRingR_.end(), 0.0f);
    wetWrite_ = 0;
    if (rb_) {
      rb_->reset();
      rb_->setPitchScale(1.0f);
      rbLatency_ = static_cast<int>(rb_->getStartDelay());
    }
    rbInPos_ = rbBlock_;
    rbOutPos_ = rbBlock_;
    rbScale_ = 1.0f;
    shiftRatio_ = 1.0f;
    wetDelay_ = std::max(0, latency_ - rbLatency_);
    write_ = 0;
    outPos_ = 0;
    nextGrainOut_ = 0;
    haveNextGrain_ = false;
    grains_.fill({});
    grainCount_ = 0;
    detectedHz_ = 0.0f;
    detectedMidi_ = -1.0f;
    targetMidi_ = -1.0f;
    smoothMidi_ = -1.0f;
    confidence_ = 0.0f;
    slowLevel_ = 0.0f;
    prevRms_ = 0.0f;
    onsetHold_ = 0;
    lastMidi_ = -1.0f;
    pendingMidi_ = -1.0f;
    pendingCount_ = 0;
    rawHistPos_ = 0;
    for (float& v : rawHist_) v = 0.0f;
    targetNote_ = -1.0f;
    lastKey_ = -1;
    lastScale_ = -1;
    unvoicedRun_ = 0;
    dpValid_ = false;
    dpPrevBest_ = -1;
    fineHzSmoothed_ = -1.0f;
    for (float& v : dpPrev_) v = 0.0f;
    for (float& v : dpCur_) v = 0.0f;
    active_ = false;
    decCount_ = 0;
    hopCount_ = 0;
    analysisPos_ = 0;
    analyserFilled_ = 0;
    aa1_.reset();
    aa2_.reset();
    inPeakL_ = inPeakR_ = outPeakL_ = outPeakR_ = 0.0f;
    shiftFade_ = 0.0f;
    periodSmooth_ = 0.0f;
    scopeHead_ = 0;
  }

  void process(float* left, float* right, int frames, Meters& meters) noexcept {
    if (!left || !right || frames <= 0) return;
    meters = Meters{};
    inPeakL_ = inPeakR_ = outPeakL_ = outPeakR_ = 0.0f;
    for (int i = 0; i < frames; ++i) {
      const float inL = std::isfinite(left[i]) ? left[i] : 0.0f;
      const float inR = std::isfinite(right[i]) ? right[i] : 0.0f;
      inPeakL_ = std::max(inPeakL_, std::fabs(inL));
      inPeakR_ = std::max(inPeakR_, std::fabs(inR));
      ringL_[static_cast<size_t>(write_ & (ringSize_ - 1))] = inL;
      ringR_[static_cast<size_t>(write_ & (ringSize_ - 1))] = inR;
      write_++;
      detectSample(inL, inR);

      const float dryL = readRing(ringL_, outPos_ - latency_);
      const float dryR = readRing(ringR_, outPos_ - latency_);
      float wetL = dryL;
      float wetR = dryR;

      const bool voiced = active_ && detectedHz_ > 0.0f &&
                          confidence_ > kDryConf && !fryBypass_;
      const bool tuning = controls_.power && controls_.correct && voiced &&
                          targetMidi_ > 0.0f;
      // Transpose is an independent, unconditional shift.  It must work when
      // the note is already in tune, it must not be rejected by the tuning
      // plausibility guard, and it applies to the whole performance including
      // consonants and screams - a transpose that only moves some frames is
      // not a transpose.  Only *tuning* follows the voicing gate.
      const bool transposing =
          controls_.power && std::fabs(transposeSmooth_) > 0.01f;
      // Latching gate: start correcting once the note is more than 3 cents
      // off, then stay engaged for 280 ms.  A plain threshold (entry 7 /
      // exit 2, or 3 / 1.5) re-triggers on every vibrato cycle because the
      // correction crosses the threshold several times a second; each
      // re-trigger is an 8 ms dry/wet crossfade and the result sounds like
      // tremolo/glitching.  The hang time keeps one engagement per note.
      // Arming: a short, confident, off-pitch run is required before the
      // shifter engages, so isolated confident frames inside a scream cannot
      // start a 280 ms shift.  Once armed, the hold rides through the normal
      // frame-to-frame confidence dips.
      if (tuning && confidence_ > kArmConf) {
        if (holdArm_ < 8) ++holdArm_;
      } else {
        holdArm_ = 0;
      }
      if (!controls_.power || !controls_.correct || !active_ ||
          detectedHz_ <= 0.0f || fryBypass_) {
        shiftHold_ = 0;
        holdArm_ = 0;
      } else if (holdArm_ >= 3 && std::fabs(correctionCents_) > 3.0f) {
        shiftHold_ = static_cast<int>(sr_ * 0.28f);
      } else if (shiftHold_ > 0) {
        --shiftHold_;
      }
      // Corrections larger than six semitones are almost always a detection
      // error (or a deliberate octave in manual mode).  Shifting that far is
      // what produced the "Mickey Mouse" sound, so leave the note dry instead.
      // Auto mode only makes musical corrections up to six semitones; manual
      // mode allows one octave.  Anything larger is a detection error and is
      // left dry instead of shifting the voice into a demon.
      const bool plausibleCorrection =
          controls_.manual ? std::fabs(correctionCents_) < 1201.0f
                           : std::fabs(correctionCents_) < 600.0f;
      const bool shifting =
          transposing ||
          (shiftHold_ > 0 && controls_.amount > 0.01f && plausibleCorrection);
      shifting_ = shifting;
      // Feed the formant-preserving spectral shifter continuously so it is
      // primed and its output is always ready when a correction starts.
      const float targetHz = midiToHz(std::clamp(
          smoothMidi_ + transposeSmooth_, 12.0f, 127.0f));
      // Never fall back to a 1.0 ratio just because this frame has no pitch:
      // with a transpose engaged that drops the voice back to its untransposed
      // pitch on every breath, consonant or detection gap, which sounds like
      // the octave jumping in and out.  Hold the last ratio instead.
      if (detectedHz_ > 20.0f && smoothMidi_ > 0.0f) {
        shiftRatio_ = clampf(targetHz / detectedHz_, 0.35f, 3.2f);
      }
      const float scale = shiftRatio_;
      if (rb_ && rbInPos_ >= rbBlock_) {
        if (std::fabs(scale - rbScale_) > 1.0e-5f) {
          rb_->setPitchScale(scale);
          rbScale_ = scale;
          rbLatency_ = static_cast<int>(rb_->getStartDelay());
        }
        rb_->shift(rbInPtrs_, rbOutPtrs_);
        rbInPos_ = 0;
        rbOutPos_ = 0;
      }
      if (rb_) {
        rbInL_[rbInPos_] = inL;
        rbInR_[rbInPos_] = inR;
        ++rbInPos_;
      }
      float rbL = 0.0f, rbR = 0.0f;
      if (rb_ && rbOutPos_ < rbBlock_) {
        rbL = rbOutL_[rbOutPos_];
        rbR = rbOutR_[rbOutPos_];
        ++rbOutPos_;
      }
      wetRingL_[static_cast<size_t>(wetWrite_ & (ringSize_ - 1))] = rbL;
      wetRingR_[static_cast<size_t>(wetWrite_ & (ringSize_ - 1))] = rbR;
      ++wetWrite_;
      // The live shifter returns a block after it is filled, which adds one
      // block of delay beyond getStartDelay().  Subtract it so the wet path
      // lands at the reported latency instead of 7-18 ms late.
      //
      // getStartDelay() depends strongly on the pitch scale (2142 samples at
      // 1.0, 2909 at 2.0, 3678 at 0.5).  Chasing it with a one-pole while the
      // shifter is audible slides the read pointer through the ring and warps
      // the wet signal - a 700-sample jump lerped over ~500 samples is a 30 %
      // speed error, which is the "awful" sound when moving the transpose
      // knob.  Only retarget while the shifter is faded out; a frozen offset
      // during a shift is at worst a few milliseconds of extra delay and is
      // inaudible at 100 % wet.
      const float targetDelay = static_cast<float>(
          std::max(1, latency_ - rbLatency_ - static_cast<int>(rbBlock_)));
      if (shiftFade_ < 0.02f || wetDelay_ <= 0.0f) {
        wetDelay_ = targetDelay;
      }
      const int wetDelayInt =
          std::max(1, static_cast<int>(std::lround(wetDelay_)));
      wetL = wetRingL_[static_cast<size_t>(
          (wetWrite_ - wetDelayInt) & (ringSize_ - 1))];
      wetR = wetRingR_[static_cast<size_t>(
          (wetWrite_ - wetDelayInt) & (ringSize_ - 1))];

      // Ramp the shifter in and out instead of switching at a sample boundary.
      shiftFade_ += ((shifting ? 1.0f : 0.0f) - shiftFade_) * shiftFadeCoeff_;
      const float mix =
          clampf(controls_.mix / 100.0f, 0.0f, 1.0f) * shiftFade_;
      float outL = dryL * (1.0f - mix) + wetL * mix;
      float outR = dryR * (1.0f - mix) + wetR * mix;
      if (!controls_.power) {
        outL = dryL;
        outR = dryR;
      } else {
        const float trim = dbToGain(controls_.outputDb);
        outL *= trim;
        outR *= trim;
      }
      left[i] = std::isfinite(outL) ? outL : 0.0f;
      right[i] = std::isfinite(outR) ? outR : 0.0f;
      outPeakL_ = std::max(outPeakL_, std::fabs(left[i]));
      outPeakR_ = std::max(outPeakR_, std::fabs(right[i]));

      // Keep the last few grains, then retire them.
      for (int g = grainCount_ - 1; g >= 0; --g) {
        if (outPos_ - grains_[static_cast<size_t>(g)].outStart >=
            grains_[static_cast<size_t>(g)].len) {
          for (int k = g; k < grainCount_ - 1; ++k) grains_[k] = grains_[k + 1];
          grainCount_--;
        }
      }
      outPos_++;
    }

    meters.inPeakLDb = gainToDb(inPeakL_ + 1.0e-12f);
    meters.inPeakRDb = gainToDb(inPeakR_ + 1.0e-12f);
    meters.outPeakLDb = gainToDb(outPeakL_ + 1.0e-12f);
    meters.outPeakRDb = gainToDb(outPeakR_ + 1.0e-12f);
    meters.inPeakDb = std::max(meters.inPeakLDb, meters.inPeakRDb);
    meters.outPeakDb = std::max(meters.outPeakLDb, meters.outPeakRDb);
    meters.detectedHz = detectedHz_;
    meters.detectedMidi = detectedMidi_;
    meters.targetMidi = targetMidi_;
    meters.confidence = confidence_;
    meters.cents = cents_;
    meters.correctionCents = correctionCents_;
    meters.active = active_;
    meters.unpitched = fryBypass_;
    meters.note = detectedMidi_ >= 0.0f
                      ? static_cast<int>(std::lround(detectedMidi_))
                      : -1;
  }

private:
  // Voicing / correction thresholds.  These are deliberately named because
  // they set how much of a normal vocal gets processed: the first set was far
  // too strict and marked 43-60 % of a clean lead vocal as "no usable pitch".
  // A scream still has to fail the flatness test and lose periodicity, so keep
  // the flatness threshold high and let confidence carry most of the gate.
  static constexpr float kFryConf = 0.50f;   // below this: treat as rough/dry
  static constexpr float kFryFlat = 0.16f;   // spectral flatness for rough/dry
  static constexpr float kDryConf = 0.55f;   // below this: no correction
  static constexpr float kArmConf = 0.65f;   // arm the latch above this
  static constexpr int kWindow = 768;
  static constexpr int kMaxGrains = 48;

  struct Grain {
    int64_t outStart = 0;
    double srcStart = 0.0;
    float srcStep = 1.0f;
    int len = 0;
  };

  float midiToHz(float midi) const noexcept {
    return 440.0f * std::pow(2.0f, (midi - 69.0f) / 12.0f);
  }

  float readRing(const std::vector<float>& ring, int64_t absolute) const noexcept {
    if (absolute < 0) return 0.0f;
    return ring[static_cast<size_t>(absolute & (ringSize_ - 1))];
  }

  int maxLag() const noexcept {
    return std::min(kWindow / 2 - 1,
                    static_cast<int>(std::ceil(srDec_ / 60.0f)));
  }

  void detectSample(float l, float r) noexcept {
    const float mono = 0.5f * (l + r);
    const float filtered = aa2_.process(aa1_.process(mono));
    if (++decCount_ < decimation_) return;
    decCount_ = 0;
    analysis_[static_cast<size_t>(analysisPos_)] = filtered;
    analysisPos_ = (analysisPos_ + 1) % kWindow;
    analyserFilled_ = std::min(analyserFilled_ + 1, kWindow);
    if (++hopCount_ < 128 || analyserFilled_ < kWindow) return;
    hopCount_ = 0;
    analyse();
  }

  void markUnvoiced(float confidence) noexcept {
    // Short gaps between pitch periods (consonants, breath, a noisy frame)
    // should not make the note flicker off and on.  Hold the last note for a
    // few frames before declaring it unvoiced.
    if (lastMidi_ > 0.0f && unvoicedRun_ < kPitchHoldFrames) {
      ++unvoicedRun_;
      detectedHz_ = midiToHz(lastMidi_);
      detectedMidi_ = lastMidi_;
      active_ = true;
      confidence_ = confidence;
      updateTarget();
      return;
    }
    detectedHz_ = 0.0f;
    detectedMidi_ = -1.0f;
    targetMidi_ = -1.0f;
    confidence_ = confidence;
    active_ = false;
    fryBypass_ = false;
    fryFrames_ = 0;
    if (++unvoicedRun_ > kPitchHoldFrames + 4) {
      lastMidi_ = -1.0f;
      dpValid_ = false;
      fineHzSmoothed_ = -1.0f;
    }
    scopePublish(-1.0f);
  }

  // Keep a single-frame octave error from pulling the whole tuner with it,
  // but accept a real note jump after two consecutive frames.
  float magnitudeAt(const std::vector<float>& x, float hz) const noexcept {
    if (hz <= 0.0f || hz >= srDec_ * 0.5f) return 0.0f;
    const double w = 2.0 * 3.14159265358979323846 * hz / srDec_;
    const double c = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (float v : x) {
      const double s0 = static_cast<double>(v) + c * s1 - s2;
      s2 = s1;
      s1 = s0;
    }
    return static_cast<float>(std::sqrt(std::max(
        0.0, s1 * s1 + s2 * s2 - c * s1 * s2)));
  }

  void fft(std::vector<double>& re, std::vector<double>& im) const noexcept {
    const int n = static_cast<int>(re.size());
    for (int i = 1, j = 0; i < n; ++i) {
      int bit = n >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) {
        std::swap(re[static_cast<size_t>(i)], re[static_cast<size_t>(j)]);
        std::swap(im[static_cast<size_t>(i)], im[static_cast<size_t>(j)]);
      }
    }
    for (int len = 2; len <= n; len <<= 1) {
      const double ang = -2.0 * 3.14159265358979323846 / len;
      const double wr = std::cos(ang), wi = std::sin(ang);
      for (int i = 0; i < n; i += len) {
        double cr = 1.0, ci = 0.0;
        for (int j = 0; j < len / 2; ++j) {
          const int a = i + j, b = a + len / 2;
          const double xr = re[static_cast<size_t>(b)] * cr -
                            im[static_cast<size_t>(b)] * ci;
          const double xi = re[static_cast<size_t>(b)] * ci +
                            im[static_cast<size_t>(b)] * cr;
          re[static_cast<size_t>(b)] = re[static_cast<size_t>(a)] - xr;
          im[static_cast<size_t>(b)] = im[static_cast<size_t>(a)] - xi;
          re[static_cast<size_t>(a)] += xr;
          im[static_cast<size_t>(a)] += xi;
          const double nr = cr * wr - ci * wi;
          ci = cr * wi + ci * wr;
          cr = nr;
        }
      }
    }
  }

  float midiOf(float hz) const noexcept {
    return 69.0f + 12.0f * std::log2(std::max(1.0e-6f, hz) / 440.0f);
  }

  // Magnitude at an arbitrary frequency from the current analysis FFT.
  float magAtHz(float hz) const noexcept {
    if (hz <= 20.0f || hz >= srDec_ * 0.48f) return 0.0f;
    const float bin = hz * static_cast<float>(kFftSize) / srDec_;
    const int i = static_cast<int>(bin);
    if (i < 1 || i + 2 >= kFftSize / 2) return 0.0f;
    const float frac = bin - static_cast<float>(i);
    auto mag = [&](int j) {
      const double re = fftRe_[static_cast<size_t>(j)];
      const double im = fftIm_[static_cast<size_t>(j)];
      return static_cast<float>(std::sqrt(re * re + im * im));
    };
    return mag(i) * (1.0f - frac) + mag(i + 1) * frac;
  }

  // Weighted level of the harmonics that are actually present.  Missing
  // harmonics are ignored rather than heavily penalised: a sparse signal (a
  // sine, a whistle, a clean falsetto) would otherwise be beaten by a low
  // subharmonic that happens to catch one strong harmonic.
  float harmonicScore(float f) const noexcept {
    if (fftMaxMag_ <= 1.0e-9f) return -1.0e30f;
    const float floorMag = fftMaxMag_ * 3.0e-4f;  // about -70 dB
    double sum = 0.0;
    double weightSum = 0.0;
    for (int h = 1; h <= 16; ++h) {
      const float fh = f * static_cast<float>(h);
      if (fh >= srDec_ * 0.46f || fh >= 5000.0f) break;
      const float m = magAtHz(fh);
      if (m < floorMag) continue;
      const double w = h == 1 ? 2.2
                          : (h == 2 ? 1.3 : 1.0 / std::sqrt(static_cast<double>(h)));
      sum += w * std::log(static_cast<double>(m / fftMaxMag_));
      weightSum += w;
    }
    if (weightSum <= 0.0) return -1.0e30f;
    return static_cast<float>(sum / weightSum);
  }

  float refineHarmonic(float centerHz, float semitones) const noexcept {
    const float centerMidi = midiOf(centerHz);
    float bestHz = centerHz;
    float best = harmonicScore(centerHz);
    for (float st = -semitones; st <= semitones; st += 0.02f) {
      const float f = 440.0f * std::pow(2.0f, (centerMidi + st - 69.0f) / 12.0f);
      const float sc = harmonicScore(f);
      if (sc > best) {
        best = sc;
        bestHz = f;
      }
    }
    return bestHz;
  }

  void computeFft() noexcept {
    for (int i = 0; i < kFftSize; ++i) {
      fftRe_[static_cast<size_t>(i)] =
          i < kWindow ? static_cast<double>(work_[static_cast<size_t>(i)]) *
                            fftHann_[static_cast<size_t>(i)]
                      : 0.0;
      fftIm_[static_cast<size_t>(i)] = 0.0;
    }
    fft(fftRe_, fftIm_);
    fftMaxMag_ = 0.0f;
    for (int i = 2; i < kFftSize / 2; ++i) {
      const double re = fftRe_[static_cast<size_t>(i)];
      const double im = fftIm_[static_cast<size_t>(i)];
      fftMaxMag_ = std::max(
          fftMaxMag_, static_cast<float>(std::sqrt(re * re + im * im)));
    }
  }

  float hpsFromFft() const noexcept {
    auto score = [&](int k) {
      double s = 0.0;
      for (int h = 1; h <= 5; ++h) {
        const int idx = k * h;
        if (idx >= kFftSize / 2) break;
        const double re = fftRe_[static_cast<size_t>(idx)];
        const double im = fftIm_[static_cast<size_t>(idx)];
        s += std::log(std::sqrt(re * re + im * im) + 1.0e-9);
      }
      return s;
    };
    const int kLo = std::max(
        2, static_cast<int>(std::ceil(60.0 * kFftSize / srDec_)));
    const int kHi = std::min(
        kFftSize / 10,
        static_cast<int>(std::floor(1000.0 * kFftSize / srDec_)));
    if (kHi <= kLo) return 0.0f;
    int best = kLo;
    double bestScore = -1.0e30;
    for (int k = kLo; k <= kHi; ++k) {
      const double s = score(k);
      if (s > bestScore) {
        bestScore = s;
        best = k;
      }
    }
    const double a = score(best - 1), b = score(best), c = score(best + 1);
    const double denom = a - 2.0 * b + c;
    double delta = std::fabs(denom) > 1.0e-9 ? 0.5 * (a - c) / denom : 0.0;
    delta = std::clamp(delta, -0.5, 0.5);
    return static_cast<float>((best + delta) * srDec_ / kFftSize);
  }

  // Viterbi tracker over a half-semitone frequency grid.
  //
  // Each frame has a harmonic-series score for every grid pitch.  The tracker
  // adds a continuity cost, so a one- or two-frame excursion into a harmonic,
  // a 2/3 subharmonic or a noise burst cannot move the tuning.  The chosen
  // grid pitch fixes the octave; YIN then supplies the fine, continuous pitch
  // inside that octave (or the harmonic peak is refined when YIN disagrees).
  float trackPitch(float yinHz) noexcept {
    computeFft();
    // Correct a YIN subharmonic/fifth lock against the harmonic product before
    // it becomes the tracker's prior.  This is conservative: the harmonic peak
    // has to agree with a simple ratio within about 8%.
    const float hps = hpsFromFft();
    if (hps >= 60.0f && hps <= 1000.0f) {
      static constexpr float kRatios[] = {
          1.0f, 2.0f, 3.0f, 4.0f, 5.0f,
          0.5f, 1.0f / 3.0f, 0.25f, 0.2f,
          1.5f, 2.0f / 3.0f, 4.0f / 3.0f, 0.75f, 1.25f, 0.8f};
      float best = yinHz;
      float bestErr = 1.0e9f;
      for (float ratio : kRatios) {
        const float cand = yinHz * ratio;
        if (cand < 60.0f || cand > 1000.0f) continue;
        const float e = std::fabs(std::log2(cand / hps));
        if (e < 0.08f && e < bestErr) {
          best = cand;
          bestErr = e;
        }
      }
      if (bestErr < 1.0e9f) yinHz = best;
    }
    float emission[kDpStates];
    float maxEmission = -1.0e30f;
    for (int i = 0; i < dpCount_; ++i) {
      emission[i] = harmonicScore(dpHz_[static_cast<size_t>(i)]);
      maxEmission = std::max(maxEmission, emission[i]);
    }
    // Bias the tracker towards YIN's period.  YIN can be an octave off, but
    // it is rarely several octaves off, and this stops a low subharmonic with
    // one coincidental harmonic from winning on a sparse signal.
    const float yinMidi = midiOf(yinHz);
    for (int i = 0; i < dpCount_; ++i) {
      const float midi = dpMidi_[static_cast<size_t>(i)];
      // Only an octave-level disagreement with YIN gets a prior penalty.  A
      // fifth or other interval is exactly what the harmonic series is here
      // to resolve, so those candidates must compete on their spectrum.
      const float octaves = std::fabs(midi - yinMidi) / 12.0f;
      const float octavePenalty =
          octaves > 0.85f ? 2.5f * std::round(octaves) : 0.0f;
      emission[i] = (emission[i] - maxEmission) * 4.0f - octavePenalty;
    }

    constexpr float kStayBonus = 0.25f; // prefer the previous note
    int bestState = 0;
    if (!dpValid_) {
      // Start a fresh note from the YIN/HPS estimate rather than from
      // whatever the tracker was doing during the preceding silence.
      for (int i = 0; i < dpCount_; ++i) {
        const float octaves =
            std::fabs(dpMidi_[static_cast<size_t>(i)] - yinMidi) / 12.0f;
        const float penalty =
            octaves > 0.85f ? 3.0f * std::round(octaves) : 0.0f;
        dpCur_[i] = emission[i] - penalty;
      }
    } else {
      for (int i = 0; i < dpCount_; ++i) {
        float best = -1.0e30f;
        for (int j = 0; j < dpCount_; ++j) {
          const float jump =
              std::fabs(dpMidi_[static_cast<size_t>(i)] -
                        dpMidi_[static_cast<size_t>(j)]);
          // Small steps inside a note are cheap; a real leap has a bounded
          // cost so the tracker can move to the new note in a few frames
          // instead of climbing through every semitone in between.
          float jumpCost = 1.2f * std::min(jump, 1.5f);
          if (jump > 1.5f) jumpCost += 1.5f;
          if (jump > 8.0f) jumpCost += 1.0f;
          const float c = dpPrev_[j] - jumpCost +
                          (j == dpPrevBest_ ? kStayBonus : 0.0f);
          if (c > best) best = c;
        }
        dpCur_[i] = emission[i] + best;
      }
    }
    bestState = 0;
    for (int i = 1; i < dpCount_; ++i) {
      if (dpCur_[i] > dpCur_[bestState]) bestState = i;
    }

    const float chosenHz = dpHz_[static_cast<size_t>(bestState)];
    const float chosenMidi = dpMidi_[static_cast<size_t>(bestState)];
    float fineHz = (std::fabs(yinMidi - chosenMidi) <= 1.0f)
                       ? yinHz
                       : refineHarmonic(chosenHz, 0.55f);

    // A light one-pole takes the edge off frame-to-frame fine-pitch noise
    // without removing vibrato.
    if (fineHzSmoothed_ <= 0.0f) {
      fineHzSmoothed_ = fineHz;
    } else {
      fineHzSmoothed_ += (fineHz - fineHzSmoothed_) * 0.45f;
    }

    for (int i = 0; i < dpCount_; ++i) dpPrev_[i] = dpCur_[i];
    dpPrevBest_ = bestState;
    dpValid_ = true;
    return fineHzSmoothed_;
  }

  // Spectral flatness over the vocal band.  Harmonic notes are close to
  // zero; fry screams, breath and heavy distortion are much higher.  This is
  // a classical voicing cue, independent of the learned model.
  float spectralFlatness() const noexcept {
    const int lo = std::max(2, static_cast<int>(
                                   std::ceil(100.0 * kFftSize / srDec_)));
    const int hi = std::min(kFftSize / 2 - 1, static_cast<int>(
                                                   std::floor(5000.0 * kFftSize / srDec_)));
    if (hi <= lo) return 0.0f;
    double logSum = 0.0;
    double sum = 0.0;
    int n = 0;
    for (int i = lo; i <= hi; ++i) {
      const double re = fftRe_[static_cast<size_t>(i)];
      const double im = fftIm_[static_cast<size_t>(i)];
      const double m = std::sqrt(re * re + im * im);
      logSum += std::log(m + 1.0e-12);
      sum += m;
      ++n;
    }
    const double am = sum / static_cast<double>(n);
    return am > 0.0
               ? static_cast<float>(std::exp(logSum / static_cast<double>(n)) / am)
               : 1.0f;
  }

  // Distilled CREPE-full classifier: 61 note classes (MIDI 30..90) plus
  // unvoiced.  Used to choose the octave of the control's fine pitch.
  void mlRealInfer() noexcept {
    computeFft();
    float vals[96];
    float mx = 1.0e-9f;
    for (int j = 0; j < 96; ++j) {
      const float hz = 60.0f * std::pow(5000.0f / 60.0f,
                                        static_cast<float>(j) / 95.0f);
      vals[j] = magAtHz(hz);
      mx = std::max(mx, vals[j]);
    }
    float db[96];
    float mean = 0.0f;
    for (int j = 0; j < 96; ++j) {
      db[j] = clampf((20.0f * std::log10(vals[j] / mx + 1.0e-9f) + 80.0f) / 80.0f,
                     0.0f, 1.0f);
      mean += db[j];
    }
    mean /= 96.0f;
    float sq = 0.0f;
    for (int j = 0; j < 96; ++j) sq += (db[j] - mean) * (db[j] - mean);
    const float sd = std::sqrt(sq / 96.0f) + 1.0e-6f;
    float feat[mlreal::kIn];
    for (int j = 0; j < 96; ++j) {
      feat[j] = clampf((db[j] - mean) / sd, -3.0f, 3.0f) / 3.0f;
    }
    float h1[mlreal::kH1];
    for (int j = 0; j < mlreal::kH1; ++j) {
      float v = mlreal::B1[j];
      for (int i = 0; i < mlreal::kIn; ++i) v += feat[i] * mlreal::W1[j * mlreal::kIn + i];
      h1[j] = std::max(v, 0.0f);
    }
    float h2[mlreal::kH2];
    for (int j = 0; j < mlreal::kH2; ++j) {
      float v = mlreal::B2[j];
      for (int i = 0; i < mlreal::kH1; ++i) v += h1[i] * mlreal::W2[j * mlreal::kH1 + i];
      h2[j] = std::max(v, 0.0f);
    }
    float out[mlreal::kOut];
    float m = -1.0e30f;
    for (int k = 0; k < mlreal::kOut; ++k) {
      float v = mlreal::B3[k];
      for (int j = 0; j < mlreal::kH2; ++j) v += h2[j] * mlreal::W3[k * mlreal::kH2 + j];
      out[k] = v;
      m = std::max(m, v);
    }
    float sum = 0.0f;
    for (int k = 0; k < mlreal::kOut; ++k) {
      out[k] = std::exp(out[k] - m);
      sum += out[k];
    }
    int best = 0;
    for (int k = 1; k <= 60; ++k) {
      if (out[k] > out[best]) best = k;
    }
    mlRealMidi_ = static_cast<float>(best + 30);
    mlRealConfidence_ = out[best] / (sum + 1.0e-20f);
    mlRealVoicing_ = out[61] / (sum + 1.0e-20f);
  }

  float mlOctaveTrust(float candHz) noexcept {
    if (candHz < 55.0f || candHz > 1100.0f) return 1.0f;
    computeFft();
    float vals[15];
    for (int h = 1; h <= 10; ++h) vals[h - 1] = magAtHz(candHz * h);
    vals[10] = magAtHz(candHz * 0.5f);
    vals[11] = magAtHz(candHz / 3.0f);
    vals[12] = magAtHz(candHz * 0.25f);
    vals[13] = magAtHz(candHz * 1.5f);
    vals[14] = magAtHz(candHz * 2.0f);
    float mx = 1.0e-9f;
    for (float v : vals) mx = std::max(mx, v);
    float feat[ml::kFeat] = {};
    float db[15];
    float mean = 0.0f;
    for (int i = 0; i < 15; ++i) {
      db[i] = clampf((20.0f * std::log10(vals[i] / mx + 1.0e-9f) + 60.0f) / 60.0f,
                     0.0f, 1.0f);
      mean += db[i];
    }
    mean /= 15.0f;
    float sq = 0.0f;
    for (int i = 0; i < 15; ++i) sq += (db[i] - mean) * (db[i] - mean);
    const float sd = std::sqrt(sq / 15.0f) + 1.0e-6f;
    for (int i = 0; i < 15; ++i) {
      feat[i] = clampf((db[i] - mean) / sd, -3.0f, 3.0f) / 3.0f;
    }
    float h1[ml::kHidden];
    for (int j = 0; j < ml::kHidden; ++j) {
      float v = ml::kOctB1[j];
      for (int i = 0; i < ml::kFeat; ++i) v += feat[i] * ml::kOctW1[j * ml::kFeat + i];
      h1[j] = std::max(v, 0.0f);
    }
    float out[3];
    for (int k = 0; k < 3; ++k) {
      float v = ml::kOctB2[k];
      for (int j = 0; j < ml::kHidden; ++j) v += h1[j] * ml::kOctW2[k * ml::kHidden + j];
      out[k] = v;
    }
    const float m = std::max(out[0], std::max(out[1], out[2]));
    const float e0 = std::exp(out[0] - m);
    const float e1 = std::exp(out[1] - m);
    const float e2 = std::exp(out[2] - m);
    return e1 / (e0 + e1 + e2 + 1.0e-20f);
  }

  void acceptPitch(float midi, float confidence, float octaveTrust = 1.0f,
                   bool neuralOctave = false) noexcept {
    // A weak frame may hold a note that is already close, but it must not
    // keep a wrong initial note when the detector has clearly moved.
    if (confidence < 0.30f && lastMidi_ > 0.0f) {
      active_ = true;
      updateTarget();
      return;
    }

    // A confident neural octave correction must not be median-filtered
    // against the wrong octave it is replacing.
    if (neuralOctave) {
      for (float& v : rawHist_) v = midi;
      rawHistPos_ = kPitchHist;
    }
    // Median-of-five on the raw detections: one frame that lands on a
    // harmonic or a noise burst is discarded before it can move the note.
    rawHist_[rawHistPos_ % kPitchHist] = midi;
    rawHistPos_++;
    const int histCount = std::min(rawHistPos_, kPitchHist);
    if (histCount >= 3) {
      float sorted[kPitchHist];
      std::copy(rawHist_, rawHist_ + kPitchHist, sorted);
      std::sort(sorted, sorted + kPitchHist);
      midi = sorted[kPitchHist / 2];
    }

    if (lastMidi_ > 0.0f) {
      const float diff = midi - lastMidi_;
      const float ad = std::fabs(diff);
      if (ad > 0.75f) {
        if (pendingMidi_ > 0.0f && std::fabs(midi - pendingMidi_) < 1.2f) {
          pendingCount_++;
        } else {
          pendingMidi_ = midi;
          pendingCount_ = 1;
        }
        // Large leaps need a long confirmation.  A 2/3 subharmonic or a
        // competing note in a doubled vocal usually lasts 50-100 ms.
        // Note stabiliser: even small note changes need three frames, while
        // vibrato inside a note (< 0.75 st) still follows continuously.
        const int needed = (neuralOctave && ad > 6.0f)
                               ? 2
                               : (ad > 6.0f ? 8 : (ad > 3.0f ? 6 : (ad > 1.8f ? 4 : 3)));
        if (ad > 6.0f && octaveTrust < 0.50f) {
          detectedHz_ = midiToHz(lastMidi_);
          detectedMidi_ = lastMidi_;
          confidence_ = confidence;
          active_ = true;
          updateTarget();
          return;
        }
        if (pendingCount_ < needed) {
          detectedHz_ = midiToHz(lastMidi_);
          detectedMidi_ = lastMidi_;
          confidence_ = confidence;
          active_ = true;
          updateTarget();
          return;
        }
      } else {
        pendingCount_ = 0;
        pendingMidi_ = -1.0f;
      }
    }

    unvoicedRun_ = 0;
    lastMidi_ = midi;
    detectedHz_ = midiToHz(midi);
    detectedMidi_ = midi;
    confidence_ = confidence;
    active_ = true;
    updateTarget();
    scopePublish(midi);
  }

  void analyse() noexcept {
    for (int i = 0; i < kWindow; ++i) {
      work_[static_cast<size_t>(i)] =
          analysis_[static_cast<size_t>((analysisPos_ + i) % kWindow)];
    }
    double mean = 0.0;
    for (float v : work_) mean += v;
    mean /= kWindow;
    double energy = 0.0;
    for (float& v : work_) {
      v = static_cast<float>(v - mean);
      energy += static_cast<double>(v) * v;
    }
    const float rms = static_cast<float>(std::sqrt(energy / kWindow));
    // A new note after silence needs a full analysis window before its pitch
    // is trustworthy.  Without this the partial window produces a low,
    // unrelated pitch for ~100 ms at every note onset.
    const bool newAttack = prevRms_ < 0.004f && rms > 0.008f;
    prevRms_ = rms;
    slowLevel_ = std::max(rms, slowLevel_ * 0.995f);
    if (rms < 0.0018f || (slowLevel_ > 0.01f && rms < slowLevel_ * 0.01f)) {
      markUnvoiced(0.0f);
      return;
    }
    if (newAttack) {
      onsetHold_ = 5;
      dpValid_ = false;
      fineHzSmoothed_ = -1.0f;
    }
    if (onsetHold_ > 0) {
      --onsetHold_;
      markUnvoiced(0.0f);
      return;
    }

    const int lo = std::max(2, static_cast<int>(srDec_ / 1000.0f));
    const int hi = maxLag();
    if (hi <= lo) return;

    // YIN difference function.
    corr_[0] = 0.0f;
    for (int lag = 1; lag <= hi; ++lag) {
      double sum = 0.0;
      const int n = kWindow - lag;
      for (int i = 0; i < n; ++i) {
        const double d = static_cast<double>(work_[static_cast<size_t>(i)]) -
                         static_cast<double>(work_[static_cast<size_t>(i + lag)]);
        sum += d * d;
      }
      corr_[static_cast<size_t>(lag)] = static_cast<float>(sum);
    }

    // Cumulative mean normalised difference.
    double running = 0.0;
    float best = 1.0e9f;
    int bestLag = -1;
    for (int lag = 1; lag <= hi; ++lag) {
      running += corr_[static_cast<size_t>(lag)];
      const float dp = running > 1.0e-20
                           ? static_cast<float>(corr_[static_cast<size_t>(lag)] *
                                                lag / running)
                           : 1.0f;
      corr_[static_cast<size_t>(lag)] = dp;
      if (lag >= lo && dp < best) {
        best = dp;
        bestLag = lag;
      }
    }

    // First dip below the YIN threshold, then follow it to its local minimum.
    constexpr float kYinThreshold = 0.20f;
    int peak = -1;
    for (int lag = lo + 1; lag < hi; ++lag) {
      if (corr_[static_cast<size_t>(lag)] < kYinThreshold &&
          corr_[static_cast<size_t>(lag)] <= corr_[static_cast<size_t>(lag - 1)] &&
          corr_[static_cast<size_t>(lag)] <= corr_[static_cast<size_t>(lag + 1)]) {
        int p = lag;
        while (p + 1 <= hi && corr_[static_cast<size_t>(p + 1)] < corr_[static_cast<size_t>(p)]) {
          ++p;
        }
        peak = p;
        break;
      }
    }
    if (peak < 0) {
      if (bestLag > lo && best < 0.40f) {
        peak = bestLag;
      } else {
        markUnvoiced(best < 1.0e8f ? 1.0f - best : 0.0f);
        return;
      }
    }

    float lag = static_cast<float>(peak);
    if (peak > lo && peak < hi) {
      const float a = corr_[static_cast<size_t>(peak - 1)];
      const float b = corr_[static_cast<size_t>(peak)];
      const float c = corr_[static_cast<size_t>(peak + 1)];
      const float denom = a - 2.0f * b + c;
      if (std::fabs(denom) > 1.0e-9f) {
        lag += std::clamp(0.5f * (a - c) / denom, -0.5f, 0.5f);
      }
    }
    if (lag <= 1.0f) return;
    float hz = srDec_ / lag;
    if (!std::isfinite(hz) || hz < 60.0f || hz > 1000.0f) {
      markUnvoiced(0.0f);
      return;
    }
    // Conservative octave/subharmonic correction against the harmonic
    // product, then the stable median/confirmation tracker.  The Viterbi
    // experiment was too willing to jump octaves on real, noisy vocals.
    computeFft();
    const float hps = hpsFromFft();
    if (hps >= 60.0f && hps <= 1000.0f) {
      static constexpr float kRatios[] = {
          1.0f, 2.0f, 3.0f, 4.0f, 5.0f,
          0.5f, 1.0f / 3.0f, 0.25f, 0.2f,
          1.5f, 2.0f / 3.0f, 4.0f / 3.0f, 0.75f, 1.25f, 0.8f};
      float best = hz;
      float bestErr = 1.0e9f;
      for (float ratio : kRatios) {
        const float cand = hz * ratio;
        if (cand < 60.0f || cand > 1000.0f) continue;
        const float e = std::fabs(std::log2(cand / hps));
        if (e < 0.08f && e < bestErr) {
          best = cand;
          bestErr = e;
        }
      }
      if (bestErr < 1.0e9f) hz = best;
    }
    const float yinConfidence =
        clampf(1.0f - corr_[static_cast<size_t>(peak)], 0.0f, 1.0f);
    // Frame confidence is noisy: on a clean sustained vowel YIN can report
    // 0.9, 0.47, 0.65 on consecutive hops.  Every downstream decision (dry
    // bypass, voicing, note acceptance) used to see that raw value, so the
    // shifter switched in and out every few milliseconds and produced a
    // tremolo/glitch.  Smooth it over ~35 ms first.
    {
      const float hopRate = sr_ / (128.0f * static_cast<float>(decimation_));
      const float confCoeff = timeCoeff(35.0f, hopRate);
      confSmooth_ += (yinConfidence - confSmooth_) * confCoeff;
    }
    const float yrConf = confSmooth_;
    mlRealInfer();
    // Fry/voicing gate: a noisy or distorted frame has low periodicity and
    // the learned model is uncertain.  Hold the last accepted note instead
    // of letting either detector move the tuning.  A confident frame ends
    // the hold immediately.
    const float flatness = spectralFlatness();
    lastFlatness_ = flatness;
    const bool fryFrame = yrConf < kFryConf || flatness > kFryFlat;
    // Yells, screams and heavy rasp do not have a reliable sung pitch.  Rather
    // than holding/tuning a stale note, mark the frame as unpitched and let it
    // pass through completely dry.  The display clears after a few frames so
    // the UI also says "no note" instead of showing a frozen pitch.
    fryBypass_ = fryFrame;
    if (fryFrame) {
      ++fryFrames_;
      confidence_ = yrConf;
      if (fryFrames_ <= 3 && lastMidi_ > 0.0f) {
        detectedHz_ = midiToHz(lastMidi_);
        detectedMidi_ = lastMidi_;
        active_ = true;
        scopePublish(lastMidi_);
      } else {
        detectedHz_ = 0.0f;
        detectedMidi_ = -1.0f;
        active_ = false;
        scopePublish(-1.0f);
      }
      return;
    }
    fryFrames_ = 0;
    float outHz = hz;
    // The distilled model is used only on uncertain frames.  On clean,
    // high-confidence frames the waveform tracker is more accurate than a
    // 96-bin classifier, and trusting the model there caused octave errors on
    // synthetic/instrument material.
    bool mlOctave = false;
    if (mlRealMidi_ > 0.0f) {
      const float mlHz = midiToHz(mlRealMidi_);
      const float cents = 1200.0f * std::log2(std::max(hz, 1.0f) / mlHz);
      const float mlDiff = std::fabs(mlRealMidi_ - midiOf(hz));
      if (yinConfidence < 0.70f && mlRealConfidence_ > 0.40f) {
        outHz = (std::fabs(cents) <= 100.0f) ? hz : mlHz;
      } else if (mlRealConfidence_ > 0.55f && mlDiff > 10.0f) {
        // A confident neural note more than ten semitones from YIN is a
        // subharmonic/harmonic lock, not a musical interval.  Trust the model
        // here even when YIN is confident; this is the sustained growl case.
        outHz = mlHz;
        mlOctave = true;
      }
    }
    const float midi = midiOf(outHz);
    acceptPitch(midi, yrConf, 1.0f, mlOctave);

  }

  float quantizedMidi(float midi) const noexcept {
    static constexpr bool kScales[6][12] = {
        {1,1,1,1,1,1,1,1,1,1,1,1},
        {1,0,1,0,1,1,0,1,0,1,0,1},
        {1,0,1,1,0,1,0,1,1,0,1,0},
        {1,0,1,1,0,1,0,1,1,0,0,1},
        {1,0,1,0,1,0,0,1,0,1,0,0},
        {1,0,0,1,0,1,0,1,0,0,1,0},
    };
    const int scale = std::clamp(controls_.scale, 0, 5);
    int best = static_cast<int>(std::lround(midi));
    float bestCents = 1.0e9f;
    for (int offset = -6; offset <= 6; ++offset) {
      const int candidate = static_cast<int>(std::lround(midi)) + offset;
      int pc = (candidate - controls_.key) % 12;
      if (pc < 0) pc += 12;
      if (!kScales[scale][pc]) continue;
      const float cents = std::fabs(100.0f * (midi - candidate));
      if (cents < bestCents) {
        bestCents = cents;
        best = candidate;
      }
    }
    // Note-name hysteresis: near the midpoint between two scale notes the
    // nearest note flips on vibrato, which makes the target jump.  Stay on the
    // current note until the pitch is clearly closer to another one.
    if (targetNote_ > 0.0f) {
      const float currentCents = std::fabs(100.0f * (midi - targetNote_));
      if (currentCents <= bestCents + 12.0f) {
        return targetNote_;
      }
    }
    return static_cast<float>(best);
  }

  void updateTarget() noexcept {
    if (detectedMidi_ < 0.0f) return;
    if (controls_.key != lastKey_ || controls_.scale != lastScale_) {
      lastKey_ = controls_.key;
      lastScale_ = controls_.scale;
      targetNote_ = -1.0f;
    }
    const float nearest = quantizedMidi(detectedMidi_);
    cents_ = 100.0f * (detectedMidi_ - nearest);
    float target = nearest;
    if (controls_.manual) {
      target = static_cast<float>(controls_.note);
    } else {
      targetNote_ = nearest;
      // Tolerance used to be a hard cliff: inside it the note was left
      // completely alone, outside it the full correction applied.  A singer
      // sitting near the edge (or a large Tolerance value) crossed it on every
      // vibrato cycle, so the correction jumped by tens of cents and the
      // shifter re-triggered.  Ramp the correction in over a short window
      // instead so there is no discontinuity to chatter on.
      const float tol = controls_.toleranceCents;
      if (tol > 0.0f) {
        const float err = std::fabs(cents_);
        const float ramp = std::max(6.0f, tol * 0.5f);
        const float w = clampf((err - tol) / ramp, 0.0f, 1.0f);
        target = detectedMidi_ + w * (nearest - detectedMidi_);
      }
    }
    // Transpose is deliberately *not* folded into the tuning target.  It is
    // applied after tuning in process(), so the plausibility guard below only
    // measures the tuning correction.  Folding it in made an octave transpose
    // look like a 1200-cent detection error and silently disabled correction.
    const float amount = clampf(controls_.amount / 100.0f, 0.0f, 1.0f);
    // Fry screams, heavy distortion and strong noise have weak periodicity.
    // Leave those frames dry: a low-quality pitch shift is worse than no shift.
    if (confidence_ < kDryConf) {
      target = detectedMidi_;
    }
    target = detectedMidi_ + amount * (target - detectedMidi_);
    const bool alreadyInTune = !controls_.manual &&
                               std::fabs(cents_) <= controls_.toleranceCents;
    if (alreadyInTune || smoothMidi_ < 0.0f || controls_.retuneMs <= 0.01f) {
      // A note inside the tolerance window must be left completely alone.
      // Smoothing towards its own moving pitch would keep the shifter active
      // on vibrato and make an in-tune vocal sound processed.
      smoothMidi_ = target;
    } else {
      // updateTarget() runs once per analysis hop, not per sample, so the
      // one-pole coefficient must use the hop rate rather than the audio rate.
      const float hopRate = sr_ / (128.0f * static_cast<float>(decimation_));
      const float coeff = timeCoeff(controls_.retuneMs, hopRate);
      smoothMidi_ += (target - smoothMidi_) * coeff;
    }
    targetMidi_ = target + static_cast<float>(controls_.transpose);
    correctionCents_ = 100.0f * (smoothMidi_ - detectedMidi_);
    // Glide the transpose control so moving the knob while the shifter is
    // engaged ramps instead of stepping the pitch by a whole octave.
    if (transposeSmooth_ == 0.0f && controls_.transpose == 0) {
      transposeSmooth_ = 0.0f;
    } else if (std::fabs(transposeSmooth_ - controls_.transpose) < 0.001f) {
      transposeSmooth_ = static_cast<float>(controls_.transpose);
    } else {
      transposeSmooth_ += (static_cast<float>(controls_.transpose) -
                           transposeSmooth_) * 0.45f;
    }
    pitchPeriodIn_ = sr_ / std::max(60.0f, detectedHz_);
    if (periodSmooth_ <= 0.0f) {
      periodSmooth_ = pitchPeriodIn_;
    } else {
      periodSmooth_ += (pitchPeriodIn_ - periodSmooth_) * 0.25f;
    }
  }

  float ringAt(const std::vector<float>& ring, double pos) const noexcept {
    if (pos < 0.0) return 0.0f;
    const int64_t i = static_cast<int64_t>(std::floor(pos));
    const float f = static_cast<float>(pos - static_cast<double>(i));
    return ring[static_cast<size_t>(i & (ringSize_ - 1))] * (1.0f - f) +
           ring[static_cast<size_t>((i + 1) & (ringSize_ - 1))] * f;
  }

  void scheduleGrain(float pOut) noexcept {
    if (grainCount_ >= kMaxGrains) return;
    const double outputPeriod = std::clamp(
        static_cast<double>(pOut), 8.0, static_cast<double>(latency_) / 2.0);
    const double period = std::clamp(static_cast<double>(pitchPeriodIn_),
                                     16.0, static_cast<double>(latency_) / 3.0);
    const double step = period / outputPeriod;

    // Center the grain on the dry playhead.  The grain is placed with its
    // centre at outPos + outputPeriod, so adding outputPeriod to the source
    // time keeps the wet path aligned with the dry path instead of adding an
    // unreported extra delay.
    const int64_t nominal = outPos_ - latency_ +
                            static_cast<int64_t>(std::lround(outputPeriod));
    int64_t center = nominal;

    // WSOLA-style alignment: choose the source position near the nominal
    // playhead whose overlap with the previous grain correlates best.  This
    // keeps polarity and phase continuous, which stops the overlap-add from
    // cancelling the fundamental on real voices.
    if (grainCount_ > 0) {
      const Grain& prev = grains_[static_cast<size_t>(grainCount_ - 1)];
      const int64_t prevRel = outPos_ - prev.outStart;
      if (prevRel >= 0 && prevRel < prev.len) {
        const int overlap = std::min(prev.len - static_cast<int>(prevRel),
                                     static_cast<int>(std::lround(outputPeriod)));
        const int w = std::min(overlap, std::max(16, static_cast<int>(period)));
        if (w >= 8) {
          double best = -1.0;
          int64_t bestCenter = nominal;
          const int span = std::max(4, static_cast<int>(period) / 2);
          for (int64_t c = nominal - span; c <= nominal + span; ++c) {
            if (c <= static_cast<int64_t>(period)) continue;
            double ac = 0.0, n1 = 0.0, n2 = 0.0;
            for (int j = 0; j < w; ++j) {
              const double sn = static_cast<double>(c) - period +
                                static_cast<double>(j) * step;
              const double sp = prev.srcStart +
                                static_cast<double>(prevRel + j) * prev.srcStep;
              const double a = 0.5 * (ringAt(ringL_, sn) + ringAt(ringR_, sn));
              const double b = 0.5 * (ringAt(ringL_, sp) + ringAt(ringR_, sp));
              ac += a * b;
              n1 += a * a;
              n2 += b * b;
            }
            const double cc = ac / std::sqrt(n1 * n2 + 1.0e-20);
            if (cc > best) {
              best = cc;
              bestCenter = c;
            }
          }
          // On noisy/distorted material the correlation search can latch onto
          // an arbitrary offset and the overlap-add then partly cancels.  Fall
          // back to the period-aligned nominal position when the match is weak.
          if (best >= 0.45) {
            center = bestCenter;
          }
        }
      }
    }
    Grain grain;
    grain.outStart = outPos_;
    grain.srcStart = static_cast<double>(center) - period;
    grain.len = std::max(8, static_cast<int>(std::lround(2.0 * outputPeriod)));
    grain.srcStep = static_cast<float>(step);
    grains_[static_cast<size_t>(grainCount_++)] = grain;
  }

  void scopePublish(float midi) noexcept {
    scopePitch_[static_cast<size_t>(scopeHead_)] = midi;
    scopeHead_ = (scopeHead_ + 1) % kScopeSize;
  }

public:
  void publishScope(Shared& shared) const noexcept {
    for (int i = 0; i < kScopeSize; ++i) {
      const int index = (scopeHead_ + i) % kScopeSize;
      shared.scopePitch[static_cast<size_t>(i)].store(
          scopePitch_[static_cast<size_t>(index)], std::memory_order_relaxed);
    }
    shared.scopeHead.store(scopeHead_, std::memory_order_relaxed);
  }

private:
  float sr_ = 48000.0f;
  float srDec_ = 12000.0f;
  int latency_ = 2048;
  int ringSize_ = 32768;
  int decimation_ = 4;
  hdsp::Biquad aa1_, aa2_;
  std::vector<float> ringL_, ringR_;
  std::vector<float> window_;
  std::vector<float> work_;
  std::vector<float> corr_;
  static constexpr int kFftSize = 8192;
  std::vector<double> fftRe_, fftIm_, fftHann_;
  std::vector<float> analysis_ = std::vector<float>(kWindow, 0.0f);
  int write_ = 0;
  int64_t outPos_ = 0;
  double nextGrainOut_ = 0.0;
  bool haveNextGrain_ = false;
  bool scheduled_ = false;
  std::array<Grain, kMaxGrains> grains_{};
  int grainCount_ = 0;
  int decCount_ = 0;
  int hopCount_ = 0;
  int analysisPos_ = 0;
  int analyserFilled_ = 0;
  float detectedHz_ = 0.0f;
  float detectedMidi_ = -1.0f;
  float targetMidi_ = -1.0f;
  float targetNote_ = -1.0f;
  int lastKey_ = -1;
  int lastScale_ = -1;
  float smoothMidi_ = -1.0f;
  float confidence_ = 0.0f;
  float cents_ = 0.0f;
  float correctionCents_ = 0.0f;
  float pitchPeriodIn_ = 480.0f;
  float periodSmooth_ = 0.0f;
  float shiftFade_ = 0.0f;
  float shiftFadeCoeff_ = 0.001f;
  float slowLevel_ = 0.0f;
  float prevRms_ = 0.0f;
  int onsetHold_ = 0;
  float lastMidi_ = -1.0f;
  float pendingMidi_ = -1.0f;
  int pendingCount_ = 0;
  static constexpr int kPitchHist = 5;
  static constexpr int kPitchHoldFrames = 12;
  float rawHist_[kPitchHist] = {};
  int rawHistPos_ = 0;
  static constexpr int kDpStates = 128;
  float dpHz_[kDpStates] = {};
  float dpMidi_[kDpStates] = {};
  int dpCount_ = 0;
  float dpPrev_[kDpStates] = {};
  float dpCur_[kDpStates] = {};
  int dpPrevBest_ = -1;
  bool dpValid_ = false;
  float fineHzSmoothed_ = -1.0f;
  float mlRealMidi_ = -1.0f;
  float mlRealConfidence_ = 0.0f;
  float confSmooth_ = 0.0f;
  float shiftRatio_ = 1.0f;
  float lastFlatness_ = 0.0f;
  int shiftHold_ = 0;
  int holdArm_ = 0;
  float transposeSmooth_ = 0.0f;
  bool shifting_ = false;
  float mlRealVoicing_ = 0.0f;
  int fryFrames_ = 0;
  bool fryBypass_ = false;
  std::unique_ptr<RubberBand::RubberBandLiveShifter> rb_;
  size_t rbBlock_ = 0;
  size_t rbInPos_ = 0;
  size_t rbOutPos_ = 0;
  int rbLatency_ = 0;
  int rbMaxDelay_ = 0;
  float rbScale_ = 1.0f;
  float wetDelay_ = 0.0f;
  std::vector<float> rbInL_, rbInR_, rbOutL_, rbOutR_;
  std::vector<float> wetRingL_, wetRingR_;
  float* rbInPtrs_[2] = {};
  float* rbOutPtrs_[2] = {};
  uint64_t wetWrite_ = 0;
  float fftMaxMag_ = 0.0f;
  int unvoicedRun_ = 0;
  bool active_ = false;
  Controls controls_;
  float inPeakL_ = 0.0f, inPeakR_ = 0.0f, outPeakL_ = 0.0f, outPeakR_ = 0.0f;
  float scopePitch_[kScopeSize] = {};
  int scopeHead_ = 0;
};

} // namespace tune
