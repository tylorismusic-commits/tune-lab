// Tune Lab — REAPER TCP/MCP embedded mini display
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A short, wide live strip for the REAPER track panel: power, key/scale,
// detected note and tuning/correction meters, CORRECT, and the four core
// macros (Amount, Retune, Tolerance, Mix).  It shares Tune Lab's palette,
// pill/knob language and Jost ExtraBold font.  Double-clicking anywhere opens
// the full editor.  A compact vertical fallback keeps MCP slots usable.
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <cairo.h>
#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include "clap/embedded_layout.hpp"
#include "clap/reaper_embed.hpp"
#include "params.hpp"
#include "value_text.hpp"

namespace tune {
namespace embed_detail {

struct Rgb {
  double r = 0.0, g = 0.0, b = 0.0;
};

// Tune Lab main-panel palette (src/ui/panel.cpp).
inline Rgb textCol() { return {0.93, 0.91, 0.87}; }
inline Rgb dimCol() { return {0.62, 0.58, 0.53}; }
inline Rgb accentCol() { return {0.96, 0.63, 0.23}; }
inline Rgb greenCol() { return {0.40, 0.86, 0.47}; }
inline Rgb amberCol() { return {0.98, 0.76, 0.25}; }
inline Rgb edgeCol() { return {0.32, 0.28, 0.24}; }

inline Rgb mix(Rgb a, Rgb b, double t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
          a.b + (b.b - a.b) * t};
}

inline void setRgb(cairo_t* cr, Rgb c, double a = 1.0) {
  cairo_set_source_rgba(cr, c.r, c.g, c.b, a);
}

inline double clamp01(double v) { return std::max(0.0, std::min(1.0, v)); }

inline double clampRange(double v, double lo, double hi) {
  return std::max(lo, std::min(v, hi));
}

inline void roundRect(cairo_t* cr, double x, double y, double w, double h,
                      double r) {
  constexpr double kPi = 3.14159265358979323846;
  const double rr = std::max(0.0, std::min(r, std::min(w, h) * 0.5));
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + w - rr, y + rr, rr, -kPi / 2, 0);
  cairo_arc(cr, x + w - rr, y + h - rr, rr, 0, kPi / 2);
  cairo_arc(cr, x + rr, y + h - rr, rr, kPi / 2, kPi);
  cairo_arc(cr, x + rr, y + rr, rr, kPi, 3 * kPi / 2);
  cairo_close_path(cr);
}

inline double knobAngle(double f) {
  constexpr double kPi = 3.14159265358979323846;
  return (135.0 + 270.0 * f) * kPi / 180.0;
}

// Tune Lab's value formatting, shared with the host parameter display.
inline std::string formatEmbeddedValue(const Shared& shared, uint32_t param,
                                       double value) {
  return formatParamValue(shared, param, value);
}

inline std::string noteName(float midi) {
  if (midi < 0.0f) return "—";
  static const char* names[12] = {"C",  "C#", "D",  "D#", "E",  "F",
                                  "F#", "G",  "G#", "A",  "A#", "B"};
  const int n = static_cast<int>(std::lround(midi));
  const int pc = ((n % 12) + 12) % 12;
  const int oct = n / 12 - 1;
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%s%d", names[pc], oct);
  return buf;
}

inline std::string shortScaleName(const std::string& full) {
  if (full == "Chromatic") return "CHROM";
  if (full == "Major") return "MAJ";
  if (full == "Minor") return "MIN";
  if (full == "Harmonic Minor") return "HARM MIN";
  if (full == "Pentatonic Major") return "PENT MAJ";
  if (full == "Pentatonic Minor") return "PENT MIN";
  return full;
}

inline std::string pillDisplayText(uint32_t param, const Shared& shared) {
  if (param == P_KEY) {
    return "KEY " + formatParamValue(shared, P_KEY, shared.get(P_KEY));
  }
  if (param == P_SCALE) {
    return "SCALE " + shortScaleName(
                          formatParamValue(shared, P_SCALE,
                                           shared.get(P_SCALE)));
  }
  if (param == P_CORRECT) return "CORRECT";
  return "";
}

struct StatusInfo {
  std::string text;
  Rgb color;
};

inline StatusInfo embedStatus(const Shared& shared, bool active, bool unpitched) {
  if (shared.get(P_POWER) <= 0.5) return {"OFF", dimCol()};
  if (shared.get(P_AMOUNT) <= 0.5) return {"DRY", amberCol()};
  if (unpitched) return {"UNTUNED", amberCol()};
  if (active) return {"TRACKING", greenCol()};
  return {"WAITING", dimCol()};
}

inline double textWidth(cairo_t* cr, cairo_font_face_t* font,
                        const std::string& s, double size) {
  if (!cr || !font || s.empty()) return 0.0;
  cairo_set_font_face(cr, font);
  cairo_set_font_size(cr, size);
  cairo_text_extents_t ext;
  cairo_text_extents(cr, s.c_str(), &ext);
  return ext.width;
}

inline double fitTextSize(cairo_t* cr, cairo_font_face_t* font,
                          const std::string& s, double maxW, double start,
                          double minSize) {
  if (!cr || !font || s.empty()) return start;
  double size = std::max(start, minSize);
  cairo_set_font_face(cr, font);
  while (size > minSize) {
    cairo_set_font_size(cr, size);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, s.c_str(), &ext);
    if (ext.width <= maxW) break;
    size -= 0.25;
  }
  return std::max(size, minSize);
}

} // namespace embed_detail

using embed::Cell;
using embed::Kind;
using embed::Layout;
using embed::Rect;
using embed_detail::Rgb;
using embed_detail::formatEmbeddedValue;
using embed_detail::roundRect;
using embed_detail::setRgb;

class EmbeddedPanel {
public:
  EmbeddedPanel() = default;
  ~EmbeddedPanel() { releaseFont(); }
  EmbeddedPanel(const EmbeddedPanel&) = delete;
  EmbeddedPanel& operator=(const EmbeddedPanel&) = delete;

  void setResourceDir(std::string dir) { resourceDir_ = std::move(dir); }

  bool consumeOpenUi() {
    const bool v = openRequested_;
    openRequested_ = false;
    return v;
  }

  const Layout& layout() const { return cellsLayout_; }
  bool vertical() const { return cellsLayout_.vertical; }

  void reset() {
    cellsLayout_ = Layout{};
    viewW_ = 0.0;
    viewH_ = 0.0;
    dragParam_ = -1;
    dragCell_ = -1;
    openRequested_ = false;
    lastDownValid_ = false;
    cachedValues_.fill(0.0);
    cacheValid_ = false;
  }

  reaper::INT_PTR handle(Shared& shared, int msg, void* p1, void* p2) {
    switch (msg) {
      case reaper::WM_IS_SUPPORTED:
        return 1;
      case reaper::WM_NOBORDER:
        return 1;
      case reaper::WM_CREATE:
        ensureFont();
        return 0;
      case reaper::WM_DESTROY:
        reset();
        releaseFont();
        return 0;
      case reaper::WM_HITTEST:
        return 0;
      case reaper::WM_GETMINMAXINFO:
        return sizeHints(p2);
      case reaper::WM_PAINT:
        return paint(shared, p1, p2);
      case reaper::WM_SETCURSOR:
        return 0;
      default:
        break;
    }
    if (msg >= reaper::WM_MOUSEMOVE && msg <= reaper::WM_MOUSEWHEEL) {
      return mouse(shared, msg, p2);
    }
    return 0;
  }

private:
  // REAPER checks flags & 15: 1 = TCP (wide horizontal strip), 2 = MCP
  // (narrow vertical fallback).  Aspect is 16.16 fixed point width/height.
  reaper::INT_PTR sizeHints(void* p2) const {
    auto* hints = static_cast<reaper::SizeHints*>(p2);
    if (!hints) return 0;
    const int context = hints->flags & 15;
    if (context == 1) { // TCP: short, wide mini display
      hints->preferred_aspect = 8 * 65536;  // 8:1
      hints->minimum_aspect = 4 * 65536;    // 4:1
      hints->min_width = 220;
      hints->min_height = 56;
      hints->max_width = 1800;
      hints->max_height = 220;
    } else if (context == 2) { // MCP: compact vertical fallback
      hints->preferred_aspect = 21845;      // 1:3
      hints->minimum_aspect = 13107;        // 1:5
      hints->min_width = 90;
      hints->min_height = 140;
      hints->max_width = 420;
      hints->max_height = 1800;
    } else {
      hints->preferred_aspect = 8 * 65536;
      hints->minimum_aspect = 4 * 65536;
      hints->min_width = 120;
      hints->min_height = 80;
      hints->max_width = 1800;
      hints->max_height = 1800;
    }
    return 1;
  }

  void ensureFont() {
    if (font_) return;
    fallbackFont_ = cairo_toy_font_face_create(
        "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    font_ = fallbackFont_;
    FT_Library lib = nullptr;
    if (FT_Init_FreeType(&lib) != 0) return;
    FT_Face face = nullptr;
    const std::string path = resourceDir_ + "/Jost-ExtraBold.ttf";
    if (FT_New_Face(lib, path.c_str(), 0, &face) != 0) {
      FT_Done_FreeType(lib);
      return;
    }
    cairo_font_face_t* cf = cairo_ft_font_face_create_for_ft_face(face, 0);
    if (!cf || cairo_font_face_status(cf) != CAIRO_STATUS_SUCCESS) {
      if (cf) cairo_font_face_destroy(cf);
      FT_Done_Face(face);
      FT_Done_FreeType(lib);
      return;
    }
    ft_ = lib;
    ftFace_ = face;
    font_ = cf;
  }

  void releaseFont() {
    if (font_ && font_ != fallbackFont_) cairo_font_face_destroy(font_);
    if (fallbackFont_) cairo_font_face_destroy(fallbackFont_);
    font_ = nullptr;
    fallbackFont_ = nullptr;
    if (ftFace_) {
      FT_Done_Face(static_cast<FT_Face>(ftFace_));
      ftFace_ = nullptr;
    }
    if (ft_) {
      FT_Done_FreeType(static_cast<FT_Library>(ft_));
      ft_ = nullptr;
    }
  }

  void text(cairo_t* cr, const std::string& s, double x, double y, double size,
            int align, Rgb col) {
    if (!font_ || s.empty() || size <= 0.0) return;
    cairo_set_font_face(cr, font_);
    cairo_set_font_size(cr, size);
    cairo_text_extents_t ext;
    cairo_text_extents(cr, s.c_str(), &ext);
    double tx = x;
    if (align == 1) {
      tx -= ext.width * 0.5 + ext.x_bearing;
    } else if (align == 2) {
      tx -= ext.width + ext.x_bearing;
    }
    cairo_matrix_t m;
    cairo_get_matrix(cr, &m);
    if (m.xx != 0.0 && m.yy != 0.0) {
      const double devX = std::round(m.xx * tx + m.x0);
      const double devY = std::round(m.yy * y + m.y0);
      tx = (devX - m.x0) / m.xx;
      y = (devY - m.y0) / m.yy;
    }
    setRgb(cr, col);
    cairo_move_to(cr, tx, y);
    cairo_show_text(cr, s.c_str());
  }

  double fit(const std::string& s, double maxW, double start, double minSize) {
    // Uses the scratch surface set up for the current paint pass.
    return embed_detail::fitTextSize(measureCr_, font_, s, maxW, start,
                                     minSize);
  }

  void syncView(double W, double H) {
    if (viewW_ == W && viewH_ == H && cellsLayout_.width == W &&
        cellsLayout_.height == H) {
      return;
    }
    viewW_ = W;
    viewH_ = H;
    cellsLayout_ = embed::buildLayout(W, H);
    dragParam_ = -1;
    dragCell_ = -1;
    cacheValid_ = false;
  }

  void tick(const Shared& shared) {
    inL_ = shared.inPeakLDb.load(std::memory_order_relaxed);
    inR_ = shared.inPeakRDb.load(std::memory_order_relaxed);
    outL_ = shared.outPeakLDb.load(std::memory_order_relaxed);
    outR_ = shared.outPeakRDb.load(std::memory_order_relaxed);
    inPeak_ = shared.inPeakDb.load(std::memory_order_relaxed);
    outPeak_ = shared.outPeakDb.load(std::memory_order_relaxed);
    detectedHz_ = shared.detectedHz.load(std::memory_order_relaxed);
    detectedMidi_ = shared.detectedMidi.load(std::memory_order_relaxed);
    targetMidi_ = shared.targetMidi.load(std::memory_order_relaxed);
    cents_ = shared.cents.load(std::memory_order_relaxed);
    confidence_ = shared.confidence.load(std::memory_order_relaxed);
    correctionCents_ =
        shared.correctionCents.load(std::memory_order_relaxed);
    note_ = shared.note.load(std::memory_order_relaxed);
    unpitched_ = shared.unpitched.load(std::memory_order_relaxed) != 0;
    active_ = note_ >= 0 && confidence_ > 0.55f;
  }

  bool unchanged(const Shared& shared) const {
    for (uint32_t p = 0; p < P_COUNT; ++p) {
      if (shared.get(p) != cachedValues_[p]) return false;
    }
    return inL_ == cachedInL_ && inR_ == cachedInR_ && outL_ == cachedOutL_ &&
           outR_ == cachedOutR_ && inPeak_ == cachedInPeak_ &&
           outPeak_ == cachedOutPeak_ && detectedHz_ == cachedDetectedHz_ &&
           detectedMidi_ == cachedDetectedMidi_ &&
           targetMidi_ == cachedTargetMidi_ && cents_ == cachedCents_ &&
           confidence_ == cachedConfidence_ &&
           correctionCents_ == cachedCorrectionCents_ &&
           note_ == cachedNote_ && unpitched_ == cachedUnpitched_ &&
           active_ == cachedActive_;
  }

  void remember(const Shared& shared) {
    for (uint32_t p = 0; p < P_COUNT; ++p) cachedValues_[p] = shared.get(p);
    cachedInL_ = inL_;
    cachedInR_ = inR_;
    cachedOutL_ = outL_;
    cachedOutR_ = outR_;
    cachedInPeak_ = inPeak_;
    cachedOutPeak_ = outPeak_;
    cachedDetectedHz_ = detectedHz_;
    cachedDetectedMidi_ = detectedMidi_;
    cachedTargetMidi_ = targetMidi_;
    cachedCents_ = cents_;
    cachedConfidence_ = confidence_;
    cachedCorrectionCents_ = correctionCents_;
    cachedNote_ = note_;
    cachedUnpitched_ = unpitched_;
    cachedActive_ = active_;
    cacheValid_ = true;
  }

  reaper::INT_PTR paint(Shared& shared, void* p1, void* p2) {
    auto* bitmap = static_cast<reaper::IBitmap*>(p1);
    auto* info = static_cast<reaper::DrawInfo*>(p2);
    if (!bitmap || !info) return 0;
    const int bw = bitmap->getWidth();
    const int bh = bitmap->getHeight();
    if (bw <= 0 || bh <= 0) return 0;
    ensureFont();
    syncView(static_cast<double>(bw), static_cast<double>(bh));
    tick(shared);
    const bool optional = (info->flags & reaper::kDrawInfoPaintOptional) != 0;
    if (optional && cacheValid_ && unchanged(shared)) return 0;

    std::vector<uint32_t> pixels(static_cast<size_t>(bw) * bh, 0xff000000u);
    cairo_surface_t* surface = cairo_image_surface_create_for_data(
        reinterpret_cast<unsigned char*>(pixels.data()), CAIRO_FORMAT_ARGB32,
        bw, bh, bw * 4);
    if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
      if (surface) cairo_surface_destroy(surface);
      return 0;
    }
    cairo_t* cr = cairo_create(surface);
    if (!cr) {
      cairo_surface_destroy(surface);
      return 0;
    }
    measureCr_ = cr;
    drawView(cr, shared);
    measureCr_ = nullptr;

    unsigned int* bits = bitmap->getBits();
    if (!bits) {
      cairo_destroy(cr);
      cairo_surface_destroy(surface);
      return 0;
    }
    const int rowSpan = bitmap->getRowSpan();
    const bool flipped = bitmap->isFlipped();
    for (int y = 0; y < bh; ++y) {
      const int src = flipped ? (bh - 1 - y) : y;
      std::memcpy(bits + static_cast<size_t>(y) * rowSpan,
                  pixels.data() + static_cast<size_t>(src) * bw,
                  static_cast<size_t>(bw) * sizeof(uint32_t));
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    remember(shared);
    return 1;
  }

  // -------------------------------------------------------------------------
  // Painting
  // -------------------------------------------------------------------------
  void drawView(cairo_t* cr, const Shared& shared) {
    cairo_save(cr);
    cairo_rectangle(cr, 0.0, 0.0, viewW_, viewH_);
    cairo_clip(cr);
    drawBackground(cr);
    const bool on = shared.get(P_POWER) > 0.5;
    drawPower(cr, cellsLayout_.powerRect, on);
    if (cellsLayout_.vertical) {
      drawVerticalHeader(cr);
    }
    for (const Cell& c : cellsLayout_.cells) {
      if (c.kind == Kind::Knob) {
        drawKnob(cr, c, shared);
      } else {
        drawPill(cr, c, shared);
      }
    }
    drawNote(cr, shared, cellsLayout_.noteRect);
    drawMeter(cr, shared, cellsLayout_.meterRect, cellsLayout_.oneRow);
    if (!cellsLayout_.vertical && !cellsLayout_.oneRow) {
      drawStatusChip(cr, shared, cellsLayout_.statusRect);
    }
    cairo_restore(cr);
  }

  void drawBackground(cairo_t* cr) {
    cairo_pattern_t* bg = cairo_pattern_create_linear(0, 0, 0, viewH_);
    cairo_pattern_add_color_stop_rgb(bg, 0.0, 0.100, 0.090, 0.080);
    cairo_pattern_add_color_stop_rgb(bg, 1.0, 0.060, 0.055, 0.050);
    cairo_set_source(cr, bg);
    cairo_rectangle(cr, 0, 0, viewW_, viewH_);
    cairo_fill(cr);
    cairo_pattern_destroy(bg);
    setRgb(cr, embed_detail::edgeCol(), 0.65);
    cairo_set_line_width(cr, 1.0);
    cairo_rectangle(cr, 0.5, 0.5, viewW_ - 1.0, viewH_ - 1.0);
    cairo_stroke(cr);
  }

  void drawPower(cairo_t* cr, const Rect& r, bool on) {
    if (r.w <= 0.0 || r.h <= 0.0) return;
    const bool label = r.h >= 30.0;
    const double cy = label ? r.y + r.h * 0.42 : r.y + r.h * 0.5;
    const double cx = r.x + r.w * 0.5;
    double radius = std::min(r.w, r.h) * (label ? 0.27 : 0.32);
    radius = embed_detail::clampRange(radius, 3.5, 12.0);
    constexpr double kPi = 3.14159265358979323846;
    cairo_arc(cr, cx, cy, radius, 0, 2 * kPi);
    setRgb(cr, {0.10, 0.09, 0.08});
    cairo_fill(cr);
    cairo_arc(cr, cx, cy, std::max(1.5, radius - 2.0), 0, 2 * kPi);
    setRgb(cr, on ? embed_detail::greenCol() : Rgb{0.40, 0.40, 0.40});
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);
    if (label) {
      const std::string s = "PWR";
      const double fs = fit(s, r.w - 1.0, embed_detail::clampRange(r.h * 0.11, 4.8, 6.5), 4.0);
      text(cr, s, cx, r.y + r.h - 2.0, fs, 1, embed_detail::dimCol());
    }
  }

  void drawVerticalHeader(cairo_t* cr) {
    const Rect& p = cellsLayout_.powerRect;
    const double x0 = p.x + p.w + 3.0;
    const double x1 = cellsLayout_.width - cellsLayout_.pad;
    const double maxW = x1 - x0;
    if (maxW < 8.0) return;
    const std::string title = "TUNE LAB";
    const double fs = fit(title, maxW,
                          embed_detail::clampRange(p.h * 0.58, 6.5, 11.5), 4.5);
    text(cr, title, (x0 + x1) * 0.5, p.y + p.h * 0.5 + fs * 0.35, fs, 1,
         embed_detail::textCol());
  }

  void drawPill(cairo_t* cr, const Cell& c, const Shared& shared) {
    if (c.w <= 0.0 || c.h <= 0.0) return;
    const bool toggle = c.param == P_CORRECT;
    const bool on = toggle ? shared.get(c.param) > 0.5 : true;
    const std::string label = embed_detail::pillDisplayText(c.param, shared);
    roundRect(cr, c.x, c.y, c.w, c.h, 4.0);
    setRgb(cr, on ? embed_detail::accentCol() : Rgb{0.20, 0.17, 0.14});
    cairo_fill(cr);
    setRgb(cr, {0.0, 0.0, 0.0}, 0.30);
    cairo_set_line_width(cr, 1.0);
    roundRect(cr, c.x + 0.5, c.y + 0.5, c.w - 1.0, c.h - 1.0, 4.0);
    cairo_stroke(cr);
    if (label.empty()) return;
    const double maxW = std::max(2.0, c.w - 3.0);
    const double fs =
        embed_detail::fitTextSize(measureCr_, font_, label, maxW,
                                  embed_detail::clampRange(c.h * 0.46, 5.0, 10.0),
                                  4.2);
    const Rgb col = on ? Rgb{0.10, 0.08, 0.05} : embed_detail::textCol();
    text(cr, label, c.x + c.w * 0.5, c.y + c.h * 0.5 + fs * 0.36, fs, 1,
         col);
  }

  void drawKnob(cairo_t* cr, const Cell& c, const Shared& shared) {
    if (c.w <= 0.0 || c.h <= 0.0) return;
    const double value = shared.get(c.param);
    const ParamSpec& spec = kParamSpecs[c.param];
    const std::string val = formatEmbeddedValue(shared, c.param, value);
    const std::string lab = c.label ? c.label : "";
    const double maxW = std::max(2.0, c.w - 1.5);
    const double labelSize = embed_detail::fitTextSize(
        measureCr_, font_, lab, maxW,
        embed_detail::clampRange(c.h * 0.15, 4.8, 8.0), 4.0);
    const double valueSize = embed_detail::fitTextSize(
        measureCr_, font_, val, maxW,
        embed_detail::clampRange(c.h * 0.16, 4.8, 8.5), 4.0);

    const double labelBottom = c.y + labelSize + 1.5;
    const double valueTop = c.y + c.h - 1.5 - valueSize;
    const double avail = std::max(2.0, valueTop - labelBottom);
    double d = std::min(c.w * 0.56, avail - 1.0);
    d = embed_detail::clampRange(d, 4.0, 60.0);
    const double r = d * 0.5;
    const double cx = c.x + c.w * 0.5;
    const double cy = labelBottom + avail * 0.5;

    text(cr, lab, cx, c.y + labelSize + 0.3, labelSize, 1,
         embed_detail::textCol());

    const double span = spec.max - spec.min;
    const double frac =
        span > 0.0
            ? embed_detail::clamp01((std::min(value, spec.max) - spec.min) / span)
            : 0.0;
    constexpr double kPi = 3.14159265358979323846;

    if (r >= 5.0) {
      setRgb(cr, embed_detail::dimCol(), 0.55);
      cairo_set_line_width(cr, 1.0);
      for (int i = 0; i <= 10; ++i) {
        const double aa = embed_detail::knobAngle(i / 10.0);
        cairo_move_to(cr, cx + std::cos(aa) * r * 1.16,
                      cy + std::sin(aa) * r * 1.16);
        cairo_line_to(cr, cx + std::cos(aa) * r * 1.28,
                      cy + std::sin(aa) * r * 1.28);
        cairo_stroke(cr);
      }
    }
    cairo_arc(cr, cx, cy, r, 0, 2 * kPi);
    setRgb(cr, {0.16, 0.14, 0.12});
    cairo_fill(cr);
    cairo_arc(cr, cx, cy, std::max(1.0, r * 0.82), 0, 2 * kPi);
    setRgb(cr, {0.30, 0.27, 0.23});
    cairo_fill(cr);
    cairo_set_line_width(cr, std::max(1.4, r * 0.17));
    setRgb(cr, embed_detail::accentCol());
    cairo_arc(cr, cx, cy, std::max(1.0, r + 1.2),
              embed_detail::knobAngle(0.0), embed_detail::knobAngle(frac));
    cairo_stroke(cr);
    const double a = embed_detail::knobAngle(frac);
    cairo_set_line_width(cr, std::max(1.2, r * 0.16));
    setRgb(cr, {0.08, 0.07, 0.06});
    cairo_move_to(cr, cx + std::cos(a) * r * 0.20,
                  cy + std::sin(a) * r * 0.20);
    cairo_line_to(cr, cx + std::cos(a) * r * 0.65,
                  cy + std::sin(a) * r * 0.65);
    cairo_stroke(cr);

    text(cr, val, cx, c.y + c.h - 1.5, valueSize, 1,
         embed_detail::accentCol());
  }

  void drawCard(cairo_t* cr, const Rect& r) {
    roundRect(cr, r.x, r.y, r.w, r.h, 3.5);
    cairo_set_source_rgba(cr, 0.020, 0.024, 0.024, 0.98);
    cairo_fill(cr);
    setRgb(cr, embed_detail::edgeCol(), 0.55);
    cairo_set_line_width(cr, 1.0);
    roundRect(cr, r.x + 0.5, r.y + 0.5, r.w - 1.0, r.h - 1.0, 3.5);
    cairo_stroke(cr);
  }

  void drawNote(cairo_t* cr, const Shared& shared, const Rect& r) {
    (void)shared;
    if (r.w < 4.0 || r.h < 4.0) return;
    drawCard(cr, r);
    const double padX = embed_detail::clampRange(r.w * 0.06, 1.5, 4.0);
    const double padY = embed_detail::clampRange(r.h * 0.08, 1.2, 3.5);
    const double innerX = r.x + padX;
    const double innerW = std::max(4.0, r.w - 2.0 * padX);

    const std::string caption = r.w < 58.0 ? "NOTE" : "DETECTED";
    const double captionSize = embed_detail::fitTextSize(
        measureCr_, font_, caption, innerW * (r.w < 58.0 ? 1.0 : 0.62),
        embed_detail::clampRange(r.h * 0.14, 4.5, 7.5), 3.8);
    text(cr, caption, innerX, r.y + padY + captionSize, captionSize, 0,
         embed_detail::dimCol());

    if (targetMidi_ > 0.0f && r.w >= 58.0) {
      const std::string tgt = "TGT " + embed_detail::noteName(targetMidi_);
      const double ts = embed_detail::fitTextSize(
          measureCr_, font_, tgt, innerW * 0.36,
          embed_detail::clampRange(r.h * 0.12, 4.5, 6.8), 3.8);
      text(cr, tgt, r.x + r.w - padX, r.y + padY + ts, ts, 2,
           embed_detail::accentCol());
    }

    const std::string note = embed_detail::noteName(detectedMidi_);
    const double noteSize = embed_detail::fitTextSize(
        measureCr_, font_, note, innerW,
        embed_detail::clampRange(r.h * 0.42, 7.0, 26.0), 6.0);
    const double centsSize = embed_detail::fitTextSize(
        measureCr_, font_, "UNTUNED", innerW,
        embed_detail::clampRange(r.h * 0.13, 4.5, 7.5), 3.8);
    const double centsBaseline =
        r.y + r.h - std::max(1.2, padY * 0.55) - centsSize * 0.10;
    const double labelBottom = r.y + padY + captionSize;
    const double centsTop = centsBaseline - centsSize;
    const double avail = std::max(1.0, centsTop - labelBottom);
    const double noteBaseline = labelBottom + avail * 0.5 + noteSize * 0.35;
    const Rgb noteCol =
        active_ ? embed_detail::textCol() : embed_detail::dimCol();
    text(cr, note, r.x + r.w * 0.5, noteBaseline, noteSize, 1, noteCol);

    std::string centsText = "—";
    Rgb centsCol = embed_detail::dimCol();
    if (active_) {
      char buf[32];
      std::snprintf(buf, sizeof(buf), "%+.1f ct", cents_);
      centsText = buf;
      centsCol = std::fabs(cents_) <= 10.0f ? embed_detail::greenCol()
                                            : embed_detail::amberCol();
    } else if (unpitched_) {
      centsText = "UNTUNED";
      centsCol = embed_detail::amberCol();
    }
    const double fittedCents = embed_detail::fitTextSize(
        measureCr_, font_, centsText, innerW, centsSize, 3.5);
    text(cr, centsText, r.x + r.w * 0.5, centsBaseline, fittedCents, 1,
         centsCol);
  }

  void drawMeterTrack(cairo_t* cr, double x, double y, double w, double h,
                      double value, double range, Rgb fill) {
    if (w < 2.0 || h < 1.0) return;
    const double r = h * 0.5;
    roundRect(cr, x, y, w, h, r);
    setRgb(cr, {0.055, 0.058, 0.060});
    cairo_fill(cr);
    setRgb(cr, {1.0, 1.0, 1.0}, 0.08);
    cairo_set_line_width(cr, 1.0);
    roundRect(cr, x + 0.5, y + 0.5, std::max(0.5, w - 1.0),
              std::max(0.5, h - 1.0), r);
    cairo_stroke(cr);
    const double cx = x + w * 0.5;
    setRgb(cr, embed_detail::dimCol(), 0.55);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, cx, y - 0.5);
    cairo_line_to(cr, cx, y + h + 0.5);
    cairo_stroke(cr);
    if (std::fabs(value) < 0.001) return;
    const double f = embed_detail::clampRange(value / range, -1.0, 1.0);
    const double inset = std::min(1.5, w * 0.1);
    const double half = std::max(0.0, w * 0.5 - inset);
    const double px = cx + f * half;
    const double x0 = std::min(cx, px);
    const double x1 = std::max(cx, px);
    const double bw = x1 - x0;
    if (bw >= 0.3) {
      setRgb(cr, fill, 0.95);
      cairo_rectangle(cr, x0, y + 1.0, bw, std::max(0.5, h - 2.0));
      cairo_fill(cr);
    }
    const double dotR = std::max(1.2, h * 0.55);
    cairo_arc(cr, px, y + h * 0.5, dotR, 0, 2 * 3.14159265358979323846);
    setRgb(cr, fill);
    cairo_fill(cr);
  }

  void drawMeter(cairo_t* cr, const Shared& shared, const Rect& r,
                 bool showStatus) {
    if (r.w < 4.0 || r.h < 4.0) return;
    drawCard(cr, r);
    const double padX = embed_detail::clampRange(r.w * 0.06, 1.5, 3.0);
    const double padY = embed_detail::clampRange(r.h * 0.07, 1.0, 3.0);
    const double innerX = r.x + padX;
    const double innerW = std::max(4.0, r.w - 2.0 * padX);
    const double innerH = std::max(4.0, r.h - 2.0 * padY);
    const double cx = r.x + r.w * 0.5;

    double fsStatus =
        embed_detail::clampRange(r.h * 0.13, 4.5, 7.0);
    double fsCents = embed_detail::clampRange(r.h * 0.15, 4.8, 8.5);
    double fsShift = embed_detail::clampRange(r.h * 0.12, 4.5, 7.5);
    double bar1H = embed_detail::clampRange(r.h * 0.10, 3.0, 6.5);
    double bar2H = embed_detail::clampRange(r.h * 0.065, 2.5, 4.5);
    double baseGap = embed_detail::clampRange(r.h * 0.035, 0.8, 2.2);
    double need = fsStatus + bar1H + fsCents + bar2H + fsShift + 4.0 * baseGap;
    double scale = need > innerH ? innerH / need : 1.0;
    const double gap = baseGap * scale + (innerH - need * scale) / 4.0;
    double y = r.y + padY;

    std::string topText;
    Rgb topCol = embed_detail::dimCol();
    if (showStatus) {
      const embed_detail::StatusInfo st =
          embed_detail::embedStatus(shared, active_, unpitched_);
      topText = st.text;
      topCol = st.color;
    } else {
      topText = "TUNE";
      topCol = embed_detail::dimCol();
    }
    double s = std::max(3.5, fsStatus * scale);
    s = embed_detail::fitTextSize(measureCr_, font_, topText, innerW, s, 3.5);
    text(cr, topText, cx, y + s * 0.82, s, 1, topCol);
    y += std::max(1.0, fsStatus * scale) + gap;

    const double b1h = std::max(1.5, bar1H * scale);
    drawMeterTrack(cr, innerX, y, innerW, b1h,
                   active_ ? cents_ : 0.0, 50.0,
                   (active_ && std::fabs(cents_) <= 10.0f)
                       ? embed_detail::greenCol()
                       : embed_detail::amberCol());
    y += b1h + gap;

    std::string centsText = "—";
    Rgb centsCol = embed_detail::dimCol();
    if (active_) {
      char buf[32];
      std::snprintf(buf, sizeof(buf), "%+.1f ct", cents_);
      centsText = buf;
      centsCol = std::fabs(cents_) <= 10.0f ? embed_detail::greenCol()
                                            : embed_detail::amberCol();
    } else if (unpitched_) {
      centsText = "UNTUNED";
      centsCol = embed_detail::amberCol();
    }
    double cs = std::max(3.5, fsCents * scale);
    cs = embed_detail::fitTextSize(measureCr_, font_, centsText, innerW, cs,
                                   3.5);
    text(cr, centsText, cx, y + cs * 0.82, cs, 1, centsCol);
    y += std::max(1.0, fsCents * scale) + gap;

    const double b2h = std::max(1.5, bar2H * scale);
    drawMeterTrack(cr, innerX, y, innerW, b2h,
                   active_ ? correctionCents_ : 0.0, 100.0,
                   embed_detail::accentCol());
    y += b2h + gap;

    std::string shiftText = "SH —";
    Rgb shiftCol = embed_detail::dimCol();
    if (active_) {
      char buf[32];
      std::snprintf(buf, sizeof(buf), "SH %+.1f ct", correctionCents_);
      shiftText = buf;
      shiftCol = embed_detail::accentCol();
    } else if (unpitched_) {
      shiftText = "DRY";
      shiftCol = embed_detail::amberCol();
    }
    double ss = std::max(3.5, fsShift * scale);
    ss = embed_detail::fitTextSize(measureCr_, font_, shiftText, innerW, ss,
                                   3.5);
    text(cr, shiftText, cx, y + ss * 0.82, ss, 1, shiftCol);
  }

  void drawStatusChip(cairo_t* cr, const Shared& shared, const Rect& r) {
    if (r.w < 8.0 || r.h < 4.0) return;
    const embed_detail::StatusInfo st =
        embed_detail::embedStatus(shared, active_, unpitched_);
    const double dotR = embed_detail::clampRange(r.h * 0.13, 1.4, 2.8);
    const double cy = r.y + r.h * 0.5;
    cairo_arc(cr, r.x + dotR + 1.5, cy, dotR, 0,
              2 * 3.14159265358979323846);
    setRgb(cr, st.color);
    cairo_fill(cr);
    const double textX = r.x + dotR * 2.0 + 4.5;
    const double maxW = std::max(4.0, r.x + r.w - textX - 1.0);
    const double fs = embed_detail::fitTextSize(
        measureCr_, font_, st.text, maxW,
        embed_detail::clampRange(r.h * 0.42, 5.0, 8.5), 3.8);
    text(cr, st.text, textX, cy + fs * 0.35, fs, 0, st.color);
  }

  // -------------------------------------------------------------------------
  // Interaction
  // -------------------------------------------------------------------------
  bool pointIn(const Rect& r, double x, double y) const {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
  }

  static bool cellContains(const Cell& c, double x, double y) {
    return x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h;
  }

  reaper::INT_PTR mouse(Shared& shared, int msg, void* p2) {
    auto* info = static_cast<reaper::DrawInfo*>(p2);
    if (!info || info->width <= 0 || info->height <= 0) return 0;
    ensureFont();
    const double W = static_cast<double>(info->width);
    const double H = static_cast<double>(info->height);
    syncView(W, H);
    const double mx = static_cast<double>(info->mouse_x);
    const double my = static_cast<double>(info->mouse_y);
    cacheValid_ = false;

    if (msg == reaper::WM_LBUTTONDOWN || msg == reaper::WM_LBUTTONDBLCLK) {
      const auto now = std::chrono::steady_clock::now();
      const bool dblMsg = msg == reaper::WM_LBUTTONDBLCLK;
      const bool second =
          !dblMsg && lastDownValid_ &&
          now - lastDownTime_ < std::chrono::milliseconds(500) &&
          std::fabs(mx - lastDownX_) <= 7.0 &&
          std::fabs(my - lastDownY_) <= 7.0;
      lastDownTime_ = now;
      lastDownX_ = mx;
      lastDownY_ = my;
      lastDownValid_ = true;
      // Any double-click, on a control or on the background, opens the full
      // editor instead of trying to reset a control in the mini display.
      if (dblMsg || second) {
        openRequested_ = true;
        dragParam_ = -1;
        dragCell_ = -1;
        return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
      }
    }

    if (msg == reaper::WM_MOUSEMOVE) {
      if (dragParam_ < 0 || dragCell_ < 0 ||
          dragCell_ >= static_cast<int>(cellsLayout_.cells.size())) {
        return 0;
      }
      const Cell& c = cellsLayout_.cells[static_cast<size_t>(dragCell_)];
      const ParamSpec& spec = kParamSpecs[c.param];
      const double span = spec.max - spec.min;
      const double perPixel = spec.stepped ? 1.0 / 18.0 : span / 200.0;
      const double v = dragStartValue_ + (dragStartY_ - my) * perPixel;
      shared.set(c.param, v);
      return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
    }

    if (msg == reaper::WM_LBUTTONDOWN || msg == reaper::WM_LBUTTONDBLCLK) {
      if (pointIn(cellsLayout_.powerRect, mx, my)) {
        shared.set(P_POWER, shared.get(P_POWER) > 0.5 ? 0.0 : 1.0);
        return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
      }
      for (int i = static_cast<int>(cellsLayout_.cells.size()) - 1; i >= 0;
           --i) {
        const Cell& c = cellsLayout_.cells[static_cast<size_t>(i)];
        if (!cellContains(c, mx, my)) continue;
        if (c.kind == Kind::Pill) {
          if (c.param == P_CORRECT) {
            shared.set(P_CORRECT,
                       shared.get(P_CORRECT) > 0.5 ? 0.0 : 1.0);
          } else {
            cycleParam(shared, c.param, 1);
          }
          return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
        }
        dragParam_ = static_cast<int>(c.param);
        dragCell_ = i;
        dragStartY_ = my;
        dragStartValue_ = shared.get(c.param);
        return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
      }
      return 0;
    }

    if (msg == reaper::WM_LBUTTONUP) {
      if (dragParam_ >= 0) {
        dragParam_ = -1;
        dragCell_ = -1;
        return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
      }
      return 0;
    }

    if (msg == reaper::WM_MOUSEWHEEL) {
      const double steps = info->mousewheel_amt / 120.0;
      if (steps == 0.0) return 0;
      const int dir = steps > 0.0 ? -1 : 1;
      for (const Cell& c : cellsLayout_.cells) {
        if (!cellContains(c, mx, my)) continue;
        if (c.kind == Kind::Pill) {
          if (c.param == P_CORRECT) {
            shared.set(P_CORRECT,
                       shared.get(P_CORRECT) > 0.5 ? 0.0 : 1.0);
          } else {
            cycleParam(shared, c.param, dir);
          }
          return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
        }
        const ParamSpec& spec = kParamSpecs[c.param];
        if (spec.stepped) {
          shared.set(c.param, shared.get(c.param) + dir);
        } else {
          shared.set(c.param,
                     shared.get(c.param) +
                         dir * (spec.max - spec.min) * 0.01);
        }
        return static_cast<reaper::INT_PTR>(reaper::RETNOTIFY_INVALIDATE);
      }
      return 0;
    }
    return 0;
  }

  void cycleParam(Shared& shared, uint32_t param, int dir) {
    const ParamSpec& spec = kParamSpecs[param];
    const int lo = static_cast<int>(std::lround(spec.min));
    const int hi = static_cast<int>(std::lround(spec.max));
    int cur = std::clamp(static_cast<int>(std::lround(shared.get(param))), lo,
                         hi);
    cur += dir;
    if (cur > hi) {
      cur = lo;
    } else if (cur < lo) {
      cur = hi;
    }
    shared.set(param, static_cast<double>(cur));
  }

  Layout cellsLayout_;
  std::string resourceDir_;
  void* ft_ = nullptr;
  void* ftFace_ = nullptr;
  cairo_font_face_t* font_ = nullptr;
  cairo_font_face_t* fallbackFont_ = nullptr;
  cairo_t* measureCr_ = nullptr;

  int dragParam_ = -1;
  int dragCell_ = -1;
  double dragStartY_ = 0.0;
  double dragStartValue_ = 0.0;
  bool openRequested_ = false;
  bool lastDownValid_ = false;
  std::chrono::steady_clock::time_point lastDownTime_{};
  double lastDownX_ = 0.0;
  double lastDownY_ = 0.0;

  double viewW_ = 0.0;
  double viewH_ = 0.0;

  bool cacheValid_ = false;
  std::array<double, P_COUNT> cachedValues_{};
  float inL_ = -120.0f, inR_ = -120.0f;
  float outL_ = -120.0f, outR_ = -120.0f;
  float inPeak_ = -120.0f, outPeak_ = -120.0f;
  float detectedHz_ = 0.0f;
  float detectedMidi_ = -1.0f;
  float targetMidi_ = -1.0f;
  float cents_ = 0.0f;
  float confidence_ = 0.0f;
  float correctionCents_ = 0.0f;
  int note_ = -1;
  bool unpitched_ = false;
  bool active_ = false;

  float cachedInL_ = -120.0f, cachedInR_ = -120.0f;
  float cachedOutL_ = -120.0f, cachedOutR_ = -120.0f;
  float cachedInPeak_ = -120.0f, cachedOutPeak_ = -120.0f;
  float cachedDetectedHz_ = 0.0f;
  float cachedDetectedMidi_ = -1.0f;
  float cachedTargetMidi_ = -1.0f;
  float cachedCents_ = 0.0f;
  float cachedConfidence_ = 0.0f;
  float cachedCorrectionCents_ = 0.0f;
  int cachedNote_ = -1;
  bool cachedUnpitched_ = false;
  bool cachedActive_ = false;
};

} // namespace tune
