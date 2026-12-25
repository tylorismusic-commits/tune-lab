// Tune Lab — REAPER TCP/MCP embedded layout
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Geometry only.  The REAPER TCP slot is horizontal and short (roughly 8:1),
// so it gets a single-row live strip with a compact two-row fallback at the
// narrow end of the allowed width.  MCP and tall/narrow slots get a compact
// vertical fallback so they are still usable rather than a broken stub.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "params.hpp"

namespace tune {
namespace embed {

enum class Kind { Knob, Pill };

struct Cell {
  Kind kind = Kind::Knob;
  uint32_t param = 0;
  const char* label = "";
  double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
};

struct Rect {
  double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
};

struct Layout {
  double width = 0.0;
  double height = 0.0;
  double pad = 0.0;
  bool vertical = false;
  bool oneRow = false;
  Rect powerRect;
  Rect noteRect;
  Rect meterRect;
  Rect statusRect;
  std::vector<Cell> cells;
};

inline double clampd(double v, double lo, double hi) {
  return std::max(lo, std::min(v, hi));
}

inline const Cell* findCell(const Layout& L, uint32_t param) {
  for (const Cell& c : L.cells) {
    if (c.param == param) return &c;
  }
  return nullptr;
}

// Same ceiling used by the CLAP side size hints.
constexpr double kHorizontalMinWidth = 200.0;
constexpr double kOneRowMinWidth = 400.0;

inline bool usesVertical(double W, double H) {
  return W < kHorizontalMinWidth || H > W * 0.9;
}

inline Layout buildOneRow(double W, double H) {
  Layout L;
  L.width = W;
  L.height = H;
  L.vertical = false;
  L.oneRow = true;
  const double pad = clampd(W * 0.012, 4.0, 8.0);
  const double gap = clampd(W * 0.008, 2.5, 5.0);
  L.pad = pad;
  const double top = pad;
  const double innerH = std::max(8.0, H - 2.0 * pad);
  const double usableW = std::max(20.0, W - 2.0 * pad);

  double powerW = clampd(innerH * 0.44, 20.0, 34.0);
  double ksW = clampd(W * 0.145, 52.0, 110.0);
  double corrW = clampd(W * 0.105, 38.0, 78.0);
  double noteW = clampd(W * 0.16, 58.0, 150.0);
  double meterW = clampd(W * 0.175, 64.0, 180.0);
  const double knobMinTotal = 4.0 * 22.0;
  const double fixed = powerW + ksW + corrW + noteW + meterW + 5.0 * gap;
  if (fixed + knobMinTotal > usableW) {
    const double avail = std::max(1.0, usableW - 5.0 * gap - knobMinTotal);
    const double base = powerW + ksW + corrW + noteW + meterW;
    const double f = std::min(1.0, avail / std::max(1.0, base));
    powerW *= f;
    ksW *= f;
    corrW *= f;
    noteW *= f;
    meterW *= f;
  }

  double x = pad;
  L.powerRect = {x, top, powerW, innerH};
  x += powerW + gap;

  const double pyGap = std::min(2.5, innerH * 0.06);
  const double pillH = std::max(4.0, (innerH - pyGap) * 0.5);
  L.cells.push_back({Kind::Pill, P_KEY, "KEY", x, top, ksW, pillH});
  L.cells.push_back(
      {Kind::Pill, P_SCALE, "SCALE", x, top + pillH + pyGap, ksW, pillH});
  x += ksW + gap;

  const double corrH = clampd(innerH * 0.42, 18.0, 28.0);
  L.cells.push_back({Kind::Pill, P_CORRECT, "CORRECT", x,
                     top + (innerH - corrH) * 0.5, corrW, corrH});
  x += corrW + gap;

  L.noteRect = {x, top, noteW, innerH};
  x += noteW + gap;
  L.meterRect = {x, top, meterW, innerH};
  x += meterW + gap;

  const double knobsW = std::max(1.0, pad + usableW - x);
  const double cellW = knobsW / 4.0;
  static const uint32_t params[4] = {P_AMOUNT, P_RETUNE, P_TOLERANCE, P_MIX};
  static const char* labels[4] = {"AMT", "RTN", "TOL", "MIX"};
  for (int i = 0; i < 4; ++i) {
    L.cells.push_back({Kind::Knob, params[i], labels[i],
                       x + i * cellW, top, cellW, innerH});
  }
  L.statusRect = {L.meterRect.x, L.meterRect.y, L.meterRect.w,
                  L.meterRect.h * 0.22};
  return L;
}

inline Layout buildTwoRow(double W, double H) {
  Layout L;
  L.width = W;
  L.height = H;
  L.vertical = false;
  L.oneRow = false;
  const double pad = clampd(W * 0.014, 3.5, 6.0);
  const double gap = clampd(W * 0.012, 3.0, 5.0);
  L.pad = pad;
  const double top = pad;
  const double usableW = std::max(20.0, W - 2.0 * pad);
  const double usableH = std::max(14.0, H - 2.0 * pad);
  const double rowGap = clampd(H * 0.045, 2.5, 4.0);
  double row1H = clampd(usableH * 0.31, 14.0, 26.0);
  if (row1H > usableH - 12.0 - rowGap) {
    row1H = std::max(8.0, usableH - 12.0 - rowGap);
  }
  const double row2H = std::max(6.0, usableH - row1H - rowGap);

  double powerW = clampd(row1H, 15.0, 24.0);
  double keyW = clampd(W * 0.11, 24.0, 50.0);
  double scaleW = clampd(W * 0.21, 44.0, 100.0);
  double corrW = clampd(W * 0.16, 34.0, 74.0);
  const double row1Fixed = powerW + keyW + scaleW + corrW + 4.0 * gap;
  if (row1Fixed + 28.0 > usableW) {
    const double avail = std::max(1.0, usableW - 4.0 * gap - 28.0);
    const double base = powerW + keyW + scaleW + corrW;
    const double f = std::min(1.0, avail / std::max(1.0, base));
    powerW *= f;
    keyW *= f;
    scaleW *= f;
    corrW *= f;
  }

  double x = pad;
  L.powerRect = {x, top, powerW, row1H};
  x += powerW + gap;
  L.cells.push_back({Kind::Pill, P_KEY, "KEY", x, top, keyW, row1H});
  x += keyW + gap;
  L.cells.push_back({Kind::Pill, P_SCALE, "SCALE", x, top, scaleW, row1H});
  x += scaleW + gap;
  L.cells.push_back(
      {Kind::Pill, P_CORRECT, "CORRECT", x, top, corrW, row1H});
  x += corrW + gap;
  L.statusRect = {x, top, std::max(4.0, pad + usableW - x), row1H};

  const double y = top + row1H + rowGap;
  double noteW = clampd(W * 0.155, 34.0, 110.0);
  double meterW = clampd(W * 0.16, 36.0, 110.0);
  const double knobMinTotal = 4.0 * 18.0;
  const double row2Fixed = noteW + meterW + 2.0 * gap;
  if (row2Fixed + knobMinTotal > usableW) {
    const double avail = std::max(1.0, usableW - 2.0 * gap - knobMinTotal);
    const double base = noteW + meterW;
    const double f = std::min(1.0, avail / std::max(1.0, base));
    noteW *= f;
    meterW *= f;
  }
  double rx = pad;
  L.noteRect = {rx, y, noteW, row2H};
  rx += noteW + gap;
  L.meterRect = {rx, y, meterW, row2H};
  rx += meterW + gap;
  const double knobsW = std::max(1.0, pad + usableW - rx);
  const double cellW = knobsW / 4.0;
  static const uint32_t params[4] = {P_AMOUNT, P_RETUNE, P_TOLERANCE, P_MIX};
  static const char* labels[4] = {"AMT", "RTN", "TOL", "MIX"};
  for (int i = 0; i < 4; ++i) {
    L.cells.push_back({Kind::Knob, params[i], labels[i],
                       rx + i * cellW, y, cellW, row2H});
  }
  return L;
}

inline Layout buildVertical(double W, double H) {
  Layout L;
  L.width = W;
  L.height = H;
  L.vertical = true;
  L.oneRow = false;
  const double pad = clampd(W * 0.055, 3.0, 10.0);
  const double g = clampd(W * 0.035, 2.0, 5.0);
  L.pad = pad;
  const double top = pad;
  const double bottom = std::max(top + 10.0, H - pad);
  const double iw = std::max(10.0, W - 2.0 * pad);
  const double ih = std::max(10.0, bottom - top);

  double headerH = clampd(ih * 0.10, 10.0, 24.0);
  double tuneH = clampd(ih * 0.30, 24.0, 140.0);
  double pillH = clampd(ih * 0.08, 12.0, 24.0);
  double fixed = headerH + tuneH + 2.0 * pillH + 4.0 * g;
  double knobArea = ih - fixed;
  if (knobArea < 16.0 && ih > 4.0 * g + 16.0) {
    const double pieces = std::max(1e-6, headerH + tuneH + 2.0 * pillH);
    const double scale =
        std::max(0.0, (ih - 4.0 * g - 16.0) / pieces);
    headerH *= scale;
    tuneH *= scale;
    pillH *= scale;
    fixed = headerH + tuneH + 2.0 * pillH + 4.0 * g;
    knobArea = std::max(0.0, ih - fixed);
  }

  double y = top;
  L.powerRect = {pad, y, headerH, headerH};
  y += headerH + g;

  const double innerGap = std::min(3.0, g);
  const double noteH = std::max(0.0, (tuneH - innerGap) * 0.62);
  const double meterH = std::max(0.0, tuneH - innerGap - noteH);
  L.noteRect = {pad, y, iw, noteH};
  L.meterRect = {pad, y + noteH + innerGap, iw, meterH};
  y += tuneH + g;

  const double keyW = clampd(iw * 0.30, 22.0, 64.0);
  L.cells.push_back({Kind::Pill, P_KEY, "KEY", pad, y, keyW, pillH});
  L.cells.push_back({Kind::Pill, P_SCALE, "SCALE", pad + keyW + g, y,
                     std::max(1.0, iw - keyW - g), pillH});
  y += pillH + g;
  L.cells.push_back({Kind::Pill, P_CORRECT, "CORRECT", pad, y, iw, pillH});
  y += pillH + g;

  const double rem = std::max(0.0, bottom - y);
  const double rowGap = std::min(g, rem * 0.04);
  const double rowH = std::max(1.0, (rem - rowGap) * 0.5);
  const double colW = std::max(1.0, (iw - g) * 0.5);
  static const uint32_t params[4] = {P_AMOUNT, P_RETUNE, P_TOLERANCE, P_MIX};
  static const char* labels[4] = {"AMOUNT", "RETUNE", "TOL", "MIX"};
  for (int i = 0; i < 4; ++i) {
    const int col = i % 2;
    const int row = i / 2;
    const double cx = pad + col * (colW + g);
    const double cy = y + row * (rowH + rowGap);
    double ch = rowH;
    if (cy + ch > bottom + 0.01) {
      ch = std::max(1.0, bottom - cy);
    }
    L.cells.push_back(
        {Kind::Knob, params[i], labels[i], cx, cy, colW, ch});
  }
  L.statusRect = {L.meterRect.x, L.meterRect.y, L.meterRect.w,
                  L.meterRect.h * 0.3};
  return L;
}

inline Layout buildLayout(double W, double H) {
  if (W <= 0.0 || H <= 0.0) return Layout{};
  if (usesVertical(W, H)) return buildVertical(W, H);
  if (W >= kOneRowMinWidth) return buildOneRow(W, H);
  return buildTwoRow(W, H);
}

} // namespace embed
} // namespace tune
