#include <cmath>
#include <cairo.h>
#include <cstdlib>
#include <string>
#include "presets.hpp"
#include "ui/panel.hpp"
int main(int argc, char** argv) {
  using namespace tune;
  const std::string out = argc > 2 ? argv[2] : "tune-lab.png";
  Panel panel;
  panel.loadFont("./assets/fonts");
  Shared shared;
  PanelState state;
  panel.applyPreset(shared, state, 0);
  cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kPanelWidth, kPanelHeight);
  cairo_t* cr = cairo_create(surf);
  panel.tick(shared, state);
  panel.draw(cr, shared, state);   // lays out the widgets before any hit test
  if (argc > 1) {
    const std::string mode = argv[1];
    double cx = 0, cy = 0;
    if (mode == "key") { cx = 510; cy = 111; }
    else if (mode == "scale") { cx = 655; cy = 111; }
    if (cx > 0) {
      panel.pointerMove(shared, state, cx, cy);
      panel.pointerDown(shared, state, cx, cy);
      panel.pointerMove(shared, state, cx, cy + 78);
    }
  }
  shared.detectedMidi.store(57.2f);
  shared.targetMidi.store(57.0f);
  shared.cents.store(18.0f);
  shared.confidence.store(0.92f);
  shared.correctionCents.store(-18.0f);
  shared.note.store(57);
  for (int i = 0; i < kScopeSize; ++i) {
    shared.scopePitch[i].store(57.0f + 0.5f * std::sin(i * 0.25f));
  }
  shared.scopeHead.store(0);
  panel.tick(shared, state);
  panel.draw(cr, shared, state);
  cairo_surface_write_to_png(surf, out.c_str());
  cairo_destroy(cr);
  cairo_surface_destroy(surf);
  return 0;
}
