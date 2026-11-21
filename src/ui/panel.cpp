// Tune Lab — panel
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui/panel.hpp"

#include "presets.hpp"
#include "value_text.hpp"

#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>

namespace tune {

namespace {

struct Rgb { double r, g, b; };
const Rgb kText{0.93, 0.91, 0.87};
const Rgb kDim{0.62, 0.58, 0.53};
const Rgb kAccent{0.96, 0.63, 0.23};
const Rgb kGreen{0.40, 0.86, 0.47};
const Rgb kAmber{0.98, 0.76, 0.25};
const Rgb kEdge{0.32, 0.28, 0.24};
constexpr double kPi = 3.14159265358979323846;

double clamp01(double v) { return std::min(std::max(v, 0.0), 1.0); }
void setRgb(cairo_t* cr, Rgb c, double a = 1.0) { cairo_set_source_rgba(cr, c.r, c.g, c.b, a); }
Rgb mix(Rgb a, Rgb b, double t) { return {a.r+(b.r-a.r)*t, a.g+(b.g-a.g)*t, a.b+(b.b-a.b)*t}; }

void roundRect(cairo_t* cr, double x, double y, double w, double h, double r) {
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + w - r, y + r, r, -kPi / 2, 0);
  cairo_arc(cr, x + w - r, y + h - r, r, 0, kPi / 2);
  cairo_arc(cr, x + r, y + h - r, r, kPi / 2, kPi);
  cairo_arc(cr, x + r, y + r, r, kPi, 3 * kPi / 2);
  cairo_close_path(cr);
}

double knobAngle(double f) { return (135.0 + 270.0 * f) * kPi / 180.0; }

double nowMs() {
  return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

constexpr double kPresetX = 72.0;
constexpr double kPresetY = 14.0;
constexpr double kPresetW = 330.0;
constexpr double kPresetH = 36.0;
constexpr double kListY = 56.0;
constexpr double kListRow = 22.0;
constexpr int kListVisible = 17;
constexpr double kListFooterH = 62.0;
constexpr double kDropdownRowH = 24.0;

std::string noteName(float midi) {
  if (midi < 0.0f) return "—";
  static const char* names[12] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
  const int n = static_cast<int>(std::lround(midi));
  const int pc = n % 12;
  const int oct = n / 12 - 1;
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%s%d", names[(pc + 12) % 12], oct);
  return buf;
}

} // namespace

int Panel::presetCount(const PanelState& state) const {
  return tune::presetCount() + static_cast<int>(state.userPresets.size());
}

const char* Panel::presetName(const PanelState& state, int index) const {
  if (index >= 0 && index < tune::presetCount()) return factoryPresets()[index].name;
  const int user = index - tune::presetCount();
  if (user >= 0 && user < static_cast<int>(state.userPresets.size()))
    return state.userPresets[static_cast<size_t>(user)].name.c_str();
  return "Init";
}

const char* Panel::presetCategory(const PanelState& state, int index) const {
  (void)state;
  if (index >= 0 && index < tune::presetCount()) return factoryPresets()[index].category;
  return "User";
}

std::vector<int> Panel::presetOrder(const PanelState& state) const {
  std::vector<int> order;
  for (int i = 0; i < tune::presetCount(); ++i) order.push_back(i);
  for (int i = 0; i < static_cast<int>(state.userPresets.size()); ++i)
    order.push_back(tune::presetCount() + i);
  return order;
}

Panel::Panel() {
  PanelState dummy;
  reloadUserPresets(dummy);
}
Panel::~Panel() {
  if (grain_) cairo_surface_destroy(grain_);
  if (font_ && font_ != fallbackFont_) cairo_font_face_destroy(font_);
  if (fallbackFont_) cairo_font_face_destroy(fallbackFont_);
  if (ftFace_) FT_Done_Face(static_cast<FT_Face>(ftFace_));
  if (ft_) FT_Done_FreeType(static_cast<FT_Library>(ft_));
}

void Panel::loadFont(const std::string& dir) {
  if (ft_) return;
  std::string path = dir;
  if (!path.empty() && path.back() != '/') path += '/';
  path += "Jost-ExtraBold.ttf";
  FT_Library lib = nullptr;
  if (FT_Init_FreeType(&lib) != 0) return;
  FT_Face face = nullptr;
  if (FT_New_Face(lib, path.c_str(), 0, &face) != 0) { FT_Done_FreeType(lib); return; }
  cairo_font_face_t* font = cairo_ft_font_face_create_for_ft_face(face, 0);
  if (cairo_font_face_status(font) != CAIRO_STATUS_SUCCESS) {
    cairo_font_face_destroy(font); FT_Done_Face(face); FT_Done_FreeType(lib); return;
  }
  if (font_ && font_ != fallbackFont_) cairo_font_face_destroy(font_);
  ft_ = lib; ftFace_ = face; font_ = font;
}

void Panel::text(cairo_t* cr, const char* s, double x, double y, double size,
                 int align, double r, double g, double b) const {
  cairo_set_font_face(cr, font_);
  cairo_set_font_size(cr, size);
  cairo_set_source_rgb(cr, r, g, b);
  cairo_text_extents_t e;
  cairo_text_extents(cr, s, &e);
  double tx = x;
  if (align == 1) tx = x - e.width * 0.5 - e.x_bearing;
  if (align == 2) tx = x - e.width - e.x_bearing;
  cairo_move_to(cr, tx, y);
  cairo_show_text(cr, s);
}

void Panel::layout(const Shared& shared, const PanelState& state) {
  (void)shared; (void)state;
  widgets_.clear();
  auto knob = [&](uint32_t p, double x, double y, double r, const char* label) {
    Widget w; w.kind = Kind::Knob; w.param = p; w.x = x; w.y = y; w.r = r;
    w.label = label; widgets_.push_back(w);
  };
  auto pill = [&](uint32_t p, double x, double y, double w, double h,
                  const char* label, Kind kind = Kind::Toggle) {
    Widget b; b.kind = kind; b.param = p; b.x = x; b.y = y; b.w = w; b.h = h;
    b.label = label; widgets_.push_back(b);
  };
  auto cycle = [&](uint32_t p, double x, double y, double w, double h) {
    Widget b; b.kind = Kind::Cycle; b.param = p; b.x = x; b.y = y; b.w = w; b.h = h;
    widgets_.push_back(b);
  };

  Widget power; power.kind = Kind::Power; power.param = P_POWER; power.x = 32;
  power.y = 34; power.r = 14; widgets_.push_back(power);

  pill(P_MANUAL, 72, 96, 90, 30, "LIVE", Kind::Button);
  widgets_.back().value = 0.0;
  pill(P_MANUAL, 170, 96, 100, 30, "MANUAL", Kind::Button);
  widgets_.back().value = 1.0;
  pill(P_CORRECT, 288, 96, 92, 30, "CORRECT");
  // MIDI note control is opt-in; otherwise any note on the track would drag
  // the plug-in into Manual.
  pill(P_MIDI_NOTE, 388, 96, 54, 30, "MIDI", Kind::Toggle);
  cycle(P_KEY, 450, 96, 120, 30);
  cycle(P_SCALE, 580, 96, 150, 30);

  knob(P_AMOUNT, 790, 210, 38, "AMOUNT");
  knob(P_RETUNE, 920, 210, 34, "RETUNE");
  knob(P_TOLERANCE, 790, 330, 32, "TOLERANCE");
  knob(P_MIX, 920, 330, 32, "MIX");
  knob(P_TRANSPOSE, 790, 450, 28, "TRANSPOSE");
  knob(P_OUTPUT, 920, 450, 28, "OUTPUT");

  for (int i = 0; i < 49; ++i) {
    Widget k; k.kind = Kind::Key; k.param = P_NOTE; k.value = 36 + i;
    k.x = 44 + i * 12.6; k.y = 540; k.w = 12.6; k.h = 52; widgets_.push_back(k);
  }
}

bool Panel::hitWidget(const Widget& w, double x, double y) const {
  if (w.kind == Kind::Knob || w.kind == Kind::Power) {
    const double dx = x - w.x, dy = y - w.y;
    return dx * dx + dy * dy <= w.r * w.r * 1.5;
  }
  return x >= w.x && x <= w.x + w.w && y >= w.y && y <= w.y + w.h;
}

double Panel::presetResetValue(const PanelState& state, uint32_t param) const {
  if (state.presetIndex >= 0 && state.presetIndex < tune::presetCount())
    return factoryPresets()[state.presetIndex].values[param];
  const int user = state.presetIndex - tune::presetCount();
  if (user >= 0 && user < static_cast<int>(state.userPresets.size())) {
    const auto& v = state.userPresets[static_cast<size_t>(user)].values;
    if (param < v.size()) return v[param];
  }
  return kParamSpecs[param].def;
}

bool Panel::pointerDown(Shared& shared, PanelState& state, double x, double y,
                        bool fine) {
  (void)fine;
  if (dropdownParam_ != 0) {
    double rx = 0, ry = 0, rw = 0, rh = 0;
    int count = 0;
    if (dropdownRect(rx, ry, rw, rh, count) && x >= rx && x <= rx + rw &&
        y >= ry && y <= ry + rh) {
      const int index = static_cast<int>((y - ry - 4.0) / kDropdownRowH);
      if (index >= 0 && index < count) {
        const ParamSpec& s = kParamSpecs[dropdownParam_];
        shared.set(dropdownParam_, s.min + index);
        state.presetDirty = true;
      }
    }
    dropdownParam_ = 0;
    return true;
  }
  hoverX_ = x;
  hoverY_ = y;
  if (state.savePreset) { state.savePreset = false; state.presetText.clear(); }
  else if (state.renamePreset) { state.renamePreset = false; state.presetText.clear(); }
  else if (editing_) { commitTextEntry(shared, state); editing_ = false; editText_.clear(); }
  if (handlePresetClick(shared, state, x, y)) return true;
  if (x >= 760 && x <= 846 && y >= 16 && y <= 46) {
    state.savePreset = true;
    state.presetText = state.presetIndex >= 0 ? presetName(state, state.presetIndex) : "My Tune";
    state.presetTextFresh = true;
    state.presetOpen = 0;
    return true;
  }

  for (const Widget& w : widgets_) {
    if (!hitWidget(w, x, y)) continue;
    if (w.kind == Kind::Power) {
      shared.set(P_POWER, shared.get(P_POWER) > 0.5 ? 0.0 : 1.0);
      state.presetDirty = true; return true;
    }
    if (w.kind == Kind::Toggle) {
      shared.set(w.param, shared.get(w.param) > 0.5 ? 0.0 : 1.0);
      state.presetDirty = true; return true;
    }
    if (w.kind == Kind::Button) {
      shared.set(w.param, w.value);
      state.presetDirty = true; return true;
    }
    if (w.kind == Kind::Cycle) {
      // Open a card listing every option instead of cycling one step at a time.
      dropdownParam_ = dropdownParam_ == w.param ? 0 : w.param;
      hoverX_ = x;
      hoverY_ = y;
      return true;
    }
    if (w.kind == Kind::Key) {
      shared.set(P_NOTE, w.value);
      if (shared.get(P_MANUAL) < 0.5) shared.set(P_MANUAL, 1.0);
      state.presetDirty = true; return true;
    }
    if (w.kind == Kind::Knob) {
      if (lastClickParam_ == static_cast<int>(w.param) &&
          nowMs() - lastClickTime_ < kDoubleClickMs) {
        shared.set(w.param, presetResetValue(state, w.param));
        state.presetDirty = true; lastClickParam_ = -1; return true;
      }
      lastClickParam_ = static_cast<int>(w.param);
      lastClickTime_ = nowMs();
      dragParam_ = static_cast<int>(w.param);
      dragSteps_ = w.steps;
      dragStartY_ = y;
      dragStartValue_ = shared.get(w.param);
      return true;
    }
  }
  return false;
}

bool Panel::pointerMove(Shared& shared, PanelState& state, double x, double y,
                        bool fine) {
  (void)state;
  hoverX_ = x;
  hoverY_ = y;
  if (dragParam_ < 0) return false;
  const uint32_t p = static_cast<uint32_t>(dragParam_);
  const ParamSpec& s = kParamSpecs[p];
  const double per = s.stepped ? 1.0 / 18.0 : (s.max - s.min) / (fine ? 800.0 : 200.0);
  double v = dragStartValue_ + (dragStartY_ - y) * per;
  if (dragSteps_ > 1) v = std::round(v * (dragSteps_ - 1)) / (dragSteps_ - 1);
  shared.set(p, v);
  state.presetDirty = true;
  return true;
}

void Panel::pointerUp() { dragParam_ = -1; }

bool Panel::wheel(Shared& shared, PanelState& state, double x, double y, double dy) {
  if (state.presetOpen) {
    const int count = presetCount(state);
    const int maxScroll = std::max(0, count - kListVisible);
    state.presetScroll = std::clamp(state.presetScroll - (dy > 0 ? 1 : -1), 0, maxScroll);
    return true;
  }
  for (const Widget& w : widgets_) {
    if (w.kind != Kind::Knob || !hitWidget(w, x, y)) continue;
    const ParamSpec& s = kParamSpecs[w.param];
    const double step = s.stepped ? 1.0 : (s.max - s.min) * 0.01;
    shared.set(w.param, shared.get(w.param) - dy * step);
    state.presetDirty = true;
    return true;
  }
  return false;
}

void Panel::tick(const Shared& shared, PanelState& state) const {
  state.inLevelL = shared.inPeakLDb.load();
  state.inLevelR = shared.inPeakRDb.load();
  state.outLevelL = shared.outPeakLDb.load();
  state.outLevelR = shared.outPeakRDb.load();
  state.detectedMidi = shared.detectedMidi.load();
  state.targetMidi = shared.targetMidi.load();
  state.cents = shared.cents.load();
  state.confidence = shared.confidence.load();
  state.correctionCents = shared.correctionCents.load();
  state.active = shared.note.load() >= 0 &&
                 shared.confidence.load() > 0.55f;
  state.unpitched = shared.unpitched.load() != 0;
  state.pitchHead = shared.scopeHead.load();
  for (int i = 0; i < kScopeSize; ++i)
    state.pitchHistory[i] = shared.scopePitch[i].load();
}

void Panel::draw(cairo_t* cr, Shared& shared, const PanelState& state) {
  layout(shared, state);
  cairo_set_source_rgb(cr, 0.060, 0.055, 0.050);
  cairo_paint(cr);
  drawHeader(cr, shared, state);
  drawBody(cr, shared, state);
  for (const Widget& w : widgets_) drawWidget(cr, w, shared, state);
  if (state.presetOpen) drawPresetList(cr, shared, state);
  drawDropdown(cr, shared);
  if (state.savePreset || state.renamePreset) {
    roundRect(cr, 300, 96, 440, 44, 5);
    setRgb(cr, {0.03,0.035,0.04}, 0.98); cairo_fill(cr);
    setRgb(cr, kAccent, 0.9); cairo_set_line_width(cr, 1.2);
    roundRect(cr, 300.5, 96.5, 439, 43, 5); cairo_stroke(cr);
    text(cr, state.savePreset ? "SAVE PRESET" : "RENAME PRESET", 316, 112, 8, 0, kDim.r, kDim.g, kDim.b);
    text(cr, (state.presetText + "|").c_str(), 316, 132, 14, 0, kText.r, kText.g, kText.b);
  }
  if (editing_) drawTextEntry(cr, shared);
  text(cr, "TUNE LAB  ·  FORMANT + ML TUNER", 520, 622, 10.5, 1,
       kText.r, kText.g, kText.b);
}

void Panel::drawHeader(cairo_t* cr, const Shared& shared,
                       const PanelState& state) const {
  cairo_set_source_rgb(cr, 0.10, 0.09, 0.08);
  cairo_rectangle(cr, 0, 0, kPanelWidth, 64);
  cairo_fill(cr);
  setRgb(cr, kEdge, 0.7);
  cairo_set_line_width(cr, 1);
  cairo_move_to(cr, 0, 63.5); cairo_line_to(cr, kPanelWidth, 63.5); cairo_stroke(cr);
  text(cr, "TUNE LAB", 520, 40, 22, 1, kText.r, kText.g, kText.b);
  drawPresetBar(cr, shared, state);
  roundRect(cr, 760, 16, 86, 30, 4);
  setRgb(cr, {0.22, 0.19, 0.16}); cairo_fill(cr);
  text(cr, "SAVE", 803, 36, 9, 1, kText.r, kText.g, kText.b);
}

void Panel::drawBody(cairo_t* cr, const Shared& shared,
                     const PanelState& state) const {
  roundRect(cr, 16, 78, 1008, 520, 6);
  setRgb(cr, {0.085, 0.080, 0.075}); cairo_fill(cr);
  setRgb(cr, kEdge, 0.7); cairo_set_line_width(cr, 1);
  roundRect(cr, 16.5, 78.5, 1007, 519, 6); cairo_stroke(cr);

  drawPitchDisplay(cr, shared, state);
  drawKeyboard(cr, shared, state);
  drawLevelMeter(cr, 990, 100, 18, 250, state.inLevelL, state.inLevelR, -60, 0, true);
  text(cr, "IN", 999, 370, 8, 1, kDim.r, kDim.g, kDim.b);
  drawLevelMeter(cr, 990, 390, 18, 170, state.outLevelL, state.outLevelR, -60, 3, true);
  text(cr, "OUT", 999, 580, 8, 1, kDim.r, kDim.g, kDim.b);
  const bool amountOff = shared.get(P_AMOUNT) <= 0.5;
  const char* status = amountOff ? "AMOUNT 0  ·  DRY"
                       : state.unpitched ? "UNTUNED  ·  NO STABLE PITCH"
                       : (state.active ? "TRACKING" : "WAITING FOR VOICE");
  const Rgb statusColor =
      amountOff ? kAmber : (state.unpitched ? kAmber : (state.active ? kGreen : kDim));
  text(cr, status, 360, 608, 9, 1, statusColor.r, statusColor.g, statusColor.b);
}

void Panel::drawPitchDisplay(cairo_t* cr, const Shared& shared,
                             const PanelState& state) const {
  (void)shared;
  const double x = 36, y = 150, w = 700, h = 370;
  roundRect(cr, x, y, w, h, 4);
  cairo_set_source_rgba(cr, 0.020, 0.024, 0.024, 0.98); cairo_fill(cr);
  setRgb(cr, kEdge, 0.5); cairo_set_line_width(cr, 1);
  roundRect(cr, x + 0.5, y + 0.5, w - 1, h - 1, 4); cairo_stroke(cr);

  const double left = x + 12, right = x + w - 12;
  const double top = y + 20, bottom = y + h - 44;
  const int lowNote = 36, highNote = 84;
  auto midiY = [&](double midi) {
    return bottom - (midi - lowNote) / (highNote - lowNote) * (bottom - top);
  };
  for (int n = lowNote; n <= highNote; ++n) {
    const int pc = n % 12;
    const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    setRgb(cr, black ? Rgb{0.05,0.055,0.06} : Rgb{0.11,0.115,0.12}, black ? 0.55 : 0.35);
    cairo_set_line_width(cr, n % 12 == 0 ? 1.0 : 0.6);
    cairo_move_to(cr, left, midiY(n)); cairo_line_to(cr, right, midiY(n)); cairo_stroke(cr);
    if (n % 12 == 0) {
      char buf[16]; std::snprintf(buf, sizeof(buf), "C%d", n / 12 - 1);
      text(cr, buf, left - 4, midiY(n) + 3, 7, 2, kDim.r, kDim.g, kDim.b);
    }
  }

  if (state.targetMidi > 0.0f) {
    setRgb(cr, kAccent, 0.20);
    const double yy = midiY(state.targetMidi);
    cairo_rectangle(cr, left, yy - 3, right - left, 6); cairo_fill(cr);
  }

  cairo_new_path(cr);
  bool first = true;
  for (int i = 0; i < kScopeSize; ++i) {
    // publishScope() already writes the history oldest-to-newest.
    const float midi = state.pitchHistory[i];
    if (midi < lowNote || midi > highNote) { first = true; continue; }
    const double px = left + (right - left) * i / (kScopeSize - 1);
    const double py = midiY(midi);
    if (first) { cairo_move_to(cr, px, py); first = false; }
    else cairo_line_to(cr, px, py);
  }
  setRgb(cr, kGreen, 0.95); cairo_set_line_width(cr, 1.6); cairo_stroke(cr);

  if (state.targetMidi > 0.0f) {
    const double tx = left + (right - left) * 0.98;
    const double ty = midiY(state.targetMidi);
    setRgb(cr, kAccent, 0.95);
    cairo_arc(cr, tx, ty, 5, 0, 2 * kPi); cairo_fill(cr);
  }

  const std::string detected = noteName(state.detectedMidi);
  const std::string target = noteName(state.targetMidi);
  roundRect(cr, x + 10, y + 10, 230, 92, 3);
  cairo_set_source_rgba(cr, 0.015, 0.018, 0.018, 0.72); cairo_fill(cr);
  roundRect(cr, right - 190, y + 10, 180, 72, 3);
  cairo_set_source_rgba(cr, 0.015, 0.018, 0.018, 0.72); cairo_fill(cr);
  text(cr, "DETECTED", x + 24, y + 28, 8, 0, kDim.r, kDim.g, kDim.b);
  text(cr, detected.c_str(), x + 24, y + 72, 46, 0, 0.94, 0.94, 0.90);
  text(cr, "TARGET", right - 176, y + 28, 8, 0, kDim.r, kDim.g, kDim.b);
  text(cr, target.c_str(), right - 176, y + 66, 30, 0, kAccent.r, kAccent.g, kAccent.b);
  char info[64];
  std::snprintf(info, sizeof(info), "%+.1f ct   ·   conf %.2f   ·   shift %+.1f ct",
                state.cents, state.confidence, state.correctionCents);
  text(cr, state.active ? info
              : (state.unpitched ? "Yell / scream  ·  left dry"
                                 : "Play a sustained note"),
       x + 24, y + 92, 9, 0, kDim.r, kDim.g, kDim.b);

  const double keyY = y + h - 30;
  text(cr, "C2", left, keyY, 7, 0, kDim.r, kDim.g, kDim.b);
  text(cr, "C6", right, keyY, 7, 2, kDim.r, kDim.g, kDim.b);
}

void Panel::drawKeyboard(cairo_t* cr, const Shared& shared,
                         const PanelState& state) const {
  (void)shared;
  const double x = 44, y = 540, w = 610, h = 52;
  static const int blackPc[5] = {1, 3, 6, 8, 10};
  for (int i = 0; i < 49; ++i) {
    const int note = 36 + i;
    const int pc = note % 12;
    const bool black = std::find(std::begin(blackPc), std::end(blackPc), pc) != std::end(blackPc);
    const double kx = x + i * (w / 49.0);
    roundRect(cr, kx + 0.5, y, w / 49.0 - 1, h, 2);
    setRgb(cr, {0.78, 0.76, 0.70}); cairo_fill(cr);
    setRgb(cr, kEdge, 0.5); cairo_set_line_width(cr, 0.7); cairo_stroke(cr);
    if (black) {
      roundRect(cr, kx + (w / 49.0) * 0.18, y, (w / 49.0) * 0.64, h * 0.62, 2);
      setRgb(cr, {0.07, 0.07, 0.08}); cairo_fill(cr);
    }
  }

  // Highlight the note the shifter is actually aiming at: the held note in
  // manual mode, or the detected target in live mode.
  const bool manual = shared.get(P_MANUAL) > 0.5;
  const double lit = manual ? shared.get(P_NOTE)
                            : (state.targetMidi > 0.0f
                                   ? static_cast<double>(state.targetMidi)
                                   : shared.get(P_NOTE));
  const int litNote = static_cast<int>(std::lround(lit)) - 36;
  if (litNote >= 0 && litNote < 49) {
    const double kx = x + litNote * (w / 49.0);
    const int pc = (litNote + 36) % 12;
    const bool black = std::find(std::begin(blackPc), std::end(blackPc), pc) !=
                       std::end(blackPc);
    if (black) {
      roundRect(cr, kx + (w / 49.0) * 0.18, y, (w / 49.0) * 0.64, h * 0.62, 2);
      setRgb(cr, kAccent, 0.92); cairo_fill(cr);
    } else {
      roundRect(cr, kx + 1.5, y + 1.5, w / 49.0 - 3, h - 3, 2);
      setRgb(cr, kAccent, 0.86); cairo_fill(cr);
    }
  }
  text(cr, "TARGET NOTE", x, y - 8, 8, 0, kDim.r, kDim.g, kDim.b);
  // Status dot first, then the note name: the dot used to sit at a fixed x
  // and collided with two-character names (C#4, A#3) when the note was sharp.
  double labelX = x + w + 10;
  if (state.targetMidi > 0) {
    cairo_arc(cr, x + w + 15, y + 24, 4, 0, 2 * kPi);
    setRgb(cr, state.active ? kGreen : kDim); cairo_fill(cr);
    labelX = x + w + 27;
  }
  text(cr, state.targetMidi > 0 ? noteName(state.targetMidi).c_str() : "—",
       labelX, y + 30, 18, 0, kAccent.r, kAccent.g, kAccent.b);
}

void Panel::drawLevelMeter(cairo_t* cr, double x, double y, double w, double h,
                           double dbL, double dbR, double minDb, double maxDb,
                           bool labelsRight) const {
  roundRect(cr, x, y, w, h, 2); setRgb(cr, {0.03,0.035,0.035}); cairo_fill(cr);
  const double half = (w - 6) * 0.5;
  for (int ch = 0; ch < 2; ++ch) {
    const double db = ch == 0 ? dbL : dbR;
    const double f = clamp01((db - minDb) / (maxDb - minDb));
    const double bx = x + 2 + ch * (half + 2);
    roundRect(cr, bx, y + 3, half, h - 6, 1);
    setRgb(cr, mix({0.03,0.035,0.035}, kGreen, 0.15)); cairo_fill(cr);
    setRgb(cr, f > 0.9 ? Rgb{0.95,0.28,0.20} : kGreen, 0.9);
    cairo_rectangle(cr, bx, y + 3 + (h - 6) * (1 - f), half, (h - 6) * f); cairo_fill(cr);
  }
  (void)labelsRight;
}


const Panel::Widget* Panel::findCycleWidget(uint32_t param) const {
  for (const Widget& w : widgets_) {
    if (w.param == param && w.kind == Kind::Cycle) return &w;
  }
  return nullptr;
}

bool Panel::dropdownRect(double& rx, double& ry, double& rw, double& rh,
                         int& count) const {
  const Widget* w = findCycleWidget(dropdownParam_);
  if (!w) return false;
  const ParamSpec& s = kParamSpecs[dropdownParam_];
  count = std::max(1, s.labels.count);
  rw = dropdownParam_ == P_KEY ? 104.0 : 168.0;
  rh = count * kDropdownRowH + 8.0;
  rx = std::clamp(w->x, 8.0, kPanelWidth - rw - 8.0);
  ry = w->y + w->h + 6.0;
  if (ry + rh > kPanelHeight - 8.0) ry = std::max(8.0, w->y - rh - 6.0);
  return true;
}

void Panel::drawDropdown(cairo_t* cr, const Shared& shared) const {
  if (dropdownParam_ == 0) return;
  double rx = 0, ry = 0, rw = 0, rh = 0;
  int count = 0;
  if (!dropdownRect(rx, ry, rw, rh, count)) return;
  const ParamSpec& s = kParamSpecs[dropdownParam_];
  const int current =
      static_cast<int>(std::lround(shared.get(dropdownParam_) - s.min));

  roundRect(cr, rx + 2, ry + 3, rw, rh, 5);
  cairo_set_source_rgba(cr, 0, 0, 0, 0.45); cairo_fill(cr);
  roundRect(cr, rx, ry, rw, rh, 5);
  setRgb(cr, {0.055, 0.050, 0.045}); cairo_fill(cr);
  setRgb(cr, kAccent, 0.65); cairo_set_line_width(cr, 1);
  roundRect(cr, rx + 0.5, ry + 0.5, rw - 1, rh - 1, 5); cairo_stroke(cr);

  for (int i = 0; i < count; ++i) {
    const double ix = rx + 4, iy = ry + 4 + i * kDropdownRowH;
    const double iw = rw - 8, ih = kDropdownRowH;
    const bool hover = hoverX_ >= ix && hoverX_ <= ix + iw &&
                       hoverY_ >= iy && hoverY_ <= iy + ih;
    if (i == current || hover) {
      roundRect(cr, ix, iy + 1, iw, ih - 2, 3);
      if (i == current) {
        setRgb(cr, kAccent, 0.20); cairo_fill(cr);
      } else {
        setRgb(cr, {0.16, 0.145, 0.125}); cairo_fill(cr);
      }
    }
    const Rgb col = i == current ? kAccent : kText;
    text(cr, s.labels.names[i], ix + 9, iy + 16, 11, 0, col.r, col.g, col.b);
  }
}

void Panel::drawWidget(cairo_t* cr, const Widget& w, const Shared& shared,
                       const PanelState& state) const {
  (void)state;
  switch (w.kind) {
    case Kind::Power: {
      const bool on = shared.get(P_POWER) > 0.5;
      cairo_arc(cr, w.x, w.y, w.r, 0, 2 * kPi); setRgb(cr, {0.10,0.09,0.08}); cairo_fill(cr);
      cairo_arc(cr, w.x, w.y, w.r - 2, 0, 2 * kPi);
      setRgb(cr, on ? kGreen : Rgb{0.4,0.4,0.4}); cairo_set_line_width(cr, 2); cairo_stroke(cr);
      break;
    }
    case Kind::Knob: drawKnob(cr, w, shared, shared.get(w.param)); break;
    case Kind::Toggle: drawPill(cr, w, shared.get(w.param) > 0.5); break;
    case Kind::Button: {
      const bool manual = w.param == P_MANUAL && w.label[0] == 'M';
      const bool active = manual ? shared.get(P_MANUAL) > 0.5
                                 : (w.param == P_MANUAL && shared.get(P_MANUAL) <= 0.5);
      drawPill(cr, w, active);
      break;
    }
    case Kind::Choice: drawPill(cr, w, shared.get(w.param) > 0.5); break;
    case Kind::Cycle: {
      const ParamSpec& s = kParamSpecs[w.param];
      const int n = std::max(1, s.labels.count);
      const int v = std::clamp(static_cast<int>(std::lround(shared.get(w.param) - s.min)), 0, n - 1);
      Widget copy = w; copy.label = s.labels.names[v]; drawPill(cr, copy, true);
      break;
    }
    case Kind::Key: {
      (void)shared;
      break;
    }
  }
}

void Panel::drawKnob(cairo_t* cr, const Widget& w, const Shared& shared, double value) const {
  const double cx = w.x, cy = w.y, r = w.r;
  const ParamSpec& s = kParamSpecs[w.param];
  const double span = s.max - s.min;
  const double f = clamp01(span > 0 ? (value - s.min) / span : 0);
  const double a = knobAngle(f);
  setRgb(cr, kDim, 0.5); cairo_set_line_width(cr, 1);
  for (int i = 0; i <= 10; ++i) {
    const double aa = knobAngle(i / 10.0);
    cairo_move_to(cr, cx + std::cos(aa) * r * 1.10, cy + std::sin(aa) * r * 1.10);
    cairo_line_to(cr, cx + std::cos(aa) * r * 1.20, cy + std::sin(aa) * r * 1.20);
    cairo_stroke(cr);
  }
  cairo_arc(cr, cx, cy, r, 0, 2 * kPi); setRgb(cr, {0.16,0.14,0.12}); cairo_fill(cr);
  cairo_arc(cr, cx, cy, r * 0.82, 0, 2 * kPi); setRgb(cr, {0.30,0.27,0.23}); cairo_fill(cr);
  cairo_set_line_width(cr, 2.2); setRgb(cr, kAccent);
  cairo_arc(cr, cx, cy, r + 2, knobAngle(0), a); cairo_stroke(cr);
  cairo_set_line_width(cr, 2.4); setRgb(cr, {0.08,0.07,0.06});
  cairo_move_to(cr, cx + std::cos(a) * r * 0.2, cy + std::sin(a) * r * 0.2);
  cairo_line_to(cr, cx + std::cos(a) * r * 0.65, cy + std::sin(a) * r * 0.65);
  cairo_stroke(cr);
  text(cr, w.label, cx, cy - r - 18, 9, 1, kText.r, kText.g, kText.b);
  const std::string val = formatParamValue(shared, w.param, value);
  text(cr, val.c_str(), cx, cy + r + 16, 8.5, 1, kAccent.r, kAccent.g, kAccent.b);
}

void Panel::drawPill(cairo_t* cr, const Widget& w, bool on) const {
  roundRect(cr, w.x, w.y, w.w, w.h, 4);
  setRgb(cr, on ? kAccent : Rgb{0.20,0.17,0.14}); cairo_fill(cr);
  setRgb(cr, {0,0,0}, 0.3); cairo_set_line_width(cr, 1);
  roundRect(cr, w.x + 0.5, w.y + 0.5, w.w - 1, w.h - 1, 4); cairo_stroke(cr);
  text(cr, w.label, w.x + w.w * 0.5, w.y + w.h * 0.5 + 3.5, 8.5, 1,
       on ? 0.10 : kText.r, on ? 0.08 : kText.g, on ? 0.05 : kText.b);
}

void Panel::drawPresetBar(cairo_t* cr, const Shared& shared,
                          const PanelState& state) const {
  (void)shared;
  roundRect(cr, kPresetX, kPresetY, kPresetW, kPresetH, 4);
  setRgb(cr, {0.18,0.16,0.14}); cairo_fill(cr);
  setRgb(cr, kEdge, 0.8); cairo_set_line_width(cr, 1);
  roundRect(cr, kPresetX + 0.5, kPresetY + 0.5, kPresetW - 1, kPresetH - 1, 4); cairo_stroke(cr);
  text(cr, "<", kPresetX + 18, kPresetY + 23, 14, 1, kText.r, kText.g, kText.b);
  text(cr, ">", kPresetX + kPresetW - 18, kPresetY + 23, 14, 1, kText.r, kText.g, kText.b);
  char label[96];
  if (state.presetIndex >= 0 && state.presetIndex < presetCount(state))
    std::snprintf(label, sizeof(label), "%s%s", presetName(state, state.presetIndex),
                  state.presetDirty ? " *" : "");
  else
    std::snprintf(label, sizeof(label), "Init%s", state.presetDirty ? " *" : "");
  text(cr, label, kPresetX + kPresetW * 0.5, kPresetY + 23, 12, 1, kText.r, kText.g, kText.b);
}

void Panel::drawPresetList(cairo_t* cr, const Shared& shared,
                           const PanelState& state) const {
  (void)shared;
  const int count = presetCount(state);
  const int rows = std::min(kListVisible, std::max(1, count));
  const int maxScroll = std::max(0, count - rows);
  const int scroll = std::clamp(state.presetScroll, 0, maxScroll);
  const double h = rows * kListRow + 86;
  roundRect(cr, kPresetX, kListY, kPresetW, h, 5);
  setRgb(cr, {0.08,0.07,0.06}); cairo_fill(cr);
  setRgb(cr, kAccent, 0.8); cairo_set_line_width(cr, 1.2);
  roundRect(cr, kPresetX + 0.5, kListY + 0.5, kPresetW - 1, h - 1, 5); cairo_stroke(cr);
  text(cr, "PRESETS", kPresetX + 14, kListY + 20, 11, 0, kText.r, kText.g, kText.b);
  for (int row = 0; row < rows; ++row) {
    const int index = scroll + row;
    if (index >= count) break;
    const int actual = presetOrder(state)[static_cast<size_t>(index)];
    const double y = kListY + 36 + row * kListRow;
    if (actual == state.presetIndex) {
      setRgb(cr, kAccent, 0.22);
      cairo_rectangle(cr, kPresetX + 6, y, kPresetW - 12, kListRow - 1); cairo_fill(cr);
    }
    text(cr, presetName(state, actual), kPresetX + 14, y + 13, 8.5, 0,
         actual == state.presetIndex ? kAccent.r : kText.r,
         actual == state.presetIndex ? kAccent.g : kText.g,
         actual == state.presetIndex ? kAccent.b : kText.b);
    text(cr, presetCategory(state, actual), kPresetX + kPresetW - 14, y + 13, 6.5, 2, kDim.r, kDim.g, kDim.b);
  }
  const double footer = kListY + 36 + rows * kListRow + 8;
  roundRect(cr, kPresetX + kPresetW - 84, footer, 70, 24, 4);
  setRgb(cr, {0.20,0.17,0.14}); cairo_fill(cr);
  text(cr, "CLOSE", kPresetX + kPresetW - 49, footer + 16, 8, 1, kText.r, kText.g, kText.b);
}

bool Panel::handlePresetClick(Shared& shared, PanelState& state, double x,
                              double y) {
  if (state.savePreset || state.renamePreset || editing_) return false;
  if (state.presetOpen && x >= kPresetX && x <= kPresetX + kPresetW &&
      y >= kListY && y <= kListY + kListVisible * kListRow + 86) {
    const int count = presetCount(state);
    const int rows = std::min(kListVisible, std::max(1, count));
    if (y >= kListY + 36 && y < kListY + 36 + rows * kListRow) {
      const int index = state.presetScroll + static_cast<int>((y - kListY - 36) / kListRow);
      if (index >= 0 && index < count) {
        applyPreset(shared, state, presetOrder(state)[static_cast<size_t>(index)]);
        state.presetOpen = 0;
      }
      return true;
    }
    if (x >= kPresetX + kPresetW - 84 && x <= kPresetX + kPresetW - 14 &&
        y >= kListY + 36 + rows * kListRow + 8) {
      state.presetOpen = 0;
      return true;
    }
    return true;
  }
  if (y >= kPresetY && y <= kPresetY + kPresetH) {
    if (x >= kPresetX && x <= kPresetX + 36) {
      const int count = presetCount(state);
      applyPreset(shared, state, state.presetIndex <= 0 ? 0 : state.presetIndex - 1);
      (void)count;
      return true;
    }
    if (x >= kPresetX + kPresetW - 36 && x <= kPresetX + kPresetW) {
      applyPreset(shared, state, std::min(presetCount(state) - 1, state.presetIndex + 1));
      return true;
    }
    if (x > kPresetX + 36 && x < kPresetX + kPresetW - 36) {
      state.presetOpen = state.presetOpen ? 0 : 1;
      state.presetScroll = 0;
      return true;
    }
  }
  return false;
}

void Panel::applyPreset(Shared& shared, PanelState& state, int index) const {
  if (index < 0 || index >= presetCount(state)) return;
  if (index < tune::presetCount()) {
    for (uint32_t i = 0; i < P_COUNT; ++i) shared.set(i, factoryPresets()[index].values[i]);
  } else {
    const auto& values = state.userPresets[static_cast<size_t>(index - tune::presetCount())].values;
    for (uint32_t i = 0; i < P_COUNT && i < values.size(); ++i) shared.set(i, values[i]);
  }
  state.presetIndex = index;
  state.presetDirty = false;
  state.presetOpen = 0;
}

void Panel::reloadUserPresets(PanelState& state) {
  state.userPresets = loadUserPresets(userPresetDir());
}

void Panel::rescanUserPresets(PanelState& state) { reloadUserPresets(state); }

void Panel::setPresetNotice(PanelState& state, const std::string& text) const {
  state.presetNotice = text;
  state.presetNoticeUntil = nowMs() + 2500.0;
}

void Panel::duplicatePreset(Shared& shared, PanelState& state) {
  const std::string base = state.presetIndex >= 0 ? presetName(state, state.presetIndex) : "Preset";
  const std::string name = uniquePresetName(userPresetDir(), base + " copy");
  std::vector<double> values;
  for (uint32_t i = 0; i < P_COUNT; ++i) values.push_back(shared.get(i));
  if (saveUserPreset(userPresetDir(), name, shared)) {
    reloadUserPresets(state);
    for (int i = 0; i < static_cast<int>(state.userPresets.size()); ++i)
      if (state.userPresets[static_cast<size_t>(i)].name == name) state.presetIndex = tune::presetCount() + i;
  }
}

void Panel::exportPreset(const Shared& shared, PanelState& state) const { (void)shared; (void)state; }
bool Panel::importPresetFile(Shared& shared, PanelState& state, const std::string& path) {
  (void)shared; (void)state; (void)path; return false;
}
bool Panel::importDroppedFile(Shared& shared, PanelState& state, const std::string& path) {
  return importPresetFile(shared, state, path);
}

bool Panel::commitPresetName(Shared& shared, PanelState& state) {
  if (!state.savePreset && !state.renamePreset) return false;
  const std::string name = sanitizePresetName(state.presetText);
  if (name.empty()) return false;
  bool ok = false;
  if (state.renamePreset && state.presetIndex >= tune::presetCount()) {
    ok = renameUserPreset(userPresetDir(), presetName(state, state.presetIndex), name, state.userPresets[static_cast<size_t>(state.presetIndex - tune::presetCount())].values);
  } else {
    ok = saveUserPreset(userPresetDir(), name, shared);
  }
  if (ok) {
    reloadUserPresets(state);
    for (int i = 0; i < static_cast<int>(state.userPresets.size()); ++i)
      if (state.userPresets[static_cast<size_t>(i)].name == name) state.presetIndex = tune::presetCount() + i;
  }
  state.savePreset = false; state.renamePreset = false; state.presetText.clear();
  return ok;
}

void Panel::beginTextEntry(Shared& shared, PanelState& state, double x, double y) {
  (void)shared; (void)state;
  for (const Widget& w : widgets_) {
    if (!hitWidget(w, x, y) || w.kind != Kind::Knob) continue;
    editing_ = true; editParam_ = w.param; editText_.clear();
    editBoxX_ = std::clamp(x + 16.0, 4.0, kPanelWidth - kEditW - 4.0);
    editBoxY_ = std::max(50.0, y - kEditH - 14.0);
    return;
  }
}

bool Panel::hitTextEntry(double x, double y) const {
  return editing_ && x >= editBoxX_ && x <= editBoxX_ + kEditW && y >= editBoxY_ && y <= editBoxY_ + kEditH;
}

bool Panel::textKey(Shared& shared, PanelState& state, int key, char ch) {
  if (dropdownParam_ != 0) {
    if (key == kTextEscape) { dropdownParam_ = 0; return true; }
    return true;
  }
  if (state.savePreset || state.renamePreset) {
    if (key == kTextEnter) return commitPresetName(shared, state);
    if (key == kTextEscape) { state.savePreset = false; state.renamePreset = false; state.presetText.clear(); return true; }
    if (key == kTextBackspace) { if (!state.presetText.empty()) state.presetText.pop_back(); return true; }
    if (ch >= 32 && ch < 127) { if (state.presetText.size() < 60) state.presetText.push_back(ch); }
    return true;
  }
  if (!editing_) return false;
  if (key == kTextEnter) { commitTextEntry(shared, state); editing_ = false; editText_.clear(); return true; }
  if (key == kTextEscape) { editing_ = false; editText_.clear(); return true; }
  if (key == kTextBackspace) { if (!editText_.empty()) editText_.pop_back(); return true; }
  if (ch >= 32 && ch < 127 && editText_.size() < 16) editText_.push_back(ch);
  return true;
}

bool Panel::commitTextEntry(Shared& shared, PanelState& state) {
  if (!editing_ || editText_.empty()) return false;
  double value = 0.0;
  if (!parseParamValue(shared, editParam_, editText_, &value)) return false;
  shared.set(editParam_, value);
  state.presetDirty = true;
  state.editParam = -1;
  editing_ = false;
  editText_.clear();
  return true;
}

void Panel::drawTextEntry(cairo_t* cr, const Shared& shared) const {
  if (!editing_) return;
  const std::string current = formatParamValue(shared, editParam_, shared.get(editParam_));
  const std::string shown = (editText_.empty() ? current : editText_) + "|";
  roundRect(cr, editBoxX_, editBoxY_, kEditW, kEditH, 4);
  setRgb(cr, {0.035,0.04,0.05}, 0.98); cairo_fill(cr);
  setRgb(cr, kAccent, 0.9); cairo_set_line_width(cr, 1.2);
  roundRect(cr, editBoxX_ + 0.5, editBoxY_ + 0.5, kEditW - 1, kEditH - 1, 4); cairo_stroke(cr);
  text(cr, kParamSpecs[editParam_].name, editBoxX_ + 8, editBoxY_ + 12, 8, 0, kDim.r, kDim.g, kDim.b);
  text(cr, shown.c_str(), editBoxX_ + 8, editBoxY_ + 26, 10.5, 0, kText.r, kText.g, kText.b);
}

std::vector<Panel::WidgetRect> Panel::widgetRects() const {
  std::vector<WidgetRect> out;
  for (const Widget& w : widgets_) {
    WidgetRect r; r.param = w.param; r.label = w.label;
    r.knob = w.kind == Kind::Knob; r.toggle = w.kind == Kind::Toggle;
    if (w.kind == Kind::Knob || w.kind == Kind::Power) {
      r.x = w.x - w.r; r.y = w.y - w.r; r.w = w.r * 2; r.h = w.r * 2;
    } else { r.x = w.x; r.y = w.y; r.w = w.w; r.h = w.h; }
    out.push_back(r);
  }
  return out;
}

} // namespace tune
