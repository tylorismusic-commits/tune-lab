// Tune Lab — LV2 plugin
// SPDX-License-Identifier: GPL-3.0-or-later

#include <lv2/core/lv2.h>
#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/midi/midi.h>
#include <lv2/urid/urid.h>

#include <cmath>
#include <cstring>
#include <memory>

#include "dsp/engine.hpp"
#include "params.hpp"

namespace {

constexpr const char* kPluginUri =
    "https://github.com/tylorismusic-commits/tune-lab";

enum Port : uint32_t {
  PORT_AUDIO_IN_L = 0,
  PORT_AUDIO_IN_R = 1,
  PORT_AUDIO_OUT_L = 2,
  PORT_AUDIO_OUT_R = 3,
  PORT_FIRST_PARAM = 4,
  PORT_IN_PEAK_L = PORT_FIRST_PARAM + tune::P_COUNT,
  PORT_IN_PEAK_R,
  PORT_OUT_PEAK_L,
  PORT_OUT_PEAK_R,
  PORT_IN_PEAK,
  PORT_OUT_PEAK,
  PORT_DETECTED_HZ,
  PORT_DETECTED_MIDI,
  PORT_TARGET_MIDI,
  PORT_CENTS,
  PORT_CONFIDENCE,
  PORT_CORRECTION,
  PORT_LATENCY,
  PORT_MIDI_IN,
  PORT_COUNT
};

struct Plugin {
  float sampleRate = 48000.0f;
  tune::Shared shared;
  tune::Engine engine;
  tune::Meters meters;
  float lastPort[tune::P_COUNT] = {};
  bool portsSeen = false;
  float* params[tune::P_COUNT] = {};
  float* audioInL = nullptr;
  float* audioInR = nullptr;
  float* audioOutL = nullptr;
  float* audioOutR = nullptr;
  float* inPeakL = nullptr;
  float* inPeakR = nullptr;
  float* outPeakL = nullptr;
  float* outPeakR = nullptr;
  float* inPeak = nullptr;
  float* outPeak = nullptr;
  float* detectedHz = nullptr;
  float* detectedMidi = nullptr;
  float* targetMidi = nullptr;
  float* cents = nullptr;
  float* confidence = nullptr;
  float* correction = nullptr;
  float* latency = nullptr;
  const LV2_Atom_Sequence* midiIn = nullptr;
  const LV2_URID_Map* map = nullptr;
  LV2_URID midiEventType = 0;
};

LV2_Handle instantiate(const LV2_Descriptor*, double rate, const char*,
                       const LV2_Feature* const* features) {
  auto* p = new Plugin();
  p->sampleRate = static_cast<float>(rate);
  for (const LV2_Feature* const* f = features; f && *f; ++f) {
    if (!std::strcmp((*f)->URI, LV2_URID__map) && (*f)->data) {
      p->map = static_cast<const LV2_URID_Map*>(static_cast<const void*>((*f)->data));
    }
  }
  if (p->map) {
    p->midiEventType = p->map->map(p->map->handle,
                                   "http://lv2plug.in/ns/ext/midi#MidiEvent");
  }
  p->engine.prepare(p->sampleRate);
  p->engine.setControls(tune::controlsFrom(p->shared));
  return p;
}

void connectPort(LV2_Handle handle, uint32_t port, void* data) {
  auto* p = static_cast<Plugin*>(handle);
  switch (port) {
    case PORT_AUDIO_IN_L: p->audioInL = static_cast<float*>(data); break;
    case PORT_AUDIO_IN_R: p->audioInR = static_cast<float*>(data); break;
    case PORT_AUDIO_OUT_L: p->audioOutL = static_cast<float*>(data); break;
    case PORT_AUDIO_OUT_R: p->audioOutR = static_cast<float*>(data); break;
    case PORT_IN_PEAK_L: p->inPeakL = static_cast<float*>(data); break;
    case PORT_IN_PEAK_R: p->inPeakR = static_cast<float*>(data); break;
    case PORT_OUT_PEAK_L: p->outPeakL = static_cast<float*>(data); break;
    case PORT_OUT_PEAK_R: p->outPeakR = static_cast<float*>(data); break;
    case PORT_IN_PEAK: p->inPeak = static_cast<float*>(data); break;
    case PORT_OUT_PEAK: p->outPeak = static_cast<float*>(data); break;
    case PORT_DETECTED_HZ: p->detectedHz = static_cast<float*>(data); break;
    case PORT_DETECTED_MIDI: p->detectedMidi = static_cast<float*>(data); break;
    case PORT_TARGET_MIDI: p->targetMidi = static_cast<float*>(data); break;
    case PORT_CENTS: p->cents = static_cast<float*>(data); break;
    case PORT_CONFIDENCE: p->confidence = static_cast<float*>(data); break;
    case PORT_CORRECTION: p->correction = static_cast<float*>(data); break;
    case PORT_LATENCY: p->latency = static_cast<float*>(data); break;
    case PORT_MIDI_IN:
      p->midiIn = static_cast<const LV2_Atom_Sequence*>(data);
      break;
    default:
      if (port >= PORT_FIRST_PARAM && port < PORT_FIRST_PARAM + tune::P_COUNT) {
        p->params[port - PORT_FIRST_PARAM] = static_cast<float*>(data);
      }
      break;
  }
}

void activate(LV2_Handle handle) {
  auto* p = static_cast<Plugin*>(handle);
  p->engine.reset();
  p->engine.setControls(tune::controlsFrom(p->shared));
}

void deactivate(LV2_Handle) {}

void run(LV2_Handle handle, uint32_t frames) {
  auto* p = static_cast<Plugin*>(handle);
  if (!p->audioInL || !p->audioOutL) return;
  if (!p->audioInR) p->audioInR = p->audioInL;
  if (!p->audioOutR) p->audioOutR = p->audioOutL;
  for (uint32_t i = 0; i < tune::P_COUNT; ++i) {
    float* v = p->params[i];
    if (!v) continue;
    if (!p->portsSeen || *v != p->lastPort[i]) {
      p->shared.setFromHost(i, static_cast<double>(*v));
      p->lastPort[i] = *v;
    }
  }
  p->portsSeen = true;

  if (p->midiIn && p->midiEventType) {
    LV2_ATOM_SEQUENCE_FOREACH(p->midiIn, ev) {
      if (!ev || ev->body.type != p->midiEventType || ev->body.size < 3) continue;
      const uint8_t* msg = reinterpret_cast<const uint8_t*>(ev + 1);
      if ((msg[0] & 0xf0) == 0x90 && msg[2] > 0 &&
          p->shared.get(tune::P_MIDI_NOTE) > 0.5) {
        p->shared.set(tune::P_NOTE, static_cast<double>(msg[1] & 0x7f));
        p->shared.set(tune::P_MANUAL, 1.0);
      }
    }
  }

  p->engine.setControls(tune::controlsFrom(p->shared));
  if (p->audioOutL != p->audioInL) {
    std::memcpy(p->audioOutL, p->audioInL, frames * sizeof(float));
  }
  if (p->audioOutR != p->audioInR) {
    std::memcpy(p->audioOutR, p->audioInR, frames * sizeof(float));
  }
  p->engine.process(p->audioOutL, p->audioOutR, static_cast<int>(frames), p->meters);
  if (p->inPeakL) *p->inPeakL = p->meters.inPeakLDb;
  if (p->inPeakR) *p->inPeakR = p->meters.inPeakRDb;
  if (p->outPeakL) *p->outPeakL = p->meters.outPeakLDb;
  if (p->outPeakR) *p->outPeakR = p->meters.outPeakRDb;
  if (p->inPeak) *p->inPeak = p->meters.inPeakDb;
  if (p->outPeak) *p->outPeak = p->meters.outPeakDb;
  if (p->detectedHz) *p->detectedHz = p->meters.detectedHz;
  if (p->detectedMidi) *p->detectedMidi = p->meters.detectedMidi;
  if (p->targetMidi) *p->targetMidi = p->meters.targetMidi;
  if (p->cents) *p->cents = p->meters.cents;
  if (p->confidence) *p->confidence = p->meters.confidence;
  if (p->correction) *p->correction = p->meters.correctionCents;
  if (p->latency) *p->latency = static_cast<float>(p->engine.latencySamples());
  p->shared.inPeakLDb.store(p->meters.inPeakLDb);
  p->shared.inPeakRDb.store(p->meters.inPeakRDb);
  p->shared.outPeakLDb.store(p->meters.outPeakLDb);
  p->shared.outPeakRDb.store(p->meters.outPeakRDb);
  p->shared.inPeakDb.store(p->meters.inPeakDb);
  p->shared.outPeakDb.store(p->meters.outPeakDb);
  p->shared.detectedMidi.store(p->meters.detectedMidi);
  p->shared.targetMidi.store(p->meters.targetMidi);
  p->shared.cents.store(p->meters.cents);
  p->shared.confidence.store(p->meters.confidence);
  p->shared.correctionCents.store(p->meters.correctionCents);
  p->shared.note.store(p->meters.note);
  p->shared.unpitched.store(p->meters.unpitched ? 1 : 0);
  p->engine.publishScope(p->shared);
}

void cleanup(LV2_Handle handle) { delete static_cast<Plugin*>(handle); }

const void* extensionData(const char*) { return nullptr; }

const LV2_Descriptor kDescriptor = {kPluginUri, instantiate, connectPort,
                                    activate, run, deactivate, cleanup,
                                    extensionData};

} // namespace

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t index) {
  return index == 0 ? &kDescriptor : nullptr;
}
