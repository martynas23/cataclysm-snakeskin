#ifndef _NAVDRAW_H_
#define _NAVDRAW_H_

#include <string>
#include "geometry.h"

/* Snakeskin: navigation drawn in pixels - the sea chart (M) and the HUD
 * minimap use these.  See navdraw.cpp.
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


// A tile's colour as the player's chart has it: land you've only been told of
// is a shoreline round the dark
unsigned int chart_pixel(Worldmap* world, int x, int y);

// The sea chart's map area, drawn from the chart_* overlays on `wm`.
// (cx, cy): the world tile at the area's centre.  ppt: pixels per world tile.
struct Chart_look
{
  bool labels;
  Point cursor;                 // the tile the brackets go round (x < 0: none)
  int people;                   // whose waters are marked out (-1: nobody's)
  Chart_look(bool names = true) : labels(names), cursor(-1, -1), people(-1) { }
};
void draw_chart_pixels(Worldmap* wm, int px, int py, int pw, int ph,
                       int cx, int cy, int ppt, const Chart_look &look);

// Its ground alone.  (cx, cy) to a fraction of a tile, whole numbers being tile centres; people:
// whose waters to mark out (chart_waters filled in), or -1
void draw_chart_ground(const Pix &P, Worldmap* wm, int px, int py, int pw, int ph,
                       float cx, float cy, int ppt, int people = -1);

// The marks on the chart, the minimap and in the legend: the same pictures everywhere.
// rgb: a settlement's flag, a place's danger (landmark_colour), you aboard (not 0) or ashore
const int SURVEY_SIDE = 24;          // squares along a league (survey.cpp)
const int TOWN_SCALE = 12;           // from so many pixels a league a town is drawn as it is
enum Chart_icon { ICON_YOU, ICON_TARGET, ICON_CAMP, ICON_HAMLET, ICON_VILLAGE, ICON_TOWN, ICON_RUINS,
                  ICON_HOSTILE, ICON_CARGO, ICON_PLACE, ICON_BOAT, ICON_NOTE, ICON_TOLD };
void draw_chart_icon(const Pix &P, int icon, float x, float y, unsigned int rgb = 0);
struct Hist_settlement;
int settlement_icon(Hist_settlement &s);         // by its size, or ruins
void draw_settlement(const Pix &P, int icon, float x, float y, unsigned int flag, bool small,
                     int big = 1);
void draw_town_flag(const Pix &P, float x, float y, unsigned int rgb);   // over a town drawn as it is
unsigned int landmark_colour(int difficulty);

#endif
