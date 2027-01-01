#include "looks.h"
#include "drawn.h"
#include "catacurse.h"
#include "rng.h"
#include <algorithm>
#include <cstdlib>

/* Snakeskin: how you look - hair, its colour, beard, eyes, skin - picked on the
 * role screen (worldgen_ui.cpp).  The figure is drawn here on the tileset's own
 * 24-pixel grid: the body (after ChestHole's figure), then a beard and hair in
 * four shades of one colour.  What you wear goes between (tiles.cpp).
 *
 * In the grids: O outline, 1-5 skin dark to light, W w whites of the eyes,
 * i iris, b brow, L lips, g shorts; hair D S H L dark to light, t stubble.
 */

namespace {

struct Look_art { const char* name; int top; const char* rows[17]; };
struct Look_ramp { const char* name; unsigned int c[5]; };

static const char* BODY[24] = {
  "........................",
  ".........OOOOO..........",
  ".......OO45554OO........",
  "......O445555544O.......",
  ".....O44555555544O......",
  ".....O44555555544O......",
  ".....O34455555543O......",
  ".....O34455555543O......",
  ".....O3bbb444bbb3O......",
  ".....O3wOO444OOw3O......",
  ".....O3WiO444OiW3O......",
  ".....O3Wii444iiW3O......",
  "......O344555443O.......",
  "....OOO234LLL432OOO.....",
  "..OO112O1111111O211O....",
  "..O332O344333443O233O...",
  "..O2OOO344444443OOO2O...",
  "..O441O234444432O144O...",
  "..O221OO2244422OO122O...",
  "...OOO..O3OgO3O..OOO....",
  ".......O2OgggO2O........",
  ".......O232O232O........",
  ".......O232O232O........",
  ".......O13O.O31O........"
};

static const Look_art HAIR[] = {
  { "shaved", 0, { 0 } },
  { "buzz cut", 1, {
    ".........OOOOO.", ".......OODSSSDOO", "......ODSSSSSSSDO", ".....ODSSSSSSSSSDO", 
    ".....ODSDSDSDSDSDO", ".....OD.........DO", 0 } },
  { "cropped", 1, {
    ".........OOOOO", ".......OOHLLHHOO", "......OSHLLLLHSSO", ".....OSHHLLLHHSSSO", 
    "....OSHSSSHLHSSSHSO", "....OSSD.DSHD.DSDSO", ".....OSD.......DSO", ".....OD.........DO", 0 } },
  { "side parting", 1, {
    "........OOOOOO", "......OOSHHHSOOO", ".....OSHHLLLHHSSO", "....OSHHLLLHHSDSSO", 
    "....OSHLLLHHSD.DSO", "....OSHHHSSD....DO", "....ODSSDD......DO", ".....OD.........DO", 0 } },
  { "receding", 4, {
    ".....OD.........DO", "....OSD.........DSO", "....OSD.........DSO", "....OSS.........SSO", 
    ".....OD.........DO", 0 } },
  { "mohawk", 0, {
    ".........OOOOO", ".........OHLHO", ".........OHLHO", ".........DHLHD", 
    ".........DSLSD", "..........DSD", 0 } },
  { "curls", 0, {
    ".......OOOOOOOOO", ".....OOSHSHHSHSOO", "....OSHSLHSLHSHSSO", "...OSHLSHHLSHLSHSDO", 
    "...OHSHHSLHHSHHSSSO", "..OSHSHSDSHSDSHSHSDO", "..OHSSHD.D.D.DDHSSDO", "..OSHSD.........DHSO", 
    "..ODSHD.........DSDO", "...ODSD.........DDO", "....OO...........OO", 0 } },
  { "bob", 1, {
    ".........OOOOO", ".......OOHLLHHOO", "......OSHLLLLHHSO", ".....OSHHLLHLHHSSO", 
    "....OSHHHSSDSSHHSSO", "....OSHSSD...DSSHSO", "....OSSD.......DSSO", "....OSD.........DSO", 
    "....OSD.........DSO", "....OSD.........DSO", "...OSSD.........DSSO", "...ODSO.........OSDO", 
    "....OO...........OO", 0 } },
  { "long", 1, {
    ".........OOOOO", ".......OOHLLHHOO", "......OSHLLLLHHSO", ".....OSHHLLHLHHSSO", 
    "....OSHHHSSDSSHHSSO", "....OSHSSD...DSSHSO", "....OSSD.......DSSO", "....OSD.........DSO", 
    "....OSD.........DSO", "....OSD.........DSO", "....OHD.........DHO", "...OSHSD.......DSHSO", 
    "...OSHSO.......OSHSO", "...OSSSO.......OSSSO", "...ODSDO.......ODSDO", "....OOO.........OOO", 0 } },
  { "ponytail", 1, {
    ".........OOOOO", ".......OOHLLHHOO", "......OSHLLLHHSSOOO", ".....OSHHLLHHSSSSSHSO", 
    ".....OSSHHHSSSSDSDSHSO", ".....ODSD.....DSDOOSSO", ".....OD.........DOOSSO", ".....OD.........DO.OSSO", 
    "...................OSDO", "...................ODO", "....................O", 0 } },
  { "topknot", 0, {
    ".........OSHSO", "........OOHLSOO", ".......OOSDDDSOO", "......OSHHHHHHSSO", 
    ".....OSHHLLHHSSSSO", ".....OSSHSSSSSSDSO", ".....ODD.......DDO", ".....OD.........DO", 0 } },
  { "braids", 1, {
    ".........OOOOO", ".......OOHLDHHOO", "......OSHLHDHHHSO", ".....OSHLHSDSHHHSO", 
    "....OSHHSSD.DSSHHSO", "....OSHSD.....DSHSO", "....OSD.........DSO", "....OHS.........SHO", 
    "....ODD.........DDO", "....OHS.........SHO", "....ODD.........DDO", "....OHS.........SHO", 
    "....ODD.........DDO", "....OHS.........SHO", ".....OD.........DO", ".....OO.........OO", 0 } },
};

static const Look_art BEARD[] = {
  { "none", 0, { 0 } },
  { "stubble", 11, {
    "......t.........t", ".......ttt...ttt", ".......tt.....tt", 0 } },
  { "moustache", 12, {
    ".........DSSSD", 0 } },
  { "goatee", 12, {
    ".........SSSSS", ".........S...S", ".........SHHHS", "..........DSD", 0 } },
  { "short beard", 10, {
    "......D.........D", "......S.........S", "......SSSDDDDDSSS", ".......SHS...SHS", 
    "........SSSSSSS", 0 } },
  { "full beard", 9, {
    "......D.........D", "......S.........S", "......SS.......SS", "......SHSSDDDSSHS", 
    "......SHSS...SSHS", ".......SHHSSSHHS", "........SHHHHHS", ".........DSHSD", 0 } },
  { "long beard", 9, {
    "......D.........D", "......S.........S", "......SS.......SS", "......SHSSDDDSSHS", 
    "......SHSS...SSHS", ".......SHHSSSHHS", "........SHHHHHS", "........SSHHHSS", 
    ".........SHHHS", ".........DSHSD", "..........SHS", "..........DSD", 0 } },
};

static const Look_ramp SKIN[] = {
  { "pale", { 0xA8604A, 0xD89478, 0xEDB597, 0xF8D0B4, 0xFFE6D2 } },
  { "fair", { 0xB85A24, 0xE08A48, 0xF0B070, 0xFFCE90, 0xFFE2B4 } },
  { "olive", { 0x7A5428, 0xA87C46, 0xC49A60, 0xD8B27A, 0xE8CA98 } },
  { "tan", { 0x8E4A1E, 0xB8743A, 0xD0904E, 0xE0A766, 0xF0C088 } },
  { "brown", { 0x5E2E12, 0x82481F, 0x9C5E2E, 0xB4743E, 0xC88A52 } },
  { "dark", { 0x3E2012, 0x5A341E, 0x704628, 0x865836, 0x9A6A46 } },
};

static const Look_ramp HAIR_COLOR[] = {
  { "black", { 0x16151A, 0x2A2930, 0x44434E, 0x63626E } },
  { "dark brown", { 0x2A1608, 0x4A2A12, 0x68401E, 0x8A5A30 } },
  { "brown", { 0x4A2A10, 0x7A4A20, 0x9C6630, 0xBE8748 } },
  { "auburn", { 0x4E1A0C, 0x842E16, 0xA84424, 0xC8643C } },
  { "ginger", { 0x8A3A08, 0xC85E14, 0xE68230, 0xF8AC5C } },
  { "blond", { 0xB07A14, 0xE0A828, 0xF8CE50, 0xFFEE9A } },
  { "ash blond", { 0x7A6844, 0xB09C6C, 0xCFBE90, 0xE8DCB8 } },
  { "grey", { 0x55555A, 0x85858A, 0xA8A8AC, 0xCACACC } },
  { "white", { 0x9A9A9C, 0xCACACC, 0xE6E6E6, 0xFFFFFF } },
};

static const Look_ramp EYES[] = {
  { "brown", { 0x6E3E14 } },
  { "dark brown", { 0x3A2210 } },
  { "hazel", { 0x8C7A2C } },
  { "green", { 0x2F9A4A } },
  { "blue", { 0x2E78D2 } },
  { "grey", { 0x8494A0 } },
};

const unsigned int LINE = 0x331D0E;

unsigned int blend(unsigned int a, unsigned int b, int pct)     // pct of b
{
  unsigned int out = 0;
  for (int s = 0; s <= 16; s += 8) {
    int x = (a >> s) & 255, y = (b >> s) & 255;
    out |= (unsigned int)((x * (100 - pct) + y * pct) / 100) << s;
  }
  return out;
}

#define COUNT(a) ((int)(sizeof(a) / sizeof(a[0])))
int clampi(int v, int n) { return std::max(0, std::min(n - 1, v)); }

void dot(int px, int py, int tw, int th, int x, int y, unsigned int c)
{
  int x0 = px + x * tw / 24, x1 = px + (x + 1) * tw / 24;
  int y0 = py + y * th / 24, y1 = py + (y + 1) * th / 24;
  if (x1 > x0 && y1 > y0) tiles_fill(x0, y0, x1 - x0, y1 - y0, c);
}

unsigned int hair_shade(const Looks &l, char c)
{
  const unsigned int* r = HAIR_COLOR[clampi(l.hair_color, COUNT(HAIR_COLOR))].c;
  return c == 'O' ? LINE : c == 'D' ? r[0] : c == 'S' ? r[1] : c == 'H' ? r[2] : r[3];
}

const Look_ramp &FAIR = SKIN[1], &BROWN = HAIR_COLOR[2];     // what the hand-drawn ones are drawn in

int light_of(unsigned int c)
{
  return (((c >> 16) & 255) * 30 + ((c >> 8) & 255) * 59 + (c & 255) * 11) / 100;
}

// Where a hand-drawn colour lies between the n shades it's made for, in hundredths of a step; -1: it's
// something else (an outline, a ribbon) and stays as it is
int ramp_place(unsigned int c, const unsigned int* ramp, int n)
{
  int l = light_of(c), k = 0;
  if (l < light_of(ramp[0]) - 10) return -1;
  while (k < n - 2 && l > light_of(ramp[k + 1])) k++;
  int lo = light_of(ramp[k]), hi = light_of(ramp[k + 1]);
  int pct = std::max(0, std::min(100, (l - lo) * 100 / std::max(1, hi - lo)));
  unsigned int near_it = blend(ramp[k], ramp[k + 1], pct);
  for (int s = 0; s <= 16; s += 8) {
    if (abs((int)((c >> s) & 255) - (int)((near_it >> s) & 255)) > 45) return -1;
  }
  return k * 100 + pct;
}

// From the shades it was drawn in to the ones picked
unsigned int dye(unsigned int c, const unsigned int* from, const unsigned int* to, int n)
{
  int at = ramp_place(c, from, n);
  if (at < 0) return c;
  int k = std::min(n - 2, at / 100);
  unsigned int a = blend(from[k], from[k + 1], at - k * 100), b = blend(to[k], to[k + 1], at - k * 100), out = 0;
  for (int s = 0; s <= 16; s += 8) {
    int v = (int)((b >> s) & 255) + (int)((c >> s) & 255) - (int)((a >> s) & 255);
    out |= (unsigned int)std::max(0, std::min(255, v)) << s;
  }
  return out;
}

// Hair or a beard drawn by hand, if there is one
bool draw_own_art(const Looks &l, const std::string &key, int from, int px, int py, int tw, int th)
{
  const Drawn_picture* own = drawn_picture(key);
  if (!own) return false;
  const unsigned int* skin = SKIN[clampi(l.skin, COUNT(SKIN))].c;
  const unsigned int* hair = HAIR_COLOR[clampi(l.hair_color, COUNT(HAIR_COLOR))].c;
  for (int y = from; y < 24; y++) {
    for (int x = 0; x < 24; x++) {
      unsigned int c = own->at(x, y);
      if ((c >> 24) < 128) continue;
      c &= 0xFFFFFF;
      bool stubble = c == blend(FAIR.c[2], BROWN.c[0], 45);
      dot(px, py, tw, th, x, y, stubble ? blend(skin[2], hair[0], 45) : dye(c, BROWN.c, hair, 4));
    }
  }
  return true;
}

void draw_art(const Looks &l, const Look_art &a, int from, int px, int py, int tw, int th)
{
  for (int r = 0; r < 17 && a.rows[r]; r++) {
    int y = a.top + r;
    if (y < from) continue;
    for (int x = 0; a.rows[r][x]; x++) {
      char c = a.rows[r][x];
      if (c == '.') continue;
      if (c == 't') {
        unsigned int s = SKIN[clampi(l.skin, COUNT(SKIN))].c[2];
        dot(px, py, tw, th, x, y, blend(s, hair_shade(l, 'D'), 45));
      } else {
        dot(px, py, tw, th, x, y, hair_shade(l, c));
      }
    }
  }
}

} // namespace

int looks_count(int part)
{
  const int n[LOOK_MAX] = { COUNT(HAIR), COUNT(HAIR_COLOR), COUNT(BEARD), COUNT(EYES), COUNT(SKIN) };
  return (part >= 0 && part < LOOK_MAX) ? n[part] : 0;
}

const char* looks_name(int part, int v)
{
  v = clampi(v, looks_count(part));
  switch (part) {
    case LOOK_HAIR:       return HAIR[v].name;
    case LOOK_HAIR_COLOR: return HAIR_COLOR[v].name;
    case LOOK_BEARD:      return BEARD[v].name;
    case LOOK_EYES:       return EYES[v].name;
    case LOOK_SKIN:       return SKIN[v].name;
  }
  return "";
}

int& Looks::part(int p)
{
  switch (p) {
    case LOOK_HAIR:       return hair;
    case LOOK_HAIR_COLOR: return hair_color;
    case LOOK_BEARD:      return beard;
    case LOOK_EYES:       return eyes;
    default:              return skin;
  }
}

void Looks::randomize(bool male)
{
  set = true;
  for (int p = 0; p < LOOK_MAX; p++) part(p) = rng(0, looks_count(p) - 1);
  if (hair_color >= 7 && !one_in(4)) hair_color = rng(0, 6);   // young, mostly
  if (!male && hair == 4) hair = 8;                            // no receding hairline
  if (one_in(3)) beard = 0;
}

void draw_look_body(const Looks &l, bool male, int px, int py, int tw, int th, bool clothed)
{
  const unsigned int* s = SKIN[clampi(l.skin, COUNT(SKIN))].c;
  unsigned int eye = EYES[clampi(l.eyes, COUNT(EYES))].c[0];
  auto cloth = [](int y, int light) {                        // the start screen's figure: plain working clothes
    return blend(y < 19 ? (y % 2 ? 0x465A40 : 0x5A6E50) : 0x3E4658, 0xFFFFFF, light);
  };
  auto covered = [&](int x, int y) { return clothed && y >= 14 && !(y == 17 && (x < 6 || x > 16)); };
  if (const Drawn_picture* own = drawn_picture(male ? "x_body_m" : "x_body_f")) {
    unsigned int brow = blend(FAIR.c[1], BROWN.c[0], 65);
    for (int y = 0; y < 24; y++) {
      for (int x = 0; x < 24; x++) {
        unsigned int c = own->at(x, y);
        if ((c >> 24) < 128) continue;
        c &= 0xFFFFFF;
        int at = ramp_place(c, FAIR.c, 5);
        if (c == EYES[0].c[0]) c = eye;
        else if (c == brow) c = blend(s[1], hair_shade(l, 'D'), 65);
        else if (covered(x, y) && light_of(c) > 45) c = cloth(y, at < 0 ? 0 : (at + 150) / 100 * 4);
        else c = dye(c, FAIR.c, s, 5);
        dot(px, py, tw, th, x, y, c);
      }
    }
    return;
  }
  for (int y = 0; y < 24; y++) {
    for (int x = 0; x < 24; x++) {
      char c = BODY[y][x];
      if (c == '.') continue;
      unsigned int v = LINE;
      if (c >= '1' && c <= '5') v = s[c - '1'];
      else if (c == 'W') v = 0xE8E8E4;
      else if (c == 'w') v = male ? 0xB8B8B4 : 0x1E1410;       // lashes
      else if (c == 'i') v = eye;
      else if (c == 'b') v = male ? blend(s[1], hair_shade(l, 'D'), 65) : 0x1E1410;
      else if (c == 'L') v = blend(s[2], 0xC8402C, male ? 25 : 80);
      else if (c == 'g') v = 0x4A4A44;
      if (c != 'O' && covered(x, y)) v = cloth(y, c >= '1' && c <= '5' ? (c - '0') * 4 : 0);
      dot(px, py, tw, th, x, y, v);
    }
  }
}

// Under a hat only what hangs below the brim shows
void draw_look_hair(const Looks &l, bool male, int px, int py, int tw, int th, bool hat)
{
  int beard = clampi(l.beard, COUNT(BEARD)), hair = clampi(l.hair, COUNT(HAIR)), from = hat ? 6 : 0;
  if (male && !draw_own_art(l, "x_beard_" + std::to_string(beard), 0, px, py, tw, th)) {
    draw_art(l, BEARD[beard], 0, px, py, tw, th);
  }
  if (!draw_own_art(l, "x_hair_" + std::to_string(hair), from, px, py, tw, th)) {
    draw_art(l, HAIR[hair], from, px, py, tw, th);
  }
}
