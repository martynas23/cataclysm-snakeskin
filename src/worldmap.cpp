#include "settings.h"
#include <cmath>
#include "worldmap.h"
#include "navdraw.h"
#include "emblem.h"
#include "catacurse.h"
#include "rng.h"
#include "map.h"
#include "files.h"  // for SAVE_DIR
#include "stringfunc.h" // For name randomization
#include "game.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <set>

glyph Worldmap_tile::top_glyph()
{
  if (!terrain) {
    return glyph();
  }
  return terrain->sym;
}

std::string Worldmap_tile::get_name()
{
  if (!terrain) {
    return "Unknown";
  }
  return terrain->get_name();
}

bool Worldmap_tile::has_flag(World_terrain_flag flag)
{
  if (!terrain) {
    return false;
  }
  return terrain->has_flag(flag);
}

void Worldmap_tile::set_terrain(std::string name)
{
  World_terrain *ter = WORLD_TERRAIN.lookup_name(name);
  if (!ter) {
    debugmsg("Couldn't find world terrain named '%s'", name.c_str());
  } else {
    terrain = ter;
  }
}

std::string Worldmap_tile::save_data()
{
  std::stringstream ret;
  if (terrain) {
    ret << terrain->uid;
  } else {
    ret << -1;
  }
  ret << " " << monsters.size() << " ";
  for (int i = 0; i < monsters.size(); i++) {
    if (monsters[i].genus) {
      ret << monsters[i].genus->uid;
    } else {
      ret << -1;
    }
    ret << " " << monsters[i].population << " ";
  }
  return ret.str();
}

void Worldmap_tile::load_data(std::istream& data)
{
  int tmpter;
  data >> tmpter;
  if (tmpter == -1) {
    terrain = NULL;
  } else {
    terrain = WORLD_TERRAIN.lookup_uid(tmpter);
  }
  int monster_size;
  data >> monster_size;
  for (int i = 0; i < monster_size; i++) {
    Monster_spawn tmpspawn;
    int tmpgenus;
    data >> tmpgenus;
    if (tmpgenus == -1) {
      tmpspawn.genus = NULL;
    } else {
      tmpspawn.genus = MONSTER_GENERA.lookup_uid(tmpgenus);
    }
    data >> tmpspawn.population;
    if (tmpspawn.genus) {
      monsters.push_back(tmpspawn);
    }
  }
}

Worldmap::Worldmap() :
  mainland_id (-1),
  mainland_side (0),
  start_island (0),
  start_settlement (-1),
  chart_boat (-1, -1),
  chart_target (-1)
{
  chart_known = NULL;
  chart_survey = NULL;
  chart_sighted = NULL;
  chart_turn = -1;
  chart_radio = chart_sky = false;
  chart_harbors = NULL;
  chart_factions = NULL;
  chart_accepted = false;
  reset_layers();

  for (std::list<World_terrain*>::iterator it = WORLD_TERRAIN.instances.begin();
       it != WORLD_TERRAIN.instances.end();
       it++) {
    if ( (*it)->has_flag(WTF_SHOP) ) {
      shops.push_back( (*it) );
    }
  }

  if (shops.empty()) {
    debugmsg("No shops available!");
  }
}

Worldmap::~Worldmap()
{
}

std::string Worldmap::get_name()
{
  return name;
}

std::string Worldmap::seed_name()
{
  return title.empty() ? name : title;
}

std::string Worldmap::world_title()
{
  std::string t = seed_name();
  size_t sp = t.find_last_of(' ');      // "Berra 2": an older game's numbered save
  if (sp != std::string::npos && sp > 0 && sp + 1 < t.size() &&
      t.find_first_not_of("0123456789", sp + 1) == std::string::npos) {
    t = t.substr(0, sp);
  }
  return t;
}

void Worldmap::set_name(std::string N)
{
  name = N;
}

// TODO:  At some point we should create a Random_name class or file.
//        At that point, this should be rewritten to use that code.
void Worldmap::randomize_name()
{
  std::string sub_a, sub_b, sub_c;
  name = "";
  switch (rng(1, 25)) {
    case  1:  sub_a = "An";   break;
    case  2:  sub_a = "Ber";  break;
    case  3:  sub_a = "Can";  break;
    case  4:  sub_a = "Dar";  break;
    case  5:  sub_a = "Ein";  break;
    case  6:  sub_a = "Far";  break;
    case  7:  sub_a = "Gor";  break;
    case  8:  sub_a = "Her";  break;
    case  9:  sub_a = "In";   break;
    case 10:  sub_a = "Jin";  break;
    case 11:  sub_a = "Kin";  break;
    case 12:  sub_a = "Ler";  break;
    case 13:  sub_a = "Mon";  break;
    case 14:  sub_a = "Nar";  break;
    case 15:  sub_a = "Os";   break;
    case 16:  sub_a = "Per";  break;
    case 17:  sub_a = "Qua";  break;
    case 18:  sub_a = "Rus";  break;
    case 19:  sub_a = "Sun";  break;
    case 20:  sub_a = "Tor";  break;
    case 21:  sub_a = "Un";   break;
    case 22:  sub_a = "Vor";  break;
    case 23:  sub_a = "Win";  break;
    case 24:  sub_a = "Yu";   break;
    case 25:  sub_a = "Zin";  break;
  }

  switch (rng(1, 40)) {
    case  1:  sub_b = "ad";   break;
    case  2:  sub_b = "ang";  break;
    case  3:  sub_b = "bal";  break;
    case  4:  sub_b = "bon";  break;
    case  5:  sub_b = "cal";  break;
    case  6:  sub_b = "cad";  break;
    case  7:  sub_b = "dov";  break;
    case  8:  sub_b = "der";  break;
    case  9:  sub_b = "ev";   break;
    case 10:  sub_b = "fer";  break;
    case 11:  sub_b = "gan";  break;
    case 12:  sub_b = "gol";  break;
    case 13:  sub_b = "iv";   break;
    case 14:  sub_b = "il";   break;
    case 15:  sub_b = "kol";  break;
    case 16:  sub_b = "kan";  break;
    case 17:  sub_b = "lin";  break;
    case 18:  sub_b = "ov";   break;
    case 19:  sub_b = "ol";   break;
    case 20:  sub_b = "op";   break;
    case 21:  sub_b = "os";   break;
    case 22:  sub_b = "per";  break;
    case 23:  sub_b = "ser";  break;
    case 24:  sub_b = "san";  break;
    case 25:  sub_b = "tan";  break;
    case 26:  sub_b = "tor";  break;
    case 27:  sub_b = "til";  break;
    case 28:  sub_b = "uv";   break;
    case 29:  sub_b = "urn";  break;
    case 30:  sub_b = "vuv";  break;
    case 31:  sub_b = "vil";  break;
    case 32:  sub_b = "x";    break;
    case 33:  sub_b = "zan";  break;
    case 34:  sub_b = "zil";  break;
    case 35:
    case 36:
    case 37:
    case 38:
    case 39:
    case 40:
      if (is_vowel(sub_a[sub_a.size() - 1])) {
        sub_b = "";
      } else {
        sub_b = sub_a[sub_a.size() - 1];
      }
      break;
  }

  switch (rng(1, 15)) {
    case  1:
    case  2:
    case  3:  sub_c = "ia";   break;
    case  4:  sub_c = "a";    break;
    case  5:  sub_c = "land"; break;
    case  6:  sub_c = "iers"; break;
    case  7:  sub_c = "e";    break;
    case  8:  sub_c = "oa";   break;
    case  9:  sub_c = "ary";  break;
    case 10:  sub_c = "en";   break;
    case 11:  sub_c = "ium";  break;
    case 12:  sub_c = "us";   break;
    case 13:  sub_c = "any";  break;
    case 14:  sub_c = "ein";  break;
    case 15:  sub_c = "al";   break;
  }

  if (is_vowel(sub_a[sub_a.size() - 1]) && is_vowel(sub_b[0])) {
    sub_a += "'";
  }
  if (!sub_b.empty() && is_vowel(sub_b[sub_b.size() - 1]) && is_vowel(sub_c[0])) {
    sub_b += "'";
  }

  name = sub_a + sub_b + sub_c;
}

void Worldmap::set_terrain(int x, int y, std::string terrain_name)
{
  if (x < 0 || x >= WORLDMAP_SIZE || y < 0 || y >= WORLDMAP_SIZE) {
    return;
  }
  World_terrain* ter = WORLD_TERRAIN.lookup_name(terrain_name);
  if (!ter) {
    debugmsg("Worldmap::set_terrain() couldn't find '%s'",
             terrain_name.c_str());
    return;
  }
  tiles[x][y].terrain = ter;
}

void Worldmap::init_shop_picker()
{
  for (int i = 0; i < shops.size(); i++) {
    shop_count[ shops[i] ] = 0;
  }
}

World_terrain* Worldmap::random_shop()
{
  int most_shops = 0;
  for (int i = 0; i < shops.size(); i++) {
    if (shop_count[ shops[i] ] > most_shops) {
      most_shops = shop_count[ shops[i] ];
    }
  }

  int total_chance = 0;
  std::vector<int> chance;
  for (int i = 0; i < shops.size(); i++) {
    chance.push_back( most_shops * 2 - shop_count[ shops[i] ] );
    total_chance += chance.back();
  }

  int index = rng(1, total_chance);
  for (int i = 0; i < shops.size(); i++) {
    index -= chance[i];
    if (index <= 0) {
      shop_count[ shops[i] ]++;
      return shops[i];
    }
  }
  shop_count[ shops.back() ]++;
  return shops.back();
}

// A note of yours on the chart at p, -1 for none
static int chart_note(Point p)
{
  int best = -1, bd = 1;
  for (int i = 0; i < GAME.sea_notes.size(); i++) {
    Sea_note &n = GAME.sea_notes[i];
    if (n.kind != 3 || n.mark != 1 || rl_dist(n.chart, p) >= bd) continue;
    bd = rl_dist(n.chart, p);
    best = i;
  }
  return best;
}

Point Worldmap::get_point(int posx, int posy)
{
/* Snakeskin: the sea chart.  The left side is the world map around the
 * cursor with overlays (your boat, the harbor you've marked, harbors your
 * cargo is bound for); the right side is a panel with
 * what's under the cursor, your heading, a legend and the keys.  The game sets
 * chart_boat / chart_target / chart_cargo before calling this.
 */
  int xdim, ydim;
  get_screen_dims(xdim, ydim);
  const int PANEL = 24;
  Window w_worldmap(0, 0, xdim - PANEL, ydim);
  Window w_panel(xdim - PANEL, 0, PANEL, ydim);

  int origx = posx, origy = posy;
  int winx = w_worldmap.sizex(), winy = w_worldmap.sizey();
  std::vector<Point> results;
  int result_index = 0;
  std::string search_term;

  int zoom = 1;
  bool labels = true;      // Snakeskin: island and harbor names, CDDA style
  bool done = false;
// Snakeskin: drawn in pixels when we can (navdraw.cpp); ppt is pixels per
// world tile (z cycles 6, 3, 12), and `zoom` is then how far a key moves
  bool pix = pixel_screen_ok();
  int level = SETTINGS.opt[OPT_CHART_ZOOM], ppt = CHART_ZOOMS[level];
  labels = SETTINGS.opt[OPT_CHART_NAMES] != 0;
// The cursor keeps to the middle and the chart moves under it, a league a key
// at every size, so it can be put right on a harbor
  int fw = 8, fh = 16;
  get_font_size(fw, fh);
  const int map_w = winx * fw, map_h = winy * fh;
  int grab_x = -1, grab_y = -1;
  if (pix) {
    mouse_events(true);
    chart_waters.assign(WORLDMAP_SIZE * WORLDMAP_SIZE, -1);
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        if (charted(x, y)) chart_waters[x * WORLDMAP_SIZE + y] = history.waters_of(Point(x, y));
      }
    }
  }
  while (!done) {
    posx = std::max(0, std::min(WORLDMAP_SIZE - 1, posx));
    posy = std::max(0, std::min(WORLDMAP_SIZE - 1, posy));
    if (pix) zoom = 1;
    int turn = GAME.time.get_turn();
    Sky sky(params, turn);
    chart_turn = (chart_radio && chart_sky && GAME.worldmap == this) ? turn : -1;
    std::set<int> cargo;
    for (int i = 0; i < chart_cargo.size(); i++) {
      int s = chart_cargo[i];
      if (s >= 0 && s < history.settlements.size()) {
        Point p = history.settlements[s].pos;
        cargo.insert(p.x * WORLDMAP_SIZE + p.y);
      }
    }
    Point target(-9, -9);
    if (chart_target >= 0 && chart_target < history.settlements.size()) {
      target = history.settlements[chart_target].pos;
    }

    if (!pix) {
    for (int x = 0; x < winx; x++) {
      for (int y = 0; y < winy; y++) {
// Each character covers zoom x zoom world tiles
        int bx = posx + (x - winx / 2) * zoom, by = posy + (y - winy / 2) * zoom;
        int land = 0;
        glyph sym = glyph('~', c_blue, c_black), land_sym = sym, mark = sym;
        int charted_n = 0;
        bool has_mark = false, has_cargo = false,
             has_target = false, has_boat = false, alive_mark = false;
        for (int dx = 0; dx < zoom; dx++) {
          for (int dy = 0; dy < zoom; dy++) {
            int terx = bx + dx, tery = by + dy;
            bool inb = (terx >= 0 && tery >= 0 && terx < WORLDMAP_SIZE &&
                        tery < WORLDMAP_SIZE);
            int key = terx * WORLDMAP_SIZE + tery;
            glyph g = chart_glyph(terx, tery);
            if (g.symbol == '*') {
              bool alive = (g.fg != c_dkgray);
              if (!has_mark || (alive && !alive_mark)) {
                mark = g;
                alive_mark = alive;
              }
              has_mark = true;
            } else if (inb && charted(terx, tery) &&
                       get_altitude(terx, tery) > 0) {
              if (land == 0) land_sym = g;
              land++;
            }
            if (zoom == 1) sym = g;
            if (inb && charted(terx, tery)) charted_n++;
            has_cargo  = has_cargo || (inb && cargo.count(key));
            has_target = has_target || (terx == target.x && tery == target.y);
            has_boat   = has_boat || (terx == chart_boat.x &&
                                      tery == chart_boat.y);
          }
        }
        if (zoom > 1) {
          if (charted_n == 0) sym = glyph(' ', c_black, c_black);
          else if (land == 0) {            // open water: show how rough
            glyph c = chart_glyph(bx + zoom / 2, by + zoom / 2);
            if (c.symbol == '~') sym = c;
          }
          if (has_mark) sym = mark;
          else if (land * 4 >= zoom * zoom) sym = land_sym;
          else if (land > 0) sym = glyph('.', c_yellow, c_black);
        }
        if (chart_turn >= 0 && !has_mark && bx >= 0 && by >= 0 && bx < WORLDMAP_SIZE && by < WORLDMAP_SIZE) {
          switch (sky.at(bx + zoom / 2, by + zoom / 2)) {       // rain and worse, as in CDDA
            case WEATHER_DRIZZLE:  sym = glyph('8', c_ltblue, c_black); break;
            case WEATHER_RAIN:     sym = glyph('8', c_blue, c_black); break;
            case WEATHER_SNOW:     sym = glyph('8', c_white, c_black); break;
            case WEATHER_THUNDER:
            case WEATHER_BLIZZARD: sym = glyph('8', c_dkgray, c_black); break;
          }
        }
        if (has_cargo) {
          sym = glyph('!', c_yellow, c_black);
        }
        if (has_target) {
          sym = glyph('X', c_pink, c_black);
        }
        if (has_boat) {
          sym = glyph('@', c_white, c_blue);
        }
        if (x == winx / 2 && y == winy / 2) {
          sym = sym.invert();
        }
        w_worldmap.putglyph(x, y, sym);
      }
    }
// Snakeskin: names on the chart - islands in yellow, harbors in their
// faction's colour - for places you've charted.  Labels never overlap.
    if (labels) {
      std::vector<std::string> taken(winy, std::string(winx, ' '));
      struct Label { int x, y; std::string text; nc_color fg, bg; };
      std::vector<Label> ls;
      for (int s = 0; s < history.settlements.size(); s++) {
        Hist_settlement &set = history.settlements[s];
        if (set.state != SETTLEMENT_ALIVE) continue;
        if (chart_harbors && !chart_harbors->count(s)) continue;
        Label l;
        l.x = winx / 2 + (set.pos.x - posx) / zoom + 1;
        l.y = winy / 2 + (set.pos.y - posy) / zoom;
        l.text = set.name;
        bool bandits = history.factions[set.faction].type == FACTION_BANDITS;
        l.fg = c_black;
        l.bg = bandits ? c_red : c_cyan;
        ls.push_back(l);
      }
      for (int i = 0; i < history.islands.size(); i++) {
        Hist_island &isl = history.islands[i];
        if (isl.size < (zoom > 1 ? 40 : 12)) continue;
        if (!charted(isl.center.x, isl.center.y)) continue;
        Label l;
        l.text = isl.name;
        l.x = winx / 2 + (isl.center.x - posx) / zoom - l.text.size() / 2;
        l.y = winy / 2 + (isl.center.y - posy) / zoom - 1;
        l.fg = c_black;
        l.bg = c_brown;
        ls.push_back(l);
      }
      for (int i = 0; i < ls.size(); i++) {
        Label &l = ls[i];
        int len = l.text.size();
        if (l.y < 0 || l.y >= winy || l.x < 0 || l.x + len > winx) continue;
        bool clear = true;
        for (int k = -1; k <= len && clear; k++) {
          int x = l.x + k;
          if (x >= 0 && x < winx && taken[l.y][x] != ' ') clear = false;
        }
        if (!clear) continue;
        for (int k = 0; k < len; k++) taken[l.y][l.x + k] = 'x';
        w_worldmap.putstr_n(l.x, l.y, l.fg, l.bg, len, "%s", l.text.c_str());
      }
    }
    w_worldmap.refresh();
    }

// The panel: what's under the cursor, whose waters they are, where you're
// bound, the legend and the keys, each in its own place
    w_panel.clear();
    for (int y = 0; y < ydim; y++) {
      w_panel.putch(0, y, c_dkgray, c_black, LINE_XOXO);
    }
    const bool tall = pix && ydim >= 38;
    int px = 2, pw = PANEL - 3, row = 0;
    const char* SIZES[CHART_ZOOM_N] = { "  (wide)", "", "  (close)", "  (closest)" };
    w_panel.putstr_n(px, row++, c_ltblue, c_black, pw, "SEA CHART%s", pix ? SIZES[level] :
                     zoom > 1 ? "  (x4)" : "");
    row++;
    const bool is_charted = charted(posx, posy);
    w_panel.putstr_n(px, row++, c_yellow, c_black, pw, "Under the cursor");
    if (chart_boat.x >= 0) {
      if (rl_dist(chart_boat, Point(posx, posy)) == 0) {
        w_panel.putstr_n(px, row++, c_ltgray, c_black, pw, "where you are");
      } else {
        w_panel.putstr_n(px, row++, c_ltgray, c_black, pw, "%d lg %s of you",
                         rl_dist(chart_boat, Point(posx, posy)),
                         GAME.direction_to(chart_boat, Point(posx, posy)).c_str());
      }
    }
    std::string place = "open sea", status = "";
    nc_color status_col = c_ltgray;
    int status_rgb = -1;           // a harbor: its faction's map colour
    int id = is_charted ? get_island_id(posx, posy) : -2;
    Hist_island* isl = is_charted ? history.get_island(id) : NULL;
    int here_settlement = -1;
    if (!is_charted) {             // Snakeskin: chart fog
      place = "uncharted";
    } else if (id >= 0 && id == mainland_id) {
      place = "the mainland";
      status = "the dead";
      status_col = c_red;
    } else if (isl) {
      place = isl->name;
      int near_s = history.settlement_near(isl->id, Point(posx, posy));
      if (near_s != -1 && (!chart_harbors || chart_harbors->count(near_s))) {
        here_settlement = near_s;
        Hist_settlement &s = history.settlements[near_s];
        status = s.name + " harbor";
        status_col = history.factions[s.faction].color;
        status_rgb = history.factions[s.faction].rgb;
      } else if (near_s != -1 || !seen(posx, posy) ||
                 (isl->last_settlement != -1 &&
                  !seen(history.settlements[isl->last_settlement].pos.x,
                        history.settlements[isl->last_settlement].pos.y))) {
        status = "not explored";
        status_col = c_dkgray;
      } else if (isl->last_settlement != -1) {
        int d = get_danger(isl->center.x, isl->center.y);
        status = "ruins of " + history.settlements[isl->last_settlement].name +
                 " (" + landmark_danger_word(d < 30 ? 1 : d < 60 ? 2 : 3) + ")";
        status_col = c_dkgray;
      } else {
        status = "wild";
      }
    }
// A known harbor in uncharted water still shows on the chart
    if (here_settlement == -1 && !is_charted && chart_harbors) {
      for (std::set<int>::iterator it = chart_harbors->begin(); it != chart_harbors->end(); it++) {
        Hist_settlement &s = history.settlements[*it];
        if (s.state != SETTLEMENT_ALIVE || rl_dist(s.pos, Point(posx, posy)) > 1) continue;
        here_settlement = *it;
        status = s.name + " harbor";
        status_col = history.factions[s.faction].color;
        status_rgb = history.factions[s.faction].rgb;
        break;
      }
    }
    if (is_charted) {
      int ro = roughness(posx, posy);
      bool land = get_altitude(posx, posy) > 0;
      w_panel.putstr_n(px, row++, c_white, c_black, pw, "%s",
                       land ? (seen(posx, posy) ? get_name(posx, posy).c_str() : "land") :
                       ro >= 2 ? "storm belt" : ro == 1 ? "heavy seas" : "calm water");
    }
    w_panel.putstr_n(px, row++, place == "uncharted" ? c_dkgray : c_white,
                     c_black, pw, "%s", place.c_str());
    int status_row = row;
    if (!status.empty()) w_panel.putstr_n(px, row++, status_col, c_black, pw, "%s", status.c_str());
    int lm = seen(posx, posy) ? landmark_at(posx, posy) : -1;
    if (lm >= 0) {
      int df = landmarks[lm].difficulty;
      w_panel.putstr_n(px, row++, df == 1 ? c_ltgreen : df == 2 ? c_yellow : c_ltred,
                       c_black, pw, "abandoned %s", landmark_name(lm).c_str());
      w_panel.putstr_n(px, row++, c_ltgray, c_black, pw, "(%s)",
                       landmark_danger_word(df).c_str());
    }
    if (chart_turn >= 0) {
      Point drift((int)(sky.wind_x * 100), (int)(sky.wind_y * 100));
      w_panel.putstr_n(px, row++, c_ltcyan, c_black, pw, "%s", weather_name(sky.at(posx, posy)).c_str());
      w_panel.putstr_n(px, row++, c_dkgray, c_black, pw, "drifting %s",
                       GAME.direction_to(Point(0, 0), drift).c_str());
    }
    int note = GAME.worldmap == this ? chart_note(Point(posx, posy)) : -1;
    if (note >= 0) {               // what you wrote here
      Sea_note &n = GAME.sea_notes[note];
      w_panel.putstr_raw(px, row++, c_yellow, c_black, n.title.substr(0, pw));
      std::string text = n.text;
      for (int i = 0; i < text.size(); i++) if (text[i] == '\n') text[i] = ' ';
      int room = std::max(0, (tall ? 13 : row + 2) - row);
      for (int i = 0; i < room && i * pw < text.size(); i++) {
        w_panel.putstr_raw(px, row++, c_ltgray, c_black, text.substr(i * pw, pw));
      }
    }
// Whose harbor it is, or whose waters, once you've met them
    int people = -1;
    if (here_settlement >= 0) people = history.settlements[here_settlement].faction;
    else if (is_charted && id != mainland_id) {
      int wf = history.waters_of(Point(posx, posy));
      if (wf >= 0 && faction_known(wf)) people = wf;
    }
    if (tall) row = std::max(row + 1, 14);
    int emblem_row = row;
    if (people >= 0) {
      Hist_faction &f = history.factions[people];
      if (tall) row += 4;
      std::vector<std::string> name = break_into_lines(f.name, pw);
      for (int i = 0; i < name.size() && i < 2; i++) {
        w_panel.putstr_n(px, row++, f.color, c_black, pw, "%s", name[i].c_str());
      }
      int st = GAME.get_standing(people);
      bool hostile = GAME.worldmap && GAME.attacks_on_sight(people);
      w_panel.putstr_n(px, row++, hostile ? c_ltred : st < 0 ? c_yellow : st >= 25 ? c_ltgreen : c_ltgray,
                       c_black, pw, "%s", hostile ? "attack you on sight" :
                       ((st < 0 ? "wary of you (" : st >= 25 ? "friendly (" : "neutral (") +
                        std::to_string(st) + ")").c_str());
    }
    row = tall ? std::max(row + 1, 22) : row + 1;
    w_panel.putstr_n(px, row++, c_yellow, c_black, pw,
                     chart_job.empty() ? "Bound for" : "The job");
    if (!chart_job.empty()) {
      w_panel.putstr_n(px, row++, c_ltgray, c_black, pw, "%s", chart_job.c_str());
    }
    if (target.x != -9) {
      w_panel.putstr_n(px, row++, c_ltred, c_black, pw, "%s",
                       history.settlements[chart_target].name.c_str());
      if (chart_boat.x >= 0) {
        w_panel.putstr_n(px, row++, c_ltgray, c_black, pw, "%d lg %s",
                         rl_dist(chart_boat, target),
                         GAME.direction_to(chart_boat, target).c_str());
      }
    } else {
      w_panel.putstr_n(px, row++, c_dkgray, c_black, pw, "nowhere marked");
    }
    const int KEYS = 7;
    struct Mark { int icon; const char* text; };
    const Mark MARKS[] = { { ICON_YOU, "you" }, { ICON_TARGET, "marked" },
                           { ICON_CAMP, "camp" }, { ICON_HAMLET, "hamlet" },
                           { ICON_VILLAGE, "village" }, { ICON_TOWN, "town" },
                           { ICON_RUINS, "ruins" }, { ICON_HOSTILE, "hostile" },
                           { ICON_PLACE, "deserted" }, { ICON_CARGO, "cargo" },
                           { ICON_BOAT, "a boat" }, { ICON_NOTE, "a note" },
                           { ICON_TOLD, "told of" } };
    const int MARK_N = sizeof(MARKS) / sizeof(MARKS[0]);
    int legend_row = ydim - KEYS - (MARK_N + 1) / 2;
    if (tall) {
      for (int i = 0; i < MARK_N; i++) {
        w_panel.putstr_raw(px + 3 + (i % 2) * 11, legend_row + i / 2, c_ltgray, c_black, MARKS[i].text);
      }
    } else if (!pix) {
      row++;
      w_panel.putch(px, row, c_white, c_blue, '@');
      w_panel.putstr_n(px + 2, row++, c_ltgray, c_black, pw - 2, "you");
      w_panel.putch(px, row, c_pink, c_black, 'X');
      w_panel.putstr_n(px + 2, row++, c_ltgray, c_black, pw - 2, "marked harbor");
      w_panel.putch(px, row, c_yellow, c_black, '!');
      w_panel.putstr_n(px + 2, row++, c_ltgray, c_black, pw - 2, "cargo bound here");
      w_panel.putch(px, row, c_ltcyan, c_black, '*');
      w_panel.putstr_n(px + 2, row++, c_ltgray, c_black, pw - 2, "harbor (by owner)");
      w_panel.putch(px, row, c_dkgray, c_black, '*');
      w_panel.putstr_n(px + 2, row++, c_ltgray, c_black, pw - 2, "ruins");
    }
    row = ydim - KEYS;
    if (!chart_job.empty()) {
      w_panel.putstr_n(px, row++, c_ltgreen, c_black, pw, "Enter: take the job");
    } else {
      w_panel.putstr_n(px, row++, here_settlement != -1 ? c_yellow : c_dkgray,
                       c_black, pw, "Enter: mark harbor");
    }
    w_panel.putstr_n(px, row++, note >= 0 ? c_yellow : c_dkgray, c_black, pw, "%s",
                     note >= 0 ? "m: name  e: write" : "m: put a note here");
    w_panel.putstr_n(px, row++, c_dkgray, c_black, pw, "%s",
                     note >= 0 ? "d: take the note off" : pix ? "arrows, drag: move" : "arrows: move");
    w_panel.putstr_n(px, row++, c_dkgray, c_black, pw, "%s", pix ? "wheel, z: zoom" : "z: zoom");
    w_panel.putstr_n(px, row++, c_dkgray, c_black, pw, "0: you  t: goal");
    w_panel.putstr_n(px, row++, c_dkgray, c_black, pw, chart_radio ? "c: names w: weather" : "c: names");
    w_panel.putstr_n(px, row++, c_dkgray, c_black, pw, "/ < >: find Esc:close");
    w_panel.refresh();
    if (pix) {
      Chart_look look(labels);
      look.cursor = Point(posx, posy);
      look.people = SETTINGS.opt[OPT_CHART_WATERS] ? people : -1;
      draw_chart_pixels(this, 0, 0, map_w, map_h, posx, posy, ppt, look);
      const int left = (xdim - PANEL + px) * fw;
      if (status_rgb != -1) {
        tiles_text_cells(xdim - PANEL + px, status_row,
                         status.substr(0, pw).c_str(), status_rgb);
      }
      if (tall) {
        Pix P((xdim - PANEL) * fw + 2, 0, xdim * fw, ydim * fh);
        for (int i = 0; i < MARK_N; i++) {
          int icon = MARKS[i].icon, x = left + (i % 2) * 11 * fw + 11, y = (legend_row + i / 2) * fh + fh / 2;
          unsigned int rgb = icon >= ICON_CAMP && icon <= ICON_TOWN ? 0x7E9CA8 :
                             icon == ICON_PLACE ? landmark_colour(2) :
                             icon == ICON_YOU && (chart_heading.x || chart_heading.y) ? 1 : 0;
          draw_chart_icon(P, icon, x, icon == ICON_TARGET ? y + 6 : y, rgb);
        }
        if (people >= 0) {
          draw_faction_emblem(history, people, left + (pw * fw - 62) / 2, emblem_row * fh, 62);
        }
        tiles_sync();
      }
    }

// The mouse: a drag moves the chart, the wheel zooms.  Nothing is drawn again
// until something's changed.
    long ch;
    while (true) {
      ch = input();
      int mx = -1, my = -1;
      bool on = mouse_pixel(mx, my) && mx < map_w && my < map_h;
      if (ch == KEY_MOUSE_CLICK) {
        grab_x = on ? mx : -1;
        grab_y = my;
      } else if (ch == KEY_MOUSE_WHEEL_UP || ch == KEY_MOUSE_WHEEL_DOWN) {
        int to = level + (ch == KEY_MOUSE_WHEEL_UP ? 1 : -1);
        if (to < 0 || to >= CHART_ZOOM_N) continue;
        level = to;
        ppt = CHART_ZOOMS[level];
        ch = 0;
        break;
      } else if (ch == KEY_MOUSE_MOVE) {
        if (!mouse_down()) grab_x = -1;
        if (grab_x < 0 || mx < 0) continue;
        int dx = (grab_x - mx) / ppt, dy = (grab_y - my) / ppt;
        if (dx == 0 && dy == 0) continue;
        posx += dx;
        posy += dy;
        grab_x -= dx * ppt;
        grab_y -= dy * ppt;
        ch = 0;
        break;
      } else {
        grab_x = -1;
        break;
      }
    }
    const int jump = pix ? (ppt <= 3 ? 30 : ppt <= 6 ? 15 : ppt <= 12 ? 8 : 4) : 10 * zoom;
    if (pix) mouse_events(false);           // not while you're typing
    switch (ch) {
// Notes of your own
      case 'm':
        if (GAME.worldmap != this) break;
        if (note >= 0) {
          std::string title = string_edit_popup(GAME.sea_notes[note].title, "Note:");
          if (!title.empty()) GAME.sea_notes[note].title = title;
        } else {
          std::string title = string_input_popup("Note:");
          if (title.empty()) break;
          Sea_note n;
          n.kind = 3;
          n.mark = 1;                       // on the chart
          n.turn = turn;
          n.chart = n.tile = Point(posx, posy);
          n.title = title;
          GAME.sea_notes.push_back(n);
        }
        break;
      case 'e':
        if (note >= 0) write_note(GAME.sea_notes[note]);
        break;
      case 'd':
        if (note >= 0 && query_yn("Take this note off the chart and throw it away?")) {
          GAME.sea_notes.erase(GAME.sea_notes.begin() + note);
        }
        break;

      case '/': {
        search_term = string_input_popup("Find a harbor, island or terrain:");
        results.clear();
        result_index = 0;
        std::string key = search_term;
        for (int i = 0; i < key.size(); i++) key[i] = tolower(key[i]);
        if (!key.empty()) {
          for (int s = 0; s < history.settlements.size(); s++) {
            std::string n = history.settlements[s].name;
            for (int i = 0; i < n.size(); i++) n[i] = tolower(n[i]);
            if (history.settlements[s].state == SETTLEMENT_ALIVE &&
                n.find(key) != std::string::npos &&
                (!chart_harbors || chart_harbors->count(s))) {
              results.push_back(history.settlements[s].pos);
            }
          }
          for (int i = 0; i < history.islands.size(); i++) {
            std::string n = history.islands[i].name;
            for (int k = 0; k < n.size(); k++) n[k] = tolower(n[k]);
            if (history.islands[i].size >= 6 && n.find(key) != std::string::npos &&
                charted(history.islands[i].center.x, history.islands[i].center.y)) {
              results.push_back(history.islands[i].center);
            }
          }
          if (results.empty()) {
            std::vector<Point> all = find_terrain(search_term);
            for (int i = 0; i < all.size(); i++) {       // only what you've seen
              if (seen(all[i].x, all[i].y)) results.push_back(all[i]);
            }
          }
        }
        if (!results.empty()) {
          posx = results[0].x;
          posy = results[0].y;
        }
      } break;

      case '>':
        if (!results.empty()) {
          result_index = (result_index + 1) % results.size();
          posx = results[result_index].x;
          posy = results[result_index].y;
        }
        break;

      case '<':
        if (!results.empty()) {
          result_index = (result_index + results.size() - 1) % results.size();
          posx = results[result_index].x;
          posy = results[result_index].y;
        }
        break;

      case 't':
        if (target.x != -9) {
          posx = target.x;
          posy = target.y;
        }
        break;

      case '\n':
        if (!chart_job.empty()) {
          chart_accepted = true;
          done = true;
        } else if (here_settlement != -1) {
          GAME.set_nav_target(here_settlement);
          chart_target = GAME.nav_target;
        }
        break;

// A bunch of movement
      case 'j':
      case '2':
      case KEY_DOWN:    posy += zoom; break;
      case 'k':
      case '8':
      case KEY_UP:      posy -= zoom; break;
      case 'h':
      case '4':
      case KEY_LEFT:    posx -= zoom; break;
      case 'l':
      case '6':
      case KEY_RIGHT:   posx += zoom; break;
      case 'y':
      case '7': posx -= zoom; posy -= zoom; break;
      case 'u':
      case '9': posx += zoom; posy -= zoom; break;
      case 'b':
      case '1': posx -= zoom; posy += zoom; break;
      case 'n':
      case '3': posx += zoom; posy += zoom; break;
      case 'J': posy += jump; break;
      case 'K': posy -= jump; break;
      case 'H': posx -= jump; break;
      case 'L': posx += jump; break;
      case 'z':
        if (pix) {
          level = (level + 1) % CHART_ZOOM_N;
          ppt = CHART_ZOOMS[level];
        } else {
          zoom = (zoom == 1 ? 4 : 1);
        }
        break;
      case 'c': labels = !labels; break;
      case 'w': if (chart_radio) chart_sky = !chart_sky; break;

      case '0':
        posx = (chart_boat.x >= 0 ? chart_boat.x : origx);
        posy = (chart_boat.x >= 0 ? chart_boat.y : origy);
        break;

      case 'q':
      case 'Q':
      case KEY_ESC:
        done = true;
        posx = origx;
        posy = origy;
        break;
    }
    if (pix) mouse_events(true);
  }
  if (pix) mouse_events(false);
  chart_waters.clear();
  chart_turn = -1;
  return Point(posx, posy);
}

std::vector<Point> Worldmap::find_terrain(std::string name,
                                          Point origin, int range)
{
// Standardize our search term.
  name = no_caps( trim( name ) );

// Confirm that a World_terrain with that name exists - could save a lot of time
  if (!WORLD_TERRAIN.lookup_name(name)) {
    return std::vector<Point>();  // Terrain does not exist at all!
  }

// Set up our search area.
// origin defaults to (-1, -1) and range defaults to -1
  if (origin.x == -1) { // Default; use player's position
    origin = GAME.map->get_center_point();
  }
  int x0, x1, y0, y1; // Area to search in
  if (range < 0) { // Default; use infinite range
    x0 = 0;
    y0 = 0;
    x1 = WORLDMAP_SIZE - 1;
    y1 = WORLDMAP_SIZE - 1;
  } else {
    x0 = origin.x - range;
    x1 = origin.x + range;
    y0 = origin.y - range;
    y1 = origin.y + range;
    if (x0 < 0) {
      x0 = 0;
    }
    if (x1 >= WORLDMAP_SIZE) {
      x1 = WORLDMAP_SIZE - 1;
    }
    if (y0 < 0) {
      y0 = 0;
    }
    if (y1 >= WORLDMAP_SIZE) {
      y1 = WORLDMAP_SIZE - 1;
    }
  }

// Finally, actually search.
// ranges stores the range to each point in ret; helps us sort ret by range.
  std::vector<Point> ret;
  std::vector<int> ranges;

  for (int x = x0; x <= x1; x++) {
    for (int y = y0; y <= y1; y++) {
      std::string ter_name = no_caps( trim( get_name(x, y) ) );
      if (ter_name == name) {
        Point p = Point(x, y);
// Find the appropriate place to insert it.
        int p_range = rl_dist(origin, p);
        if (ret.empty()) {
          ret.push_back(p);
          ranges.push_back(p_range);
        } else {
          bool inserted = false;
          for (int i = 0; !inserted && i < ret.size(); i++) {
            if (ranges[i] >= p_range) {
              ret.insert( ret.begin() + i, p );
              ranges.insert( ranges.begin() + i, p_range );
              inserted = true;
            }
          }
          if (!inserted) {  // Higher range than all in the list!
            ret.push_back(p);
            ranges.push_back(p_range);
          }
        }
      }
    }
  }

  return ret;
}

void Worldmap::draw_minimap(cuss::element *drawing, int cornerx, int cornery)
{
  for (int x = 0; x < drawing->sizex; x++) {
    for (int y = 0; y < drawing->sizey; y++) {
      int terx = cornerx + x, tery = cornery + y;
      glyph sym = get_glyph(terx, tery);
      if (x == drawing->sizex / 2 && y == drawing->sizey / 2) {
        sym = sym.invert();
      }
      drawing->set_data(sym, x, y);
    }
  }
}


Worldmap_tile* Worldmap::get_tile(int x, int y, bool warn)
{
  if (x < 0 || x >= WORLDMAP_SIZE || y < 0 || y >= WORLDMAP_SIZE) {
    tile_oob.terrain = WORLD_TERRAIN.lookup_uid(0);
    tile_oob.monsters.clear();
    if (warn) {
      debugmsg("Worldmap::get_tile(%d, %d) OOB", x, y);
    }
    return &tile_oob;
  }

  return &(tiles[x][y]);
}

Worldmap_tile* Worldmap::get_tile(Point p, bool warn)
{
  return get_tile(p.x, p.y, warn);
}

glyph Worldmap::get_glyph(int x, int y)
{
/*
  if (x < 0 || x >= WORLDMAP_SIZE || y < 0 || y >= WORLDMAP_SIZE) {
    return glyph();
  }
*/
  Worldmap_tile* tile = get_tile(x, y, false);
  if (!tile) {
    return glyph();
  }
  glyph ret;
  if (history.marker_at(x, y, ret)) {   // settlements and ruins
    return ret;
  }
  ret = tile->top_glyph();
// Snakeskin: rough water shows on the chart
  if (get_altitude(x, y) <= 0 && ret.symbol == '~') {
    int r = roughness(x, y);
    if (r == 1) ret = glyph('~', c_cyan, c_black);
    if (r == 2) ret = glyph('~', c_white, c_black);
  }
  if (tile->terrain->has_flag(WTF_LINE_DRAWING)) {
    bool north = (get_tile(x, y - 1)->terrain->has_flag(WTF_LINE_DRAWING));
    bool  east = (get_tile(x + 1, y)->terrain->has_flag(WTF_LINE_DRAWING));
    bool south = (get_tile(x, y + 1)->terrain->has_flag(WTF_LINE_DRAWING));
    bool  west = (get_tile(x - 1, y)->terrain->has_flag(WTF_LINE_DRAWING));
    ret.make_line_drawing(north, east, south, west);
  }

  return ret;
}

std::string Worldmap::get_name(int x, int y)
{
  Worldmap_tile* tile = get_tile(x, y, false);
  if (!tile) {
    return "Unknown";
  }
  return tile->get_name();
}

std::vector<Monster_spawn>* Worldmap::get_spawns(int x, int y)
{
  Worldmap_tile* tile = get_tile(x, y);
  if (!tile) {
    return NULL;
  }
  return &(tile->monsters);
}

bool Worldmap::has_flag(World_terrain_flag flag, int x, int y)
{
  Worldmap_tile* tile = get_tile(x, y);
  if (!tile) {
    return false;
  }
  return tile->has_flag(flag);
}

static bool layer_inbounds(int x, int y)
{
  return (x >= 0 && x < WORLDMAP_SIZE && y >= 0 && y < WORLDMAP_SIZE);
}

int Worldmap::get_altitude(int x, int y)
{
  return layer_inbounds(x, y) ? altitude[idx(x, y)] : -100;
}

bool Worldmap::open_sea(int x, int y)
{
  const int W = WORLDMAP_SIZE;
  if (!layer_inbounds(x, y)) return true;      // off the edge: the open ocean
  if (open_sea_mask.empty()) {
    open_sea_mask.assign(W * W, 0);
    std::vector<int> todo;
    for (int i = 0; i < W; i++) {
      int ex[4] = { i, i, 0, W - 1 }, ey[4] = { 0, W - 1, i, i };
      for (int k = 0; k < 4; k++) {
        int j = idx(ex[k], ey[k]);
        if (altitude[j] <= 0 && !open_sea_mask[j]) {
          open_sea_mask[j] = 1;
          todo.push_back(j);
        }
      }
    }
    while (!todo.empty()) {
      int j = todo.back();
      todo.pop_back();
      int cx = j / W, cy = j % W;
      const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
      for (int d = 0; d < 4; d++) {
        int nx = cx + dx[d], ny = cy + dy[d];
        if (!layer_inbounds(nx, ny)) continue;
        int n = idx(nx, ny);
        if (open_sea_mask[n] || altitude[n] > 0) continue;
        open_sea_mask[n] = 1;
        todo.push_back(n);
      }
    }
  }
  return open_sea_mask[idx(x, y)] != 0;
}

bool Worldmap::sea_river(int x, int y)
{
  const int W = WORLDMAP_SIZE;
  if (!layer_inbounds(x, y)) return false;
  if (sea_river_mask.empty()) {
    sea_river_mask.assign(W * W, 0);
    std::vector<int> todo;
    const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
    for (int cx = 0; cx < W; cx++) {
      for (int cy = 0; cy < W; cy++) {
        World_terrain* t = tiles[cx][cy].terrain;
        if (!t || t->get_data_name() != "river") continue;
        bool mouth = false;
        for (int d = 0; d < 4 && !mouth; d++) {
          int nx = cx + dx[d], ny = cy + dy[d];
          mouth = layer_inbounds(nx, ny) && get_altitude(nx, ny) <= 0 && open_sea(nx, ny);
        }
        if (mouth) {
          sea_river_mask[idx(cx, cy)] = 1;
          todo.push_back(idx(cx, cy));
        }
      }
    }
    for (int q = 0; q < todo.size(); q++) {       // breadth first: depth from the mouth
      int j = todo[q];
      int cx = j / W, cy = j % W;
      for (int d = 0; d < 4; d++) {
        int nx = cx + dx[d], ny = cy + dy[d];
        if (!layer_inbounds(nx, ny) || sea_river_mask[idx(nx, ny)]) continue;
        World_terrain* t = tiles[nx][ny].terrain;
        if (!t || t->get_data_name() != "river") continue;
        sea_river_mask[idx(nx, ny)] = (char)std::min(120, sea_river_mask[j] + 1);
        todo.push_back(idx(nx, ny));
      }
    }
  }
  return sea_river_mask[idx(x, y)] != 0;
}

int Worldmap::river_depth(int x, int y)
{
  return sea_river(x, y) ? sea_river_mask[idx(x, y)] : 0;
}

bool Worldmap::navigable(int x, int y)
{
  if (!layer_inbounds(x, y)) return true;
  return (get_altitude(x, y) <= 0 && open_sea(x, y)) || sea_river(x, y);
}

int Worldmap::get_temperature(int x, int y)
{
  return params.mean_temperature();     // one climate for the whole map (the layer only picks biomes)
}

int Worldmap::get_rainfall(int x, int y)
{
  return layer_inbounds(x, y) ? rainfall[idx(x, y)] : 0;
}

int Worldmap::get_danger(int x, int y)
{
  return layer_inbounds(x, y) ? danger[idx(x, y)] : 0;
}

int Worldmap::get_island_id(int x, int y)
{
  return layer_inbounds(x, y) ? island_id[idx(x, y)] : -1;
}

int Worldmap::get_mainland_id()
{
  return mainland_id;
}

int Worldmap::get_mainland_side()
{
  return mainland_side;
}

std::vector<int> Worldmap::get_island_ids()
{
  std::vector<int> ret;
  for (std::map< int, std::vector<Point> >::iterator it = islands.begin();
       it != islands.end(); it++) {
    ret.push_back(it->first);
  }
  return ret;
}

std::vector<Point> Worldmap::get_island_points(int id)
{
  if (islands.count(id) == 0) {
    return std::vector<Point>();
  }
  return islands[id];
}

Generic_map Worldmap::get_generic_map()
{
  Generic_map ret(WORLDMAP_SIZE, WORLDMAP_SIZE);
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      ret.set_cost(x, y, tiles[x][y].terrain->road_cost);
    }
  }
  return ret;
}

Point Worldmap::random_tile_with_terrain(std::string name, int island)
{
  return random_tile_with_terrain( WORLD_TERRAIN.lookup_name(name), island );
}

Point Worldmap::random_tile_with_terrain(World_terrain* terrain, int island)
{
  if (!terrain) {
    return Point(0, 0);
  }
  std::vector<Point> ret;
  if (island == -1) { // island defaults to -1, e.g., any island
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        if (get_tile(x, y)->terrain == terrain) {
          ret.push_back( Point(x, y) );
        }
      }
    }
  } else {
    if (islands.count(island) == 0) {
      return Point(-1, -1);
    }
    for (int i = 0; i < islands[island].size(); i++) {
      if (get_tile( (islands[island])[i] )->terrain == terrain) {
        ret.push_back( (islands[island])[i] );
      }
    }
  }
  if (ret.empty()) {
    return Point(-1, -1);
  }

  return ret[rng(0, ret.size() - 1)];
}

bool Worldmap::save_to_name()
{
  if (name.empty()) {
    debugmsg("Worldmap::save_to_name() called on a nameless Worldmap!");
    return false;
  }
  std::string filename = SAVE_DIR + "/worlds/" + name + ".map";
  std::ofstream fout;
  fout.open(filename.c_str());
  if (!fout.is_open()) {
    debugmsg("Couldn't open '%s' for saving Worldmap.", filename.c_str());
    return false;
  }
  fout << save_data();
// Snakeskin: the history and settlement footprints too, so a world made with
// Create World has its factions, harbors and markets when you start in it
  fout << std::endl << "SNAKESKIN_HISTORY" << std::endl;
  history.save_data(fout);
  save_overrides(fout);
  fout.close();
  return true;
}

void Worldmap::make_current()
{
  WORLDMAP_SIZE = params[WP_SIZE];
  DAYS_IN_SEASON = params[WP_SEASON];
  WORLD_RULES = params;
}

void Worldmap::reset_layers()
{
  make_current();
  const int n = WORLDMAP_SIZE * WORLDMAP_SIZE;
  tiles.reset(WORLDMAP_SIZE, Worldmap_tile());
  biomes.reset(WORLDMAP_SIZE, NULL);
  altitude.assign(n, 0);
  temperature.assign(n, 0);
  rainfall.assign(n, 0);
  danger.assign(n, 0);
  island_id.assign(n, -1);
  rough.clear();
  open_sea_mask.clear();
  sea_river_mask.clear();
}

std::string Worldmap::save_data()
{
  std::stringstream ret;
// First, save name
  ret << name << std::endl;
// Snakeskin: then its settings (its size among them)
  ret << params.save_data() << std::endl;
// Next, islands
  std::map< int, std::vector<Point> >::iterator it;
  ret << islands.size() << " ";
  for (it = islands.begin(); it != islands.end(); it++) {
    ret << it->first << " ";
    ret << it->second.size() << " ";
    for (int i = 0; i < it->second.size(); i++) {
      ret << it->second[i].x << " " << it->second[i].y << " ";
    }
    ret << std::endl;
  }

/* Now, the terrain.  We don't need to save a "key" for this - the contents of
 * WORLDMAP_TERRAIN will be placed in the save folder along with this, and that
 * will serve as a key!
 */
  for (int y = 0; y < WORLDMAP_SIZE; y++) {
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      ret << tiles[x][y].save_data() << " ";
    }
    ret << std::endl;
  }

// And the biomes.  Ditto for the "key."
  for (int y = 0; y < WORLDMAP_SIZE; y++) {
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      if (biomes[x][y]) { // Sanity check
        ret << biomes[x][y]->uid;
      } else {
        ret << -1;
      }
      ret << " ";
    }
  }

// Snakeskin: the physical layers (older saves simply stop before this).
  ret << std::endl << "layers " << mainland_id << " " << mainland_side;
  std::vector<int>* layers[5] = { &altitude, &temperature, &rainfall, &danger,
                                  &island_id };
  for (int l = 0; l < 5; l++) {
    ret << std::endl;
    for (int i = 0; i < layers[l]->size(); i++) {
      ret << (*layers[l])[i] << " ";
    }
  }

// And we're done!  Relatively painless...
  return ret.str();
}

bool Worldmap::load_from_file(std::string filename)
{
  std::ifstream fin;
  fin.open(filename.c_str());
  if (!fin.is_open()) {
    debugmsg("Couldn't open '%s' for reading.", filename.c_str());
    return false;
  }
  if (!load_data(fin)) {
    return false;
  }
  std::string tag;
  if (fin >> tag && (tag == "SNAKESKIN_HISTORY" || tag == "DEADWATER_HISTORY")) {
    if (!history.load_data(fin, this) || !load_overrides(fin)) {
      debugmsg("'%s' has a damaged history; it'll play without one.",
               filename.c_str());
    }
  }
  return true;
}

bool Worldmap::load_data(std::istream& data)
{
// Name's the first line
  std::getline(data, name);

// Snakeskin: its settings; a world from before there were any starts straight
// off with its islands, and is a normal one
  params = World_params();
  data >> std::ws;
  if (data.peek() == 'W') {
    std::string settings;
    data >> settings;
    params.load_data(data);
  }
  reset_layers();

// Then islands...
  int num_islands = 0;
  data >> num_islands;
  for (int i = 0; i < num_islands; i++) {
    int island_key, num_points;
    data >> island_key >> num_points;
    std::vector<Point> island_points;
    for (int n = 0; n < num_points; n++) {
      Point tmppoint;
      data >> tmppoint.x >> tmppoint.y;
      island_points.push_back(tmppoint);
    }
    islands[island_key] = island_points;
  }

// Then all the tiles...
  for (int y = 0; y < WORLDMAP_SIZE; y++) {
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      tiles[x][y].load_data(data);
    }
  }

// And the biomes.
  for (int y = 0; y < WORLDMAP_SIZE; y++) {
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      int biome_uid;
      data >> biome_uid;
      if (biome_uid == -1) {
        biomes[x][y] = NULL;
      } else {
        biomes[x][y] = BIOMES.lookup_uid(biome_uid);
        if (!biomes[x][y]) {
          debugmsg("Failed to find Biome of UID %d.", biome_uid);
        }
      }
    }
  }

// Snakeskin layers, if present.
  std::string tag;
  if (data >> tag && tag == "layers") {
    data >> mainland_id >> mainland_side;
    std::vector<int>* layers[5] = { &altitude, &temperature, &rainfall,
                                    &danger, &island_id };
    for (int l = 0; l < 5; l++) {
      for (int i = 0; i < layers[l]->size(); i++) {
        data >> (*layers[l])[i];
      }
    }
  }

  return true;
}

// Snakeskin: the terrain under harbors/villages/ruins, and which settlement
// each footprint tile belongs to, so a loaded world can be re-built later.
void Worldmap::save_overrides(std::ostream& out)
{
  out << "OVERRIDES " << port_original.size();
  for (std::map<int, World_terrain*>::iterator it = port_original.begin();
       it != port_original.end(); it++) {
    out << " " << it->first << " " << (it->second ? it->second->uid : -1);
  }
  out << "\nFOOTPRINT " << footprint.size();
  for (std::map<int, int>::iterator it = footprint.begin();
       it != footprint.end(); it++) {
    out << " " << it->first << " " << it->second;
  }
  out << "\nLANDMARKS " << landmarks.size();
  for (int i = 0; i < landmarks.size(); i++) {
    Landmark &L = landmarks[i];
    out << " " << L.kind << " " << L.difficulty << " " << L.island << " " <<
           L.pos.x << " " << L.pos.y << " " << L.tiles.size();
    for (int k = 0; k < L.tiles.size(); k++) {
      out << " " << L.tiles[k].x << " " << L.tiles[k].y;
    }
  }
  out << "\nSTART " << start_island << " " << start_settlement;
  if (!title.empty()) {                       // optional: the world's own name
    std::string t = title;
    for (size_t i = 0; i < t.size(); i++) if (t[i] == ' ') t[i] = '|';
    out << "\nWORLD " << t;
  }
  out << "\n";
}

bool Worldmap::load_overrides(std::istream& in)
{
  std::string tag;
  int n;
  in >> tag >> n;
  if (tag != "OVERRIDES") {
    return false;
  }
  port_original.clear();
  for (int i = 0; i < n; i++) {
    int key, uid;
    in >> key >> uid;
    port_original[key] = (uid == -1 ? NULL : WORLD_TERRAIN.lookup_uid(uid));
  }
  in >> tag >> n;
  if (tag != "FOOTPRINT") {
    return false;
  }
  footprint.clear();
  for (int i = 0; i < n; i++) {
    int key, s;
    in >> key >> s;
    footprint[key] = s;
  }
// Landmarks (newer saves only): peek for the tag, and step back if absent
  landmarks.clear();
  std::streampos mark = in.tellg();
  std::string t2;
  if (in >> t2 && t2 == "LANDMARKS") {
    int m;
    in >> m;
    for (int i = 0; i < m && in.good(); i++) {
      Landmark L;
      int nt;
      in >> L.kind >> L.difficulty >> L.island >> L.pos.x >> L.pos.y >> nt;
      for (int k = 0; k < nt; k++) {
        Point p;
        in >> p.x >> p.y;
        L.tiles.push_back(p);
      }
      landmarks.push_back(L);
    }
  } else {
    in.clear();
    in.seekg(mark);
  }
// Where the player started (newer saves only)
  start_island = 0;
  start_settlement = -1;
  in >> std::ws;              // peek, don't seek: text-mode seeks drift
  if (in.peek() == 'S') {
    in >> t2 >> start_island >> start_settlement;
  }
  bool ok = !in.fail();
  title.clear();
// A kept world's file ends here: running out isn't damage (every kept world
// was reported damaged)
  if (!in.eof()) in >> std::ws;
  if (in.peek() == 'W') {                     // optional: WORLD title
    in >> t2 >> title;
    for (size_t i = 0; i < title.size(); i++) if (title[i] == '|') title[i] = ' ';
  }
  rough.clear();   // rebuilt round the start island when first asked
  if (ok && in.eof()) in.clear();
  return ok && !in.fail();
}

// Snakeskin: the chart only shows what you've seen, been told or bought
bool Worldmap::charted(int x, int y)
{
  if (!chart_known) {
    return true;
  }
  if (x < 0 || y < 0 || x >= WORLDMAP_SIZE || y >= WORLDMAP_SIZE) {
    return false;
  }
  return (*chart_known)[x * WORLDMAP_SIZE + y] != CHART_NONE;
}

bool Worldmap::faction_known(int f)
{
  if (f < 0 || !chart_harbors) return true;
  if (chart_factions && chart_factions->count(f)) return true;
  for (std::set<int>::iterator it = chart_harbors->begin(); it != chart_harbors->end(); it++) {
    if (*it >= 0 && *it < history.settlements.size() &&
        history.settlements[*it].state == SETTLEMENT_ALIVE &&
        history.settlements[*it].faction == f) return true;
  }
  return false;
}

// Land with the sea on one side of it
bool Worldmap::is_shore(int x, int y)
{
  return get_altitude(x, y) > 0 && (get_altitude(x - 1, y) <= 0 || get_altitude(x + 1, y) <= 0 ||
                                    get_altitude(x, y - 1) <= 0 || get_altitude(x, y + 1) <= 0);
}

bool Worldmap::seen(int x, int y)
{
  return charted(x, y) &&
         (!chart_known || (*chart_known)[x * WORLDMAP_SIZE + y] == CHART_SEEN);
}

const std::string* Worldmap::sighted(int x, int y)
{
  if (!chart_sighted) return NULL;
  std::map<int, std::string>::iterator it = chart_sighted->find(x * WORLDMAP_SIZE + y);
  return it == chart_sighted->end() ? NULL : &it->second;
}

const std::string* Worldmap::surveyed(int x, int y)
{
  if (!chart_survey) return NULL;
  std::map<int, std::string>::iterator it = chart_survey->find(x * WORLDMAP_SIZE + y);
  return it == chart_survey->end() || it->second.size() != 2 * SURVEY_SIDE * SURVEY_SIDE ? NULL : &it->second;
}

glyph Worldmap::chart_glyph(int x, int y)
{
  bool outlined = charted(x, y) && !seen(x, y);
  if (charted(x, y) && (!outlined || get_altitude(x, y) <= 0)) {
    return get_glyph(x, y);
  }
  if (chart_harbors) {
    for (std::set<int>::iterator it = chart_harbors->begin();
         it != chart_harbors->end(); it++) {
      if (*it >= 0 && *it < history.settlements.size() &&
          history.settlements[*it].pos == Point(x, y)) {
        glyph g;
        if (history.marker_at(x, y, g)) {
          return g;
        }
      }
    }
  }
  if (outlined) {                      // the shore, and nothing of what's inside
    return is_shore(x, y) ? glyph('.', c_brown, c_black) : glyph(':', c_dkgray, c_black);
  }
  return glyph(' ', c_black, c_black);
}

// Rough water follows danger (compute_danger: rings out from home, worst
// toward the mainland): heavy seas in the middle waters, the storm belt in the
// far ones and close to the mainland; and storms at the world's very edge.
void Worldmap::compute_roughness()
{
  rough.assign(WORLDMAP_SIZE * WORLDMAP_SIZE, 0);
  int hx = 0, hy = 0, hn = 0;
  if (islands.count(start_island)) {
    std::vector<Point> &pts = islands[start_island];
    for (int k = 0; k < pts.size(); k++) { hx += pts[k].x; hy += pts[k].y; hn++; }
  }
  if (hn) { hx /= hn; hy /= hn; } else { hx = hy = WORLDMAP_SIZE / 2; }
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      if (get_altitude(x, y) > 0) continue;
      int d = get_danger(x, y), lv = d >= 62 ? 2 : d >= 38 ? 1 : 0;
      int e = 9999;
      if (mainland_side != 0) e = std::min(e, y);
      if (mainland_side != 1) e = std::min(e, WORLDMAP_SIZE - 1 - x);
      if (mainland_side != 2) e = std::min(e, WORLDMAP_SIZE - 1 - y);
      if (mainland_side != 3) e = std::min(e, x);
      if (rl_dist(Point(x, y), Point(hx, hy)) > 30 && e < 4) lv = 2;
      rough[x * WORLDMAP_SIZE + y] = lv;
    }
  }
}

int Worldmap::roughness(int x, int y)
{
  if (x < 0 || y < 0 || x >= WORLDMAP_SIZE || y >= WORLDMAP_SIZE) return 2;
  if (rough.size() != WORLDMAP_SIZE * WORLDMAP_SIZE) compute_roughness();
  return rough[x * WORLDMAP_SIZE + y];
}

int Worldmap::footprint_settlement(int x, int y)
{
  if (x < 0 || y < 0 || x >= WORLDMAP_SIZE || y >= WORLDMAP_SIZE) return -1;
  std::map<int, int>::iterator it = footprint.find(x * WORLDMAP_SIZE + y);
  return it == footprint.end() ? -1 : it->second;
}
