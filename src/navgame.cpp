#include "game.h"
#include "navdraw.h"
#include "settings.h"
#include "catacurse.h"
#include "window.h"
#include <cmath>
#include <sstream>
#include <algorithm>

/* Snakeskin: the game's side of navigation drawing (see navdraw.cpp).
 *
 * The HUD minimap: about 40 x 36 world tiles round you at 4 pixels a tile,
 * drawn from your chart (uncharted water black), scrolling smoothly as you
 * sail rather than jumping a league at a time.  Your boat is an arrow the way
 * she's heading, the marked harbor has a pin in it.  No routes and no arrows
 * pointing the way (the user's call): the chart shows where, you find how.
 */

namespace {

// Where you are in world tiles, to a fraction of a tile
void world_pos(Game &g, float &wx, float &wy)
{
  Tripoint abs = (g.aboard && g.boat.exists) ? g.boat.pos : g.to_absolute(g.player->pos);
  wx = (abs.x + 0.5f) / SUBMAP_SIZE;
  wy = (abs.y + 0.5f) / SUBMAP_SIZE;
}

const int NCR[17][3] = {
  {0, 0, 0}, {192, 192, 192}, {192, 0, 0}, {0, 160, 0}, {0, 0, 200},
  {0, 160, 160}, {180, 0, 180}, {150, 90, 20}, {96, 96, 96},
  {255, 255, 255}, {255, 80, 80}, {80, 255, 80}, {90, 140, 255},
  {90, 255, 255}, {255, 140, 200}, {255, 255, 80}, {0, 0, 0},
};

unsigned int ncol(int c)
{
  const int* q = NCR[c & 15];
  return (q[0] << 16) | (q[1] << 8) | q[2];
}

} // namespace

static const int MINIMAP_ZOOMS[3] = { 24, 12, 4 }, MINIMAP_SEA[3] = { 12, 8, 4 };        // close, middling, wide; and aboard

void Game::draw_pixel_minimap()
{
  Perf_timer pt(PERF_MINIMAP);
  survey_ground();
  if (!mm_on || !worldmap || !player || !pixel_screen_ok()) return;
  ensure_chart();
  History &h = worldmap->history;
  int fw, fh;
  get_font_size(fw, fh);
  int X0 = (w_map->sizex() + mm_x) * fw, Y0 = mm_y * fh;
  int W = mm_w * fw, H = mm_h * fh;
  tiles_sync();
  Pix P(X0, Y0, X0 + W, Y0 + H);
// Snakeskin: off the ground (a cellar, a cave, upstairs) the minimap is a
// close map of that level - what you've seen of it, 4 pixels a tile
  if (!aboard && player->pos.z != 0) {
    draw_level_minimap(P, X0, Y0, W, H);
    tiles_sync();
    return;
  }
  const int ppt = (aboard ? MINIMAP_SEA : MINIMAP_ZOOMS)[SETTINGS.opt[OPT_MINIMAP]];      // ashore you see the houses
  float wx, wy;
  world_pos(*this, wx, wy);
  float mx = X0 + W / 2.0f, my = Y0 + H / 2.0f;
#define MX(t) (mx + ((t) - wx) * ppt)
#define MY(t) (my + ((t) - wy) * ppt)
  draw_chart_ground(P, worldmap, X0, Y0, W, H, wx - 0.5f, wy - 0.5f, ppt);
// Harbors you know
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &st = h.settlements[s];
    if (st.state != SETTLEMENT_ALIVE || !known_harbors.count(s)) continue;
    float x = MX(st.pos.x + 0.5f), y = MY(st.pos.y + 0.5f);
    if (ppt >= TOWN_SCALE && worldmap->surveyed(st.pos.x, st.pos.y)) draw_town_flag(P, x, y, h.factions[st.faction].rgb);
    else draw_settlement(P, settlement_icon(st), x, y, h.factions[st.faction].rgb, ppt < TOWN_SCALE);
    if (attacks_on_sight(st.faction)) draw_chart_icon(P, ICON_HOSTILE, x - 4, y + 3);
  }
  Point target(-9, -9);
  if (nav_target >= 0 && nav_target < h.settlements.size()) {
    target = h.settlements[nav_target].pos;
  }
// Abandoned places
  for (int i = 0; i < worldmap->landmarks.size(); i++) {
    Worldmap::Landmark &L = worldmap->landmarks[i];
    if (!worldmap->seen(L.pos.x, L.pos.y)) continue;
    bool above = ppt >= TOWN_SCALE && worldmap->surveyed(L.pos.x, L.pos.y);
    draw_chart_icon(P, ICON_PLACE, MX(L.pos.x + 0.5f), MY(L.pos.y + (above ? 0 : 0.5f)), landmark_colour(L.difficulty));
  }
// Notes you put on the chart
  for (int i = 0; i < sea_notes.size(); i++) {
    if (sea_notes[i].kind != 3 || sea_notes[i].mark != 1) continue;
    float x = MX(sea_notes[i].chart.x + 0.5f), y = MY(sea_notes[i].chart.y + 0.5f);
    draw_chart_icon(P, ICON_NOTE, x, y);
  }
// Cargo destinations
  for (int i = 0; i < contracts.size(); i++) {
    int s = contracts[i].to;
    if (s < 0 || contracts[i].crates <= 0 || s >= h.settlements.size()) continue;
    Point p = h.settlements[s].pos;
    draw_chart_icon(P, ICON_CARGO, MX(p.x + 0.5f) + 5, MY(p.y + 0.5f) + 4);
  }
// The marked harbor: a pin, when it's in view
  if (target.x != -9) {
    draw_chart_icon(P, ICON_TARGET, MX(target.x + 0.5f) - 2, MY(target.y + 0.5f) - 2);
  }
// You
  if (aboard && boat.exists) {
    P.arrow(mx, my, boat.headx, boat.heady, 6.5f, 0xE8E8E0);
  } else {
    draw_chart_icon(P, ICON_YOU, mx, my);
  }
// North, top left, so the minimap is never read upside down
  P.text(X0 + 3, Y0 + 2, "N", 0xC8D2E0);
#undef MX
#undef MY
  tiles_sync();
}

// Snakeskin: the level you're on, close up.  Remembered tiles only.
static unsigned int level_pixel(Tile* t)
{
  if (!t || !t->terrain) return 0x000000;
  const std::string &n = t->terrain->name;
  if (n == "iron vein")  return 0xA4483A;
  if (n == "coal seam")  return 0x26262C;
  if (n == "gem pocket") return 0x9FE6F0;
  if (t->terrain->has_flag(TF_STAIRS_UP))   return 0xF2D45C;
  if (t->terrain->has_flag(TF_STAIRS_DOWN)) return 0xC88A2E;
  if (t->terrain->has_flag(TF_WATER))       return 0x2E62A8;
  if (t->terrain->has_flag(TF_OPEN_SPACE))  return 0x0C121C;
  if (n == "grass" || n == "tall grass" || n == "dry grass" || n == "wildflowers" || n == "bluebells" ||
      n == "heather" || n == "underbrush") return 0x4E5C2A;
  if (n.find("tree") != std::string::npos || n.find(" oak") != std::string::npos) return 0x2C4620;
  if (n.find("sand") != std::string::npos) return 0x8A7448;
  if (n.find("dirt") != std::string::npos || n == "mud") return 0x5E4630;
  if (n.find("pavement") != std::string::npos) return 0x46464A;
  if (n == "packed earth") return 0x3C2B1E;
  if (n == "solid rock")   return 0x3A3B42;
  if (t->move_cost() == 0) {
    return n.find("wood") != std::string::npos ? 0x6E5234 : 0x5A5A60;   // walls
  }
  if (t->furniture.is_real()) return 0x8C7A58;
  if (n == "earth floor") return 0x7C5E40;
  if (n == "cave floor" || n == "rock floor" || n == "rubble") return 0x77777E;
  return 0x9A8A6A;                               // other floors
}

void Game::draw_level_minimap(Pix &P, int X0, int Y0, int W, int H)
{
  const int ppt = 4;
  P.rect(X0, Y0, W, H, 0x000000);
  float mx = X0 + W / 2.0f, my = Y0 + H / 2.0f;
  int hx = W / (2 * ppt) + 1, hy = H / (2 * ppt) + 1;
  int z = player->pos.z;
  for (int dx = -hx; dx <= hx; dx++) {
    for (int dy = -hy; dy <= hy; dy++) {
      Tripoint loc(player->pos.x + dx, player->pos.y + dy, z);
      Tile* t = memory_at(to_absolute(loc)) ? map->get_tile(loc) : NULL;
      int lower = z > 0 && (!t || !t->terrain || t->terrain->has_flag(TF_OPEN_SPACE)) ? known_below(loc) : z;
      if (!t && lower == z) continue;
      int sx = (int)floor(mx + (dx - 0.5f) * ppt), sy = (int)floor(my + (dy - 0.5f) * ppt);
      unsigned int c = level_pixel(lower == z ? t : map->get_tile(loc.x, loc.y, lower));
      if (lower != z) c = (c >> 1) & 0x7F7F7F;                  // a floor further down
      P.rect(sx, sy, ppt, ppt, c);
    }
  }
  P.disc(mx, my, 3.5f, 0x000000);
  P.disc(mx, my, 2.2f, 0xFFFFFF);
  P.text(X0 + 3, Y0 + 2, "N", 0xC8D2E0);
  std::string lbl = z < 0 ? "Below ground " + std::to_string(-z) :
                            "Floor " + std::to_string(z + 1);
  int fw, fh;
  get_font_size(fw, fh);
  P.text(X0 + 3, Y0 + H - fh - 2, lbl, 0xC8D2E0);
}

// Chart a whole island's outline, and `margin` leagues of water round it
void Game::reveal_island(int id, int margin)
{
  if (chart.empty() || !worldmap || id < 0 || id == worldmap->get_mainland_id()) {
    return;
  }
  std::vector<Point> pts = worldmap->get_island_points(id);
  const int W = WORLDMAP_SIZE;
  for (int i = 0; i < pts.size(); i++) {
    for (int dx = -margin; dx <= margin; dx++) {
      for (int dy = -margin; dy <= margin; dy++) {
        if (dx * dx + dy * dy > margin * margin + margin) continue;
        int x = pts[i].x + dx, y = pts[i].y + dy;
        if (x < 0 || y < 0 || x >= W || y >= W) continue;
        if (chart[x * W + y] == CHART_NONE) chart[x * W + y] = CHART_OUTLINE;
      }
    }
  }
}
