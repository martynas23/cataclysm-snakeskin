#include "game.h"
#include "monster.h"
#include "files.h"
#include "catacurse.h"
#include "emblem.h"
#include "history.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <map>
#include <set>
#include <cmath>
bool crop_look(int ax, int ay, int &kind, int &stage, bool &wet);   // farming.cpp
bool rack_look(int ax, int ay, int az, int &kind, int &pieces, int &cured, bool &rotten);  // curing.cpp

/* Snakeskin: tiles.
 *
 * Draws the local map view with a CDDA-format tileset (ChestHole, from CDDA
 * 0.C, CC-BY-SA 3.0 - see gfx/ChestHole/CREDITS.txt).  The HUD and menus stay
 * text.  gfx/<set>/tiles.idx comes from tools/convert_tileset.py.
 *
 * What gets which tile: data/tiles_map.txt maps Snakeskin names to tile ids
 * ("terrain: deep salt water = t_swater_dp").  An alias can stack layers with
 * '+' ("t_swater_sh+f_rubble_rock") or be "none" (draw nothing).  Anything not
 * listed tries the obvious CDDA id (t_<name>, f_<name>, mon_<name>,
 * fd_<name>, <item name>), and anything still without a tile is drawn as its
 * usual letter from the tileset's ASCII sheet.  tools/tile_audit.py lists
 * what every thing resolves to.
 *
 * Things that join up (walls, fences, water, grass, docks) use the tileset's
 * multitile pieces, picked and turned from their neighbours, the way CDDA
 * does it.  Doors and windows turn to sit in their wall, and "_h" ids switch
 * to their "_v" twin in north-south runs.  Boats, the wake and ripples are
 * drawn by hand, since the tileset has no boats.
 *
 * ` toggles tiles and ASCII; [ ] and z zoom.
 */

bool TILES_MODE = false;
int TILE_ZOOM = 24;

namespace {

struct Tile_ref
{
  int fg, bg;
  bool rotates;
  Tile_ref(int F = -1, int B = -1, bool R = false) : fg(F), bg(B), rotates(R) { }
};

struct Tileset
{
  bool loaded;
  int tw, th;
  std::map<std::string, Tile_ref> ids;
  std::map<std::string, std::string> alias;   // "kind:name" -> tile id(s)
  std::map<std::string, std::vector<std::string> > cache;  // "kind:name" ->
  Tileset() : loaded(false), tw(24), th(24) { }
};

Tileset TS;

const int SHEET_TILES = 0, SHEET_FALLBACK = 1;

std::string norm(std::string s)
{
  std::string r;
  for (int i = 0; i < s.size(); i++) {
    char c = s[i];
    if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
    if (c == ' ' || c == '-') c = '_';
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') r += c;
  }
  return r;
}

// ASCII sheet: 256 glyphs per colour block, in CDDA's colour order
int fallback_index(long sym, nc_color fg)
{
  const int offset[16] = {
    0,    512, 1024, 1280, 1536, 1792, 2048, 2304,   // black ltgray red green blue cyan magenta brown
    768,  256, 2560, 2816, 3072, 3328, 3584, 3840    // dkgray white ltred ltgreen ltblue ltcyan pink yellow
  };
  switch (sym) {                     // line drawing -> CP437 box characters
    case LINE_XOXO: sym = 179; break;
    case LINE_OXOX: sym = 196; break;
    case LINE_XXOO: sym = 192; break;
    case LINE_OXXO: sym = 218; break;
    case LINE_OOXX: sym = 191; break;
    case LINE_XOOX: sym = 217; break;
    case LINE_XXXO: sym = 195; break;
    case LINE_XXOX: sym = 193; break;
    case LINE_XOXX: sym = 180; break;
    case LINE_OXXX: sym = 194; break;
    case LINE_XXXX: sym = 197; break;
    default: break;
  }
  if (sym < 0 || sym > 255) sym = '?';
  return offset[fg & 15] + sym;
}

// Which things join up with which.  0 = only with the same thing.
int connect_group(const std::string &name)
{
  if (name.find("water") != std::string::npos || name == "reef") return 1;
  if (name.find("fence") != std::string::npos ||
      name.find("railing") != std::string::npos) return 2;
  if (name.find("wall") != std::string::npos ||
      name.find("door") != std::string::npos ||
      name.find("window") != std::string::npos ||
      name.find("column") != std::string::npos) return 3;
  if (name == "packed earth" || name == "buried stone" ||       // Snakeskin: the ground
      name == "root-bound earth") return 4;
  return 0;
}

// Resolve a Snakeskin thing to the tile ids drawn for it (bottom first).
// An empty list means "no tile, draw the letter"; a list holding "" means
// "draw nothing".
const std::vector<std::string>& resolve(const std::string &kind,
                                        const std::string &name)
{
  std::string key = kind + ":" + name;
  std::map<std::string, std::vector<std::string> >::iterator c =
    TS.cache.find(key);
  if (c != TS.cache.end()) {
    return c->second;
  }
  std::vector<std::string> found;
  std::vector<std::string> tries;
  if (TS.alias.count(key)) {
    tries.push_back(TS.alias[key]);
  }
  std::string n = norm(name);
  if (kind == "terrain")   tries.push_back("t_" + n);
  if (kind == "furniture") tries.push_back("f_" + n);
  if (kind == "monster")   tries.push_back("mon_" + n);
  if (kind == "field")     tries.push_back("fd_" + n);
  if (kind == "item" || kind == "special") tries.push_back(n);
  for (int i = 0; i < tries.size() && found.empty(); i++) {
    if (tries[i] == "none") {
      found.push_back("");
      break;
    }
    std::vector<std::string> layers;
    std::string t = tries[i];
    bool ok = true;
    size_t start = 0;
    while (start <= t.size()) {
      size_t plus = t.find('+', start);
      std::string id = t.substr(start, plus == std::string::npos ?
                                       std::string::npos : plus - start);
      if (!TS.ids.count(id) && id.compare(0, 5, "boat_") != 0 &&
          id.compare(0, 5, "draw_") != 0) {
        ok = false;
      }
      layers.push_back(id);
      if (plus == std::string::npos) break;
      start = plus + 1;
    }
    if (ok) {
      found = layers;
    }
  }
  return TS.cache.insert(std::make_pair(key, found)).first->second;
}

int TW_DRAW = 24, TH_DRAW = 24;   // drawn size of a tile, in pixels

// Snakeskin: set around the ground pass.  TILE_SEASON is "_season_winter"
// etc. (the tileset's seasonal sprites are used where they exist),
// TILE_PICKED asks for the "_harvested" sprite of a fruit tree or bush, and
// TILE_UPPER marks a layer stacked on ground (drawn without its own
// background, so a cactus stands on sand rather than on a dirt square).
std::string TILE_SEASON;
bool TILE_PICKED = false, TILE_UPPER = false, TILE_ON_GROUND = false;
std::set<std::string> LETTERS_DRAWN;   // Snakeskin: what's been drawn as a letter, for the test log
Point TILE_AT(0, 0);    // Snakeskin: absolute x,y of the tile being drawn (seamless textures)

void blit_ref(const Tile_ref &r, int px, int py, int rot)
{
// (an upper layer drawn with its background only when that's all it has: the
// tileset's traps, tr_snare and the rest, keep their sprite there)
  if (r.bg >= 0 && (!TILE_UPPER || r.fg < 0)) tiles_blit(SHEET_TILES, r.bg, TS.tw, TS.th, px, py,
                                           TW_DRAW, TH_DRAW, 0);
  if (r.fg >= 0) tiles_blit(SHEET_TILES, r.fg, TS.tw, TS.th, px, py,
                            TW_DRAW, TH_DRAW, rot);
}

// Neighbour bits: 1 north, 2 east, 4 south, 8 west.
// Pick the multitile piece and its quarter turns (clockwise).  The pieces are
// drawn as: end_piece joining south, edge running north-south, corner joining
// south and east, t_connection open to south, east and west.
void piece_for(int mask, std::string &piece, int &rot)
{
  bool n = mask & 1, e = mask & 2, s = mask & 4, w = mask & 8;
  int count = n + e + s + w;
  rot = 0;
  if (count == 0) {
    piece = "unconnected";
  } else if (count == 4) {
    piece = "center";
  } else if (count == 1) {
    piece = "end_piece";
    rot = s ? 0 : w ? 1 : n ? 2 : 3;
  } else if (count == 2 && n == s) {
    piece = "edge";
    rot = (n && s) ? 0 : 1;
  } else if (count == 2) {
    piece = "corner";
    rot = (s && e) ? 0 : (s && w) ? 1 : (n && w) ? 2 : 3;
  } else {
    piece = "t_connection";
    rot = !n ? 0 : !e ? 1 : !s ? 2 : 3;
  }
}

// Draw one tile id, joined to its neighbours (mask) where it can be
// Snakeskin: a pier, drawn by hand so it fills the tile (the tileset's
// pier pieces are a narrow walkway).  Planks run across the walkway; the
// sides open to the water get a dark edge and a post at each end.
void draw_pier_tile(int px, int py, int mask)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  bool ns = (mask & 5) && !(mask & 10);       // a north-south run
  bool n = mask & 1, e = mask & 2, s = mask & 4, w = mask & 8;
  float sc = T / 24.0f;
  int plank = std::max(3, (int)(5 * sc));
  for (int y = 0; y < T; y++) {
    int yy = py + y;
    if (yy < 0 || yy >= bh) continue;
    for (int x = 0; x < T; x++) {
      int xx = px + x;
      if (xx < 0 || xx >= bw) continue;
      int across = ns ? y : x;                 // planks laid across the run
      int k = across / plank;
      int shade = (k % 3 == 0) ? 10 : (k % 3 == 1) ? 0 : -8;
      int r = 128 + shade, g = 90 + shade, b = 54 + shade;
      if (across % plank == 0) { r -= 46; g -= 36; b -= 26; }   // gaps
// Dark edge where the pier meets water
      int edge = std::max(1, (int)(2 * sc));
      bool open_edge = (!n && y < edge) || (!s && y >= T - edge) ||
                       (!w && x < edge) || (!e && x >= T - edge);
      if (open_edge) { r = 52; g = 34; b = 20; }
      buf[yy * bw + xx] = (r << 16) | (g << 8) | b;
    }
  }
// Posts at the corners of open sides
  int pr = std::max(2, (int)(2.5f * sc));
  int cx[4] = { 0, T - 1, 0, T - 1 }, cy[4] = { 0, 0, T - 1, T - 1 };
  bool want[4] = { !n || !w, !n || !e, !s || !w, !s || !e };
  for (int c = 0; c < 4; c++) {
    if (!want[c]) continue;
    for (int dy = -pr; dy <= pr; dy++) {
      for (int dx = -pr; dx <= pr; dx++) {
        if (dx * dx + dy * dy > pr * pr) continue;
        int xx = px + cx[c] + dx + (cx[c] == 0 ? pr : -pr);
        int yy = py + cy[c] + dy + (cy[c] == 0 ? pr : -pr);
        if (xx < 0 || yy < 0 || xx >= bw || yy >= bh) continue;
        buf[yy * bw + xx] = (dx * dx + dy * dy < (pr - 1) * (pr - 1)) ?
                            0x5A3A22 : 0x2A1A10;
      }
    }
  }
}

// Snakeskin: the mark on a tree a note tells of (notes.cpp), over its sprite:
// split and burnt down one side, a cross cut in the bark, a red rag tied round
void draw_tree_mark(int px, int py, const std::string &kind)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  const float U = TW_DRAW / 16.0f;                 // drawn on a 16 x 16 grid
  static const char* STRUCK[16] = {
    "................", ".......k........", "......kyk.......", "......kyk.......",
    ".......kyk......", ".......kyk......", "......kyk.......", "......kyk.......",
    ".......kyk......", ".......kyk......", "......kkyk......", "......kyk.......",
    ".......kk.......", "................", "................", "................" };
  static const char* CROSS[16] = {
    "................", "................", "................", "................",
    "................", "................", "...kk......kk...", "...kwk....kwk...",
    "....kwk..kwk....", ".....kwkkwk.....", "......kwwk......", ".....kwkkwk.....",
    "....kwk..kwk....", "...kwk....kwk...", "...kk......kk...", "................" };
  static const char* RAG[16] = {
    "................", "................", "................", "................",
    "................", "................", "................", "................",
    "....kkkkkkkk....", "...krrrrrrrrk...", "...kRRRRrrRRk...", "....kkkrrkkkk...",
    "......krRk......", ".....krrk.......", ".....kRk........", "......k........." };
  const char** art = kind == "draw_mark_struck" ? STRUCK : kind == "draw_mark_cross" ? CROSS : RAG;
  for (int y = 0; y < TH_DRAW; y++) {
    for (int x = 0; x < TW_DRAW; x++) {
      int X = px + x, Y = py + y;
      if (X < 0 || Y < 0 || X >= bw || Y >= bh) continue;
      char c = art[std::min(15, (int)(y / U))][std::min(15, (int)(x / U))];
      if (c == '.') continue;
      buf[Y * bw + X] = c == 'k' ? 0x1C1712 : c == 'y' ? 0xF0C878 : c == 'w' ? 0xEBD3A0 :
                        c == 'r' ? 0xD23A2E : 0x9C2119;
    }
  }
}

// Snakeskin: a boulder, drawn by hand - the tileset gives boulders and rubble
// the same heap of stones.  One big lumpy rock lit from the upper left, with
// speckles, a crack, a dark outline and a shadow on the ground below it.
void draw_boulder_tile(int px, int py)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  float cx = T * 0.5f, cy = T * 0.54f, rx = T * 0.44f, ry = T * 0.38f;
  for (int y = 0; y < T; y++) {
    int yy = py + y;
    if (yy < 0 || yy >= bh) continue;
    for (int x = 0; x < T; x++) {
      int xx = px + x;
      if (xx < 0 || xx >= bw) continue;
      float fx = (x + 0.5f - cx) / rx, fy = (y + 0.5f - cy) / ry;
      float ang = std::atan2(fy, fx);
      float lump = 1.0f + 0.06f * std::sin(ang * 3.0f + 0.7f) + 0.04f * std::sin(ang * 5.0f);
      float d = std::sqrt(fx * fx + fy * fy) / lump;
      unsigned int &dst = buf[yy * bw + xx];
      if (d > 1.0f) {
// The shadow it throws, low and to the right
        float sx = (x + 0.5f - cx - T * 0.06f) / (rx * 1.02f);
        float sy = (y + 0.5f - cy - T * 0.12f) / (ry * 0.95f);
        if (sx * sx + sy * sy <= 1.0f) dst = (dst >> 1) & 0x7F7F7F;
        continue;
      }
      if (d > 1.0f - std::max(1.0f, T / 18.0f) / ry) {                 // outline
        dst = 0x2B2925;
        continue;
      }
      float nz = std::sqrt(std::max(0.0f, 1.0f - d * d));
      float lit = -0.55f * fx - 0.65f * fy + 0.55f * nz;            // light from upper left
      int shade = (int)(lit * 70.0f);
      unsigned int hsh = (unsigned int)(x * 73856093u) ^ (unsigned int)(y * 19349663u);
      int speck = (int)(hsh % 17) - 8;
      if (hsh % 23 == 0) speck -= 22;
      int r = 120 + shade + speck, g = 116 + shade + speck, b = 108 + shade + speck;
// A crack across the face
      float crack = fx - 0.35f * fy - 0.25f + 0.08f * std::sin(fy * 9.0f);
      if (std::fabs(crack) < 0.07f && fy > -0.55f && fy < 0.15f) { r -= 34; g -= 34; b -= 30; }
      r = std::max(0, std::min(255, r));
      g = std::max(0, std::min(255, g));
      b = std::max(0, std::min(255, b));
      dst = (r << 16) | (g << 8) | b;
    }
  }
}

// Snakeskin: a dry-stone wall, drawn by hand (the tileset's "rock wall" is a
// white lattice).  Staggered grey blocks with dark mortar, a light top edge on
// each, joined to neighbouring walls; open sides get a dark outline and the
// south face a shadow band, so it stands up off the ground.  half: a low wall
// (the lower part only).
void draw_stone_wall_tile(int px, int py, int mask, bool half)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  bool n = mask & 1, e = mask & 2, s = mask & 4, w = mask & 8;
  int rows = 3, rh = std::max(3, T / rows), bwid = std::max(4, T / 2);
  int mortar = std::max(1, T / 24);
  int edge = std::max(1, T / 14), shadow = std::max(2, T / 7);
  int top = half ? T * 2 / 5 : 0;
  for (int y = top; y < T; y++) {
    int yy = py + y;
    if (yy < 0 || yy >= bh) continue;
    int row = y / rh, yin = y % rh;
    int off = (row % 2) ? bwid / 2 : 0;
    for (int x = 0; x < T; x++) {
      int xx = px + x;
      if (xx < 0 || xx >= bw) continue;
      int xb = (x + off) % T, col = (x + off) / bwid, xin = xb % bwid;
// Each block a slightly different grey
      unsigned int hsh = (unsigned int)(row * 7919 + col * 104729 + (off ? 31 : 0));
      int shade = (int)(hsh % 23) - 11;
      int r = 132 + shade, g = 128 + shade, b = 118 + shade;
      if (yin < mortar || xin < mortar) { r = 62; g = 58; b = 52; }      // mortar
      else if (yin < mortar + std::max(1, T / 16)) { r += 22; g += 22; b += 20; }
      else if (yin >= rh - std::max(1, T / 16)) { r -= 18; g -= 18; b -= 16; }
// Open sides: an outline, and a shadow along the south face
      bool out = (!n && y < top + edge) || (!w && x < edge) || (!e && x >= T - edge);
      if (!s && y >= T - shadow) { r = r * 45 / 100; g = g * 45 / 100; b = b * 45 / 100; }
      if (out) { r = 40; g = 38; b = 34; }
      buf[yy * bw + xx] = (r << 16) | (g << 8) | b;
    }
  }
}

// Snakeskin: the walls and floors each kind of faction builds with, on the
// tileset's 24-pixel grid.  Joined like the stone wall: open sides outlined, a
// shadow along the south face.
void draw_built_tile(const std::string &kind, int px, int py, int mask)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  bool n = mask & 1, e = mask & 2, s = mask & 4, w = mask & 8;
  bool wall = kind.compare(0, 5, "wall_") == 0;
  std::string k = kind.substr(kind.find('_') + 1);
  for (int py0 = 0; py0 < T; py0++) {
    int yy = py + py0;
    if (yy < 0 || yy >= bh) continue;
    int y = py0 * 24 / T;
    for (int px0 = 0; px0 < T; px0++) {
      int xx = px + px0;
      if (xx < 0 || xx >= bw) continue;
      int x = px0 * 24 / T;
      int wx = TILE_AT.x * 24 + x, wy = TILE_AT.y * 24 + y;      // unbroken across tiles
      unsigned int hs = ((unsigned int)wx * 73856093u) ^ ((unsigned int)wy * 19349663u);
      hs = (hs ^ (hs >> 13)) * 1274126177u;
      int grit = (int)((hs >> 16) % 9) - 4;
      int r = 0, g = 0, b = 0;
      if (k == "mudbrick") {                       // daub over brick, worn through in places
        r = 190; g = 148; b = 98;
        int row = y / 6, xo = (wx + (row % 2) * 6) % 12;
        bool joint = y % 6 == 5 || xo == 0;
        unsigned int patch = ((unsigned int)(wx / 7) * 2654435761u) ^ ((unsigned int)(wy / 6) * 40503u);
        if ((patch >> 9) % 3 == 0) {
          if (joint) { r -= 46; g -= 42; b -= 34; } else { r -= 10; g -= 12; b -= 14; }
        }
        if (hs % 41 == 0) { r += 26; g += 24; b += 10; }         // straw
        r += grit * 2; g += grit * 2; b += grit;
      } else if (k == "brick") {
        int row = y / 4, xo = (wx + (row % 2) * 4) % 8;
        unsigned int each = ((unsigned int)((wx + (row % 2) * 4) / 8) * 7919u + (unsigned int)(wy / 4) * 104729u) * 2654435761u;
        int v = (int)((each >> 20) % 27) - 13;
        r = 150 + v; g = 66 + v / 2; b = 50 + v / 2;
        if (y % 4 == 3 || xo == 0) { r = 176; g = 160; b = 142; }
        else if (y % 4 == 0) { r += 16; g += 10; b += 8; }
      } else if (k == "concrete") {
        r = 128; g = 131; b = 130;
        r += grit; g += grit; b += grit;
        if (x == 0 || y == 12) { r -= 34; g -= 34; b -= 32; }     // poured in panels
        if ((x == 5 || x == 18) && (y == 5 || y == 18)) { r = 72; g = 74; b = 74; }
        if (y == 13) { r += 14; g += 14; b += 14; }
      } else if (k == "plaster") {
        r = 226; g = 228; b = 222;
        r += grit; g += grit; b += grit;
        if (!s && y >= 14 && y < 20) { r = 88; g = 142; b = 156; }   // a painted band
      } else if (k == "sheet") {                    // corrugated iron, lapped and rusting
        static const int RIDGE[6] = { 26, 14, -4, -24, -16, 6 };
        int v = RIDGE[wx % 6];
        r = 136 + v; g = 146 + v; b = 150 + v;
        unsigned int each = ((unsigned int)(wx / 6) * 2654435761u) ^ ((unsigned int)(wy / 12) * 40503u);
        each = (each ^ (each >> 13)) * 1274126177u;
        int run = (int)((each >> 16) % 5);                        // rust runs down from the laps
        if (run < 2 && wy % 12 < 5 + run * 5) { r = 142 + v / 2; g = 86 + v / 2; b = 48 + v / 3; }
        if (wy % 12 == 0) { r -= 44; g -= 44; b -= 42; }          // the lap, and its bolts
        if (wy % 12 == 1 && wx % 12 == 3) { r = 214; g = 214; b = 208; }
        r += grit; g += grit; b += grit;
      } else if (k == "canvas") {
        r = 158; g = 142; b = 104;
        int fold = wx % 12;
        int v = fold < 3 ? 16 : fold < 6 ? 6 : fold < 9 ? -8 : -20;
        r += v + grit; g += v + grit; b += v + grit;
        if (y == 5 && wx % 3 != 0) { r -= 50; g -= 48; b -= 40; }    // stitching
      } else if (k == "clay") {
        r = 146 + grit * 2; g = 110 + grit * 2; b = 74 + grit;
        if (hs % 53 == 0) { r -= 26; g -= 24; b -= 18; }
      } else if (k == "tiled") {
        bool light = ((wx / 12) + (wy / 12)) % 2 == 0;
        r = light ? 206 : 150; g = light ? 212 : 176; b = light ? 206 : 178;
        if (x % 12 == 0 || y % 12 == 0) { r -= 40; g -= 40; b -= 38; }
      } else {                                      // a rug: border, then diamonds
        r = 138; g = 34; b = 38;
        int dx = abs(x - 12), dy = abs(y - 12), d = (x < 12 ? 11 - x : x - 12) + (y < 12 ? 11 - y : y - 12);
        if (d < 3) { r = 214; g = 170; b = 84; }
        else if (d < 5) { r = 30; g = 44; b = 78; }
        else if (d == 8 || d == 9) { r = 206; g = 158; b = 80; }
        else if (d >= 18) { r = 30; g = 44; b = 78; }
        (void)dx; (void)dy;
        int in = 99;                                // how far from an open edge
        if (!n) in = std::min(in, y);
        if (!s) in = std::min(in, 23 - y);
        if (!w) in = std::min(in, x);
        if (!e) in = std::min(in, 23 - x);
        if (in == 0) { r = ((x + y) % 2) ? 216 : 96; g = ((x + y) % 2) ? 200 : 72; b = ((x + y) % 2) ? 164 : 52; }
        else if (in <= 2) { r = 30; g = 44; b = 78; }
        else if (in == 3) { r = 214; g = 170; b = 84; }
        r += grit; g += grit; b += grit;
      }
      if (wall) {
        if (!n && y >= 2 && y < 4) { r += 20; g += 20; b += 18; }
        if (!s && y >= 20) { r = r * 50 / 100; g = g * 50 / 100; b = b * 50 / 100; }
        if (k == "mudbrick" && !s && y >= 14 && y < 18 && (x % 12) >= 4 && (x % 12) < 7) {
          r = y == 14 ? 128 : 84; g = y == 14 ? 90 : 56; b = y == 14 ? 54 : 34;    // roof poles
        }
        if ((!n && y < 2) || (!w && x < 2) || (!e && x >= 22)) {
          r = r * 30 / 100; g = g * 30 / 100; b = b * 30 / 100;
        }
      }
      r = std::max(0, std::min(255, r));
      g = std::max(0, std::min(255, g));
      b = std::max(0, std::min(255, b));
      buf[yy * bw + xx] = (r << 16) | (g << 8) | b;
    }
  }
}

// Snakeskin: crops (farming.cpp), drawn by hand over the tilled soil - the
// tileset's plant sprites are the same for every crop.  Soil: dark when
// watered, pale and cracked when dry.  Each crop at each stage (0 sown,
// 1 young, 2 growing, 3 ripe): potatoes as leafy bushes that flower, then yellow
// with tubers showing; carrots as rows of feathery fronds, orange shoulders when
// ripe; cabbages as rosettes closing into round heads; wheat as close green
// blades, then tall stalks, then gold ears.

// Snakeskin: a drying or smoking rack - two posts and rails of branches, and
// what hangs on it: red raw strips, brown cured ones, green-grey if spoiled
void draw_rack_tile(int px, int py)
{
  int kind = 0, pieces = 0, cured = 0;
  bool rotten = false;
  rack_look(TILE_AT.x, TILE_AT.y, GAME.player ? GAME.player->pos.z : 0, kind, pieces, cured, rotten);
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  float sc = T / 24.0f;
  auto put = [&](int x, int y, int r, int g, int b) {
    int xx = px + x, yy = py + y;
    if (x < 0 || y < 0 || x >= T || y >= T || xx < 0 || yy < 0 || xx >= bw || yy >= bh) return;
    buf[yy * bw + xx] = (std::max(0, std::min(255, r)) << 16) |
                        (std::max(0, std::min(255, g)) << 8) | std::max(0, std::min(255, b));
  };
  auto rect = [&](float x0, float y0, float x1, float y1, int r, int g, int b) {
    for (int y = (int)(y0 * sc); y < (int)(y1 * sc + 0.5f); y++)
      for (int x = (int)(x0 * sc); x < (int)(x1 * sc + 0.5f); x++) put(x, y, r, g, b);
  };
  int wr = kind ? 70 : 120, wg = kind ? 52 : 84, wb = kind ? 38 : 48;     // smoked wood is sooty
// shadow, posts, rails
  rect(4, 20, 21, 22, 30, 24, 18);
  rect(3, 4, 5, 21, wr, wg, wb);
  rect(19, 4, 21, 21, wr, wg, wb);
  rect(2, 4, 22, 6, wr + 25, wg + 18, wb + 10);
  rect(3, 11, 21, 12, wr - 10, wg - 8, wb - 6);
  if (kind) rect(11.5f, 6, 12.5f, 20, wr, wg, wb);  // the smoking rack's middle pole
// what hangs there (up to 6 strips under the top rail)
  int show = std::min(6, pieces);
  for (int i = 0; i < show; i++) {
    float x = 6.0f + i * 2.4f;
    bool done = i < cured;
    int r = done ? 168 : 214, g = done ? 92 : 64, b = done ? 46 : 58;
    if (rotten && i == show - 1) { r = 128; g = 150; b = 80; }
    float len = done ? 10.0f : 11.0f;
    rect(x, 6, x + 1.6f, 6 + len, r, g, b);
    rect(x, 6 + len - 1, x + 1.6f, 6 + len, r * 3 / 4, g * 3 / 4, b * 3 / 4);
  }
}

// Snakeskin: traps the tileset has no sprite for (traps.cpp), drawn over the
// ground: a sprung tripwire, a deadfall set and fallen, a net trap set and
// sprung, brushwood in a fire trench, a log slung up in a tree and swung down,
// and iron spikes in a pit.  kind: what follows "draw_trap_" in tiles_map.txt.
void draw_trap_tile(const std::string &kind, int px, int py)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  float sc = T / 24.0f;
  auto put = [&](int x, int y, int r, int g, int b) {
    int xx = px + x, yy = py + y;
    if (x < 0 || y < 0 || x >= T || y >= T || xx < 0 || yy < 0 || xx >= bw || yy >= bh) return;
    buf[yy * bw + xx] = (std::max(0, std::min(255, r)) << 16) |
                        (std::max(0, std::min(255, g)) << 8) | std::max(0, std::min(255, b));
  };
  auto shade = [&](int x, int y, int a) {         // darken what's there (shadows)
    int xx = px + x, yy = py + y;
    if (x < 0 || y < 0 || x >= T || y >= T || xx < 0 || yy < 0 || xx >= bw || yy >= bh) return;
    unsigned int &d = buf[yy * bw + xx];
    int r = ((d >> 16) & 255) * (255 - a) / 255, g = ((d >> 8) & 255) * (255 - a) / 255,
        b = (d & 255) * (255 - a) / 255;
    d = (r << 16) | (g << 8) | b;
  };
  auto rect = [&](float x0, float y0, float x1, float y1, int r, int g, int b) {
    for (int y = (int)(y0 * sc); y < (int)(y1 * sc + 0.5f); y++)
      for (int x = (int)(x0 * sc); x < (int)(x1 * sc + 0.5f); x++) put(x, y, r, g, b);
  };
  // a thick line, in 24-pixel units
  auto line = [&](float x0, float y0, float x1, float y1, float w, int r, int g, int b) {
    float len = std::max(1.0f, std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)));
    int steps = (int)(len * sc * 2) + 1;
    float hw = std::max(0.5f, w * sc * 0.5f);
    for (int i = 0; i <= steps; i++) {
      float t = (float)i / steps, cx = (x0 + (x1 - x0) * t) * sc, cy = (y0 + (y1 - y0) * t) * sc;
      for (int y = (int)(cy - hw); y <= (int)(cy + hw); y++)
        for (int x = (int)(cx - hw); x <= (int)(cx + hw); x++)
          if ((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy) <= hw * hw + 0.3f)
            put(x, y, r, g, b);
    }
  };
  auto oval_shadow = [&](float cx, float cy, float rx, float ry, int a) {
    for (int y = 0; y < T; y++)
      for (int x = 0; x < T; x++) {
        float fx = (x + 0.5f - cx * sc) / (rx * sc), fy = (y + 0.5f - cy * sc) / (ry * sc);
        if (fx * fx + fy * fy <= 1.0f) shade(x, y, a);
      }
  };
  // a log lying from (x0,y0) to (x1,y1): bark, a lighter top, the cut end
  auto log = [&](float x0, float y0, float x1, float y1, float w) {
    line(x0, y0 + 1, x1, y1 + 1, w, 70, 44, 22);
    line(x0, y0, x1, y1, w, 120, 80, 42);
    line(x0, y0 - w * 0.25f, x1, y1 - w * 0.25f, w * 0.35f, 150, 104, 58);
    line(x1, y1, x1 + 0.1f, y1 + 0.1f, w * 1.05f, 196, 160, 100);   // cut end
    line(x1, y1, x1 + 0.1f, y1 + 0.1f, w * 0.45f, 150, 112, 64);
  };
  const int RR = 196, RG = 172, RB = 120;          // rope
  if (kind == "snapped") {
    rect(2, 9, 4, 17, 110, 74, 40);                // stakes
    rect(20, 9, 22, 17, 110, 74, 40);
    line(3, 11, 9, 15, 1, 170, 170, 165);          // the wire, broken and hanging
    line(21, 11, 16, 16, 1, 170, 170, 165);
    rect(10, 16, 12, 19, 90, 160, 170);            // bottles lying where they fell
    rect(13, 18, 16, 20, 90, 160, 170);
    rect(6, 18, 8, 20, 150, 150, 150);
  } else if (kind == "deadfall") {
    oval_shadow(12, 18, 10, 3, 90);
    line(16, 10, 16, 19, 1.4f, 150, 112, 64);      // the prop stick
    line(15, 19, 20, 19, 1.2f, 150, 112, 64);      // the trigger bar
    log(3, 19, 19, 7, 4.5f);                       // the log, propped up
    rect(12, 18, 14, 20, 200, 60, 50);             // bait
  } else if (kind == "fallen") {
    oval_shadow(12, 18, 11, 3, 90);
    log(2, 15, 21, 15, 5);
    line(17, 19, 21, 18, 1.2f, 150, 112, 64);      // the prop, knocked aside
  } else if (kind == "net" || kind == "netheap") {
    bool heap = kind == "netheap";
    if (!heap) {
      line(12, 0, 12, 8, 1, RR, RG, RB);           // the line up into the tree
      for (int i = 0; i < 7; i++) {                // spread flat over the ground
        float o = 5 + i * 2.4f;
        line(o, 8, o, 21, 0.8f, 200, 200, 190);
        line(4, o + 2, 20, o + 2, 0.8f, 200, 200, 190);
      }
    } else {
      oval_shadow(12, 17, 9, 5, 70);
      line(12, 0, 12, 10, 1, RR, RG, RB);
      for (int i = 0; i < 6; i++) {                // gathered up in a heap
        float a = i * 0.52f;
        line(12 - 7 * std::cos(a), 16 - 4 * std::sin(a), 12 + 7 * std::cos(a), 16 + 4 * std::sin(a),
             0.8f, 210, 210, 200);
      }
      for (int i = 0; i < 4; i++) line(6 + i * 3.5f, 11, 7 + i * 3, 20, 0.8f, 180, 180, 172);
    }
  } else if (kind == "brush") {
    oval_shadow(12, 13, 9, 7, 60);
    rect(7, 12, 17, 16, 130, 112, 40);             // oil gleaming in the bottom
    rect(9, 13, 13, 14, 200, 180, 90);
    for (int i = 0; i < 5; i++) {                  // brushwood heaped along the trench
      float y = 7 + i * 2.6f, tilt = (i % 2) ? 2.0f : -1.5f;
      line(4 + (i % 3), y - tilt, 20 - (i % 2) * 2, y + tilt, 1.5f, 104 + i * 6, 70 + i * 4, 38);
      line(9 + i * 2, y, 11 + i * 2, y - 2.5f, 0.8f, 130, 92, 50);   // twigs
    }
  } else if (kind == "log" || kind == "swung") {
    bool swung = kind == "swung";
    if (!swung) {
      oval_shadow(12, 20, 9, 2.5f, 60);
      line(1, 0, 6, 4, 1, RR, RG, RB);              // slung up to one side
      line(14, 0, 18, 4, 1, RR, RG, RB);
      log(4, 5, 19, 4, 4.5f);
      line(12, 4, 12, 21, 0.7f, 170, 170, 165);    // the trip line down to the ground
      rect(9, 20, 15, 21, 150, 150, 145);
    } else {
      oval_shadow(12, 21, 10, 2.5f, 100);
      line(5, 0, 6, 11, 1, RR, RG, RB);            // swung down, hanging low
      line(18, 0, 18, 11, 1, RR, RG, RB);
      log(3, 13, 20, 13, 5);
    }
  } else if (kind == "iron") {
    for (int i = 0; i < 9; i++) {                  // barbed iron points, glinting
      float x = 5 + (i % 3) * 6 + (i / 3 % 2) * 2, y = 8 + (i / 3) * 5;
      line(x, y + 4, x, y, 1.6f, 90, 94, 100);
      line(x - 0.3f, y + 1.5f, x - 0.3f, y, 0.7f, 200, 206, 214);
      put((int)(x * sc), (int)((y - 0.6f) * sc), 235, 240, 245);
    }
  }
}

void draw_crop_tile(int px, int py)
{
  int kind, stage;
  bool wet;
  if (!crop_look(TILE_AT.x, TILE_AT.y, kind, stage, wet)) return;
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  float sc = T / 24.0f;
  auto inb = [&](int x, int y) {
    int xx = px + x, yy = py + y;
    return !(x < 0 || y < 0 || x >= T || y >= T || xx < 0 || yy < 0 || xx >= bw || yy >= bh);
  };
  auto put = [&](int x, int y, int r, int g, int b) {
    if (!inb(x, y)) return;
    buf[(py + y) * bw + px + x] = (std::max(0, std::min(255, r)) << 16) |
                                  (std::max(0, std::min(255, g)) << 8) | std::max(0, std::min(255, b));
  };
  auto mix = [&](int x, int y, int r, int g, int b, int pct) {
    if (!inb(x, y)) return;
    unsigned int c = buf[(py + y) * bw + px + x];
    int r0 = (c >> 16) & 255, g0 = (c >> 8) & 255, b0 = c & 255;
    put(x, y, r0 + (r - r0) * pct / 100, g0 + (g - g0) * pct / 100, b0 + (b - b0) * pct / 100);
  };
// Soil
  for (int y = 0; y < T; y++) {
    for (int x = 0; x < T; x++) {
      if (wet) mix(x, y, 40, 26, 14, 30);
      else mix(x, y, 168, 146, 112, 30);
    }
  }
  if (!wet) {                                  // cracks
    unsigned int h = (unsigned int)(TILE_AT.x * 73856093) ^ (unsigned int)(TILE_AT.y * 19349663);
    for (int k = 0; k < 3; k++) {
      int x = (int)((h >> (k * 5)) % (unsigned)T), y = (int)((h >> (k * 7 + 3)) % (unsigned)T);
      for (int s = 0; s < (int)(5 * sc); s++) {
        put(x, y, 70, 56, 40);
        x += ((h >> (k + s)) & 1) ? 1 : 0;
        y += ((h >> (k + s + 2)) & 1) ? 1 : -1;
      }
    }
  }
  auto blob = [&](float cx, float cy, float r, int cr, int cg, int cb) {   // in 24ths
    float R = r * sc;
    for (int y = (int)((cy - r) * sc) - 1; y <= (int)((cy + r) * sc) + 1; y++) {
      for (int x = (int)((cx - r) * sc) - 1; x <= (int)((cx + r) * sc) + 1; x++) {
        float dx = x + 0.5f - cx * sc, dy = y + 0.5f - cy * sc;
        float d = (dx * dx + dy * dy) / (R * R);
        if (d > 1.0f) continue;
        int lit = (dy < -R * 0.3f) ? 22 : (dy > R * 0.4f ? -26 : 0);
        put(x, y, cr + lit, cg + lit, cb + lit);
      }
    }
  };
  auto line = [&](float x0, float y0, float x1, float y1, int r, int g, int b) {
    int n = std::max(1, (int)(std::max(fabsf(x1 - x0), fabsf(y1 - y0)) * sc * 1.5f));
    for (int i = 0; i <= n; i++) {
      float t = (float)i / n;
      put((int)((x0 + (x1 - x0) * t) * sc), (int)((y0 + (y1 - y0) * t) * sc), r, g, b);
    }
  };
  if (stage == 0) {                            // sown: little dark holes along two furrows
    for (int r = 0; r < 2; r++) {
      for (int k = 0; k < 4; k++) blob(5 + k * 4.7f, 8 + r * 9, 0.9f, 52, 36, 22);
    }
    return;
  }
  if (kind == 0) {                             // potatoes: four bushes
    const float P[4][2] = { { 7, 7 }, { 17, 7 }, { 7, 17 }, { 17, 17 } };
    for (int i = 0; i < 4; i++) {
      float x = P[i][0], y = P[i][1];
      if (stage == 1) {
        blob(x - 1.2f, y, 1.6f, 70, 140, 50); blob(x + 1.2f, y, 1.6f, 70, 140, 50);
        blob(x, y - 1.4f, 1.6f, 84, 154, 58);
      } else if (stage == 2) {
        blob(x - 2, y + 1, 2.6f, 44, 112, 40); blob(x + 2, y + 1, 2.6f, 44, 112, 40);
        blob(x, y - 1.5f, 2.8f, 56, 128, 46);
        put((int)((x - 1) * sc), (int)((y - 2) * sc), 236, 232, 244);
        put((int)((x + 1.5f) * sc), (int)(y * sc), 214, 190, 236);
      } else {
        blob(x - 2, y, 2.4f, 140, 128, 52); blob(x + 2, y, 2.2f, 120, 110, 46);
        blob(x, y - 1.5f, 2.2f, 150, 136, 60);
        blob(x + 1.5f, y + 3, 1.4f, 196, 162, 108);  // a tuber pushing out of the earth
      }
    }
  } else if (kind == 1) {                      // carrots: three rows of fronds
    for (int r = 0; r < 3; r++) {
      for (int k = 0; k < 3; k++) {
        float x = 5 + k * 7, y = 7 + r * 6.5f;
        float h = (stage == 1) ? 2.5f : 5.0f;
        int g = (stage == 1) ? 160 : 140;
        line(x, y, x - 1.8f, y - h, 60, g, 50);
        line(x, y, x, y - h - 0.8f, 70, g + 10, 56);
        line(x, y, x + 1.8f, y - h, 60, g, 50);
        if (stage >= 2) {
          line(x - 1.8f, y - h, x - 2.8f, y - h - 0.8f, 80, g + 20, 60);
          line(x + 1.8f, y - h, x + 2.8f, y - h - 0.8f, 80, g + 20, 60);
        }
        if (stage == 3) blob(x, y + 0.8f, 1.2f, 232, 124, 32);   // orange shoulders
      }
    }
  } else if (kind == 2) {                      // cabbages: four rosettes / heads
    const float P[4][2] = { { 7, 7 }, { 17, 7 }, { 7, 17 }, { 17, 17 } };
    for (int i = 0; i < 4; i++) {
      float x = P[i][0], y = P[i][1];
      if (stage == 1) {
        blob(x - 1.3f, y, 1.3f, 110, 170, 100); blob(x + 1.3f, y, 1.3f, 110, 170, 100);
        blob(x, y - 1.3f, 1.3f, 120, 180, 110); blob(x, y + 1.3f, 1.3f, 100, 160, 92);
      } else if (stage == 2) {
        blob(x, y, 3.4f, 70, 140, 96);
        blob(x, y - 0.3f, 2.0f, 150, 200, 140);
      } else {
        blob(x, y, 4.0f, 62, 126, 100);                   // outer leaves
        blob(x, y - 0.4f, 3.0f, 168, 212, 160);           // the head
        line(x - 1.6f, y - 1.6f, x + 1.0f, y + 1.2f, 120, 176, 128);
      }
    }
  } else {                                     // wheat: close stalks
    for (int k = 0; k < 9; k++) {
      for (int r = 0; r < 3; r++) {
        float x = 2.5f + k * 2.4f + (r & 1), y = 8 + r * 7;
        if (stage == 1) {
          line(x, y, x + 0.4f, y - 3, 92, 168, 62);
        } else if (stage == 2) {
          line(x, y, x + 0.6f, y - 6.5f, 96, 156, 60);
          line(x + 0.6f, y - 6.5f, x + 0.8f, y - 7.5f, 120, 176, 72);
        } else {
          line(x, y, x + 1.2f, y - 6.5f, 200, 168, 74);
          blob(x + 1.4f, y - 7.2f, 1.0f, 222, 186, 92);  // the ear
        }
      }
    }
  }
}

// Snakeskin: graves, drawn by hand over the ground (the tileset has none).
// An old grave: a grey headstone with a rounded top and a grassed-over mound
// below it.  A fresh one: a long mound of turned earth with a wooden cross.
void draw_grave_tile(int px, int py, bool fresh)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  float sc = T / 24.0f;
  auto put = [&](int x, int y, int r, int g, int b) {
    int xx = px + x, yy = py + y;
    if (x < 0 || y < 0 || x >= T || y >= T || xx < 0 || yy < 0 || xx >= bw || yy >= bh) return;
    buf[yy * bw + xx] = (std::max(0, std::min(255, r)) << 16) |
                        (std::max(0, std::min(255, g)) << 8) | std::max(0, std::min(255, b));
  };
  auto shade = [&](int x, int y, int pct) {   // darken what's there
    int xx = px + x, yy = py + y;
    if (x < 0 || y < 0 || x >= T || y >= T || xx < 0 || yy < 0 || xx >= bw || yy >= bh) return;
    unsigned int c = buf[yy * bw + xx];
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    buf[yy * bw + xx] = ((r * pct / 100) << 16) | ((g * pct / 100) << 8) | (b * pct / 100);
  };
// The mound: an oval down the lower part of the tile
  float mcx = T / 2.0f, mcy = T * 0.66f, mrx = T * 0.34f, mry = T * 0.30f;
  for (int y = 0; y < T; y++) {
    for (int x = 0; x < T; x++) {
      float dx = (x + 0.5f - mcx) / mrx, dy = (y + 0.5f - mcy) / mry;
      float d = dx * dx + dy * dy;
      if (d > 1.0f) continue;
      if (fresh) {
        int k = ((x * 7 + y * 13) % 5) * 4;           // clods
        int top = (dy < -0.2f) ? 18 : (dy > 0.55f ? -22 : 0);
        put(x, y, 104 + top + k, 74 + top + k, 46 + top + k / 2);
      } else {
        shade(x, y, dy < -0.3f ? 112 : (dy > 0.5f ? 78 : 92));
      }
    }
  }
  if (fresh) {
// A wooden cross at the head of the mound
    int cx = T / 2, w = std::max(2, (int)(3 * sc));
    int top = (int)(1 * sc), bot = (int)(T * 0.56f), arm = (int)(T * 0.22f);
    int ay = top + (int)(4 * sc);
    for (int y = top; y < bot; y++) {
      for (int x = cx - w / 2 - (w > 1 ? 0 : 0); x < cx - w / 2 + w; x++) {
        put(x, y, 182, 142, 92);
      }
      put(cx - w / 2 + w, y, 58, 38, 20);
    }
    for (int x = cx - arm; x <= cx + arm; x++) {
      for (int y = ay; y < ay + w; y++) put(x, y, 182, 142, 92);
      put(x, ay + w, 58, 38, 20);
    }
    return;
  }
// The headstone: a slab with a rounded top, lit from the upper left
  int sw = (int)(T * 0.42f), sh = (int)(T * 0.50f);
  int x0 = (T - sw) / 2, y0 = (int)(2 * sc), rad = sw / 2;
  for (int y = y0; y < y0 + sh; y++) {
    for (int x = x0; x < x0 + sw; x++) {
      int ry = y - (y0 + rad);
      if (ry < 0) {
        int rx = x - (x0 + rad);
        if (rx * rx + ry * ry > rad * rad) continue;
      }
      bool edge = (x == x0 || x == x0 + sw - 1 || y == y0 + sh - 1);
      if (ry < 0) {
        int rx = x - (x0 + rad);
        edge = edge || (rx * rx + ry * ry > (rad - 1) * (rad - 1));
      }
      int v = 150 - (x - x0) * 30 / std::max(1, sw) - (y - y0) * 20 / std::max(1, sh);
      if (edge) v = 70;
      put(x, y, v, v, v - 6);
    }
  }
// A line cut across it
  int ly = y0 + rad + std::max(1, (int)(2 * sc));
  for (int x = x0 + 3; x < x0 + sw - 3; x++) put(x, ly, 92, 92, 88);
// Its shadow on the grass
  for (int x = x0 + 1; x < x0 + sw + 1; x++) shade(x, y0 + sh, 60);
}

// Snakeskin: a low picket fence, seen from above: weathered white pickets
// with pointed tops along two rails, joined to the fence next door; a post
// where it turns or ends.
void draw_picket_tile(int px, int py, int mask)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  bool n = mask & 1, e = mask & 2, s = mask & 4, w = mask & 8;
  auto put = [&](int x, int y, unsigned int c) {
    int xx = px + x, yy = py + y;
    if (x < 0 || y < 0 || x >= T || y >= T || xx < 0 || yy < 0 || xx >= bw || yy >= bh) return;
    buf[yy * bw + xx] = c;
  };
  const unsigned int WOOD = 0xD8D2C2, LIGHT = 0xF0ECE0, DARK = 0x6A6458, SHADOW = 0x3A4A26;
  int c = T / 2, step = std::max(3, T / 6), pw = std::max(2, T / 10);
// East-west: pickets standing up from a rail across the tile
  if (e || w || (!n && !s)) {
    int x0 = w ? 0 : c - pw, x1 = e ? T : c + pw + 1;
    for (int x = x0; x < x1; x++) {                 // rails, and a shadow under them
      put(x, c - T / 8, DARK);
      put(x, c + T / 8, DARK);
      put(x, c + T / 8 + 2, SHADOW);
    }
    for (int x = x0 + 1; x < x1; x += step) {
      for (int k = 0; k < pw; k++) {
        int top = c - T / 4 + (k == 0 || k == pw - 1 ? 1 : 0);
        for (int y = top; y <= c + T / 6; y++) {
          put(x + k, y, k == 0 ? LIGHT : (k == pw - 1 ? DARK : WOOD));
        }
        put(x + k, c + T / 6 + 1, SHADOW);
      }
    }
  }
// North-south: seen end-on, a line of picket tops down the middle
  if (n || s) {
    int y0 = n ? 0 : c - pw, y1 = s ? T : c + pw + 1;
    for (int y = y0; y < y1; y++) {
      put(c - 1, y, DARK);
      put(c + 2, y, SHADOW);
    }
    for (int y = y0 + 1; y < y1; y += step) {
      for (int k = 0; k < pw; k++) {
        put(c, y + k, LIGHT);
        put(c + 1, y + k, WOOD);
      }
    }
  }
// A post where it turns or ends
  int turns = (n || s) && (e || w);
  int ends = (n + e + s + w) <= 1;
  if (turns || ends) {
    int r = std::max(2, T / 8);
    for (int y = c - r; y <= c + r; y++) {
      for (int x = c - r; x <= c + r; x++) {
        put(x, y, (x == c - r || y == c - r) ? LIGHT : (x == c + r || y == c + r) ? DARK : WOOD);
      }
    }
  }
}

// Snakeskin: packed earth, hand-drawn (the tileset only has solid rock).
// Brown, mottled, flecked with pebbles and darker clods; the texture runs on
// from tile to tile (worked out from the world position), and a face toward
// anything that isn't earth gets a dark rim with a crumbly lip, so a tunnel
// reads as cut into the ground.
unsigned int earth_hash(int x, int y)
{
  unsigned int h = (unsigned int)x * 374761393u + (unsigned int)y * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}

float earth_noise(float x, float y)
{
  int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
  float fx = x - x0, fy = y - y0;
  fx = fx * fx * (3 - 2 * fx);
  fy = fy * fy * (3 - 2 * fy);
  float a = (earth_hash(x0, y0) & 1023) / 1023.0f, b = (earth_hash(x0 + 1, y0) & 1023) / 1023.0f;
  float c = (earth_hash(x0, y0 + 1) & 1023) / 1023.0f, d = (earth_hash(x0 + 1, y0 + 1) & 1023) / 1023.0f;
  return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}

void draw_earth_tile(int px, int py, int mask)
{
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  float k = 24.0f / T;                       // texture in 24-px tile units
  int rim = std::max(3, T / 6);
  for (int y = 0; y < T; y++) {
    int yy = py + y;
    if (yy < 0 || yy >= bh) continue;
    for (int x = 0; x < T; x++) {
      int xx = px + x;
      if (xx < 0 || xx >= bw) continue;
      float wx = TILE_AT.x * 24.0f + x * k, wy = TILE_AT.y * 24.0f + y * k;
      float m = earth_noise(wx / 11.0f, wy / 11.0f) * 0.6f + earth_noise(wx / 4.0f, wy / 4.0f) * 0.4f;
      int r = 78 + (int)(m * 34), g = 56 + (int)(m * 24), b = 38 + (int)(m * 14);
      unsigned int h = earth_hash((int)wx, (int)wy);
      int fine = (int)(h % 11) - 5;
      r += fine; g += fine; b += fine;
// pebbles (grey flecks) and dark clods, on a coarser grid
      unsigned int hp = earth_hash((int)(wx / 4), (int)(wy / 4) + 7919);
      if (hp % 71 == 0) { r = 150 + fine; g = 128 + fine; b = 100 + fine; }      // a stone
      else if (hp % 71 == 1) { r = 112 + fine; g = 96 + fine; b = 78 + fine; }   // a smaller one
      else if (hp % 23 == 2) { r -= 24; g -= 20; b -= 14; }                    // a clod
// a dug face: dark rim toward the open, a lighter crumbly lip behind it
      int dn = 99;
      if (!(mask & 1)) dn = std::min(dn, y);
      if (!(mask & 2)) dn = std::min(dn, T - 1 - x);
      if (!(mask & 4)) dn = std::min(dn, T - 1 - y);
      if (!(mask & 8)) dn = std::min(dn, x);
      int jag = (int)(earth_hash((int)wx / 2, (int)wy / 2 + 31) % 2);
      if (dn < rim - 1 + jag) { r = r * 45 / 100; g = g * 45 / 100; b = b * 45 / 100; }
      else if (dn < rim + 1 + jag) { r += 22; g += 16; b += 10; }
      r = std::max(0, std::min(255, r));
      g = std::max(0, std::min(255, g));
      b = std::max(0, std::min(255, b));
      buf[yy * bw + xx] = (r << 16) | (g << 8) | b;
    }
  }
}

// Snakeskin: earth bound with roots - the earth, with pale roots winding
// through it.  Strands cross each tile from edge to edge at a place set by its
// row (across) or column (down), so roots in neighbouring tiles join.
void draw_roots_tile(int px, int py, int mask)
{
  draw_earth_tile(px, py, mask);
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  int T = TW_DRAW;
  float th = std::max(1.5f, T / 10.0f);
  for (int pass = 0; pass < 2; pass++) {     // outlines, then the pale cores over them
  for (int k = 0; k < 4; k++) {
    bool across = (k % 2 == 0);
    unsigned int h = across ? earth_hash(TILE_AT.y * 3 + k, 911) : earth_hash(TILE_AT.x * 3 + k, 577);
    float base = T * (0.15f + 0.7f * ((h & 255) / 255.0f));
    float amp = T * (0.08f + 0.12f * (((h >> 8) & 255) / 255.0f));
    float freq = 0.8f + 1.6f * (((h >> 16) & 255) / 255.0f);
    float ph = ((h >> 24) & 255) / 40.0f;
    float w = th * (k < 2 ? 1.0f : 0.7f);
    for (int t = 0; t < T * 3; t++) {
      float u = t / 3.0f;                         // along the strand, in px
      float g = across ? TILE_AT.x * (float)T + u : TILE_AT.y * (float)T + u;
      float v = base + amp * std::sin(g / T * 6.283f * freq + ph);
      int cx = across ? (int)u : (int)v, cy = across ? (int)v : (int)u;
      for (int dy = -(int)w; dy <= (int)w; dy++) {
        for (int dx = -(int)w; dx <= (int)w; dx++) {
          if (dx * dx + dy * dy > w * w + 0.5f) continue;
          int x = cx + dx, y = cy + dy;
          if (x < 0 || y < 0 || x >= T || y >= T) continue;
          int xx = px + x, yy = py + y;
          if (xx < 0 || yy < 0 || xx >= bw || yy >= bh) continue;
          float rr = std::sqrt((float)(dx * dx + dy * dy));
          if (pass == 0) buf[yy * bw + xx] = 0x3A2A1C;
          else if (rr <= w - 0.9f) buf[yy * bw + xx] = rr < w * 0.3f ? 0xE0C898 : 0xC4A472;
        }
      }
    }
  }
  }
}

void draw_id(const std::string &id_in, int px, int py, int mask)
{
  if (id_in.empty()) {
    return;
  }
  if (id_in == "draw_picket") {
    draw_picket_tile(px, py, mask);
    return;
  }
  if (id_in == "draw_crop") {             // Snakeskin: farming
    draw_crop_tile(px, py);
    return;
  }
  if (id_in.compare(0, 10, "draw_trap_") == 0) {   // Snakeskin: traps.cpp
    draw_trap_tile(id_in.substr(10), px, py);
    return;
  }
  if (id_in == "draw_rack") {             // Snakeskin: curing racks
    draw_rack_tile(px, py);
    return;
  }
  if (id_in == "draw_grave" || id_in == "draw_fresh_grave") {
    draw_grave_tile(px, py, id_in == "draw_fresh_grave");
    return;
  }
  if (id_in.compare(0, 10, "draw_mark_") == 0) {
    draw_tree_mark(px, py, id_in);
    return;
  }
  if (id_in == "draw_boulder") {
    draw_boulder_tile(px, py);
    return;
  }
  if (id_in == "draw_roots") {
    draw_roots_tile(px, py, mask);
    return;
  }
  if (id_in == "draw_earth") {
    draw_earth_tile(px, py, mask);
    return;
  }
  if (id_in == "draw_pier") {
    draw_pier_tile(px, py, mask);
    return;
  }
  if (id_in == "draw_stone_wall" || id_in == "draw_stone_wall_half") {
    draw_stone_wall_tile(px, py, mask, id_in == "draw_stone_wall_half");
    return;
  }
  if (id_in.compare(0, 10, "draw_wall_") == 0 || id_in.compare(0, 11, "draw_floor_") == 0) {
    draw_built_tile(id_in.substr(5), px, py, mask);
    return;
  }
  std::string id = id_in;
// The season's own sprite (snowy trees, autumn apples), or a picked one
  if (TILE_PICKED && TS.ids.count(id + "_harvested")) {
    id += "_harvested";
  }
  if (!TILE_SEASON.empty() && TS.ids.count(id + TILE_SEASON)) {
    id += TILE_SEASON;
  }
  bool ns_run = (mask & 5) && !(mask & 10);
  bool swapped = false;
// "_h" ids have a "_v" twin for north-south runs
  if (ns_run && id.size() > 2 && id.compare(id.size() - 2, 2, "_h") == 0) {
    std::string v = id.substr(0, id.size() - 2) + "_v";
    if (TS.ids.count(v)) {
      id = v;
      swapped = true;
    }
  }
  std::map<std::string, Tile_ref>::iterator it =
    TS.ids.find(id + "@center");
// Some multitiles (the pool table) have only a few pieces and no centre
  if (it == TS.ids.end()) it = TS.ids.find(id + "@end_piece");
  if (it == TS.ids.end()) it = TS.ids.find(id + "@corner");
  if (it != TS.ids.end()) {          // multitile
    std::string piece;
    int rot;
    piece_for(mask, piece, rot);
    it = TS.ids.find(id + "@" + piece);
    if (it == TS.ids.end()) {
      it = TS.ids.find(id);
      rot = 0;
    }
    if (it != TS.ids.end()) {
      blit_ref(it->second, px, py, rot);
    }
    return;
  }
  it = TS.ids.find(id);
  if (it == TS.ids.end()) {
    return;
  }
// Doors and windows are drawn sitting in an east-west wall; turn them for a
// north-south one.
  int rot = (it->second.rotates && ns_run && !swapped) ? 1 : 0;
// Snakeskin: this tileset's window art is drawn for a north-south wall (its
// mullions upright): it turns for the east-west runs instead
  if (it->second.rotates && !swapped && id.compare(0, 8, "t_window") == 0) {
    bool ew_run = (mask & 10) != 0;
    rot = ew_run ? 1 : 0;
  }
  blit_ref(it->second, px, py, rot);
}

void draw_glyph(glyph g, int px, int py)
{
  if (g.bg != c_black && g.bg != c_null) {
    tiles_blit(SHEET_FALLBACK, fallback_index(219, g.bg), TS.tw, TS.th, px, py,
               TW_DRAW, TH_DRAW);   // solid block in the background colour
  }
  tiles_blit(SHEET_FALLBACK, fallback_index(g.symbol, g.fg), TS.tw, TS.th,
             px, py, TW_DRAW, TH_DRAW);
}

// Draw a thing: its tile(s) if it has any, otherwise its glyph
void draw_thing(const std::string &kind, const std::string &name, glyph g,
                int px, int py, int mask = 0)
{
  const std::vector<std::string> &ids = resolve(kind, name);
  if (ids.empty()) {
    LETTERS_DRAWN.insert(kind + ": " + name);
    draw_glyph(g, px, py);
    return;
  }
// Lower layers are ground under the thing (water under a pier, dirt under
// a boulder), so they're drawn as their plain middle piece
  for (int i = 0; i < ids.size(); i++) {
// Snakeskin: standing on the ground of its neighbours - its own dirt or grass
// layer would only paint a square over it
    if (i == 0 && TILE_ON_GROUND && ids.size() > 1 &&
        (ids[0] == "t_dirt" || ids[0] == "t_grass" || ids[0] == "t_sand" || ids[0] == "t_rock_floor")) {
      continue;
    }
// No flowers under the snow
    if (i > 0 && TILE_SEASON == "_season_winter" &&
        (ids[i] == "f_dandelion" || ids[i] == "f_bluebell" || ids[i] == "f_dahlia")) {
      continue;
    }
    TILE_UPPER = (i > 0) || TILE_ON_GROUND;
    draw_id(ids[i], px, py, (i + 1 < ids.size()) ? 15 : mask);
  }
  TILE_UPPER = false;
}

// ---- Hand-drawn things: boats, foam, ripples, cursors ----

unsigned int hash3(int x, int y, int k)
{
  unsigned int h = (unsigned int)(x * 73856093) ^ (unsigned int)(y * 19349663) ^
                   (unsigned int)(k * 83492791);
  h ^= h >> 13;
  h *= 0x5bd1e995;
  h ^= h >> 15;
  return h;
}

struct Canvas
{
  unsigned int *px;
  int w, h;
  int clip_w, clip_h;          // the map view; never draw over the HUD
  const std::vector<char> *seen;
  const std::vector<char> *known;   // seen now or remembered (pass 1 drew it)
  int cols, rows, ox, oy;
  bool visible(int x, int y) const
  {
    if (x < 0 || y < 0 || x >= clip_w || y >= clip_h) return false;
    int cx = (x - ox) / TW_DRAW, cy = (y - oy) / TH_DRAW;
    if (x < ox || y < oy || cx >= cols || cy >= rows) return false;
    return (*seen)[cx * rows + cy];
  }
  void blend(int x, int y, unsigned int rgb, int a) const
  {
    if (a <= 0 || !visible(x, y)) return;
    if (a > 255) a = 255;
    unsigned int &d = px[y * w + x];
    unsigned int r = (((rgb >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255;
    unsigned int g = (((rgb >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
    unsigned int b = ((rgb & 255) * a + (d & 255) * (255 - a)) / 255;
    d = (r << 16) | (g << 8) | b;
  }
  void darken(int x, int y, int a) const
  {
    blend(x, y, 0x0A1620, a);
  }
};

unsigned int rgb(int r, int g, int b);

// Snakeskin: faction colours on a post - a pennant at a small place's gate,
// banners at a town's gates and by its harbor office, a great flag at a big
// harbor
struct Banner_spot
{
  int px, py;      // the tile's top-left pixel
  int wx, wy;      // its world tile
  int kind;        // 0 pennant, 1 banner, 2 great flag, 3 standard (a banner on steel)
  Banner_spot(int x, int y, int a, int b, int k) : px(x), py(y), wx(a), wy(b), kind(k) {}
};

unsigned int shade_rgb(unsigned int c, int pct)
{
  return rgb(std::min(255, (int)((c >> 16) & 255) * pct / 100),
             std::min(255, (int)((c >> 8) & 255) * pct / 100),
             std::min(255, (int)(c & 255) * pct / 100));
}

// The motif on an M x M patch: shrunk by keeping any ink in each block (thin
// lines survive), enlarged by whole pixels and centred.  0 / 1 ink / 2 accent
int banner_motif(const unsigned char mask[17][17], int M, int i, int j)
{
  if (M >= 17) {
    int k = M / 17, off = (M - 17 * k) / 2;
    int sx = (i - off) / k, sy = (j - off) / k;
    if (i < off || j < off || sx >= 17 || sy >= 17) return 0;
    return mask[sy][sx];
  }
  int sx0 = i * 17 / M, sx1 = std::max(sx0 + 1, (i + 1) * 17 / M);
  int sy0 = j * 17 / M, sy1 = std::max(sy0 + 1, (j + 1) * 17 / M);
  int v = 0;
  for (int sy = sy0; sy < sy1 && sy < 17; sy++) {
    for (int sx = sx0; sx < sx1 && sx < 17; sx++) {
      if (mask[sy][sx] == 2) v = 2;
      else if (mask[sy][sx] == 1 && v == 0) v = 1;
    }
  }
  return v;
}

// A post (a tall pole for the great flag) with a gold knob.  Pennant and
// banner hang from a crossbar to a swallowtail, the banner rising half a tile
// above its square; the great flag flies from the pole's side, two tiles
// wide, rippling.  fac -1: grey rags, torn
void draw_banner(const Canvas &cv, int px, int py, int fac, History* hist, int kind,
                 int turn)
{
  const int T = TW_DRAW;
  auto put = [&](int x, int y, unsigned int c) {
    if (x < 0 || y < 0 || x >= cv.clip_w || y >= cv.clip_h || x < cv.ox || y < cv.oy) return;
    int kx = (x - cv.ox) / T, ky = (y - cv.oy) / T;          // not over the unknown
    if (kx >= cv.cols || ky >= cv.rows || !(*cv.known)[kx * cv.rows + ky]) return;
    if (!(*cv.seen)[kx * cv.rows + ky]) {          // remembered, not in sight: grey
      int l = (((c >> 16) & 255) * 30 + ((c >> 8) & 255) * 59 + (c & 255) * 11) / 100 * 45 / 100;
      c = (l << 16) | (l << 8) | (l + 6 > 255 ? 255 : l + 6);
    }
    cv.px[y * cv.w + x] = c;
  };
  unsigned int field = 0x8A8478, ink = 0xE8E4D8, accent = ink;
  unsigned char mask[17][17];
  bool have = (fac >= 0 && hist && fac < hist->factions.size());
  if (have) faction_banner_design(*hist, fac, field, ink, accent, mask);
  auto rag = [&](int x, int y, int H) -> int {       // -1 a hole, else a shade
    unsigned int hsh = (unsigned int)((x * 7 + y * 13 + px * 3 + py) * 2654435761u) >> 24;
    if (y > H / 2 && hsh % 5 == 0) return -1;
    if (y >= H - 3 && hsh % 3 == 0) return -1;
    return 80 + (int)(hsh % 30);
  };
  const unsigned int GOLD = 0xE8C050;
// Steel for a standard and the great flag, wood for the rest
  bool metal = (kind >= 2);
  if (kind == 3) kind = 1;                          // otherwise it's a banner
  const unsigned int WOOD = metal ? 0x6E747C : 0x5A3E26, WOOD_LIT = metal ? 0xC4CAD2 : 0x8A6440;
  const unsigned int WOOD_MID = metal ? 0x969CA4 : 0x5A3E26;
  int pw = std::max(1, kind == 2 ? T / 8 : T / 12);
  int pcx = px + T / 2 - pw / 2;
  int base = py + T - std::max(1, T / 8);
  int top = kind == 0 ? py + T / 8 : kind == 1 ? py - T / 2 : py - 2 * T - T / 4;
// The pole, its shadow down and to the right, the knob
  int shadow = (base - top) / 3;
  for (int k = 0; k < shadow; k++) cv.blend(pcx + pw + k / 2, base - k / 3, 0x101810, 90);
  for (int y = top; y <= base; y++) {
    for (int k = 0; k < pw; k++) {
      put(pcx + k, y, k == 0 ? WOOD_LIT : (k == pw - 1 && pw > 1) ? WOOD : WOOD_MID);
    }
  }
  if (metal && kind == 1) {                          // a standard: a spear point
    int h = std::max(2, T / 6);
    for (int y = 0; y < h; y++) {
      int half = (y * (pw + 1)) / h;
      for (int k = -half; k <= half; k++) put(pcx + pw / 2 + k, top - h + y, k < 0 ? 0xD8DEE6 : 0x8A9098);
    }
  } else {
    for (int y = top - pw; y < top; y++) {
      for (int k = -1; k <= pw; k++) put(pcx + k, y, GOLD);
    }
  }
  if (kind == 2) {
// The great flag: from the pole's side, two tiles across, rippling
    int FW = 2 * T + T / 4, FH = T + T / 2 + T / 8;
    int fx0 = pcx + pw, fy0 = top + std::max(1, T / 16);
    int amp = std::max(1, T / 14);
    float phase = turn * 0.9f;
    for (int x = 0; x < FW; x++) {
      float a = x * 6.2832f * 1.3f / FW + phase;
      int wob = (int)lroundf(sinf(a) * amp * x / FW);           // fixed at the pole
      int light = 100 + (int)(cosf(a) * 14);
      for (int y = 0; y < FH; y++) {
        int sh = light;
        if (!have) {
          int r = rag(x, y, FH);
          if (r < 0 || x > FW - 3 - (int)(rag(y, x, FH) % 4)) continue;
          sh = sh * r / 100;
        }
        if (y == 0 || x == FW - 1) sh = sh * 80 / 100;
        if (y == FH - 1) sh = sh * 70 / 100;
        put(fx0 + x, fy0 + y + wob, shade_rgb(field, sh));
      }
    }
    if (!have) return;
    int margin = std::max(1, FH / 8);
    int M = FH - 2 * margin;
    int mx0 = (FW - M) / 2;
    for (int i = 0; i < M; i++) {
      int x = mx0 + i;
      float a = x * 6.2832f * 1.3f / FW + phase;
      int wob = (int)lroundf(sinf(a) * amp * x / FW);
      int light = 100 + (int)(cosf(a) * 14);
      for (int j = 0; j < M; j++) {
        int v = banner_motif(mask, M, i, j);
        if (!v) continue;
        put(fx0 + x, fy0 + margin + j + wob, shade_rgb(v == 2 ? accent : ink, light));
      }
    }
    return;
  }
// Pennant and banner: a crossbar and the cloth hanging from it
  int W = kind == 0 ? std::max(4, T / 2) : std::max(5, T - T / 4);
  int cx0 = kind == 0 ? pcx + pw : px + (T - W) / 2;     // a pennant hangs to one side
  int bar = top + std::max(1, T / 12);
  for (int x = cx0 - 1; x <= cx0 + W; x++) put(x, bar, WOOD);
  int ct = bar + 1;
  int H = W + W / 3, notch = std::max(1, W / 4);
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      int mid = abs(2 * x - (W - 1));                       // 0 at the middle
      int d = y - (H - notch) + 1;                          // rows into the swallowtail
      if (d > 0 && mid < d * W / (2 * notch)) continue;
      unsigned int c = field;
      if (!have) {
        int r = rag(x, y, H);
        if (r < 0) continue;
        c = shade_rgb(field, r);
      }
      int pct = (x == 0) ? 118 : (x == W - 1 || y == H - 1) ? 70 : 100;
      if (y == 0) pct = 80;
      put(cx0 + x, ct + y, shade_rgb(c, pct));
    }
  }
  if (!have) return;
  int margin = std::max(1, W / 10);
  int M = W - 2 * margin;
  if (M < 3) return;
  for (int j = 0; j < M; j++) {
    for (int i = 0; i < M; i++) {
      int v = banner_motif(mask, M, i, j);
      if (!v) continue;
      put(cx0 + margin + i, ct + margin + j, v == 2 ? accent : shade_rgb(ink, j < M / 2 ? 100 : 92));
    }
  }
}

unsigned int rgb(int r, int g, int b)
{
  if (r < 0) r = 0; if (r > 255) r = 255;
  if (g < 0) g = 0; if (g > 255) g = 255;
  if (b < 0) b = 0; if (b > 255) b = 255;
  return (r << 16) | (g << 8) | b;
}

// Soft round blob (foam, spray)
void soft_disc(const Canvas &cv, float cx, float cy, float rad,
               unsigned int col, int alpha)
{
  int x0 = (int)(cx - rad - 1), x1 = (int)(cx + rad + 1);
  int y0 = (int)(cy - rad - 1), y1 = (int)(cy + rad + 1);
  for (int y = y0; y <= y1; y++) {
    for (int x = x0; x <= x1; x++) {
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      float d2 = (dx * dx + dy * dy) / (rad * rad);
      if (d2 < 1.0f) {
        cv.blend(x, y, col, (int)(alpha * (1.0f - d2)));
      }
    }
  }
}

enum Hull_style { HULL_PLAYER, HULL_RAIDER, HULL_PATROL };

struct Hull_paint
{
  int r, g, b;          // deck planks
  int er, eg, eb;       // outline
  int rr, rg, rb;       // gunwale stripe
  bool seams;
};

// The player's hull changes as it's plated: bare timber, tarred and
// trimmed, painted over riveted plate, then grey armour.
const int PAINTS[][3] = { {0,0,0}, {168,44,36}, {40,78,150}, {46,112,62}, {206,170,52}, {222,222,214}, {110,54,128}, {34,34,38} };
const int NUM_PAINTS = 8;

Hull_paint paint_for(Hull_style st, int plating, int paint = 0)
{
  Hull_paint p;
  if (st == HULL_RAIDER) {
    p.r = 92; p.g = 70; p.b = 52;  p.er = 30; p.eg = 20; p.eb = 16;
    p.rr = 150; p.rg = 42; p.rb = 30; p.seams = true;
  } else if (st == HULL_PATROL) {
    p.r = 128; p.g = 134; p.b = 138;  p.er = 40; p.eg = 44; p.eb = 48;
    p.rr = 210; p.rg = 170; p.rb = 40; p.seams = false;
  } else if (plating <= 0) {           // bare timber
    p.r = 138; p.g = 94; p.b = 52;  p.er = 52; p.eg = 32; p.eb = 18;
    p.rr = 178; p.rg = 128; p.rb = 74;  p.seams = true;
  } else if (plating == 1) {           // tarred, with a painted rail
    p.r = 84; p.g = 60; p.b = 42;  p.er = 26; p.eg = 18; p.eb = 12;
    p.rr = 196; p.rg = 158; p.rb = 70;  p.seams = true;
  } else if (plating == 2) {           // painted over riveted plate
    p.r = 64; p.g = 92; p.b = 120;  p.er = 22; p.eg = 30; p.eb = 40;
    p.rr = 214; p.rg = 214; p.rb = 206;  p.seams = true;
  } else {                             // armoured: grey steel, red stripe
    p.r = 112; p.g = 116; p.b = 120;  p.er = 34; p.eg = 36; p.eb = 40;
    p.rr = 176; p.rg = 48; p.rb = 40;  p.seams = false;
  }
// A coat of paint over whatever the hull is made of
  if (st == HULL_PLAYER && paint > 0 && paint < NUM_PAINTS) {
    p.r = PAINTS[paint][0];
    p.g = PAINTS[paint][1];
    p.b = PAINTS[paint][2];
    p.er = p.r / 3; p.eg = p.g / 3; p.eb = p.b / 3;
  }
  return p;
}

// Half-width of the hull at u (along the keel, -L..L), as a fraction of the
// beam: a pointed bow, straight sides, a slightly rounded flat stern.
float hull_width(float u, float L)
{
  float bow = L * 0.42f;
  if (u > L - bow) {
    float t = (u - (L - bow)) / bow;
    if (t > 1.0f) return -1.0f;
    return 1.0f - t * t;
  }
  float stern = L * 0.18f;
  if (u < -L + stern) {
    float t = ((-L + stern) - u) / stern;
    if (t > 1.0f) return -1.0f;
    return 1.0f - 0.3f * t * t;
  }
  return 1.0f;
}

// A boat seen from above.  (cx, cy) is the centre in pixels, (hx, hy) the
// unit heading, L the half length and W the half beam in pixels.
// Snakeskin: the sprite drawn for each deck part (workshop.cpp)
const char* part_sprite(const std::string &id)
{
  if (id == "locker")  return "vp_cargo_space";
  if (id == "plate")   return "vp_hdboard_horizontal";
  if (id == "mg")      return "vp_m249";
  if (id == "cannon")  return "sk_deck_cannon";
  if (id == "motor")   return "vp_engine_1cyl";
  if (id == "net")     return "rope_30";
  if (id == "lantern") return "vp_floodlight";
  if (id == "bunk")    return "vp_bed";
  if (id == "still")   return "vp_water_tank";
  if (id == "canopy")  return "vp_roof";
  return "";
}

void draw_hull(const Canvas &cv, float cx, float cy, float hx, float hy,
               float L, float W, Hull_style st, int cls, int mg, int cannon,
               int plating, const std::vector<std::string>* deck = NULL,
               int paint = 0)
{
  Hull_paint p = paint_for(st, plating, paint);
  float scale = TW_DRAW / 24.0f;
  float px_x = -hy, px_y = hx;           // across the deck (to starboard)
  float reach = L + W + 4;
  int x0 = (int)(cx - reach), x1 = (int)(cx + reach);
  int y0 = (int)(cy - reach), y1 = (int)(cy + reach);
  float edge = 1.6f * scale, rim = 1.8f * scale;
  float plank = 3.6f * scale;
// Shadow on the water first, offset down and right
  float sh = 2.5f * scale;
  for (int y = y0; y <= y1 + 4; y++) {
    for (int x = x0; x <= x1 + 4; x++) {
      float dx = x + 0.5f - cx - sh, dy = y + 0.5f - cy - sh;
      float u = dx * hx + dy * hy, v = dx * px_x + dy * px_y;
      float wf = hull_width(u, L);
      if (wf > 0 && fabs(v) <= W * wf) {
        cv.darken(x, y, 90);
      }
    }
  }
  for (int y = y0; y <= y1; y++) {
    for (int x = x0; x <= x1; x++) {
      float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      float u = dx * hx + dy * hy, v = dx * px_x + dy * px_y;
      float wf = hull_width(u, L);
      if (wf <= 0) continue;
      float half = W * wf;
      float av = fabs(v);
      if (av > half) continue;
      float in_side = half - av;                 // distance to the side
      float in_end = std::min(L * 0.999f - u, u + L);   // to stern / bow tip
      float inner = std::min(in_side, in_end < 0 ? 0 : in_end);
      unsigned int col;
      if (inner < edge) {
        col = rgb(p.er, p.eg, p.eb);
      } else if (inner < edge + rim) {
        int lit = (v < 0) ? 18 : -8;             // sun from the port side
        col = rgb(p.rr + lit, p.rg + lit, p.rb + lit);
      } else {
        float across = v + W;
        int k = (int)(across / plank);
        float f = across - k * plank;
        int shade = (k % 2) ? -10 : 0;
        shade += (int)((hash3(k, cls, 7) % 9)) - 4;
        if (v < 0) shade += 8;
        col = rgb(p.r + shade, p.g + shade, p.b + shade);
        if (p.seams) {
          float joint = fmodf(u + L * 3 + (hash3(k, 3, cls) % 17) * scale,
                              15.0f * scale);
          if (f < 0.9f * scale || joint < 0.9f * scale) {
            col = rgb(p.r - 38, p.g - 30, p.b - 22);
          }
        }
      }
      cv.blend(x, y, col, 255);
    }
  }
// Fittings: wheelhouse for the bigger boats, a mast, guns on the foredeck
  if (st == HULL_PLAYER && cls >= 2) {          // trawler, coaster: cabin
    float cu0 = -L * 0.62f, cu1 = -L * 0.12f, cw = W * 0.62f;
    for (int y = y0; y <= y1; y++) {
      for (int x = x0; x <= x1; x++) {
        float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
        float u = dx * hx + dy * hy, v = dx * px_x + dy * px_y;
        if (u < cu0 || u > cu1 || fabs(v) > cw) continue;
        bool rim_px = (u - cu0 < 1.4f * scale || cu1 - u < 1.4f * scale ||
                       cw - fabs(v) < 1.4f * scale);
        cv.blend(x, y, rim_px ? rgb(70, 62, 54) :
                       rgb(196 + (v < 0 ? 10 : -6), 188, 170), 255);
      }
    }
  }
  if (st == HULL_PLAYER && (cls == 1 || cls == 3)) {   // cutter, coaster: mast
    float mu = (cls == 3) ? L * 0.25f : L * 0.1f;
    soft_disc(cv, cx + hx * mu + 1, cy + hy * mu + 1, 3.0f * scale, 0x101010, 120);
    soft_disc(cv, cx + hx * mu, cy + hy * mu, 2.4f * scale, rgb(74, 50, 30), 255);
    soft_disc(cv, cx + hx * mu - 0.6f, cy + hy * mu - 0.6f, 1.0f * scale,
              rgb(150, 110, 70), 255);
  }
// Fitted parts, each on its deck square (stern to bow, port and starboard)
  if (deck && !deck->empty()) {
    int len = deck->size() / 2;
    float step = 2.0f * L / std::max(1, len);
    int size = std::max(8, (int)std::min(step * 0.85f, W * 1.25f));
    for (int i = 0; i < deck->size(); i++) {
      const char* spr = part_sprite((*deck)[i]);
      if (!*spr) continue;
      std::map<std::string, Tile_ref>::iterator it = TS.ids.find(spr);
      if (it == TS.ids.end()) continue;
      int idx = it->second.fg >= 0 ? it->second.fg : it->second.bg;
      float u = -L + (i / 2 + 0.5f) * step;
      float v = ((i % 2) ? 1.0f : -1.0f) * W * 0.48f;
      float qx = cx + hx * u + px_x * v, qy = cy + hy * u + px_y * v;
      if (!cv.visible((int)qx, (int)qy)) continue;
      soft_disc(cv, qx + 1, qy + 1, size * 0.45f, 0x101010, 70);
      tiles_blit(SHEET_TILES, idx, TS.tw, TS.th, (int)(qx - size / 2),
                 (int)(qy - size / 2), size, size, 0);
    }
    return;
  }
  int guns = mg + cannon;
  for (int i = 0; i < guns; i++) {
    bool is_cannon = (i >= mg);
    float gu = L * (0.48f - 0.3f * (i / 2)), gv = (guns == 1) ? 0 :
               ((i % 2) ? 1 : -1) * W * 0.42f;
    float gx = cx + hx * gu + px_x * gv, gy = cy + hy * gu + px_y * gv;
    float r = (is_cannon ? 2.8f : 2.0f) * scale;
    soft_disc(cv, gx, gy, r + 0.8f, 0x101010, 200);
    soft_disc(cv, gx, gy, r, is_cannon ? rgb(48, 50, 54) : rgb(96, 100, 104), 255);
    float blen = (is_cannon ? 6.0f : 7.0f) * scale;
    for (float t = 0; t < blen; t += 0.5f) {
      float bx = gx + hx * t, by = gy + hy * t;
      cv.blend((int)bx, (int)by, is_cannon ? rgb(30, 30, 34) : rgb(60, 62, 66), 255);
      if (is_cannon) cv.blend((int)(bx + px_x), (int)(by + px_y), rgb(30, 30, 34), 255);
    }
  }
}

// Snakeskin: a boat, one planked hull with a pointed bow and a gunwale, the same
// shape at every heading (her tiles lie further apart on a diagonal, so she's
// drawn that much bigger all round there), and each fitted part, a tileset
// vehicle sprite, on its own tile.  (dcx, dcy): pixel centre of the deck
// tile.  style: 0 yours, 1 raider, 2 patrol (a single tile, no deck), 3 a ship
// about her business (full hull, wood deck, rails in her owners' paint).
void draw_vessel(const Canvas &cv, float dcx, float dcy, int hx, int hy,
                 int cls, int plating, int paint,
                 const std::vector<std::string>* deck, int style)
{
  int T = TW_DRAW;
  if (hx == 0 && hy == 0) hx = 1;
  std::vector<Point> off;
  int beam = 1;
  bool ambient = (style == 3);
  if (style == 0 || ambient) {
    beam = boat_beam(cls);
    off = boat_offsets(BOAT_CLASSES[cls].length, beam, hx, hy);
  } else {
    off.push_back(Point(0, 0));
  }
  bool cardinal = (hx == 0 || hy == 0);
// Planking and its colour
  bool wood = true;                          // else painted or plated: no brown in it
  int tr = 100, tg = 100, tb = 100;
  Hull_paint hp = paint_for(style == 1 ? HULL_RAIDER : style == 2 ? HULL_PATROL :
                            HULL_PLAYER, plating, paint);
  if (ambient && paint > 0) {                // her owners' colour on the gunwale
    hp.rr = hp.r; hp.rg = hp.g; hp.rb = hp.b;
    hp.er = 44; hp.eg = 32; hp.eb = 20;
  }
  if (style == 1) { tr = 62; tg = 52; tb = 48; }
  else if (style == 2) { wood = false; tr = 96; tg = 100; tb = 106; }
  else if (ambient) { tr = 104; tg = 98; tb = 92; }      // weathered wood
  else if (paint > 0) {
    wood = false;
    tr = std::max(20, std::min(200, hp.r * 100 / 150));
    tg = std::max(20, std::min(200, hp.g * 100 / 150));
    tb = std::max(20, std::min(200, hp.b * 100 / 150));
  } else if (plating == 1) { tr = 60; tg = 52; tb = 48; }
  else if (plating == 2) { wood = false; tr = 66; tg = 88; tb = 120; }
  else if (plating >= 3) { wood = false; }
  if (cls == BOAT_RAFT) {
// A raft: logs lying fore and aft, rope lashings across, square ends
    float hl = std::sqrt((float)(hx * hx + hy * hy));
    float ux = hx / hl, uy = hy / hl, vx = -uy, vy = ux;
    float s = T / 24.0f;
    float half_len = (BOAT_CLASSES[cls].length / 2) * T * hl + T * 0.46f;
    float half_w = T * (cardinal ? 0.46f : 0.59f), lw = half_w / 2;
    int r = (int)(half_len + half_w) + 2;
    for (int y = (int)dcy - r; y <= (int)dcy + r; y++) {
      for (int x = (int)dcx - r; x <= (int)dcx + r; x++) {
        if (!cv.visible(x, y)) continue;
        float rx = x + 0.5f - dcx, ry = y + 0.5f - dcy;
        float along = rx * ux + ry * uy, across = rx * vx + ry * vy;
        if (fabs(across) > half_w) continue;
        float a = (across + half_w) / lw;
        int k = (int)a;
        float f = a - k;
        float end = half_len - (hash3(k, 11, 5) % 5) * s;      // ragged ends
        if (fabs(along) > end) continue;
        if (f < 0.07f || f > 0.93f) continue;                 // water between logs
        float round_ = std::sin(f * 3.14159f);
        int bark = (int)(hash3((int)(along / (2 * s)), k, 3) % 13) - 6;
        int lit = (int)(round_ * 70) - 30 + bark;
        unsigned int col = rgb(112 + lit, 80 + lit * 3 / 4, 48 + lit / 2);
        if (fabs(along) > end - 1.5f * s) col = rgb(170 + bark, 140 + bark, 96);  // cut end
        for (int m = -1; m <= 1; m++) {                        // lashings
          float lash = m * (half_len - T * 0.35f);
          if (fabs(along - lash) < 1.3f * s) col = rgb(196, 176, 128);
        }
        cv.blend(x, y, col, 255);
      }
    }
  } else {
    float hl = std::sqrt((float)(hx * hx + hy * hy));
    float ux = hx / hl, uy = hy / hl, vx = -uy, vy = ux;
    float amin = 1e9f, amax = -1e9f, bmin = 1e9f, bmax = -1e9f;
    for (int i = 0; i < off.size(); i++) {
      float a = (off[i].x * ux + off[i].y * uy) * T, b = (off[i].x * vx + off[i].y * vy) * T;
      amin = std::min(amin, a); amax = std::max(amax, a);
      bmin = std::min(bmin, b); bmax = std::max(bmax, b);
    }
    float big = cardinal ? 1.0f : 1.27f;
    float stern = amin - T * 0.5f * big, tip = amax + T * 0.5f * big;
    float bowbase = tip - T * 1.05f * big;
    float bc = (bmin + bmax) / 2, hw = (bmax - bmin) / 2 + T * 0.49f * big;
    int br = std::min(255, 150 * tr / 100), bg = std::min(255, (wood ? 108 : 150) * tg / 100),
        bb = std::min(255, (wood ? 64 : 150) * tb / 100);
    int rw = std::max(2, T / 9);
    int rad = (int)(std::max(fabsf(stern), fabsf(tip)) + hw) + 6;
    for (int pass = 0; pass < 2; pass++) {            // 0 shadow, 1 hull
      for (int y = (int)dcy - rad; y <= (int)dcy + rad; y++) {
        for (int x = (int)dcx - rad; x <= (int)dcx + rad; x++) {
          if (!cv.visible(x, y)) continue;
          float rx = x + 0.5f - dcx - (pass == 0 ? 3 : 0), ry = y + 0.5f - dcy - (pass == 0 ? 3 : 0);
          float a = rx * ux + ry * uy, b = rx * vx + ry * vy - bc;
          if (a < stern || a > tip) continue;
          float half = hw;
          if (a > bowbase) {                       // the bow curves in to a point
            float f = (a - bowbase) / (tip - bowbase);
            half = hw * (1 - f * f);
          }
          if (fabsf(b) > half) continue;
          if (pass == 0) { cv.darken(x, y, 70); continue; }
          float e = std::min(half - fabsf(b), a - stern);
          if (a > bowbase) e *= 0.75f;
          unsigned int col;
          if (e < rw * 0.5f) {
            col = rgb(hp.er, hp.eg, hp.eb);                 // the hull's outer edge
          } else if (e < rw * 1.4f) {
            col = rgb(hp.rr, hp.rg, hp.rb);                 // gunwale
          } else {
            float pw_ = T * big / 4.0f;                           // planks fore and aft
            float pa = (b + hw) / pw_;
            int pk = (int)floor(pa);
            float f = pa - pk;
            int sh = (int)(hash3(pk, cls, 17) % 15) - 7;
            float along = a + pk * T * 0.41f;
            float seg = along / (T * 1.6f);
            bool butt = (seg - floor(seg)) < 0.04f;
            int grain = (int)(hash3((int)(along / 2), pk, 5) % 7) - 3;
            int lit = sh + grain;
            if (f < 0.09f || butt) lit -= 34;                // seams
            col = rgb(std::max(0, std::min(255, br + lit)), std::max(0, std::min(255, bg + lit * 3 / 4)),
                      std::max(0, std::min(255, bb + lit / 2)));
          }
          cv.blend(x, y, col, 255);
        }
      }
    }
  }
// Fittings on their own tiles
  if (deck && style == 0) {
    std::vector<Point> slots = deck_slots(cls);
    int rot = (hx > 0) ? 1 : (hx < 0) ? 3 : (hy > 0) ? 2 : 0;
    for (int i = 0; i < deck->size() && i < slots.size(); i++) {
      const std::string &id = (*deck)[i];
      if (id.empty() || (id == "helm" && cls == BOAT_RAFT)) continue;   // a raft is poled
      const char* spr = (id == "helm") ? "vp_controls" : part_sprite(id);
      if (!*spr) continue;
      std::map<std::string, Tile_ref>::iterator it = TS.ids.find(spr);
      if (it == TS.ids.end()) continue;
      int idx = it->second.fg >= 0 ? it->second.fg : it->second.bg;
      Point o = slot_offset(cls, slots[i], hx, hy);
      int x0 = (int)(dcx - T / 2.0f) + o.x * T, y0 = (int)(dcy - T / 2.0f) + o.y * T;
      if (!cv.visible(x0 + T / 2, y0 + T / 2)) continue;
// Snakeskin: lockers (and every fitting at a diagonal) a size smaller, so the
// deck shows round them instead of a hull made of boxes
      int s = (cardinal && id != "locker") ? T : T * 3 / 4;
      tiles_blit(SHEET_TILES, idx, TS.tw, TS.th, x0 + (T - s) / 2, y0 + (T - s) / 2, s, s, rot);
    }
  }
}

void normalize(float &x, float &y)
{
  float l = sqrt(x * x + y * y);
  if (l > 0.0001f) {
    x /= l;
    y /= l;
  } else {
    x = 1;
    y = 0;
  }
}

// Wake foam: fresh foam is bright and tight, older foam spreads and fades
void draw_foam(const Canvas &cv, int px, int py, int ax, int ay, int age,
               int turn)
{
  float s = TW_DRAW / 24.0f;
  int blobs = 6;
  for (int j = 0; j < blobs; j++) {
    unsigned int h = hash3(ax, ay, j * 31 + 5);
    float fx = 0.15f + (h % 70) / 100.0f, fy = 0.15f + ((h >> 8) % 70) / 100.0f;
    float rad = (2.0f + ((h >> 16) % 30) / 10.0f + age * 0.7f) * s;
    int alpha = 190 - age * 22 - (int)((h >> 24) % 40);
    if (alpha < 25) continue;
    soft_disc(cv, px + fx * TW_DRAW, py + fy * TH_DRAW, rad, 0xEEF6FA, alpha);
  }
}

// A sea ripple: a short light wave crest that drifts with the turns
void draw_ripple(const Canvas &cv, int px, int py, int ax, int ay, int turn,
                 bool deep)
{
  unsigned int h = hash3(ax, ay, 1);
  int phase = (int)((h % 1000) + turn / 2) % 6;
  if (phase > 1) return;
  float s = TW_DRAW / 24.0f;
  float y0 = py + (0.25f + ((h >> 10) % 50) / 100.0f) * TH_DRAW;
  float xa = px + (0.12f + ((h >> 4) % 20) / 100.0f) * TW_DRAW;
  float xb = xa + 0.5f * TW_DRAW;
  int alpha = (phase == 0) ? 95 : 55;
  if (!deep) alpha -= 15;
  for (float x = xa; x < xb; x += 0.5f) {
    float t = (x - xa) / (xb - xa);
    float y = y0 - sin(t * 3.14159f) * 2.2f * s;
    int a = (int)(alpha * sin(t * 3.14159f));
    cv.blend((int)x, (int)y, 0xD8EEFF, a);
    if (s >= 1.0f) cv.blend((int)x, (int)y + 1, 0x7FA9C0, a / 3);
  }
}

// Grey out a cell: remembered, not currently seen
void grey_cell(const Canvas &cv, int px, int py)
{
  for (int y = py; y < py + TH_DRAW && y < cv.clip_h; y++) {
    if (y < 0) continue;
    for (int x = px; x < px + TW_DRAW && x < cv.clip_w; x++) {
      if (x < 0) continue;
      unsigned int &d = cv.px[y * cv.w + x];
      int r = (d >> 16) & 255, g = (d >> 8) & 255, b = d & 255;
      int l = (r * 30 + g * 59 + b * 11) / 100;
      l = l * 45 / 100;
      d = ((l) << 16) | ((l) << 8) | (l + 6 > 255 ? 255 : l + 6);
    }
  }
}

// Snakeskin: the level below seen through open air from upstairs - faded
// most of the way to grey and dimmed, as in CDDA
void below_cell(const Canvas &cv, int px, int py, bool seen)
{
  for (int y = py; y < py + TH_DRAW && y < cv.clip_h; y++) {
    if (y < 0) continue;
    for (int x = px; x < px + TW_DRAW && x < cv.clip_w; x++) {
      if (x < 0) continue;
      unsigned int &d = cv.px[y * cv.w + x];
      int r = (d >> 16) & 255, g = (d >> 8) & 255, b = d & 255;
      int l = (r * 30 + g * 59 + b * 11) / 100;
      int k = seen ? 62 : 40;                  // brightness left, percent
      r = (l * 3 + r) / 4 * k / 100;
      g = (l * 3 + g) / 4 * k / 100;
      b = (l * 3 + b) / 4 * k / 100 + 8;
      d = (r << 16) | (g << 8) | (b > 255 ? 255 : b);
    }
  }
}

void draw_cursor(const Canvas &cv, int px, int py, unsigned int col)
{
  int len = TW_DRAW / 3, t = TW_DRAW >= 24 ? 2 : 1;
  for (int i = 0; i < len; i++) {
    for (int k = 0; k < t; k++) {
      int x0 = px + i, x1 = px + TW_DRAW - 1 - i;
      int y0 = py + i, y1 = py + TH_DRAW - 1 - i;
      int pyk0 = py + k, pyk1 = py + TH_DRAW - 1 - k;
      int pxk0 = px + k, pxk1 = px + TW_DRAW - 1 - k;
      if (pyk0 >= 0 && pyk0 < cv.clip_h) {
        if (x0 < cv.clip_w) cv.px[pyk0 * cv.w + x0] = col;
        if (x1 < cv.clip_w) cv.px[pyk0 * cv.w + x1] = col;
      }
      if (pyk1 >= 0 && pyk1 < cv.clip_h) {
        if (x0 < cv.clip_w) cv.px[pyk1 * cv.w + x0] = col;
        if (x1 < cv.clip_w) cv.px[pyk1 * cv.w + x1] = col;
      }
      if (pxk0 >= 0 && pxk0 < cv.clip_w) {
        if (y0 < cv.clip_h) cv.px[y0 * cv.w + pxk0] = col;
        if (y1 < cv.clip_h) cv.px[y1 * cv.w + pxk0] = col;
      }
      if (pxk1 >= 0 && pxk1 < cv.clip_w) {
        if (y0 < cv.clip_h) cv.px[y0 * cv.w + pxk1] = col;
        if (y1 < cv.clip_h) cv.px[y1 * cv.w + pxk1] = col;
      }
    }
  }
}

// ---- People: paper dolls ----
// A base body plus clothing and weapon overlays, the way CDDA draws its
// characters.  You wear what you're actually wearing; islanders get outfits
// picked from their role, their faction's type, and (for guards) a uniform
// that differs from one faction to the next.

void draw_overlay(const std::string &id, int px, int py)
{
  std::map<std::string, Tile_ref>::iterator it = TS.ids.find(id);
  if (it != TS.ids.end() && it->second.fg >= 0) {
    tiles_blit(SHEET_TILES, it->second.fg, TS.tw, TS.th, px, py,
               TW_DRAW, TH_DRAW, 0);
  }
}

// The name an item's picture goes by: its shown name, or its plain one ("RAM", shown as
// "stick of RAM")
std::string item_picture_name(Item &it)
{
  std::string n = it.get_name();
  return resolve("item", n).empty() && it.get_type() ? it.get_type()->name : n;
}

// The tile id an item resolves to ("t shirt" -> "tshirt"), or ""
std::string item_tile_id(Item &it)
{
  const std::vector<std::string> &ids = resolve("item", item_picture_name(it));
  return ids.empty() ? "" : ids[0];
}

#define PICKV(arr, h) (arr[(h) % (sizeof(arr) / sizeof(arr[0]))])

// Overlays for an islander, bottom layer first.  role: settler, guard,
// bandit, rifleman.  h is a per-person hash, fh a per-faction one.
void outfit_for(const std::string &role, unsigned int h, unsigned int fh,
                int ftype, bool male, std::vector<std::string> &out)
{
// Snakeskin: townspeople dress by what kind of faction they live among.  Each
// kind: tops, bottoms, feet, heads ("" for bare), one extra thing or none
  if (role == "settler" && ftype >= 0 && ftype < FACTION_MAX) {
    struct Dress { const char* tops[6]; const char* legs[3]; const char* feet[2];
                   const char* heads[6]; const char* extra[4]; };
    static const Dress DRESS[FACTION_MAX] = {
      { { "jacket_flannel", "sweater", "coat_rain", "jacket_jean", "striped_shirt", "apron_leather" },   // settlers
        { "jeans", "fishing_waders", "pants" }, { "boots", "sneakers" },
        { "straw_hat", "hat_cotton", "", "hat_newsboy", "", "" }, { "", "", "", "" } },
      { { "jacket_army", "army_top", "jumpsuit", "army_top", "tank_top", "jacket_army" },                // military
        { "pants_army", "pants_army", "pants_cargo" }, { "boots_combat", "boots_combat" },
        { "beret", "", "hat_boonie", "", "hat_ball", "" }, { "", "", "", "" } },
      { { "cassock", "robe", "cassock", "longshirt", "robe", "cassock" },                                // faith
        { "pants", "pants", "pants" }, { "leathersandals", "boots" },
        { "", "", "", "wool_hoodie", "", "" }, { "holy_symbol", "", "holy_symbol", "" } },
      { { "blazer", "suit", "waistcoat", "dress_shirt", "peacoat", "suit" },                             // traders
        { "pants", "pants", "jeans" }, { "dress_shoes", "boots" },
        { "fedora", "porkpie", "", "bowhat", "", "tophat" }, { "", "", "", "" } },
      { { "longshirt", "robe", "tunic_rag", "duster", "longshirt", "robe" },                             // bandits
        { "pants", "pants_cargo", "pants" }, { "leathersandals", "boots" },
        { "turban", "keffiyeh", "", "turban", "keffiyeh", "" }, { "scarf", "", "vest_leather", "" } },
      { { "poncho", "cloak", "tunic_rag", "coat_fur", "poncho", "tunic_rag" },                           // nomads
        { "pants_leather", "loincloth", "pants_leather" }, { "mocassins", "footrags_leather" },
        { "hat_fur", "", "bandana", "", "", "hat_fur" }, { "patchwork_scarf", "", "", "" } },
      { { "coat_lab", "technician_shirt_blue", "longshirt", "coat_lab", "jacket_chef", "technician_shirt_blue" },   // medics
        { "pants", "technician_pants_blue", "pants" }, { "sneakers", "sneakers" },
        { "", "", "mask_dust", "", "", "" }, { "gloves_medical", "", "", "" } },
      { { "jumpsuit", "technician_shirt_gray", "apron_leather", "jumpsuit", "technician_shirt_gray", "vest_leather" },   // machinists
        { "technician_pants_gray", "jeans", "pants_cargo" }, { "boots_steel", "boots" },
        { "hat_hard", "", "hat_hard", "hat_ball", "", "bandana" }, { "gloves_leather", "goggles_swim", "gloves_leather", "" } }
    };
    const Dress &d = DRESS[ftype];
    out.push_back(PICKV(d.legs, h >> 5));
    if (ftype == FACTION_BANDITS && (h >> 9) % 6 == 2) out.push_back("longshirt");
    out.push_back(PICKV(d.tops, h >> 9));
    out.push_back(PICKV(d.feet, h >> 13));
    std::string more = PICKV(d.extra, h >> 19), hat = PICKV(d.heads, h >> 15);
    if (!more.empty()) out.push_back(more);
    if (!hat.empty()) out.push_back(hat);
    return;
  }
  const char* tops[] = { "tshirt", "longshirt", "polo_shirt", "hoodie",
                         "sweater", "jacket_flannel", "coat_rain",
                         "apron_leather", "dress_shirt", "jacket_jean",
                         "tank_top", "house_coat" };
  if (role == "miner") {
    const char* tops9[] = { "tank_top", "jacket_flannel", "longshirt" };
    out.push_back("pants_cargo");
    out.push_back(PICKV(tops9, h >> 5));
    out.push_back("boots_steel");
    out.push_back("hat_hard");
    out.push_back("wield:pickaxe");
    return;
  }
  const char* bottoms[] = { "jeans", "pants", "pants_cargo", "shorts" };
  const char* dresses[] = { "dress", "sundress", "skirt" };
  const char* heads[] = { "", "", "", "", "straw_hat", "hat_ball", "hat_cotton",
                          "bandana", "hat_knit", "cowboy_hat", "fedora",
                          "hat_hunting" };
  const char* feet[] = { "sneakers", "boots" };
  if (role == "settler") {
    if (!male && (h >> 3) % 10 < 3) {
      out.push_back(PICKV(dresses, h >> 5));
    } else {
      out.push_back(PICKV(bottoms, h >> 5));
      out.push_back(PICKV(tops, h >> 9));
    }
    out.push_back(PICKV(feet, h >> 13));
    std::string hat = PICKV(heads, h >> 15);
    if (!hat.empty()) out.push_back(hat);
    return;
  }
  if (role == "bandit" || role == "rifleman") {
// Loose layers, a headscarf, a chest rig over it all.  The gang's own coat and
// scarf: most of a crew match
    const char* coats[] = { "longshirt", "robe", "tunic_rag", "duster", "vest_leather" };
    const char* faces[] = { "keffiyeh", "turban", "keffiyeh", "turban" };
    const char* blades[] = { "machete", "knife_combat", "machete", "hatchet" };
    std::string coat = PICKV(coats, (fh >> 3) + ((h >> 11) % 3 == 0));
    out.push_back((h >> 6) % 2 ? "pants_cargo" : "pants");
    if (coat != "longshirt") out.push_back("longshirt");
    out.push_back(coat);
    out.push_back((h >> 8) % 2 ? "boots_combat" : "leathersandals");
    if (role == "rifleman") out.push_back("chestrig");
    if ((h >> 14) % 2) out.push_back("scarf");
    out.push_back(PICKV(faces, (fh >> 7) + ((h >> 13) % 3 == 0)));
    out.push_back(std::string("wield:") + (role == "rifleman" ? "ak47" : PICKV(blades, h >> 17)));
    return;
  }
// Guards: a uniform per faction, styled by what kind of faction it is
  switch (ftype) {
    case FACTION_MILITARY: {
      const char* tops2[] = { "jacket_army", "army_top", "jacket_army" };
      const char* hats2[] = { "helmet_army", "beret", "hat_boonie", "helmet_army" };
      const char* guns2[] = { "m4a1", "fn_fal", "scar_l", "m4a1" };
      out.push_back("pants_army");
      out.push_back(PICKV(tops2, fh >> 3));
      out.push_back("boots_combat");
      out.push_back(PICKV(hats2, fh >> 7));
      out.push_back(std::string("wield:") + PICKV(guns2, (fh >> 11) + (h >> 5) % 2));
    } break;
    case FACTION_FAITH: {
      const char* robes[] = { "cassock", "cloak", "poncho", "kimono" };
      const char* hats3[] = { "", "hat_knit", "", "bandana" };
      const char* guns3[] = { "remington_870", "rifle_308", "ruger_mini" };
      out.push_back("pants");
      out.push_back(PICKV(robes, fh >> 3));
      out.push_back("boots");
      std::string hat = PICKV(hats3, fh >> 7);
      if (!hat.empty()) out.push_back(hat);
      out.push_back(std::string("wield:") + PICKV(guns3, (fh >> 11) + (h >> 5) % 2));
    } break;
    case FACTION_TRADERS: {
      const char* coats4[] = { "blazer", "waistcoat", "jacket_leather", "trenchcoat" };
      const char* hats4[] = { "fedora", "hat_ball", "cowboy_hat", "" };
      const char* guns4[] = { "uzi", "shotgun_s", "remington_870", "m1911" };
      out.push_back("pants_cargo");
      out.push_back("dress_shirt");
      out.push_back(PICKV(coats4, fh >> 3));
      out.push_back("boots");
      std::string hat = PICKV(hats4, fh >> 7);
      if (!hat.empty()) out.push_back(hat);
      out.push_back(std::string("wield:") + PICKV(guns4, (fh >> 11) + (h >> 5) % 2));
    } break;
    case FACTION_NOMADS: {
      const char* tops6[] = { "poncho", "coat_rain", "poncho" };
      const char* guns6[] = { "shotgun_d", "rifle_22", "shotgun_d" };
      out.push_back("pants_cargo");
      out.push_back(PICKV(tops6, fh >> 3));
      out.push_back("boots");
      out.push_back("bandana");
      out.push_back(std::string("wield:") + PICKV(guns6, (fh >> 11) + (h >> 5) % 2));
    } break;
    case FACTION_MEDICS: {
      const char* guns7[] = { "remington_870", "m1911", "ruger_mini" };
      out.push_back("pants");
      out.push_back("coat_lab");
      out.push_back("boots");
      out.push_back("gloves_medical");
      out.push_back(std::string("wield:") + PICKV(guns7, (fh >> 11) + (h >> 5) % 2));
    } break;
    case FACTION_MACHINISTS: {
      const char* tops8[] = { "jumpsuit", "apron_leather", "jacket_leather" };
      const char* guns8[] = { "remington_870", "nailgun", "pipe_shotgun" };
      out.push_back("pants_cargo");
      out.push_back("technician_shirt_gray");
      out.push_back(PICKV(tops8, fh >> 3));
      out.push_back("boots_steel");
      out.push_back("gloves_leather");
      out.push_back("hat_hard");
      out.push_back(std::string("wield:") + PICKV(guns8, (fh >> 11) + (h >> 5) % 2));
    } break;
    default: {      // settlers' militia: work clothes and hunting guns
      const char* coats5[] = { "jacket_flannel", "coat_rain", "vest_leather",
                               "jacket_jean", "hoodie" };
      const char* hats5[] = { "hat_boonie", "hat_hunting", "cowboy_hat",
                              "straw_hat", "hat_ball" };
      const char* guns5[] = { "ruger_mini", "remington_870", "shotgun_d",
                              "rifle_22" };
      out.push_back("jeans");
      out.push_back(PICKV(coats5, fh >> 3));
      out.push_back("boots");
      out.push_back(PICKV(hats5, fh >> 7));
      out.push_back(std::string("wield:") + PICKV(guns5, (fh >> 11) + (h >> 5) % 2));
    } break;
  }
// Snakeskin: a small place's militia carry what they have; a big town's
// veterans wear armour over the uniform and carry battle rifles
  if (role == "militia" || role == "veteran") {
    for (int i = (int)out.size() - 1; i >= 0; i--) {
      if (out[i].compare(0, 6, "wield:") == 0) out.erase(out.begin() + i);
    }
    if (role == "militia") {
      const char* g[] = { "shotgun_d", "remington_870", "rifle_22" };
      out.push_back(std::string("wield:") + PICKV(g, h >> 7));
    } else {
      const char* g[] = { "fn_fal", "m4a1", "scar_l" };
      out.push_back("modularvestkevlar");
      out.push_back("helmet_army");
      out.push_back(std::string("wield:") + PICKV(g, h >> 7));
    }
  }
}

// Snakeskin: ChestHole has one body for men and women (a short blond crop),
// so a woman gets a chin-length bob that hugs her face and flicks out at the
// ends.  Drawn on the tileset's 24-pixel grid (left side; the right mirrors it
// about x = 22, the head's middle), scaled to the zoom.
void draw_bob_hair(int px, int py)
{
  static const char* BOB[] = {    // x = 2..6, rows 5..14
    "..OHH", ".OSHH", ".OSHL", ".OSHH", ".OSHO",
    ".OSHO", ".OSHO", "OSSHO", "ODSO.", ".OO.."
  };
  const int ROWS = sizeof(BOB) / sizeof(BOB[0]);
  int T = TW_DRAW, U = TH_DRAW;
  for (int r = 0; r < ROWS; r++) {
    int y = 5 + r;
    for (int c = 0; c < 5; c++) {
      char k = BOB[r][c];
      if (k == '.') continue;
      unsigned int rgb = (k == 'O') ? 0x331d0e : (k == 'S') ? 0xe8af15 :
                         (k == 'L') ? 0xfffa9a : (k == 'D') ? 0xd28909 : 0xfde349;
      int xs[2] = { 2 + c, 22 - (2 + c) };
      for (int side = 0; side < 2; side++) {
        int x0 = px + xs[side] * T / 24, x1 = px + (xs[side] + 1) * T / 24;
        int y0 = py + y * U / 24, y1 = py + (y + 1) * U / 24;
        if (x1 > x0 && y1 > y0) tiles_fill(x0, y0, x1 - x0, y1 - y0, rgb);
      }
    }
  }
}

// Hats, helmets, masks: drawn over the hair
bool headwear_tile(const std::string &o)
{
  if (o.find("hoodie") != std::string::npos) return false;
  static const char* k[] = { "hat", "helmet", "beret", "bandana", "hood", "cap",
                             "keffiyeh", "mask", "balclava", "southwester",
                             "sou_wester", "hairpin", "turban", "fedora", "porkpie" };
  for (int i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
    if (o.find(k[i]) != std::string::npos) return true;
  }
  return false;
}

void draw_outfit(const std::vector<std::string> &outfit, bool male, int px,
                 int py, const Looks* looks = NULL)
{
  bool hat = false;
  for (int i = 0; looks && i < outfit.size(); i++) {
    hat = hat || (headwear_tile(outfit[i]) && outfit[i].find("hairpin") == std::string::npos &&
                  outfit[i].find("mask") == std::string::npos);
  }
// Clothes first, then (for a woman) her hair, then hats and what's in hand
  for (int pass = 0; pass < 2; pass++) {
    if (pass == 1 && looks) draw_look_hair(*looks, male, px, py, TW_DRAW, TH_DRAW, hat);
    else if (pass == 1 && !male) draw_bob_hair(px, py);
    for (int i = 0; i < outfit.size(); i++) {
      const std::string &o = outfit[i];
      bool wield = (o.compare(0, 6, "wield:") == 0);
      if ((pass == 1) != (wield || headwear_tile(o))) continue;
      if (wield) {
        draw_overlay("overlay_wielded_" + o.substr(6), px, py);
      } else {
        std::string g = male ? "overlay_male_worn_" : "overlay_female_worn_";
        if (TS.ids.count(g + o)) {
          draw_overlay(g + o, px, py);
        } else {
          draw_overlay("overlay_worn_" + o, px, py);
        }
      }
    }
  }
}

// An islander, bandit or boat crew member
void draw_islander(const std::string &role, int uid, int fac, int px, int py)
{
  unsigned int h = hash3(uid, uid * 7, 11);
  unsigned int fh = hash3(fac + 1000, 3, 5);
  int ftype = -1;
  if (fac >= 0 && GAME.worldmap && fac < GAME.worldmap->history.factions.size()) {
    ftype = GAME.worldmap->history.factions[fac].type;
  }
  bool male = GAME.islander_male(uid, role);
  draw_overlay(male ? "npc_male" : "npc_female", px, py);
// A little variety in faces
  if (male && (h >> 21) % 6 == 0) draw_overlay("overlay_mutation_ALBINO", px, py);
  if (!male) {                          // every woman: lashes and lips
    const char* faces[] = { "overlay_female_mutation_PRETTY",
                            "overlay_female_mutation_BEAUTIFUL",
                            "overlay_female_mutation_BEAUTIFUL2" };
    draw_overlay(PICKV(faces, h >> 23), px, py);
  }
  std::vector<std::string> outfit;
  outfit_for(role, h, fh, ftype, male, outfit);
  draw_outfit(outfit, male, px, py);
}

// You: your body, what you're wearing, what's in your hands
void draw_player_doll(Player* p, bool male, int px, int py)
{
  bool own = p->looks.set;                 // the looks you picked (looks.cpp)
  if (own) draw_look_body(p->looks, male, px, py, TW_DRAW, TH_DRAW, false);
  else draw_overlay(male ? "player_male" : "player_female", px, py);
  if (!male && !own) draw_overlay("overlay_female_mutation_PRETTY", px, py);   // lashes, lips
  std::vector<std::string> outfit;
  for (int i = 0; i < p->items_worn.size(); i++) {
    std::string id = item_tile_id(p->items_worn[i]);
    if (!id.empty()) outfit.push_back(id);
  }
  if (p->weapon.is_real()) {
    std::string id = item_tile_id(p->weapon);
    if (!id.empty()) outfit.push_back("wield:" + id);
  }
  draw_outfit(outfit, male, px, py, own ? &p->looks : NULL);
}

// Which islander look a monster gets, or "" for none
std::string islander_role(const std::string &name)
{
  if (name == "settler") return "settler";
  if (name == "guard") return "guard";
  if (name == "militiaman") return "militia";
  if (name == "veteran guard") return "veteran";
  if (name == "bandit") return "bandit";
  if (name == "bandit rifleman") return "rifleman";
  if (name == "miner") return "miner";
  return "";
}

// Snakeskin: a body - the creature's own picture, lying where it fell in its
// blood; people in the clothes they had on.  The picture is painted twice over a
// corner of the screen (on black, on white) to cut it out, and kept.
struct Body_look { std::vector<unsigned int> px; };       // 0xAARRGGBB, TW_DRAW x TH_DRAW

void draw_corpse(Item &it, int px, int py)
{
  static std::map<std::string, Body_look> looks;
  std::string name = it.get_corpse()->name;
  int who = it.body_who(), T = TW_DRAW;
  std::string role = islander_role(name);
  std::string key = name + "/" + std::to_string(role.empty() ? who % 6 : who) + "/" +
                    std::to_string(it.body_side()) + "/" + std::to_string(T);
  int bw, bh;
  unsigned int* buf = tiles_buffer(bw, bh);
  std::map<std::string, Body_look>::iterator f = looks.find(key);
  if (f == looks.end()) {
    if (looks.size() > 400) looks.clear();
    std::vector<unsigned int> keep(T * T), on[2];
    for (int y = 0; y < T; y++) for (int x = 0; x < T; x++) keep[y * T + x] = buf[y * bw + x];
    std::string season = TILE_SEASON;
    bool upper = TILE_UPPER, ground = TILE_ON_GROUND;
    TILE_SEASON = "";
    for (int k = 0; k < 2; k++) {
      for (int y = 0; y < T; y++) for (int x = 0; x < T; x++) buf[y * bw + x] = k ? 0xFFFFFF : 0;
      if (!role.empty()) {
        draw_islander(role, who, it.body_side(), 0, 0);
      } else {
        std::string n = name;
        if (n == "zombie" || n == "horde zombie") n = "zombie " + std::to_string(1 + who % 3);
        const std::vector<std::string> &ids = resolve("monster", n);
        TILE_UPPER = true;                                  // without its shadow
        for (int i = 0; i < ids.size(); i++) {
          if (ids[i].compare(0, 5, "boat_") != 0) draw_id(ids[i], 0, 0, 0);
        }
      }
      on[k].resize(T * T);
      for (int y = 0; y < T; y++) for (int x = 0; x < T; x++) on[k][y * T + x] = buf[y * bw + x] & 0xFFFFFF;
    }
    TILE_SEASON = season; TILE_UPPER = upper; TILE_ON_GROUND = ground;
    for (int y = 0; y < T; y++) for (int x = 0; x < T; x++) buf[y * bw + x] = keep[y * T + x];
    Body_look bl;
    bl.px.assign(T * T, 0);
    std::string genus = it.get_corpse()->genus ? it.get_corpse()->genus->name : "";
    bool dead_already = genus == "zombies" || name == "drowned";
    bool cold = genus == "crabs" || name.find("spider") != std::string::npos;
    unsigned int blood = dead_already ? 0x3E1C16 : cold ? 0x3C5450 : 0x6E1512;
// Two feet or a view from the front: on its side.  Drawn side-on: on its back
    bool back = cold || name.find("rat") != std::string::npos || name.find("rabbit") != std::string::npos;
    bool lying = name == "crawler", mirror = (who / 6) % 2;
    for (int y = 0; y < T; y++) {
      for (int x = 0; x < T; x++) {
        float fx = (x + 0.5f) / T - 0.5f, fy = (y + 0.5f) / T - 0.56f;
        float edge = 1.0f + 0.16f * std::sin(std::atan2(fy, fx) * 5 + who % 7) +
                     0.08f * std::sin(std::atan2(fy, fx) * 11 + who % 5);
        float d = std::sqrt(fx * fx / 0.2f + fy * fy / 0.11f);
        if (d < edge) bl.px[y * T + x] = (d < edge - 0.16f ? 0xD0000000u : 0x80000000u) | blood;
      }
    }
    for (int y = 0; y < T; y++) {
      for (int x = 0; x < T; x++) {
        int sx, sy;
        int mx = mirror ? T - 1 - x : x;
        if (lying) { sx = mx; sy = y; }
        else if (back) { sx = mx; sy = T - 1 - y; }
        else { sx = y; sy = mx; }                           // head to the left (or right)
        unsigned int a = on[0][sy * T + sx], b = on[1][sy * T + sx];
        int al = 255 - ((int)((b >> 8) & 255) - (int)((a >> 8) & 255));
        if (al < 40) continue;
        int c[3], grey;
        for (int k = 0; k < 3; k++) c[k] = std::min(255, (int)((a >> (16 - 8 * k)) & 255) * 255 / al);
        grey = (c[0] * 30 + c[1] * 59 + c[2] * 11) / 100;
        for (int k = 0; k < 3; k++) c[k] = (c[k] * 3 + grey) / 4 * 82 / 100;
        bl.px[y * T + x] = ((unsigned int)(al > 150 ? 255 : al) << 24) | (c[0] << 16) | (c[1] << 8) | c[2];
      }
    }
    f = looks.insert(std::make_pair(key, bl)).first;
  }
  for (int y = std::max(0, -py); y < T && py + y < bh; y++) {
    for (int x = std::max(0, -px); x < T && px + x < bw; x++) {
      unsigned int s = f->second.px[y * T + x], a = s >> 24;
      if (!a) continue;
      unsigned int &d = buf[(py + y) * bw + px + x], n = 255 - a;
      d = ((((s >> 16) & 255) * a + ((d >> 16) & 255) * n) / 255) << 16 |
          ((((s >> 8) & 255) * a + ((d >> 8) & 255) * n) / 255) << 8 | (((s & 255) * a + (d & 255) * n) / 255);
    }
  }
}

void draw_item(Item &it, int px, int py)
{
  if (it.get_item_class() == ITEM_CLASS_CORPSE && it.get_corpse()) draw_corpse(it, px, py);
  else draw_thing("item", item_picture_name(it), it.top_glyph(), px, py);
}

// What lies on a square: the top thing.  A body shows under what fell on it, that small
void draw_pile(std::vector<Item> &items, int px, int py)
{
  int body = -1;
  for (int i = 0; i < items.size(); i++) {
    if (items[i].get_item_class() == ITEM_CLASS_CORPSE && items[i].get_corpse()) body = i;
  }
  if (body >= 0) draw_item(items[body], px, py);
  if (body == (int)items.size() - 1) return;
  int full = TW_DRAW;
  if (body >= 0) {
    TW_DRAW = TH_DRAW = full * 5 / 8;
    px += full - TW_DRAW;
    py += full - TW_DRAW;
  }
  draw_item(items.back(), px, py);
  TW_DRAW = TH_DRAW = full;
}

// Snakeskin: aiming over the water - a dot along the way, a cross-hair on the spot
void draw_mark(glyph g, int px, int py)
{
  int bw, bh, T = TW_DRAW;
  unsigned int* buf = tiles_buffer(bw, bh);
  bool cross = g.symbol == 'X';
  unsigned int col = cross ? 0xF04038 : 0xF0D040;
  float w = std::max(1.0f, T / 14.0f);
  for (int y = 0; y < T; y++) {
    for (int x = 0; x < T; x++) {
      int xx = px + x, yy = py + y;
      if (xx < 0 || yy < 0 || xx >= bw || yy >= bh) continue;
      float fx = std::fabs(x + 0.5f - T * 0.5f), fy = std::fabs(y + 0.5f - T * 0.5f);
      float d = std::sqrt(fx * fx + fy * fy), off;
      if (cross) {
        off = std::fabs(d - T * 0.3f) - w * 0.5f;
        float tick = std::min(fx, fy) - w * 0.5f;
        if (d > T * 0.18f && d < T * 0.46f) off = std::min(off, tick);
      } else {
        off = d - T * 0.1f;
      }
      if (off <= 0) buf[yy * bw + xx] = col;
      else if (off <= 1.0f) buf[yy * bw + xx] = 0x241408;
    }
  }
}

} // namespace

// Snakeskin: test log - every name the game can put on the map that has no picture
std::string letters_drawn()
{
  std::string out;
  for (std::set<std::string>::iterator it = LETTERS_DRAWN.begin(); it != LETTERS_DRAWN.end(); it++) out += " [" + *it + "]";
  return out;
}

template <class P> static void letters_in(P &pool, const char* kind, std::string &out, int &n)
{
  for (auto it = pool.instances.begin(); it != pool.instances.end(); it++, n++) {
    std::string name = (*it)->name;
    if (std::string(kind) == "monster" && !islander_role(name).empty()) continue;
    if (name != "corpse" && resolve(kind, name).empty()) out += std::string(" [") + kind + ": " + name + "]";
  }
}

std::string letters_possible()
{
  std::string out;
  int n = 0;
  letters_in(TERRAIN, "terrain", out, n);
  letters_in(FURNITURE_TYPES, "furniture", out, n);
  letters_in(FIELDS, "field", out, n);
  letters_in(ITEM_TYPES, "item", out, n);
  letters_in(MONSTER_TYPES, "monster", out, n);
  return std::to_string(n) + " things checked, letters:" + (out.empty() ? " none" : out);
}

// Snakeskin: whether an islander is a man or a woman - once you know them
// (Game::person, saved), from that; otherwise from their uid
bool Game::islander_male(int uid, const std::string &role)
{
  std::map<int, Person>::iterator it = people_known.find(uid);
  if (it != people_known.end()) return it->second.male;
  unsigned int h = hash3(uid, uid * 7, 11);
  return (role == "settler") ? (h % 2 == 0) : (h % 10 < 7);
}

bool tiles_ready()
{
  return TS.loaded;
}

bool tiles_init()
{
  std::string dir = "gfx/ChestHole";
  std::ifstream idx((dir + "/tiles.idx").c_str());
  if (!idx.is_open()) {
    return false;
  }
  std::string sheet = "tiles.png", fallback = "fallback.png", row;
  while (std::getline(idx, row)) {     // one entry per line
    std::istringstream ss(row);
    std::string word;
    if (!(ss >> word)) continue;
    if (word == "TILESIZE") {
      ss >> TS.tw >> TS.th;
    } else if (word == "TILESHEET") {
      ss >> sheet;
    } else if (word == "FALLBACK") {
      ss >> fallback;
    } else {
      Tile_ref r;
      int rot = 0;
      if (ss >> r.fg >> r.bg) {
        if (ss >> rot) r.rotates = (rot != 0);
        TS.ids[word] = r;
      }
    }
  }
  if (!tiles_load_sheet(SHEET_TILES, (dir + "/" + sheet).c_str()) ||
      !tiles_load_sheet(SHEET_FALLBACK, (dir + "/" + fallback).c_str())) {
    return false;
  }
// Name overrides
  std::ifstream map((DATA_DIR + "/tiles_map.txt").c_str());
  std::string line;
  while (std::getline(map, line)) {
    if (line.empty() || line[0] == '#') continue;
    int colon = line.find(':'), eq = line.find(" = ");
    if (colon == std::string::npos || eq == std::string::npos) continue;
    std::string kind = line.substr(0, colon);
    std::string name = line.substr(colon + 1, eq - colon - 1);
    while (!name.empty() && name[0] == ' ') name.erase(0, 1);
    while (!name.empty() && name[name.size() - 1] == ' ') name.erase(name.size() - 1);
    std::string id = line.substr(eq + 3);
    while (!id.empty() && (id[id.size() - 1] == ' ' || id[id.size() - 1] == '\r')) {
      id.erase(id.size() - 1);
    }
    TS.alias[kind + ":" + name] = id;
  }
  TS.loaded = true;
  return true;
}

void Game::record_overlay(Tripoint local, glyph g)
{
  tile_overlays[local.x * 100000 + local.y] = g;
}

// How many map cells the view shows, in either mode
void Game::view_cells(int &cols, int &rows)
{
  if (TILES_MODE && TS.loaded) {
    int fw, fh;
    get_font_size(fw, fh);
    cols = w_map->sizex() * fw / TILE_ZOOM;
    rows = w_map->sizey() * fh / TILE_ZOOM;
  } else {
    cols = w_map->sizex();
    rows = w_map->sizey();
  }
}

// Scripted runs (testmode.cpp {seeall}, {view}): see everything / look elsewhere
bool SCRIPT_SEE_ALL = false;
Tripoint SCRIPT_VIEW(-1, -1, -1);    // absolute view centre, or x < 0

void Game::change_zoom(int dir)
{
  const int levels[] = { 12, 16, 24, 32, 48 };
  const int n = 5;
  if (!TILES_MODE || !TS.loaded) {
    return;                             // tiles only; no message (UI, not game)
  }
  int cur = 2;
  for (int i = 0; i < n; i++) {
    if (levels[i] == TILE_ZOOM) cur = i;
  }
  if (dir == 0) {                       // cycle, smaller first
    cur = (cur == 0) ? n - 1 : cur - 1;
  } else {
    cur += dir;
    if (cur < 0) cur = 0;
    if (cur >= n) cur = n - 1;
  }
  TILE_ZOOM = levels[cur];
}


// ---------------------------------------------------------------------------
// Snakeskin: seasons and the time of day, painted over the tiles.  Ground is
// sorted into plants, sand, water and built things; each season recolours
// them (spring fresh with flowers, summer lush, autumn turning, winter under
// snow), and the light follows the sun: warm at dawn and dusk, dark and blue
// at night.

namespace {

// Trees and bushes are drawn over the ground of their neighbours
bool standing_plant(const std::string &ter)
{
  return is_tree_name(ter) || ter == "underbrush" || ter == "blueberry bush" ||
         ter == "stump" || ter == "tall grass" || ter == "hedge" || ter == "heather";
}

// Snakeskin: things that aren't plants but stand on the ground the same way:
// boulders and workshop pieces (their sprites have no ground of their own).
// Their ground takes the season, they don't (no green boulders in spring).
bool standing_object(const std::string &ter)
{
  return ter == "boulder" || ter == "forge" || ter == "anvil" || ter == "stone anvil" ||
         ter == "workbench" || ter == "faction banner" || ter == "faction pennant" ||
         ter == "faction standard" || ter == "great flag" || ter == "rain barrel" ||
         ter == "drying rack" || ter == "smoking rack";
}

// Does the picture leave part of its square bare?
bool shows_ground(const std::string &id)
{
  if (id.compare(0, 5, "draw_") == 0) return id != "draw_boulder" ? id.compare(0, 11, "draw_floor_") != 0 : true;
  const char* pieces[] = { "", "@center", "@unconnected", "@edge", "@corner", "@end_piece", "@t_connection" };
  for (int i = 0; i < 7; i++) {
    std::map<std::string, Tile_ref>::iterator it = TS.ids.find(id + pieces[i]);
    if (it == TS.ids.end()) continue;
    if (it->second.fg < 0) return it->second.bg < 0 || tiles_cover(SHEET_TILES, it->second.bg, TS.tw, TS.th) < 0.97f;
    if (tiles_cover(SHEET_TILES, it->second.fg, TS.tw, TS.th) < 0.97f) return true;
  }
  return false;
}

bool own_ground(const std::string &id)
{
  return id == "t_dirt" || id == "t_grass" || id == "t_sand" || id == "t_rock_floor";
}

// Snakeskin: anything drawn see-through over the ground of its neighbours:
// trees and boulders, terrains whose tile is a ground layer with something on it
// (rubble, low walls, graves, fences), and any whose picture doesn't fill its square
// (doors, counters, ladders, pumps) - but not the ground covers themselves
bool find_stands(const std::string &ter)
{
  if (standing_plant(ter) || standing_object(ter)) return true;
  if (ter == "grass" || ter == "wildflowers" || ter == "bluebells" || ter == "ash" || ter == "dry grass" ||
      ter == "wooden pier" || ter == "empty" || ter.find("pavement") != std::string::npos ||
      ter.find("water") != std::string::npos) {
    return false;
  }
  const std::vector<std::string> &ids = resolve("terrain", ter);
  if (ids.empty() || ids[0].empty()) return false;
  if (ids.size() == 1) return ids[0].compare(0, 5, "draw_") != 0 && shows_ground(ids[0]);
  if (ids[0] == "t_rock_floor") return shows_ground(ids[1]);
  if (ids[0].compare(0, 7, "sk_cut_") == 0) return true;
  return own_ground(ids[0]);
}

bool stands_on_ground(const std::string &ter)
{
  static std::map<std::string, bool> known;
  std::map<std::string, bool>::iterator it = known.find(ter);
  if (it == known.end()) it = known.insert(std::make_pair(ter, find_stands(ter))).first;
  return it->second;
}

// Snakeskin: sorts what's next to something into what it can be standing on
enum Under_kind { UNDER_NONE, UNDER_SOIL, UNDER_WATER, UNDER_BUILT };

bool room_floor(const std::string &ter)
{
  return ter == "floor" || ter == "woven rug" || ter == "roof" ||
         (ter.size() > 6 && ter.compare(ter.size() - 6, 6, " floor") == 0 && ter != "hole in the floor");
}

bool built_ground(const std::string &ter)
{
  return room_floor(ter) || ter == "stone path" || ter == "wooden pier" ||
         ter.find("pavement") != std::string::npos;
}

Under_kind under_kind(Terrain* t, std::string &as)
{
  const std::string &n = t->name;
  as = n;
  if (built_ground(n)) {
    if (n.find("pavement") != std::string::npos) as = "pavement";     // no stray road markings
    return UNDER_BUILT;
  }
  if (n == "grass" || n == "wildflowers" || n == "bluebells" || n == "tall grass" ||
      n == "grave" || n == "grave plot") as = "grass";
  else if (n == "sand" || n == "beach sand" || n == "dry grass" || n == "cactus" || n == "beach") as = "sand";
  else if (n == "ash") as = "ash";
  else if (n == "dirt" || n == "mud" || n == "fresh grave" || n == "dirt mound" ||
           n == "tilled soil" || n == "planted soil" || n.find(" crop") != std::string::npos) as = "dirt";
  else return t->has_flag(TF_WATER) ? UNDER_WATER : UNDER_NONE;
  return UNDER_SOIL;
}

// What (x, y) stands on: the commonest ground next to it, looking a little
// further if it's hemmed in (the sides count double the corners).  Indoor things
// take the room's floor; what stands on a border, the commoner side; plants
// keep to soil.
std::string ground_under(Map* map, int x, int y, int z)
{
  Tile* mine = map->get_tile(x, y, z);
  const std::string me = mine && mine->terrain ? mine->terrain->name : "";
  bool plant = standing_plant(me);
  static const char* OPEN[] = { "fence", "palisade", "railing", "wall", "faction", "flag", "boulder",
                                "rubble", "pump", "ladder" };
  bool open_air = false;                     // as likely outside a house as in it
  for (int i = 0; i < 10 && !open_air; i++) open_air = me.find(OPEN[i]) != std::string::npos;
  for (int r = 1; r <= 3; r++) {
    std::map<std::string, int> soil, water, built;
    int rooms = 0;
    for (int dx = -r; dx <= r; dx++) {
      for (int dy = -r; dy <= r; dy++) {
        if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
        Tile* n = map->get_tile(x + dx, y + dy, z);
        if (!n || !n->terrain) continue;
        std::string as;
        Under_kind k = under_kind(n->terrain, as);
        int wgt = (dx == 0 || dy == 0) ? 2 : 1;
        if (k == UNDER_SOIL) soil[as] += wgt;
        else if (k == UNDER_WATER && (r == 1 || !plant)) water[as] += wgt;
        else if (k == UNDER_BUILT && !plant) {
          built[as] += wgt;
          if (room_floor(as)) rooms += wgt;
        }
      }
    }
    std::string best[3];
    int most[3] = { 0, 0, 0 };
    std::map<std::string, int>* all[3] = { &soil, &water, &built };
    for (int k = 0; k < 3; k++) {
      for (std::map<std::string, int>::iterator it = all[k]->begin(); it != all[k]->end(); it++) {
        if (k == 2 && rooms > 0 && !open_air && !room_floor(it->first)) continue;
        if (it->second > most[k]) { most[k] = it->second; best[k] = it->first; }
      }
    }
    if (rooms > 0 && !open_air) return best[2];
    if (most[2] > most[0] && most[2] >= most[1]) return best[2];
    if (most[1] > most[0]) return best[1];
    if (most[0] > 0) {
      const char* order[] = { "dirt", "grass", "ash", "sand" };       // on a tie, the later
      for (int i = 0; i < 4; i++) {
        if (soil.count(order[i]) && soil[order[i]] == most[0]) best[0] = order[i];
      }
      return best[0];
    }
  }
  if (z < 0) return z == -1 ? "earth floor" : "cave floor";
  if (!plant && (z > 0 || (mine && mine->terrain && mine->terrain->has_flag(TF_INDOORS)))) return "wood floor";
  return "dirt";
}

// SG_EVERGREEN: pines keep their colour through the autumn; SG_HEATHER: the
// moor's heather, purple-brown but for the snow
enum Season_ground { SG_PLANTS, SG_EVERGREEN, SG_HEATHER, SG_ASH, SG_SAND, SG_WATER,
                     SG_BUILT };

Season_ground season_ground(Terrain* t)
{
  if (t->has_flag(TF_WATER)) return SG_WATER;
  const std::string &n = t->name;
  if (n == "pine tree" || n == "rag-tied pine") return SG_EVERGREEN;
  if (n == "heather") return SG_HEATHER;
  if (n == "ash") return SG_ASH;
  if (n == "cactus" || n == "dry grass") return SG_SAND;
  if (n == "tilled soil" || n == "planted soil" || n == "young crop" ||   // Snakeskin: farm
      n == "growing crop" || n == "ripe crop") return SG_BUILT;            // plots stay earth
  const char* plants[] = { "grass", "tree", "forest", "shrub", "brush", "bush",
                           "flower", "field", "farm", "moss", "marsh", "swamp",
                           "mangrove", "crop", "weed", "oak", "bluebell", "heather",
                           "stump" };
  for (int i = 0; i < sizeof(plants) / sizeof(plants[0]); i++) {
    if (n.find(plants[i]) != std::string::npos) return SG_PLANTS;
  }
  if (n == "dirt" || n == "mud" || n == "ash" || n == "dirt mound") return SG_PLANTS;
  if (n.find("sand") != std::string::npos || n.find("beach") != std::string::npos) {
    return SG_SAND;
  }
  return SG_BUILT;
}

inline int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

inline unsigned int mix_rgb(unsigned int c, int r2, int g2, int b2, int m256)
{
  int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  r += ((r2 - r) * m256) >> 8;
  g += ((g2 - g) * m256) >> 8;
  b += ((b2 - b) * m256) >> 8;
  return (clamp255(r) << 16) | (clamp255(g) << 8) | clamp255(b);
}

unsigned int tile_hash(int x, int y)
{
  unsigned int h = (unsigned int)x * 73856093u ^ (unsigned int)y * 19349663u;
  h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
  return h;
}

void season_cell(unsigned int* px, int stride, int x0, int y0, int w, int h,
                 int clip_w, int clip_h, Season season, Season_ground g,
                 int ax, int ay)
{
  unsigned int hs = tile_hash(ax, ay);
  int turn = 128 + (int)(hs % 128);              // autumn: how far this tile has turned
  for (int y = y0; y < y0 + h && y < clip_h; y++) {
    if (y < 0) continue;
    unsigned int* row = px + y * stride;
    for (int x = x0; x < x0 + w && x < clip_w; x++) {
      if (x < 0) continue;
      unsigned int c = row[x];
      int r = (c >> 16) & 255, gg = (c >> 8) & 255, b = c & 255;
      int lum = (r * 3 + gg * 6 + b) / 10;
      Season_ground gs = g;
      if (g == SG_HEATHER) {                      // greens to purple-brown
        if (season != SEASON_WINTER && gg > r && gg > b) {
          c = mix_rgb(c, 112 + lum / 5, 66 + lum / 8, 100 + lum / 5, 180);
          r = (c >> 16) & 255; gg = (c >> 8) & 255; b = c & 255;
        }
        gs = SG_PLANTS;
      } else if (g == SG_ASH) {                   // burnt ground: grey
        if (season != SEASON_WINTER) {
          c = mix_rgb(c, lum * 9 / 10, lum * 9 / 10, lum, 150);
          r = (c >> 16) & 255; gg = (c >> 8) & 255; b = c & 255;
        }
        gs = SG_BUILT;
      }
      Season_ground g = gs;
      switch (season) {
        case SEASON_WINTER:
// The tileset's winter sprites carry the snow; this only cools and dusts
// them so tiles without a winter sprite still match
          if (g == SG_PLANTS || g == SG_EVERGREEN) {
            c = mix_rgb(c, 232, 238, 246, 40 + lum * 60 / 255);
          } else if (g == SG_SAND) {
            c = mix_rgb(c, 226, 232, 240, 60);
          } else if (g == SG_WATER) {
            c = mix_rgb(c, lum, lum + 6, lum + 14, 90);           // grey winter sea
          } else {
            c = mix_rgb(c, 225, 230, 238, 40);
          }
          break;
        case SEASON_AUTUMN:                         // evergreens keep their green
          if (g == SG_PLANTS && gg > r && gg > b) {
            int green = gg - (r > b ? r : b);
            int nr = r + green * 9 / 10 + 20, ng = gg - green * 2 / 5, nb = b * 3 / 4;
            c = mix_rgb(c, clamp255(nr), clamp255(ng), clamp255(nb), turn);
          } else if (g == SG_WATER) {
            c = mix_rgb(c, lum, lum, lum + 8, 30);
          }
          break;
        case SEASON_SUMMER:                         // deep, saturated greens
          if (g == SG_PLANTS || g == SG_EVERGREEN) {
            c = (clamp255(r * 76 / 100) << 16) | (clamp255(gg * 110 / 100 + 4) << 8) |
                clamp255(b * 66 / 100);
          } else if (g == SG_WATER || g == SG_SAND) {
            c = mix_rgb(c, clamp255(r + 12), clamp255(gg + 12), clamp255(b + 10), 128);
          }
          break;
        default:                                    // spring: fresh, light green
          if (g == SG_PLANTS || g == SG_EVERGREEN) {
            c = (clamp255(r * 96 / 100 + 14) << 16) | (clamp255(gg * 112 / 100 + 22) << 8) |
                clamp255(b * 90 / 100 + 2);
          }
          break;
      }
      row[x] = c;
    }
  }
// Spring flowers on some grassy tiles
  if (season == SEASON_SPRING && g == SG_PLANTS && hs % 5 == 0) {
    const unsigned int cols[3] = { 0xF4E04A, 0xF29BC2, 0xFFFFFF };
    for (int k = 0; k < 3; k++) {
      unsigned int hk = tile_hash(ax * 7 + k, ay * 13 - k);
      int fx = x0 + 2 + (int)(hk % (unsigned)(w > 4 ? w - 4 : 1));
      int fy = y0 + 2 + (int)((hk >> 8) % (unsigned)(h > 4 ? h - 4 : 1));
      unsigned int fc = cols[(hk >> 16) % 3];
      for (int dy = 0; dy < 2; dy++) {
        for (int dx = 0; dx < 2; dx++) {
          int X = fx + dx, Y = fy + dy;
          if (X >= 0 && Y >= 0 && X < clip_w && Y < clip_h) px[Y * stride + X] = fc;
        }
      }
    }
  }
}

// The light: day 0..1 (Time::daylight); warm while the sun is low
void daylight_tint(unsigned int* px, int stride, int w, int h, float day, bool evening,
                   bool under = false)
{
  if (under) {
// Snakeskin: below ground there's no sky - lamplight, dim and a little warm,
// not moonlight blue (earth stays brown)
    for (int y = 0; y < h; y++) {
      unsigned int* row = px + y * stride;
      for (int x = 0; x < w; x++) {
        unsigned int c = row[x];
        int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
        row[x] = (clamp255(r * 150 >> 8) << 16) | (clamp255(g * 138 >> 8) << 8) |
                 clamp255(b * 118 >> 8);
      }
    }
    return;
  }
  if (day >= 0.999f) return;
// Scales, never adds, so the unlit dark stays black
  float k = 0.34f + 0.66f * day;                         // brightness
  float low = 1.0f - (day < 0.5f ? (0.5f - day) : (day - 0.5f)) * 2.0f;  // peaks mid-twilight
  if (day < 0.15f) low = 0;
  float warm = low * (evening ? 0.16f : 0.10f);          // golden at dusk, paler at dawn
  float night = 1.0f - day;
  int kr = (int)(256 * k * (1.0f + warm) * (1.0f - 0.30f * night));
  int kg = (int)(256 * k * (1.0f + warm * 0.25f) * (1.0f - 0.14f * night));
  int kb = (int)(256 * k * (1.0f - warm * 0.8f) * (1.0f + 0.22f * night));
  for (int y = 0; y < h; y++) {
    unsigned int* row = px + y * stride;
    for (int x = 0; x < w; x++) {
      unsigned int c = row[x];
      int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
      row[x] = (clamp255(r * kr >> 8) << 16) | (clamp255(g * kg >> 8) << 8) |
               clamp255(b * kb >> 8);
    }
  }
}

// A small "z" over a sleeper
void sleep_mark(unsigned int* px, int stride, int x0, int y0, int clip_w, int clip_h)
{
  const char* zz[5] = { "####", "...#", "..#.", ".#..", "####" };
  for (int y = 0; y < 5; y++) {
    for (int x = 0; x < 4; x++) {
      if (zz[y][x] != '#') continue;
      for (int s = 0; s < 2; s++) {
        int X = x0 + x + s, Y = y0 + y;
        if (X >= 0 && Y >= 0 && X < clip_w && Y < clip_h) px[Y * stride + X] = 0xE8F0FF;
      }
    }
  }
}

} // namespace

// The local map view, as tiles, in the w_map rectangle
extern bool SCRIPT_SEE_ALL;
extern Tripoint SCRIPT_VIEW;

void Game::draw_tiles_view()
{
  if (!TS.loaded || !w_map || !player || !map) {
    return;
  }
  Entity_index_scope index_scope;     // entity_at() without a search each
  Sight_scope sight_scope(map, player->pos.z);
  int fw, fh;
  get_font_size(fw, fh);
  int pw = w_map->sizex() * fw, ph = w_map->sizey() * fh;
  TW_DRAW = TH_DRAW = TILE_ZOOM;
  int cols = pw / TW_DRAW, rows = ph / TH_DRAW;
  int ox = (pw - cols * TW_DRAW) / 2, oy = (ph - rows * TH_DRAW) / 2;
  tiles_fill(0, 0, pw, ph, 0);

  int range = player->sight_range(get_light_level());
  int z = player->pos.z;
// Snakeskin: weather stays out of doors - which squares have a roof over them,
// worked out as they're asked for
  std::vector<char> roofs;
  bool roof_me = under_roof(player->pos, roofs);
  int room_range = roof_me ? player->sight_range(light_no_weather()) : range;
  int x0 = player->pos.x - cols / 2, y0 = player->pos.y - rows / 2;
  if (SCRIPT_VIEW.x >= 0) {             // scripted runs: look somewhere else
    Tripoint v = to_local(SCRIPT_VIEW);
    x0 = v.x - cols / 2;
    y0 = v.y - rows / 2;
  }
  int turn = time.get_turn();
  std::vector<char> seen(cols * rows, 0);
  std::vector<char> known(cols * rows, 0);

  Canvas cv;
  cv.px = tiles_buffer(cv.w, cv.h);
  cv.clip_w = pw;
  cv.clip_h = ph;
  cv.seen = &seen;
  cv.known = &known;
  cv.cols = cols;
  cv.rows = rows;
  cv.ox = ox;
  cv.oy = oy;

// Pass 1: ground, furniture, items, fields
  std::vector<Banner_spot> banners;
  switch (time.get_season()) {
    case SEASON_SUMMER: TILE_SEASON = "_season_summer"; break;
    case SEASON_AUTUMN: TILE_SEASON = "_season_autumn"; break;
    case SEASON_WINTER: TILE_SEASON = "_season_winter"; break;
    default:            TILE_SEASON.clear();            break;
  }
  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      int tx = x0 + cx, ty = y0 + cy;
      int px = ox + cx * TW_DRAW, py = oy + cy * TH_DRAW;
      bool visible = SCRIPT_SEE_ALL ||
                     map->senses(player->pos.x, player->pos.y, z, tx, ty, z,
                                 range, SENSE_SIGHT) ||
                     (room_range > range &&
                      rl_dist(player->pos, Tripoint(tx, ty, z)) <= room_range &&
                      under_roof(Tripoint(tx, ty, z), roofs) &&
                      map->senses(player->pos.x, player->pos.y, z, tx, ty, z,
                                  room_range, SENSE_SIGHT));
      Tripoint abs_pos = to_absolute(Tripoint(tx, ty, z));
      TILE_AT = Point(abs_pos.x, abs_pos.y);
      Tile* t = map->get_tile(tx, ty, z);
      int mem = 0;
      if (visible) {
        remember(abs_pos, t && t->furniture.is_real());
      } else if ((mem = memory_at(abs_pos)) == 0) {
        continue;    // never seen: dark
      }
      if (!t || !t->terrain) {
        continue;
      }
      known[cx * rows + cy] = 1;
      if (visible) {
        seen[cx * rows + cy] = 1;
      }
// Snakeskin: open air upstairs shows what's below it, faded
      if (z > 0 && t->terrain->has_flag(TF_OPEN_SPACE)) {
        int bz = z - 1;
        Tile* b = map->get_tile(tx, ty, bz);
        while (bz > 0 && b && b->terrain && b->terrain->has_flag(TF_OPEN_SPACE)) {
          b = map->get_tile(tx, ty, --bz);
        }
        if (!b || !b->terrain || b->terrain->has_flag(TF_OPEN_SPACE)) continue;
        std::string bn = b->terrain->name;
        int bgroup = connect_group(bn), bmask = 0;
        const int ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
        for (int d = 0; d < 4; d++) {
          Tile* n = map->get_tile(tx + ddx[d], ty + ddy[d], bz);
          if (!n || !n->terrain) continue;
          if (n->terrain->name == bn || (bgroup != 0 && connect_group(n->terrain->name) == bgroup)) {
            bmask |= (1 << d);
          }
        }
        std::string bunder = stands_on_ground(bn) ? ground_under(map, tx, ty, bz) : "";
        if (!bunder.empty()) {
          draw_thing("terrain", bunder, b->terrain->sym, px, py, 15);
          TILE_ON_GROUND = true;
        }
        draw_thing("terrain", bn, b->terrain->sym, px, py, bmask);
        TILE_ON_GROUND = false;
        if (b->furniture.is_real()) {
          draw_thing("furniture", b->furniture.get_name(), b->furniture.get_glyph(), px, py);
        } else if (!b->items.empty()) {
          draw_pile(b->items, px, py);
        }
        below_cell(cv, px, py, visible);
        continue;
      }
      std::string ter = t->terrain->name;
      int group = connect_group(ter);
      int mask = 0;
      const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
      for (int d = 0; d < 4; d++) {
        Tile* n = map->get_tile(tx + dx[d], ty + dy[d], z);
        if (!n || !n->terrain) continue;
        const std::string &nn = n->terrain->name;
        if (nn == ter || (group != 0 && connect_group(nn) == group)) {
          mask |= (1 << d);
// Snakeskin: a boulder (or rubble...) out in the water stands on that water,
// so the water round it runs on under it with no shore edge
        } else if (n->terrain->has_flag(TF_WATER) != t->terrain->has_flag(TF_WATER) &&
                   stands_on_ground(nn) &&
                   ground_under(map, tx + dx[d], ty + dy[d], z) == ter) {
          mask |= (1 << d);
        }
      }
// A tree or bush stands on the ground around it (grass, sand, ash), not on
// the dirt square its sprite comes with
      std::string under = stands_on_ground(ter) ? ground_under(map, tx, ty, z) : "";
      if (!under.empty()) {
        draw_thing("terrain", under, t->terrain->sym, px, py, 15);
        TILE_ON_GROUND = true;
// Not a plant: its ground takes the season now, before it's drawn on top
// (pass 2b leaves the thing itself alone)
        if (visible && !standing_plant(ter)) {
          Season_ground ug = (under == "sand") ? SG_SAND : (under == "ash") ? SG_ASH :
                             (under.find("water") != std::string::npos) ? SG_WATER :
                             built_ground(under) ? SG_BUILT : SG_PLANTS;
          season_cell(cv.px, cv.w, px, py, TW_DRAW, TH_DRAW, pw, ph, time.get_season(), ug,
                      abs_pos.x, abs_pos.y);
        }
      }
      if (ter == "faction banner" || ter == "faction pennant" || ter == "great flag" ||
          ter == "faction standard") {
        banners.push_back(Banner_spot(px, py, abs_pos.x / SUBMAP_SIZE, abs_pos.y / SUBMAP_SIZE,
                                      ter == "faction pennant" ? 0 : ter == "great flag" ? 2 :
                                      ter == "faction standard" ? 3 : 1));
      }                                  // drawn tall, after the season (below)
      TILE_PICKED = fruit_season(ter) >= 0 && plant_picked(abs_pos);
      draw_thing("terrain", ter, t->terrain->sym, px, py, mask);
      TILE_PICKED = false;
      TILE_ON_GROUND = false;
      if (!visible) {
// Remembered, not seen: the ground and anything fixed, in grey - furniture
// only where there was some when you saw it
        if (t->furniture.is_real() && mem == 2) {
          draw_thing("furniture", t->furniture.get_name(),
                     t->furniture.get_glyph(), px, py);
        }
        grey_cell(cv, px, py);
        continue;
      }
    }
  }
  TILE_SEASON.clear();

// Pass 2a: heavy seas and the storm belt read darker before you sail into
// them (roughness of the world tile, eased across tile centres)
  if (worldmap && z == 0) {
    for (int cx = 0; cx < cols; cx++) {
      for (int cy = 0; cy < rows; cy++) {
        if (!seen[cx * rows + cy]) continue;
        int tx = x0 + cx, ty = y0 + cy;
        if (!map->has_flag(TF_WATER, tx, ty, z)) continue;
        Tripoint a = to_absolute(Tripoint(tx, ty, z));
        float fx = (a.x - SUBMAP_SIZE / 2) / (float)SUBMAP_SIZE;
        float fy = (a.y - SUBMAP_SIZE / 2) / (float)SUBMAP_SIZE;
        int wx = (int)floor(fx), wy = (int)floor(fy);
        float ax = fx - wx, ay = fy - wy;
// a firmer edge: the change happens over the middle 40% between tile centres
        ax = std::max(0.0f, std::min(1.0f, (ax - 0.3f) / 0.4f));
        ay = std::max(0.0f, std::min(1.0f, (ay - 0.3f) / 0.4f));
        float r = (1 - ax) * (1 - ay) * worldmap->roughness(wx, wy) +
                  ax * (1 - ay) * worldmap->roughness(wx + 1, wy) +
                  (1 - ax) * ay * worldmap->roughness(wx, wy + 1) +
                  ax * ay * worldmap->roughness(wx + 1, wy + 1);
        if (r < 0.05f) continue;
        int alpha = r <= 1 ? (int)(r * 120) : 120 + (int)((r - 1) * 75);  // heavy 120, storm 195
        int px = ox + cx * TW_DRAW, py = oy + cy * TH_DRAW;
        for (int yy = 0; yy < TH_DRAW; yy++) {
          for (int xx = 0; xx < TW_DRAW; xx++) {
            cv.blend(px + xx, py + yy, 0x050A1C, alpha);
          }
        }
      }
    }
  }

// Pass 2: the sea moving - ripples on open water, foam in the wake
  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      if (!seen[cx * rows + cy]) continue;
      int tx = x0 + cx, ty = y0 + cy;
      Tile* t = map->get_tile(tx, ty, z);
      if (!t || !t->terrain || t->furniture.is_real()) continue;
      const std::string &ter = t->terrain->name;
      bool deep = (ter == "deep salt water" || ter == "deep water");
      if (deep || ter == "shallow salt water" || ter == "shallow water") {
        Tripoint a = to_absolute(Tripoint(tx, ty, z));
        draw_ripple(cv, ox + cx * TW_DRAW, oy + cy * TH_DRAW, a.x, a.y, turn,
                    deep);
      }
    }
  }
  if (aboard) {
    for (int i = 0; i < wake.size(); i++) {
      Tripoint loc = to_local(wake[i]);
      int cx = loc.x - x0, cy = loc.y - y0;
      if (loc.z != z || cx < 0 || cy < 0 || cx >= cols || cy >= rows ||
          !map->has_flag(TF_WATER, loc)) {
        continue;
      }
      int age = (int)wake.size() - 1 - i;
      draw_foam(cv, ox + cx * TW_DRAW, oy + cy * TH_DRAW, wake[i].x, wake[i].y,
                age, turn);
    }
  }

// Pass 2b: the season, on everything seen (remembered tiles stay grey)
  Season season = time.get_season();
  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      if (!seen[cx * rows + cy]) continue;
      int tx = x0 + cx, ty = y0 + cy;
      Tile* t = map->get_tile(tx, ty, z);
      if (!t || !t->terrain) continue;
      Tripoint a = to_absolute(Tripoint(tx, ty, z));
      Season_ground sg = season_ground(t->terrain);
      if (standing_plant(t->terrain->name)) {
        std::string under = ground_under(map, tx, ty, z);
        if (under == "sand") sg = SG_SAND;
        else if (under == "ash") sg = SG_ASH;
      } else if (stands_on_ground(t->terrain->name)) {
        sg = SG_BUILT;          // its ground took the season in pass 1
      }
      season_cell(cv.px, cv.w, ox + cx * TW_DRAW, oy + cy * TH_DRAW, TW_DRAW, TH_DRAW,
                  pw, ph, season, sg, a.x, a.y);
    }
  }

// Pass 2c: what lies or stands on it, after the season (the grass's green used to
// run over everything lying in it)
  const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      if (!seen[cx * rows + cy]) continue;
      int tx = x0 + cx, ty = y0 + cy;
      int px = ox + cx * TW_DRAW, py = oy + cy * TH_DRAW;
      Tile* t = map->get_tile(tx, ty, z);
      if (!t || !t->terrain || (z > 0 && t->terrain->has_flag(TF_OPEN_SPACE))) continue;
      if (t->furniture.is_real()) {
// Furniture joins its own kind next door (a pool table two tiles long)
        std::string fname = t->furniture.get_name();
        int fmask = 0;
        for (int d = 0; d < 4; d++) {
          Tile* n = map->get_tile(tx + dx[d], ty + dy[d], z);
          if (n && n->furniture.is_real() && n->furniture.get_name() == fname) {
            fmask |= (1 << d);
          }
        }
        draw_thing("furniture", fname, t->furniture.get_glyph(), px, py, fmask);
      } else if (!t->items.empty()) {
        draw_pile(t->items, px, py);
      }
      if (t->field.is_valid() && t->field.type && t->field.type->name == "hearth fire") {
// A fire laid in a stove or pit: small flames over it, not the tileset's
// solid blaze (which hides the stove)
        int w = TW_DRAW, h = TH_DRAW;
        unsigned int seed = hash3(tx, ty, GAME.time.get_turn());
        for (int k = 0; k < 3; k++) {
          float cx = px + w * (0.32f + 0.18f * k) + (int)((seed >> (k * 3)) % 3) - 1;
          float base = py + h * 0.78f;
          float fh = h * (k == 1 ? 0.42f : 0.30f) * (0.85f + ((seed >> (k * 5)) % 4) * 0.08f);
          float fw = w * 0.11f;
          for (int yy = 0; yy < (int)fh; yy++) {
            float f = yy / fh;                 // 0 at the base, 1 at the tip
            float half = fw * (1.0f - f) * (f < 0.25f ? 0.7f + f * 1.2f : 1.0f);
            for (int xx = (int)(-half); xx <= (int)half; xx++) {
              float edge = half > 0 ? std::fabs((float)xx) / (half + 0.5f) : 1.0f;
              unsigned int col = (edge < 0.4f && f < 0.6f) ? 0xFFF2A0 :
                                 (edge < 0.75f ? 0xFFA020 : 0xD8401A);
              int x = (int)cx + xx, y = (int)base - yy;
              if (cv.visible(x, y)) cv.blend(x, y, col, 235);
            }
          }
        }
      } else if (t->field.is_valid()) {
// By the field's type ("acid"), not its strength ("acid splatter")
        draw_thing("field", t->field.type ? t->field.type->name :
                   t->field.get_name(), t->field.top_glyph(), px, py);
      }
    }
  }

// Pass 3: boats - yours, then any boat-crewed monsters
  Tripoint deck = to_local(boat.pos);
  if (boat.exists && deck.z == z) {
    draw_vessel(cv, ox + (deck.x - x0 + 0.5f) * TW_DRAW,
                oy + (deck.y - y0 + 0.5f) * TH_DRAW, boat.headx, boat.heady,
                boat.cls, boat.plating, boat.paint, &boat.deck, 0);
  }
// Snakeskin: ships about their business - a real hull in her owners' colours
// (bandits black), their flag at the stern, a net over the side if she's
// fishing.  Her crew are drawn standing on deck in pass 4.
  for (std::map<int, Ship_info>::iterator sit = ships.begin(); sit != ships.end(); sit++) {
    const Ship_info &si = sit->second;
    Tripoint lp = ship_local(si);
    if (lp.z != z) continue;
    float cxp = ox + (lp.x - x0 + 0.5f) * TW_DRAW, cyp = oy + (lp.y - y0 + 0.5f) * TH_DRAW;
    int paint = si.owned ? si.stored.paint : (si.kind == SHIP_BANDIT) ? 7 : ship_paint(si.faction);
    float ux = si.hx, uy = si.hy;
    normalize(ux, uy);
    bool swamped = ship_swamped(si);
    std::vector<unsigned int> sea;             // the water before she's drawn on it
    int hr = (BOAT_CLASSES[si.cls].length + 2) * TW_DRAW;
    int bx0 = std::max(0, (int)cxp - hr), by0 = std::max(0, (int)cyp - hr);
    int bx1 = std::min(cv.clip_w, (int)cxp + hr), by1 = std::min(cv.clip_h, (int)cyp + hr);
    if (swamped && bx0 < bx1) {
      for (int y = by0; y < by1; y++) {
        sea.insert(sea.end(), cv.px + y * cv.w + bx0, cv.px + y * cv.w + bx1);
      }
    }
    draw_vessel(cv, cxp, cyp, si.hx, si.hy, si.cls, 0, paint, NULL, 3);
    if (si.cannon && !si.stripped) {           // the gunboat's gun, forward, laid on you
      float sc = TW_DRAW / 24.0f, gx = cxp + ux * 2 * TW_DRAW, gy = cyp + uy * 2 * TW_DRAW;
      float ax = ux, ay = uy;
      if (si.trained && !si.derelict) {
        ax = ox + (player->pos.x - x0 + 0.5f) * TW_DRAW - gx;
        ay = oy + (player->pos.y - y0 + 0.5f) * TH_DRAW - gy;
        normalize(ax, ay);
      }
      soft_disc(cv, gx, gy, 7.5f * sc, 0x101010, 210);
      soft_disc(cv, gx, gy, 6.2f * sc, rgb(84, 88, 94), 255);
      soft_disc(cv, gx, gy, 3.6f * sc, rgb(52, 54, 60), 255);
      for (float t = 0; t < 17 * sc; t += 0.5f) {
        float half = (t > 14.5f * sc ? 2.4f : 1.7f) * sc;
        for (float v = -half; v <= half; v += 0.5f) {
          cv.blend((int)(gx + ax * t - ay * v), (int)(gy + ay * t + ax * v),
                   v < -half * 0.3f ? rgb(104, 108, 116) : rgb(38, 40, 46), 255);
        }
      }
    }
// Heeled over and going down by the stern: the sea comes back over that side
// of her, with a line of foam where it laps the deck
    if (!sea.empty()) {
      float hl = BOAT_CLASSES[si.cls].length * TW_DRAW * 0.5f;
      float hb = boat_beam(si.cls) * TW_DRAW * 0.5f;
      float mid = (boat_beam(si.cls) == 2) ? 0.5f * TW_DRAW : 0;
      for (int y = by0; y < by1; y++) {
        for (int x = bx0; x < bx1; x++) {
          unsigned int under = sea[(y - by0) * (bx1 - bx0) + x - bx0];
          unsigned int &d = cv.px[y * cv.w + x];
          if (d == under) continue;            // no hull here
          float rx = x + 0.5f - cxp, ry = y + 0.5f - cyp;
          float along = (rx * ux + ry * uy) / hl, across = (-rx * uy + ry * ux - mid) / hb;
          float lap = 0.06f * sinf(along * 14 + turn * 0.5f);
          float deep = across * 0.6f - along * 0.8f + lap;
          if (deep < 0) continue;
          int a = std::min(235, 120 + (int)(deep * 170));
          int r = (d >> 16) & 255, g = (d >> 8) & 255, b = d & 255;
          int ur = (under >> 16) & 255, ug = (under >> 8) & 255, ub = under & 255;
          if (deep < 0.09f) { ur = 214; ug = 228; ub = 234; a = 170; }
          d = rgb(r + (ur - r) * a / 256, g + (ug - g) * a / 256, b + (ub - b) * a / 256);
        }
      }
    }
    if (!si.derelict) {
      Hull_paint fp = paint_for(HULL_PLAYER, 0, paint);
      float back = (BOAT_CLASSES[si.cls].length / 2) * TW_DRAW;
      int fx = (int)(cxp - ux * back), fy = (int)(cyp - uy * back);
      int s8 = std::max(1, TW_DRAW / 12);
      for (int k = 0; k < 6 * s8; k++) cv.blend(fx, fy - k, 0x3A2A1A, 255);   // staff
      for (int yy = 0; yy < 3 * s8; yy++) {
        for (int xx = 0; xx < 5 * s8; xx++) {
          cv.blend(fx + 1 + xx, fy - 6 * s8 + yy, rgb(fp.r, fp.g, fp.b),
                   (xx + yy) % 5 == 0 ? 200 : 255);
        }
      }
    }
    if (si.kind == SHIP_FISHER && !si.angry && !si.derelict) {
      float sx = -uy, sy = ux;                         // over the side
      float out = (boat_beam(si.cls) * 0.5f + 0.9f) * TW_DRAW;
      for (int k = -6; k <= 6; k++) {
        float bx = cxp + sx * out + ux * k * TW_DRAW * 0.18f;
        float by = cyp + sy * out + uy * k * TW_DRAW * 0.18f;
        for (int j = -2; j <= 2; j++) {
          cv.blend((int)(bx + sx * j * 2), (int)(by + sy * j * 2), 0xD8D4C4,
                   (k + j) % 2 ? 90 : 150);
        }
        if (k == -6 || k == 6) cv.blend((int)bx, (int)by, 0xE04030, 255);
      }
    }
  }

// Pass 4: whoever's standing where
  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      if (!seen[cx * rows + cy]) continue;
      int tx = x0 + cx, ty = y0 + cy;
      int px = ox + cx * TW_DRAW, py = oy + cy * TH_DRAW;
      Entity* ent = entities.entity_at(tx, ty, z);
      if (!ent) continue;
      if (ent->is_player()) {
        draw_player_doll(player, player->male, px, py);
      } else if (ent->is_monster()) {
        Monster* mon = static_cast<Monster*>(ent);
        std::string name = mon->type ? mon->type->name : "";
        std::string role = islander_role(name);
        if (!role.empty()) {
          draw_islander(role, mon->uid, faction_of(mon), px, py);
          if (mon->asleep) sleep_mark(cv.px, cv.w, px + TW_DRAW - 9, py + 1, pw, ph);
          continue;
        }
        const std::vector<std::string> &ids = resolve("monster", name);
        if (!ids.empty() && ids[0].compare(0, 5, "boat_") == 0) {
// A crewed boat: hull pointed at you, crew on deck
          float hx = player->pos.x - tx, hy = player->pos.y - ty;
          normalize(hx, hy);
          bool patrol = (ids[0] == "boat_patrol");
          bool merchant = (ids[0] == "boat_merchant");
          int ihx = (hx > 0.38f) ? 1 : (hx < -0.38f) ? -1 : 0;
          int ihy = (hy > 0.38f) ? 1 : (hy < -0.38f) ? -1 : 0;
          draw_vessel(cv, px + TW_DRAW * 0.5f, py + TH_DRAW * 0.5f, ihx, ihy,
                      0, 0, 0, NULL, patrol ? 2 : 1);
// Crew drawn a size smaller, a little aft, so the hull shows around them
          int full = TW_DRAW, small = TW_DRAW * 3 / 4;
          int sx = px + (full - small) / 2 - (int)(hx * full * 0.2f);
          int sy = py + (full - small) / 2 - (int)(hy * full * 0.2f);
          TW_DRAW = TH_DRAW = small;
          if (merchant) {
            draw_islander("settler", mon->uid, merchant_faction.count(mon->uid) ?
                          merchant_faction[mon->uid] : -1, sx, sy);
          } else if (patrol) {
            draw_islander("guard", mon->uid, patrol_faction, sx, sy);
          } else {
            draw_islander("rifleman", mon->uid, raider_faction, sx, sy);
          }
          TW_DRAW = TH_DRAW = full;
        } else {
          if (name == "zombie" || name == "horde zombie") {   // a horde isn't all one face
            name = "zombie " + std::to_string(1 + (mon->uid * 7 + 3) % 3);
          }
          draw_thing("monster", name, ent->get_glyph(), px, py);
        }
      } else {
        LETTERS_DRAWN.insert("creature: " + ent->get_name());
        draw_glyph(ent->get_glyph(), px, py);
      }
    }
  }

// Pass 4a: faction banners - after the people and boats, so the cloth hides
// whoever stands or swims behind it (north of the post; nothing can stand
// in front of it on the post's own square).  A post with the cloth hanging half a
// tile above it - whoever holds the place now, a rag if nobody does
  for (int i = 0; i < 2 * (int)banners.size(); i++) {      // great flags last
    const Banner_spot &b = banners[i % banners.size()];
    if ((b.kind == 2) != (i >= (int)banners.size())) continue;
    int fac = -1;
    if (worldmap) {
      History &h = worldmap->history;
      int s = worldmap->footprint_settlement(b.wx, b.wy);
      int best_d = 2;
      for (int k = 0; s < 0 && k < h.settlements.size(); k++) {
        if (h.settlements[k].state != SETTLEMENT_ALIVE) continue;
        int d = rl_dist(h.settlements[k].pos, Point(b.wx, b.wy));
        if (d < best_d) { best_d = d; s = k; }
      }
      if (s >= 0 && s < h.settlements.size() && h.settlements[s].state == SETTLEMENT_ALIVE) {
        fac = h.settlements[s].faction;
      }
    }
    draw_banner(cv, b.px, b.py, fac, worldmap ? &worldmap->history : NULL, b.kind,
                time.get_turn() / 10);
  }

// Pass 4b: the light of the hour over everything in the view
  daylight_tint(cv.px, cv.w, pw, ph, player->pos.z < 0 ? 0.f : time.daylight(),
                time.get_hour() >= 12, player->pos.z < 0);   // Snakeskin: lamplit underground

// Pass 4c: the weather - grey skies, fog thickening with distance, rain and
// snow falling (not indoors), lightning
  if (player->pos.z >= 0) {     // Snakeskin: no weather underground
    int wn = weather_now();
    int dim = 256;
    switch (wn) {
      case WEATHER_CLOUDY:   dim = 236; break;
      case WEATHER_DRIZZLE:  dim = 224; break;
      case WEATHER_RAIN:     dim = 206; break;
      case WEATHER_THUNDER:  dim = 184; break;
      case WEATHER_SNOW:     dim = 232; break;
      case WEATHER_BLIZZARD: dim = 220; break;
    }
    bool flash = (wn == WEATHER_THUNDER && hash3(turn, 3, 11) % 37 == 0);
    std::vector<char> dry(cols * rows, 0);         // squares the weather can't reach
    for (int cx = 0; cx < cols; cx++) {
      for (int cy = 0; cy < rows; cy++) {
        dry[cx * rows + cy] = seen[cx * rows + cy] &&
                              under_roof(Tripoint(x0 + cx, y0 + cy, z), roofs);
      }
    }
    auto is_dry = [&](int x, int y) {
      int cx = (x - ox) / TW_DRAW, cy = (y - oy) / TH_DRAW;
      return x >= ox && y >= oy && cx < cols && cy < rows && dry[cx * rows + cy];
    };
    int pcx = ox + (player->pos.x - x0) * TW_DRAW + TW_DRAW / 2;
    int pcy = oy + (player->pos.y - y0) * TH_DRAW + TH_DRAW / 2;
    if (dim < 256 || wn == WEATHER_FOG || wn == WEATHER_BLIZZARD || flash) {
      for (int y = 0; y < ph; y++) {
        unsigned int* row = cv.px + y * cv.w;
        for (int x = 0; x < pw; x++) {
          unsigned int c = row[x];
          int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
          int lum = (r * 3 + g * 6 + b) / 10;
          r = (r * 3 + lum) / 4; g = (g * 3 + lum) / 4; b = (b * 3 + lum) / 4;   // greyer
          r = r * dim >> 8; g = g * dim >> 8; b = b * dim >> 8;
          int scx = (x - ox) / TW_DRAW, scy = (y - oy) / TH_DRAW;
          bool in_sight = x >= ox && y >= oy && scx < cols && scy < rows &&
                          seen[scx * rows + scy];
          if ((wn == WEATHER_FOG || wn == WEATHER_BLIZZARD) && in_sight &&
              !(roof_me && dry[scx * rows + scy])) {   // none inside the room you're in
            float d = sqrtf((float)((x - pcx) * (x - pcx) + (y - pcy) * (y - pcy))) /
                      TW_DRAW;
            int a = std::min(230, (int)(d * (wn == WEATHER_FOG ? 38 : 30)));
            int fr = 150, fg = 156, fb = 162;
            if (time.daylight() < 0.5f) { fr = 40; fg = 46; fb = 56; }
            if (c == 0) a = 0;                  // the unseen dark stays dark
            r += (fr - r) * a / 256; g += (fg - g) * a / 256; b += (fb - b) * a / 256;
          }
          if (flash && c != 0) {
            r = std::min(255, r * 3 / 2 + 50); g = std::min(255, g * 3 / 2 + 50);
            b = std::min(255, b * 3 / 2 + 60);
          }
          row[x] = (r << 16) | (g << 8) | b;
        }
      }
    }
    int drops = 0;
    bool snow = (wn == WEATHER_SNOW || wn == WEATHER_BLIZZARD);
    if (wn == WEATHER_DRIZZLE) drops = pw * ph / 1400;
    if (wn == WEATHER_RAIN)    drops = pw * ph / 500;
    if (wn == WEATHER_THUNDER) drops = pw * ph / 260;
    if (wn == WEATHER_SNOW)    drops = pw * ph / 700;
    if (wn == WEATHER_BLIZZARD) drops = pw * ph / 200;
    for (int i = 0; i < drops; i++) {
      unsigned int h = hash3(i, turn, 7);
      int x = h % pw, y = (h >> 11) % ph;
      int cx = (x - ox) / TW_DRAW, cy = (y - oy) / TH_DRAW;
      if (cx < 0 || cy < 0 || cx >= cols || cy >= rows || !seen[cx * rows + cy]) continue;
      if (dry[cx * rows + cy]) continue;
      if (snow) {
        int s = (wn == WEATHER_BLIZZARD && (h >> 28) % 2) ? 3 : 2;
        for (int dx = 0; dx < s; dx++) {              // a faint shadow, so flakes
          if (!is_dry(x + dx + 1, y + s)) cv.blend(x + dx + 1, y + s, 0x404858, 120);  // show against the snow
        }
        for (int dy = 0; dy < s; dy++) {
          for (int dx = 0; dx < s; dx++) {
            int fx = x + dx - (wn == WEATHER_BLIZZARD ? dy * 2 : 0);
            if (!is_dry(fx, y + dy)) cv.blend(fx, y + dy, 0xF2F6FF, 210);
          }
        }
      } else {
        int len = 5 + (h >> 24) % 5;
        for (int k = 0; k < len; k++) {
          if (!is_dry(x - k / 3, y + k)) cv.blend(x - k / 3, y + k, 0xB4C4DC, 110);
        }
      }
    }
  }

// Pass 4d: the fog wall round the rim of the world (beyond_world_edge)
  if (player->pos.z >= 0) {
    const float lo = WORLD_EDGE * SUBMAP_SIZE, hi = (WORLDMAP_SIZE - WORLD_EDGE) * SUBMAP_SIZE;
    const float RAMP = 16.0f;
    Tripoint a0 = to_absolute(Tripoint(x0, y0, 0));
    float ax0 = a0.x - (float)ox / TW_DRAW, ay0 = a0.y - (float)oy / TH_DRAW;
    float ax1 = ax0 + (float)pw / TW_DRAW, ay1 = ay0 + (float)ph / TH_DRAW;
    if (ax0 < lo + RAMP || ay0 < lo + RAMP || ax1 > hi - RAMP || ay1 > hi - RAMP) {
      bool night = time.daylight() < 0.5f;
      int fr = night ? 34 : 176, fg = night ? 40 : 182, fb = night ? 50 : 190;
      float drift = turn * 0.03f;
      for (int y = 0; y < ph; y++) {
        float ay = ay0 + (y + 0.5f) / TH_DRAW;
        float dy = std::min((float)(ay - lo), (float)(hi - ay));
        unsigned int* row = cv.px + y * cv.w;
        for (int x = 0; x < pw; x++) {
          float ax = ax0 + (x + 0.5f) / TW_DRAW;
          float d = std::min(dy, std::min(ax - lo, hi - ax));
          if (d >= RAMP) continue;
          float t = 1.0f - d / RAMP;
          t += 0.12f * sinf(ax * 0.55f + drift) * cosf(ay * 0.43f - drift * 0.7f);
          t = std::max(0.0f, std::min(1.0f, t));
          int a = (int)(t * t * 250);
          unsigned int c = row[x];
          int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
          r += (fr - r) * a / 256; g += (fg - g) * a / 256; b += (fb - b) * a / 256;
          row[x] = (r << 16) | (g << 8) | b;
        }
      }
    }
  }

// Pass 5: overlays (aiming marks, markers), the selector path and cursor
  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      int tx = x0 + cx, ty = y0 + cy;
      int px = ox + cx * TW_DRAW, py = oy + cy * TH_DRAW;
      std::map<int, glyph>::iterator ov = tile_overlays.find(tx * 100000 + ty);
      if (ov != tile_overlays.end()) {
        draw_mark(ov->second, px, py);
      }
      if (tile_path.count(tx * 100000 + ty)) {
        for (int y = py; y < py + TH_DRAW; y++) {
          for (int x = px; x < px + TW_DRAW; x++) {
            if (x < pw && y < ph) {
              unsigned int &d = cv.px[y * cv.w + x];
              unsigned int r = (((d >> 16) & 255) * 3 + 255) / 4;
              unsigned int g = (((d >> 8) & 255) * 3 + 200) / 4;
              unsigned int b = ((d & 255) * 3 + 40) / 4;
              d = (r << 16) | (g << 8) | b;
            }
          }
        }
      }
    }
  }
// Snakeskin: the quest giver you marked (J, a quest, m), when in sight
  if (quest_mark_uid >= 0) {
    Entity* g = entities.lookup_uid(quest_mark_uid);
    if (g && !g->dead) {
      int cx = g->pos.x - x0, cy = g->pos.y - y0;
      if (cx >= 0 && cy >= 0 && cx < cols && cy < rows && seen[cx * rows + cy]) {
        draw_cursor(cv, ox + cx * TW_DRAW, oy + cy * TH_DRAW, 0xFF60FF);
      }
    }
  }
  if (tile_cursor_on) {
    int cx = tile_cursor.x - x0, cy = tile_cursor.y - y0;
    if (cx >= 0 && cy >= 0 && cx < cols && cy < rows) {
      draw_cursor(cv, ox + cx * TW_DRAW, oy + cy * TH_DRAW, 0xFFE040);
    }
  }
// Snakeskin: at the helm, the steering cursor - where the wheel points her,
// a couple of tiles off the bow (CDDA's vehicle facing indicator)
  if (aboard && at_helm && boat.exists) {
    int sx = steer_hx, sy = steer_hy;
    if (sx == 0 && sy == 0) { sx = boat.headx; sy = boat.heady; }
    Tripoint deck = to_local(boat.pos);
    int d = BOAT_CLASSES[boat.cls].length / 2 + 2;
    int cx = deck.x + sx * d - x0, cy = deck.y + sy * d - y0;
    if (cx >= 0 && cy >= 0 && cx < cols && cy < rows) {
      draw_cursor(cv, ox + cx * TW_DRAW, oy + cy * TH_DRAW, 0x60E8FF);
    }
  }
  view_x0 = x0;
  view_y0 = y0;
  view_ox = ox;
  view_oy = oy;
  view_seen.swap(seen);
}

// A shot in flight, over the view as it was last drawn
void Game::draw_bullet(Tripoint at)
{
  int fw, fh;
  get_font_size(fw, fh);
  Canvas cv;
  cv.px = tiles_buffer(cv.w, cv.h);
  cv.clip_w = w_map->sizex() * fw;
  cv.clip_h = w_map->sizey() * fh;
  int cols = cv.clip_w / TW_DRAW, rows = cv.clip_h / TH_DRAW, ox = view_ox, oy = view_oy;
  if ((int)view_seen.size() != cols * rows) return;
  cv.seen = cv.known = &view_seen;
  cv.cols = cols;
  cv.rows = rows;
  cv.ox = ox;
  cv.oy = oy;
  int cx = at.x - view_x0, cy = at.y - view_y0;
  if (cx >= 0 && cy >= 0 && cx < cols && cy < rows) {
    float bx = ox + (cx + 0.5f) * TW_DRAW, by = oy + (cy + 0.5f) * TH_DRAW;
    float s = TW_DRAW / 24.0f;
    if (bullet_big) {
      soft_disc(cv, bx + 2 * s, by + 2 * s, 5.0f * s, 0x101010, 110);
      soft_disc(cv, bx, by, 4.0f * s, 0x2A2C30, 255);
      soft_disc(cv, bx - 1.2f * s, by - 1.2f * s, 1.6f * s, 0x8A8C90, 255);
      soft_disc(cv, bx - bullet_dx * 8 * s, by - bullet_dy * 8 * s, 4.5f * s,
                0xD0D0D0, 90);     // a puff of smoke behind it
    } else {
      float hx = bullet_dx, hy = bullet_dy;
      normalize(hx, hy);
      float len = 13.0f * s;
      soft_disc(cv, bx, by, 5.0f * s, 0xFFC040, 70);     // glow
      for (float t = -len; t <= len * 0.4f; t += 0.5f) {
        float px = bx + hx * t, py = by + hy * t;
        int a = (int)(255 * (t + len) / (len * 1.4f));
        cv.blend((int)px, (int)py, 0xFFF2A0, a);
        cv.blend((int)(px - hy), (int)(py + hx), 0xFFB040, a * 3 / 4);
        cv.blend((int)(px + hy), (int)(py - hx), 0xFFB040, a * 3 / 4);
        cv.blend((int)(px - 2 * hy), (int)(py + 2 * hx), 0xFF8020, a / 3);
        cv.blend((int)(px + 2 * hy), (int)(py - 2 * hx), 0xFF8020, a / 3);
      }
      soft_disc(cv, bx + hx * len * 0.4f, by + hy * len * 0.4f, 2.0f * s,
                0xFFFFE0, 255);
    }
  }
}

// Redraw the map view after overlays were added (aiming cursors and the like)
void Game::refresh_map_view()
{
  if (TILES_MODE && TS.loaded) {
    draw_tiles_view();
  } else {
    w_map->refresh();
  }
}

// Snakeskin: for the test layouts (testmode.cpp {things})
bool tile_stands_on_ground(const std::string &ter) { return stands_on_ground(ter); }
