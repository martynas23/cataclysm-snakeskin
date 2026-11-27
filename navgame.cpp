#include "game.h"
#include "navdraw.h"
#include "catacurse.h"
#include "window.h"
#include <cmath>
#include <sstream>
#include <algorithm>

/* Deadwater: the game's side of navigation drawing (see navdraw.cpp).
 *
 * The HUD minimap: about 40 x 36 world tiles round you at 4 pixels a tile,
 * drawn from your chart (uncharted water hatched), scrolling smoothly as you
 * sail rather than jumping a league at a time.  Your boat is an arrow the way
 * she's heading; the route a dashed gold line; the marked harbor a magenta
 * ring, or - when it's off the edge - a magenta arrow on the rim pointing at it.
 *
 * The play view gets the same magenta arrow at its edge, pointing at the next
 * stretch of the route (or the harbor itself ashore), with the name and the
 * distance beside it.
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

void Game::draw_pixel_minimap()
{
  if (!mm_on || !worldmap || !player || !pixel_screen_ok()) return;
  ensure_chart();
  History &h = worldmap->history;
  int fw, fh;
  get_font_size(fw, fh);
  int X0 = (w_map->sizex() + mm_x) * fw, Y0 = mm_y * fh;
  int W = mm_w * fw, H = mm_h * fh;
  tiles_sync();
  Pix P(X0, Y0, X0 + W, Y0 + H);
  const int ppt = 4;
  float wx, wy;
  world_pos(*this, wx, wy);
  float mx = X0 + W / 2.0f, my = Y0 + H / 2.0f;
#define MX(t) (mx + ((t) - wx) * ppt)
#define MY(t) (my + ((t) - wy) * ppt)
  int hx = W / (2 * ppt) + 2, hy = H / (2 * ppt) + 2;
  int cx = (int)floor(wx), cy = (int)floor(wy);
  for (int tx = cx - hx; tx <= cx + hx; tx++) {
    for (int ty = cy - hy; ty <= cy + hy; ty++) {
      int sx = (int)floor(MX(tx)), sy = (int)floor(MY(ty));
      bool inb = tx >= 0 && ty >= 0 && tx < WORLDMAP_SIZE && ty < WORLDMAP_SIZE;
      if (inb && worldmap->charted(tx, ty)) {
        P.rect(sx, sy, ppt, ppt, world_pixel(worldmap, tx, ty, true));
      } else {
        for (int yy = sy; yy < sy + ppt; yy++) {
          for (int xx = sx; xx < sx + ppt; xx++) {
            if (!inb) P.put(xx, yy, 0x05080E);
            else P.put(xx, yy, ((xx + yy) % 6 == 0) ? 0x2A2F3C : 0x161921);
          }
        }
      }
    }
  }
// Harbors you know
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &st = h.settlements[s];
    if (st.state != SETTLEMENT_ALIVE || !known_harbors.count(s)) continue;
    P.square(MX(st.pos.x + 0.5f), MY(st.pos.y + 0.5f), 4,
             ncol(h.factions[st.faction].color), false);
  }
// The route ahead of you
  Point target(-9, -9);
  if (nav_target >= 0 && nav_target < h.settlements.size()) {
    target = h.settlements[nav_target].pos;
  }
  if (target.x != -9 && !nav_route.empty()) {
    int closest = 0, best = 9999;
    Point here = player_world_tile();
    for (int i = 0; i < nav_route.size(); i++) {
      int d = rl_dist(here, nav_route[i]);
      if (d <= best) { best = d; closest = i; }
    }
    std::vector<float> xs, ys;
    xs.push_back(mx);
    ys.push_back(my);
    for (int i = closest; i < nav_route.size(); i++) {
      xs.push_back(MX(nav_route[i].x + 0.5f));
      ys.push_back(MY(nav_route[i].y + 0.5f));
    }
    xs.push_back(MX(target.x + 0.5f));
    ys.push_back(MY(target.y + 0.5f));
    pix_route(P, &xs[0], &ys[0], xs.size(), 2.0f, 0xFFD84A);
  }
// Cargo destinations
  for (int i = 0; i < contracts.size(); i++) {
    int s = contracts[i].to;
    if (s < 0 || contracts[i].crates <= 0 || s >= h.settlements.size()) continue;
    Point p = h.settlements[s].pos;
    P.diamond(MX(p.x + 0.5f), MY(p.y + 0.5f) - 5, 3.5f, 0xFFE040);
  }
// The marked harbor: a ring if it's in view, else an arrow on the rim
  if (target.x != -9) {
    float tx = MX(target.x + 0.5f), ty = MY(target.y + 0.5f);
    if (tx > X0 + 6 && ty > Y0 + 6 && tx < X0 + W - 6 && ty < Y0 + H - 6) {
      P.ring(tx, ty, 6.0f, 4.0f, 0x000000);
      P.ring(tx, ty, 6.0f, 2.0f, 0xFF4FD8);
    } else {
      float dx = tx - mx, dy = ty - my, d = sqrt(dx * dx + dy * dy);
      if (d > 0) {
        dx /= d;
        dy /= d;
        float hw = W / 2.0f - 9, hh = H / 2.0f - 9;
        float t = std::min(fabs(dx) > 1e-4f ? hw / fabs(dx) : 1e9f,
                           fabs(dy) > 1e-4f ? hh / fabs(dy) : 1e9f);
        P.arrow(mx + dx * t, my + dy * t, dx, dy, 6.5f, 0xFF4FD8);
      }
    }
  }
// You
  if (aboard && boat.exists) {
    P.arrow(mx, my, boat.headx, boat.heady, 6.5f, 0xFFFFFF);
  } else {
    P.disc(mx, my, 4.5f, 0x000000);
    P.disc(mx, my, 3.0f, 0xFFFFFF);
  }
// North, top left, so the minimap is never read upside down
  P.text(X0 + 3, Y0 + 2, "N", 0xC8D2E0);
#undef MX
#undef MY
  tiles_sync();
}

// The play view's waypoint arrow (tiles mode).  pw, ph: the view in pixels.
void Game::draw_waypoint_arrow(int pw, int ph)
{
  if (nav_target < 0 || !worldmap || !player) return;
  History &h = worldmap->history;
  if (nav_target >= h.settlements.size()) return;
  Point harbor = h.settlements[nav_target].pos;
  Point aim = (aboard && nav_aim.x >= 0) ? nav_aim : harbor;
  float wx, wy;
  world_pos(*this, wx, wy);
  float dx = aim.x + 0.5f - wx, dy = aim.y + 0.5f - wy;
  float d = sqrt(dx * dx + dy * dy);
  if (d < 0.35f) return;                       // right on it
  dx /= d;
  dy /= d;
  int fw, fh;
  get_font_size(fw, fh);
  tiles_sync();
  Pix P(0, 0, pw, ph);
  float hw = pw / 2.0f - 30, hh = ph / 2.0f - 30;
  float t = std::min(fabs(dx) > 1e-4f ? hw / fabs(dx) : 1e9f,
                     fabs(dy) > 1e-4f ? hh / fabs(dy) : 1e9f);
  float ax = pw / 2.0f + dx * t, ay = ph / 2.0f + dy * t;
  P.disc(ax, ay, 19.0f, 0x000000);
  P.disc(ax, ay, 17.5f, 0x2A1030);
  P.arrow(ax, ay, dx, dy, 12.0f, 0xFF4FD8);
  std::stringstream ss;
  ss << h.settlements[nav_target].name << " " <<
        rl_dist(player_world_tile(), harbor) << " lg";
  std::string s = ss.str();
  int tw = fw * s.size();
  int lx = (int)(ax - dx * 30 - tw / 2.0f), ly = (int)(ay - dy * 30 - fh / 2.0f);
  lx = std::max(4, std::min(pw - tw - 4, lx));
  ly = std::max(4, std::min(ph - fh - 4, ly));
  P.text(lx, ly, s, 0xFF9BEA);
  tiles_sync();
}

// Chart a whole island, and `margin` leagues of water round it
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
        if (x >= 0 && y >= 0 && x < W && y < W) chart[x * W + y] = 1;
      }
    }
  }
}
