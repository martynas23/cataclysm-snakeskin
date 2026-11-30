#include "emblem.h"
#include "history.h"
#include "navdraw.h"
#include "catacurse.h"
#include <cmath>
#include <vector>
#include <algorithm>

/* Snakeskin: faction emblems.  Everything is drawn on a 31 x 31 grid and
 * scaled up a whole number of times, so it stays pixel art at any size:
 *
 *   rim     a bevelled silver ring, lit from the top left
 *   field   the faction's colour in a few glossy bands, maybe with a ring,
 *           a circle of studs or a darker half
 *   motif   one of the 15 x 15 pictures below, in white, cream, gold or
 *           black, with a drop shadow
 *
 * The choices come from a hash of the faction's name, so a faction keeps its
 * emblem for good without anything being saved.
 */

namespace {

const int G = 31;              // the grid
const float C = 15.0f;         // its centre

struct Motif
{
  const char* name;
  const char* rows[15];        // 'X' is ink; NULL ends a short picture
};

const Motif MOTIFS[] = {
  { "anchor", {
    "......XXX......",
    "......X.X......",
    "......XXX......",
    ".......X.......",
    "....XXXXXXX....",
    ".......X.......",
    ".......X.......",
    ".......X.......",
    ".......X.......",
    "X......X......X",
    "XX.....X.....XX",
    "X.X....X....X.X",
    "...X...X...X...",
    "....XX.X.XX....",
    "......XXX......" } },
  { "fish", {
    "....XXXXX......",
    "..XX.....XX...X",
    ".X.X.......X.XX",
    "X...........X.X",
    ".X.........X.XX",
    "..XX.....XX...X",
    "....XXXXX......", NULL } },
  { "pair of crossed blades", {
    "X.............X",
    ".X...........X.",
    "..X.........X..",
    "...X.......X...",
    "....X.....X....",
    ".....X...X.....",
    "......X.X......",
    ".......X.......",
    "......X.X......",
    ".X...X...X...X.",
    "..X.X.....X.X..",
    "...X.......X...",
    "..X.X.....X.X..",
    ".X...X...X...X.",
    "X.............X" } },
  { "star", {
    ".......X.......",
    "......X.X......",
    "......X.X......",
    ".....X...X.....",
    "XXXXXX...XXXXXX",
    ".X...........X.",
    "..X.........X..",
    "...X.......X...",
    "....X.....X....",
    "...X.......X...",
    "...X...X...X...",
    "..X...X.X...X..",
    "..X..X...X..X..",
    ".X.XX.....XX.X.",
    ".XX.........XX." } },
  { "sun", {
    ".......X.......",
    ".......X.......",
    "..X....X....X..",
    "...X.......X...",
    "......XXX......",
    ".....X...X.....",
    "....X.....X....",
    "XXX.X.....X.XXX",
    "....X.....X....",
    ".....X...X.....",
    "......XXX......",
    "...X.......X...",
    "..X....X....X..",
    ".......X.......",
    ".......X......." } },
  { "crescent", {
    "X.............X",
    "XX...........XX",
    "X.X.........X.X",
    "X..X.......X..X",
    "X...XX...XX...X",
    ".X....XXX....X.",
    ".X...........X.",
    "..X.........X..",
    "...XX.....XX...",
    ".....XXXXX.....", NULL } },
  { "skull", {
    "....XXXXXXX....",
    "..XX.......XX..",
    ".X...........X.",
    "X.............X",
    "X..XXX...XXX..X",
    "X..X.X...X.X..X",
    "X..XXX...XXX..X",
    ".X.....X.....X.",
    "..X...X.X...X..",
    "...X.......X...",
    "...X.X.X.X.X...",
    "...X.X.X.X.X...",
    "....XXXXXXX....", NULL } },
  { "key", {
    ".....XXXXX.....",
    "....X.....X....",
    "....X..X..X....",
    "....X.....X....",
    ".....XXXXX.....",
    ".......X.......",
    ".......X.......",
    ".......X.......",
    ".......X.......",
    ".......XXXX....",
    ".......X.......",
    ".......XXX.....",
    ".......X.......",
    ".......XXXX....", NULL } },
  { "gull", {
    "XX...........XX",
    "..XX.......XX..",
    "....X.....X....",
    ".....X...X.....",
    "......XXX......",
    ".......X.......",
    "...............",
    "...............",
    "......XX...XX..",
    "........X.X....",
    ".........X.....", NULL } },
  { "lighthouse", {
    ".......X.......",
    "X.....XXX.....X",
    ".XX..X...X..XX.",
    ".....XXXXX.....",
    "......X.X......",
    "......X.X......",
    "......XXX......",
    "......X.X......",
    ".....X...X.....",
    ".....XXXXX.....",
    ".....X...X.....",
    "....X.....X....",
    "....X..X..X....",
    "....X.X.X.X....",
    "XXXXXXXXXXXXXXX" } },
  { "flame", {
    ".......X.......",
    "......X.X......",
    ".....X...X.....",
    "....X.....X....",
    "...X...X...X...",
    "..X...X.X...X..",
    "..X..X...X..X..",
    ".X...X...X...X.",
    ".X...X...X...X.",
    ".X....X.X....X.",
    "..X....X....X..",
    "...X.......X...",
    "....XXXXXXX....", NULL } },
  { "set of waves", {
    "..XX.....XX....",
    ".X..X...X..X...",
    "X....XXX....XXX",
    "...............",
    "..XX.....XX....",
    ".X..X...X..X...",
    "X....XXX....XXX",
    "...............",
    "..XX.....XX....",
    ".X..X...X..X...",
    "X....XXX....XXX", NULL } },
  { "serpent", {
    "........XXX....",
    ".......X.X.X...",
    ".......X...X...",
    "........X.X....",
    ".....XXXX......",
    "...XX..........",
    "..X............",
    "..X............",
    "...XX..........",
    ".....XXXXX.....",
    "..........X....",
    "...........X...",
    "...........X...",
    "..........X....",
    "..XXXXXXXX....." } },
  { "ship's wheel", {
    ".......X.......",
    ".X.....X.....X.",
    "..X..XXXXX..X..",
    "...XX..X..XX...",
    "...XX..X..XX...",
    "..X..X.X.X..X..",
    "..X...XXX...X..",
    "XXXXXXX.XXXXXXX",
    "..X...XXX...X..",
    "..X..X.X.X..X..",
    "...XX..X..XX...",
    "...XX..X..XX...",
    "..X..XXXXX..X..",
    ".X.....X.....X.",
    ".......X......." } },
  { "heart", {
    "..XXX.....XXX..",
    ".X...X...X...X.",
    "X.....X.X.....X",
    "X......X......X",
    "X.............X",
    ".X...........X.",
    "..X.........X..",
    "...X.......X...",
    "....X.....X....",
    ".....X...X.....",
    "......X.X......",
    ".......X.......", NULL } },
  { "mortar and pestle", {
    "...........X...",
    "..........X.X..",
    ".........X.X...",
    "........X.X....",
    ".......X.X.....",
    "XXXXXXXXXXXXXXX",
    ".X...........X.",
    ".X...........X.",
    "..X.........X..",
    "...X.......X...",
    "....XX...XX....",
    ".....X...X.....",
    "....XXXXXXX....", NULL } },
  { "sail", {
    ".......X.......",
    ".......XX......",
    ".......X.X.....",
    "......XX..X....",
    ".....X.X...X...",
    "....X..X....X..",
    "...X...X.....X.",
    "..XXXXXX.XXXXXX",
    ".......X.......",
    "XXXXXXXXXXXXXXX",
    ".X...........X.",
    "..XXXXXXXXXXX..", NULL } },
  { "trident", {
    "X.....X.....X",
    "XX...XXX...XX",
    "X.X...X...X.X",
    "X.....X.....X",
    "X.....X.....X",
    "XX....X....XX",
    ".XXXXXXXXXXX.",
    "......X......",
    "......X......",
    "......X......",
    ".....XXX.....",
    "......X......",
    "......X......",
    "......X......",
    "......X......" } },
  { "ear of wheat", {
    ".......X.......",
    "......XXX......",
    ".....XX.XX.....",
    "......XXX......",
    ".....XX.XX.....",
    "......XXX......",
    ".....XX.XX.....",
    "......XXX......",
    ".......X.......",
    "..XX...X...XX..",
    "...XX..X..XX...",
    "....XXXXXXX....",
    ".......X.......",
    ".......X.......",
    ".......X......." } },
  { "eye", {
    ".....XXXXX.....",
    "...XX.....XX...",
    "..X...XXX...X..",
    ".X...X...X...X.",
    "X....X.X.X....X",
    ".X...X...X...X.",
    "..X...XXX...X..",
    "...XX.....XX...",
    ".....XXXXX.....", NULL } },
  { "tower", {
    "XXX..XXXXX..XXX",
    "X.X..X...X..X.X",
    "X.XXXX...XXXX.X",
    "X.............X",
    ".XXXXXXXXXXXXX.",
    "..X.........X..",
    "..X...XXX...X..",
    "..X...X.X...X..",
    "..X.........X..",
    "..X.........X..",
    "..X...XXX...X..",
    "..X..X...X..X..",
    "..X..X...X..X..",
    ".XX..X...X..XX.",
    "XXXXXXXXXXXXXXX" } },
  { "crown", {
    "X......X......X",
    "XX....X.X....XX",
    "X.X..X...X..X.X",
    "X..XX.....XX..X",
    "X.............X",
    "X.............X",
    "XXXXXXXXXXXXXXX",
    "X..X...X...X..X",
    "XXXXXXXXXXXXXXX", NULL } },
  { "hook", {
    ".......XXX.....",
    ".......X.X.....",
    ".......XXX.....",
    "........X......",
    "........X......",
    "........X......",
    "........X......",
    "........X......",
    "X.......X......",
    "XX......X......",
    "X.X.....X......",
    ".X.....X.......",
    "..X...X........",
    "...XXX.........", NULL } },
  { "pair of crossed oars", {
    "XX...........XX",
    "X.X.........X.X",
    ".X.X.......X.X.",
    "..XX.......XX..",
    "....X.....X....",
    ".....X...X.....",
    "......X.X......",
    ".......X.......",
    "......X.X......",
    ".....X...X.....",
    "....X.....X....",
    "...X.......X...",
    "..X.........X..",
    ".XX.........XX.",
    "XX...........XX" } },
  { "stag", {
    "X.X.X.....X.X.X",
    "XXXXX.....XXXXX",
    "..X.X.....X.X..",
    "..XXX.....XXX..",
    "....X.....X....",
    "....XX...XX....",
    ".....XX.XX.....",
    "...XX.XXX.XX...",
    "....X.....X....",
    ".....X...X.....",
    ".....X.X.X.....",
    ".....X...X.....",
    "......X.X......",
    "......X.X......",
    ".......X......." } },
  { "whale's tail", {
    "XX...........XX",
    "X.XX.......XX.X",
    ".X..XX...XX..X.",
    "..XX..X.X..XX..",
    "....XX.X.XX....",
    "......X.X......",
    "......X.X......",
    "......X.X......",
    "......X.X......",
    ".....X...X.....",
    "...............",
    "XX..XX...XX..XX",
    "..XX..XXX..XX..", NULL } },
  { "double axe", {
    ".......X.......",
    "X.....XXX.....X",
    "XX....X.X....XX",
    "X.X...X.X...X.X",
    "X..X..X.X..X..X",
    "X...XXX.XXX...X",
    "X..X..X.X..X..X",
    "X.X...X.X...X.X",
    "XX....X.X....XX",
    "X.....X.X.....X",
    "......X.X......",
    "......X.X......",
    "......X.X......",
    "......X.X......",
    "......XXX......" } },
  { "bell", {
    ".......X.......",
    "......X.X......",
    ".....XXXXX.....",
    "....X.....X....",
    "....X.....X....",
    "....X.....X....",
    "...X.......X...",
    "...X.......X...",
    "..X.........X..",
    ".X...........X.",
    "XXXXXXXXXXXXXXX",
    "......X.X......",
    ".......X.......", NULL } },
  { "pair of scales", {
    ".......X.......",
    ".XXXXXXXXXXXXX.",
    ".X.....X.....X.",
    "X.X....X....X.X",
    "X..X...X...X..X",
    "XXXXX..X..XXXXX",
    ".XXX...X...XXX.",
    ".......X.......",
    ".......X.......",
    ".......X.......",
    ".......X.......",
    ".....XXXXX.....", NULL } },
  { "compass rose", {
    ".......X.......",
    ".......X.......",
    "......XXX......",
    "...X..X.X..X...",
    ".....X.X.X.....",
    "....XX.X.XX....",
    "..XX...X...XX..",
    "XX..XXXXXXX..XX",
    "..XX...X...XX..",
    "....XX.X.XX....",
    ".....X.X.X.....",
    "...X..X.X..X...",
    "......XXX......",
    ".......X.......",
    ".......X......." } },
  { "scallop shell", {
    ".....XXXXX.....",
    "...XX.X.X.XX...",
    "..X..X.X.X..X..",
    ".X..X..X..X..X.",
    ".X.X...X...X.X.",
    "X..X...X...X..X",
    "X.X....X....X.X",
    "X.X....X....X.X",
    ".XX....X....XX.",
    "..XXXXXXXXXXX..",
    "....XXX.XXX....",
    "...X.......X...",
    "...XXXXXXXXX...", NULL } },
  { "beehive", {
    "......XXX......",
    "....XX...XX....",
    "...X.......X...",
    "...XXXXXXXXX...",
    "..X.........X..",
    "..XXXXXXXXXXX..",
    ".X...........X.",
    ".XXXXXXXXXXXXX.",
    "X.............X",
    "X.....XXX.....X",
    "X.....X.X.....X",
    "XXXXXXXXXXXXXXX", NULL } },
};
const int MOTIF_COUNT = sizeof(MOTIFS) / sizeof(MOTIFS[0]);

enum { M_ANCHOR, M_FISH, M_BLADES, M_STAR, M_SUN, M_CRESCENT, M_SKULL, M_KEY,
       M_GULL, M_LIGHTHOUSE, M_FLAME, M_WAVES, M_SERPENT, M_WHEEL, M_HEART,
       M_STAFF /* mortar and pestle */, M_SAIL, M_TRIDENT, M_WHEAT, M_EYE, M_TOWER, M_CROWN, M_HOOK,
       M_OARS, M_STAG, M_WHALE, M_AXE, M_BELL, M_SCALES, M_COMPASS, M_SHELL, M_HIVE };

// The motifs that suit each kind of faction, best first
std::vector<int> pool_for(int type)
{
  static const int SETTLERS[] = { M_FISH, M_WHEAT, M_ANCHOR, M_GULL, M_SAIL, M_SUN, M_LIGHTHOUSE,
                                  M_STAG, M_HIVE, M_SHELL, M_OARS, M_BELL, -1 };
  static const int MILITARY[] = { M_BLADES, M_STAR, M_TOWER, M_ANCHOR, M_TRIDENT, M_AXE,
                                  M_LIGHTHOUSE, M_CROWN, M_COMPASS, -1 };
  static const int FAITH[]    = { M_SUN, M_EYE, M_CRESCENT, M_BELL, M_FLAME, M_STAR, M_KEY,
                                  M_GULL, M_SHELL, -1 };
  static const int TRADERS[]  = { M_KEY, M_SCALES, M_WHEEL, M_SAIL, M_CROWN, M_LIGHTHOUSE,
                                  M_ANCHOR, M_COMPASS, M_STAR, M_WHALE, -1 };
  static const int BANDITS[]  = { M_SKULL, M_BLADES, M_SERPENT, M_HOOK, M_AXE, M_FLAME,
                                  M_TRIDENT, M_CRESCENT, -1 };
  static const int NOMADS[]   = { M_WAVES, M_SAIL, M_WHALE, M_CRESCENT, M_FISH, M_OARS,
                                  M_SERPENT, M_COMPASS, M_SHELL, M_STAR, M_GULL, -1 };
  static const int MEDICS[]   = { M_HEART, M_STAFF, M_SUN, M_BELL, M_GULL, M_EYE, M_SHELL, -1 };
  const int* p = SETTLERS;
  switch (type) {
    case FACTION_MILITARY: p = MILITARY; break;
    case FACTION_FAITH:    p = FAITH;    break;
    case FACTION_TRADERS:  p = TRADERS;  break;
    case FACTION_BANDITS:  p = BANDITS;  break;
    case FACTION_NOMADS:   p = NOMADS;   break;
    case FACTION_MEDICS:   p = MEDICS;   break;
    default: break;
  }
  std::vector<int> v;
  for (; *p >= 0; p++) v.push_back(*p);
  return v;
}

unsigned int name_hash(const std::string &s, int salt)
{
  unsigned int h = 2166136261u ^ (unsigned int)(salt * 7919);
  for (int i = 0; i < s.size(); i++) {
    h ^= (unsigned char)s[i];
    h *= 16777619u;
  }
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  h ^= h >> 15;
  return h;
}

struct Rgb { int r, g, b; };

Rgb rgb(int r, int g, int b)
{
  Rgb c;
  c.r = std::max(0, std::min(255, r));
  c.g = std::max(0, std::min(255, g));
  c.b = std::max(0, std::min(255, b));
  return c;
}

Rgb scale(Rgb c, float f)
{
  return rgb((int)(c.r * f), (int)(c.g * f), (int)(c.b * f));
}

unsigned int pack(Rgb c)
{
  return (c.r << 16) | (c.g << 8) | c.b;
}

// A richer shade of the faction's map colour
Rgb field_colour(nc_color c)
{
  switch (c) {
    case c_red:     return rgb(150,  28,  30);
    case c_ltred:   return rgb(196,  60,  48);
    case c_green:   return rgb( 40, 104,  48);
    case c_ltgreen: return rgb( 84, 150,  64);
    case c_blue:    return rgb( 36,  64, 150);
    case c_ltblue:  return rgb( 66, 112, 196);
    case c_cyan:    return rgb( 30, 120, 130);
    case c_ltcyan:  return rgb( 80, 176, 190);
    case c_magenta: return rgb(128,  36, 132);
    case c_pink:    return rgb(186,  76, 156);
    case c_brown:   return rgb(124,  80,  36);
    case c_yellow:  return rgb(206, 166,  52);
    case c_ltgray:  return rgb(156, 156, 150);
    case c_dkgray:  return rgb( 70,  70,  76);
    case c_white:   return rgb(222, 218, 204);
    default:        return rgb(110, 110, 110);
  }
}

const char* colour_word(nc_color c)
{
  switch (c) {
    case c_red:     return "crimson";
    case c_ltred:   return "red";
    case c_green:   return "green";
    case c_ltgreen: return "pale green";
    case c_blue:    return "blue";
    case c_ltblue:  return "sky blue";
    case c_cyan:    return "teal";
    case c_ltcyan:  return "pale teal";
    case c_magenta: return "purple";
    case c_pink:    return "rose";
    case c_brown:   return "brown";
    case c_yellow:  return "gold";
    case c_ltgray:  return "grey";
    case c_dkgray:  return "black";
    case c_white:   return "white";
    default:        return "grey";
  }
}

// Thin lines need contrast: black on light fields, gold only on dark ones
int pick_ink(nc_color colour, unsigned int q)
{
  Rgb b = field_colour(colour);
  int lum = (b.r * 30 + b.g * 59 + b.b * 11) / 100;
  if (lum > 125) return 3;                       // black
  if (colour == c_brown) return q < 5 ? 3 : 1;   // black or cream
  if (lum < 95) return q < 4 ? 0 : q < 7 ? 1 : 2;
  return q < 6 ? 0 : 1;                          // white or cream
}

struct Design
{
  int motif;
  int pattern;        // 0 plain, 1 ring, 2 studs, 3 darker half, 4 border band
  int ink;            // 0 white, 1 cream, 2 gold, 3 black
  bool mirror;
};

// Every faction's design at once, so motifs aren't shared while any are left
Design design_for(History &h, int id)
{
  std::vector<bool> used(MOTIF_COUNT, false);
  Design d;
  for (int f = 0; f <= id && f < h.factions.size(); f++) {
    Hist_faction &fac = h.factions[f];
    unsigned int hs = name_hash(fac.name, fac.id);
    std::vector<int> pool = pool_for(fac.type);
// Mostly one of the kind's first few, sometimes anything in its pool
    int start = (hs % 100 < 70) ? (hs >> 8) % std::min(3, (int)pool.size()) :
                                  (hs >> 8) % pool.size();
    int m = -1;
    for (int k = 0; k < pool.size() && m < 0; k++) {
      int c = pool[(start + k) % pool.size()];
      if (!used[c]) m = c;
    }
    for (int k = 0; k < MOTIF_COUNT && m < 0; k++) {     // the kind's all taken
      int c = (hs + k) % MOTIF_COUNT;
      if (!used[c]) m = c;
    }
    if (m < 0) m = pool[start];
    used[m] = true;
    if (f == id) {
      d.motif = m;
      unsigned int p = (hs >> 16) % 100;
      d.pattern = p < 40 ? 0 : p < 58 ? 1 : p < 74 ? 2 : p < 88 ? 3 : 4;
      d.ink = pick_ink(fac.color, (hs >> 24) % 10);
      d.mirror = ((hs >> 5) & 1) && m != M_KEY && m != M_SERPENT && m != M_STAFF;
    }
  }
  return d;
}

Rgb ink_colour(int ink)
{
  switch (ink) {
    case 0:  return rgb(244, 242, 232);
    case 1:  return rgb(232, 216, 170);
    case 2:  return rgb(236, 192,  70);
    default: return rgb( 22,  20,  24);
  }
}

// The motif as a 15 x 15 mask
void motif_mask(int m, bool mirror, bool mask[15][15])
{
  const Motif &mo = MOTIFS[m];
  int rows = 0, cols = 0;
  for (int r = 0; r < 15 && mo.rows[r]; r++) {
    rows = r + 1;
    cols = std::max(cols, (int)std::string(mo.rows[r]).size());
  }
  int oy = (15 - rows) / 2, ox = (15 - cols) / 2;
  for (int y = 0; y < 15; y++) for (int x = 0; x < 15; x++) mask[y][x] = false;
  for (int r = 0; r < rows; r++) {
    std::string row = mo.rows[r];
    for (int c = 0; c < row.size(); c++) {
      if (row[c] != 'X') continue;
      int x = ox + (mirror ? cols - 1 - c : c), y = oy + r;
      if (x >= 0 && x < 15 && y >= 0 && y < 15) mask[y][x] = true;
    }
  }
}

} // namespace

namespace {
void draw_design(const Design &d, nc_color colour, int px, int py, int k)
{
  Rgb base = field_colour(colour);
  Rgb ink = ink_colour(d.ink);
  bool mask[15][15];
  motif_mask(d.motif, d.mirror, mask);
  const int MO = 8;                    // the motif's corner on the grid
  unsigned int px_out[G][G];
  bool solid[G][G];
  for (int y = 0; y < G; y++) {
    for (int x = 0; x < G; x++) {
      float dx = x - C, dy = y - C, r = sqrtf(dx * dx + dy * dy);
      solid[y][x] = (r <= 15.4f);
      if (!solid[y][x]) continue;
      Rgb c;
      if (r > 14.6f) {
        c = rgb(40, 40, 46);                         // the outer edge
      } else if (r > 12.6f) {
// Silver rim, lit from the top left: three steps
        float light = r > 0 ? (-dx - dy) / (r * 1.414f) : 0;
        int v = light > 0.35f ? 226 : light > -0.35f ? 176 : 118;
        if (r < 13.3f) v -= 50;                      // the bevel's inner lip
        c = rgb(v, v, v + 6);
      } else {
// The field: glossy bands, lighter towards the top left
        float hx = x - 10.5f, hy = y - 9.5f;
        float t = sqrtf(hx * hx + hy * hy) / 19.0f;
        float f = t < 0.28f ? 1.22f : t < 0.55f ? 1.06f : t < 0.8f ? 0.92f : 0.78f;
        Rgb b = base;
        if (d.pattern == 3 && x > C) b = scale(base, 0.72f);
        c = scale(b, f);
        if (d.pattern == 1 && r > 10.6f && r <= 11.6f) c = scale(ink, 0.85f);
        if (d.pattern == 4 && r > 10.4f) c = scale(base, 0.6f);
        if (d.pattern == 2 && r > 10.2f && r <= 12.0f) {
          float a = atan2f(dy, dx);
          float step = 3.14159265f / 6;              // twelve studs
          float near_a = floorf(a / step + 0.5f) * step;
          float sx = C + 11.1f * cosf(near_a), sy = C + 11.1f * sinf(near_a);
          if ((x - sx) * (x - sx) + (y - sy) * (y - sy) <= 0.8f) c = scale(ink, 0.9f);
        }
      }
      px_out[y][x] = pack(c);
    }
  }
// The motif and its shadow, down and to the right
  for (int y = 0; y < 15; y++) {
    for (int x = 0; x < 15; x++) {
      if (!mask[y][x]) continue;
      int sx = MO + x + 1, sy = MO + y + 1;
      bool covered = (x + 1 < 15 && y + 1 < 15 && mask[y + 1][x + 1]);
      if (!covered && sx < G && sy < G && solid[sy][sx]) {
        px_out[sy][sx] = pack(scale(base, d.ink == 3 ? 1.3f : 0.45f));
      }
    }
  }
  for (int y = 0; y < 15; y++) {
    for (int x = 0; x < 15; x++) {
      if (!mask[y][x]) continue;
// A touch of shading on the ink itself: lighter at the top
      px_out[MO + y][MO + x] = pack(scale(ink, y < 5 ? 1.0f : y < 10 ? 0.94f : 0.88f));
    }
  }
  tiles_sync();
  Pix P(px, py, px + G * k, py + G * k);
  for (int y = 0; y < G; y++) {
    for (int x = 0; x < G; x++) {
      if (solid[y][x]) P.rect(px + x * k, py + y * k, k, k, px_out[y][x]);
    }
  }
}
} // namespace

void draw_faction_emblem(History &h, int id, int px, int py, int size)
{
  if (id < 0 || id >= h.factions.size() || !pixel_screen_ok()) return;
  draw_design(design_for(h, id), h.factions[id].color, px, py, std::max(1, size / G));
}

// Test runs only ({emblems:k,copies}): every motif in assorted colours and fields
void draw_emblem_gallery(int px, int py, int k, int copies)
{
  if (!pixel_screen_ok()) return;
  static const nc_color COLS[] = { c_red, c_blue, c_green, c_yellow, c_magenta, c_cyan,
                                   c_ltred, c_ltblue, c_brown, c_ltgreen, c_pink, c_ltcyan,
                                   c_dkgray, c_white, c_ltgray };
  const int NC = sizeof(COLS) / sizeof(COLS[0]);
  int cell = G * k + 3 * k;
  int bw = 0, bh = 0;
  tiles_buffer(bw, bh);
  int cols = std::max(1, (bw - px) / cell);
  for (int i = 0; i < MOTIF_COUNT * std::max(1, copies); i++) {
    Design d;
    d.motif = i % MOTIF_COUNT;
    d.pattern = (i * 3 + i / MOTIF_COUNT) % 5;
    d.mirror = false;
    nc_color c = COLS[(i * 7 + i / MOTIF_COUNT * 4) % NC];
    d.ink = pick_ink(c, (i * 3 + i / MOTIF_COUNT) % 10);
    draw_design(d, c, px + (i % cols) * cell, py + (i / cols) * cell, k);
  }
}

std::string emblem_description(History &h, int id)
{
  if (id < 0 || id >= h.factions.size()) return "";
  Design d = design_for(h, id);
  const char* inks[] = { "white", "cream", "gold", "black" };
  std::string m = MOTIFS[d.motif].name;
  std::string a = (std::string("aeiou").find(m[0]) != std::string::npos) ? "an " : "a ";
  return a + inks[d.ink] + " " + m + " on " + colour_word(h.factions[id].color);
}
