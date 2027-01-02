// Snakeskin: the camera.  A photo is a first-person ASCII projection of what
// lies the way you last moved: walls raycast as shaded columns, the ground
// cast from each tile's own symbol, creatures drawn as figures that grow
// more detailed the closer they stand, a sky of characters (sun, moon,
// stars, clouds, distant islands off the world map), the weather falling in
// front of it all, and a flash at night.  Photos are kept on the camera
// (Game::photos, saved as PHOTOS) and looked through from its menu.
#include "game.h"
#include "globals.h"
#include "worldmap.h"
#include "catacurse.h"
#include "window.h"
#include "map.h"
#include "monster.h"
#include "time.h"
#include "emblem.h"
#include <cmath>
#include <sstream>
#include <algorithm>
#include <cstdio>

bool rack_look(int ax, int ay, int az, int &kind, int &pieces, int &cured, bool &rotten);  // curing.cpp
bool trap_terrain(const std::string &ter);   // traps.cpp

extern int TERM_COLS, TERM_ROWS;
std::string save_str(const std::string &s);
std::string load_str(std::istream &in);

int PHOTO_DEBUG_COL = -1;   // {raydbg:col}: log what that column's ray meets
int PHOTO_TINT_ALL = 1;
float PHOTO_AIM_YAW = 0;    // {aim:deg,rows}: scripted photos turned / tilted (rows: + up, - down)
int PHOTO_AIM_PITCH = 0;     // every cell gets a dim backdrop of its own colour ({tintall:0}: sky only)

namespace {

const int PW = PHOTO_W, PH = PHOTO_H;
const float FOV = 0.66f, EYE = 0.85f, WALL = 1.6f;
const float KP = PW * 0.379f;     // rows per world unit at distance 1
const float FLASH_REACH = 4.5f;
const float INF = 1e9f;

// Cell glyphs: printable ASCII as itself, these as drawn patterns
enum { GL_FULL = 1, GL_DARK, GL_MED, GL_LIGHT, GL_UPPER, GL_DOT };

struct Cell {
  unsigned char ch;
  unsigned int fg;
  unsigned int bg;    // background: the sky's tint, or plain dark
  float d;            // distance of what's drawn here (INF: sky)
  float gd;           // distance of a window pane in front of it (INF: none)
  bool part;          // a raindrop or flake was drawn over it
  bool spr;           // a character of a creature's, tree's or boat's art
  unsigned char uch;  // what was there before the particle
  unsigned int ufg;
  bool sky;           // still open sky: the sky layer may draw here
};

const unsigned int BG = 0x0b0b0b;

unsigned int mixc(unsigned int a, unsigned int b, float t)
{
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
  int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
  int r = ar + (int)((br - ar) * t), g = ag + (int)((bg - ag) * t),
      bl = ab + (int)((bb - ab) * t);
  return (r << 16) | (g << 8) | bl;
}

float h01(float a, float b, float c)
{
  double x = sin(a * 12.9898 + b * 78.233 + c * 3.17) * 43758.5453;
  return (float)(x - floor(x));
}

// The same, eased between whole numbers: lumps without corners
float rough(float x, float y, float c)
{
  float x0 = floorf(x), y0 = floorf(y), fx = x - x0, fy = y - y0;
  fx = fx * fx * (3 - 2 * fx);
  fy = fy * fy * (3 - 2 * fy);
  float a = h01(x0, y0, c), b = h01(x0 + 1, y0, c), d = h01(x0, y0 + 1, c), e = h01(x0 + 1, y0 + 1, c);
  return a + (b - a) * fx + (d - a) * fy + (a - b - d + e) * fx * fy;
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

unsigned int nc_rgb(nc_color c)
{
  switch (c) {
    case c_black:   return 0x2C2C2A;
    case c_ltgray:  return 0xB4B2A9;
    case c_red:     return 0xA32D2D;
    case c_green:   return 0x639922;
    case c_blue:    return 0x185FA5;
    case c_cyan:    return 0x1D9E75;
    case c_magenta: return 0x993556;
    case c_brown:   return 0xBA7517;
    case c_dkgray:  return 0x5F5E5A;
    case c_white:   return 0xF1EFE8;
    case c_ltred:   return 0xE24B4A;
    case c_ltgreen: return 0x97C459;
    case c_ltblue:  return 0x378ADD;
    case c_ltcyan:  return 0x5DCAA5;
    case c_pink:    return 0xD4537E;
    case c_yellow:  return 0xEF9F27;
    default:        return 0xB4B2A9;
  }
}

bool has(const std::string &s, const char* w) { return s.find(w) != std::string::npos; }

// ---- How creatures look ----------------------------------------------------
enum { P_BIPED, P_QUAD, P_RABBIT, P_CRAB, P_ORB, P_BOAT, P_GLYPH };
enum { HD_CROP, HD_BRIM, HD_HELMET, HD_BEANIE, HD_MASK, HD_BOB };
enum { CT_NONE, CT_LONG, CT_ROBE, CT_DRESS, CT_VEST, CT_PONCHO };
enum { WP_NONE, WP_LONG, WP_SHORT, WP_BLADE };
enum { M_NONE, M_SKIN, M_HAIR, M_EYE, M_HAT, M_TOP, M_BOT, M_BOOT, M_COAT,
       M_FRINGE, M_GUN, M_BLADE, M_BELT, M_SMOKE, M_THROAT, M_FUR, M_BELLY,
       M_NOSE, M_TAIL, M_SHELL, M_CLAW, M_HERMIT, M_BODY, M_IRIS, M_SPARK };

struct Look {
  int plan;
  float h;              // height, world units (a tile is 1)
  float build;          // width multiplier
  int head, coat, gun;
  bool z, throat, smoke, weed, mangy, hermit, notop;
  unsigned int skin, hair, eye, hat, top, bot, boot, coatc;
  unsigned int fur, belly, shell, claw, body, iris;
  unsigned char glyph;
  unsigned int glyph_rgb;
  Look() : plan(P_GLYPH), h(1), build(1), head(HD_CROP), coat(CT_NONE),
           gun(WP_NONE), z(false), throat(false), smoke(false), weed(false),
           mangy(false), hermit(false), notop(false), skin(0xF0997B),
           hair(0x633806), eye(0x2C2C2A), hat(0x444441), top(0x5F5E5A),
           bot(0x444441), boot(0x2C2C2A), coatc(0x633806), fur(0xBA7517),
           belly(0xFAC775), shell(0xD85A30), claw(0xF0997B), body(0x85B7EB),
           iris(0x185FA5), glyph('?'), glyph_rgb(0xB4B2A9) {}
};

#define PICK(arr, h) (arr[(h) % (sizeof(arr) / sizeof(arr[0]))])
const unsigned int SKINS[] = { 0xF0997B, 0xF5C4B3, 0xBA7517, 0x854F0B, 0xF0997B };
const unsigned int STRAW[] = { 0xFAC775, 0x633806, 0x444441 };
const unsigned int MASKS[] = { 0xE4EEF4, 0x3E6AA6, 0xE4EEF4, 0x3E6AA6 };      // keffiyeh, turban
const unsigned int DUSTERS[] = { 0xE6E2D8, 0xA9702C, 0xC2A070, 0x6E6250, 0x854F0B };
const unsigned int ROBES[] = { 0x444441, 0x2C2C2A, 0x993C1D, 0x3C3489 };
const unsigned int COATS[] = { 0x854F0B, 0x2C2C2A, 0x633806, 0x444441 };
const unsigned int PONCHOS[] = { 0xBA7517, 0x0F6E56, 0xBA7517 };
const unsigned int MILITIA[] = { 0x993C1D, 0x0F6E56, 0x633806, 0x185FA5 };
const unsigned int BOONIES[] = { 0x3B6D11, 0x633806, 0xFAC775 };
const unsigned int DOGS[] = { 0xBA7517, 0x2C2C2A, 0xD3D1C7, 0x633806 };

Look look_for(Game &g, Entity* e)
{
  Look L;
  glyph gl = e->get_glyph();
  L.glyph = (gl.symbol > 32 && gl.symbol < 127) ? (unsigned char)gl.symbol : '?';
  L.glyph_rgb = nc_rgb(gl.fg);
  if (!e->is_monster()) return L;
  Monster* m = static_cast<Monster*>(e);
  std::string n = m->type ? m->type->name : "";
  std::string genus = (m->type && m->type->genus) ? m->type->genus->name : "";
  if (m->type && !m->type->photo.empty()) {       // a mob from the editor: looks like the one it names
    Monster_type* like = MONSTER_TYPES.lookup_name(m->type->photo);
    if (like) {
      n = like->name;
      genus = like->genus ? like->genus->name : "";
    }
  }
  unsigned int h = (unsigned int)(e->uid * 2654435761u);
  int fac = g.faction_of(e);
  int ftype = -1;
  if (fac >= 0 && g.worldmap && fac < g.worldmap->history.factions.size()) {
    ftype = g.worldmap->history.factions[fac].type;
  }
  unsigned int fh = (unsigned int)((fac + 1000) * 40503u);
  const unsigned int tops[] = { 0x1D9E75, 0x993C1D, 0x185FA5, 0xBA7517, 0xD3D1C7,
                                0x5F5E5A, 0x3C3489, 0x0F6E56, 0xD85A30 };
  const unsigned int bots[] = { 0x185FA5, 0x5F5E5A, 0x633806, 0x444441, 0x0C447C };
  const unsigned int hairs[] = { 0x633806, 0x2C2C2A, 0xEF9F27, 0x888780, 0x412402 };
  if (genus == "people" || genus == "bandits") {
    L.plan = P_BIPED;
    L.skin = PICK(SKINS, h >> 7);
    L.hair = PICK(hairs, h >> 9);
    L.boot = (h >> 4) % 2 ? 0x633806 : 0x2C2C2A;
    if (n == "settler") {
      bool male = g.islander_male(e->uid, "settler");
      L.top = PICK(tops, h >> 11);
      L.bot = PICK(bots, h >> 13);
      if (ftype >= 0 && ftype < FACTION_MAX) {       // dressed as the tiles have them
        static const unsigned int T[FACTION_MAX][3] = {
          { 0x993C1D, 0x4E5A66, 0xE0B21C }, { 0x5E6A3A, 0x6E5A3A, 0x3B4A22 },
          { 0x26262A, 0xA9702C, 0x26262A }, { 0x5E7690, 0x2C2C30, 0x9A7A54 },
          { 0xE6E2D8, 0xA9702C, 0xC2A070 }, { 0x2C46A8, 0x6E5638, 0xC2A070 },
          { 0xF1EFE8, 0x5E86A0, 0xF1EFE8 }, { 0x7E6040, 0x94744E, 0x7A2E20 } };
        static const unsigned int B[FACTION_MAX] = { 0x2F4E78, 0x3B4A22, 0x2C2C2A, 0x3A3A3E, 0x6E6250,
                                                     0x5E4426, 0x8A9AA6, 0x4C5058 };
        L.top = T[ftype][(h >> 9) % 3];
        L.bot = B[ftype];
        L.coatc = L.top;
        int part = (h >> 15) % 3;
        if (ftype == FACTION_FAITH || (ftype == FACTION_BANDITS && part < 2)) L.coat = CT_ROBE;
        else if (ftype == FACTION_MEDICS && part < 2) L.coat = CT_LONG;
        else if (ftype == FACTION_NOMADS) L.coat = CT_PONCHO;
        if (!male) { L.head = HD_BOB; L.h = 0.95f; }
        if (ftype == FACTION_BANDITS && part > 0) { L.head = HD_MASK; L.hat = PICK(MASKS, h >> 17); }
        else if (male && part == 0) {
          if (ftype == FACTION_SETTLERS) { L.head = HD_BRIM; L.hat = 0xFAC775; }
          if (ftype == FACTION_TRADERS) { L.head = HD_BRIM; L.hat = 0x2C2C2A; }
          if (ftype == FACTION_MILITARY) { L.head = HD_BEANIE; L.hat = 0x5A3020; }
          if (ftype == FACTION_NOMADS) { L.head = HD_BEANIE; L.hat = 0x8A6A40; }
        }
        if (ftype == FACTION_MACHINISTS && part < 2) { L.head = HD_HELMET; L.hat = 0xF2B80C; }   // hard hats
        return L;
      }
      if (!male) {
        L.head = HD_BOB;
        L.h = 0.95f;
        if ((h >> 3) % 10 < 4) {
          L.coat = CT_DRESS;
          L.coatc = L.top;
          L.bot = L.top;
          L.boot = 0xD3D1C7;
        }
      } else if ((h >> 15) % 3 == 0) {
        L.head = HD_BRIM;
        L.hat = PICK(STRAW, h >> 17);
      }
      return L;
    }
    if (genus == "bandits") {
      L.top = 0x888780;
      L.bot = 0x5F5E5A;
      L.head = HD_MASK;
      L.hat = PICK(MASKS, (fh >> 7) + ((h >> 13) % 3 == 0));
      L.coatc = PICK(DUSTERS, (fh >> 3) + ((h >> 11) % 3 == 0));
      L.top = L.coatc;
      if (n == "bandit rifleman") {
        L.coat = CT_VEST;
        L.gun = WP_LONG;
      } else {
        L.coat = CT_LONG;
        L.gun = WP_BLADE;
      }
      return L;
    }
// Guards: dressed by what kind of faction they serve
    L.gun = WP_LONG;
    switch (ftype) {
      case FACTION_MILITARY:
        L.top = 0x3B6D11; L.bot = 0x27500A; L.head = HD_HELMET; L.hat = 0x27500A; break;
      case FACTION_FAITH:
        L.top = 0x2C2C2A; L.bot = 0x2C2C2A; L.coat = CT_ROBE;
        L.coatc = PICK(ROBES, fh >> 3);
        break;
      case FACTION_MEDICS:
        L.top = 0x85B7EB; L.bot = 0x888780; L.coat = CT_LONG; L.coatc = 0xF1EFE8;
        L.gun = WP_SHORT; break;
      case FACTION_TRADERS:
        L.top = 0xF1EFE8; L.bot = 0x5F5E5A; L.coat = CT_LONG;
        L.coatc = PICK(COATS, fh >> 3);
        L.head = HD_BRIM; L.hat = 0x444441; L.gun = WP_SHORT; break;
      case FACTION_NOMADS:
        L.top = 0xBA7517; L.bot = 0x5F5E5A; L.coat = CT_PONCHO;
        L.coatc = PICK(PONCHOS, fh >> 3);
        L.head = HD_BEANIE; L.hat = 0xA32D2D; break;
      case FACTION_MACHINISTS:
        L.top = 0x7E6040; L.bot = 0x4C5058; L.head = HD_HELMET; L.hat = 0xF2B80C; break;
      default:
        L.top = PICK(MILITIA, fh >> 3);
        L.bot = 0x185FA5; L.head = HD_BRIM;
        L.hat = PICK(BOONIES, fh >> 7);
        break;
    }
    if (n == "veteran guard") {
      L.coat = CT_VEST; L.coatc = 0x444441; L.head = HD_HELMET; L.hat = 0x27500A;
      L.gun = WP_LONG;
    }
    return L;
  }
  if (genus == "zombies" || n == "drowned") {
    L.plan = P_BIPED;
    L.z = true;
    L.skin = has(n, "horde") ? 0x7F9A65 : 0x9DB07A;
    L.top = PICK(tops, h >> 11);
    L.top = mixc(L.top, 0x444441, 0.5f);
    L.bot = 0x444441;
    L.hair = 0x2C2C2A;
    L.eye = 0xF1EFE8;
    if (has(n, "brute")) { L.h = 1.25f; L.build = 1.5f; L.notop = true; L.bot = 0x633806; }
    else if (has(n, "runner") || has(n, "fast")) { L.build = 0.82f; L.h = 0.97f; }
    else if (has(n, "spitter")) { L.skin = 0xC8B85A; L.throat = true; }
    else if (has(n, "smoke")) { L.skin = 0x5F5E5A; L.top = 0x2C2C2A; L.smoke = true; }
    else if (n == "drowned") { L.skin = 0x5DCAA5; L.top = 0x085041; L.bot = 0x04342C; L.weed = true; }
    return L;
  }
  if (has(n, "dog") || n == "wolf") {
    L.plan = P_QUAD;
    if (n == "wolf") { L.h = 0.72f; L.fur = 0x888780; L.belly = 0xD3D1C7; L.eye = 0xFAC775; }
    else if (has(n, "demented")) { L.h = 0.55f; L.fur = 0x993C1D; L.belly = 0xA32D2D; L.eye = 0xE24B4A; L.mangy = true; }
    else { L.h = 0.55f; L.fur = PICK(DOGS, h >> 5); L.belly = 0xFAC775;
           L.eye = L.fur == 0x2C2C2A || L.fur == 0x633806 ? 0xFAC775 : 0x2C2C2A; }
    return L;
  }
  if (has(n, "rabbit")) {
    L.plan = P_RABBIT;
    bool red = has(n, "red");
    L.h = red ? 0.45f : 0.38f;
    L.fur = red ? 0xE24B4A : 0xB4B2A9;
    L.eye = red ? 0xFAC775 : 0x2C2C2A;
    return L;
  }
  if (has(n, "crab")) {
    L.plan = P_CRAB;
    if (has(n, "gargantuan")) { L.h = 1.3f; L.shell = 0x993C1D; L.claw = 0xD85A30; }
    else if (has(n, "hermit")) { L.h = 0.5f; L.hermit = true; }
    else L.h = 0.55f;
    return L;
  }
  if (n == "blinker") {
    L.plan = P_ORB;
    L.h = 0.8f;
    return L;
  }
  if (genus == "the sea") {
    L.plan = P_BOAT;
    L.h = 1.0f;
    return L;
  }
  return L;
}

// ---- Shapes (u across, v down, both in units of the creature's height) ----
bool seg(float x, float y, float x1, float y1, float x2, float y2, float t)
{
  float dx = x2 - x1, dy = y2 - y1, l = dx * dx + dy * dy;
  float k = clampf(((x - x1) * dx + (y - y1) * dy) / l, 0, 1);
  float ex = x - (x1 + k * dx), ey = y - (y1 + k * dy);
  return ex * ex + ey * ey < t * t;
}
bool el(float u, float v, float cx, float cy, float rx, float ry)
{
  float a = (u - cx) / rx, b = (v - cy) / ry;
  return a * a + b * b < 1;
}

int biped(float u, float v, const Look &c, float rv)
{
  u /= c.build;
  float au = fabs(u), hy = c.z ? 0.11f : 0.09f;
  if (c.gun == WP_LONG && seg(u, v, -0.17f, 0.58f, 0.2f, 0.24f, 0.022f)) return M_GUN;
  if (c.gun == WP_SHORT && seg(u, v, 0.17f, 0.47f, 0.21f, 0.37f, 0.03f)) return M_GUN;
  if (c.gun == WP_BLADE && seg(u, v, 0.175f, 0.5f, 0.19f, 0.82f, 0.016f)) return M_BLADE;
  if (c.smoke && v < hy + 0.02f && el(u, v, 0, hy - 0.08f, 0.2f, 0.1f) && rv < 0.3f) return M_SMOKE;
  if (c.head == HD_BRIM) {
    if (v >= hy - 0.075f && v < hy - 0.05f && au < 0.14f) return M_HAT;
    if (v >= hy - 0.14f && v < hy - 0.075f && au < 0.07f) return M_HAT;
  }
  if (c.head == HD_HELMET && el(u, v, 0, hy - 0.01f, 0.098f, 0.095f) && v < hy - 0.01f) return M_HAT;
  if (c.head == HD_BEANIE && el(u, v, 0, hy, 0.082f, 0.1f) && v < hy - 0.025f) return M_HAT;
  if (el(u, v, 0, hy, 0.075f, 0.085f)) {
    if (fabs(v - hy + 0.003f) < 0.017f && au > 0.014f && au < 0.046f) return M_EYE;
    if (c.head == HD_MASK) return M_HAT;
    if (c.head == HD_BOB && (v < hy - 0.04f || au > 0.052f)) return M_HAIR;
    if (v < hy - 0.045f && (c.head == HD_CROP || c.head == HD_BOB)) return M_HAIR;
    return M_SKIN;
  }
  if (c.head == HD_BOB && au < 0.092f && v > hy - 0.05f && v < hy + 0.075f) return M_HAIR;
  if (c.head == HD_MASK && au < 0.06f && v >= hy + 0.07f && v < hy + 0.13f) return M_HAT;
  if (au < (c.throat ? 0.055f : 0.03f) && v >= hy + 0.07f && v < 0.2f) return c.throat ? M_THROAT : M_SKIN;
  if (c.coat == CT_PONCHO && v >= 0.19f && v < 0.54f && au < 0.08f + (v - 0.19f) * 0.55f)
    return (v > 0.51f && rv < 0.5f) ? M_FRINGE : M_COAT;
  int sleeve = (c.coat == CT_LONG || c.coat == CT_ROBE) ? M_COAT : M_TOP;
  if (c.z) {
    if (u < 0 && seg(u, v, -0.12f, 0.22f, -0.27f, 0.27f, 0.036f)) return u < -0.23f ? M_SKIN : sleeve;
    if (u > 0 && seg(u, v, 0.12f, 0.22f, 0.155f, 0.52f, 0.034f)) return v > 0.47f ? M_SKIN : sleeve;
  } else if (seg(au, v, 0.12f, 0.22f, 0.165f, 0.5f, 0.034f)) {
    return v > 0.46f ? M_SKIN : sleeve;
  }
  float tw = 0.115f - (v - 0.19f) * 0.08f;
  if (c.coat == CT_LONG || c.coat == CT_ROBE) {
    float end = c.coat == CT_ROBE ? 0.97f : 0.8f;
    if (v >= 0.19f && v < end) {
      float cw = v < 0.53f ? tw + 0.012f : 0.105f + (v - 0.53f) * (c.coat == CT_ROBE ? 0.25f : 0.12f);
      if (au < cw) return (c.coat == CT_LONG && au < 0.02f && v < 0.5f) ? M_TOP : M_COAT;
    }
  }
  if (c.coat == CT_DRESS && v >= 0.5f && v < 0.8f && au < 0.1f + (v - 0.5f) * 0.35f) return M_COAT;
  if (v >= 0.19f && v < 0.535f && au < tw) {
    if (c.coat == CT_VEST && v > 0.21f && v < 0.5f && au < tw - 0.012f) return M_COAT;
    return M_TOP;
  }
  if (v >= 0.535f && v < 0.565f && au < 0.09f) return M_BELT;
  if (seg(au, v, 0.05f, 0.56f, 0.075f, 0.97f, 0.042f)) {
    if (v > 0.93f) return M_BOOT;
    if (c.coat == CT_DRESS) return v < 0.8f ? M_COAT : M_SKIN;
    return M_BOT;
  }
  return M_NONE;
}

int quad(float u, float v, const Look &c, float rv)
{
  if (seg(u, v, -0.52f, 0.45f, -0.74f, 0.27f, 0.035f)) return M_FUR;
  if (el(u, v, -0.05f, 0.5f, 0.5f, 0.2f)) return v > 0.56f ? M_BELLY : M_FUR;
  if (el(u, v, 0.55f, 0.29f, 0.03f, 0.035f)) return M_EYE;
  if (el(u, v, 0.5f, 0.32f, 0.16f, 0.15f)) return M_FUR;
  if (u > 0.55f && u < 0.74f && v > 0.33f && v < 0.43f) return (u > 0.69f && v < 0.38f) ? M_NOSE : M_FUR;
  if (seg(u, v, 0.45f, 0.2f, 0.42f, 0.05f, 0.04f)) return M_FUR;
  const float lx[4] = { -0.42f, -0.3f, 0.24f, 0.36f };
  for (int i = 0; i < 4; i++) {
    if (fabs(u - lx[i]) < 0.045f && v > 0.6f && v < 0.99f) return v > 0.94f ? M_NOSE : M_FUR;
  }
  return M_NONE;
}

int rabbit(float u, float v, const Look &c, float rv)
{
  if (el(u, v, 0.33f, 0.47f, 0.03f, 0.035f)) return M_EYE;
  if (el(u, v, 0.3f, 0.5f, 0.17f, 0.16f)) return M_FUR;
  if (seg(u, v, 0.27f, 0.38f, 0.19f, 0.02f, 0.045f) || seg(u, v, 0.34f, 0.38f, 0.4f, 0.03f, 0.045f)) return M_FUR;
  if (el(u, v, -0.44f, 0.62f, 0.09f, 0.09f)) return M_TAIL;
  if (el(u, v, -0.05f, 0.68f, 0.4f, 0.28f)) return M_FUR;
  if (fabs(u - 0.22f) < 0.05f && v > 0.82f && v < 1) return M_FUR;
  return M_NONE;
}

int crab(float u, float v, const Look &c, float rv)
{
  float au = fabs(u);
  if (el(au, v, 0.12f, 0.27f, 0.05f, 0.055f)) return M_EYE;
  if (au > 0.1f && au < 0.14f && v > 0.3f && v < 0.48f) return M_SHELL;
  if (el(au, v, 0.76f, 0.27f, 0.14f, 0.13f) && !(au > 0.7f && au < 0.82f && v < 0.25f)) return M_CLAW;
  if (seg(au, v, 0.48f, 0.58f, 0.72f, 0.38f, 0.06f)) return M_SHELL;
  if (c.hermit && el(u, v, 0, 0.36f, 0.45f, 0.34f) && v < 0.6f) return M_HERMIT;
  if (el(u, v, 0, 0.62f, 0.55f, 0.22f)) return M_SHELL;
  for (int i = 0; i < 3; i++) {
    if (seg(au, v, 0.38f + i * 0.06f, 0.7f, 0.62f + i * 0.12f, 0.98f, 0.03f)) return M_SHELL;
  }
  return M_NONE;
}

int orb(float u, float v, const Look &c, float rv)
{
  if (el(u, v, 0, 0.36f, 0.07f, 0.07f)) return M_EYE;
  if (el(u, v, 0, 0.36f, 0.16f, 0.16f)) return M_IRIS;
  if (el(u, v, 0, 0.36f, 0.3f, 0.3f)) return M_BODY;
  if (el(u, v, 0, 0.36f, 0.45f, 0.45f) && rv < 0.12f) return M_SPARK;
  return M_NONE;
}

float half_width(const Look &L)
{
  switch (L.plan) {
    case P_BIPED:  return 0.32f * L.build;
    case P_QUAD:   return 0.85f;
    case P_RABBIT: return 0.6f;
    case P_CRAB:   return 1.0f;
    case P_ORB:    return 0.45f;
  }
  return 0.5f;
}

unsigned int mat_rgb(const Look &L, int m)
{
  switch (m) {
    case M_SKIN: return L.skin;      case M_HAIR: return L.hair;
    case M_EYE: return L.eye;        case M_HAT: return L.hat;
    case M_TOP: return L.notop ? L.skin : L.top;
    case M_BOT: return L.bot;        case M_BOOT: return L.boot;
    case M_COAT: case M_FRINGE: return L.coatc;
    case M_GUN: return 0x444441;     case M_BLADE: return 0xD3D1C7;
    case M_BELT: return 0x633806;    case M_SMOKE: return 0x888780;
    case M_THROAT: return 0xC0DD97;  case M_FUR: return L.fur;
    case M_BELLY: return L.belly;    case M_NOSE: return 0x2C2C2A;
    case M_TAIL: return 0xF1EFE8;    case M_SHELL: return L.shell;
    case M_CLAW: return L.claw;      case M_HERMIT: return 0xD3D1C7;
    case M_BODY: return L.body;      case M_IRIS: return L.iris;
    case M_SPARK: return 0xB5D4F4;
  }
  return 0xB4B2A9;
}

std::string flip_art(const std::string &s)
{
  std::string r(s.rbegin(), s.rend());
  for (int i = 0; i < r.size(); i++) {
    switch (r[i]) {
      case '<': r[i] = '>'; break;  case '>': r[i] = '<'; break;
      case '(': r[i] = ')'; break;  case ')': r[i] = '('; break;
      case '/': r[i] = '\\'; break; case '\\': r[i] = '/'; break;
    }
  }
  return r;
}

// Middle-distance figures: rows of art, each with a material for its colour
struct Art_row { std::string s; int m; };

std::vector<Art_row> mid_art(const Look &c, bool small)
{
  std::vector<Art_row> a;
  if (c.plan == P_BIPED) {
    Art_row hat = { "   ", M_HAT };
    if (c.head == HD_BRIM) hat.s = "_n_";
    else if (c.head == HD_HELMET || c.head == HD_BEANIE) hat.s = " n ";
    else if (c.head == HD_BOB) { hat.s = "(~)"; hat.m = M_HAIR; }
    Art_row head = { " o ", c.head == HD_MASK ? M_HAT : M_SKIN };
    Art_row torso = { c.z ? "=#-" : (c.coat == CT_PONCHO ? "/V\\" : "/#\\"),
                      c.coat == CT_PONCHO ? M_COAT : M_TOP };
    bool longc = c.coat == CT_LONG || c.coat == CT_ROBE || c.coat == CT_DRESS;
    bool skirt = c.coat == CT_ROBE || c.coat == CT_DRESS;
    Art_row hip = { longc ? "|#|" : " # ", longc ? M_COAT : M_BOT };
    Art_row legs = { skirt ? "/_\\" : "/ \\", skirt ? M_COAT : M_BOT };
    if (!small) a.push_back(hat);
    a.push_back(head);
    a.push_back(torso);
    if (!small) a.push_back(hip);
    a.push_back(legs);
    return a;
  }
  if (c.plan == P_QUAD) {
    Art_row r1 = { "~(___)o>", M_FUR }, r2 = { "  /\\ /\\ ", M_FUR };
    a.push_back(r1); a.push_back(r2);
  } else if (c.plan == P_RABBIT) {
    Art_row r1 = { "(\\(\\", M_FUR }, r2 = { "(..)", M_FUR };
    a.push_back(r1); a.push_back(r2);
  } else if (c.plan == P_CRAB) {
    Art_row r0 = { " (@) ", M_HERMIT }, r1 = { "\\(oo)/", M_SHELL }, r2 = { "/\\  /\\", M_SHELL };
    if (c.hermit) a.push_back(r0);
    a.push_back(r1); a.push_back(r2);
  } else {
    Art_row r1 = { "(o)", M_BODY };
    a.push_back(r1);
  }
  return a;
}

const char* TREE_ART[4][8] = {
  { " * ", NULL },
  { " ** ", "****", " || ", NULL },
  { "  .**.  ", " ****** ", "********", " ****** ", "   ||   ", NULL },
  { "   .**.   ", "  ******  ", " ******** ", "**********", " ******** ",
    "  ******  ", "    ||    ", "    ||    " }
};
const int TREE_ROWS[4] = { 1, 3, 5, 8 };
const char* BOAT_ART[4][6] = {
  { "\\_/", NULL },
  { " o  ", "\\_|_/", NULL },
  { "  .o   ", "   |   ", "\\__|__/", " \\___/ " },
  { "   . o.    ", "     o     ", "    _||_   ", "____||_____", "\\  [ ]    /", " \\_______/ " }
};
const int BOAT_ROWS[4] = { 1, 2, 4, 6 };

struct Sprite {
  float x, y;           // world (tile units, tile middle at +0.5)
  int kind;             // 0 creature, 1 tree, 2 fire
  Look look;
  int tree;             // 0 tree, 1 small tree, 2 dead tree, 3 cactus
  unsigned int leaf;    // a tree's leaves, a prop's colour
  int id;
  int prop;             // kind 3: which prop
  std::string pname;    // and what it's called
};

// What a tile is to the camera
enum { T_FLOOR, T_WALL, T_FENCE, T_GLASS, T_BUSH, T_TREE, T_PROP };

struct Tile_look {
  int kind;
  float h;              // slab height, world units
  bool stops;           // the ray goes no further
  unsigned int rgb;
  unsigned char ch;     // floor character
  int water;            // 0 no, 1 shallow, 2 deep
  bool indoors;
  int tree;
  int tex;              // 0 plain, 1 boards, 2 stone, 3 brick/blocks, 4 furniture, 5 shelves,
                        // 6 earth/rock, 10 a door, 11 upright pointed logs
  int prop;             // T_PROP: which (props below)
  unsigned int prop_rgb;
  bool tprop;           // the terrain is the prop (the ground under it is borrowed)
  std::string pname;
  int fence;            // T_FENCE: 0 posts and rails, 1 picket, 2 churchyard, 3 chain-link,
                        // 4 iron bars, 5 railing
  bool frame_only;      // T_GLASS: an empty frame (open door, broken window)
  bool broken;          // tex 10: a smashed door
};
// ---- Props: things that stand on a tile without filling it ------------------
// Snakeskin (2026-12-19): banners, headstones, furniture, pumps... drawn as shapes
// standing on their tile's middle, the way creatures are, instead of a slab the
// size of the tile (or nothing at all, for furniture you can walk over)
enum { PR_NONE = -1, PR_BANNER, PR_STANDARD, PR_PENNANT, PR_GREATFLAG, PR_HEADSTONE,
       PR_FRESHGRAVE, PR_STUMP, PR_BOULDER, PR_STALAGMITE, PR_TIMBER, PR_CHAIR, PR_PCHAIR,
       PR_STOOL, PR_TABLE, PR_DESK, PR_BILLIARD, PR_WORKBENCH, PR_BENCH, PR_SOFA, PR_BED,
       PR_SAFE, PR_TOILET, PR_SINK, PR_GASPUMP, PR_AIRPUMP, PR_ANVIL, PR_FORGE, PR_FIREPLACE,
       PR_WOODSTOVE, PR_STOVE, PR_FRIDGE, PR_DISPFRIDGE, PR_DUMPSTER, PR_SNACK, PR_TICKET,
       PR_MALLMAP, PR_PROJECTOR, PR_FOUNTAIN, PR_MACHINE, PR_DRESSER, PR_CANNON, PR_SCULPTURE,
       PR_SKELETON, PR_TRASH, PR_LOG, PR_TENT, PR_BOTTLE, PR_RAFT, PR_JOBBOARD, PR_FIREPIT,
       PR_RUBBLE, PR_MOUND, PR_COLUMN, PR_LADDERUP, PR_LADDERDN, PR_DECKGUN, PR_STAIRSUP, PR_COUNTER,
       PR_CRATE, PR_CROP, PR_BARREL, PR_RACK, PR_TRAP, PR_LAMP, PR_OILLAMP };

struct Prop_name { const char* n; int id; };
const Prop_name PROP_NAMES[] = {
  { "faction banner", PR_BANNER }, { "faction standard", PR_STANDARD },
  { "lamp post", PR_LAMP }, { "oil lamp", PR_OILLAMP }, { "faction pennant", PR_PENNANT }, { "great flag", PR_GREATFLAG }, { "grave", PR_HEADSTONE },
  { "fresh grave", PR_FRESHGRAVE }, { "stump", PR_STUMP }, { "boulder", PR_BOULDER },
  { "stalagmite", PR_STALAGMITE }, { "timber prop", PR_TIMBER }, { "wood chair", PR_CHAIR },
  { "plastic chair", PR_PCHAIR }, { "stool", PR_STOOL }, { "table", PR_TABLE },
  { "affixed table", PR_TABLE }, { "desk", PR_DESK }, { "billiard table", PR_BILLIARD },
  { "workbench", PR_WORKBENCH }, { "bench", PR_BENCH }, { "affixed bench", PR_BENCH },
  { "sofa", PR_SOFA }, { "bed", PR_BED }, { "safe", PR_SAFE }, { "open safe", PR_SAFE },
  { "toilet", PR_TOILET }, { "sink", PR_SINK }, { "gas pump", PR_GASPUMP },
  { "air pump", PR_AIRPUMP }, { "anvil", PR_ANVIL }, { "stone anvil", PR_ANVIL },
  { "forge", PR_FORGE }, { "fireplace", PR_FIREPLACE }, { "wood stove", PR_WOODSTOVE },
  { "stove", PR_STOVE }, { "fridge", PR_FRIDGE }, { "display fridge", PR_DISPFRIDGE },
  { "broken display fridge", PR_DISPFRIDGE }, { "dumpster", PR_DUMPSTER },
  { "snack machine", PR_SNACK }, { "broken snack machine", PR_SNACK },
  { "ticket dispenser", PR_TICKET }, { "mall map", PR_MALLMAP }, { "projector", PR_PROJECTOR },
  { "fountain", PR_FOUNTAIN }, { "machinery", PR_MACHINE }, { "dresser", PR_DRESSER },
  { "medieval cannon", PR_CANNON }, { "antique sculpture", PR_SCULPTURE },
  { "fake beast skeleton", PR_SKELETON }, { "trash can", PR_TRASH }, { "large log", PR_LOG },
  { "pup tent", PR_TENT }, { "message bottle", PR_BOTTLE }, { "castaway raft", PR_RAFT },
  { "job board", PR_JOBBOARD }, { "fire pit", PR_FIREPIT }, { "rubble", PR_RUBBLE },
  { "dirt mound", PR_MOUND }, { "column", PR_COLUMN }, { "wood column", PR_COLUMN },
  { "wood ladder up", PR_LADDERUP }, { "metal ladder up", PR_LADDERUP },
  { "wood ladder down", PR_LADDERDN }, { "metal ladder down", PR_LADDERDN },
  { "stairs up", PR_STAIRSUP }, { "spiral staircase up", PR_STAIRSUP },
  { "dug steps up", PR_STAIRSUP }, { "escalator up", PR_STAIRSUP },
  { "rocky slope up", PR_STAIRSUP }, { "counter", PR_COUNTER }, { "conveyor belt", PR_COUNTER },
  { "crate", PR_CRATE }, { "tall crate", PR_CRATE }, { "open crate", PR_CRATE },
  { "open tall crate", PR_CRATE }, { "floating crate", PR_CRATE },
  { "rain barrel", PR_BARREL },     // crops are found by classify ("crop k s")
};

int prop_id(const std::string &n)
{
  for (int i = 0; i < (int)(sizeof(PROP_NAMES) / sizeof(PROP_NAMES[0])); i++) {
    if (n == PROP_NAMES[i].n) return PROP_NAMES[i].id;
  }
  return PR_NONE;
}

// Half its width and its height, world units (a tile is 1 across, a wall 1.6 high)
void prop_box(int id, const std::string &n, float &hw, float &h)
{
  hw = 0.5f; h = 1.0f;
  switch (id) {
    case PR_BANNER: case PR_STANDARD: hw = 0.35f; h = 2.0f; break;
    case PR_PENNANT:    hw = 0.5f;  h = 1.8f;  break;
    case PR_LAMP:       hw = 0.25f; h = 2.0f;  break;
    case PR_OILLAMP:    hw = 0.2f;  h = 0.6f;  break;
    case PR_GREATFLAG:  hw = 1.35f; h = 2.7f; break;
    case PR_HEADSTONE:  hw = 0.25f; h = 0.6f;  break;
    case PR_FRESHGRAVE: hw = 0.45f; h = 0.75f; break;
    case PR_STUMP:      hw = 0.3f;  h = 0.3f;  break;
    case PR_BOULDER:    hw = 0.48f; h = 0.6f;  break;
    case PR_STALAGMITE: hw = 0.3f;  h = 1.15f; break;
    case PR_TIMBER:     h = WALL; break;
    case PR_CHAIR: case PR_PCHAIR: hw = 0.25f; h = 0.95f; break;
    case PR_STOOL:      hw = 0.2f;  h = 0.65f; break;
    case PR_TABLE: case PR_DESK: case PR_BILLIARD: h = 0.8f; break;
    case PR_WORKBENCH:  h = 0.9f; break;
    case PR_BENCH:      h = 0.5f; break;
    case PR_SOFA:       h = 0.85f; break;
    case PR_BED:        h = 0.55f; break;
    case PR_SAFE:       hw = 0.32f; h = 0.65f; break;
    case PR_TOILET:     hw = 0.22f; h = 0.8f;  break;
    case PR_SINK:       hw = 0.32f; h = 1.0f;  break;
    case PR_GASPUMP:    hw = 0.32f; h = 1.55f; break;
    case PR_AIRPUMP:    hw = 0.25f; h = 1.15f; break;
    case PR_ANVIL:      hw = 0.4f;  h = 0.5f;  break;
    case PR_FORGE:      h = 1.6f; break;
    case PR_FIREPLACE:  h = 1.6f; break;
    case PR_WOODSTOVE:  hw = 0.3f;  h = 1.6f;  break;
    case PR_STOVE:      hw = 0.42f; h = 0.95f; break;
    case PR_FRIDGE:     hw = 0.38f; h = 1.4f;  break;
    case PR_DISPFRIDGE: hw = 0.45f; h = 1.5f;  break;
    case PR_DUMPSTER:   h = 0.95f; break;
    case PR_SNACK:      hw = 0.42f; h = 1.45f; break;
    case PR_TICKET:     hw = 0.25f; h = 1.25f; break;
    case PR_MALLMAP:    hw = 0.45f; h = 1.4f;  break;
    case PR_PROJECTOR:  hw = 0.25f; h = 1.1f;  break;
    case PR_FOUNTAIN:   h = 1.0f; break;
    case PR_MACHINE:    h = 1.3f; break;
    case PR_DRESSER:    hw = 0.45f; h = 1.0f;  break;
    case PR_CANNON:     h = 0.7f; break;
    case PR_SCULPTURE:  hw = 0.3f;  h = 1.45f; break;
    case PR_SKELETON:   h = 1.0f; break;
    case PR_TRASH:      hw = 0.22f; h = 0.8f;  break;
    case PR_LOG:        h = 0.4f; break;
    case PR_TENT:       h = 0.95f; break;
    case PR_BOTTLE:     hw = 0.12f; h = 0.12f; break;
    case PR_RAFT:       h = 0.3f; break;
    case PR_JOBBOARD:   h = 1.6f; break;
    case PR_FIREPIT:    hw = 0.45f; h = 0.3f;  break;
    case PR_RUBBLE:     h = 0.35f; break;
    case PR_MOUND:      hw = 0.48f; h = 0.25f; break;
    case PR_COLUMN:     hw = 0.35f; h = WALL; break;
    case PR_DECKGUN:    hw = 0.6f;  h = 1.3f; break;
    case PR_LADDERUP:   hw = 0.3f;  h = WALL; break;
    case PR_LADDERDN:   hw = 0.3f;  h = 0.5f; break;
    case PR_STAIRSUP:   h = WALL; break;
    case PR_COUNTER:    h = 0.95f; break;
    case PR_CRATE:      hw = 0.42f; h = has(n, "tall") ? 1.3f : n == "floating crate" ? 0.5f : 0.8f; break;
    case PR_BARREL:     hw = 0.3f;  h = 0.95f; break;
    case PR_RACK:       hw = 0.45f; h = 1.3f;  break;
    case PR_TRAP:                   // your traps (traps.cpp), by terrain name
      if (n == "snare")                    { hw = 0.2f;  h = 0.35f; }
      else if (n == "sprung snare")        { hw = 0.22f; h = 0.3f; }
      else if (has(n, "tripwire"))         { hw = 0.5f;  h = 0.3f; }
      else if (n == "nail board")          { hw = 0.38f; h = 0.12f; }
      else if (n == "broken glass")        { hw = 0.42f; h = 0.05f; }
      else if (n == "deadfall")            { hw = 0.47f; h = 0.62f; }
      else if (n == "sprung deadfall")     { hw = 0.47f; h = 0.28f; }
      else if (n == "net trap")            { hw = 0.45f; h = 2.3f; }
      else if (n == "sprung net trap")     { hw = 0.42f; h = 0.45f; }
      else if (n == "spring spear")        { hw = 0.5f;  h = 1.25f; }
      else if (n == "sprung spring spear") { hw = 0.5f;  h = 1.5f; }
      else if (n == "swinging log")        { hw = 0.5f;  h = 2.4f; }
      else if (n == "swung log")           { hw = 0.5f;  h = 2.4f; }
      else if (n == "leg-hold trap")       { hw = 0.24f; h = 0.1f; }
      else if (n == "sprung leg-hold trap") { hw = 0.2f; h = 0.13f; }
      else if (has(n, "trench"))           { hw = 0.45f; h = 0.22f; }
      else                                 { hw = 0.4f;  h = 0.26f; }    // stakes, spikes in a pit
      break;
    case PR_CROP: {                 // "crop k s": kind (farming.cpp CROPS), stage 1-3
      static const float H[4][4] = { { 0, 0.15f, 0.4f, 0.32f }, { 0, 0.12f, 0.38f, 0.38f },
                                     { 0, 0.1f, 0.28f, 0.34f }, { 0, 0.2f, 0.75f, 0.9f } };
      int k = n.size() > 7 ? n[5] - '0' : 0, s = n.size() > 7 ? n[7] - '0' : 1;
      k = std::max(0, std::min(3, k)); s = std::max(1, std::min(3, s));
      hw = 0.5f; h = H[k][s];
      break;
    }
  }
}

// A faction's colours, for the cloth of its banners
struct Cloth {
  bool have;
  unsigned int field, motif[17][17];
};

// What one cell of a prop shows: x across from its middle, y up from the ground,
// both world units; pw / ph = how much of the world one cell covers, so poles and
// rails stay a cell thick however far off they stand.  False: nothing (see past it)
bool prop_cell(int id, const std::string &n, unsigned int base, float x, float y, float pw,
               float ph, float rv, int seed, const Cloth &cl, unsigned char &ch, unsigned int &rgb)
{
  const unsigned int WOOD = 0x854F0B, WOODL = 0xBA7517, WOODD = 0x633806, STONE = 0xB4B2A9,
      STONED = 0x888780, STEEL = 0x969CA4, STEELD = 0x5F5E5A, WHITE = 0xD3D1C7, DARK = 0x2C2C2A,
      GOLD = 0xE8C050, FIRE = 0xEF9F27, EMBER = 0xD85A30, GLASSC = 0x85B7EB;
  float ax = fabs(x);
  auto box = [&](float x0, float x1, float y0, float y1) { return x >= x0 && x < x1 && y >= y0 && y < y1; };
  auto vl = [&](float cx, float w, float y0, float y1) {      // a post, at least a cell wide
    return fabs(x - cx) < std::max(w, pw * 0.5f) && y >= y0 && y < y1;
  };
  auto hl = [&](float cy, float w, float x0, float x1) {      // a rail, at least a cell high
    return fabs(y - cy) < std::max(w, ph * 0.5f) && x >= x0 && x < x1;
  };
  auto put = [&](unsigned char c, unsigned int col) { ch = c; rgb = col; return true; };
  auto solid = [&](unsigned int col) { return put(GL_FULL, col); };
  // a box with an edge a shade darker: the usual body of a thing
  auto body = [&](float x0, float x1, float y0, float y1, unsigned int col) {
    if (!box(x0, x1, y0, y1)) return false;
    bool edge = x < x0 + std::max(0.03f, pw) || x >= x1 - std::max(0.03f, pw) ||
                y >= y1 - std::max(0.03f, ph);
    return solid(edge ? mixc(col, BG, 0.3f) : col);
  };
  auto cloth = [&](float u, float v, unsigned int dark_by) {   // u, v 0..1 over the cloth
    unsigned int c;
    if (!cl.have) {                                            // nobody's: a grey rag
      if (v > 0.5f && rv < 0.18f) return false;
      c = mixc(0x8A8478, BG, rv * 0.2f);
    } else {
      float m = 0.1f;                                          // a margin round the motif
      int mi = (int)floor((u - m) / (1 - 2 * m) * 17), mj = (int)floor((v - m) / (1 - 2 * m) * 17);
      unsigned int k = (mi >= 0 && mj >= 0 && mi < 17 && mj < 17) ? cl.motif[mj][mi] : 0;
      c = k ? k & 0xFFFFFF : cl.field;
    }
    return solid(mixc(c, BG, dark_by / 100.0f));
  };
  switch (id) {
    case PR_RACK: {                  // "rack k pieces cured rotten": posts, rails, strips
      int k = 0, pieces = 0, cured = 0, rot = 0;
      sscanf(n.c_str(), "rack %d %d %d %d", &k, &pieces, &cured, &rot);
      unsigned int W = k ? 0x5A4634 : WOOD, WL = k ? 0x6E5640 : WOODL;
      if (y < 0) return false;
      if (vl(-0.4f, 0.03f, 0, 1.25f) || vl(0.4f, 0.03f, 0, 1.25f)) return solid(W);
      if (hl(1.2f, 0.025f, -0.45f, 0.45f)) return solid(WL);
      if (hl(0.7f, 0.02f, -0.42f, 0.42f)) return solid(W);
      if (k && vl(0.0f, 0.025f, 0, 1.2f) && rv < 0.7f) return solid(W);   // the smoking rack's middle pole
      int show = std::min(6, pieces);
      for (int i = 0; i < show; i++) {
        float cx = -0.3f + i * 0.12f;
        bool done = i < cured;
        float len = done ? 0.3f : 0.36f;
        if (fabs(x - cx) < std::max(0.035f, pw * 0.5f) && y < 1.18f && y > 1.18f - len) {
          unsigned int col = done ? 0x70402A : 0xB03430;
          if (rot && i == show - 1) col = 0x687848;
          return put(rv < 0.25f ? '|' : GL_FULL, col);
        }
      }
      return false;
    }
    case PR_BARREL: {                                        // staves, iron hoops, a funnel
      if (y < 0) return false;
      if (y >= 0.8f) {
        float fw = 0.06f + (y - 0.8f) * 1.1f;
        if (y < 0.95f && ax < fw + pw * 0.3f) return put(y > 0.93f - ph ? '_' : GL_FULL,
                                                         y > 0.9f ? 0xB4B2A9 : 0x888780);
        return false;
      }
      float w = 0.22f + 0.035f * sin(3.14159f * y / 0.8f);
      if (ax >= w) return false;
      if (fabs(y - 0.16f) < std::max(0.03f, ph * 0.5f) || fabs(y - 0.62f) < std::max(0.03f, ph * 0.5f))
        return solid(0x4A4A48);                              // hoops
      if (y > 0.8f - std::max(0.03f, ph)) return solid(WOODD);   // the rim
      bool stave = fmod((x + 0.3f) * 12, 1.0f) < 0.18f;
      float lit = -x * 0.8f;
      return put(stave ? '|' : GL_FULL, stave ? WOODD : mixc(WOOD, lit > 0 ? 0xF1EFE8 : BG, fabs(lit) * 0.5f));
    }
    case PR_TRAP: {                  // your traps: what sticks up off the ground
      const unsigned int ROPE = 0xC4AC78, STEELL = 0xC8CED6;
      if (y < 0) return false;
      if (n == "snare" || n == "sprung snare") {
        if (vl(-0.12f, 0.025f, 0, 0.32f)) return solid(WOOD);                       // the peg
        if (n == "snare") {                                                         // the noose, held open
          float d = sqrt((x - 0.04f) * (x - 0.04f) + (y - 0.16f) * (y - 0.16f) * 1.4f);
          if (fabs(d - 0.11f) < std::max(0.018f, pw * 0.5f)) return solid(ROPE);
        } else if (y < std::max(0.03f, ph) && x > -0.12f && x < 0.2f) return put('~', ROPE);   // lying slack
        return false;
      }
      if (has(n, "tripwire")) {
        if (vl(-0.45f, 0.025f, 0, 0.28f) || vl(0.45f, 0.025f, 0, 0.28f)) return solid(WOOD);
        if (n == "tripwire") {
          if (hl(0.15f, 0.006f, -0.45f, 0.45f)) return put('-', 0xB4B2A9);          // the wire
          for (int i = 0; i < 3; i++) {                                             // bottles hung on it
            float cx = -0.22f + i * 0.22f;
            if (el(x, y, cx, 0.09f, 0.035f, 0.055f)) return solid(i == 1 ? 0x888780 : GLASSC);
          }
        } else {
          if (y < std::max(0.03f, ph) && ax < 0.3f) return put(rv < 0.5f ? 'o' : '_', GLASSC);
        }
        return false;
      }
      if (n == "nail board") {
        if (box(-0.36f, 0.36f, 0, 0.06f)) return put(y > 0.04f ? '=' : GL_FULL, y > 0.04f ? WOODL : WOOD);
        if (y < 0.12f && fmod(x + 1, 0.12f) < std::max(0.015f, pw * 0.5f) && ax < 0.33f)
          return put('\'', STEEL);                                                   // nails, points up
        return false;
      }
      if (n == "broken glass") {
        if (y < std::max(0.04f, ph) && h01(seed, floor(x * 14), 5) < 0.45f)
          return put(rv < 0.5f ? '\'' : ',', rv < 0.3f ? 0xF1EFE8 : GLASSC);
        return false;
      }
      if (n == "deadfall" || n == "sprung deadfall") {
        if (n == "deadfall") {
          float ly = 0.04f + (x + 0.45f) * 0.55f;                                  // the log, propped
          if (x > -0.46f && x < 0.42f && fabs(y - ly) < 0.09f)
            return put(fabs(y - ly) < 0.03f ? '=' : GL_FULL, fabs(y - ly) > 0.06f ? WOODD : WOOD);
          if (el(x, y, 0.42f, ly, 0.05f, 0.09f)) return solid(0xFAC775);           // its cut end
          if (vl(0.25f, 0.02f, 0, 0.42f)) return solid(WOODL);                      // the prop stick
          if (hl(0.02f, 0.015f, 0.18f, 0.4f)) return solid(WOODL);                  // the trigger bar
          return false;
        }
        if (box(-0.46f, 0.4f, 0, 0.2f)) return put(fmod(y * 14, 1.0f) < 0.25f ? '=' : GL_FULL, WOOD);
        if (el(x, y, 0.4f, 0.1f, 0.05f, 0.1f)) return solid(0xFAC775);
        return false;
      }
      if (n == "net trap") {
        if (vl(0.0f, 0.008f, 0.05f, 2.3f)) return put('|', ROPE);                  // the line up into the tree
        if (y < std::max(0.03f, ph) && ax < 0.44f) return put('#', 0xD3D1C7);       // spread on the ground
        return false;
      }
      if (n == "sprung net trap") {
        if (!el(x, y, 0, 0, 0.42f, 0.42f)) return false;
        bool knot = fmod((x + 1) * 9 + y * 9, 1.0f) < 0.3f || fmod((x + 1) * 9 - y * 9 + 9, 1.0f) < 0.3f;
        return put(knot ? '#' : '+', knot ? 0xD3D1C7 : 0x888780);
      }
      if (n == "spring spear" || n == "sprung spring spear") {
        bool set = n == "spring spear";
        // the sapling: bent back and tied down, or sprung up straight
        float bx = set ? -0.45f + 0.5f * (y / 1.2f) * (y / 1.2f) : -0.42f;
        if (y < (set ? 1.2f : 1.5f) && fabs(x - bx) < std::max(0.03f, pw * 0.5f)) return solid(WOODD);
        float sy = set ? 1.0f : 1.35f, sx = set ? 0.02f : -0.42f;
        for (int i = 0; i < 3; i++) {                                               // stakes lashed across it
          if (hl(sy - i * 0.08f, 0.015f, sx, sx + 0.45f)) return solid(WOODL);
          if (ax < 0.5f && fabs(y - (sy - i * 0.08f)) < 0.03f && x > sx + 0.45f && x < sx + 0.5f)
            return solid(0xF1EFE8);
        }
        if (set && vl(0.3f, 0.006f, 0, 0.95f)) return put('|', ROPE);              // the trigger cord
        return false;
      }
      if (n == "swinging log" || n == "swung log") {
        bool set = n == "swinging log";
        float ly = set ? 1.4f : 0.75f;                                             // up in the tree, or swung down
        if (box(-0.42f, 0.42f, ly - 0.15f, ly + 0.15f))
          return put(fmod(y * 14, 1.0f) < 0.25f ? '=' : GL_FULL, fabs(y - ly) > 0.1f ? WOODD : WOOD);
        if (vl(-0.3f, 0.01f, ly + 0.15f, 2.4f) || vl(0.3f, 0.01f, ly + 0.15f, 2.4f)) return put('|', ROPE);
        if (set && vl(0.05f, 0.005f, 0, ly - 0.15f)) return put('|', 0xB4B2A9);    // the trip line
        return false;
      }
      if (n == "leg-hold trap" || n == "sprung leg-hold trap") {
        if (n == "leg-hold trap") {                                                 // jaws laid open
          if (y < std::max(0.025f, ph) && ax < 0.22f) return put(ax < 0.06f ? 'o' : '=', STEEL);
          if (y < 0.08f && fabs(ax - 0.17f) < std::max(0.015f, pw * 0.5f)) return put('^', STEELL);   // teeth
          return false;
        }
        if (ax < 0.15f && y < 0.12f) return put(y > 0.09f ? 'w' : GL_FULL, y > 0.09f ? STEELL : STEEL);   // shut
        return false;
      }
      if (has(n, "trench")) {                                                       // brushwood heaped in it
        if (y < 0.2f && ax < 0.44f && h01(seed, floor(x * 10), floor(y * 18)) < 0.55f)
          return put(rv < 0.4f ? '/' : rv < 0.7f ? '\\' : '-', rv < 0.5f ? WOOD : WOODD);
        return false;
      }
      // a pit: stakes or iron spikes standing up out of the dark
      bool iron = has(n, "iron");
      for (int i = 0; i < 6; i++) {
        float cx = -0.33f + i * 0.13f, top = 0.12f + 0.1f * h01(seed, i, 7);
        float w = 0.03f * (1 - y / top);
        if (y < top && fabs(x - cx) < std::max(w, pw * 0.4f))
          return put(y > top - 0.05f ? '^' : '|', iron ? (y > top - 0.05f ? STEELL : STEEL) :
                                                  (y > top - 0.05f ? WOODL : WOOD));
      }
      return false;
    }
    case PR_CROP: {
      int k = n.size() > 7 ? n[5] - '0' : 0, s = n.size() > 7 ? n[7] - '0' : 1;
      float hw_, h;
      prop_box(id, n, hw_, h);
      if (y < 0 || y >= h) return false;
      float u = x + 0.5f;
      int per = (k == 3) ? 9 : 3;                            // plants across the tile
      float lx = (fmod(u * per, 1.0f) - 0.5f) / per;         // across this plant, world units
      float pr = 0.5f / per;                                 // its half width
      auto ell = [&](float cy, float rx, float ry) {
        float dx = lx / std::max(rx, pw * 0.5f), dy = (y - cy) / std::max(ry, ph * 0.5f);
        return dx * dx + dy * dy < 1.0f;
      };
      if (k == 0) {                                          // potatoes
        if (s == 1) return ell(0.06f, 0.07f, 0.08f) ? put(rv < 0.3f ? ',' : GL_FULL, 0x6DB043) : false;
        if (s == 2) {
          if (!ell(0.19f, pr * 0.95f, 0.2f)) return false;
          if (y > 0.28f && rv < 0.12f) return put('*', 0xF1EFE8);   // flowers
          return put(rv < 0.2f ? '%' : GL_FULL, mixc(0x3F8A34, BG, rv * 0.3f));
        }
        if (y < 0.06f && ax < 0.45f && rv < 0.18f) return put('o', 0xC8A26C);   // tubers
        if (!ell(0.15f, pr * 0.9f, 0.16f)) return false;
        return put(rv < 0.25f ? '%' : GL_FULL, rv < 0.5f ? 0xA89040 : 0x8C7A38);
      }
      if (k == 1) {                                          // carrots
        if (s == 3 && y < 0.08f && fabs(lx) < 0.07f) return put('v', 0xE8832A);   // orange shoulders
        if (!ell(h * 0.5f, pr * (s == 1 ? 0.55f : 0.9f), h * 0.5f) || rv > 0.85f) return false;
        return put(lx < -0.02f ? '\\' : lx > 0.02f ? '/' : '|', s == 1 ? 0x8CD060 : 0x6CB84C);
      }
      if (k == 2) {                                          // cabbage
        if (s == 1) return ell(0.05f, 0.09f, 0.06f) ? put('*', 0x8CC878) : false;
        if (s == 2) {
          if (!ell(0.13f, pr * 0.85f, 0.14f)) return false;
          return solid(fabs(lx) > pr * 0.6f ? 0x4E8C62 : 0x76B070);
        }
        if (ell(0.16f, pr * 0.78f, 0.16f)) {                 // a round head
          float lit = (y - 0.16f) * 2 - lx * 3;
          return put(rv < 0.12f ? '@' : GL_FULL, mixc(0xA8D4A0, lit > 0 ? 0xF1EFE8 : 0x4E8C62, fabs(lit) * 0.4f));
        }
        if (y < 0.09f && ell(0.04f, pr * 0.98f, 0.07f)) return solid(0x4E8C62);   // outer leaves
        return false;
      }
// wheat: close stalks, green, then gold with ears
      if (fabs(lx) > std::max(0.012f, pw * 0.45f)) return false;
      if (s == 1) return put('|', 0x7CC050);
      if (s == 2) return put(y > h - 0.12f ? '"' : '|', 0x6AAE48);
      if (y > h - 0.2f) return put(rv < 0.5f ? '%' : '#', 0xE8C060);
      return put('|', 0xC8A040);
    }
    case PR_BANNER: case PR_STANDARD: {
      bool steel = id == PR_STANDARD;
      if (el(x, y, 0, 1.95f, std::max(0.05f, pw * 0.6f), std::max(0.05f, ph * 0.6f))) return solid(GOLD);
      if (hl(1.82f, 0.025f, -0.3f, 0.3f)) return solid(steel ? STEEL : WOODL);
      if (ax < 0.27f && y < 1.8f) {                          // the cloth, a swallowtail
        float bot = 0.95f + 0.2f * (1 - ax / 0.27f);
        if (y >= bot) return cloth((x + 0.27f) / 0.54f, (1.8f - y) / (1.8f - 0.95f),
                                   (unsigned int)(rv * 12));
      }
      if (vl(0, 0.03f, 0, 1.95f)) return solid(steel ? STEEL : WOOD);
      return false;
    }
    case PR_LAMP: {                                    // a lantern on a post
      bool on = base != 0;
      if (hl(1.92f, 0.03f, -0.12f, 0.12f) || hl(1.5f, 0.03f, -0.14f, 0.14f)) return solid(STEEL);
      if (ax < 0.11f && y > 1.5f && y < 1.92f) return put(on ? GL_FULL : '#', on ? 0xFFD880 : 0x8E9A98);
      if (vl(0, 0.05f, 0, 1.5f)) return solid(WOOD);
      return false;
    }
    case PR_OILLAMP: {                                 // foot, glass and cap, and a wire to carry it by
      bool on = base != 0;
      if (y < 0.14f && ax < 0.13f) return solid(STEEL);
      if (y > 0.4f && y < 0.5f && ax < 0.08f) return solid(STEEL);
      if (y >= 0.14f && y <= 0.4f && ax < 0.1f) return put(on ? GL_FULL : '#', on ? 0xFFD880 : 0x8E9A98);
      if (hl(0.56f, 0.02f, -0.1f, 0.1f)) return solid(STEEL);
      return false;
    }
    case PR_PENNANT: {
      if (el(x, y, 0, 1.75f, std::max(0.04f, pw * 0.6f), std::max(0.04f, ph * 0.6f))) return solid(GOLD);
      float t = (x - 0.03f) / 0.45f;
      if (t >= 0 && t < 1 && fabs(y - 1.47f) < 0.22f * (1 - t) + ph * 0.3f)
        return cloth(t, (y - 1.25f) / 0.44f, 0);
      if (vl(0, 0.025f, 0, 1.75f)) return solid(WOOD);
      return false;
    }
    case PR_GREATFLAG: {
      if (el(x, y, -1.2f, 2.65f, std::max(0.06f, pw * 0.6f), std::max(0.06f, ph * 0.6f))) return solid(GOLD);
      float u = (x + 1.15f) / 2.4f;
      float wave = 0.08f * sin(u * 7 + seed % 7) * u;
      if (u >= 0 && u < 1 && y > 1.6f + wave && y < 2.55f + wave)
        return cloth(u, (2.55f + wave - y) / 0.95f, (unsigned int)(20 + 15 * sin(u * 7 + seed % 7)) / 2);
      if (vl(-1.2f, 0.04f, 0, 2.65f)) return solid(STEEL);
      return false;
    }
    case PR_HEADSTONE: {
      bool in = ax < 0.22f && (y < 0.42f || el(x, y, 0, 0.42f, 0.22f, 0.14f)) && y >= 0;
      if (!in) return false;
      if ((vl(0, 0.018f, 0.2f, 0.47f) || hl(0.39f, 0.018f, -0.08f, 0.08f)) && pw < 0.06f)
        return solid(STONED);                                // a cross cut in it
      if (ax > 0.22f - std::max(0.025f, pw)) return solid(mixc(STONE, BG, 0.25f));
      return put(GL_FULL, mixc(STONE, rv < 0.5f ? BG : 0xF1EFE8, 0.1f));
    }
    case PR_FRESHGRAVE: {
      if (vl(0, 0.025f, 0, 0.72f) || hl(0.55f, 0.025f, -0.15f, 0.15f)) return solid(WOODL);
      if (el(x, y, 0, 0, 0.45f, 0.14f)) return put(rv < 0.3f ? ':' : GL_FULL, rv < 0.3f ? 0xBA7517 : 0x633806);
      return false;
    }
    case PR_STUMP: {
      if (y < 0 || y >= 0.28f) return false;
      float w = 0.2f + (y < 0.06f ? (0.06f - y) * 1.5f : 0);
      if (ax >= w) return false;
      if (y > 0.28f - std::max(0.04f, ph)) return solid(0xFAC775);   // the cut
      return put(rv < 0.25f ? '|' : GL_FULL, rv < 0.25f ? WOODD : WOOD);
    }
    case PR_BOULDER: {
      float bump = 0.04f * sin(atan2(y - 0.2f, x) * 5 + seed);
      if (y < 0 || !el(x, y, 0, 0.2f, 0.45f + bump, 0.36f + bump)) return false;
      float lit = (y - 0.2f) * 0.6f - x * 0.3f;
      return put(rv < 0.12f ? GL_MED : GL_FULL, mixc(base, lit > 0 ? 0xF1EFE8 : BG, fabs(lit) * 0.5f));
    }
    case PR_STALAGMITE: {
      if (y < 0 || y >= 1.1f || ax > 0.26f * (1 - y / 1.1f) + pw * 0.3f) return false;
      return put(fmod(y * 9, 1.0f) < 0.2f ? GL_DARK : GL_FULL, x < 0 ? STONE : STONED);
    }
    case PR_TIMBER: {
      if (box(-0.5f, 0.5f, WALL - 0.16f, WALL)) return solid(WOODD);
      if (vl(0, 0.09f, 0, WALL)) return solid(ax > 0.06f ? WOODD : WOOD);
      if (seg(x, y, 0, 1.2f, 0.35f, WALL - 0.16f, std::max(0.03f, pw * 0.5f)) ||
          seg(x, y, 0, 1.2f, -0.35f, WALL - 0.16f, std::max(0.03f, pw * 0.5f))) return solid(WOODD);
      return false;
    }
    case PR_CHAIR: case PR_PCHAIR: case PR_STOOL: {
      bool stool = id == PR_STOOL;
      float seat = stool ? 0.6f : 0.45f, hw = stool ? 0.16f : 0.21f;
      unsigned int c = id == PR_PCHAIR ? base : WOODL;
      if (hl(seat, 0.03f, -hw, hw)) return solid(c);
      if (vl(-hw + 0.03f, 0.022f, 0, seat) || vl(hw - 0.03f, 0.022f, 0, seat)) return solid(mixc(c, BG, 0.3f));
      if (!stool && y > seat && y < 0.92f) {
        if (id == PR_PCHAIR && ax < hw && y > 0.6f) return solid(c);
        if (vl(-hw + 0.02f, 0.022f, seat, 0.92f) || vl(hw - 0.02f, 0.022f, seat, 0.92f) ||
            hl(0.88f, 0.03f, -hw, hw) || hl(0.72f, 0.02f, -hw, hw)) return solid(c);
      }
      return false;
    }
    case PR_TABLE: case PR_DESK: case PR_BILLIARD: {
      bool pool = id == PR_BILLIARD;
      unsigned int c = n == "affixed table" ? 0x993C1D : id == PR_DESK ? 0x7A5634 : WOODL;
      if (box(-0.47f, 0.47f, 0.68f, 0.78f) || (ph > 0.07f && hl(0.73f, 0.03f, -0.47f, 0.47f)))
        return solid(pool && y > 0.72f ? 0x3B6D11 : c);
      if (id == PR_DESK && body(0.12f, 0.45f, 0, 0.68f, mixc(c, BG, 0.15f))) {
        if (pw < 0.05f && (hl(0.45f, 0.012f, 0.14f, 0.43f) || hl(0.22f, 0.012f, 0.14f, 0.43f))) return solid(DARK);
        return true;
      }
      if (pool && box(-0.45f, 0.45f, 0.55f, 0.68f)) return solid(WOODD);
      float lw = pool ? 0.05f : 0.025f;
      if (vl(-0.42f, lw, 0, 0.7f) || vl(0.42f, lw, 0, 0.7f)) return solid(mixc(c, BG, 0.3f));
      return false;
    }
    case PR_WORKBENCH: {
      if (box(-0.48f, 0.48f, 0.74f, 0.86f) || (ph > 0.08f && hl(0.8f, 0.04f, -0.48f, 0.48f))) return solid(WOODL);
      if (hl(0.25f, 0.03f, -0.45f, 0.45f)) return solid(WOOD);
      if (vl(-0.43f, 0.04f, 0, 0.8f) || vl(0.43f, 0.04f, 0, 0.8f)) return solid(WOODD);
      if (vl(-0.15f, 0.015f, 0.86f, 0.98f) || hl(0.97f, 0.02f, -0.2f, -0.1f)) return solid(STEEL);   // a vice
      if (box(0.1f, 0.3f, 0.29f, 0.36f)) return solid(STEELD);                                      // a toolbox
      return false;
    }
    case PR_BENCH: {
      unsigned int c = n == "affixed bench" ? 0x185FA5 : WOODL;
      if (hl(0.43f, 0.035f, -0.48f, 0.48f)) return solid(c);
      if (vl(-0.4f, 0.03f, 0, 0.43f) || vl(0.4f, 0.03f, 0, 0.43f)) return solid(mixc(c, BG, 0.35f));
      return false;
    }
    case PR_SOFA: {
      if (box(-0.48f, -0.38f, 0.05f, 0.6f) || box(0.38f, 0.48f, 0.05f, 0.6f)) return solid(mixc(base, BG, 0.2f));
      if (box(-0.4f, 0.4f, 0.42f, 0.85f)) return solid(fmod((x + 0.4f) / 0.4f, 1.0f) < 0.04f ? mixc(base, BG, 0.4f) : base);
      if (box(-0.4f, 0.4f, 0.1f, 0.42f)) return solid(y > 0.38f ? mixc(base, 0xF1EFE8, 0.2f) : mixc(base, BG, 0.15f));
      if (vl(-0.42f, 0.03f, 0, 0.1f) || vl(0.42f, 0.03f, 0, 0.1f)) return solid(WOODD);
      return false;
    }
    case PR_BED: {
      if (box(-0.46f, -0.2f, 0.38f, 0.5f)) return solid(WHITE);                       // the pillow
      if (box(-0.48f, 0.48f, 0.15f, 0.4f)) return solid(y > 0.33f ? mixc(base, 0xF1EFE8, 0.15f) : base);
      if (box(-0.5f, -0.44f, 0, 0.55f) || vl(0.45f, 0.03f, 0, 0.4f)) return solid(WOOD);
      return false;
    }
    case PR_SAFE: {
      if (!box(-0.3f, 0.3f, 0, 0.62f)) return false;
      bool open = n == "open safe";
      if (open && box(-0.24f, 0.24f, 0.05f, 0.56f)) return solid(DARK);
      if (!open && pw < 0.06f && el(x, y, 0.05f, 0.33f, 0.07f, 0.07f)) return solid(STEEL);
      if (!open && pw < 0.06f && vl(-0.18f, 0.015f, 0.25f, 0.42f)) return solid(STEEL);
      return body(-0.3f, 0.3f, 0, 0.62f, 0x5F5E5A);
    }
    case PR_TOILET: {
      if (box(-0.18f, 0.18f, 0.42f, 0.78f)) return solid(y > 0.73f ? 0xF1EFE8 : WHITE);
      if (el(x, y, 0, 0.32f, 0.2f, 0.1f)) return solid(0xF1EFE8);
      if (box(-0.1f, 0.1f, 0, 0.32f)) return solid(STONE);
      return false;
    }
    case PR_SINK: {
      if (hl(0.95f, 0.02f, -0.05f, 0.08f) || vl(-0.04f, 0.018f, 0.82f, 0.97f)) return solid(STEEL);   // the tap
      if (box(-0.3f, 0.3f, 0.75f, 0.85f)) return solid(WHITE);
      if (body(-0.28f, 0.28f, 0, 0.75f, 0x7A5634)) {
        if (pw < 0.05f && vl(0, 0.008f, 0.05f, 0.7f)) return solid(DARK);
        return true;
      }
      return false;
    }
    case PR_GASPUMP: case PR_AIRPUMP: {
      bool gas = id == PR_GASPUMP;
      float hw = gas ? 0.22f : 0.11f, h = gas ? 1.5f : 1.0f;
      if (!gas && el(x, y, 0, 1.0f, std::max(0.1f, pw), std::max(0.1f, ph))) return solid(ax < 0.06f ? WHITE : STEELD);
      if (gas && box(-0.16f, 0.16f, 1.05f, 1.32f)) return solid(y > 1.2f ? 0x3C3489 : DARK);   // the dial
      if (gas && box(-0.25f, 0.25f, 1.38f, 1.5f)) return solid(WHITE);
      if (box(-hw, hw, 0, h)) return solid(ax > hw - std::max(0.03f, pw) ? mixc(base, BG, 0.3f) : base);
      if (seg(x, y, hw, h * 0.75f, hw + 0.08f, 0.35f, std::max(0.018f, pw * 0.5f))) return solid(DARK);  // the hose
      if (box(-hw - 0.04f, hw + 0.04f, 0, 0.06f)) return solid(STONED);
      return false;
    }
    case PR_ANVIL: {
      if (box(-0.32f, 0.26f, 0.32f, 0.46f)) return solid(y > 0.42f ? STEEL : base);
      if (x < -0.32f && x > -0.4f && y > 0.36f && y < 0.46f - (-0.32f - x) * 0.6f) return solid(base);   // horn
      if (ax < 0.08f + (0.32f - y) * 0.3f && y >= 0.1f && y < 0.32f) return solid(base);
      if (box(-0.2f, 0.2f, 0, 0.1f)) return solid(mixc(base, BG, 0.3f));
      if (n == "anvil" && box(-0.3f, 0.3f, -0.01f, 0.03f)) return solid(WOODD);
      return false;
    }
    case PR_FORGE: {
      if (box(-0.16f, 0.16f, 0.95f, WALL)) return solid(ax > 0.12f ? 0x712B13 : 0x993C1D);     // chimney
      if (box(-0.42f, 0.42f, 0.75f, 0.95f) && 0.42f - ax > (y - 0.75f) * 1.3f) return solid(0x993C1D);  // hood
      if (box(-0.4f, 0.4f, 0.55f, 0.65f)) return put(rv < 0.5f ? '*' : GL_FULL, rv < 0.5f ? FIRE : EMBER);
      if (box(-0.45f, 0.45f, 0, 0.55f)) {
        bool joint = fmod(y * 10, 1.0f) < 0.15f || fmod((x + (int)(y * 10) % 2 * 0.1f) * 5, 1.0f) < 0.08f;
        return solid(joint ? 0x712B13 : 0xA32D2D);
      }
      return false;
    }
    case PR_FIREPLACE: {
      if (!box(-0.48f, 0.48f, 0, WALL)) return false;
      if (hl(0.72f, 0.035f, -0.48f, 0.48f)) return solid(WOODD);                              // mantel
      if (y < 0.6f && ax < 0.28f) {                                                           // the hearth
        if (y < 0.12f && ax < 0.2f) return put(rv < 0.5f ? '^' : '*', rv < 0.5f ? FIRE : EMBER);
        return solid(DARK);
      }
      bool joint = fmod(y * 6, 1.0f) < 0.12f || fmod((x + (int)(y * 6) % 2 * 0.15f) * 3.3f, 1.0f) < 0.07f;
      return solid(joint ? STONED : mixc(STONE, BG, rv * 0.15f));
    }
    case PR_WOODSTOVE: {
      if (vl(0.08f, 0.05f, 0.62f, WALL)) return solid(DARK);                                   // stovepipe
      if (box(-0.26f, 0.26f, 0.12f, 0.62f)) {
        if (box(-0.14f, 0.14f, 0.22f, 0.42f)) return put(rv < 0.4f ? '*' : GL_FULL, rv < 0.4f ? FIRE : EMBER);
        return solid(ax > 0.22f ? 0x2C2C2A : 0x444441);
      }
      if (vl(-0.22f, 0.025f, 0, 0.12f) || vl(0.22f, 0.025f, 0, 0.12f)) return solid(DARK);
      return false;
    }
    case PR_STOVE: {
      if (box(-0.42f, 0.42f, 0, 0.82f)) {
        if (y > 0.78f) return solid(STEELD);
        if (box(-0.32f, 0.32f, 0.12f, 0.55f)) return solid(y > 0.5f ? STEEL : 0x444441);     // oven door
        if (y > 0.62f && pw < 0.06f && fmod((x + 0.42f) * 6, 1.0f) < 0.35f) return solid(DARK);   // knobs
        return solid(base == 0x5F5E5A ? 0x888780 : base);
      }
      if (vl(-0.25f, 0.025f, 0.82f, 0.9f) || vl(0.25f, 0.025f, 0.82f, 0.9f)) return solid(DARK);
      return false;
    }
    case PR_FRIDGE: {
      if (!box(-0.36f, 0.36f, 0, 1.38f)) return false;
      if (hl(0.92f, 0.012f, -0.36f, 0.36f)) return solid(STONED);
      if (vl(0.28f, 0.015f, 0.98f, 1.2f) || vl(0.28f, 0.015f, 0.5f, 0.85f)) return solid(STEEL);   // handles
      return solid(ax > 0.33f ? STONE : WHITE);
    }
    case PR_DISPFRIDGE: case PR_SNACK: {
      bool snack = id == PR_SNACK, broken = has(n, "broken");
      float hw = snack ? 0.4f : 0.44f, h = snack ? 1.42f : 1.48f;
      if (!box(-hw, hw, 0, h)) return false;
      float gx1 = snack ? 0.12f : hw - 0.05f;
      if (box(-hw + 0.05f, gx1, 0.3f, h - 0.1f)) {                                             // glass front
        if (broken && rv < 0.3f) return put('/', mixc(GLASSC, BG, 0.4f));
        float sh = (y - 0.3f) / 0.22f;
        if (fmod(sh, 1.0f) < 0.15f) return solid(STEELD);                                      // shelves
        if (!broken && fmod(sh, 1.0f) < 0.6f && fmod((x + 1) * 9, 1.0f) < 0.6f) {
          int k = (int)floor((x + 1) * 9) * 3 + (int)sh;
          const unsigned int goods[] = { 0xE24B4A, 0xFAC775, 0x97C459, 0x85B7EB, 0xF0997B, 0xD3D1C7 };
          return solid(goods[(k % 6 + 6) % 6]);
        }
        return solid(mixc(DARK, GLASSC, 0.15f));
      }
      if (snack && box(0.18f, 0.34f, 0.75f, 1.05f)) return put(GL_MED, STEEL);                 // keypad
      return solid(ax > hw - std::max(0.03f, pw) ? mixc(base, BG, 0.3f) : base);
    }
    case PR_DUMPSTER: {
      float w = 0.44f + y * 0.05f;
      if (y < 0.08f && (vl(-0.36f, 0.04f, 0, 0.08f) || vl(0.36f, 0.04f, 0, 0.08f))) return solid(DARK);
      if (y >= 0.08f && y < 0.9f && ax < w) {
        if (y > 0.82f) return solid(mixc(base, BG, 0.35f));                                    // the lid
        if (fmod((x + 1) * 3, 1.0f) < 0.08f) return solid(mixc(base, BG, 0.3f));              // ribs
        return solid(base);
      }
      return false;
    }
    case PR_TICKET: {
      if (box(-0.18f, 0.18f, 0.7f, 1.22f)) return solid(box(-0.12f, 0.12f, 0.88f, 1.12f) ? 0x534AB7 : base);
      if (box(-0.1f, 0.1f, 0, 0.7f)) return solid(mixc(base, BG, 0.25f));
      return false;
    }
    case PR_MALLMAP: {
      if (box(-0.42f, 0.42f, 0.45f, 1.38f)) {
        if (ax > 0.38f || y < 0.49f || y > 1.34f) return solid(mixc(base, BG, 0.3f));
        int k = (int)floor((x + 1) * 5) * 7 + (int)floor(y * 6);
        const unsigned int blocks[] = { 0xD3D1C7, 0x85B7EB, 0xFAC775, 0x97C459, 0xF0997B };
        return solid(fmod((x + 1) * 5, 1.0f) < 0.12f || fmod(y * 6, 1.0f) < 0.12f ? WHITE : blocks[k % 5]);
      }
      if (vl(-0.3f, 0.03f, 0, 0.45f) || vl(0.3f, 0.03f, 0, 0.45f)) return solid(STEELD);
      return false;
    }
    case PR_PROJECTOR: {
      if (box(-0.2f, 0.2f, 0.85f, 1.05f)) return solid(base);
      if (el(x, y, 0.2f, 0.95f, std::max(0.06f, pw), std::max(0.06f, ph))) return solid(DARK);
      if (vl(0, 0.025f, 0, 0.85f) || seg(x, y, 0, 0.15f, -0.2f, 0, std::max(0.02f, pw * 0.5f)) ||
          seg(x, y, 0, 0.15f, 0.2f, 0, std::max(0.02f, pw * 0.5f))) return solid(STEELD);
      return false;
    }
    case PR_FOUNTAIN: {
      if (y > 0.45f && y < 0.95f && ax < 0.3f * (y - 0.45f) / 0.5f + 0.02f && rv < 0.35f) return put(GL_DOT, 0xB5D4F4);  // spray
      if (el(x, y, 0, 0.6f, 0.25f, 0.07f)) return solid(STONE);                                // the bowl
      if (vl(0, 0.05f, 0.3f, 0.6f)) return solid(STONED);
      if (box(-0.48f, 0.48f, 0, 0.32f)) {
        if (y > 0.25f && ax < 0.44f) return put('~', 0x378ADD);
        return solid(ax > 0.45f || y > 0.28f ? STONE : STONED);
      }
      return false;
    }
    case PR_MACHINE: {
      if (vl(0.32f, 0.05f, 1.1f, 1.3f) || hl(1.25f, 0.04f, 0.1f, 0.35f)) return solid(STEELD);   // a pipe
      if (!box(-0.46f, 0.46f, 0, 1.1f)) return false;
      if (el(x, y, -0.2f, 0.75f, 0.11f, 0.11f)) return solid(el(x, y, -0.2f, 0.75f, 0.08f, 0.08f) ? WHITE : DARK);
      if (pw < 0.06f && (fmod((x + 1) * 5, 1.0f) < 0.06f) && (fmod(y * 5, 1.0f) < 0.12f)) return solid(STEEL);  // rivets
      if (box(0.05f, 0.4f, 0.55f, 0.95f)) return put(GL_MED, mixc(base, BG, 0.3f));            // vents
      return solid(ax > 0.43f ? mixc(base, BG, 0.3f) : base);
    }
    case PR_DRESSER: {
      if (!box(-0.44f, 0.44f, 0.05f, 0.98f)) return vl(-0.38f, 0.03f, 0, 0.05f) || vl(0.38f, 0.03f, 0, 0.05f) ? solid(WOODD) : false;
      float dr = (y - 0.05f) / 0.31f;
      if (fmod(dr, 1.0f) < 0.08f || ax > 0.41f || y > 0.94f) return solid(mixc(base, BG, 0.35f));
      if (pw < 0.06f && fabs(fmod(dr, 1.0f) - 0.55f) < 0.12f && fabs(ax - 0.2f) < 0.03f) return solid(GOLD);
      return solid(base);
    }
    case PR_CANNON: {
      if (el(x, y, 0, 0.24f, 0.22f, 0.24f)) {                                                 // a wheel
        if (!el(x, y, 0, 0.24f, 0.17f, 0.19f)) return solid(WOODD);
        if (seg(x, y, -0.17f, 0.24f, 0.17f, 0.24f, std::max(0.015f, ph * 0.5f)) ||
            seg(x, y, 0, 0.05f, 0, 0.43f, std::max(0.015f, pw * 0.5f))) return solid(WOOD);
      }
      if (seg(x, y, -0.48f, 0.3f, 0.45f, 0.48f, std::max(0.08f, ph * 0.5f))) return solid(0x444441);   // barrel
      if (seg(x, y, -0.45f, 0.02f, 0.05f, 0.3f, std::max(0.04f, pw * 0.5f))) return solid(WOOD);       // trail
      return false;
    }
    case PR_SCULPTURE: {
      if (box(-0.27f, 0.27f, 0, 0.5f)) return solid(y > 0.45f || y < 0.05f ? STONE : STONED);   // plinth
      float u = x, v = y - 0.5f;
      if (el(u, v, 0, 0.82f, 0.09f, 0.1f) || el(u, v, 0, 0.5f, 0.15f, 0.22f) ||
          seg(u, v, -0.05f, 0.3f, -0.1f, 0, 0.05f) || seg(u, v, 0.05f, 0.3f, 0.12f, 0, 0.05f) ||
          seg(u, v, 0.12f, 0.6f, 0.28f, 0.82f, 0.035f)) {
        float lit = -x * 2 + v * 0.3f;
        return solid(mixc(base, lit > 0 ? 0xF1EFE8 : BG, clampf(fabs(lit) * 0.4f, 0, 0.4f)));
      }
      return false;
    }
    case PR_SKELETON: {
      float t = std::max(0.015f, pw * 0.5f);
      if (el(x, y, 0.36f, 0.78f, 0.1f, 0.07f)) return solid(WHITE);                             // skull
      if (seg(x, y, -0.4f, 0.62f, 0.28f, 0.7f, t)) return solid(WHITE);                         // spine
      if (y < 0.66f && y > 0.38f && x > -0.25f && x < 0.18f && fmod((x + 1) * 12, 1.0f) < 0.3f) return solid(STONE);  // ribs
      if (seg(x, y, -0.35f, 0.62f, -0.38f, 0, t) || seg(x, y, -0.3f, 0.62f, -0.22f, 0, t) ||
          seg(x, y, 0.2f, 0.68f, 0.18f, 0, t) || seg(x, y, 0.25f, 0.68f, 0.3f, 0, t) ||
          seg(x, y, -0.4f, 0.62f, -0.48f, 0.4f, t)) return solid(WHITE);
      return false;
    }
    case PR_TRASH: {
      if (box(-0.21f, 0.21f, 0.68f, 0.76f) || vl(0, 0.04f, 0.76f, 0.8f)) return solid(mixc(base, 0xF1EFE8, 0.15f));
      if (y >= 0 && y < 0.68f && ax < 0.17f + y * 0.05f)
        return solid(fmod((x + 1) * 12, 1.0f) < 0.2f ? mixc(base, BG, 0.3f) : base);
      return false;
    }
    case PR_LOG: {
      if (el(x, y, 0.36f, 0.18f, 0.11f, 0.17f)) return solid(el(x, y, 0.36f, 0.18f, 0.06f, 0.1f) ? 0xFAC775 : 0xBA7517);
      if (box(-0.46f, 0.36f, 0, 0.35f)) return put(fmod(y * 14, 1.0f) < 0.25f ? '=' : GL_FULL, fmod(y * 14, 1.0f) < 0.25f ? WOODD : WOOD);
      return false;
    }
    case PR_TENT: {
      if (y < 0 || ax > 0.47f * (1 - y / 0.9f)) return false;
      if (ax < 0.13f * (1 - y / 0.5f) && y < 0.5f) return solid(DARK);                           // the door
      return solid(x < 0 ? base : mixc(base, BG, 0.25f));
    }
    case PR_BOTTLE: {
      if (vl(0, 0.035f, 0, 0.08f)) return solid(base);
      if (vl(0, 0.015f, 0.08f, 0.12f)) return solid(WOODL);
      return false;
    }
    case PR_RAFT: {
      if (vl(0.1f, 0.02f, 0.25f, 0.9f)) return solid(WOODD);                                     // a stick of a mast
      if (box(0.12f, 0.4f, 0.5f, 0.85f) && x - 0.12f < (0.85f - y) * 0.8f) return solid(0xD3D1C7); // a rag of a sail
      if (box(-0.48f, 0.48f, 0, 0.25f)) {
        if (fabs(x - 0.3f) < 0.02f || fabs(x + 0.3f) < 0.02f) return solid(0xFAC775);           // lashings
        return put(fmod(y * 12, 1.0f) < 0.3f ? '=' : GL_FULL, fmod(y * 12, 1.0f) < 0.3f ? WOODD : WOOD);
      }
      return false;
    }
    case PR_JOBBOARD: {
      if (box(-0.45f, 0.45f, 0.65f, 1.45f)) {
        if (ax > 0.41f || y < 0.69f || y > 1.41f) return solid(WOODD);
        int k = (int)floor((x + 1) * 4.5f) * 5 + (int)floor(y * 6);
        if (fmod((x + 1) * 4.5f, 1.0f) > 0.15f && fmod(y * 6, 1.0f) > 0.2f && k % 3)
          return solid(k % 3 == 1 ? 0xF1EFE8 : 0xFAC775);                                         // notices
        return solid(0x7A5634);
      }
      if (vl(-0.38f, 0.04f, 0, 1.55f) || vl(0.38f, 0.04f, 0, 1.55f)) return solid(WOOD);
      return false;
    }
    case PR_FIREPIT: {
      for (int i = 0; i < 7; i++) {                                                             // a ring of stones
        float cx = -0.39f + i * 0.13f;
        if (el(x, y, cx, 0, 0.07f, 0.1f + 0.06f * (i % 2 == 0) * (ax > 0.25f)))
          return put(GL_FULL, mixc(STONED, i % 2 ? BG : 0xF1EFE8, 0.2f));
      }
      if (y < 0.1f && ax < 0.3f) return put(rv < 0.5f ? ':' : GL_MED, 0x444441);              // ash
      return false;
    }
    case PR_RUBBLE: {
      for (int i = 0; i < 5; i++) {
        float cx = (h01(seed, i, 1) - 0.5f) * 0.7f, ry = 0.08f + h01(seed, i, 2) * 0.14f;
        if (el(x, y, cx, 0, 0.1f + ry, ry * 1.8f))
          return put(rv < 0.25f ? '%' : GL_FULL, mixc(base, i % 2 ? BG : 0xF1EFE8, 0.15f));
      }
      return false;
    }
    case PR_MOUND: {
      if (y < 0 || !el(x, y, 0, 0, 0.48f, 0.22f)) return false;
      return put(rv < 0.25f ? ':' : GL_FULL, rv < 0.25f ? 0xBA7517 : 0x7A5634);
    }
    case PR_COLUMN: {
      if (box(-0.34f, 0.34f, 0, 0.1f) || box(-0.34f, 0.34f, WALL - 0.12f, WALL)) return solid(mixc(base, BG, 0.15f));
      if (ax < 0.25f) {
        float lit = -x / 0.25f;
        return solid(mixc(base, lit > 0 ? 0xF1EFE8 : BG, fabs(lit) * 0.35f));
      }
      return false;
    }
    case PR_DECKGUN: {                           // a gunboat's cannon, on her deck
      if (box(-0.6f, 0.1f, 0.95f, 1.08f)) return solid(y > 1.03f ? 0x7A7E86 : 0x3A3C42);     // the barrel
      if (box(-0.6f, -0.5f, 0.91f, 1.12f)) return solid(0x26282C);                          // its mouth
      if (box(-0.08f, 0.34f, 0.8f, 1.24f)) return solid(x < -0.03f ? 0x8A8E96 : 0x5A5E66);   // the shield
      if (box(-0.04f, 0.2f, 0.4f, 0.8f)) return solid(0x44464C);
      return false;
    }
    case PR_LADDERUP: case PR_LADDERDN: {
      float top = id == PR_LADDERUP ? WALL : 0.45f;
      if (vl(-0.2f, 0.025f, 0, top) || vl(0.2f, 0.025f, 0, top)) return solid(base);
      if (ax < 0.2f && fmod(y, 0.25f) < std::max(0.025f, ph) && y < top) return solid(mixc(base, BG, 0.2f));
      return false;
    }
    case PR_STAIRSUP: {
      // steps rising away to the right, up to the floor above
      float t = (x + 0.5f), step = floor(t * 6) / 6;
      if (t < 0 || t >= 1 || y < 0 || y > step * WALL + WALL / 6) return false;
      bool tread = y > step * WALL + WALL / 6 - std::max(0.04f, ph);
      return solid(tread ? mixc(base, 0xF1EFE8, 0.2f) : mixc(base, BG, 0.25f + 0.25f * (1 - t)));
    }
    case PR_COUNTER: {
      bool belt = n == "conveyor belt";
      if (box(-0.5f, 0.5f, 0.85f, 0.95f)) return solid(belt ? DARK : mixc(base, 0xF1EFE8, 0.2f));
      if (box(-0.5f, 0.5f, 0, 0.85f)) {
        if (belt && y > 0.75f && fmod((x + 1) * 8, 1.0f) < 0.3f) return solid(STEEL);
        if (fabs(x) > 0.48f || y < 0.05f) return solid(mixc(base, BG, 0.35f));
        return solid(base);
      }
      return false;
    }
    case PR_CRATE: {
      float hw, h;
      prop_box(id, n, hw, h);
      bool open = has(n, "open");
      if (n == "floating crate" && y < 0.12f) return put('~', 0x378ADD);
      if (!box(-0.4f, 0.4f, 0, h)) return false;
      if (open && y > h - 0.08f && ax < 0.32f) return solid(DARK);
      float e = std::max(0.05f, pw);
      bool edge = ax > 0.4f - e || y < e || y > h - e;
      bool brace = seg(x, y, -0.4f, 0, 0.4f, h, std::max(0.035f, pw * 0.5f));
      bool slat = fmod(y * 7, 1.0f) < 0.1f;
      return solid(edge || brace ? WOODD : slat ? mixc(WOODL, BG, 0.35f) : WOODL);
    }
  }
  return false;
}


Tile_look classify(Tile* t)
{
  Tile_look L;
  L.kind = T_FLOOR; L.h = 0; L.stops = false; L.rgb = 0x5F5E5A; L.ch = '.';
  L.water = 0; L.indoors = false; L.tree = 0; L.tex = 0;
  L.prop = PR_NONE; L.prop_rgb = 0; L.tprop = false; L.fence = 0; L.frame_only = false;
  L.broken = false;
  if (!t || !t->terrain) return L;
  Terrain* ter = t->terrain;
  const std::string &n = ter->name;
  glyph g = ter->sym;
  L.rgb = n == "machinery" ? 0x5A636B : nc_rgb(g.fg);
  L.ch = (g.symbol > 32 && g.symbol < 127) ? (unsigned char)g.symbol : '.';
  L.indoors = ter->has_flag(TF_INDOORS);
  if (ter->has_flag(TF_WATER)) L.water = has(n, "deep") ? 2 : 1;
// Snakeskin: furniture stands on the floor as a shape of its own, the floor still
// the floor under it
  if (t->furniture.is_real()) {
    std::string fn = t->furniture.get_name();
    int pid = prop_id(fn);
    if (pid != PR_NONE) {
      L.kind = T_PROP; L.prop = pid; L.pname = fn;
      L.prop_rgb = nc_rgb(t->furniture.get_glyph().fg);
      return L;
    }
    int fh = t->furniture.get_height();
    if (fh > 0 && fh <= 100) {                  // something unknown: a box its height
      L.kind = T_WALL;
      L.h = fh / 100.0f * WALL;
      L.rgb = nc_rgb(t->furniture.get_glyph().fg);
      L.tex = 4;
      L.stops = L.h > EYE + 0.1f && t->furniture.move_cost() == 0;
      return L;
    }
  }
  if (L.water) return L;
  if (is_tree_name(n) || n == "cactus") {
    L.kind = T_TREE;
    int mark = marked_tree(n);                  // notes.cpp: struck, a cross, a rag
    if (mark >= 0) L.rgb = 0x639922;
    L.tree = mark >= 0 ? 4 + mark : n == "small tree" ? 1 : n == "dead tree" ? 2 : n == "cactus" ? 3 : 0;
    return L;
  }
  if (n == "tall grass" || n == "underbrush" || n == "hedge" || n == "blueberry bush") {
    L.kind = T_BUSH;
    L.h = n == "hedge" ? 0.7f : n == "tall grass" ? 0.55f : 0.4f;
    return L;
  }
  if (n == "planted soil" || n == "tilled soil") {           // farm.cpp: furrows
    L.ch = '='; L.rgb = 0x7A5530;
    return L;
  }
  if (n == "drying rack" || n == "smoking rack") {          // curing.cpp: what hangs there
    int kind = n == "smoking rack", pieces = 0, cured = 0;
    bool rotten = false;
    for (std::map<Tripoint, Game::Rack, Tripointcomp>::iterator it = GAME.racks.begin();
         it != GAME.racks.end(); it++) {
      if (GAME.map->get_tile(GAME.to_local(it->first)) == t) {
        rack_look(it->first.x, it->first.y, it->first.z, kind, pieces, cured, rotten);
        break;
      }
    }
    L.kind = T_PROP; L.prop = PR_RACK; L.tprop = true; L.prop_rgb = L.rgb;
    L.pname = "rack " + std::to_string(kind) + " " + std::to_string(pieces) + " " +
              std::to_string(cured) + " " + std::to_string(rotten ? 1 : 0);
    return L;
  }
  if (n == "young crop" || n == "growing crop" || n == "ripe crop") {
    int kind = 0;                                            // which crop: find its record
    for (std::map<Tripoint, Game::Crop, Tripointcomp>::iterator it = GAME.crops.begin();
         it != GAME.crops.end(); it++) {
      if (GAME.map->get_tile(GAME.to_local(it->first)) == t) { kind = it->second.kind; break; }
    }
    int s = n == "young crop" ? 1 : n == "growing crop" ? 2 : 3;
    L.kind = T_PROP; L.prop = PR_CROP; L.tprop = true; L.prop_rgb = L.rgb;
    L.pname = "crop " + std::to_string(kind) + " " + std::to_string(s);
    return L;
  }
  if (trap_terrain(n)) {                                     // your traps (traps.cpp)
    bool pit = has(n, "pit") || has(n, "trench");
    if (has(n, "covered")) {                                 // brush and leaves over the hole
      L.ch = '#'; L.rgb = 0x6E6030;
      return L;
    }
    L.kind = T_PROP; L.prop = PR_TRAP; L.pname = n; L.tprop = !pit; L.prop_rgb = L.rgb;
    if (pit) { L.ch = GL_FULL; L.rgb = 0x24190F; }           // the dark of the hole
    return L;
  }
  {
    int pid = prop_id(n);
    if (pid != PR_NONE) {
      L.kind = T_PROP; L.prop = pid; L.pname = n; L.tprop = true;
      L.prop_rgb = L.rgb;
      if (pid == PR_TIMBER || pid == PR_COLUMN) L.stops = false;
      return L;
    }
  }
  bool solid = ter->movecost == 0;
// open doorways and empty window frames: the frame without what used to fill it
  if (n == "open door" || n == "open broken door" || n == "open glass door" || n == "door frame" ||
      n == "window frame") {
    L.kind = T_GLASS; L.frame_only = true; L.h = WALL;
    if (n == "open glass door" || n == "window frame") L.rgb = 0xD3D1C7;
    return L;
  }
  int h = ter->height;
// low things you can climb over (short walls, field fences, railings) still stand up
  if (!solid) {
    if (h < 15 || h > 100 || ter->has_flag(TF_FLOOR)) return L;
  }
  if (h <= 0 || h > 100) h = 100;
  L.h = h / 100.0f * WALL;
  if (has(n, "fence") && n != "stockade fence" || has(n, "railing")) {
    L.kind = T_FENCE;
    L.fence = n == "picket fence" ? 1 : n == "churchyard fence" ? 2 : n == "chain-link fence" ? 3 :
              n == "iron fence" ? 4 : has(n, "railing") ? 5 : 0;
    if (n == "churchyard fence") L.rgb = 0xD3D1C7;
    if (n == "iron fence") L.rgb = 0x444441;
    return L;
  }
  if (has(n, "glass") || n == "window") {
    L.kind = T_GLASS;
    return L;
  }
  L.kind = T_WALL;
  bool structure = has(n, "wall") || has(n, "door") || has(n, "column") || has(n, "palisade") ||
                   has(n, "stockade") || has(n, "rubble");
  if (n == "stockade fence" || n == "log palisade") {
    L.tex = 11;
    L.rgb = n == "stockade fence" ? 0xBA7517 : 0x854F0B;
  }
  else if (has(n, "door") && !has(n, "glass")) { L.tex = 10; L.broken = has(n, "broken"); }
  else if (!structure && (has(n, "shel") || has(n, "rack") || has(n, "bookcase"))) L.tex = 5;
  else if (!structure && L.indoors) L.tex = 4;
  else if (n == "canvas wall") { L.tex = 1; L.rgb = 0xA08E68; }        // Snakeskin: by who built it
  else if (n == "sheet metal wall") { L.tex = 12; L.rgb = 0x909AA0; }
  else if (n == "plaster wall") { L.tex = 13; L.rgb = 0xE4E6E0; }
  else if (n == "concrete wall") { L.tex = 2; L.rgb = 0x868A88; }
  else if (n == "mudbrick wall") { L.tex = 3; L.rgb = 0xC2966A; }
  else if (n == "brick wall") { L.tex = 3; L.rgb = 0xA04A36; }
  else if (has(n, "wood") || has(n, "log") || has(n, "plank") || has(n, "stockade")) L.tex = 1;
  else if (has(n, "packed earth") || has(n, "root-bound") || n == "buried stone" ||
           n == "solid rock" || has(n, "vein") || has(n, "seam") || has(n, "gem pocket") ||
           n == "rock column") {
    L.tex = 6;                                  // Snakeskin: bare earth or rock, not masonry
    if (has(n, "earth")) L.rgb = 0x7A5634;
    else if (n == "buried stone") L.rgb = 0x8A7A68;
    else if (n == "solid rock" || n == "rock column") L.rgb = 0x6E6B64;
  }
  else if (has(n, "stone") || has(n, "rock")) L.tex = 2;
  else if (has(n, "brick") || has(n, "concrete") || has(n, "wall")) L.tex = 3;
  L.stops = L.h > EYE + 0.1f && ter->has_flag(TF_OPAQUE);
  return L;
}

// Snakeskin: things lying on the ground, seen from above where they lie - up to four
// a tile, each at its own spot and angle, shaped by what kind of thing it is.
// lx, ly: where in the tile (0..1); cw: how much ground a cell spans across
bool item_decal(Tile &t, int tx, int ty, float lx, float ly, float cw, unsigned char &ch,
                unsigned int &col)
{
  int n = std::min(4, (int)t.items.size());
  for (int k = 0; k < n; k++) {
    Item &it = t.items[t.items.size() - 1 - k];
    float cx = k == 0 ? 0.5f + (h01(tx, ty, 31) - 0.5f) * 0.2f : 0.22f + h01(tx, ty, 32 + k) * 0.56f;
    float cy = k == 0 ? 0.5f + (h01(tx, ty, 41) - 0.5f) * 0.2f : 0.22f + h01(tx, ty, 42 + k) * 0.56f;
    float a = h01(tx, ty, 50 + k) * 3.14159265f, ca = cos(a), sa = sin(a);
    float dx = lx - cx, dy = ly - cy;
    const std::string &kname = it.get_type() ? it.get_type()->name : std::string();
    if (kname == "corpse" || kname == "rotting body" || kname == "skeleton") {     // Snakeskin: someone lying there
      Monster_type* mt = it.get_corpse();
      std::string who = mt ? mt->name : "", gen = mt && mt->genus ? mt->genus->name : "people";
      bool man = gen == "people" || gen == "bandits" || gen == "zombies" || who == "drowned";
      bool bones = kname == "skeleton", rotten = kname == "rotting body" || gen == "zombies" || who == "drowned";
      float big = has(who, "rat") || has(who, "rabbit") ? 1.9f : 1.0f;
      float bu = (dx * ca + dy * sa) * big, bv = (-dx * sa + dy * ca) * big, lw = std::max(bones ? 0.02f : 0.04f, cw * 0.5f);
      unsigned int cloth = mt ? nc_rgb(mt->sym.fg) : 0x6A5A48, skin = rotten ? 0x7C8A5A : 0xC99A72;
      if (cloth == 0x2C2C2A) cloth = 0x5F5E5A;
      if (bones) cloth = skin = 0xD8D2BC;
      if (el(bu, bv, -0.36f, 0, 0.08f, 0.075f)) { ch = GL_FULL; col = man || bones ? skin : cloth; return true; }
      bool trunk = bones ? (fabs(bv) < lw && bu > -0.3f && bu < 0.1f) ||
                           (fabs(bv) < 0.1f && bu > -0.24f && bu < 0.06f && fmod(bu * 14 + 9, 1.0f) < 0.45f)
                         : el(bu, bv, -0.1f, 0, 0.2f, man ? 0.12f : 0.14f);
      bool legs = bu > 0.04f && bu < (man || bones ? 0.44f : 0.24f) && fabs(fabs(bv) - 0.03f - bu * 0.16f) < lw;
      bool arms = bu > -0.24f && bu < 0.04f && fabs(fabs(bv) - 0.14f - (bu + 0.24f) * 0.25f) < lw * 0.8f;
      if (trunk || legs || arms) {
        ch = GL_FULL;
        col = arms && man ? skin : legs ? mixc(cloth, BG, 0.35f) : cloth;
        return true;
      }
      if (!bones && el(bu, bv, 0, 0.05f, 0.36f, 0.24f) && h01((int)(bu * 40), (int)(bv * 40), 3) < 0.8f) {
        ch = GL_MED; col = rotten ? 0x4A2018 : 0x8E1C16;
        return true;
      }
      continue;
    }
    if (fabs(dx) > 0.3f || fabs(dy) > 0.3f) continue;
    float u = (dx * ca + dy * sa) / 1.3f, v = (-dx * sa + dy * ca) / 1.3f;   // a little larger than life
    float tw = std::max(0.025f, cw * 0.5f);        // never thinner than a cell
    glyph g = it.top_glyph();
    unsigned int c = nc_rgb(g.fg);
    if (c == 0x2C2C2A) c = 0x5F5E5A;                // black things still show on dark ground
    bool in = false, dark = false;
    const std::string &iname = it.get_type() ? it.get_type()->name : std::string();
    if (has(iname, "diesel can") || has(iname, "water tank")) {   // a can: square body, handle, spout
      in = (fabs(u) < 0.1f && v > -0.09f && v < 0.13f) ||
           (fabs(u) < 0.07f && v > -0.15f && v < -0.15f + tw) ||
           (fabs(fabs(u) - 0.06f) < tw * 0.5f && v > -0.15f && v < -0.09f);
      dark = v < -0.09f || fabs(v - 0.02f) < tw * 0.5f;      // the handle, a pressed seam
    } else switch (g.symbol) {
      case ')': case '/': case '\\': case '|': case '(':     // tools, blades, poles: long and thin
        in = fabs(u) < 0.17f && fabs(v) < tw;
        dark = u < -0.06f;
        break;
      case '%':                                    // food: a lump
        in = el(u, v, 0, 0, 0.09f, 0.07f);
        dark = v > 0.03f;
        break;
      case '!':                                    // a bottle on its side
        in = el(u, v, 0.03f, 0, 0.065f, std::max(0.045f, tw)) || (u < -0.02f && u > -0.11f && fabs(v) < tw * 0.8f);
        dark = u < -0.04f;
        break;
      case '[': case ']':                          // clothes: a heap of cloth
        in = fabs(u) < 0.14f && fabs(v) < 0.1f + 0.02f * sin(u * 40);
        dark = fmod(u * 12 + 5, 1.0f) < 0.2f;
        break;
      case '?': case '"': case '_':                // paper, a book
        in = fabs(u) < 0.08f && fabs(v) < 0.06f;
        dark = fabs(u) < tw * 0.4f;
        break;
      case '*': case 'o': case '0': case ',':      // stones, ore, small round things
        in = el(u, v, 0, 0, 0.06f, 0.06f);
        dark = u + v > 0.03f;
        break;
      case '&':                                    // rope, wire: a coil
        in = el(u, v, 0, 0, 0.11f, 0.11f) && !el(u, v, 0, 0, 0.06f, 0.06f);
        break;
      default:                                     // a box, a bundle
        in = fabs(u) < 0.08f && fabs(v) < 0.08f;
        dark = fabs(u) > 0.08f - tw || fabs(v) > 0.08f - tw;
        break;
    }
    if (!in) continue;
    ch = GL_FULL;
    col = dark ? mixc(c, BG, 0.35f) : c;
    return true;
  }
  return false;
}

} // namespace

// ---- Rendering --------------------------------------------------------------
Photo Game::render_photo(float yaw, int pitch)
{
  Photo ph;
  ph.w = PW;
  ph.h = PH;
  std::vector<Cell> g(PW * PH);
  for (int i = 0; i < PW * PH; i++) {
    g[i].ch = ' '; g[i].fg = BG; g[i].bg = BG; g[i].d = INF; g[i].gd = INF; g[i].sky = true;
    g[i].part = false; g[i].uch = ' '; g[i].ufg = BG; g[i].spr = false;
  }
#define CELL(r, c) g[(r) * PW + (c)]

// Which way: the helm's heading, else the way you last moved
  float fx = face_dx, fy = face_dy;
  if (aboard && at_helm && boat.exists) { fx = boat.headx; fy = boat.heady; }
  if (fx == 0 && fy == 0) fy = -1;
  float fl = sqrt(fx * fx + fy * fy);
  fx /= fl; fy /= fl;
  if (yaw != 0) {                    // Snakeskin: turned in the viewfinder (degrees, clockwise)
    float a = yaw * 3.14159265f / 180.0f, ca = cos(a), sa = sin(a);
    float nx = fx * ca - fy * sa, ny = fx * sa + fy * ca;
    fx = nx; fy = ny;
  }
  float plx = -fy * FOV, ply = fx * FOV;
  float face_deg = atan2(fx, -fy) * 180.0f / 3.14159265f;
  float camx = player->pos.x + 0.5f, camy = player->pos.y + 0.5f;
  int z = player->pos.z;
  const int MAPW = SUBMAP_SIZE * MAP_SIZE;

// Light and weather
  float dl = time.daylight();
  int wx = weather_now();
  bool w_clear = wx == WEATHER_CLEAR, w_cloudy = wx == WEATHER_CLOUDY;
  bool w_fog = wx == WEATHER_FOG || wx == WEATHER_BLIZZARD;
  bool w_rain = wx == WEATHER_DRIZZLE || wx == WEATHER_RAIN || wx == WEATHER_THUNDER;
  bool w_snow = wx == WEATHER_SNOW || wx == WEATHER_BLIZZARD;
  bool overcast = w_rain || w_snow;
  float rain_dens = wx == WEATHER_DRIZZLE ? 0.035f : wx == WEATHER_THUNDER ? 0.1f : 0.07f;
  float snow_dens = wx == WEATHER_BLIZZARD ? 0.12f : 0.06f;
  bool night = dl < 0.25f;
  float dusk = clampf(1.0f - fabs(dl - 0.45f) / 0.3f, 0, 1);
  if (time.get_hour() < 12) dusk *= 0.6f;
  Tile* here = map->get_tile(player->pos);
  bool inside = under_roof(player->pos);
  std::vector<char> roofs;           // which squares have a roof, worked out as they're looked at
  bool flash = night;
// Snakeskin: below ground there's no sky, no weather and no daylight - the flash
// lights what's near and rock or earth hangs overhead
  bool under = z < 0;
  if (under) {
    flash = night = true;
    w_clear = w_cloudy = w_fog = w_rain = w_snow = overcast = false;
    dusk = 0;
    inside = true;
  }
  bool winter = time.get_season() == SEASON_WINTER;
  int seed = time.get_turn();
  float V = std::max(3, std::min(22, get_light_level()));
  if (w_fog) V = std::min(V, 4.5f);
  float room_V = std::max(3, std::min(22, light_no_weather()));      // indoors the fog stays outside

// Creatures and trees in view, and the subject to frame
  std::vector<Sprite> sprites;
  float best_d = INF;
  Look focus;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (!e || e == player || e->pos.z != z || e->dead) continue;
    float sx = e->pos.x + 0.5f - camx, sy = e->pos.y + 0.5f - camy;
    if (fabs(sx) > 24 || fabs(sy) > 24) continue;
    float dist = sqrt(sx * sx + sy * sy);
    if (dist > (flash ? std::max(V, FLASH_REACH) : V) + 0.5f && (dist > lit_range() || light_at(e->pos) < 40)) continue;
    Sprite s;
    s.x = e->pos.x + 0.5f; s.y = e->pos.y + 0.5f; s.kind = 0;
    s.look = look_for(*this, e);
    s.id = e->uid;
    s.tree = 0; s.leaf = 0; s.prop = PR_NONE;
    sprites.push_back(s);
    float inv = 1.0f / (plx * fy - fx * ply);
    float tx = inv * (fy * sx - fx * sy), ty = inv * (-ply * sx + plx * sy);
    if (ty > 0.3f && fabs(tx / ty) < 0.3f && ty < best_d) {
      best_d = ty;
      focus = s.look;
    }
  }
// Snakeskin: so does a low prop straight ahead (a headstone, a stump, a stool)
  for (float st = 0.6f; st < 8; st += 0.25f) {
    int tx = (int)floor(camx + fx * st), ty = (int)floor(camy + fy * st);
    Tile_look tl = classify(map->get_tile(tx, ty, z));
    if (tl.stops || tl.kind == T_WALL || tl.kind == T_GLASS || tl.kind == T_FENCE) break;
    if (tl.kind != T_PROP) continue;
    float hw, h;
    prop_box(tl.prop, tl.pname, hw, h);
    float d = (tx + 0.5f - camx) * fx + (ty + 0.5f - camy) * fy;
    if (h < 0.9f && d > 0.3f && d < best_d) { best_d = d; focus.h = h; }
    break;
  }
  int hz = PH / 2, tilt = 0;
  if (pitch != 0) {                  // tilted in the viewfinder: up shows sky, down the ground
    hz = std::max(2, std::min(PH - 3, PH / 2 + pitch));
    tilt = PH / 2 - hz;
  } else if (best_d < INF && focus.h < 0.9f && hz + KP * EYE / best_d > PH - 1) {
    hz = std::max(2, (int)floor(PH - 1.5f - KP * EYE / best_d + 0.5f));
    tilt = PH / 2 - hz;
  }

// The sky: dots thickening and paling toward the horizon
  unsigned int sk0, sk1;
  float dn0, dn1;
  if (w_fog)            { sk0 = 0xB4B2A9; sk1 = 0xF1EFE8; dn0 = 0.85f; dn1 = 1; }
  else if (w_snow)      { sk0 = 0x888780; sk1 = 0xF1EFE8; dn0 = 0.65f; dn1 = 1; }
  else if (w_rain)      { sk0 = 0x444441; sk1 = 0x888780; dn0 = 0.65f; dn1 = 1; }
  else if (w_cloudy)    { sk0 = 0x5F5E5A; sk1 = 0xD3D1C7; dn0 = 0.6f; dn1 = 1; }
  else                  { sk0 = 0x378ADD; sk1 = 0xB5D4F4; dn0 = 0.6f; dn1 = 1; }
  sk0 = mixc(sk0, 0x534AB7, dusk * (w_clear ? 0.85f : 0.45f));
  sk1 = mixc(sk1, 0xF0997B, dusk * (w_clear ? 0.85f : 0.45f));
  float nf = clampf((0.45f - dl) / 0.35f, 0, 1);
  sk0 = mixc(sk0, mixc(sk0, 0x042C53, 0.85f), nf);
  sk1 = mixc(sk1, mixc(sk1, 0x185FA5, 0.7f), nf);
  dn0 *= 1 - 0.45f * nf; dn1 *= 1 - 0.3f * nf;
  unsigned int haze = sk1;
  float colbear[PW];
  for (int c = 0; c < PW; c++) {
    colbear[c] = face_deg + atan((2.0f * c / PW - 1) * FOV) * 180.0f / 3.14159265f;
  }
  for (int r = 0; r < hz; r++) {
    for (int c = 0; c < PW; c++) {
      float t = (r + tilt) / (float)(PH / 2 - 1);
      int bc = (int)floor(colbear[c] / 0.75f);
      float v = h01(r + tilt, bc, 5), v2 = h01(r + tilt, bc, 6);
      // the dots stay as they are; behind them the sky's own colour, dimmed
      CELL(r, c).bg = mixc(BG, mixc(sk0, sk1, t), (w_fog ? 0.42f : 0.26f) + 0.16f * t);
      if (v >= dn0 + (dn1 - dn0) * t) continue;
      unsigned char ch;
      if (w_fog) ch = v2 < 0.4f ? ':' : GL_DOT;
      else if (t < 0.35f) ch = v2 < 0.75f ? GL_DOT : '.';
      else if (t < 0.75f) ch = v2 < 0.45f ? GL_DOT : v2 < 0.85f ? '.' : '-';
      else ch = v2 < 0.35f ? '-' : v2 < 0.6f ? '.' : v2 < 0.8f ? '~' : GL_DOT;
      CELL(r, c).ch = ch;
      CELL(r, c).fg = mixc(mixc(sk0, sk1, t), BG, v2 * 0.25f);
    }
  }
  {                             // past where the ground cast reaches: haze down to the horizon
    for (int r = hz; r < PH; r++) {
      for (int c = 0; c < PW; c++) {
        CELL(r, c).bg = mixc(BG, sk1, (w_fog ? 0.42f : 0.3f) * std::max(0.0f, 1 - (r - hz) / 3.0f));
      }
    }
  }
  struct Local {
    static int col_of(float bear, float face) {
      float rel = fmod(bear - face + 540.0f, 360.0f) - 180.0f;
      if (fabs(rel) > 62) return -999;
      return (int)floor(PW / 2.0f * (1 + tan(rel * 3.14159265f / 180.0f) / FOV) + 0.5f);
    }
  };
#define SKYPUT(r, c, chv, col) do { int rr = (r), cc = (c); \
    if (rr >= 0 && rr < hz && cc >= 0 && cc < PW && CELL(rr, cc).sky) { \
      CELL(rr, cc).ch = (chv); CELL(rr, cc).fg = (col); } } while (0)
  // stamp ASCII art into the sky at a compass bearing; fill: inside the outline
  auto stamp = [&](float bear, int row, const char* const* art, int rows,
                   unsigned int col, unsigned char fillch, unsigned int fillcol) {
    row -= tilt;
    int c0 = Local::col_of(bear, face_deg);
    if (c0 == -999) return;
    int w = strlen(art[0]);
    int left = c0 - w / 2;
    for (int i = 0; i < rows; i++) {
      const char* line = art[i];
      int n = strlen(line), a = -1, b = -1;
      for (int j = 0; j < n; j++) if (line[j] != ' ') { if (a < 0) a = j; b = j; }
      for (int j = 0; j < n; j++) {
        if (line[j] != ' ') SKYPUT(row + i, left + j, (unsigned char)line[j], col);
        else if (fillch && j > a && j < b) SKYPUT(row + i, left + j, fillch, fillcol);
      }
    }
  };
  if (night && (w_clear || w_cloudy)) {
    for (int r = 0; r < hz - 2; r++) {
      for (int c = 0; c < PW; c++) {
        float v = h01(r + tilt, floor(colbear[c] / 0.75f), 1);
        if (v < 0.045f) SKYPUT(r, c, v < 0.01f ? '*' : '+', v < 0.01f ? 0xF1EFE8 : 0xB4B2A9);
      }
    }
  }
// Land on the horizon: islands and the mainland off the world map
  if (!w_fog && worldmap) {
    Point wt = player_world_tile();
    unsigned int hc = night ? 0x185FA5 : mixc(0x5F5E5A, haze, 0.35f);
    unsigned int hc2 = mixc(hc, BG, 0.35f);
    std::vector<float> hh(PW, 0);
    for (int c = 0; c < PW; c++) {
      float b = colbear[c] * 3.14159265f / 180.0f;
      float dxw = sin(b), dyw = -cos(b);
      for (int k = 2; k <= 14; k++) {
        int x = (int)floor(wt.x + 0.5f + dxw * k), y = (int)floor(wt.y + 0.5f + dyw * k);
        if (x < 0 || y < 0 || x >= WORLDMAP_SIZE || y >= WORLDMAP_SIZE) break;
        if (worldmap->get_island_id(x, y) >= 0) {
          float rows = KP * 4.5f / (k * 25.0f) * 6.0f + 0.6f * h01(x, y, 4);
          hh[c] = std::max(hh[c], rows);
          break;
        }
      }
    }
    for (int c = 0; c < PW; c++) {
      if (hh[c] < 0.5f) continue;
      int top = hz - (int)floor(hh[c] + 0.5f);
      float hl = c > 0 ? hh[c - 1] : hh[c], hr = c < PW - 1 ? hh[c + 1] : hh[c];
      for (int r = std::max(0, top); r < hz; r++) {
        unsigned char ch = r == top ? (hr > hh[c] + 0.3f ? '/' : hl > hh[c] + 0.3f ? '\\' :
                                       hh[c] > 2.2f ? '^' : '_')
                                    : (h01(r, c, 8) < 0.5f ? ':' : '.');
        SKYPUT(r, c, ch, r == top ? hc : hc2);
      }
    }
  }
// Sun and moon, by the clock
  int minute = time.get_hour() * 60 + time.get_minute();
  int sr = time.sunrise_minute(), ss = time.sunset_minute();
  if (w_clear || w_cloudy) {
    if (minute > sr && minute < ss) {
      float f = (float)(minute - sr) / (ss - sr);
      float az = 90 + 180 * f, el = sin(f * 3.14159265f);
      int row = (int)(hz + tilt - 3 - el * (PH / 2 - 5));
      if (el > 0.25f) {
        const char* sun[] = { "\\  |  /", " .-.-. ", "-( O )-", " '-.-' ", "/  |  \\" };
        stamp(az, row - 2, sun, 5, 0xFAC775, '%', 0xFAEEDA);
      } else {
        const char* sun[] = { " .---. ", "(     )" };
        stamp(az, row, sun, 2, 0xEF9F27, ':', 0xFAC775);
      }
    } else {
      Moon_phase mp = time.get_moon_phase();
      int span = 1440 - (ss - sr);
      int since = minute >= ss ? minute - ss : minute + 1440 - ss;
      float f = (float)since / span;
      float az = 90 + 180 * f, el = sin(f * 3.14159265f);
      int row = (int)(hz + tilt - 3 - el * (PH / 2 - 5));
      if (mp == MOON_FULL) { const char* m[] = { " .-. ", "(   )", " '-' " }; stamp(az, row, m, 3, 0xF1EFE8, ':', 0xD3D1C7); }
      else if (mp == MOON_WAXING) { const char* m[] = { "-.  ", "  ) ", "-'  " }; stamp(az, row, m, 3, 0xF1EFE8, 0, 0); }
      else if (mp == MOON_WANING) { const char* m[] = { "  .-", " (  ", "  '-" }; stamp(az, row, m, 3, 0xF1EFE8, 0, 0); }
    }
  }
// Gulls by day, clouds by the weather
  if ((w_clear || w_cloudy) && !night) {
    for (int i = 0; i < 6; i++) {
      float b = h01(i, seed / 600, 11) * 360;
      const char* gull[] = { h01(i, 2, 3) < 0.5f ? "v" : "~v~" };
      stamp(b, 2 + (int)(h01(i, 3, 4) * 5), gull, 1, 0xD3D1C7, 0, 0);
    }
  }
  // Clouds, each grown from overlapping puffs; the outline comes from its own edges
  unsigned int cl = night ? 0x5F5E5A : mixc(0xF1EFE8, 0xF5C4B3, dusk);
  int day = time.get_day();
  float drift = minute * 0.08f;
  // kind 0 cumulus (puffs on a flat base), 1 stratus (a long thin streak), 2 bank (wide and deep)
  auto cloud = [&](float bear, int row, int w, int h, int kind, float sd, unsigned int col,
                   unsigned char fill, float dens) {
    int c0 = Local::col_of(bear, face_deg);
    if (c0 == -999) return;
    row -= tilt;
    int left = c0 - w / 2;
    float px[6], py[6], rx[6], ry[6];
    int np = kind == 1 ? 0 : 2 + (int)(h01(sd, 1, 31) * 4);
    for (int p = 0; p < np; p++) {
      px[p] = w * (0.12f + 0.76f * h01(sd, p, 32));
      rx[p] = w * (0.12f + 0.16f * h01(sd, p, 33)) + 1.0f;
      ry[p] = h * (0.45f + 0.6f * h01(sd, p, 34));
      py[p] = h - ry[p] * (0.55f + 0.3f * h01(sd, p, 35));
    }
    auto inside = [&](int x, int y) -> bool {
      if (x < 0 || x >= w || y < 0 || y >= h) return false;
      float fx = x + 0.5f, fy = y + 0.5f;
      if (kind == 1) {                       // a streak, ragged at its ends and along its edge
        float a = w * 0.08f * (1 + 2 * h01(sd, y, 36)), b = w * (1 - 0.08f * (1 + 2 * h01(sd, y, 37)));
        return fx > a && fx < b && !(y == 0 && h01(sd, x / 3, 38) < 0.3f);
      }
      float bx = (fx - w * 0.5f) / (w * 0.47f), by = (fy - h) / (h * 0.5f);
      if (bx * bx + by * by < 1) return true;            // the base
      for (int p = 0; p < np; p++) {
        float a = (fx - px[p]) / rx[p], b = (fy - py[p]) / ry[p];
        if (a * a + b * b < 1) return true;
      }
      return false;
    };
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        if (!inside(x, y)) continue;
        bool up = inside(x, y - 1), dn = inside(x, y + 1), lf = inside(x - 1, y), rt = inside(x + 1, y);
        float shade = (float)y / std::max(1, h - 1);            // lit on top, darker underneath
        unsigned int ec = mixc(col, BG, 0.05f + 0.3f * shade);
        unsigned int ic = mixc(col, BG, 0.25f + 0.35f * shade);
        float v = h01(sd + x, y, 39);
        unsigned char ch;
        unsigned int ccol = ec;
        if (!up) {
          if (!lf || !rt) ch = '.';
          else if (kind == 1) ch = v < 0.6f ? '-' : '~';
          else ch = v < 0.55f ? '-' : (v < 0.8f ? '.' : '\'');
          ccol = mixc(col, 0xFFFFFF, night ? 0 : 0.15f);
        }
        else if (!lf) ch = !dn ? '(' : (v < 0.7f ? '(' : '/');
        else if (!rt) ch = !dn ? ')' : (v < 0.7f ? ')' : '\\');
        else if (!dn) ch = kind == 1 ? '-' : (v < 0.75f ? '_' : '.');
        else {
          ccol = ic;
          ch = v < dens ? fill : (v < dens + 0.15f ? '.' : ' ');
        }
        SKYPUT(row + y, left + x, ch, ccol);
      }
    }
  };
  if (w_clear || w_cloudy) {
    int n = w_clear ? 14 : 30;
    unsigned int col = w_cloudy ? mixc(cl, 0x888780, 0.3f) : cl;
    for (int i = 0; i < n; i++) {
      float sd = i * 7.13f + day * 3.7f;
      float b = (i + h01(i, day, 21)) * 360.0f / n + h01(day, 5, 20) * 360 + drift;
      int row = (int)(h01(i, day, 23) * (hz + tilt - 4));
      float nearf = 1 - 0.55f * row / std::max(1, hz + tilt);   // lower in the sky: further off
      float kr = h01(i, day, 22);
      int kind = kr < 0.25f ? 1 : (kr < (w_cloudy ? 0.65f : 0.85f) ? 0 : 2);
      int w = (int)((kind == 1 ? 14 + 22 * h01(i, day, 24) : kind == 2 ? 20 + 18 * h01(i, day, 24)
                                                                  : 7 + 14 * h01(i, day, 24)) * nearf);
      int h = kind == 1 ? 1 + (h01(i, day, 25) < 0.4f) : (int)((kind == 2 ? 4 + 3 * h01(i, day, 25)
                                                                          : 2 + 2.5f * h01(i, day, 25)) * nearf);
      h = std::max(1, h);
      unsigned char fill = h01(i, day, 26) < 0.5f ? ':' : '%';
      cloud(b, row, std::max(4, w), h, kind, sd, col, fill, 0.45f + 0.4f * h01(i, day, 27));
    }
  }
  if (overcast) {
    // overcast: pale rims over dark bellies, so the banks stand out from the grey
    unsigned int c1 = night ? 0x5F5E5A : w_snow ? 0xF1EFE8 : 0xD3D1C7;
    for (int k = 0; k < 40; k++) {
      float sd = k * 5.31f + day * 2.9f;
      float b = (k + 0.9f * h01(k, day, 41)) * 9.0f + h01(day, 6, 20) * 360 + drift;
      int row = (int)(h01(k, day, 42) * (hz + tilt - 2)) - 1;
      float nearf = 1 - 0.5f * std::max(0, row) / std::max(1, hz + tilt);
      int kind = h01(k, day, 43) < 0.35f ? 1 : 2;
      int w = (int)((kind == 1 ? 18 + 24 * h01(k, day, 44) : 22 + 24 * h01(k, day, 44)) * nearf);
      int h = kind == 1 ? 1 + (h01(k, day, 45) < 0.5f) : std::max(2, (int)((3 + 4 * h01(k, day, 45)) * nearf));
      unsigned int col = mixc(c1, BG, 0.05f + 0.2f * h01(k, day, 46));
      cloud(b, row, w, h, kind, sd, col, h01(k, day, 47) < 0.6f ? '%' : ':', 0.55f + 0.35f * h01(k, day, 48));
    }
  }
  if (wx == WEATHER_THUNDER && h01(seed, 1, 2) < 0.35f) {
    int c = 10 + (int)(h01(seed, 2, 3) * (PW - 20));
    for (int r = 0; r < hz; r++) {
      SKYPUT(r, c, r % 3 == 2 ? '/' : '\\', 0xFAEEDA);
      if (r % 3 == 2) c--;
    }
  }

// Walls, fences, glass: raycast per column; the ground cast below
  Cloth cloth;                       // whose colours the banners here fly
  cloth.have = false;
  if (worldmap) {
    int fac = faction_at(player->pos);
    if (fac >= 0 && fac < (int)worldmap->history.factions.size()) {
      faction_banner_design(worldmap->history, fac, cloth.field, cloth.motif);
      cloth.have = true;
    }
  }
  std::vector<float> zbuf(PW, INF);
  struct Slab { float d; float h; Tile_look tl; int side; float u; };
  for (int c = 0; c < PW; c++) {
    float cx = 2.0f * c / PW - 1;
    float rx = fx + plx * cx, ry = fy + ply * cx;
    int mx = (int)floor(camx), my = (int)floor(camy);
    float ddx = rx == 0 ? 1e9f : fabs(1 / rx), ddy = ry == 0 ? 1e9f : fabs(1 / ry);
    int sx, sy;
    float sdx, sdy;
    if (rx < 0) { sx = -1; sdx = (camx - mx) * ddx; } else { sx = 1; sdx = (mx + 1 - camx) * ddx; }
    if (ry < 0) { sy = -1; sdy = (camy - my) * ddy; } else { sy = 1; sdy = (my + 1 - camy) * ddy; }
    std::vector<Slab> slabs;
    float stop_d = 30;
    int glass_x = -999, glass_y = -999;
    for (int i = 0; i < 60; i++) {
      int side;
      float d;
      if (sdx < sdy) { d = sdx; sdx += ddx; mx += sx; side = 0; }
      else { d = sdy; sdy += ddy; my += sy; side = 1; }
      if (d > 26) break;
      if (mx < 0 || my < 0 || mx >= MAPW || my >= MAPW) { stop_d = d; break; }
      Tripoint tp(mx, my, z);
      Tile* t = map->get_tile(tp);
      Tile_look tl = classify(t);
      bool own_hull = aboard && boat.exists && boat_occupies(tp);
      int ship = ship_covering(tp);
      if (!own_hull && (ship >= 0 && ship != on_ship) && tl.kind == T_FLOOR) {
        tl.kind = T_WALL; tl.h = ship_swamped(ships[ship]) ? 0.22f : 0.45f; tl.rgb = 0x854F0B; tl.stops = false;
        const Ship_info &gs = ships[ship];
        Tripoint gc = ship_local(gs);
        if (gs.cannon && !gs.stripped && mx == gc.x + gs.hx * 2 && my == gc.y + gs.hy * 2) {
          bool dup = false;
          for (int k = 0; k < sprites.size(); k++) dup = dup || (sprites[k].kind == 3 && sprites[k].prop == PR_DECKGUN);
          if (!dup && d < 22) {
            Sprite s;
            s.x = mx + 0.5f; s.y = my + 0.5f; s.kind = 3; s.tree = 0;
            s.prop = PR_DECKGUN; s.pname = "deck cannon"; s.leaf = 0x5A5E66;
            s.id = mx * 7919 + my;
            sprites.push_back(s);
          }
        }
      } else if (!aboard && boat.exists && boat_occupies(tp) && tl.kind == T_FLOOR) {
        tl.kind = T_WALL; tl.h = 0.45f; tl.rgb = 0xBA7517; tl.stops = false;
      }
      if (tl.kind == T_TREE) {
        bool dup = false;
        for (int k = 0; k < sprites.size(); k++) {
          if (sprites[k].kind == 1 && (int)sprites[k].x == mx && (int)sprites[k].y == my) dup = true;
        }
        if (!dup && d < 22) {
          Sprite s;
          s.x = mx + 0.5f; s.y = my + 0.5f; s.kind = 1; s.tree = tl.tree;
          s.leaf = (t && t->terrain) ? nc_rgb(t->terrain->sym.fg) : 0x97C459;
          if (s.leaf == 0x639922 || s.tree == 5) s.leaf = 0x97C459;
          if (s.tree == 6) s.leaf = 0x5E9440;       // a pine, whatever colour its glyph
          s.id = mx * 7919 + my;
          s.prop = PR_NONE;
          sprites.push_back(s);
        }
        continue;
      }
      if (tl.kind == T_PROP) {
        bool dup = false;
        for (int k = 0; k < sprites.size(); k++) {
          if (sprites[k].kind == 3 && (int)sprites[k].x == mx && (int)sprites[k].y == my) dup = true;
        }
        if (!dup && d < 22) {
          Sprite s;
          s.x = mx + 0.5f; s.y = my + 0.5f; s.kind = 3; s.tree = 0;
          s.prop = tl.prop; s.pname = tl.pname; s.leaf = tl.prop_rgb;
          if (s.prop == PR_LAMP || s.prop == PR_OILLAMP) s.leaf = lamps_on.count(to_absolute(Tripoint(mx, my, z)));     // burning?
          s.id = mx * 7919 + my;
          sprites.push_back(s);
        }
        continue;
      }
      if (tl.kind == T_FLOOR) continue;
      // through a window at an angle the ray runs on along the wall it sits in; the wall is
      // thin, so the tiles beside the window aren't in the way of looking into the room
      if (tl.kind == T_WALL && glass_x != -999 && abs(mx - glass_x) + abs(my - glass_y) == 1) {
        glass_x = -999;
        continue;
      }
      if (tl.kind == T_GLASS) { glass_x = mx; glass_y = my; }
      float u = side == 0 ? camy + d * ry : camx + d * rx;
      u -= floor(u);
      Slab sl = { d, tl.h, tl, side, u };
      slabs.push_back(sl);
      if (c == PHOTO_DEBUG_COL && t && t->terrain) {
        script_note("ray " + std::to_string(c) + ": " + t->terrain->name + " d " +
                    std::to_string(d) + " kind " + std::to_string(tl.kind) + " tex " +
                    std::to_string(tl.tex) + " h " + std::to_string(tl.h) + " at " +
                    std::to_string(mx - player->pos.x) + "," + std::to_string(my - player->pos.y));
      }
      if (tl.stops) { stop_d = d; zbuf[c] = d; break; }
    }
  // the ground, out to the first thing that stops the eye
    for (int r = hz; r < PH; r++) {
      float rd = KP * EYE / (r - hz + 0.5f);
      if (rd > stop_d) continue;
      float wxp = camx + rd * rx, wyp = camy + rd * ry;
      int tx = (int)floor(wxp), ty = (int)floor(wyp);
      if (tx < 0 || ty < 0 || tx >= MAPW || ty >= MAPW) continue;
      Tripoint tp(tx, ty, z);
      Tile* t = map->get_tile(tp);
      bool dropped = false;
      if (z > 0 && t && t->terrain && t->terrain->has_flag(TF_OPEN_SPACE)) {
// Snakeskin: past the edge of the floor, the level below - a storey further down
        rd = KP * (EYE + WALL) / (r - hz + 0.5f);
        wxp = camx + rd * rx; wyp = camy + rd * ry;
        tx = (int)floor(wxp); ty = (int)floor(wyp);
        if (tx < 0 || ty < 0 || tx >= MAPW || ty >= MAPW) continue;
        tp = Tripoint(tx, ty, z - 1);
        t = map->get_tile(tp);
        dropped = true;
      }
      Tile* it_tile = dropped ? NULL : t;     // what lies here, drawn on the ground below
      Tile_look tl = classify(t);
      if (tl.kind == T_PROP) {
        if (tl.prop == PR_CROP) {       // a crop stands in its own furrows
          tl.ch = '='; tl.rgb = 0x7A5530;
        } else if (tl.tprop) {          // the ground round a headstone or a banner: its neighbours'
          bool found = false;
          for (int k = 0; k < 4 && !found; k++) {
            Tile* t2 = map->get_tile(tx + (k == 0) - (k == 1), ty + (k == 2) - (k == 3), tp.z);
            Tile_look l2 = classify(t2);
            if (l2.kind == T_FLOOR && t2 && t2->terrain) { t = t2; tl = l2; found = true; }
          }
          if (!found) { tl.ch = '.'; tl.rgb = 0x5F5E5A; }
        }
        tl.kind = T_FLOOR;
      }
      bool distant = rd > 9;
      unsigned char ch = tl.ch;
      unsigned int col = tl.rgb;
      std::string nm = (t && t->terrain) ? t->terrain->name : "";
      bool deck = boat.exists && boat_occupies(tp);
      if (!deck && ship_covering(tp) >= 0) deck = true;
      if (deck) {
        ch = distant ? '=' : '#'; col = 0xBA7517;
      } else if (tl.water) {
        int w = ((int)floor(wxp * 2) + (int)floor(wyp * 3)) % 5;
        if (w < 0) w += 5;
        if (tl.water == 2) { ch = distant ? '-' : '~'; col = w == 0 ? 0x85B7EB : (distant ? 0x185FA5 : 0x378ADD); }
        else { ch = w == 0 ? '.' : '~'; col = w == 0 ? 0xB5D4F4 : 0x85B7EB; }
        if (w_rain && !distant && h01(r, c, 9) < 0.12f) { ch = 'o'; col = 0x85B7EB; }
      } else if (has(nm, "grass") || nm == "grave plot" || nm == "wildflowers" ||
                 nm == "bluebells" || nm == "heather") {
        int w = (((int)floor(wxp * 3)) * 7 + (int)floor(wyp * 3)) % 4;
        if (w < 0) w += 4;
        ch = distant ? '.' : (w == 0 ? '"' : ',');
        if (w == 0) col = mixc(col, 0xF1EFE8, 0.25f);
        if ((nm == "wildflowers" || nm == "bluebells") && w == 1 && !distant) ch = '*';
      } else if (has(nm, "sand")) {
        ch = distant ? '.' : ':';
      } else if (nm == "wooden pier") {
        ch = distant ? '=' : '#';
      } else if (has(nm, "floor") || has(nm, "pavement") || has(nm, "path")) {
        ch = (((int)floor(wxp * 2) + (int)floor(wyp)) % 3) ? '_' : '.';
      } else if (tl.kind != T_FLOOR) {
        ch = '.';
      }
      if ((has(nm, "pit") || has(nm, "trench")) && !has(nm, "covered") && trap_terrain(nm)) {
        float fx = fabs(wxp - tx - 0.5f), fy = fabs(wyp - ty - 0.5f);   // traps.cpp: an open pit
        if (std::max(fx, fy) > 0.38f) { ch = distant ? '.' : ':'; col = 0x7A5634; }
        else { ch = std::max(fx, fy) > 0.3f ? GL_MED : GL_FULL; col = 0x24190F; }
      }
      if (it_tile && !it_tile->items.empty() && !tl.water && rd < 14) {
        unsigned char ich;
        unsigned int icol;
        if (item_decal(*it_tile, tx, ty, wxp - tx, wyp - ty, 2 * FOV * rd / PW, ich, icol)) {
          ch = ich; col = icol;
        }
      }
      if (t && t->field.is_valid() && t->field.type && has(t->field.type->name, "fire")) {
        ch = h01(r, c, 3) < 0.5f ? '^' : '*';
        col = h01(r, c, 4) < 0.5f ? 0xEF9F27 : 0xFAC775;
      }
      if (tl.indoors && !inside) col = mixc(col, BG, 0.35f);   // a room seen from outside is dimmer
      if (dropped) {
        if (tl.kind == T_TREE) { ch = '%'; col = (t && t->terrain) ? nc_rgb(t->terrain->sym.fg) : 0x639922; }
        else if (tl.kind != T_FLOOR) ch = '#';                   // roofs and walls below
        col = mixc(col, BG, 0.2f);
      }
      if ((winter || w_snow) && !tl.water && !tl.indoors && !deck && h01(r, c, 4) < 0.55f) {
        col = mixc(col, 0xF1EFE8, 0.7f);
      }
      Cell &k = CELL(r, c);
      k.ch = ch; k.fg = col; k.bg = BG; k.d = rd; k.gd = INF; k.sky = false;
    }
  // ceilings over indoor tiles: over you, or seen through a window or door from outside
    {
      for (int r = 0; r < hz; r++) {
        float rd = KP * (WALL - EYE) / (hz - r - 0.5f);
        if (rd > stop_d) continue;
        int tx = (int)floor(camx + rd * rx), ty = (int)floor(camy + rd * ry);
        Tile* t = map->get_tile(tx, ty, z);
        if (!t || !t->terrain) continue;
        if (!under && !under_roof(Tripoint(tx, ty, z), roofs)) continue;
        Cell &k = CELL(r, c);
        if (under) {                                // the earth or rock overhead
          int w = (((int)floor((camx + rd * rx) * 3)) * 7 + (int)floor((camy + rd * ry) * 3)) % 5;
          if (w < 0) w += 5;
          k.ch = w == 0 ? ':' : w == 1 ? ',' : '.';
          k.fg = mixc(z == -1 ? 0x8A6440 : 0x888780, BG, std::min(0.7f, rd / 16));
        } else {
          k.ch = ((int)floor((camx + rd * rx) * 2) % 2) ? '-' : '=';
          k.fg = mixc(0x854F0B, BG, std::min(0.7f, rd / 16 + (inside ? 0 : 0.15f)));
        }
        k.bg = BG; k.d = rd; k.sky = false;
      }
    }
  // slabs far to near, each painting its face over what's behind
    for (int i = (int)slabs.size() - 1; i >= 0; i--) {
      Slab &s = slabs[i];
      float tf = hz - KP * (s.h - EYE) / s.d, bf = hz + KP * EYE / s.d;
      int t0 = std::max(0, (int)floor(tf + 0.5f)), b0 = std::min(PH - 1, (int)floor(bf + 0.5f) - 1);
      int lv = std::min(3, (int)(s.d / 3) + s.side);
      const unsigned char shade[4] = { GL_FULL, GL_DARK, GL_MED, GL_LIGHT };
      unsigned int base = s.side ? mixc(s.tl.rgb, BG, 0.2f) : s.tl.rgb;
      if (s.tl.indoors && !inside) base = mixc(base, BG, 0.35f);   // inside a building, seen from out
      bool own_room = inside;                                      // the room you stand in: nothing of glass between
      for (int k = 0; k < i; k++) if (slabs[k].tl.kind == T_GLASS) own_room = false;
      for (int r = t0; r <= b0; r++) {
        float hv = (bf - (r + 0.5f)) / std::max(0.01f, bf - tf);   // 0 bottom .. 1 top
        unsigned char ch = shade[lv];
        unsigned int col = base;
        float cw = 2 * FOV * s.d / PW, chh = s.d / KP, wy = hv * s.h;   // a cell, world units
        if (s.tl.kind == T_FENCE) {
          // Snakeskin: posts and rails a sensible thickness (never under a cell), by kind
          auto posts = [&](float per, float w) {
            float p = fmod(s.u + 8, per);
            return fabs(p - per / 2) < std::max(w, cw * 0.5f);
          };
          auto rail = [&](float y0, float w) { return fabs(wy - y0) < std::max(w, chh * 0.5f); };
          bool post = false, rl = false, mesh = false, tip = false;
          switch (s.tl.fence) {
            case 1: {                                       // picket: pointed white slats
              float per = 1 / 6.0f, dd = fabs(fmod(s.u + 8, per) - per / 2), w = std::max(0.035f, cw * 0.5f);
              post = dd < w && wy < s.h - 0.1f * dd / w;
              rl = rail(s.h * 0.25f, 0.025f) || rail(s.h * 0.7f, 0.025f);
              break;
            }
            case 2:                                         // churchyard: low posts, two rails
              post = posts(0.5f, 0.03f);
              rl = rail(s.h - 0.03f, 0.03f) || rail(s.h * 0.45f, 0.02f);
              break;
            case 3:                                         // chain-link: a post a tile, a mesh
              post = posts(1.0f, 0.03f);
              rl = rail(s.h - 0.02f, 0.02f);
              mesh = (fmod((s.u + wy) * 7 + 50, 1.0f) < 0.1f || fmod((s.u - wy) * 7 + 50, 1.0f) < 0.1f) &&
                     h01(r, c, 23) < (cw < 0.05f ? 0.8f : 0.35f);
              break;
            case 4:                                         // iron: thin bars, spear tips
              post = posts(0.125f, 0.014f);
              tip = post && wy > s.h - 0.07f;
              rl = rail(s.h * 0.15f, 0.02f) || rail(s.h * 0.8f, 0.02f);
              break;
            case 5:                                         // a railing: a post a tile, a handrail
              post = posts(1.0f, 0.035f) || posts(0.5f, 0.015f);
              rl = rail(s.h - 0.03f, 0.035f) || rail(s.h * 0.45f, 0.02f);
              break;
            default:                                        // a field fence: posts and three rails
              post = posts(1.0f, 0.05f);
              rl = rail(s.h * 0.3f, 0.025f) || rail(s.h * 0.6f, 0.025f) || rail(s.h * 0.92f, 0.03f);
              break;
          }
          if (!post && !rl && !mesh) continue;
          if (tip) ch = '^';
          else if (post) ch = cw < 0.06f ? GL_FULL : '|';
          else if (rl) ch = chh < 0.04f ? GL_FULL : '=';
          else { ch = cw < 0.05f ? 'x' : GL_DOT; col = mixc(base, BG, 0.55f); }
          if (post && !tip && s.tl.fence != 1 && fmod(s.u + 8, 1.0f) > 0.5f) col = mixc(base, BG, 0.2f);
        } else if (s.tl.kind == T_GLASS) {
          // a slim frame: sill, head and jambs, the rest glass
          float jamb = std::max(0.03f, 0.5f / std::max(1.0f, KP / s.d));   // never under a cell
          bool frame = (hv < 0.12f && !(s.tl.frame_only && s.tl.rgb != 0xD3D1C7)) || hv > 0.93f ||
                       s.u < jamb || s.u > 1 - jamb;
          ch = lv < 3 ? GL_FULL : GL_DARK;          // painted frame
          col = mixc(s.side ? 0xB4B2A9 : 0xD3D1C7, BG, std::min(0.6f, s.d / 14));
          if (s.tl.frame_only && frame) col = mixc(s.side ? mixc(s.tl.rgb, BG, 0.2f) : s.tl.rgb, BG,
                                                    std::min(0.6f, s.d / 14));
          if (!frame && s.tl.frame_only) continue;   // an open doorway, an empty frame
          if (!frame) {                            // the pane: what's beyond shows through
            Cell &k = CELL(r, c);
            float gl = s.u + hv * 0.6f;
            bool glint = fabs(gl - 0.75f) < 0.05f && !night;
            k.fg = mixc(k.fg, 0x85B7EB, glint ? 0.55f : 0.15f);
            if (glint && k.ch == ' ') { k.ch = GL_LIGHT; k.fg = 0x85B7EB; }
            k.gd = std::min(k.gd, s.d);
            continue;
          }
        } else if (s.tl.kind == T_BUSH) {
          ch = h01(r, c, 6) < 0.5f ? '%' : '"';
          col = h01(r, c, 7) < 0.5f ? s.tl.rgb : mixc(s.tl.rgb, BG, 0.3f);
          if (hv > 0.92f && h01(r, c, 8) < 0.5f) continue;
        } else if (s.tl.tex == 5) {                          // shelves: boards with goods between
          float sh = hv * 4.0f, fr = sh - floor(sh);
          if (fr < 0.14f || s.u < 0.06f || s.u > 0.94f) { ch = GL_FULL; }
          else {
            float it = h01(floor(s.u * 7), floor(sh), 13);
            if (it < 0.35f) {
              const char gl[] = "[]=o#%&";
              ch = (unsigned char)gl[(int)(h01(floor(s.u * 7), floor(sh), 14) * 7) % 7];
              col = mixc(nc_rgb((nc_color)(1 + (int)(it * 40) % 15)), BG, 0.25f);
            } else { ch = ' '; col = base; }
          }
        } else if (s.tl.tex == 4) {                          // a piece of furniture: edged, darker inside
          bool edge = hv > 0.9f || s.u < 0.07f || s.u > 0.93f;
          ch = edge ? GL_FULL : GL_MED;
          if (!edge) col = mixc(base, BG, 0.3f);
        } else if (s.tl.tex == 6) {                          // dug earth, bare rock: lumps and grit
          bool ore = s.tl.rgb != 0x7A5634 && s.tl.rgb != 0x8A7A68 && s.tl.rgb != 0x6E6B64;
          int hi = std::max({ (s.tl.rgb >> 16) & 255, (s.tl.rgb >> 8) & 255, s.tl.rgb & 255 }),
              lo = std::min({ (s.tl.rgb >> 16) & 255, (s.tl.rgb >> 8) & 255, s.tl.rgb & 255 });
          unsigned int lode = hi - lo < 24 ? 0x28282E : mixc(s.tl.rgb, 0x6E6B64, 0.25f);    // (coal is black, whatever its glyph)
          if (ore) base = s.side ? mixc(0x6E6B64, BG, 0.2f) : 0x6E6B64;
          float al = (s.side == 0 ? camy + s.d * ry : camx + s.d * rx) + s.side * 57;   // runs on from square to square
          float lump = rough(al * 2.3f, wy * 3.1f, 15) * 0.65f + rough(al * 6.1f, wy * 7.3f, 16) * 0.35f;
          float seam = rough(al * 1.7f + 9, wy * 4.2f + al * 0.6f, 17);          // cracks wander between the lumps
          float grit = h01(floor(al * 23), floor(wy * 19), 18);
          ch = GL_FULL;
          if (fabs(seam - 0.5f) < 0.028f) { ch = GL_DARK; col = mixc(base, BG, 0.5f); }
          else if (lump < 0.5f) col = mixc(base, BG, std::min(0.42f, (0.5f - lump) * 1.9f));
          else col = mixc(base, 0xF1EFE8, std::min(0.22f, (lump - 0.5f) * 0.9f));
          if (ch == GL_FULL && grit < 0.02f) { ch = ':'; col = mixc(base, 0xF1EFE8, 0.25f); }
          if (ore) {                                       // a vein: streaks of it, slanting through the rock
            float vein = rough(al * 2.1f + wy * 1.5f, wy * 6.5f - al * 1.2f, 19);
            if (vein > 0.55f) {
              ch = grit < 0.16f ? '*' : GL_FULL;
              col = grit < 0.16f ? mixc(lode, 0xF1EFE8, 0.35f) : mixc(lode, BG, std::min(0.4f, (0.75f - lump) * 0.8f + 0.05f));
            }
          }
        } else if (s.tl.tex == 13) {                         // plaster: smooth, a little stained, a cracked patch
          float al = (s.side == 0 ? camy + s.d * ry : camx + s.d * rx) + s.side * 57;
          float stain = rough(al * 1.3f, wy * 1.8f, 25);
          col = mixc(base, BG, 0.05f + 0.16f * stain);
          if (fabs(rough(al * 2.2f, wy * 2.6f, 26) - 0.5f) < 0.012f && stain > 0.55f) col = mixc(base, BG, 0.4f);
        } else if (s.tl.tex == 10) {                         // a door: frame, panels, a knob
          bool fr = s.u < 0.07f || s.u > 0.93f || hv > 0.95f;
          if (s.tl.broken && !fr && h01(floor(s.u * 5), floor(hv * 7), 21) < 0.35f) continue;   // smashed through
          bool panel = ((s.u > 0.17f && s.u < 0.46f) || (s.u > 0.54f && s.u < 0.83f)) &&
                       ((wy > 0.15f && wy < 0.7f) || (wy > 0.85f && wy < 1.4f));
          bool knob = fabs(s.u - 0.82f) < std::max(0.03f, cw * 0.5f) && fabs(wy - 0.8f) < std::max(0.035f, chh * 0.5f);
          if (knob) col = 0xE8C050;
          else if (fr) col = mixc(base, BG, 0.4f);
          else if (panel) col = mixc(base, BG, 0.18f);
        } else if (s.tl.tex == 11) {                         // upright logs, pointed
          float per = 0.22f, dd = fabs(fmod(s.u + 8, per) - per / 2) / (per / 2);
          if (wy > s.h - 0.16f * dd) continue;
          col = dd > 0.82f ? mixc(base, BG, 0.55f) : mixc(base, dd < 0.4f ? 0xF1EFE8 : BG, dd < 0.4f ? 0.1f : 0.2f * dd);
          if (r == t0 && tf > 0) { Cell &k = CELL(r, c); k.ch = ch; k.fg = col; k.bg = BG; k.d = s.d; k.gd = INF; k.sky = false; continue; }
        } else if (s.tl.tex == 12) {                         // corrugated iron: ridges, a lap, rust
          float rr = fmod(s.u * 8 + 8, 1.0f);
          int sheet = (int)floor(s.u * 8), half = hv > 0.5f;
          bool rust = h01((float)floor(s.u * 2.5f), half, 41) < 0.35f &&    // streaks down from the laps
                      1 - fmod(hv * 2, 1.0f) < 0.15f + 0.75f * h01(sheet, half, 24);
          if (rust) base = mixc(0x9A6238, base, 0.3f);
          if (fabs(hv - 0.5f) < std::max(0.012f, chh * 0.3f)) col = mixc(base, BG, 0.5f);
          else col = rr < 0.35f ? mixc(base, 0xF1EFE8, 0.22f) : rr > 0.7f ? mixc(base, BG, 0.38f) : base;
        } else if (s.tl.tex == 1 && fmod(hv * 7.0f, 1.0f) < 0.12f) {
          col = mixc(base, BG, 0.45f);                       // board seams
        } else if (s.tl.tex >= 2) {
          float rows = s.tl.tex == 2 ? 5.0f : 8.0f;
          int band = (int)(hv * rows);
          float uu = s.u * (s.tl.tex == 2 ? 2.0f : 3.0f) + (band % 2) * 0.5f;
          bool joint = fmod(hv * rows, 1.0f) < 0.14f || fmod(uu, 1.0f) < 0.07f;
          if (joint) col = mixc(base, BG, 0.5f);
          else if (s.tl.tex == 2) col = mixc(base, h01(band, floor(uu), 2) < 0.5f ? 0xF1EFE8 : BG,
                                             0.12f);
        }
        if (r == t0 && tf > 0 && s.tl.kind == T_WALL) {
          ch = GL_UPPER;
          if ((w_snow || winter) && !own_room) col = 0xF1EFE8;
        }
        Cell &k = CELL(r, c);
        k.ch = ch; k.fg = col; k.bg = BG; k.d = s.d; k.gd = INF; k.sky = false;
      }
    }
  }

// Creatures and trees, far to near, each behind any nearer wall
  float inv = 1.0f / (plx * fy - fx * ply);
  struct Vis { int i; float tx, ty; };
  std::vector<Vis> vis;
  for (int i = 0; i < sprites.size(); i++) {
    float sx = sprites[i].x - camx, sy = sprites[i].y - camy;
    Vis v = { i, inv * (fy * sx - fx * sy), inv * (-ply * sx + plx * sy) };
    if (v.ty > 0.3f && v.ty < 24) vis.push_back(v);
  }
  std::sort(vis.begin(), vis.end(), [](const Vis &a, const Vis &b) { return a.ty > b.ty; });
  for (int vi = 0; vi < vis.size(); vi++) {
    Sprite &s = sprites[vis[vi].i];
    float ty = vis[vi].ty, scx = PW / 2.0f * (1 + vis[vi].tx / ty), botY = hz + KP * EYE / ty;
    auto set = [&](int r, int c, unsigned char ch, unsigned int fg) {
      if (r < 0 || r >= PH || c < 0 || c >= PW) return;
      if (ty >= zbuf[c] || ty >= CELL(r, c).d) return;
      Cell &k = CELL(r, c);
      k.ch = ch; k.fg = fg; k.bg = BG; k.d = ty; k.sky = false;
      if (ty < k.gd) k.gd = INF;                         // it stands in front of the window
      k.spr = ch > GL_DOT;
    };
    float rpu = KP / ty, cpu = PW / (2 * FOV * ty);
    if (s.kind == 3) {                                   // a prop, standing on its tile
      float hw, h;
      prop_box(s.prop, s.pname, hw, h);
      bool snowy = (w_snow || winter) && !under_roof(Tripoint((int)floor(s.x), (int)floor(s.y), z), roofs);
      float dim = clampf((ty - 2.5f) * 0.03f, 0, 0.25f);
      int top = (int)floor(botY - h * rpu), bot = (int)ceil(botY);
      int left = (int)floor(scx - hw * cpu) - 1, right = (int)ceil(scx + hw * cpu) + 1;
      for (int r = std::max(0, top); r <= std::min(PH - 1, bot); r++) {
        for (int c = std::max(0, left); c <= std::min(PW - 1, right); c++) {
          float x = (c + 0.5f - scx) / cpu, y = (botY - (r + 0.5f)) / rpu;
          if (y < -0.5f / rpu) continue;
          unsigned char pch;
          unsigned int pcol;
          if (prop_cell(s.prop, s.pname, s.leaf, x, y, 1 / cpu, 1 / rpu, h01(r, c, s.id % 89), s.id,
                        cloth, pch, pcol)) {
            if (snowy && !s.pname.empty() && y > h - 0.06f - 1 / rpu && h < 1.2f &&
                s.prop != PR_BOTTLE) pcol = mixc(pcol, 0xF1EFE8, 0.6f);
            set(r, c, pch, mixc(pcol, BG, dim));
          }
        }
      }
      continue;
    }
    if (s.kind == 1) {
      float th = s.tree == 1 ? 1.1f : s.tree == 3 ? 0.9f : 2.0f;
      float hr = KP * th / ty;
      unsigned int leaf = (w_snow || winter) ? 0xF1EFE8 : s.leaf;
      if (s.tree == 2 || s.tree == 3 || s.tree == 4) {   // dead tree, cactus: a trunk and arms
        unsigned int col = s.tree == 3 ? 0x639922 : 0x854F0B;
        int top = (int)floor(botY - hr), half = std::max(1, (int)(0.25f * th * cpu));
        for (int r = std::max(0, top); r < std::min(PH, (int)ceil(botY)); r++) {
          float v = (r + 0.5f - (botY - hr)) / hr;
          for (int c = (int)(scx - half); c <= (int)(scx + half); c++) {
            float u = (c + 0.5f - scx) / cpu / th;
            bool trunk = fabs(u) < 0.05f;
            bool arm = seg(fabs(u), v, 0.0f, 0.45f, 0.18f, 0.25f, 0.03f) ||
                       (s.tree == 3 && fabs(fabs(u) - 0.18f) < 0.04f && v > 0.15f && v < 0.3f);
            if (s.tree == 4 && (trunk || arm)) {             // split by lightning: raw wood, char
              float split = 0.03f * sin(v * 22.0f);
              bool raw = fabs(u - split) < 0.022f && v > 0.04f && v < 0.85f;
              set(r, c, raw ? GL_FULL : hr > 8 ? '#' : '|', raw ? 0xF0C878 : 0x5F5E5A);
              continue;
            }
            if (trunk || arm) set(r, c, hr > 8 ? (s.tree == 3 ? GL_FULL : '|') : '|', col);
          }
        }
        continue;
      }
      if (hr >= 9) {
        int top = (int)floor(botY - hr), half = (int)ceil(0.35f * th * cpu);
        for (int r = std::max(0, top); r < std::min(PH, (int)ceil(botY)); r++) {
          for (int c = std::max(0, (int)floor(scx - half)); c <= std::min(PW - 1, (int)ceil(scx + half)); c++) {
            float u = (c + 0.5f - scx) / cpu / th, v = (r + 0.5f - (botY - hr)) / hr;
            float bump = 0.04f * sin(atan2(v - 0.33f, u) * 7 + s.id);
            float rv = h01(r, c, s.id % 97);
            if (s.tree == 5 && v > 0.69f && v < 0.87f && fabs(u) < 0.075f &&     // the cross
                fabs(fabs(u) - fabs(v - 0.78f) * 0.85f) < 0.026f) {
              set(r, c, GL_FULL, 0xEBD3A0);
            } else if (s.tree == 6 && ((v > 0.70f && v < 0.77f && fabs(u) < 0.12f) ||   // the rag
                                       (v >= 0.77f && v < 0.90f && fabs(u - 0.05f) < 0.028f))) {
              set(r, c, GL_FULL, v < 0.77f ? 0xE24B4A : 0xA32D2D);
            } else if (el(u, v, 0, 0.33f, 0.3f + bump, 0.33f + bump)) {
              set(r, c, rv < 0.3f ? '@' : rv < 0.6f ? '%' : '*', rv < 0.5f ? leaf : mixc(leaf, BG, 0.35f));
            } else if (fabs(u) < (s.tree >= 5 ? 0.10f : 0.035f) && v > 0.55f) {
              set(r, c, rv < 0.5f ? GL_FULL : '|', 0xBA7517);
            }
          }
        }
        continue;
      }
      int a = 0;
      for (int k = 0; k < 4; k++) if (TREE_ROWS[k] <= hr + 0.5f) a = k;
      int rows = TREE_ROWS[a], bot = (int)floor(botY + 0.5f) - 1;
      int w = strlen(TREE_ART[a][0]), left = (int)floor(scx + 0.5f) - w / 2;
      for (int i = 0; i < rows; i++) {
        const char* line = TREE_ART[a][i];
        for (int j = 0; line[j]; j++) {
          if (line[j] == ' ') continue;
          set(bot - (rows - 1 - i), left + j, line[j], line[j] == '|' ? 0xBA7517 : leaf);
        }
      }
      continue;
    }
    const Look &L = s.look;
    float hr = KP * L.h / ty;
    bool flip = h01(s.id, 3, 2) < 0.5f;
    if (L.plan == P_GLYPH) {
      set((int)floor(botY + 0.5f) - 1, (int)floor(scx + 0.5f), L.glyph, L.glyph_rgb);
      continue;
    }
    if (L.plan == P_BOAT) {
      int a = 0;
      for (int k = 0; k < 4; k++) if (BOAT_ROWS[k] <= hr + 0.5f) a = k;
      int rows = BOAT_ROWS[a], bot = (int)floor(botY + 0.5f) - 1;
      int w = strlen(BOAT_ART[a][0]), left = (int)floor(scx + 0.5f) - w / 2;
      for (int i = 0; i < rows; i++) {
        const char* line = BOAT_ART[a][i];
        for (int j = 0; line[j]; j++) {
          if (line[j] == ' ') continue;
          set(bot - (rows - 1 - i), left + j, line[j], (line[j] == 'o' || line[j] == '.') ? 0xD3D1C7 : 0xD85A30);
        }
      }
      continue;
    }
    if (hr >= 6) {
      int lv = ty < 8 ? 0 : 1;
      const unsigned char shade[2] = { GL_FULL, GL_DARK };
      float dim = clampf((ty - 2.5f) * 0.04f, 0, 0.25f);
      int top = (int)floor(botY - hr * 1.16f), half = (int)ceil(half_width(L) * L.h * cpu) + 1;
      for (int r = std::max(0, top); r < std::min(PH, (int)ceil(botY)); r++) {
        for (int c = std::max(0, (int)floor(scx - half)); c <= std::min(PW - 1, (int)ceil(scx + half)); c++) {
          float x = (c + 0.5f - scx) / cpu, y = L.h - (botY - (r + 0.5f)) / rpu;
          float u = x / L.h, v = y / L.h, rv = h01(r, c, s.id % 89);
          if (L.plan != P_BIPED && flip) u = -u;
          int m = M_NONE;
          switch (L.plan) {
            case P_BIPED:  m = biped(u, v, L, rv); break;
            case P_QUAD:   m = quad(u, v, L, rv); break;
            case P_RABBIT: m = rabbit(u, v, L, rv); break;
            case P_CRAB:   m = crab(u, v, L, rv); break;
            case P_ORB:    m = orb(u, v, L, rv); break;
          }
          if (m == M_NONE) continue;
          if (L.z && m == M_TOP && rv < 0.13f) m = M_SKIN;
          if (L.weed && (m == M_TOP || m == M_BOT) && rv < 0.22f) { set(r, c, rv < 0.11f ? '&' : '"', 0x0F6E56); continue; }
          if (L.mangy && m == M_FUR && rv < 0.18f) { set(r, c, GL_MED, 0xE24B4A); continue; }
          unsigned char ch = shade[lv];
          if (m == M_SMOKE) ch = rv < 0.15f ? '*' : 'o';
          else if (m == M_SPARK) ch = GL_DOT;
          else if (m == M_BLADE) ch = '|';
          else if (m == M_FRINGE) ch = '|';
          else if (m == M_HERMIT) ch = rv < 0.4f ? '@' : GL_DARK;
          set(r, c, ch, mixc(mat_rgb(L, m), BG, dim));
        }
      }
      continue;
    }
    if (hr >= 2.5f) {
      std::vector<Art_row> a = mid_art(L, hr < 4);
      int w = 0;
      for (int i = 0; i < a.size(); i++) {
        if (flip && L.plan != P_BIPED) a[i].s = flip_art(a[i].s);
        w = std::max(w, (int)a[i].s.size());
      }
      int left = (int)floor(scx + 0.5f) - w / 2, bot = (int)floor(botY + 0.5f) - 1;
      for (int i = 0; i < a.size(); i++) {
        for (int j = 0; j < a[i].s.size(); j++) {
          if (a[i].s[j] != ' ') set(bot - ((int)a.size() - 1 - i), left + j, a[i].s[j], mat_rgb(L, a[i].m));
        }
      }
      continue;
    }
    int m = L.plan == P_BIPED ? (L.z ? M_SKIN : M_TOP) : L.plan == P_CRAB ? M_SHELL :
            L.plan == P_ORB ? M_BODY : M_FUR;
    unsigned char gch = L.plan == P_BIPED ? (L.z ? 'Z' : '@') : L.plan == P_QUAD ? 'd' :
                        L.plan == P_RABBIT ? 'r' : L.plan == P_CRAB ? 'C' : 'b';
    set((int)floor(botY + 0.5f) - 1, (int)floor(scx + 0.5f), gch, mat_rgb(L, m));
  }

// Snakeskin: tilted all the way down - the ground at your feet, from above, and
// whatever lies on it big enough to make out
  if (pitch <= -PH / 2) {
    const float CU = 40, RU = 20;                // cells a tile across, rows a tile up the frame
    float rgx = -fy, rgy = fx;                   // the frame's right, on the ground
    for (int r = 0; r < PH; r++) {
      for (int c = 0; c < PW; c++) {
        float a = (c + 0.5f - PW / 2.0f) / CU, b = (PH - 0.5f - r) / RU - 0.4f;
        float wxp = camx + rgx * a + fx * b, wyp = camy + rgy * a + fy * b;
        int tx = (int)floor(wxp), ty = (int)floor(wyp);
        Tile* t = map->get_tile(tx, ty, z);
        Tile_look tl = classify(t);
        std::string nm = (t && t->terrain) ? t->terrain->name : "";
        float lx = wxp - tx, ly = wyp - ty;
        unsigned char ch = tl.ch;
        unsigned int col = tl.rgb;
        float hv = h01(floor(wxp * 9), floor(wyp * 9), 3);
        if (tl.water) { ch = hv < 0.3f ? '.' : '~'; col = hv < 0.3f ? 0xB5D4F4 : 0x378ADD; }
        else if (tl.kind == T_WALL || tl.kind == T_GLASS || tl.kind == T_FENCE) ch = GL_FULL;
        else if (tl.kind == T_TREE || tl.kind == T_BUSH) { ch = hv < 0.5f ? '%' : '@'; }
        else if (tl.kind == T_PROP) {
          float hw, h;
          prop_box(tl.prop, tl.pname, hw, h);
          if (fabs(lx - 0.5f) < std::min(0.45f, hw) && fabs(ly - 0.5f) < std::min(0.45f, hw * 0.8f)) {
            ch = GL_FULL; col = tl.prop_rgb;
          } else { ch = '.'; col = tl.tprop ? 0x5F5E5A : tl.rgb; }
        }
        else if (has(nm, "grass") || nm == "grave plot" || nm == "wildflowers" || nm == "bluebells" ||
                 nm == "heather") {
          ch = hv < 0.2f ? '"' : hv < 0.6f ? ',' : '.';
          if (hv < 0.2f) col = mixc(col, 0xF1EFE8, 0.25f);
          if ((nm == "wildflowers" || nm == "bluebells") && hv > 0.93f) ch = '*';
        }
        else if (nm == "woven rug") {
          float d = fabs(lx - 0.5f) + fabs(ly - 0.5f);
          ch = d < 0.15f ? '*' : d < 0.38f ? '%' : '#';
          col = d < 0.15f ? 0xD6AA54 : d < 0.38f ? 0x9A2A2E : 0x2A3C68;
        }
        else if (has(nm, "sand")) ch = hv < 0.5f ? ':' : '.';
        else if (nm == "wooden pier" || has(nm, "wood floor")) ch = fmod(ly * 4 + 8, 1.0f) < 0.15f ? '_' : '=';
        else if (has(nm, "floor") || has(nm, "pavement") || has(nm, "path")) ch = hv < 0.3f ? '_' : '.';
        if (aboard && boat.exists && boat_occupies(Tripoint(tx, ty, z))) {
          ch = fmod(a * 4 + 8, 1.0f) < 0.12f ? '|' : '#'; col = 0xBA7517;
        }
        if (t && !tl.water) {
          unsigned char ich;
          unsigned int icol;
          if (item_decal(*t, tx, ty, lx, ly, 1 / CU, ich, icol)) { ch = ich; col = icol; }
        }
        if (t && t->field.is_valid() && t->field.type && has(t->field.type->name, "fire")) {
          ch = h01(r, c, 3) < 0.5f ? '^' : '*';
          col = h01(r, c, 4) < 0.5f ? 0xEF9F27 : 0xFAC775;
        }
        if (el(a, b, -0.09f, -0.3f, 0.055f, 0.11f) || el(a, b, 0.09f, -0.3f, 0.055f, 0.11f)) {   // your boots
          ch = GL_FULL; col = 0x412402;
        }
        if ((winter || w_snow) && !tl.water && !tl.indoors && h01(r, c, 4) < 0.55f) col = mixc(col, 0xF1EFE8, 0.7f);
        Cell &k = CELL(r, c);
        k.ch = ch; k.fg = col; k.bg = BG; k.d = 1.0f; k.gd = INF; k.sky = false; k.spr = false;
      }
    }
  }

// Haze, dark and flash
  unsigned int fogt = night ? BG : haze;
  const float view = V;
// Lamplight in the town: what it falls on shows at night, flash or no flash
  std::vector<int> lamp(PH * PW, 0);
  for (int i = 0; i < PH * PW && night && !town_light.empty(); i++) {
    Cell &k = CELL(i / PW, i % PW);
    if (k.d >= INF || k.d > lit_range()) continue;
    float cx = 2.0f * (i % PW) / PW - 1, rx = fx + plx * cx, ry = fy + ply * cx;
    for (int s = -1; s <= 1; s++) {
      float d = k.d + s * 0.15f;
      lamp[i] = std::max(lamp[i], light_at(Tripoint((int)floor(camx + rx * d), (int)floor(camy + ry * d), z)));
    }
    if (lamp[i] < 40) lamp[i] = 0;
  }
  for (int r = 0; r < PH; r++) {
    for (int c = 0; c < PW; c++) {
      Cell &k = CELL(r, c);
      if (under && k.d >= INF) {                    // no sky down here: dark past the flash
        k.ch = ' '; k.fg = BG; k.bg = BG; k.part = false; k.spr = false;
        continue;
      }
      if (k.d >= INF) continue;
      bool room = inside && k.gd >= INF, fog = w_fog && !room;    // in the room with you, not out past the glass
      float V = room && w_fog ? room_V : view;
      if (flash && k.d < (fog ? 2.6f : FLASH_REACH)) continue;
      if (lamp[r * PW + c]) {
        k.fg = mixc(mixc(BG, k.fg, 0.45f + lamp[r * PW + c] / 480.0f), 0xF0A850, 0.18f);
        continue;
      }
      if (k.d > V) {
        float v = h01(r, c, 3);
        if (!night && !flash) k.bg = mixc(BG, haze, fog ? 0.42f : 0.22f);
        if (!night && !flash && v < (fog ? 0.8f : 0.45f)) {
          k.ch = (fog && v < 0.3f) ? ':' : GL_DOT;
          k.fg = haze;
        } else {
          k.ch = ' ';
          k.d = INF;
        }
      } else if (k.d > V * 0.5f) {
        float f = (k.d - V * 0.5f) / (V * 0.5f);
        k.fg = mixc(k.fg, fog ? 0x888780 : fogt, f * 0.85f);
        if (!night) k.bg = mixc(k.bg, mixc(BG, haze, fog ? 0.42f : 0.22f), f);
      }
    }
  }
  for (int r = 0; r < PH; r++) {
    for (int c = 0; c < PW; c++) {
      Cell &k = CELL(r, c);
      float v = h01(r, c, 7), pd = 0.35f + h01(r, c, 11) * 11;
      if (lamp[r * PW + c] && k.d > FLASH_REACH) continue;
      bool fog = w_fog && !(inside && k.gd >= INF);
      if (flash) {
        k.bg = mixc(k.bg, BG, 0.6f);
        float ex = (c - PW / 2.0f) / (PW / 2.0f), ey = (r - PH / 2.0f) / (PH / 2.0f);
        float vig = 1 - 0.3f * (ex * ex + ey * ey);
        if (k.d < INF) {
          float reach = fog ? 2.6f : FLASH_REACH;
          float b = std::max(0.0f, 1 - (k.d - 0.9f) / reach) * vig;
          if (b > 0.82f) k.fg = mixc(k.fg, 0xFFFFFF, (b - 0.82f) * 2.2f);
          else k.fg = mixc(k.fg, BG, (1 - b / 0.82f) * 0.95f);
          if (b < 0.06f) k.ch = ' ';
          if (fog && k.ch != ' ') k.fg = mixc(k.fg, 0xD3D1C7, 0.3f * vig * std::min(1.0f, k.d / 2));
        } else {
          k.fg = mixc(k.fg, BG, 0.55f);
        }
        if (fog && (k.d >= INF || k.ch == ' ') && v < 0.4f * vig * vig) {
          if (!k.part) { k.part = true; k.uch = ' '; k.ufg = BG; }   // glare: no backdrop of its own
          k.ch = v < 0.12f ? ':' : GL_DOT;
          k.fg = mixc(0x5F5E5A, 0xF1EFE8, vig * vig);
          k.d = INF;
        }
      } else if (k.d < INF) {
        if (night) k.fg = mixc(k.fg, BG, 0.35f);
        k.fg = mixc(k.fg, 0xD85A30, dusk * 0.18f);
      }
      if (inside && !(k.gd < INF && pd > k.gd)) continue;   // indoors: only out past the glass
      if (!inside && k.gd < INF && pd > k.gd) continue;     // outdoors: not in the room past it
      if (k.ch == GL_FULL || k.ch == GL_DARK) continue;   // a solid shape near by: no streaks across it
      auto under = [&]() { if (!k.part) { k.part = true; k.uch = k.ch; k.ufg = k.fg; } };
      if (w_rain && v < rain_dens && pd < k.d) {
        under();
        k.ch = v < rain_dens * 0.7f ? '/' : '\'';
        k.fg = flash ? mixc(0xF1EFE8, BG, std::min(0.8f, pd / FLASH_REACH)) : (night ? 0x185FA5 : 0x85B7EB);
      }
      if (w_snow && v < snow_dens && pd < k.d) {
        under();
        k.ch = v < snow_dens * 0.33f ? '*' : '.';
        k.fg = flash ? mixc(0xFFFFFF, BG, std::min(0.8f, pd / FLASH_REACH)) : 0xF1EFE8;
      }
      if (flash && (w_rain || w_snow) && v > 0.994f && pd < k.d && pd < FLASH_REACH) {
        under();
        k.ch = w_rain ? 'o' : '*';
        k.fg = 0xFFFFFF;
      }
    }
  }
  ph.ch.resize(PW * PH);
  ph.rgb.resize(PW * PH);
  ph.bg.resize(PW * PH);
  for (int i = 0; i < PW * PH; i++) {
    ph.ch[i] = g[i].ch;
    ph.rgb[i] = g[i].fg;
    ph.bg[i] = g[i].bg;
  }
  if (PHOTO_TINT_ALL) {
    // the backdrop comes from the thing itself: under a raindrop, from what the drop covers;
    // a thin glyph (railing, post, streak) takes it from the ground beside it
    std::vector<int> tint(PW * PH, -1);
    std::vector<bool> thin(PW * PH, false);
    for (int i = 0; i < PW * PH; i++) {
      if (g[i].bg != BG) continue;
      unsigned char ch = g[i].part ? g[i].uch : g[i].ch;
      unsigned int fg = g[i].part ? g[i].ufg : g[i].fg;
      if (ch == ' ') continue;
      bool art = g[i].spr && !g[i].part;
      thin[i] = !art && strchr("!|/\\'", ch) != NULL && ch != 0;
      tint[i] = (int)mixc(BG, fg, art ? 0.45f : 0.28f);     // art: a backdrop near its own colour
    }
    // smooth it a little (3x3 over solid neighbours), so speckled ground isn't patchwork
    std::vector<int> soft(PW * PH, -1);
    for (int r = 0; r < PH; r++) {
      for (int c = 0; c < PW; c++) {
        int i = r * PW + c;
        if (tint[i] < 0 || thin[i]) continue;
        if (g[i].spr && !g[i].part) { soft[i] = tint[i]; continue; }
        int sr = 0, sg = 0, sb = 0, n = 0;
        for (int dr = -1; dr <= 1; dr++) {
          for (int dc = -1; dc <= 1; dc++) {
            int rr = r + dr, cc = c + dc;
            if (rr < 0 || rr >= PH || cc < 0 || cc >= PW) continue;
            int j = rr * PW + cc;
            if (tint[j] < 0 || thin[j] || (g[j].spr && !g[j].part && j != i)) continue;
            int w = (dr == 0 && dc == 0) ? 2 : 1;
            sr += ((tint[j] >> 16) & 255) * w; sg += ((tint[j] >> 8) & 255) * w;
            sb += (tint[j] & 255) * w; n += w;
          }
        }
        soft[i] = ((sr / n) << 16) | ((sg / n) << 8) | (sb / n);
      }
    }
    for (int r = 0; r < PH; r++) {
      for (int c = 0; c < PW; c++) {
        int i = r * PW + c;
        if (tint[i] < 0) continue;
        if (!thin[i]) { ph.bg[i] = (unsigned int)soft[i]; continue; }
        // a thin glyph: the backdrop of the nearest solid neighbour, along the row first
        int got = -1;
        for (int k = 1; k <= 24 && got < 0; k++) {
          for (int dr = 0; dr <= 1 && got < 0; dr++) {
            for (int sgn = -1; sgn <= 1 && got < 0; sgn += 2) {
              int rr = r + (dr ? sgn : 0);
              for (int sc = -1; sc <= 1 && got < 0; sc += 2) {
                int cc = c + (dr ? (k - 1) * sc : k * sc);
                if (rr < 0 || rr >= PH || cc < 0 || cc >= PW) continue;
                int j = rr * PW + cc;
                if (soft[j] >= 0) got = soft[j];
              }
            }
          }
        }
        if (got >= 0) ph.bg[i] = (unsigned int)got;
      }
    }
  }
  for (int i = 0; i < PW * PH; i++) {          // the glass's own faint blue over what's beyond it
    if (g[i].gd < INF) ph.bg[i] = mixc(ph.bg[i], 0x185FA5, 0.12f);
  }
  if (PHOTO_DEBUG_COL >= 0) {
    for (int r = 5; r < PH; r += 4) {
      int i = r * PW + PHOTO_DEBUG_COL;
      char b[160];
      snprintf(b, sizeof(b), "cell %d,%d ch %d fg %06x bg %06x d %.2f gd %.2f sky %d part %d", r,
               PHOTO_DEBUG_COL, ph.ch[i], ph.rgb[i], ph.bg[i], g[i].d, g[i].gd, g[i].sky, g[i].part);
      script_note(b);
    }
  }
  ph.flash = flash;
#undef CELL
#undef SKYPUT
  return ph;
}

// ---- Showing a photo -----------------------------------------------------------
void Game::draw_photo(const Photo &ph, const std::string &footer)
{
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  w.clear();
  w.refresh();
  tiles_sync();
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int fw, fh;
  get_font_size(fw, fh);
  int x0 = (bw - ph.w * fw) / 2, y0 = fh * 3;
  tiles_fill(0, 0, bw, bh, 0x000000);
  tiles_fill(x0 - fw, y0 - fh / 2, (ph.w + 2) * fw, ph.h * fh + fh, BG);
  // PHOTO #3  ·  Perria docks  ·  Spring 2086, Day 2, 2:08 PM  (the dots drawn: the font is ASCII)
  std::string parts[3];
  parts[0] = "PHOTO #" + std::to_string(ph.number);
  parts[1] = ph.name.empty() ? "unnamed" : ph.name;
  parts[2] = ph.when;
  int cx = x0;
  for (int i = 0; i < 3; i++) {
    tiles_text(cx, fh, parts[i].c_str(), 0x97C459, false);
    cx += (int)parts[i].size() * fw;
    if (i < 2) {
      tiles_sync();
      tiles_fill(cx + fw * 2 + fw / 2 - 1, fh + fh / 2 - 1, 2, 2, 0x97C459);
      cx += fw * 5;
    }
  }
  tiles_sync();
  tiles_fill(x0, fh * 2 + fh / 3, ph.w * fw, 1, 0x97C459);
// Backgrounds, then patterns straight into the back buffer, then the characters
  for (int r = 0; r < ph.h; r++) {
    int c = 0;
    while (c < ph.w) {
      unsigned int b = ph.bg.size() == ph.ch.size() ? ph.bg[r * ph.w + c] : BG;
      int start = c;
      while (c < ph.w && (ph.bg.size() == ph.ch.size() ? ph.bg[r * ph.w + c] : BG) == b) c++;
      if (b != BG) tiles_fill(x0 + start * fw, y0 + r * fh, (c - start) * fw, fh, b);
    }
  }
  tiles_sync();
  for (int r = 0; r < ph.h; r++) {
    for (int c = 0; c < ph.w; c++) {
      unsigned char ch = ph.ch[r * ph.w + c];
      if (ch == ' ' || ch > GL_DOT) continue;
      unsigned int col = ph.rgb[r * ph.w + c];
      int px = x0 + c * fw, py = y0 + r * fh;
      for (int y = 0; y < fh; y++) {
        int yy = py + y;
        if (yy < 0 || yy >= bh) continue;
        for (int x = 0; x < fw; x++) {
          int xx = px + x;
          if (xx < 0 || xx >= bw) continue;
          bool on = false;
          switch (ch) {
            case GL_FULL:  on = true; break;
            case GL_DARK:  on = !((x % 2 == 0) && (y % 2 == 0)); break;
            case GL_MED:   on = ((x + y) % 2 == 0); break;
            case GL_LIGHT: on = (x % 2 == 0) && (y % 2 == 0); break;
            case GL_UPPER: on = y < fh / 2; break;
            case GL_DOT:   on = (x >= fw / 2 - 1 && x <= fw / 2) && (y >= fh / 2 && y <= fh / 2 + 1); break;
          }
          if (on) buf[yy * bw + xx] = col;
        }
      }
    }
  }
  for (int r = 0; r < ph.h; r++) {
    int c = 0;
    while (c < ph.w) {
      unsigned char ch = ph.ch[r * ph.w + c];
      if (ch <= GL_DOT || ch == ' ') { c++; continue; }
      unsigned int col = ph.rgb[r * ph.w + c];
      std::string run;
      int start = c;
      while (c < ph.w && ph.ch[r * ph.w + c] > GL_DOT && ph.ch[r * ph.w + c] != ' ' &&
             ph.rgb[r * ph.w + c] == col) {
        run += (char)ph.ch[r * ph.w + c];
        c++;
      }
      tiles_text(x0 + start * fw, y0 + r * fh, run.c_str(), col, false);
    }
  }
  if (!footer.empty()) {
    tiles_text(x0, y0 + ph.h * fh + fh, footer.c_str(), 0x888780, false);
  }
  tiles_sync();
  present_screen();
}

std::string Game::photo_place_name()
{
  if (!worldmap) return "";
  int s = port_here();
  Point wt = player_world_tile();
  if (s < 0) s = worldmap->footprint_settlement(wt.x, wt.y);
  if (s >= 0 && s < worldmap->history.settlements.size()) {
    return worldmap->history.settlements[s].name;
  }
  int isl = worldmap->get_island_id(wt.x, wt.y);
  if (isl >= 0 && isl < worldmap->history.islands.size() &&
      !worldmap->history.islands[isl].name.empty()) {
    return worldmap->history.islands[isl].name;
  }
  return "Open sea";
}

bool Game::take_photo(bool ask)
{
  if (photos.size() >= PHOTO_MAX) {
    add_msg("Your camera is full.");
    return false;
  }
// Snakeskin: the viewfinder - turn and tilt before the shutter
  float yaw = PHOTO_AIM_YAW;
  int pitch = PHOTO_AIM_PITCH;
  if (ask) {
    yaw = 0;
    pitch = 0;
    while (true) {
      Photo pv = render_photo(yaw, pitch);
      pv.number = next_photo;
      pv.when = time.get_text();
      pv.name = photo_place_name();
      draw_photo(pv, "left/right turn   up/down tilt   Enter take   Esc put it away");
      long ch = input();
      if (ch == KEY_LEFT || ch == 'h' || ch == '4') yaw -= 15;
      else if (ch == KEY_RIGHT || ch == 'l' || ch == '6') yaw += 15;
      else if (ch == KEY_UP || ch == 'k' || ch == '8') pitch = std::min(PH / 2 - 3, pitch + 3);
      else if (ch == KEY_DOWN || ch == 'j' || ch == '2') pitch = std::max(-PH / 2, pitch - 3);   // the last: at your feet
      else if (ch == '\n' || ch == ' ' || ch == 'a') break;
      else if (ch == KEY_ESC || ch == 'q') return false;
      if (yaw <= -180) yaw += 360;
      if (yaw > 180) yaw -= 360;
    }
  }
  Photo ph = render_photo(yaw, pitch);
  ph.number = next_photo;
  ph.when = time.get_text();
  ph.name = photo_place_name();
  {
    Point wt = player_world_tile();
    ph.wx = wt.x;
    ph.wy = wt.y;
  }
  player->use_ap(100);
  if (ph.flash) wake_sleepers(player->pos, 6);
  if (!ask) {
    next_photo++;
    photos.push_back(ph);
    add_msg(ph.flash ? "Click. The flash goes off." : "Click.");
    return true;
  }
  while (true) {
    draw_photo(ph, "Enter keep   n name it   d throw it away");
    long ch = input();
    if (ch == 'n') {
      std::string nn = string_edit_popup(ph.name, "Name this photo:");
      while (!nn.empty() && nn[0] == ' ') nn.erase(0, 1);
      while (!nn.empty() && nn[nn.size() - 1] == ' ') nn.erase(nn.size() - 1);
      if (nn.size() > 40) nn = nn.substr(0, 40);
      if (!nn.empty()) ph.name = nn;
      continue;
    }
    if (ch == 'd') {
      add_msg(ph.flash ? "Click. The flash goes off." : "Click.");
      return true;
    }
    if (ch == '\n' || ch == KEY_ESC || ch == ' ' || ch == 'q') break;
  }
  next_photo++;
  photos.push_back(ph);
  add_msg(ph.flash ? "Click. The flash goes off." : "Click.");
  return true;
}

void Game::photo_album(int start)
{
  if (photos.empty()) return;
  int i = std::max(0, std::min((int)photos.size() - 1, start));
  while (!photos.empty()) {
    if (i >= photos.size()) i = photos.size() - 1;
    std::ostringstream f;
    f << (i + 1) << "/" << photos.size() << "   < > look through   n name   d delete   Esc back";
    draw_photo(photos[i], f.str());
    long ch = input();
    if (ch == KEY_ESC || ch == 'q' || ch == '\n') break;
    if (ch == KEY_LEFT || ch == 'h' || ch == '4') i = (i + photos.size() - 1) % photos.size();
    else if (ch == KEY_RIGHT || ch == 'l' || ch == '6' || ch == ' ') i = (i + 1) % photos.size();
    else if (ch == 'n') {
      std::string nn = string_edit_popup(photos[i].name, "Name this photo:");
      while (!nn.empty() && nn[0] == ' ') nn.erase(0, 1);
      while (!nn.empty() && nn[nn.size() - 1] == ' ') nn.erase(nn.size() - 1);
      if (nn.size() > 40) nn = nn.substr(0, 40);
      if (!nn.empty()) photos[i].name = nn;
    } else if (ch == 'd') {
      draw_photo(photos[i], "Delete this photo? (y/n)");
      if (input() == 'y') photos.erase(photos.begin() + i);
    }
  }
}

void Game::use_camera()
{
  if (photos.empty()) {
    take_photo(true);
    return;
  }
  std::ostringstream o;
  o << "Look through your photos (" << photos.size() << ")";
  std::vector<std::string> opts;
  opts.push_back("Take a photo");
  opts.push_back(o.str());
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  w.clear();
  w.refresh();
  int pick = menu_vec("Camera", opts);
  if (pick == 0) take_photo(true);
  else if (pick == 1) photo_album((int)photos.size() - 1);
}

// ---- Saving ----------------------------------------------------------------------
// One line per photo: number, name, when, size, then the characters as hex
// pairs and the colours as runs (count rrggbb).
std::string photo_save_line(const Photo &ph)
{
  std::ostringstream o;
  o << ph.number << " " << save_str(ph.name) << " " << save_str(ph.when) << " " <<
       ph.w << " " << ph.h << " " << (ph.flash ? 1 : 0) << " ";
  static const char* HX = "0123456789abcdef";
  std::string chs;
  for (int i = 0; i < ph.ch.size(); i++) {
    chs += HX[ph.ch[i] >> 4];
    chs += HX[ph.ch[i] & 15];
  }
  o << chs;
  std::vector<std::pair<int, unsigned int> > runs;
  for (int i = 0; i < ph.rgb.size(); i++) {
    if (!runs.empty() && runs.back().second == ph.rgb[i]) runs.back().first++;
    else runs.push_back(std::make_pair(1, ph.rgb[i]));
  }
  o << " " << runs.size();
  for (int i = 0; i < runs.size(); i++) {
    o << " " << runs[i].first << " " << std::hex << runs[i].second << std::dec;
  }
  runs.clear();
  for (int i = 0; i < ph.bg.size(); i++) {
    if (!runs.empty() && runs.back().second == ph.bg[i]) runs.back().first++;
    else runs.push_back(std::make_pair(1, ph.bg[i]));
  }
  o << " " << runs.size();
  for (int i = 0; i < runs.size(); i++) {
    o << " " << runs[i].first << " " << std::hex << runs[i].second << std::dec;
  }
  if (ph.wx >= 0) o << " L " << ph.wx << " " << ph.wy;     // optional: where
  return o.str();
}

bool photo_load_line(std::istream &in, Photo &ph)
{
  int fl = 0;
  in >> ph.number;
  ph.name = load_str(in);
  ph.when = load_str(in);
  in >> ph.w >> ph.h >> fl;
  ph.flash = fl != 0;
  if (ph.w <= 0 || ph.h <= 0 || ph.w > 200 || ph.h > 100) return false;
  std::string chs;
  in >> chs;
  int n = ph.w * ph.h;
  if (chs.size() != n * 2) return false;
  ph.ch.resize(n);
  for (int i = 0; i < n; i++) {
    int a = isdigit(chs[2 * i]) ? chs[2 * i] - '0' : chs[2 * i] - 'a' + 10;
    int b = isdigit(chs[2 * i + 1]) ? chs[2 * i + 1] - '0' : chs[2 * i + 1] - 'a' + 10;
    ph.ch[i] = (unsigned char)(a * 16 + b);
  }
  int nr = 0;
  in >> nr;
  ph.rgb.clear();
  for (int i = 0; i < nr; i++) {
    int cnt;
    unsigned int col;
    in >> cnt >> std::hex >> col >> std::dec;
    for (int k = 0; k < cnt && ph.rgb.size() < n; k++) ph.rgb.push_back(col);
  }
  while (ph.rgb.size() < n) ph.rgb.push_back(BG);
  in >> nr;
  ph.bg.clear();
  for (int i = 0; i < nr; i++) {
    int cnt;
    unsigned int col;
    in >> cnt >> std::hex >> col >> std::dec;
    for (int k = 0; k < cnt && ph.bg.size() < n; k++) ph.bg.push_back(col);
  }
  while (ph.bg.size() < n) ph.bg.push_back(BG);
  while (in.peek() == ' ') in.get();
  if (in.peek() == 'L') {                     // optional: where it was taken
    std::string lt;
    in >> lt >> ph.wx >> ph.wy;
  }
  return !in.fail();
}

// Snakeskin: a harbor buys a print of a place its people have never seen - far
// off, and not one they've bought a picture of already (a 3x3 block of leagues)
int Game::photo_price(int s, const Photo &ph, std::string &why)
{
  why = "";
  if (!worldmap || s < 0 || s >= worldmap->history.settlements.size()) return 0;
  if (ph.wx < 0) {
    why = "nobody can say where it is";
    return 0;
  }
  Point at = worldmap->history.settlements[s].pos;
  int d = rl_dist(at, Point(ph.wx, ph.wy));
  if (d < 12) {
    why = "they know that place";
    return 0;
  }
  int place = (ph.wx / 3) * 1000 + ph.wy / 3;
  if (photos_sold.count(std::make_pair(s, place))) {
    why = "they've bought a picture of there";
    return 0;
  }
  int price = 6 + std::min(d, 120) / 4;
  bool far_kind = worldmap->landmark_at(ph.wx, ph.wy) >= 0 ||
                  worldmap->get_island_id(ph.wx, ph.wy) == 1;    // ruins and the mainland
  if (far_kind) price *= 2;
  price = price * (100 + 5 * player->skills.get_level(SKILL_SPEECH)) / 100;
  return price;
}

void Game::sell_photos(int s)
{
  if (photos.empty() || !worldmap) return;
  int top = 0;
  while (true) {
    Window w(0, 0, TERM_COLS, TERM_ROWS);
    w.clear();
    int W = TERM_COLS - 4;
    w.putstr_n(2, 1, c_ltblue, c_black, W, "PHOTOGRAPHS - %s",
               worldmap->history.settlements[s].name.c_str());
    w.putstr_n(2, 2, c_ltgray, c_black, W, "They pay for pictures of places they've never seen.");
    int rows = std::min(26, TERM_ROWS - 7);          // a-z
    for (int i = 0; i < rows && top + i < photos.size(); i++) {
      const Photo &ph = photos[top + i];
      std::string why;
      int pr = photo_price(s, ph, why);
      std::string line = std::string(1, 'a' + i) + ") #" + std::to_string(ph.number) + " " + ph.name;
      w.putstr_n(2, 4 + i, pr ? c_white : c_dkgray, c_black, 46, "%s", line.c_str());
      if (pr) w.putstr_n(50, 4 + i, c_ltgreen, c_black, 20, "$%d", pr);
      else w.putstr_n(50, 4 + i, c_dkgray, c_black, W - 48, "%s", why.c_str());
    }
    w.putstr_n(2, TERM_ROWS - 2, c_dkgray, c_black, W, "a-%c: look and sell   < >: page   Esc: done",
               'a' + std::min(rows, (int)photos.size() - top) - 1);
    w.refresh();
    long ch = input();
    if (ch == KEY_ESC) return;                       // (q is a photo's letter)
    if (ch == '>' && top + rows < photos.size()) top += rows;
    if (ch == '<') top = std::max(0, top - rows);
    int i = ch - 'a';
    if (i < 0 || i >= rows || top + i >= photos.size()) continue;
    Photo &ph = photos[top + i];
    std::string why;
    int pr = photo_price(s, ph, why);
    if (!pr) continue;
    draw_photo(ph, "y: sell a print for $" + std::to_string(pr) + "   Esc: keep it");
    long k = input();
    if (k != 'y' && k != 'Y') continue;
    cash += pr;
    photos_sold.insert(std::make_pair(s, (ph.wx / 3) * 1000 + ph.wy / 3));
    player->practice_skill(SKILL_BARTER, 1 + pr / 40);
    add_msg("You sell a print of %s for $%d.", ph.name.c_str(), pr);
  }
}
