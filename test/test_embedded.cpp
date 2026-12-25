// Tune Lab — headless REAPER embedded mini display + CLAP extension tests.
// SPDX-License-Identifier: GPL-3.0-or-later

#include <clap/all.h>
#include <dlfcn.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#include "clap/embedded_layout.hpp"
#include "clap/embedded_ui.hpp"
#include "clap/reaper_embed.hpp"
#include "params.hpp"
#include "value_text.hpp"

using namespace tune;

namespace {

int gFailures = 0;
void check(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++gFailures;
}

struct FakeBitmap : reaper::IBitmap {
  int w = 0;
  int h = 0;
  int span = 0;
  std::vector<unsigned int> bits;

  FakeBitmap(int W, int H)
      : w(W), h(H), span(W), bits(static_cast<size_t>(W) * H, 0u) {}
  unsigned int* getBits() override { return bits.data(); }
  int getWidth() override { return w; }
  int getHeight() override { return h; }
  int getRowSpan() override { return span; }
  bool isFlipped() override { return false; }
  bool resize(int nw, int nh) override {
    w = nw;
    h = nh;
    span = nw;
    bits.assign(static_cast<size_t>(nw) * nh, 0u);
    return true;
  }
  int nonzero() const {
    int n = 0;
    for (unsigned int v : bits) {
      if (v != 0u) ++n;
    }
    return n;
  }
  size_t uniqueColors() const {
    std::set<unsigned int> seen;
    for (unsigned int v : bits) seen.insert(v);
    return seen.size();
  }
};

reaper::DrawInfo makeInfo(int w, int h, int mx, int my, int flags = 0,
                          int wheel = 0) {
  reaper::DrawInfo info{};
  info.width = w;
  info.height = h;
  info.mouse_x = mx;
  info.mouse_y = my;
  info.flags = flags;
  info.mousewheel_amt = wheel;
  return info;
}

reaper::INT_PTR paint(EmbeddedPanel& panel, Shared& shared, FakeBitmap& bm,
                      int flags = 0) {
  reaper::DrawInfo info = makeInfo(bm.w, bm.h, 0, 0, flags);
  return panel.handle(shared, reaper::WM_PAINT, &bm, &info);
}

reaper::INT_PTR mouseMsg(EmbeddedPanel& panel, Shared& shared, int w, int h,
                         int msg, double x, double y, int wheel = 0) {
  reaper::DrawInfo info =
      makeInfo(w, h, static_cast<int>(std::lround(x)),
               static_cast<int>(std::lround(y)), 0, wheel);
  return panel.handle(shared, msg, nullptr, &info);
}

bool rectOverlap(double ax, double ay, double aw, double ah, double bx,
                 double by, double bw, double bh) {
  const double ox = std::min(ax + aw, bx + bw) - std::max(ax, bx);
  const double oy = std::min(ay + ah, by + bh) - std::max(ay, by);
  return ox > 0.05 && oy > 0.05;
}

bool rectValid(const embed::Rect& r, double W, double H) {
  return r.w > 0.0 && r.h > 0.0 && r.x >= -0.01 && r.y >= -0.01 &&
         r.x + r.w <= W + 0.01 && r.y + r.h <= H + 0.01;
}

void checkGeometry(double W, double H) {
  const embed::Layout L = embed::buildLayout(W, H);
  char buf[160];
  std::snprintf(buf, sizeof(buf), "layout %.0fx%.0f: size and orientation", W,
                H);
  const bool wantVertical = embed::usesVertical(W, H);
  check(std::fabs(L.width - W) < 0.01 && std::fabs(L.height - H) < 0.01 &&
            L.vertical == wantVertical,
        buf);

  bool cellsOk = !L.cells.empty();
  for (const auto& c : L.cells) {
    if (c.w <= 0.0 || c.h <= 0.0 || c.x < -0.01 || c.y < -0.01 ||
        c.x + c.w > W + 0.01 || c.y + c.h > H + 0.01) {
      cellsOk = false;
    }
    if (rectOverlap(c.x, c.y, c.w, c.h, L.powerRect.x, L.powerRect.y,
                    L.powerRect.w, L.powerRect.h) ||
        rectOverlap(c.x, c.y, c.w, c.h, L.noteRect.x, L.noteRect.y,
                    L.noteRect.w, L.noteRect.h) ||
        rectOverlap(c.x, c.y, c.w, c.h, L.meterRect.x, L.meterRect.y,
                    L.meterRect.w, L.meterRect.h)) {
      cellsOk = false;
    }
  }
  for (size_t i = 0; i < L.cells.size(); ++i) {
    for (size_t j = i + 1; j < L.cells.size(); ++j) {
      const auto& a = L.cells[i];
      const auto& b = L.cells[j];
      if (rectOverlap(a.x, a.y, a.w, a.h, b.x, b.y, b.w, b.h)) cellsOk = false;
    }
  }
  std::snprintf(buf, sizeof(buf), "layout %.0fx%.0f: cells in bounds/no overlap",
                W, H);
  check(cellsOk, buf);

  const bool rectsOk = rectValid(L.powerRect, W, H) &&
                       rectValid(L.noteRect, W, H) &&
                       rectValid(L.meterRect, W, H) &&
                       rectValid(L.statusRect, W, H);
  std::snprintf(buf, sizeof(buf), "layout %.0fx%.0f: cards in bounds", W, H);
  check(rectsOk, buf);

  const uint32_t required[] = {P_KEY,   P_SCALE, P_CORRECT, P_AMOUNT,
                               P_RETUNE, P_TOLERANCE, P_MIX};
  bool allPresent = true;
  for (uint32_t p : required) {
    if (!embed::findCell(L, p)) allPresent = false;
  }
  std::snprintf(buf, sizeof(buf), "layout %.0fx%.0f: core controls present", W,
                H);
  check(allPresent, buf);
}

void testLayouts() {
  for (double H : {56.0, 72.0, 120.0, 180.0}) {
    for (double W : {400.0, 420.0, 600.0}) checkGeometry(W, H);
  }
  for (double H : {56.0, 72.0}) {
    for (double W : {220.0, 240.0, 300.0, 380.0}) checkGeometry(W, H);
  }
  for (double W : {90.0, 100.0, 120.0, 160.0, 180.0}) {
    for (double H : {140.0, 240.0, 400.0}) checkGeometry(W, H);
  }
  const embed::Layout one = embed::buildLayout(420, 72);
  const embed::Layout two = embed::buildLayout(240, 56);
  const embed::Layout vert = embed::buildLayout(100, 240);
  check(!one.vertical && one.oneRow, "420x72 uses horizontal one-row layout");
  check(!two.vertical && !two.oneRow,
        "240x56 uses horizontal compact two-row layout");
  check(vert.vertical, "100x240 uses compact vertical fallback");
}

void testSizeHints() {
  Shared shared;
  EmbeddedPanel panel;
  reaper::SizeHints tcp{};
  tcp.flags = 1; // TCP
  check(panel.handle(shared, reaper::WM_GETMINMAXINFO, nullptr, &tcp) != 0,
        "TCP WM_GETMINMAXINFO returns 1");
  check(tcp.preferred_aspect >= 6 * 65536 &&
            tcp.preferred_aspect <= 10 * 65536,
        "TCP preferred aspect is a wide 6:1..10:1 slot");
  check(tcp.min_width >= 210 && tcp.min_width <= 240,
        "TCP minimum width is around 220 px");
  check(tcp.min_height >= 48 && tcp.min_height <= 64,
        "TCP minimum height is around 48..64 px");
  check(tcp.max_width >= 1600 && tcp.max_height >= 180 &&
            tcp.max_height <= 260,
        "TCP maximum size is a wide short strip");
  check(tcp.max_width > tcp.min_width &&
            tcp.max_height > tcp.min_height,
        "TCP size bounds are consistent");

  reaper::SizeHints mcp{};
  mcp.flags = 2; // MCP
  check(panel.handle(shared, reaper::WM_GETMINMAXINFO, nullptr, &mcp) != 0,
        "MCP WM_GETMINMAXINFO returns 1");
  check(mcp.preferred_aspect > 0 && mcp.preferred_aspect < 65536,
        "MCP requests a tall vertical fallback slot");
  check(mcp.min_width <= 92 && mcp.min_width >= 80 &&
            mcp.min_height >= 120 && mcp.max_height > mcp.max_width,
        "MCP bounds support a >= 90 px wide vertical fallback");
  check(panel.handle(shared, reaper::WM_GETMINMAXINFO, nullptr, nullptr) == 0,
        "WM_GETMINMAXINFO with null hints is safe");
}

void testPaint() {
  Shared shared;
  shared.detectedMidi.store(57.2f);
  shared.targetMidi.store(57.0f);
  shared.cents.store(18.0f);
  shared.confidence.store(0.92f);
  shared.correctionCents.store(-18.0f);
  shared.note.store(57);
  EmbeddedPanel panel;

  FakeBitmap bm420(420, 72);
  check(paint(panel, shared, bm420) != 0 && bm420.nonzero() > 0 &&
            bm420.uniqueColors() > 8,
        "420x72 horizontal mini display paints pixels");
  check(!panel.vertical() && panel.layout().oneRow,
        "420x72 paint keeps horizontal one-row layout");
  check(paint(panel, shared, bm420, reaper::kDrawInfoPaintOptional) == 0,
        "optional paint skips unchanged 420x72 frame");
  shared.cents.store(22.0f);
  check(paint(panel, shared, bm420, reaper::kDrawInfoPaintOptional) != 0,
        "optional paint repaints when tuning state changes");

  EmbeddedPanel panel240;
  FakeBitmap bm240(240, 56);
  check(paint(panel240, shared, bm240) != 0 && bm240.nonzero() > 0 &&
            bm240.uniqueColors() > 8,
        "240x56 compact horizontal mini display paints pixels");
  check(!panel240.vertical() && !panel240.layout().oneRow,
        "240x56 paint uses two-row fallback");

  EmbeddedPanel panelMin;
  FakeBitmap bm220(220, 56);
  check(paint(panelMin, shared, bm220) != 0 && bm220.nonzero() > 0 &&
            bm220.uniqueColors() > 8,
        "220x56 minimum TCP width paints pixels");

  EmbeddedPanel panelVert;
  FakeBitmap bmV(100, 240);
  check(paint(panelVert, shared, bmV) != 0 && bmV.nonzero() > 0 &&
            bmV.uniqueColors() > 8 && panelVert.vertical(),
        "100x240 MCP vertical fallback paints pixels");

  EmbeddedPanel panel90;
  FakeBitmap bm90(90, 140);
  check(paint(panel90, shared, bm90) != 0 && bm90.nonzero() > 0 &&
            panel90.vertical(),
        "90x140 minimum MCP width paints pixels");

  // Changing the live note must visibly change the horizontal display.
  Shared quiet;
  EmbeddedPanel pA;
  EmbeddedPanel pB;
  FakeBitmap a(420, 72);
  FakeBitmap b(420, 72);
  paint(pA, quiet, a);
  quiet.detectedMidi.store(64.0f);
  quiet.note.store(64);
  quiet.confidence.store(0.9f);
  paint(pB, quiet, b);
  check(a.bits != b.bits, "detected note changes painted pixels");

  // Null argument safety and odd flag handling.
  EmbeddedPanel safe;
  check(safe.handle(shared, reaper::WM_PAINT, nullptr, nullptr) == 0,
        "WM_PAINT with null args is safe");
  FakeBitmap zero(0, 0);
  check(paint(safe, shared, zero) == 0, "zero-sized bitmap is safe");
  check(safe.handle(shared, reaper::WM_HITTEST, nullptr, nullptr) == 0,
        "WM_HITTEST is accepted");
  check(safe.handle(shared, reaper::WM_SETCURSOR, nullptr, nullptr) == 0,
        "WM_SETCURSOR is accepted");
}

void clickCell(EmbeddedPanel& panel, Shared& shared, int w, int h,
               const embed::Cell& c) {
  const double x = c.x + c.w * 0.5;
  const double y = c.y + c.h * 0.5;
  mouseMsg(panel, shared, w, h, reaper::WM_LBUTTONDOWN, x, y);
  mouseMsg(panel, shared, w, h, reaper::WM_LBUTTONUP, x, y);
}

void dragCell(EmbeddedPanel& panel, Shared& shared, int w, int h,
              const embed::Cell& c, double dy) {
  const double x = c.x + c.w * 0.5;
  const double y = c.y + c.h * 0.5;
  mouseMsg(panel, shared, w, h, reaper::WM_LBUTTONDOWN, x, y);
  mouseMsg(panel, shared, w, h, reaper::WM_MOUSEMOVE, x, y + dy);
  mouseMsg(panel, shared, w, h, reaper::WM_LBUTTONUP, x, y + dy);
}

void testInteraction() {
  for (auto dims : {std::pair<int, int>{420, 72}, {240, 56},
                    {100, 240}}) {
    const int W = dims.first;
    const int H = dims.second;
    char label[96];
    Shared shared;
    EmbeddedPanel panel;
    FakeBitmap bm(W, H);
    paint(panel, shared, bm);
    const embed::Layout& L = panel.layout();

    const embed::Cell* amount = embed::findCell(L, P_AMOUNT);
    const embed::Cell* retune = embed::findCell(L, P_RETUNE);
    const embed::Cell* key = embed::findCell(L, P_KEY);
    const embed::Cell* scale = embed::findCell(L, P_SCALE);
    const embed::Cell* correct = embed::findCell(L, P_CORRECT);

    std::snprintf(label, sizeof(label), "%dx%d: Amount is draggable",
                  W, H);
    if (amount) {
      const double before = shared.get(P_AMOUNT);
      dragCell(panel, shared, W, H, *amount, 20.0);
      check(shared.get(P_AMOUNT) < before - 1.0 &&
                shared.isDirty(P_AMOUNT),
            label);
    } else {
      check(false, label);
    }
    std::snprintf(label, sizeof(label), "%dx%d: Retune is draggable", W, H);
    if (retune) {
      const double before = shared.get(P_RETUNE);
      dragCell(panel, shared, W, H, *retune, -20.0);
      check(shared.get(P_RETUNE) > before + 1.0 &&
                shared.isDirty(P_RETUNE),
            label);
    } else {
      check(false, label);
    }
    std::snprintf(label, sizeof(label), "%dx%d: Key pill cycles", W, H);
    if (key) {
      const double before = shared.get(P_KEY);
      clickCell(panel, shared, W, H, *key);
      check(std::fabs(shared.get(P_KEY) - std::fmod(before + 1.0, 12.0)) <
                1e-6,
            label);
    } else {
      check(false, label);
    }
    std::snprintf(label, sizeof(label), "%dx%d: Scale pill cycles", W, H);
    if (scale) {
      const double before = shared.get(P_SCALE);
      clickCell(panel, shared, W, H, *scale);
      check(shared.get(P_SCALE) ==
                std::fmod(before + 1.0, 6.0),
            label);
    } else {
      check(false, label);
    }
    std::snprintf(label, sizeof(label), "%dx%d: Correct toggles", W, H);
    std::this_thread::sleep_for(std::chrono::milliseconds(520));
    if (correct) {
      clickCell(panel, shared, W, H, *correct);
      check(shared.get(P_CORRECT) == 0.0 && shared.isDirty(P_CORRECT), label);
    } else {
      check(false, label);
    }
    std::snprintf(label, sizeof(label), "%dx%d: Power toggles", W, H);
    std::this_thread::sleep_for(std::chrono::milliseconds(520));
    const embed::Rect pr = L.powerRect;
    mouseMsg(panel, shared, W, H, reaper::WM_LBUTTONDOWN,
             pr.x + pr.w * 0.5, pr.y + pr.h * 0.5);
    mouseMsg(panel, shared, W, H, reaper::WM_LBUTTONUP,
             pr.x + pr.w * 0.5, pr.y + pr.h * 0.5);
    check(shared.get(P_POWER) == 0.0, label);
  }

  // Wheel over a knob adjusts it and marks it dirty.
  {
    Shared shared;
    EmbeddedPanel panel;
    FakeBitmap bm(420, 72);
    paint(panel, shared, bm);
    const embed::Cell* amount = embed::findCell(panel.layout(), P_AMOUNT);
    check(amount != nullptr, "wheel test finds Amount knob");
    if (amount) {
      const double before = shared.get(P_AMOUNT);
      mouseMsg(panel, shared, 420, 72, reaper::WM_MOUSEWHEEL,
               amount->x + amount->w * 0.5, amount->y + amount->h * 0.5,
               120);
      check(shared.get(P_AMOUNT) < before && shared.isDirty(P_AMOUNT),
            "wheel over Amount changes it");
    }
  }

  // Double-click anywhere opens the full editor; the request is consumed once.
  {
    Shared shared;
    EmbeddedPanel panel;
    FakeBitmap bm(420, 72);
    paint(panel, shared, bm);
    check(!panel.consumeOpenUi(), "open request starts clear");
    mouseMsg(panel, shared, 420, 72, reaper::WM_LBUTTONDBLCLK, 400, 60);
    check(panel.consumeOpenUi(), "WM_LBUTTONDBLCLK consumes open request");
    check(!panel.consumeOpenUi(), "open request is consumed only once");

    std::this_thread::sleep_for(std::chrono::milliseconds(520));
    const embed::Cell* amount = embed::findCell(panel.layout(), P_AMOUNT);
    check(amount != nullptr, "rapid-click test finds a control");
    if (amount) {
      const double x = amount->x + amount->w * 0.5;
      const double y = amount->y + amount->h * 0.5;
      mouseMsg(panel, shared, 420, 72, reaper::WM_LBUTTONDOWN, x, y);
      mouseMsg(panel, shared, 420, 72, reaper::WM_LBUTTONUP, x, y);
      check(!panel.consumeOpenUi(), "single click does not open editor");
      mouseMsg(panel, shared, 420, 72, reaper::WM_LBUTTONDOWN, x, y);
      mouseMsg(panel, shared, 420, 72, reaper::WM_LBUTTONUP, x, y);
      check(panel.consumeOpenUi(),
            "rapid second click on a control opens editor");
    }
  }
}

void testValueFormattingAndStatus() {
  Shared shared;
  check(embed_detail::formatEmbeddedValue(shared, P_AMOUNT, 48.0) == "48%",
        "Amount readout uses Tune Lab value_text");
  check(embed_detail::formatEmbeddedValue(shared, P_RETUNE, 40.0) ==
            "40.0 ms",
        "Retune readout uses Tune Lab value_text");
  check(embed_detail::formatEmbeddedValue(shared, P_TOLERANCE, 10.0) ==
            "10 ct",
        "Tolerance readout uses Tune Lab value_text");
  check(embed_detail::formatEmbeddedValue(shared, P_MIX, 80.0) == "80%",
        "Mix readout uses Tune Lab value_text");
  check(embed_detail::formatEmbeddedValue(shared, P_KEY, 2.0) == "D",
        "Key readout uses Tune Lab note names");
  check(embed_detail::formatEmbeddedValue(shared, P_SCALE, 1.0) ==
            "Major",
        "Scale readout uses Tune Lab scale names");
  for (uint32_t p = 0; p < P_COUNT; ++p) {
    const double v = kParamSpecs[p].min +
                     (kParamSpecs[p].max - kParamSpecs[p].min) * 0.37;
    if (embed_detail::formatEmbeddedValue(shared, p, v) !=
        formatParamValue(shared, p, v)) {
      check(false, "embedded formatting matches formatParamValue for all params");
      return;
    }
  }
  check(true, "embedded formatting matches formatParamValue for all params");

  check(embed_detail::noteName(-1.0f) == "—", "negative pitch shows em dash");
  check(embed_detail::noteName(57.2f) == "A3", "note name rounds MIDI 57.2 to A3");
  check(embed_detail::noteName(60.0f) == "C4", "note name formats C4");

  shared.set(P_POWER, 0.0);
  check(embed_detail::embedStatus(shared, true, false).text == "OFF",
        "power off shows OFF status");
  shared.set(P_POWER, 1.0);
  shared.set(P_AMOUNT, 0.0);
  check(embed_detail::embedStatus(shared, true, false).text == "DRY",
        "Amount 0 shows DRY status");
  shared.set(P_AMOUNT, 100.0);
  check(embed_detail::embedStatus(shared, false, true).text == "UNTUNED",
        "unpitched shows UNTUNED status");
  check(embed_detail::embedStatus(shared, true, false).text == "TRACKING",
        "active pitch shows TRACKING status");
  check(embed_detail::embedStatus(shared, false, false).text == "WAITING",
        "idle shows WAITING status");

  shared.set(P_KEY, 9.0);
  shared.set(P_SCALE, 3.0);
  const std::string key = embed_detail::pillDisplayText(P_KEY, shared);
  const std::string scale = embed_detail::pillDisplayText(P_SCALE, shared);
  check(key.find(formatParamValue(shared, P_KEY, shared.get(P_KEY))) !=
            std::string::npos,
        "key pill label uses formatted Key value");
  check(scale.find(
            embed_detail::shortScaleName(
                formatParamValue(shared, P_SCALE, shared.get(P_SCALE)))) !=
            std::string::npos,
        "scale pill label uses shortened formatted Scale value");
}

struct FontAudit {
  FT_Library lib = nullptr;
  FT_Face face = nullptr;
  cairo_font_face_t* font = nullptr;
  cairo_surface_t* surface = nullptr;
  cairo_t* cr = nullptr;
  bool ok = false;

  explicit FontAudit(const std::string& dir) {
    if (FT_Init_FreeType(&lib) != 0) return;
    const std::string path = dir + "/Jost-ExtraBold.ttf";
    if (FT_New_Face(lib, path.c_str(), 0, &face) != 0) return;
    font = cairo_ft_font_face_create_for_ft_face(face, 0);
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 8, 8);
    cr = cairo_create(surface);
    ok = font && cr;
  }
  ~FontAudit() {
    if (cr) cairo_destroy(cr);
    if (surface) cairo_surface_destroy(surface);
    if (font) cairo_font_face_destroy(font);
    if (face) FT_Done_Face(face);
    if (lib) FT_Done_FreeType(lib);
  }
};

void testFontFits(const std::string& fontDir) {
  FontAudit f(fontDir);
  check(f.ok, "Jost ExtraBold font loads for label audit");
  if (!f.ok) return;

  Shared shared;
  shared.set(P_KEY, 9.0);    // A
  shared.set(P_SCALE, 3.0);  // Harmonic Minor

  bool allFit = true;
  double smallest = 100.0;
  char detail[160] = "all cell labels/readouts fit at min widths with Jost";
  for (auto dims : {std::pair<int, int>{420, 72}, {400, 56}, {240, 56},
                    {220, 56}, {100, 240}, {90, 140}}) {
    const embed::Layout L = embed::buildLayout(dims.first, dims.second);
    for (const auto& c : L.cells) {
      const std::string label =
          c.kind == embed::Kind::Pill ? embed_detail::pillDisplayText(c.param, shared)
                                      : std::string(c.label ? c.label : "");
      if (c.kind == embed::Kind::Pill) {
        const double maxW = std::max(2.0, c.w - 3.0);
        const double start =
            embed_detail::clampRange(c.h * 0.46, 5.0, 10.0);
        const double fs = embed_detail::fitTextSize(f.cr, f.font, label, maxW,
                                                    start, 4.2);
        const double w = embed_detail::textWidth(f.cr, f.font, label, fs);
        if (w > maxW + 0.25 || fs < 4.2 - 1e-6) allFit = false;
        smallest = std::min(smallest, fs);
      } else {
        const double maxW = std::max(2.0, c.w - 1.5);
        const double ls = embed_detail::fitTextSize(
            f.cr, f.font, label, maxW,
            embed_detail::clampRange(c.h * 0.15, 4.8, 8.0), 4.0);
        const double lw =
            embed_detail::textWidth(f.cr, f.font, label, ls);
        const std::string val = embed_detail::formatEmbeddedValue(
            shared, c.param, shared.get(c.param));
        const double vs = embed_detail::fitTextSize(
            f.cr, f.font, val, maxW,
            embed_detail::clampRange(c.h * 0.16, 4.8, 8.5), 4.0);
        const double vw = embed_detail::textWidth(f.cr, f.font, val, vs);
        if (lw > maxW + 0.25 || vw > maxW + 0.25 || vs < 4.0 - 1e-6) {
          allFit = false;
        }
        smallest = std::min(smallest, std::min(ls, vs));
      }
    }
  }
  std::printf("  smallest fitted cell text: %.2f px\n", smallest);
  check(allFit, detail);
}

void testClap(const char* path) {
  if (!path || !*path) {
    std::printf("SKIP  CLAP extension test (no bundle path)\n");
    return;
  }
  void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (!lib) std::printf("dlopen error: %s\n", dlerror());
  check(lib != nullptr, "dlopen built TuneLab.clap");
  if (!lib) return;
  auto* entry =
      static_cast<const clap_plugin_entry_t*>(dlsym(lib, "clap_entry"));
  check(entry != nullptr && entry->init != nullptr &&
            entry->get_factory != nullptr,
        "clap_entry exported");
  if (!entry) {
    dlclose(lib);
    return;
  }
  check(entry->init(path), "clap_entry.init");
  const auto* factory = static_cast<const clap_plugin_factory_t*>(
      entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
  check(factory != nullptr && factory->create_plugin != nullptr,
        "CLAP plugin factory available");

  struct HostState {
    int processRequests = 0;
    int callbackRequests = 0;
    int restartRequests = 0;
  } state;
  clap_host_t host{};
  host.clap_version = CLAP_VERSION;
  host.host_data = &state;
  host.name = "tune-lab-embedded-test";
  host.vendor = "test";
  host.url = "https://example.invalid";
  host.version = "1";
  host.get_extension = [](const clap_host_t*, const char*) -> const void* {
    return nullptr;
  };
  host.request_restart = [](const clap_host_t* h) {
    static_cast<HostState*>(h->host_data)->restartRequests++;
  };
  host.request_process = [](const clap_host_t* h) {
    static_cast<HostState*>(h->host_data)->processRequests++;
  };
  host.request_callback = [](const clap_host_t* h) {
    static_cast<HostState*>(h->host_data)->callbackRequests++;
  };

  clap_plugin_t* plugin = nullptr;
  if (factory) {
    plugin = const_cast<clap_plugin_t*>(factory->create_plugin(
        factory, &host, "com.tylorismusic.tunelab"));
  }
  check(plugin != nullptr, "Tune Lab plugin created");
  if (!plugin) {
    entry->deinit();
    dlclose(lib);
    return;
  }
  check(plugin->init(plugin), "plugin init");
  auto* embed = static_cast<const reaper::EmbedUI*>(
      plugin->get_extension(plugin, reaper::kExtensionId));
  check(embed != nullptr && embed->inline_editor != nullptr,
        "cockos.reaper_embedui extension exposed");
  if (embed) {
    check(embed->inline_editor(plugin, reaper::WM_IS_SUPPORTED, nullptr,
                               nullptr) != 0,
          "CLAP WM_IS_SUPPORTED");
    check(embed->inline_editor(plugin, reaper::WM_NOBORDER, nullptr,
                               nullptr) != 0,
          "CLAP WM_NOBORDER");

    reaper::SizeHints tcp{};
    tcp.flags = 1;
    check(embed->inline_editor(plugin, reaper::WM_GETMINMAXINFO, nullptr,
                               &tcp) != 0 &&
              tcp.preferred_aspect >= 6 * 65536 &&
              tcp.preferred_aspect <= 10 * 65536 && tcp.min_width >= 210 &&
              tcp.min_height >= 48,
          "CLAP TCP WM_GETMINMAXINFO returns wide/short hints");
    reaper::SizeHints mcp{};
    mcp.flags = 2;
    check(embed->inline_editor(plugin, reaper::WM_GETMINMAXINFO, nullptr,
                               &mcp) != 0 &&
              mcp.min_width <= 92 && mcp.max_height > mcp.max_width,
          "CLAP MCP WM_GETMINMAXINFO returns vertical fallback hints");

    FakeBitmap bm420(420, 72);
    reaper::DrawInfo info420 = makeInfo(420, 72, 0, 0);
    check(embed->inline_editor(plugin, reaper::WM_PAINT, &bm420, &info420) !=
                  0 &&
              bm420.nonzero() > 0 && bm420.uniqueColors() > 4,
          "CLAP WM_PAINT renders 420x72 horizontal strip");

    FakeBitmap bm240(240, 56);
    reaper::DrawInfo info240 = makeInfo(240, 56, 0, 0);
    check(embed->inline_editor(plugin, reaper::WM_PAINT, &bm240, &info240) !=
                  0 &&
              bm240.nonzero() > 0,
          "CLAP WM_PAINT renders 240x56 compact strip");

    FakeBitmap bmV(100, 240);
    reaper::DrawInfo infoV = makeInfo(100, 240, 0, 0);
    check(embed->inline_editor(plugin, reaper::WM_PAINT, &bmV, &infoV) != 0 &&
              bmV.nonzero() > 0,
          "CLAP WM_PAINT renders 100x240 vertical fallback");

    // Mouse edit through the extension must mark shared dirty and ask the
    // host for a process call.
    const embed::Layout L = embed::buildLayout(420, 72);
    const embed::Cell* amount = embed::findCell(L, P_AMOUNT);
    check(amount != nullptr, "CLAP layout has Amount cell");
    if (amount) {
      const int x = static_cast<int>(amount->x + amount->w * 0.5);
      const int y = static_cast<int>(amount->y + amount->h * 0.5);
      reaper::DrawInfo down = makeInfo(420, 72, x, y);
      reaper::DrawInfo move = makeInfo(420, 72, x, y - 20);
      reaper::DrawInfo up = makeInfo(420, 72, x, y - 20);
      const int before = state.processRequests;
      embed->inline_editor(plugin, reaper::WM_LBUTTONDOWN, nullptr, &down);
      embed->inline_editor(plugin, reaper::WM_MOUSEMOVE, nullptr, &move);
      embed->inline_editor(plugin, reaper::WM_LBUTTONUP, nullptr, &up);
      check(state.processRequests > before,
            "CLAP mouse edit requests host process");
    }
  }
  plugin->destroy(plugin);
  entry->deinit();
  dlclose(lib);
}

} // namespace

int main(int argc, char** argv) {
  const char* clapPath = argc > 1 ? argv[1] : "";
  const std::string fontDir =
      argc > 2 ? argv[2] : std::string("assets/fonts");
  testLayouts();
  testSizeHints();
  testPaint();
  testInteraction();
  testValueFormattingAndStatus();
  testFontFits(fontDir);
  testClap(clapPath);
  std::printf("%d failure(s)\n", gFailures);
  return gFailures == 0 ? 0 : 1;
}
