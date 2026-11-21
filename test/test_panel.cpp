#include <cairo.h>
#include <cstdio>
#include "ui/panel.hpp"
using namespace tune;
int main() {
  Panel panel;
  panel.loadFont("./assets/fonts");
  Shared s;
  PanelState state;
  cairo_surface_t* surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kPanelWidth, kPanelHeight);
  cairo_t* cr = cairo_create(surf);
  panel.draw(cr, s, state);
  if (panel.widgetRects().empty()) {
    std::printf("no widgets\n");
    return 1;
  }
  panel.applyPreset(s, state, 0);
  if (s.get(P_AMOUNT) <= 0.0) {
    std::printf("preset apply failed\n");
    return 1;
  }
  panel.pointerDown(s, state, 220, 110, false);
  if (s.get(P_MANUAL) <= 0.5) {
    std::printf("manual mode failed\n");
    return 1;
  }
  panel.pointerDown(s, state, 44 + 24 * 12.6, 560, false);
  if (s.get(P_NOTE) < 59 || s.get(P_NOTE) > 61) {
    std::printf("keyboard note failed: %.0f\n", s.get(P_NOTE));
    return 1;
  }
  panel.draw(cr, s, state);
  cairo_destroy(cr);
  cairo_surface_destroy(surf);
  std::printf("tune panel ok\n");
  return 0;
}
