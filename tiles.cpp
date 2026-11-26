#include "game.h"
#include "monster.h"
#include "files.h"
#include "catacurse.h"
#include <fstream>
#include <sstream>
#include <map>

/* Deadwater: tiles.
 *
 * Draws the local map view with a CDDA-format tileset (ChestHole, from CDDA
 * 0.C, CC-BY-SA 3.0 - see gfx/ChestHole/CREDITS.txt).  The HUD and menus stay
 * text.  gfx/<set>/tiles.idx comes from tools/convert_tileset.py.
 *
 * What gets which tile: data/tiles_map.txt maps Deadwater names to tile ids
 * ("terrain: deep salt water = t_swater_dp").  Anything not listed tries the
 * obvious CDDA id (t_<name>, f_<name>, mon_<name>, fd_<name>, <item name>),
 * and anything still without a tile is drawn as its usual letter from the
 * tileset's ASCII sheet.  ` toggles tiles and ASCII.
 */

bool TILES_MODE = false;

namespace {

struct Tile_ref
{
  int fg, bg;
  Tile_ref(int F = -1, int B = -1) : fg(F), bg(B) { }
};

struct Tileset
{
  bool loaded;
  int tw, th;
  std::map<std::string, Tile_ref> ids;
  std::map<std::string, std::string> alias;   // "kind:name" -> tile id
  std::map<std::string, Tile_ref> cache;      // "kind:name" -> resolved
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

} // namespace

bool tile_for(const std::string &kind, const std::string &name, int &fg, int &bg);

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
      if (ss >> r.fg >> r.bg) TS.ids[word] = r;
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

// Resolve a Deadwater thing to a tile.  kind is terrain / furniture / monster
// / field / item / special.
bool tile_for(const std::string &kind, const std::string &name, int &fg, int &bg)
{
  std::string key = kind + ":" + name;
  std::map<std::string, Tile_ref>::iterator c = TS.cache.find(key);
  if (c == TS.cache.end()) {
    Tile_ref found;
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
    for (int i = 0; i < tries.size(); i++) {
      std::map<std::string, Tile_ref>::iterator it = TS.ids.find(tries[i]);
      if (it != TS.ids.end()) {
        found = it->second;
        break;
      }
    }
    c = TS.cache.insert(std::make_pair(key, found)).first;
  }
  fg = c->second.fg;
  bg = c->second.bg;
  return fg >= 0 || bg >= 0;
}

namespace {

int TW_DRAW = 24, TH_DRAW = 24;   // drawn size of a tile, in pixels

void draw_ref(int fg, int bg, int px, int py)
{
  if (bg >= 0) tiles_blit(SHEET_TILES, bg, TS.tw, TS.th, px, py, TW_DRAW, TH_DRAW);
  if (fg >= 0) tiles_blit(SHEET_TILES, fg, TS.tw, TS.th, px, py, TW_DRAW, TH_DRAW);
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

// Draw a thing: its tile if it has one, otherwise its glyph
void draw_thing(const std::string &kind, const std::string &name, glyph g,
                int px, int py)
{
  int fg, bg;
  if (tile_for(kind, name, fg, bg)) {
    draw_ref(fg, bg, px, py);
  } else {
    draw_glyph(g, px, py);
  }
}

} // namespace

void Game::record_overlay(Tripoint local, glyph g)
{
  tile_overlays[local.x * 100000 + local.y] = g;
}

// The local map view, as tiles, in the w_map rectangle
void Game::draw_tiles_view()
{
  if (!TS.loaded || !w_map || !player || !map) {
    return;
  }
  int fw, fh;
  get_font_size(fw, fh);
  int pw = w_map->sizex() * fw, ph = w_map->sizey() * fh;
  TW_DRAW = TS.tw;
  TH_DRAW = TS.th;
  int cols = pw / TW_DRAW, rows = ph / TH_DRAW;
  int ox = (pw - cols * TW_DRAW) / 2, oy = (ph - rows * TH_DRAW) / 2;
  tiles_fill(0, 0, pw, ph, 0);

  int range = player->sight_range(get_light_level());
  int z = player->pos.z;
  Tripoint deck = to_local(boat.pos);
  int half = boat.length / 2;

  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      int tx = player->pos.x + cx - cols / 2, ty = player->pos.y + cy - rows / 2;
      int px = ox + cx * TW_DRAW, py = oy + cy * TH_DRAW;
      if (!map->senses(player->pos.x, player->pos.y, z, tx, ty, z, range,
                       SENSE_SIGHT)) {
        continue;    // dark
      }
      Tile* t = map->get_tile(tx, ty, z);
      if (!t || !t->terrain) {
        continue;
      }
// Ground
      draw_thing("terrain", t->terrain->name, t->terrain->sym, px, py);
// The boat: wooden frame tiles along her length
      if (boat.exists && deck.z == z) {
        int ix = tx - deck.x, iy = ty - deck.y;
        for (int i = -half; i <= half; i++) {
          if (ix == boat.headx * i && iy == boat.heady * i) {
            bool horiz = (boat.headx != 0 && boat.heady == 0);
            bool vert = (boat.headx == 0);
            std::string part = (i == 0) ? "vp_frame_wood_cross" :
                               horiz ? "vp_frame_wood_horizontal2" :
                               vert ? "vp_frame_wood_vertical2" :
                                      "vp_frame_wood_cross";
            int fg, bg;
            if (tile_for("special", part, fg, bg)) {
              draw_ref(fg, -1, px, py);
            }
          }
        }
      }
// Fields, then furniture or the top item
      if (t->field.is_valid()) {
        draw_thing("field", t->field.get_name(), t->field.top_glyph(), px, py);
      }
      if (t->furniture.is_real()) {
        draw_thing("furniture", t->furniture.get_name(),
                   t->furniture.get_glyph(), px, py);
      } else if (!t->items.empty()) {
        Item &it = t->items.back();
        draw_thing("item", it.get_name(), it.top_glyph(), px, py);
      }
// Whoever's standing here
      Entity* ent = entities.entity_at(tx, ty, z);
      if (ent) {
        if (ent->is_player()) {
          draw_thing("special", player->male ? "player_male" : "player_female",
                     ent->get_glyph(), px, py);
        } else if (ent->is_monster()) {
          Monster* mon = static_cast<Monster*>(ent);
          draw_thing("monster", mon->type ? mon->type->name : "",
                     ent->get_glyph(), px, py);
        } else {
          draw_glyph(ent->get_glyph(), px, py);
        }
      }
// Overlays: the wake, aiming lines, markers
      std::map<int, glyph>::iterator ov = tile_overlays.find(tx * 100000 + ty);
      if (ov != tile_overlays.end()) {
        draw_glyph(ov->second, px, py);
      }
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
