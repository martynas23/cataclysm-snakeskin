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
#include <cmath>
#include <sstream>
#include <algorithm>

extern int TERM_COLS, TERM_ROWS;
std::string save_str(const std::string &s);
std::string load_str(std::istream &in);

int PHOTO_DEBUG_COL = -1;   // {raydbg:col}: log what that column's ray meets
int PHOTO_TINT_ALL = 1;     // every cell gets a dim backdrop of its own colour ({tintall:0}: sky only)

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
const unsigned int MASKS[] = { 0xD3D1C7, 0x2C2C2A, 0xA32D2D, 0xD3D1C7 };
const unsigned int DUSTERS[] = { 0x633806, 0x412402, 0x444441, 0x854F0B };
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
      L.hat = PICK(MASKS, (fh >> 7) + (h >> 13) % 2);
      L.coatc = PICK(DUSTERS, (fh >> 3) + (h >> 11) % 2);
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
  unsigned int leaf;
  int id;
};

// What a tile is to the camera
enum { T_FLOOR, T_WALL, T_FENCE, T_GLASS, T_BUSH, T_TREE };

struct Tile_look {
  int kind;
  float h;              // slab height, world units
  bool stops;           // the ray goes no further
  unsigned int rgb;
  unsigned char ch;     // floor character
  int water;            // 0 no, 1 shallow, 2 deep
  bool indoors;
  int tree;
  int tex;              // 0 plain, 1 boards, 2 stone, 3 brick/blocks, 4 furniture, 5 shelves
};

Tile_look classify(Tile* t)
{
  Tile_look L;
  L.kind = T_FLOOR; L.h = 0; L.stops = false; L.rgb = 0x5F5E5A; L.ch = '.';
  L.water = 0; L.indoors = false; L.tree = 0; L.tex = 0;
  if (!t || !t->terrain) return L;
  Terrain* ter = t->terrain;
  const std::string &n = ter->name;
  glyph g = ter->sym;
  L.rgb = nc_rgb(g.fg);
  L.ch = (g.symbol > 32 && g.symbol < 127) ? (unsigned char)g.symbol : '.';
  L.indoors = ter->has_flag(TF_INDOORS);
  if (ter->has_flag(TF_WATER)) {
    L.water = has(n, "deep") ? 2 : 1;
    return L;
  }
  if (is_tree_name(n) || n == "cactus") {
    L.kind = T_TREE;
    L.tree = n == "small tree" ? 1 : n == "dead tree" ? 2 : n == "cactus" ? 3 : 0;
    return L;
  }
  if (n == "tall grass" || n == "underbrush" || n == "hedge" || n == "blueberry bush") {
    L.kind = T_BUSH;
    L.h = n == "hedge" ? 0.7f : n == "tall grass" ? 0.55f : 0.4f;
    return L;
  }
  int furn_h = 0;
  if (t->furniture.is_real() && t->furniture.move_cost() == 0) {
    furn_h = t->furniture.get_height();
    if (furn_h <= 0 || furn_h > 100) furn_h = 50;
  }
  bool solid = ter->movecost == 0;
  if (!solid && furn_h > 0) {
    L.kind = T_WALL;
    L.h = furn_h / 100.0f * WALL;
    glyph fg = t->furniture.get_glyph();
    L.rgb = nc_rgb(fg.fg);
    L.tex = 4;
    return L;
  }
  if (!solid || has(n, "banner") || has(n, "pennant") || has(n, "flag") || has(n, "standard")) {
    return L;
  }
  int h = ter->height;
  if (h <= 0 || h > 100) h = 100;
  if (n == "boulder") h = 35;
  if (n == "grave") h = 30;
  L.h = h / 100.0f * WALL;
  if (has(n, "fence") || has(n, "railing")) {
    L.kind = T_FENCE;
    return L;
  }
  if (has(n, "glass") || n == "window") {
    L.kind = T_GLASS;
    return L;
  }
  L.kind = T_WALL;
  bool structure = has(n, "wall") || has(n, "door") || has(n, "column") || has(n, "palisade") ||
                   has(n, "stockade") || n == "boulder" || n == "grave" || has(n, "rubble");
  if (!structure && (has(n, "shel") || has(n, "rack") || has(n, "bookcase"))) L.tex = 5;
  else if (!structure && L.indoors) L.tex = 4;
  else if (has(n, "wood") || has(n, "log") || has(n, "plank") || has(n, "door") || has(n, "stockade")) L.tex = 1;
  else if (has(n, "packed earth") || has(n, "root-bound") || n == "buried stone" ||
           n == "solid rock" || has(n, "vein") || has(n, "seam") || has(n, "gem pocket")) {
    L.tex = 6;                                  // Snakeskin: bare earth or rock, not masonry
    if (has(n, "earth")) L.rgb = 0x7A5634;
    else if (n == "buried stone") L.rgb = 0x8A7A68;
    else if (n == "solid rock") L.rgb = 0x6E6B64;
  }
  else if (has(n, "stone") || n == "boulder" || has(n, "rock")) L.tex = 2;
  else if (has(n, "brick") || has(n, "concrete") || has(n, "wall")) L.tex = 3;
  L.stops = L.h > EYE + 0.1f && ter->has_flag(TF_OPAQUE);
  if (n == "window frame") L.stops = false;
  return L;
}

} // namespace

// ---- Rendering --------------------------------------------------------------
Photo Game::render_photo()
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
  bool inside = here && here->terrain && here->terrain->has_flag(TF_INDOORS);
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
    if (dist > (flash ? std::max(V, FLASH_REACH) : V) + 0.5f) continue;
    Sprite s;
    s.x = e->pos.x + 0.5f; s.y = e->pos.y + 0.5f; s.kind = 0;
    s.look = look_for(*this, e);
    s.id = e->uid;
    s.tree = 0; s.leaf = 0;
    sprites.push_back(s);
    float inv = 1.0f / (plx * fy - fx * ply);
    float tx = inv * (fy * sx - fx * sy), ty = inv * (-ply * sx + plx * sy);
    if (ty > 0.3f && fabs(tx / ty) < 0.3f && ty < best_d) {
      best_d = ty;
      focus = s.look;
    }
  }
  int hz = PH / 2, tilt = 0;
  if (best_d < INF && focus.h < 0.9f && hz + KP * EYE / best_d > PH - 1) {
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
        tl.kind = T_WALL; tl.h = 0.45f; tl.rgb = 0x854F0B; tl.stops = false;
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
          if (s.leaf == 0x639922) s.leaf = 0x97C459;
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
      Tile_look tl = classify(t);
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
        const std::string &tn = t->terrain->name;
        bool roofed = under || t->terrain->has_flag(TF_INDOORS) ||
                      ((has(tn, "wall") || tn == "window" || has(tn, "door")) && !has(tn, "stone wall") &&
                       !has(tn, "fence") && t->terrain->height >= 100);
        if (!roofed) continue;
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
      for (int r = t0; r <= b0; r++) {
        float hv = (bf - (r + 0.5f)) / std::max(0.01f, bf - tf);   // 0 bottom .. 1 top
        unsigned char ch = shade[lv];
        unsigned int col = base;
        if (s.tl.kind == T_FENCE) {
          float ph = s.u * 3 - floor(s.u * 3);
          bool post = ph < 0.28f;
          bool rail = fabs(hv - 0.3f) < 0.07f || fabs(hv - 0.8f) < 0.07f;
          if (!post && !rail) continue;
          ch = post ? (lv < 2 ? GL_FULL : '|') : '=';
        } else if (s.tl.kind == T_GLASS) {
          // a slim frame: sill, head and jambs, the rest glass
          float jamb = std::max(0.03f, 0.5f / std::max(1.0f, KP / s.d));   // never under a cell
          bool frame = hv < 0.12f || hv > 0.93f || s.u < jamb || s.u > 1 - jamb;
          ch = lv < 3 ? GL_FULL : GL_DARK;          // painted frame
          col = mixc(s.side ? 0xB4B2A9 : 0xD3D1C7, BG, std::min(0.6f, s.d / 14));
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
          int gx = (int)floor(s.u * 7), gy = (int)floor(hv * 11);
          float v = h01(gx + s.side * 31, gy, 15), v2 = h01(gx, gy + 17, 16);
          if (v < 0.14f)      { ch = GL_MED; col = mixc(base, BG, 0.45f); }     // hollows
          else if (v < 0.24f) { ch = ':'; col = mixc(base, 0xF1EFE8, 0.25f); }  // grit
          else if (v < 0.28f) { ch = 'o'; col = s.tl.rgb == 0x7A5634 ? 0x9C968C : mixc(base, 0xF1EFE8, 0.35f); }
          else { ch = GL_FULL; col = mixc(base, v2 < 0.5f ? BG : 0xF1EFE8, v2 < 0.5f ? 0.18f * v2 : 0.08f); }
          if (s.tl.rgb != 0x7A5634 && s.tl.rgb != 0x8A7A68 && s.tl.rgb != 0x6E6B64 &&
              h01(gx, gy, 18) < 0.3f) { ch = '*'; col = mixc(s.tl.rgb, 0xF1EFE8, 0.2f); }  // a vein's glint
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
          if (w_snow || winter) col = 0xF1EFE8;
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
      k.spr = ch > GL_DOT;
    };
    float rpu = KP / ty, cpu = PW / (2 * FOV * ty);
    if (s.kind == 1) {
      float th = s.tree == 1 ? 1.1f : s.tree == 3 ? 0.9f : 2.0f;
      float hr = KP * th / ty;
      unsigned int leaf = (w_snow || winter) ? 0xF1EFE8 : s.leaf;
      if (s.tree == 2 || s.tree == 3) {          // dead tree, cactus: a trunk and arms
        unsigned int col = s.tree == 3 ? 0x639922 : 0x854F0B;
        int top = (int)floor(botY - hr), half = std::max(1, (int)(0.25f * th * cpu));
        for (int r = std::max(0, top); r < std::min(PH, (int)ceil(botY)); r++) {
          float v = (r + 0.5f - (botY - hr)) / hr;
          for (int c = (int)(scx - half); c <= (int)(scx + half); c++) {
            float u = (c + 0.5f - scx) / cpu / th;
            bool trunk = fabs(u) < 0.05f;
            bool arm = seg(fabs(u), v, 0.0f, 0.45f, 0.18f, 0.25f, 0.03f) ||
                       (s.tree == 3 && fabs(fabs(u) - 0.18f) < 0.04f && v > 0.15f && v < 0.3f);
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
            if (el(u, v, 0, 0.33f, 0.3f + bump, 0.33f + bump)) {
              set(r, c, rv < 0.3f ? '@' : rv < 0.6f ? '%' : '*', rv < 0.5f ? leaf : mixc(leaf, BG, 0.35f));
            } else if (fabs(u) < 0.035f && v > 0.55f) {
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

// Haze, dark and flash
  unsigned int fogt = night ? BG : haze;
  for (int r = 0; r < PH; r++) {
    for (int c = 0; c < PW; c++) {
      Cell &k = CELL(r, c);
      if (under && k.d >= INF) {                    // no sky down here: dark past the flash
        k.ch = ' '; k.fg = BG; k.bg = BG; k.part = false; k.spr = false;
        continue;
      }
      if (k.d >= INF) continue;
      if (flash && k.d < (w_fog ? 2.6f : FLASH_REACH)) continue;
      if (k.d > V) {
        float v = h01(r, c, 3);
        if (!night && !flash) k.bg = mixc(BG, haze, w_fog ? 0.42f : 0.22f);
        if (!night && !flash && v < (w_fog ? 0.8f : 0.45f)) {
          k.ch = (w_fog && v < 0.3f) ? ':' : GL_DOT;
          k.fg = haze;
        } else {
          k.ch = ' ';
          k.d = INF;
        }
      } else if (k.d > V * 0.5f) {
        float f = (k.d - V * 0.5f) / (V * 0.5f);
        k.fg = mixc(k.fg, w_fog ? 0x888780 : fogt, f * 0.85f);
        if (!night) k.bg = mixc(k.bg, mixc(BG, haze, w_fog ? 0.42f : 0.22f), f);
      }
    }
  }
  for (int r = 0; r < PH; r++) {
    for (int c = 0; c < PW; c++) {
      Cell &k = CELL(r, c);
      float v = h01(r, c, 7), pd = 0.35f + h01(r, c, 11) * 11;
      if (flash) {
        k.bg = mixc(k.bg, BG, 0.6f);
        float ex = (c - PW / 2.0f) / (PW / 2.0f), ey = (r - PH / 2.0f) / (PH / 2.0f);
        float vig = 1 - 0.3f * (ex * ex + ey * ey);
        if (k.d < INF) {
          float reach = w_fog ? 2.6f : FLASH_REACH;
          float b = std::max(0.0f, 1 - (k.d - 0.9f) / reach) * vig;
          if (b > 0.82f) k.fg = mixc(k.fg, 0xFFFFFF, (b - 0.82f) * 2.2f);
          else k.fg = mixc(k.fg, BG, (1 - b / 0.82f) * 0.95f);
          if (b < 0.06f) k.ch = ' ';
          if (w_fog && k.ch != ' ') k.fg = mixc(k.fg, 0xD3D1C7, 0.3f * vig * std::min(1.0f, k.d / 2));
        } else {
          k.fg = mixc(k.fg, BG, 0.55f);
        }
        if (w_fog && (k.d >= INF || k.ch == ' ') && v < 0.4f * vig * vig) {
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
  Photo ph = render_photo();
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
    int rows = TERM_ROWS - 7;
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
    if (ch == KEY_ESC || ch == 'q') return;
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
