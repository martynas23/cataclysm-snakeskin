#ifndef _NAVDRAW_H_
#define _NAVDRAW_H_

#include <string>

/* Deadwater: navigation drawn in pixels - the sea chart (M), the HUD minimap
 * and the waypoint arrow in the play view all use these.  See navdraw.cpp.
 */

class Worldmap;

// Is there a pixel back buffer and a known font size to draw with?
bool pixel_screen_ok();

// One world tile's colour, as the worldgen map draws it: sea (shallows round
// coasts; rough water if `rough`), land shaded by height and lit from the
// north-west, with its terrain tinted in.
unsigned int world_pixel(Worldmap* wm, int x, int y, bool rough);

// A clipped view onto the back buffer
struct Pix
{
  unsigned int* px;
  int w, h;                     // the whole buffer
  int x0, y0, x1, y1;           // the clip rectangle
  Pix(int cx0, int cy0, int cx1, int cy1);
  bool in(int x, int y) const;
  void put(int x, int y, unsigned int c) const;
  void blend(int x, int y, unsigned int c, int a) const;
  void rect(int x, int y, int w, int h, unsigned int c) const;
  void disc(float cx, float cy, float r, unsigned int c) const;
  void ring(float cx, float cy, float r, float thick, unsigned int c) const;
  void line(float ax, float ay, float bx, float by, float thick,
            unsigned int c) const;
  void tri(float ax, float ay, float bx, float by, float cx, float cy,
           unsigned int c) const;
  void arrow(float cx, float cy, float ux, float uy, float s,
             unsigned int fill) const;    // outlined in black
  void diamond(float cx, float cy, float r, unsigned int fill) const;
  void square(float cx, float cy, int size, unsigned int fill, bool hollow) const;
// Outlined text, only if it fits inside the clip; returns false if not
  bool text(int x, int y, const std::string &s, unsigned int rgb) const;
};

// A dashed route line through points (screen coordinates), outlined
void pix_route(const Pix &p, const float* xs, const float* ys, int n,
               float thick, unsigned int col);

// The sea chart's map area, drawn from the chart_* overlays on `wm`.
// (cx, cy): the world tile under the cursor, drawn at the area's centre.
// ppt: pixels per world tile.
void draw_chart_pixels(Worldmap* wm, int px, int py, int pw, int ph,
                       int cx, int cy, int ppt, bool labels);

#endif
