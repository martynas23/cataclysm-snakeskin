#include "navdraw.h"
#include "game.h"
#include "worldmap.h"
#include "history.h"
#include "catacurse.h"
#include "geometry.h"
#include "drawn.h"
#include <list>
#include <map>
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
 * Marks are pictures from the tileset (draw_chart_icon), settlements by size with a flag in their
 * owner's colour; the marked harbor has a pin in it, and your boat is a white arrow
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

namespace {

unsigned int tile_hash(int x, int y)
{
  unsigned int h = x * 374761393u + y * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}

// The chart's ground is the game's own: its sea, grass, sand and rock, pixel
// for pixel (hand-drawn tiles too), cut to the coast with hard edges
enum Ground { GR_DEEP, GR_SHALLOW, GR_GRASS, GR_SAND, GR_DIRT, GR_ROCK, GR_MAX };
const unsigned int* ground_art(int g)
{
  static std::vector<unsigned int> art[GR_MAX];
  static const char* IDS[GR_MAX] = { "sk_water_deep", "sk_water_shallow", "t_grass", "t_sand",
                                     "t_dirt", "t_rock_floor" };
  static const unsigned int PLAIN[GR_MAX] = { 0x243C54, 0x36566E, 0x464A22, 0x8A7448, 0x4E3C28,
                                              0x50504E };
  if (art[g].empty() && !tile_art(IDS[g], art[g])) {
    static std::vector<unsigned int> flat[GR_MAX];       // no tileset (yet)
    art[g].clear();
    flat[g].assign(TILE_ART * TILE_ART, PLAIN[g]);
    return &flat[g][0];
  }
  return &art[g][0];
}

// What grows or stands there, drawn small over the ground
enum Growth { GROW_NONE, GROW_TREE, GROW_PINE, GROW_BURNT, GROW_ROCK, GROW_REEDS, GROW_BUSH };
struct Land_look { const char* name; int ground, r, g, b, grow, thick; };   // r, g, b: percent
const Land_look LAND_LOOKS[] = {
  { "field",           GR_GRASS, 100, 100, 100, GROW_NONE,  0 },
  { "meadow",          GR_GRASS, 112, 114, 100, GROW_BUSH,  1 },
  { "forest",          GR_GRASS,  78,  88,  80, GROW_TREE,  3 },
  { "deep forest",     GR_GRASS,  62,  74,  66, GROW_TREE,  4 },
  { "pine woods",      GR_GRASS,  68,  82,  84, GROW_PINE,  4 },
  { "burnt woods",     GR_DIRT,   74,  74,  78, GROW_BURNT, 3 },
  { "wild orchard",    GR_GRASS, 100, 104,  92, GROW_TREE,  2 },
  { "scrubland",       GR_DIRT,  128, 130, 110, GROW_BUSH,  2 },
  { "desert",          GR_SAND,   92,  92,  92, GROW_NONE,  0 },
  { "beach",           GR_SAND,   82,  84,  90, GROW_NONE,  0 },
  { "beach_shipwreck", GR_SAND,   82,  84,  90, GROW_NONE,  0 },
  { "moor",            GR_GRASS, 108,  82, 130, GROW_BUSH,  1 },
  { "swamp",           GR_GRASS,  66,  76,  84, GROW_REEDS, 3 },
  { "salt marsh",      GR_GRASS,  80,  86,  96, GROW_REEDS, 3 },
  { "mangrove",        GR_GRASS,  64,  80,  72, GROW_TREE,  3 },
  { "mushroom forest", GR_DIRT,  110,  92, 124, GROW_BUSH,  2 },
  { "rocky",           GR_ROCK,  104, 102,  98, GROW_ROCK,  2 },
  { "river",           GR_SHALLOW, 100, 100, 100, GROW_NONE, 0 },
  { "fresh water",     GR_SHALLOW, 100, 100, 100, GROW_NONE, 0 },
  { "pond",            GR_SHALLOW, 100, 100, 100, GROW_NONE, 0 },
  { "",                GR_GRASS,  92,  92,  90, GROW_NONE,  0 },     // villages, streets and yards
};
const Land_look &land_look(World_terrain* t)
{
  const int N = sizeof(LAND_LOOKS) / sizeof(LAND_LOOKS[0]);
  for (int i = 0; t && i < N - 1; i++) {
    if (t->name == LAND_LOOKS[i].name) return LAND_LOOKS[i];
  }
  return LAND_LOOKS[t ? N - 1 : 0];
}

// The one colour a ground comes to
unsigned int ground_even(int kind)
{
  static std::map<int, unsigned int> known;
  std::map<int, unsigned int>::iterator it = known.find(kind);
  if (it != known.end()) return it->second;
  const unsigned int* art = ground_art(kind);
  int r = 0, g = 0, b = 0;
  const int n = TILE_ART * TILE_ART;
  for (int i = 0; i < n; i++) {
    r += (art[i] >> 16) & 255; g += (art[i] >> 8) & 255; b += art[i] & 255;
  }
  return known[kind] = mk(r / n, g / n, b / n);
}

void draw_growth(const Pix &P, int kind, int x, int y, unsigned int h)
{
  struct Shape { int w, h; const char* rows; };           // x, y: the middle of its foot
  static const Shape SHAPES[] = {
    { 0, 0, "" },
    { 7, 7, "..ooo.." ".oallo." "oaalllo" "oaaaalo" ".oaaao." "..oto.." "...t..." },
    { 5, 8, "..o.." "..l.." ".oal." ".oal." "oaaal" "oaaal" "ooaoo" "..t.." },
    { 5, 6, "t...t" ".t.t." "..t.t" "..tt." "..t.." "..t.." },
    { 8, 5, "...ol..." "..oll..." ".oallol." "oaaalalo" "oaaaaaao" },
    { 5, 4, "l..l." "a.la." "a.aal" "aaaa." },
    { 4, 3, ".al." "aaal" "oaao" },
  };
  static const unsigned int COL[][4] = {                  // o edge, a body, l lit, t trunk
    { 0, 0, 0, 0 },
    { 0x141C0E, 0x2C4620, 0x48682C, 0x3A2818 }, { 0x0E1812, 0x1F3A28, 0x345A38, 0x3A2818 },
    { 0, 0, 0, 0x1A1614 }, { 0x1E1E20, 0x56544F, 0x86827A, 0 },
    { 0, 0x4A5A2E, 0x748044, 0 }, { 0x1C240F, 0x3E4E22, 0x5E6C30, 0 },
  };
  const Shape &s = SHAPES[kind];
  bool flip = (h >> 20) & 1;
  for (int j = 0; j < s.h; j++) {
    for (int i = 0; i < s.w; i++) {
      char c = s.rows[j * s.w + (flip ? s.w - 1 - i : i)];
      if (c == '.') continue;
      P.put(x - s.w / 2 + i, y - s.h + 1 + j, COL[kind][c == 'o' ? 0 : c == 'a' ? 1 : c == 'l' ? 2 : 3]);
    }
  }
}

} // namespace

namespace {

// What a square of the survey (survey.cpp) is drawn with
unsigned int survey_rgb(char kind)
{
  switch (kind) {
    case 'A': return 0x2A1A10; case 'B': return 0x8E5C34; case 'C': return 0xB07C48; case 'D': return 0x664022;
    case 'E': return 0x24242A; case 'F': return 0x6C6E78; case 'G': return 0x8E909A; case 'H': return 0x4C4E58;
    case 'W': return 0x77736A; case 'x': return 0x4A3A24; case 'b': return 0x7A5836;
    case 'r': return 0x58544C; case 'R': return 0x443F36; case 'p': return 0x8A7C60; case 'g': return 0x4E3A22;
  }
  return 0;
}

// A league as it's built.  (sx, sy) its corner on the screen.  From 24 pixels a league every square is drawn; smaller,
// each pixel is what most of its squares are, a building before a road and a road before a path
void draw_survey(const Pix &P, const std::string &s, int sx, int sy, int ppt)
{
  const int N = SURVEY_SIDE;
  if (ppt >= N) {
    for (int i = 0; i < ppt; i++) {
      for (int j = 0; j < ppt; j++) {
        char c = s[i * N / ppt * N + j * N / ppt];
        unsigned int rgb = survey_rgb(c);
        if (rgb) P.put(sx + i, sy + j, rgb);
        bool roof = c >= 'A' && c <= 'H';                     // it throws a shadow south
        if (roof && j + 1 < ppt && s[i * N / ppt * N + (j + 1) * N / ppt] < 'A') P.blend(sx + i, sy + j + 1, 0x0A0806, 120);
      }
    }
    return;
  }
  const int k = N / ppt;
  for (int i = 0; i < ppt; i++) {
    for (int j = 0; j < ppt; j++) {
      int roof = 0, stone = 0, far_side = 0, road = 0, path = 0, pier = 0, wall = 0;
      for (int a = 0; a < k * k; a++) {
        char q = s[(i * k + a / k) * N + j * k + a % k];
        if (q >= 'A' && q <= 'H') roof++;
        if (q >= 'E' && q <= 'H') stone++;
        if (q == 'D' || q == 'H') far_side++;
        if (q == 'r' || q == 'R') road++;
        if (q == 'p') path++;
        if (q == 'b') pier++;
        if (q == 'W') wall++;
      }
      char c = 0;
      if (roof * 2 >= k * k) {
        bool low = j + 1 >= ppt || far_side * 4 > roof;
        c = (stone * 2 > roof ? 'E' : 'A') + (low ? 3 : 1);
      }
      else if (road * 2 >= k * k) c = 'r';
      else if (pier * 3 >= k * k) c = 'b';
      else if (wall >= k) c = 'W';
      else if (path * 2 >= k * k) c = 'p';
      if (c) P.put(sx + i, sy + j, survey_rgb(c));
    }
  }
}

// The trees, boulders and bushes that stand there, one row of it
void draw_survey_growth(const Pix &P, const std::string &s, int row, int sx, int sy, int x, int y, int ppt)
{
  const int N = SURVEY_SIDE;
  for (int i = 0; i < N; i++) {
    char c = s[i * N + row];
    int kind = c == 't' ? GROW_TREE : c == 'T' ? GROW_PINE : c == 'y' ? GROW_BURNT : c == 'o' ? GROW_ROCK :
               c == 'u' ? GROW_BUSH : GROW_NONE;
    if (kind == GROW_NONE) continue;
    unsigned int h = tile_hash(x * N + i, y * N + row);
    if (ppt < N && h % 4) continue;                 // less room, fewer of them
    draw_growth(P, kind, sx + i * ppt / N, sy + row * ppt / N, h);
  }
}

bool is_way(World_terrain* t) { return t && (t->name == "road" || t->name == "bridge" || t->name == "town square"); }

// A road or a building you've only seen from afar: where it is, not how it looks
void draw_far_built(const Pix &P, Worldmap* wm, int x, int y, int sx, int sy, int ppt)
{
  World_terrain* t = wm->get_tile(x, y)->terrain;
  const unsigned int ROAD = survey_rgb('r');
  if (is_way(t)) {
    if (t->name == "town square") { P.rect(sx, sy, ppt, ppt, ROAD); return; }
    int w = std::max(1, ppt / 3), a = (ppt - w) / 2;
    P.rect(sx + a, sy + a, w, w, ROAD);
    const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    for (int d = 0; d < 4; d++) {
      int nx = x + dx[d], ny = y + dy[d];
      if (nx < 0 || ny < 0 || nx >= WORLDMAP_SIZE || ny >= WORLDMAP_SIZE || !wm->seen(nx, ny) ||
          !is_way(wm->get_tile(nx, ny)->terrain)) continue;
      if (d == 0) P.rect(sx + a, sy, w, a, ROAD);
      if (d == 1) P.rect(sx + a + w, sy + a, ppt - a - w, w, ROAD);
      if (d == 2) P.rect(sx + a, sy + a + w, w, ppt - a - w, ROAD);
      if (d == 3) P.rect(sx, sy + a, a, w, ROAD);
    }
    return;
  }
  static const char* const OPEN[] = { "port", "village", "bandit camp", "ruins", "park", "farm plot", "graveyard",
                                      "campsite", "sunken cabin" };
  for (int i = 0; i < sizeof(OPEN) / sizeof(OPEN[0]); i++) if (t->name == OPEN[i]) return;
  bool wood = t->name == "cabin" || t->name == "barn" || t->name.find("ranger") != std::string::npos;
  int w = std::max(2, ppt / 2), a = (ppt - w) / 2;
  P.rect(sx + a, sy + a, w, w, survey_rgb(wood ? 'A' : 'E'));
  if (w >= 4) {
    P.rect(sx + a + 1, sy + a + 1, w - 2, w / 2 - 1, survey_rgb(wood ? 'B' : 'F'));
    P.rect(sx + a + 1, sy + a + w / 2, w - 2, w - w / 2 - 1, survey_rgb(wood ? 'D' : 'H'));
  } else {
    P.rect(sx + a, sy + a, w, 1, survey_rgb(wood ? 'B' : 'F'));
  }
}

} // namespace

// Only charted tiles are ever looked at, so nothing shows of what lies past
// the edge.  (cx, cy): the tile at the middle, whole numbers being tile centres
void draw_chart_ground(const Pix &P, Worldmap* wm, int ax, int ay, int aw, int ah,
                       float cx, float cy, int ppt, int people)
{
  const int W = WORLDMAP_SIZE;
// The world in pixels: league t runs from t * ppt.  Everything's laid out from
// there, so the ground keeps still under a moving view
  const int left = (int)floor((cx + 0.5f) * ppt - aw / 2.0f + 0.5f);
  const int top = (int)floor((cy + 0.5f) * ppt - ah / 2.0f + 0.5f);
  int x0 = (int)floor((float)left / ppt) - 2, y0 = (int)floor((float)top / ppt) - 2;
  int nx = aw / ppt + 6, ny = ah / ppt + 6;
  const int N = SURVEY_SIDE;
  struct Cell { const std::string* plan; char known, land, mine, calm; const Land_look* look; const unsigned int* art; int r, g, b; };
  std::vector<Cell> cells(nx * ny);
  bool mark = people >= 0 && (int)wm->chart_waters.size() == W * W;
  for (int i = 0; i < nx; i++) {
    for (int j = 0; j < ny; j++) {
      Cell &c = cells[i * ny + j];
      int x = x0 + i, y = y0 + j;
      c.known = c.land = c.mine = c.calm = 0;
      c.look = NULL;
      c.plan = NULL;
      c.art = NULL;
      c.r = c.g = c.b = 100;
      if (x < 0 || y < 0 || x >= W || y >= W || (!wm->charted(x, y) && !wm->sighted(x, y))) continue;
      c.known = 1;
      c.land = wm->get_altitude(x, y) > 0;
      c.mine = mark && wm->chart_waters[x * W + y] == people;
      if (!c.land) {
        int ro = wm->roughness(x, y);
        c.art = ground_art(GR_DEEP);
        c.r = c.g = c.b = ro >= 2 ? 44 : ro == 1 ? 62 : 82;
      } else if (!wm->seen(x, y) && !wm->sighted(x, y)) {   // only told of: a shore round the dark
        bool shore = wm->is_shore(x, y);
        c.art = ground_art(shore ? GR_SAND : GR_DIRT);
        c.r = c.g = c.b = shore ? 62 : 36;
      } else {
        c.look = &land_look(wm->get_tile(x, y)->terrain);
        c.art = ground_art(c.look->ground);
// Lit from the north-west, in a few steps
        int alt = wm->get_altitude(x, y);
        int a0 = x > 0 && y > 0 ? std::max(0, wm->get_altitude(x - 1, y - 1)) : alt;
        int a1 = x < W - 1 && y < W - 1 ? std::max(0, wm->get_altitude(x + 1, y + 1)) : alt;
        int lit = 100 + std::max(-3, std::min(3, (a0 - a1) / 40)) * 6;
        c.r = c.look->r * lit / 100;
        c.g = c.look->g * lit / 100;
        c.b = c.look->b * lit / 100;
      }
    }
  }
  std::list<std::string> halves;
  for (int i = 0; i < nx && ppt >= TOWN_SCALE; i++) {       // close up, the ground as it lies
    for (int j = 0; j < ny; j++) {
      Cell &c = cells[i * ny + j];
      if (c.known && (wm->seen(x0 + i, y0 + j) || wm->sighted(x0 + i, y0 + j))) c.plan = wm->surveyed(x0 + i, y0 + j);
      c.calm = c.plan != NULL;                 // so that what's there stands out
      const std::string* part = c.plan ? wm->sighted(x0 + i, y0 + j) : NULL;
      if (!part) continue;
      halves.push_back(*c.plan);               // nothing stands where you haven't looked
      for (int k = 0; k < N * N; k++) if ((*part)[k] != '1') halves.back()[k] = '.';
      c.plan = &halves.back();
    }
  }
  unsigned int theirs = mark ? wm->history.factions[people].rgb : 0;
  const unsigned int* shallow = ground_art(GR_SHALLOW);
  std::vector<unsigned int> told(aw * ah, 0);              // the same view with nothing but what you've been told
  std::vector<int> lean(aw * ah, -1);                      // where land runs out into a league of sea: the league it's from
  for (int j = 0; j < ah; j++) {
    if (ay + j < P.y0 || ay + j >= P.y1) continue;
    int wy = top + j;
    float v = (wy + 0.5f) / ppt - 0.5f - y0;
    int iy = (int)floor(v);
    float fy = v - iy;
    unsigned int* out = P.px + (ay + j) * P.w + ax;
    for (int i = std::max(0, P.x0 - ax); i < std::min(aw, P.x1 - ax); i++) {
      int wx = left + i;
      float u = (wx + 0.5f) / ppt - 0.5f - x0;
      int ix = (int)floor(u);
      float fx = u - ix;
      const Cell* q[4] = { &cells[ix * ny + iy], &cells[(ix + 1) * ny + iy],
                           &cells[ix * ny + iy + 1], &cells[(ix + 1) * ny + iy + 1] };
      const Cell &here = *q[(fx >= 0.5f ? 1 : 0) + (fy >= 0.5f ? 2 : 0)];
      if (!here.known) { out[i] = 0; continue; }
      const float w[4] = { (1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy };
      float known = 0, land = 0, mine = 0;
      for (int k = 0; k < 4; k++) {
        if (!q[k]->known) continue;
        known += w[k];
        if (q[k]->land) land += w[k];
        if (q[k]->mine) mine += w[k];
      }
      float L = land / known;
      int at = ((wy % TILE_ART + TILE_ART) % TILE_ART) * TILE_ART + (wx % TILE_ART + TILE_ART) % TILE_ART;
      bool is_land = L >= 0.5f;
// One kind of ground gives way to the next with a ragged edge
      const Cell* from = &here;
      if (from->land != (is_land ? 1 : 0) || (ppt >= 6 && q[0]->art != q[3]->art) ||
          (ppt >= 6 && q[1]->art != q[2]->art) || q[0]->r != q[3]->r || q[1]->r != q[2]->r) {
        float jig = ((int)(tile_hash(wx / 2, wy / 2) % 100) - 50) / 100.0f * (ppt >= 6 ? 0.5f : 0.3f);
        float best = -1;
        for (int k = 0; k < 4; k++) {
          if (!q[k]->known || q[k]->land != (is_land ? 1 : 0) || (here.look && q[k]->land && !q[k]->look)) continue;
          float s = w[k] + (k == 0 || k == 3 ? jig : -jig) * 0.5f + 1;
          if (s > best) { best = s; from = q[k]; }
        }
      }
      unsigned int c = is_land || L < 0.04f ? from->art[at] : shallow[at];
      if (is_land && !here.land) lean[j * aw + i] = (int)(from - &cells[0]);
      if (is_land) {                                       // plain dark, a thin line for its shore
        told[j * aw + i] = L < 1 && (L - 0.5f) * ppt < 1.0f ? 0x7A6848 : 0x1C1A17;
      } else {
        const unsigned int sea = L < 0.04f ? ground_art(GR_DEEP)[at] : shallow[at];
        const int dim = here.land ? 82 : here.r;
        told[j * aw + i] = mk(((sea >> 16) & 255) * dim / 100, ((sea >> 8) & 255) * dim / 100, (sea & 255) * dim / 100);
      }
      int tr100 = from->r, tg100 = from->g, tb100 = from->b;
      int ground = from->look ? from->look->ground : GR_GRASS;
      bool bank = ppt >= 3 && land > 0 && is_land && (L - 0.5f) * ppt < 1.0f && L < 1;
      if (here.plan) {
        const std::string &s = *here.plan;
        int a = wx - (wx >= 0 ? wx / ppt : 0) * ppt, b = wy - (wy >= 0 ? wy / ppt : 0) * ppt;
        auto lie = [&](int p, int q) {
          p = std::max(0, std::min(ppt - 1, p)); q = std::max(0, std::min(ppt - 1, q));
          return s[N * N + p * N / ppt * N + q * N / ppt];
        };
        auto wet = [&](int p, int q) { char k = lie(p, q); return k == 'd' || k == 'q'; };
        char k = lie(a, b);
        is_land = k != 'd' && k != 'q';
        if (!is_land) {
          c = k == 'd' ? ground_art(GR_DEEP)[at] : shallow[at];
          tr100 = tg100 = tb100 = k == 'q' ? 100 : here.land ? 82 : here.r;
          bank = false;
        } else {
          int g = k == 's' ? GR_SAND : k == 'e' ? GR_DIRT : k == 'k' ? GR_ROCK : GR_GRASS;
          if (!from->look || from->look->ground != g) tr100 = tg100 = tb100 = 92;
          ground = g;
          c = ground_art(g)[at];
          bank = wet(a - 1, b) || wet(a + 1, b) || wet(a, b - 1) || wet(a, b + 1);
        }
      }
      if (is_land && here.calm) {
        const unsigned int even = ground_even(ground);
        c = mk((((c >> 16) & 255) + 2 * ((even >> 16) & 255)) / 3, (((c >> 8) & 255) + 2 * ((even >> 8) & 255)) / 3,
               ((c & 255) + 2 * (even & 255)) / 3);
      }
      int r = ((c >> 16) & 255) * tr100 / 100, g = ((c >> 8) & 255) * tg100 / 100,
          b = (c & 255) * tb100 / 100;
      if (bank) {
        r = r * 45 / 100; g = g * 45 / 100; b = b * 45 / 100;       // the bank, in shadow
      }
      if (mark) {
        float M = mine / known;
        int tr = (theirs >> 16) & 255, tg = (theirs >> 8) & 255, tb = theirs & 255;
        if (mine > 0 && mine < known && M >= 0.5f && (M - 0.5f) * ppt < 1.0f) {
          if (((wx + wy) & 7) < 5) { r = tr; g = tg; b = tb; }      // a dashed line
        }
      }
      out[i] = mk(r, g, b);
    }
  }
  if (ppt < 3) return;
// Crests on heavy seas and in the storm belt, as the sea has in play; then
// woods, rocks and reeds, the nearer over the farther
  for (int j = 1; j < ny - 1; j++) {
    for (int i = 1; i < nx - 1; i++) {
      const Cell &c = cells[i * ny + j];
      if (!c.known) continue;
      int x = x0 + i, y = y0 + j;
      unsigned int h = tile_hash(x, y);
      int sx = ax + x * ppt - left, sy = ay + y * ppt - top;
      bool clear = true;                      // the same all round: nothing hangs over an edge
      for (int k = 0; k < 9 && clear; k++) {
        const Cell &n = cells[(i + k / 3 - 1) * ny + j + k % 3 - 1];
        clear = n.known && n.land == c.land;
      }
      if (!c.land) {
        int ro = wm->roughness(x, y), every = (ro >= 2 ? 260 : ro == 1 ? 520 : 1700) / (ppt * ppt) + 1;
        if (!clear || h % every) continue;
        int px = sx + (h >> 8) % ppt, py = sy + (h >> 16) % ppt;
        static const int UP[6] = { 1, 0, 0, 0, 1, 1 };
        for (int k = 0; k < 5; k++) P.blend(px - 2 + k, py + UP[k], 0x9CB4C4, ro >= 2 ? 190 : 130);
        continue;
      }
      if (!c.look || c.look->grow == GROW_NONE || c.plan) continue;
// Each takes some 30 pixels of ground, so many to a league by the scale
      int room = ppt * ppt * c.look->thick, n = room / 130 + ((int)(h % 130) < room % 130 ? 1 : 0);
      for (int k = 0; k < n; k++) {
        unsigned int hk = tile_hash(x * 7 + k, y * 5 + k * 3);
        int px = sx + hk % ppt, py = sy + (n > 1 ? ppt * k / n : 0) + (hk >> 8) % std::max(1, ppt / n);
        if (!clear) {                          // at the water's edge: well in, or not at all
          if (ppt < 12) continue;
          px = sx + ppt / 2;
          py = sy + ppt / 2 + 3;
          if (k > 0) break;
        }
        draw_growth(P, c.look->grow, px, py, hk);
      }
    }
  }
// What's built there, as far as you've seen it
  for (int i = 0; i < nx; i++) {
    for (int j = 0; j < ny; j++) {
      const Cell &c = cells[i * ny + j];
      int x = x0 + i, y = y0 + j;
      if (!c.known) continue;
      int sx = ax + x * ppt - left, sy = ay + y * ppt - top;
      const std::string* s = c.plan ? c.plan : wm->surveyed(x, y);
      if (s) draw_survey(P, *s, sx, sy, ppt);
      else if (c.look == &LAND_LOOKS[sizeof(LAND_LOOKS) / sizeof(LAND_LOOKS[0]) - 1]) draw_far_built(P, wm, x, y, sx, sy, ppt);
    }
  }
  for (int j = 0; j < ny && ppt >= TOWN_SCALE; j++) {        // the nearer over the farther
    for (int row = 0; row < N; row++) {
      for (int i = 0; i < nx; i++) {
        const Cell &c = cells[i * ny + j];
        if (c.plan) draw_survey_growth(P, *c.plan, row, ax + (x0 + i) * ppt - left, ay + (y0 + j) * ppt - top, x0 + i, y0 + j, ppt);
      }
    }
  }
// What you haven't seen goes back to what you've been told: over the lot, so nothing hangs out of a league
// half seen.  The edge of what you've seen is rounded off, and the odd sliver between two trunks left out.
  const int R = ppt / 12, pad = 2 * R, mw = aw + 2 * pad, mh = ah + 2 * pad;
  std::vector<int> lit(mw * mh, 0), sum(mw * mh);
  std::vector<char> house(mw * mh, 0), tell(nx * ny, 0);
  bool all = true;
  for (int i = 0; i < nx; i++) {
    for (int j = 0; j < ny; j++) {
      const Cell &c = cells[i * ny + j];
      int x = x0 + i, y = y0 + j;
      if (!c.known) { all = false; continue; }
      const std::string* part = wm->sighted(x, y);
      bool full = !part && (!c.land || wm->seen(x, y));
      if (!full) all = false;
      tell[i * ny + j] = full || !part;
      int round = 0;
      for (int k = 0; k < 9 && !tell[i * ny + j]; k++) {              // the rest of an island you've been told of
        bool charted = wm->charted(x + k / 3 - 1, y + k % 3 - 1);
        round += charted;
        tell[i * ny + j] = charted && !wm->seen(x + k / 3 - 1, y + k % 3 - 1);
      }
      if (round >= 8) tell[i * ny + j] = 1;                          // or a gap in the middle of what you know
      if (!full && !part) continue;
      const std::string* plan = wm->surveyed(x, y);
      int sx = x * ppt - left + pad, sy = y * ppt - top + pad;
      for (int b = std::max(0, -sy); b < std::min(ppt, mh - sy); b++) {
        for (int a = std::max(0, -sx); a < std::min(ppt, mw - sx); a++) {
          int k = (a * N + N / 2) / ppt * N + (b * N + N / 2) / ppt;
          if (part && (*part)[k] != '1') continue;
          lit[(sy + b) * mw + sx + a] = 256;
          if (plan && (*plan)[k] >= 'A' && (*plan)[k] <= 'H') house[(sy + b) * mw + sx + a] = 1;
        }
      }
    }
  }
  if (all) return;
  for (int pass = 0; pass < 4 && R > 0; pass++) {
    const int along = pass % 2 ? mw : 1, n = pass % 2 ? mh : mw, lines = pass % 2 ? mw : mh, step = pass % 2 ? 1 : mw;
    for (int l = 0; l < lines; l++) {
      int* in = &lit[l * step];
      int* to = &sum[l * step];
      int got = 0;
      for (int k = -R; k < n; k++) {
        if (k + R < n) got += in[(k + R) * along];
        if (k - R - 1 >= 0) got -= in[(k - R - 1) * along];
        if (k >= 0) to[k * along] = got / (2 * R + 1);
      }
    }
    lit.swap(sum);
  }
  for (int j = 0; j < ah; j++) {
    if (ay + j < P.y0 || ay + j >= P.y1) continue;
    unsigned int* out = P.px + (ay + j) * P.w + ax;
    for (int i = std::max(0, P.x0 - ax); i < std::min(aw, P.x1 - ax); i++) {
      int m = (j + pad) * mw + i + pad, light = house[m] ? 256 : lit[m];
      int wx = left + i, wy = top + j, l = lean[j * aw + i];
      if (l >= 0) {                                                  // as much seen as the shore it belongs to
        int lx = x0 + l / ny, ly = y0 + l % ny;
        const std::string* part = wm->sighted(lx, ly);
        int a = std::max(0, std::min(ppt - 1, wx - lx * ppt)), b = std::max(0, std::min(ppt - 1, wy - ly * ppt));
        bool seen = part ? (*part)[(a * N + N / 2) / ppt * N + (b * N + N / 2) / ppt] == '1' : wm->seen(lx, ly);
        light = seen ? 256 : 0;
      }
      if (light >= 112) continue;
      int ix = (int)floor((float)wx / ppt) - x0, iy = (int)floor((float)wy / ppt) - y0;
      unsigned int dark = tell[ix * ny + iy] ? told[j * aw + i] : 0, c = out[i];
      const Cell &here = cells[ix * ny + iy];
      bool edge = light >= 92 && here.known && (!here.land || here.look);
      out[i] = !edge ? dark : mk((((c >> 16) & 255) + ((dark >> 16) & 255)) / 2, (((c >> 8) & 255) + ((dark >> 8) & 255)) / 2,
                                 ((c & 255) + (dark & 255)) / 2);
    }
  }
}

namespace {

// A note of yours: a slip of paper with a turned-down corner
// The marks' pictures (tools/add_sprites.py), and the part of the square each fills
struct Town_art { std::vector<unsigned int> px; int x0, y0, x1, y1; };
const Town_art* town_art(int icon)
{
  static Town_art art[ICON_TOLD + 1];
  static const char* IDS[ICON_TOLD + 1] = {          // in Chart_icon's order
    "sk_map_you", "sk_map_pin", "sk_map_camp", "sk_map_hamlet", "sk_map_village", "sk_map_town", "sk_map_ruins",
    "sk_map_cross", "sk_map_crate", "sk_map_place", "sk_map_boat", "sk_map_note", "sk_map_told" };
  Town_art &a = art[icon];
  if (a.px.empty()) {
    if (!tile_art(IDS[icon], a.px)) {
      a.px.clear();
      return NULL;
    }
    a.x0 = a.y0 = TILE_ART;
    a.x1 = a.y1 = 0;
    for (int i = 0; i < TILE_ART * TILE_ART; i++) {
      if (!a.px[i]) continue;
      a.x0 = std::min(a.x0, i % TILE_ART);
      a.x1 = std::max(a.x1, i % TILE_ART + 1);
      a.y0 = std::min(a.y0, i / TILE_ART);
      a.y1 = std::max(a.y1, i / TILE_ART + 1);
    }
  }
  return &a;
}

void town_size(int icon, bool small, int &w, int &h)
{
  const Town_art* a = town_art(icon);
  w = a ? a->x1 - a->x0 : 8;
  h = a ? a->y1 - a->y0 : 8;
  if (small && a) {
    w = (w + 1) / 2;
    h = (h + 1) / 2;
  }
}

} // namespace

int settlement_icon(Hist_settlement &s)
{
  if (s.state != SETTLEMENT_ALIVE) return ICON_RUINS;
  int n = s.population;
  return n < 70 ? ICON_CAMP : n < 200 ? ICON_HAMLET : n < 600 ? ICON_VILLAGE : ICON_TOWN;
}

// A settlement by its size, flying its people's colour (flag 0: none)
void draw_settlement(const Pix &P, int icon, float x, float y, unsigned int flag, bool small, int big)
{
  const Town_art* a = town_art(icon);
  if (!a) {                                   // no tileset
    P.square(x, y, 8, flag ? flag : 0x6A6A6A, icon == ICON_RUINS);
    return;
  }
  int w, h;
  town_size(icon, small, w, h);
  int X = (int)floor(x) - w / 2, Y = (int)floor(y) - h / 2;
  for (int j = 0; j < h && big == 1; j++) {
    for (int i = 0; i < w; i++) {
      if (!small) {
        unsigned int c = a->px[(a->y0 + j) * TILE_ART + a->x0 + i];
        if (c) P.put(X + i, Y + j, c);
        continue;
      }
      int r = 0, g = 0, b = 0, n = 0;
      for (int k = 0; k < 4; k++) {
        int u = a->x0 + i * 2 + k % 2, v = a->y0 + j * 2 + k / 2;
        unsigned int c = u < a->x1 && v < a->y1 ? a->px[v * TILE_ART + u] : 0;
        if (!c) continue;
        r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255;
        n++;
      }
      if (n >= 2) P.put(X + i, Y + j, mk(r / n, g / n, b / n));
    }
  }
  if (big > 1) {
    for (int j = 0; j < h * big; j++) {
      for (int i = 0; i < w * big; i++) {
        unsigned int c = a->px[(a->y0 + j / big) * TILE_ART + a->x0 + i / big];
        if (c) P.put((int)floor(x) - w * big / 2 + i, (int)floor(y) - h * big / 2 + j, c);
      }
    }
    X = (int)floor(x) - w * big / 2;
    Y = (int)floor(y) - h * big / 2;
    w *= big;
  }
  if (!flag) return;
  if (big > 1) {
    const unsigned int shade = mk(((flag >> 16) & 255) * 2 / 3, ((flag >> 8) & 255) * 2 / 3, (flag & 255) * 2 / 3);
    int fx = X + w - 12, fy = Y - 6;
    P.rect(fx - 2, fy - 2, 18, 12, 0x12110C);
    P.rect(fx - 2, fy + 8, 6, 8, 0x12110C);
    P.rect(fx, fy, 2, 14, 0x8A7250);
    P.rect(fx + 2, fy, 12, 8, flag);
    P.rect(fx + 2, fy + 6, 12, 2, shade);
    P.rect(fx + 8, fy, 2, 8, shade);
    return;
  }
  int fw = small ? 4 : 6, fh = small ? 3 : 4, fx = X + w - (small ? 4 : 6), fy = Y - (small ? 2 : 3);
  unsigned int dim = mk(((flag >> 16) & 255) * 2 / 3, ((flag >> 8) & 255) * 2 / 3, (flag & 255) * 2 / 3);
  P.rect(fx - 1, fy - 1, fw + 3, fh + 2, 0x12110C);
  P.rect(fx - 1, fy + fh, 3, small ? 2 : 4, 0x12110C);
  P.rect(fx, fy, 1, fh + (small ? 1 : 3), 0x8A7250);
  P.rect(fx + 1, fy, fw, fh, flag);
  P.rect(fx + 1, fy + fh - 1, fw, 1, dim);
  P.rect(fx + 1 + fw / 2, fy, 1, fh, dim);          // a fold in it
}

// Over a town that's drawn as it is, the flag alone says whose it is
void draw_town_flag(const Pix &P, float x, float y, unsigned int rgb)
{
  int X = (int)floor(x), Y = (int)floor(y);
  P.rect(X - 1, Y - 11, 9, 7, 0x12110C);
  P.rect(X - 1, Y - 5, 3, 6, 0x12110C);
  P.rect(X, Y - 10, 1, 10, 0x8A7250);
  P.rect(X + 1, Y - 10, 6, 5, rgb);
  P.rect(X + 1, Y - 6, 6, 1, mk(((rgb >> 16) & 255) * 2 / 3, ((rgb >> 8) & 255) * 2 / 3, (rgb & 255) * 2 / 3));
}

void draw_chart_icon(const Pix &P, int icon, float x, float y, unsigned int rgb)
{
  if (icon >= ICON_CAMP && icon <= ICON_RUINS) {
    draw_settlement(P, icon, x, y, rgb, false);
    return;
  }
  if (icon == ICON_YOU && rgb) {
    P.arrow(x, y, 0, -1, 6, 0xE8E8E0);
    return;
  }
  const Town_art* a = town_art(icon);
  if (!a) {                                   // no tileset
    P.disc(x, y, 4, rgb ? rgb : 0xE8E8E0);
    return;
  }
  int w = a->x1 - a->x0, h = a->y1 - a->y0;
  int X = (int)floor(x) - w / 2, Y = (int)floor(y) - (icon == ICON_TARGET ? h - 1 : h / 2);   // a pin: its point
  for (int j = 0; j < h; j++) {
    for (int i = 0; i < w; i++) {
      unsigned int c = a->px[(a->y0 + j) * TILE_ART + a->x0 + i];
      if (!c) continue;
      if (icon == ICON_PLACE && rgb) {        // the grey picture in its danger's colour
        c = mk((int)((c >> 16) & 255) * (int)((rgb >> 16) & 255) / 190, (int)((c >> 8) & 255) * (int)((rgb >> 8) & 255) / 190,
               (int)(c & 255) * (int)(rgb & 255) / 190);
      }
      P.put(X + i, Y + j, c);
    }
  }
}

unsigned int landmark_colour(int difficulty)
{
  return difficulty == 1 ? 0x7C9C58 : difficulty == 2 ? 0xC0943C : 0xB0483A;
}

void draw_chart_pixels(Worldmap* wm, int ax, int ay, int aw, int ah,
                       int cx, int cy, int ppt, const Chart_look &look)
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
// Ground and water; uncharted is black
  draw_chart_ground(P, wm, ax, ay, aw, ah, cx, cy, ppt, look.people);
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
  const bool small = ppt <= 4;
  const int big = ppt >= 24 ? 2 : 1;
// A town you've walked through is drawn as it is
  auto as_it_is = [&](Hist_settlement &st) {
    return ppt >= TOWN_SCALE && st.state == SETTLEMENT_ALIVE && wm->surveyed(st.pos.x, st.pos.y);
  };
// How far each settlement's picture reaches from its middle
  std::vector<int> reach_x(h.settlements.size()), reach_y(h.settlements.size());
  for (int s = 0; s < h.settlements.size(); s++) {
    int w, tall;
    town_size(settlement_icon(h.settlements[s]), small, w, tall);
    reach_x[s] = w * big / 2;
    reach_y[s] = tall * big / 2;
    if (as_it_is(h.settlements[s])) reach_x[s] = reach_y[s] = ppt / 2;
  }
  for (int pass = 0; pass < 2; pass++) {
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &st = h.settlements[s];
      bool alive = (st.state == SETTLEMENT_ALIVE);
      if (alive != (pass == 1)) continue;
      if (alive && wm->chart_harbors && !wm->chart_harbors->count(s)) continue;
      if (!alive && !wm->seen(st.pos.x, st.pos.y)) continue;
      float x = SX(st.pos.x) + ppt / 2.0f, y = SY(st.pos.y) + ppt / 2.0f;
      if (as_it_is(st)) draw_town_flag(P, x, y, h.factions[st.faction].rgb);
      else draw_settlement(P, settlement_icon(st), x, y, alive ? h.factions[st.faction].rgb : 0, small, big);
// Snakeskin: people who'll attack you on sight - a red cross at its foot
      if (alive && GAME.worldmap && GAME.attacks_on_sight(st.faction)) {
        draw_chart_icon(P, ICON_HOSTILE, x - reach_x[s] + 1, y + reach_y[s] - 1);
      }
    }
  }
// Abandoned places you've charted: a diamond, green / amber / red by danger
  for (int i = 0; i < wm->landmarks.size(); i++) {
    Worldmap::Landmark &L = wm->landmarks[i];
    if (!wm->seen(L.pos.x, L.pos.y)) continue;
    bool above = ppt >= TOWN_SCALE && wm->surveyed(L.pos.x, L.pos.y);       // not over the building
    draw_chart_icon(P, ICON_PLACE, SX(L.pos.x) + ppt / 2.0f, SY(L.pos.y) + (above ? 0 : ppt / 2.0f),
                    landmark_colour(L.difficulty));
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
    draw_chart_icon(P, ICON_CARGO, SX(p.x) + ppt / 2.0f + reach_x[s], SY(p.y) + ppt / 2.0f + reach_y[s]);
  }
// The marked harbor: a pin stuck in it
  if (target.x != -9) {
    draw_chart_icon(P, ICON_TARGET, SX(target.x) + ppt / 2.0f - reach_x[wm->chart_target] / 2,
                    SY(target.y) + ppt / 2.0f - reach_y[wm->chart_target] / 2);
  }
// Boats of yours you left somewhere
  for (int i = 0; i < wm->chart_fleet.size(); i++) {
    draw_chart_icon(P, ICON_BOAT, SX(wm->chart_fleet[i].x) + ppt / 2.0f, SY(wm->chart_fleet[i].y) + ppt / 2.0f);
  }
// Notes of yours you put on the chart
  std::vector<Sea_note*> notes;
  if (GAME.worldmap == wm) {
    for (int i = 0; i < GAME.sea_notes.size(); i++) {
      Sea_note &n = GAME.sea_notes[i];
      if (n.kind != 3 || n.mark != 1) continue;
      notes.push_back(&n);
      draw_chart_icon(P, ICON_NOTE, SX(n.chart.x) + ppt / 2.0f, SY(n.chart.y) + ppt / 2.0f);
    }
  }
// You: an arrow the way you're heading
  if (wm->chart_boat.x >= 0) {
    float x = SX(wm->chart_boat.x) + ppt / 2.0f, y = SY(wm->chart_boat.y) + ppt / 2.0f;
    float s = std::max(7.0f, std::min(13.0f, ppt * 0.8f + 3));
    if (wm->chart_heading.x == 0 && wm->chart_heading.y == 0) {
      draw_chart_icon(P, ICON_YOU, x, y);
    } else {
      P.arrow(x, y, wm->chart_heading.x, wm->chart_heading.y, s, 0xE8E8E0);
    }
  }
// The cursor: corner brackets
  if (look.cursor.x >= 0) {
    float x = SX(look.cursor.x) + ppt / 2.0f, y = SY(look.cursor.y) + ppt / 2.0f;
    int r = (int)(ppt / 2.0f + 5), X = (int)floor(x), Y = (int)floor(y);
    for (int s = 0; s < h.settlements.size(); s++) {        // round the whole of a settlement
      if (h.settlements[s].pos.x != look.cursor.x || h.settlements[s].pos.y != look.cursor.y) continue;
      if (h.settlements[s].state == SETTLEMENT_ALIVE ? wm->chart_harbors && !wm->chart_harbors->count(s) :
          !wm->seen(look.cursor.x, look.cursor.y)) continue;
      r = std::max(r, std::max(reach_x[s], reach_y[s]) + 4);
    }
    const int l = std::max(4, r / 2);
    for (int pass = 0; pass < 2; pass++) {
      int e = pass == 0 ? 1 : 0;
      unsigned int c = pass == 0 ? 0x12110C : 0xE8E8E0;
      for (int k = 0; k < 4; k++) {
        int px = k % 2 ? X + r - 1 : X - r, py = k / 2 ? Y + r - 1 : Y - r;
        P.rect((k % 2 ? px - l + 2 : px) - e, py - e, l + 2 * e, 2 + 2 * e, c);
        P.rect(px - e, (k / 2 ? py - l + 2 : py) - e, 2 + 2 * e, l + 2 * e, c);
      }
    }
  }
  struct Box { int x0, y0, x1, y1; };
  std::vector<Box> taken;
// Names: the marked harbor first, then your notes, harbors, islands; none overlap
  if (look.labels) {
    for (int i = 0; i < notes.size(); i++) {
      int x = (int)(SX(notes[i]->chart.x) + ppt / 2.0f), y = (int)(SY(notes[i]->chart.y) + ppt / 2.0f);
      Box b = { x - 7, y - 8, x + 7, y + 8 };
      taken.push_back(b);
    }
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
      Box b = { x - reach_x[s] - 1, y - reach_y[s] - 4, x + reach_x[s] + 2, y + reach_y[s] + 1 };
      taken.push_back(b);
    }
    if (target.x != -9) {
      Lab l;
      l.s = h.settlements[wm->chart_target].name;
      l.x = (int)(SX(target.x) + ppt / 2.0f + reach_x[wm->chart_target] + 5);
      l.alt_x = (int)(SX(target.x) + ppt / 2.0f - reach_x[wm->chart_target] - 5 - fw * (int)l.s.size());
      l.y = (int)(SY(target.y) + ppt / 2.0f - fh / 2.0f);
      l.c = 0xF0A890;
      l.ax = (int)(SX(target.x) + ppt / 2.0f);
      l.ay = (int)(SY(target.y) + ppt / 2.0f);
      l.ar = reach_y[wm->chart_target] + 9;
      ls.push_back(l);
    }
    for (int i = 0; i < notes.size(); i++) {
      Lab l;
      l.s = notes[i]->title;
      if (l.s.size() > 24) l.s = l.s.substr(0, 22) + "..";
      l.ax = (int)(SX(notes[i]->chart.x) + ppt / 2.0f);
      l.ay = (int)(SY(notes[i]->chart.y) + ppt / 2.0f);
      l.ar = 9;
      l.x = l.ax + 11;
      l.alt_x = l.ax - 11 - fw * (int)l.s.size();
      l.y = l.ay - fh / 2;
      l.c = 0xF4E6BC;
      ls.push_back(l);
    }
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &st = h.settlements[s];
      if (st.state != SETTLEMENT_ALIVE || s == wm->chart_target) continue;
      if (wm->chart_harbors && !wm->chart_harbors->count(s)) continue;
      Lab l;
      l.s = st.name;
      l.x = (int)(SX(st.pos.x) + ppt / 2.0f + reach_x[s] + 5);
      l.y = (int)(SY(st.pos.y) + ppt / 2.0f - fh / 2.0f);
      l.c = GAME.worldmap && GAME.attacks_on_sight(st.faction) ? 0xFF7A6A : 0x8FEAFF;
      l.alt_x = (int)(SX(st.pos.x) + ppt / 2.0f - reach_x[s] - 5 - fw * (int)l.s.size());
      l.ax = (int)(SX(st.pos.x) + ppt / 2.0f);
      l.ay = (int)(SY(st.pos.y) + ppt / 2.0f);
      l.ar = reach_y[s] + 5;
      ls.push_back(l);
    }
    for (int i = 0; i < wm->landmarks.size(); i++) {
      Worldmap::Landmark &L = wm->landmarks[i];
      if (!wm->seen(L.pos.x, L.pos.y)) continue;
      Lab l;
      std::string nm = wm->landmark_name(i);
      if (!nm.empty()) nm[0] = toupper(nm[0]);
      l.s = nm;
      l.x = (int)(SX(L.pos.x) + ppt / 2.0f + 9);
      l.alt_x = (int)(SX(L.pos.x) + ppt / 2.0f - 9 - fw * (int)l.s.size());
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
        if (!ls[i].s.empty() && P.text(x, y, ls[i].s, ls[i].c)) {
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
