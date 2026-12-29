#include "navdraw.h"
#include "game.h"
#include "worldmap.h"
#include "history.h"
#include "catacurse.h"
#include "geometry.h"
#include <cmath>
#include <algorithm>
#include <vector>
#include <sstream>

/* Snakeskin: navigation in pixels.
 *
 * world_pixel() is the one place a world tile gets its colour; the worldgen
 * screen, the sea chart and the minimap all use it, so they match.
 *
 * Uncharted water is left black.
 * The marked harbor is a magenta ring, cargo destinations yellow diamonds, harbors squares in their
 * owner's colour (hollow grey for ruins), and your boat a white arrow
 * pointing the way she's heading.
 */

namespace {

const int NC_RGB[17][3] = {
  {0, 0, 0}, {192, 192, 192}, {192, 0, 0}, {0, 160, 0}, {0, 0, 200},
  {0, 160, 160}, {180, 0, 180}, {150, 90, 20}, {96, 96, 96},
  {255, 255, 255}, {255, 80, 80}, {80, 255, 80}, {90, 140, 255},
  {90, 255, 255}, {255, 140, 200}, {255, 255, 80}, {0, 0, 0},
};

inline unsigned int mk(int r, int g, int b)
{
  r = std::max(0, std::min(255, r));
  g = std::max(0, std::min(255, g));
  b = std::max(0, std::min(255, b));
  return (r << 16) | (g << 8) | b;
}

unsigned int nc_rgb(int c)
{
  const int* q = NC_RGB[c & 15];
  return mk(q[0], q[1], q[2]);
}

} // namespace

bool pixel_screen_ok()
{
  int w = 0, h = 0, fw = 0, fh = 0;
  unsigned int* b = tiles_buffer(w, h);
  get_font_size(fw, fh);
  return b && w > 0 && h > 0 && fw > 0 && fh > 0;
}

unsigned int world_pixel(Worldmap* world, int x, int y, bool rough)
{
  const int W = WORLDMAP_SIZE;
  if (x < 0 || y < 0 || x >= W || y >= W) return mk(8, 12, 20);
  int alt = world->get_altitude(x, y);
  int r, g, b;
  if (alt <= 0) {
    bool shallow = false;
    for (int dx = -1; dx <= 1 && !shallow; dx++) {
      for (int dy = -1; dy <= 1 && !shallow; dy++) {
        int nx = x + dx, ny = y + dy;
        shallow = nx >= 0 && ny >= 0 && nx < W && ny < W &&
                  world->get_altitude(nx, ny) > 0;
      }
    }
    r = 20; g = 40; b = 110;
    if (shallow) { r = 38; g = 78; b = 150; }
    else if (rough) {
      int ro = world->roughness(x, y);
      if (ro == 1) { r = 13; g = 25; b = 72; }
      if (ro >= 2) {
        r = 6; g = 11; b = 38;
        if ((x * 7 + y * 13) % 11 == 0) { r = 70; g = 90; b = 140; }
      }
    }
    return mk(r, g, b);
  }
// Height: green lowlands to tan heights
  float t = std::min(1.0f, alt / 500.0f);
  r = (int)(100 + 125 * t);
  g = (int)(160 - 12 * t);
  b = 70;
  World_terrain* ter = world->get_tile(x, y)->terrain;
  if (ter) {
    if (ter->name == "river" || ter->name == "fresh water") {
      return mk(60, 110, 190);
    }
// Snakeskin: the land's own colour where it has one (woods dark, desert
// sand, moor grey-violet), lightened a little with height
    struct Land { const char* name; int r, g, b; };
    static const Land LAND[] = {
      { "field",           112, 152,  70 }, { "meadow",       132, 170,  78 },
      { "forest",           62, 118,  52 }, { "deep forest",   30,  78,  36 },
      { "pine woods",       44,  96,  72 }, { "burnt woods",   86,  76,  66 },
      { "wild orchard",    118, 150,  58 }, { "scrubland",    150, 140,  84 },
      { "desert",          214, 188, 118 }, { "moor",         124, 112, 116 },
      { "swamp",            70, 104,  64 }, { "mushroom forest", 128, 116, 138 },
      { "rocky",           132, 118,  98 }, { "beach",        206, 192, 140 },
    };
    bool found = false;
    for (int k = 0; k < sizeof(LAND) / sizeof(LAND[0]); k++) {
      if (ter->name == LAND[k].name) {
        r = LAND[k].r + (int)(30 * t);
        g = LAND[k].g + (int)(18 * t);
        b = LAND[k].b + (int)(16 * t);
        found = true;
        break;
      }
    }
    if (!found) {
      const int* q = NC_RGB[ter->sym.fg & 15];
      r = (r * 70 + q[0] * 30) / 100;
      g = (g * 70 + q[1] * 30) / 100;
      b = (b * 70 + q[2] * 30) / 100;
    }
  }
// Light from the north-west
  int a0 = (x > 0 && y > 0) ? world->get_altitude(x - 1, y - 1) : alt;
  int a1 = (x < W - 1 && y < W - 1) ? world->get_altitude(x + 1, y + 1) : alt;
  a0 = std::max(a0, 0);
  a1 = std::max(a1, 0);
  float shade = 1.0f + (a0 - a1) / 400.0f;
  shade = std::max(0.72f, std::min(1.3f, shade));
  return mk((int)(r * shade), (int)(g * shade), (int)(b * shade));
}

unsigned int chart_pixel(Worldmap* world, int x, int y)
{
  if (world->seen(x, y) || world->get_altitude(x, y) <= 0) return world_pixel(world, x, y, true);
  return world->is_shore(x, y) ? mk(188, 164, 116) : mk(40, 37, 32);
}

// ---------------------------------------------------------------------------
// Pix

Pix::Pix(int cx0, int cy0, int cx1, int cy1)
{
  px = tiles_buffer(w, h);
  x0 = std::max(0, cx0);
  y0 = std::max(0, cy0);
  x1 = std::min(w, cx1);
  y1 = std::min(h, cy1);
}

bool Pix::in(int x, int y) const
{
  return px && x >= x0 && y >= y0 && x < x1 && y < y1;
}

void Pix::put(int x, int y, unsigned int c) const
{
  if (in(x, y)) px[y * w + x] = c;
}

void Pix::blend(int x, int y, unsigned int c, int a) const
{
  if (!in(x, y) || a <= 0) return;
  if (a >= 255) { px[y * w + x] = c; return; }
  unsigned int &d = px[y * w + x];
  int r = (((c >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255;
  int g = (((c >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
  int b = ((c & 255) * a + (d & 255) * (255 - a)) / 255;
  d = (r << 16) | (g << 8) | b;
}

void Pix::rect(int x, int y, int rw, int rh, unsigned int c) const
{
  int xa = std::max(x, x0), ya = std::max(y, y0);
  int xb = std::min(x + rw, x1), yb = std::min(y + rh, y1);
  for (int yy = ya; yy < yb; yy++) {
    unsigned int* row = px + yy * w;
    for (int xx = xa; xx < xb; xx++) row[xx] = c;
  }
}

void Pix::disc(float cx, float cy, float r, unsigned int c) const
{
  int xa = (int)floor(cx - r - 1), xb = (int)ceil(cx + r + 1);
  int ya = (int)floor(cy - r - 1), yb = (int)ceil(cy + r + 1);
  for (int y = ya; y <= yb; y++) {
    for (int x = xa; x <= xb; x++) {
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      float d = sqrt(dx * dx + dy * dy);
      if (d <= r - 0.5f) put(x, y, c);
      else if (d < r + 0.5f) blend(x, y, c, (int)(255 * (r + 0.5f - d)));
    }
  }
}

void Pix::ring(float cx, float cy, float r, float thick, unsigned int c) const
{
  int R = (int)ceil(r + thick + 1);
  for (int y = (int)cy - R; y <= (int)cy + R; y++) {
    for (int x = (int)cx - R; x <= (int)cx + R; x++) {
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      float d = fabs(sqrt(dx * dx + dy * dy) - r);
      if (d <= thick / 2 - 0.5f) put(x, y, c);
      else if (d < thick / 2 + 0.5f) blend(x, y, c, (int)(255 * (thick / 2 + 0.5f - d)));
    }
  }
}

void Pix::line(float ax, float ay, float bx, float by, float thick,
               unsigned int c) const
{
  float dx = bx - ax, dy = by - ay;
  float len = sqrt(dx * dx + dy * dy);
  int xa = (int)floor(std::min(ax, bx) - thick), xb = (int)ceil(std::max(ax, bx) + thick);
  int ya = (int)floor(std::min(ay, by) - thick), yb = (int)ceil(std::max(ay, by) + thick);
  float hr = thick / 2;
  for (int y = ya; y <= yb; y++) {
    for (int x = xa; x <= xb; x++) {
      float qx = x + 0.5f - ax, qy = y + 0.5f - ay;
      float t = len > 0 ? (qx * dx + qy * dy) / (len * len) : 0;
      t = std::max(0.0f, std::min(1.0f, t));
      float ex = qx - dx * t, ey = qy - dy * t;
      float d = sqrt(ex * ex + ey * ey);
      if (d <= hr - 0.5f) put(x, y, c);
      else if (d < hr + 0.5f) blend(x, y, c, (int)(255 * (hr + 0.5f - d)));
    }
  }
}

void Pix::tri(float ax, float ay, float bx, float by, float cx, float cy,
              unsigned int c) const
{
  int xa = (int)floor(std::min(ax, std::min(bx, cx)));
  int xb = (int)ceil(std::max(ax, std::max(bx, cx)));
  int ya = (int)floor(std::min(ay, std::min(by, cy)));
  int yb = (int)ceil(std::max(ay, std::max(by, cy)));
  float den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
  if (fabs(den) < 1e-6f) return;
  for (int y = ya; y <= yb; y++) {
    for (int x = xa; x <= xb; x++) {
      float px_ = x + 0.5f, py_ = y + 0.5f;
      float l1 = ((by - cy) * (px_ - cx) + (cx - bx) * (py_ - cy)) / den;
      float l2 = ((cy - ay) * (px_ - cx) + (ax - cx) * (py_ - cy)) / den;
      float l3 = 1 - l1 - l2;
      if (l1 >= 0 && l2 >= 0 && l3 >= 0) put(x, y, c);
    }
  }
}

void Pix::arrow(float cx, float cy, float ux, float uy, float s,
                unsigned int fill) const
{
  float len = sqrt(ux * ux + uy * uy);
  if (len < 1e-4f) { ux = 0; uy = -1; } else { ux /= len; uy /= len; }
  float vx = -uy, vy = ux;
  for (int pass = 0; pass < 2; pass++) {
    float k = pass == 0 ? s + 2.2f : s;
    unsigned int c = pass == 0 ? 0x000000 : fill;
    float tx = cx + ux * k, ty = cy + uy * k;
    float lx = cx - ux * k * 0.75f + vx * k * 0.7f, ly = cy - uy * k * 0.75f + vy * k * 0.7f;
    float rx = cx - ux * k * 0.75f - vx * k * 0.7f, ry = cy - uy * k * 0.75f - vy * k * 0.7f;
    float nx = cx - ux * k * 0.3f, ny = cy - uy * k * 0.3f;
    tri(tx, ty, lx, ly, nx, ny, c);
    tri(tx, ty, nx, ny, rx, ry, c);
  }
}

void Pix::diamond(float cx, float cy, float r, unsigned int fill) const
{
  for (int pass = 0; pass < 2; pass++) {
    float k = pass == 0 ? r + 1.5f : r;
    unsigned int c = pass == 0 ? 0x000000 : fill;
    tri(cx, cy - k, cx + k, cy, cx, cy + k, c);
    tri(cx, cy - k, cx, cy + k, cx - k, cy, c);
  }
}

void Pix::square(float cx, float cy, int size, unsigned int fill, bool hollow) const
{
  int x = (int)(cx - size / 2.0f), y = (int)(cy - size / 2.0f);
  rect(x - 1, y - 1, size + 2, size + 2, 0x000000);
  rect(x, y, size, size, fill);
  if (hollow && size > 3) rect(x + 1, y + 1, size - 2, size - 2, 0x000000);
}

bool Pix::text(int x, int y, const std::string &s, unsigned int rgb) const
{
  int fw, fh;
  get_font_size(fw, fh);
  int tw = fw * (int)s.size();
  if (x - 1 < x0 || y - 1 < y0 || x + tw + 1 > x1 || y + fh + 1 > y1) return false;
  tiles_text(x, y, s.c_str(), rgb, true);
  return true;
}


// ---------------------------------------------------------------------------
// The sea chart

void draw_chart_pixels(Worldmap* wm, int ax, int ay, int aw, int ah,
                       int cx, int cy, int ppt, bool labels, bool cursor)
{
  if (!pixel_screen_ok()) return;
  tiles_sync();
  Pix P(ax, ay, ax + aw, ay + ah);
  History &h = wm->history;
  int fw, fh;
  get_font_size(fw, fh);
  float mx = ax + aw / 2.0f, my = ay + ah / 2.0f;
// Screen position of a world tile's top-left corner, and of its centre
#define SX(tx) (mx + ((tx) - cx - 0.5f) * ppt)
#define SY(ty) (my + ((ty) - cy - 0.5f) * ppt)
  int half_x = aw / (2 * ppt) + 2, half_y = ah / (2 * ppt) + 2;
// Ground and water; uncharted is black
  for (int tx = cx - half_x; tx <= cx + half_x; tx++) {
    for (int ty = cy - half_y; ty <= cy + half_y; ty++) {
      int sx = (int)floor(SX(tx)), sy = (int)floor(SY(ty));
      bool inb = tx >= 0 && ty >= 0 && tx < WORLDMAP_SIZE && ty < WORLDMAP_SIZE;
      if (inb && wm->charted(tx, ty)) {
        P.rect(sx, sy, ppt, ppt, chart_pixel(wm, tx, ty));
        if (ppt >= 6) {                  // a faint grid every 10 leagues
          if (tx % 10 == 0) for (int k = 0; k < ppt; k++) P.blend(sx, sy + k, 0xFFFFFF, 40);
          if (ty % 10 == 0) for (int k = 0; k < ppt; k++) P.blend(sx + k, sy, 0xFFFFFF, 40);
        }
      } else {
        for (int yy = sy; yy < sy + ppt; yy++) {
          for (int xx = sx; xx < sx + ppt; xx++) {
            P.put(xx, yy, 0x000000);
          }
        }
      }
    }
  }
// The weather over it all: cloud, rain in blue, thunder dark and flecked
  if (wm->chart_turn >= 0) {
    Sky sky(wm->params, wm->chart_turn);
    const int B = 3;
    for (int sx = ax; sx < ax + aw; sx += B) {
      for (int sy = ay; sy < ay + ah; sy += B) {
        float tx = (sx + 1.5f - mx) / ppt + cx, ty = (sy + 1.5f - my) / ppt + cy;
        if (tx < -0.5f || ty < -0.5f || tx > WORLDMAP_SIZE - 0.5f || ty > WORLDMAP_SIZE - 0.5f) continue;
        unsigned int c = 0;
        int a = 0;
        bool streak = ((sx + sy) / B) % 4 == 0;
        switch (sky.at(tx, ty)) {
          case WEATHER_CLOUDY:   c = 0xE8EEF4; a = 38; break;
          case WEATHER_FOG:      c = 0xF0F0E8; a = 95; break;
          case WEATHER_DRIZZLE:  c = 0x8FB4E8; a = streak ? 150 : 90; break;
          case WEATHER_RAIN:     c = 0x4C7CE0; a = streak ? 215 : 145; break;
          case WEATHER_THUNDER:  c = streak ? 0xF0E060 : 0x3A3450; a = streak ? 170 : 200; break;
          case WEATHER_SNOW:     c = 0xFFFFFF; a = streak ? 210 : 110; break;
          case WEATHER_BLIZZARD: c = streak ? 0xFFFFFF : 0x9098B0; a = 200; break;
        }
        if (!a) continue;
        for (int y = sy; y < std::min(sy + B, ay + ah); y++) {
          for (int x = sx; x < std::min(sx + B, ax + aw); x++) P.blend(x, y, c, a);
        }
      }
    }
  }
// Harbors you know (squares in the owner's colour), ruins you've charted
  int q = std::max(5, ppt * 2 / 3 + 3);
  for (int pass = 0; pass < 2; pass++) {
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &st = h.settlements[s];
      bool alive = (st.state == SETTLEMENT_ALIVE);
      if (alive != (pass == 1)) continue;
      if (alive && wm->chart_harbors && !wm->chart_harbors->count(s)) continue;
      if (!alive && !wm->seen(st.pos.x, st.pos.y)) continue;
      float x = SX(st.pos.x) + ppt / 2.0f, y = SY(st.pos.y) + ppt / 2.0f;
      unsigned int c = alive ? h.factions[st.faction].rgb : 0x6A6A6A;
      P.square(x, y, q, c, !alive);
// Snakeskin: people who'll attack you on sight - a red cross over the square
      if (alive && GAME.worldmap && GAME.attacks_on_sight(st.faction)) {
        float r = q * 0.75f + 1;
        P.line(x - r, y - r, x + r, y + r, 3.2f, 0x000000);
        P.line(x - r, y + r, x + r, y - r, 3.2f, 0x000000);
        P.line(x - r, y - r, x + r, y + r, 1.8f, 0xFF3030);
        P.line(x - r, y + r, x + r, y - r, 1.8f, 0xFF3030);
      }
    }
  }
// Abandoned places you've charted: a diamond, green / amber / red by danger
  for (int i = 0; i < wm->landmarks.size(); i++) {
    Worldmap::Landmark &L = wm->landmarks[i];
    if (!wm->seen(L.pos.x, L.pos.y)) continue;
    unsigned int c = L.difficulty == 1 ? 0x9BE07A : L.difficulty == 2 ? 0xF0C040 : 0xFF5A4A;
    P.diamond(SX(L.pos.x) + ppt / 2.0f, SY(L.pos.y) + ppt / 2.0f, q / 2.0f + 2, c);
  }
// The marked harbor
  Point target(-9, -9);
  if (wm->chart_target >= 0 && wm->chart_target < h.settlements.size()) {
    target = h.settlements[wm->chart_target].pos;
  }
// Cargo destinations
  for (int i = 0; i < wm->chart_cargo.size(); i++) {
    int s = wm->chart_cargo[i];
    if (s < 0 || s >= h.settlements.size()) continue;
    Point p = h.settlements[s].pos;
    P.diamond(SX(p.x) + ppt / 2.0f, SY(p.y) - q / 2.0f - 3, q / 2.0f + 1, 0xFFE040);
  }
// The marked harbor: a magenta ring
  if (target.x != -9) {
    float x = SX(target.x) + ppt / 2.0f, y = SY(target.y) + ppt / 2.0f;
    P.ring(x, y, q + 4.0f, 4.5f, 0x000000);
    P.ring(x, y, q + 4.0f, 2.5f, 0xFF4FD8);
  }
// Boats of yours you left somewhere: small blue diamonds
  for (int i = 0; i < wm->chart_fleet.size(); i++) {
    float x = SX(wm->chart_fleet[i].x) + ppt / 2.0f, y = SY(wm->chart_fleet[i].y) + ppt / 2.0f;
    float s = std::max(4.0f, ppt * 0.45f + 2);
    P.disc(x, y, s + 1.5f, 0x000000);
    P.disc(x, y, s, 0x5AB4FF);
  }
// You: an arrow the way you're heading
  if (wm->chart_boat.x >= 0) {
    float x = SX(wm->chart_boat.x) + ppt / 2.0f, y = SY(wm->chart_boat.y) + ppt / 2.0f;
    float s = std::max(7.0f, ppt * 0.8f + 3);
    if (wm->chart_heading.x == 0 && wm->chart_heading.y == 0) {
      P.disc(x, y, s * 0.6f + 1.5f, 0x000000);
      P.disc(x, y, s * 0.6f, 0xFFFFFF);
    } else {
      P.arrow(x, y, wm->chart_heading.x, wm->chart_heading.y, s, 0xFFFFFF);
    }
  }
// The cursor: corner brackets
  if (cursor) {
    float x = SX(cx) + ppt / 2.0f, y = SY(cy) + ppt / 2.0f;
    float r = ppt / 2.0f + 5, l = std::max(4.0f, r * 0.6f);
    for (int pass = 0; pass < 2; pass++) {
      float t = pass == 0 ? 4.0f : 2.0f;
      unsigned int c = pass == 0 ? 0x000000 : 0xFFFFFF;
      for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
          float X = x + sx * r, Y = y + sy * r;
          P.line(X, Y, X - sx * l, Y, t, c);
          P.line(X, Y, X, Y - sy * l, t, c);
        }
      }
    }
  }
// Names: the marked harbor first, then harbors, then islands; none overlap
  if (labels) {
    struct Box { int x0, y0, x1, y1; };
    std::vector<Box> taken;
// Snakeskin: a name may go right, left, above or below its mark (ax, ay:
// the mark's centre, ar: how far out; ax < 0: right/left only), and never
// over another harbor's square
    struct Lab { int x, y; std::string s; unsigned int c; int alt_x; int ax, ay, ar;
                 Lab() : ax(-1), ay(0), ar(0) { } };
    std::vector<Lab> ls;
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &st = h.settlements[s];
      if (st.state != SETTLEMENT_ALIVE) continue;
      if (wm->chart_harbors && !wm->chart_harbors->count(s)) continue;
      int x = (int)(SX(st.pos.x) + ppt / 2.0f), y = (int)(SY(st.pos.y) + ppt / 2.0f);
      Box b = { x - q / 2 - 1, y - q / 2 - 1, x + q / 2 + 1, y + q / 2 + 1 };
      taken.push_back(b);
    }
    if (target.x != -9) {
      Lab l;
      l.s = h.settlements[wm->chart_target].name;
      l.x = (int)(SX(target.x) + ppt / 2.0f + q + 10);
      l.alt_x = (int)(SX(target.x) + ppt / 2.0f - q - 10 - fw * (int)l.s.size());
      l.y = (int)(SY(target.y) + ppt / 2.0f - fh / 2.0f);
      l.c = 0xFF8BE6;
      l.ax = (int)(SX(target.x) + ppt / 2.0f);
      l.ay = (int)(SY(target.y) + ppt / 2.0f);
      l.ar = q + 6;
      ls.push_back(l);
    }
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &st = h.settlements[s];
      if (st.state != SETTLEMENT_ALIVE || s == wm->chart_target) continue;
      if (wm->chart_harbors && !wm->chart_harbors->count(s)) continue;
      Lab l;
      l.s = st.name;
      l.x = (int)(SX(st.pos.x) + ppt / 2.0f + q / 2.0f + 4);
      l.y = (int)(SY(st.pos.y) + ppt / 2.0f - fh / 2.0f);
      l.c = (h.factions[st.faction].type == FACTION_BANDITS) ? 0xFF7A6A : 0x8FEAFF;
      l.alt_x = (int)(SX(st.pos.x) + ppt / 2.0f - q / 2.0f - 4 - fw * (int)l.s.size());
      l.ax = (int)(SX(st.pos.x) + ppt / 2.0f);
      l.ay = (int)(SY(st.pos.y) + ppt / 2.0f);
      l.ar = q / 2 + 3;
      ls.push_back(l);
    }
    for (int i = 0; i < wm->landmarks.size(); i++) {
      Worldmap::Landmark &L = wm->landmarks[i];
      if (!wm->seen(L.pos.x, L.pos.y)) continue;
      Lab l;
      std::string nm = wm->landmark_name(i);
      if (!nm.empty()) nm[0] = toupper(nm[0]);
      l.s = nm;
      l.x = (int)(SX(L.pos.x) + ppt / 2.0f + q / 2.0f + 6);
      l.alt_x = (int)(SX(L.pos.x) + ppt / 2.0f - q / 2.0f - 6 - fw * (int)l.s.size());
      l.y = (int)(SY(L.pos.y) + ppt / 2.0f - fh / 2.0f);
      l.c = L.difficulty == 1 ? 0xB8F0A0 : L.difficulty == 2 ? 0xF6D670 : 0xFF8A7A;
      ls.push_back(l);
    }
    int min_size = ppt >= 12 ? 6 : ppt >= 6 ? 15 : 45;
    for (int i = 0; i < h.islands.size(); i++) {
      Hist_island &isl = h.islands[i];
      if (isl.size < min_size || isl.id == wm->get_mainland_id()) continue;
      if (!wm->charted(isl.center.x, isl.center.y)) continue;
      Lab l;
      l.s = isl.name;
      l.x = (int)(SX(isl.center.x) + ppt / 2.0f - fw * l.s.size() / 2.0f);
      l.y = (int)(SY(isl.center.y) - fh - 2);
      l.c = 0xF0DFA8;
      l.alt_x = l.x;
      ls.push_back(l);
    }
    for (int i = 0; i < ls.size(); i++) {
      int tw = fw * (int)ls[i].s.size();
      for (int side = 0; side < 4; side++) {      // right, left, above, below
        int x = side == 0 ? ls[i].x : side == 1 ? ls[i].alt_x : ls[i].ax - tw / 2;
        int y = side < 2 ? ls[i].y : side == 2 ? ls[i].ay - ls[i].ar - fh : ls[i].ay + ls[i].ar;
        if (side == 1 && x == ls[i].x) break;
        if (side >= 2 && ls[i].ax < 0) break;
        Box b = { x - 3, y - 1, x + tw + 3, y + fh + 1 };
        bool clear = true;
        for (int k = 0; k < taken.size() && clear; k++) {
          clear = b.x1 <= taken[k].x0 || b.x0 >= taken[k].x1 ||
                  b.y1 <= taken[k].y0 || b.y0 >= taken[k].y1;
        }
        if (!clear) continue;
        if (P.text(x, y, ls[i].s, ls[i].c)) {
          taken.push_back(b);
          break;
        }
      }
    }
  }
#undef SX
#undef SY
  tiles_sync();
}
