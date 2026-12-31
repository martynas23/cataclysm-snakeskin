#include "worldgen_ui.h"
#include "worldmap.h"
#include "history.h"
#include "catacurse.h"
#include "navdraw.h"
#include "emblem.h"
#include "starts.h"
#include "rng.h"
#include "skill.h"
#include "files.h"
#include "item.h"
#include "item_type.h"
#include "globals.h"
#include "world_params.h"
#include "game.h"
#include <sstream>
#include <cstring>
#include <map>
#include <set>
#include <cmath>
#include <algorithm>

extern int TERM_COLS, TERM_ROWS;   // catacurse.cpp

/* See worldgen_ui.h.  The screen is 80x25: the world overview takes the left
 * 50 columns (each character covers about 5x10 world tiles, which looks square
 * with 8x16 fonts) and a 30-column panel sits on the right.
 */

namespace {

// Snakeskin: sized to the terminal (FONTDATA can make it bigger than 80x25);
// fit_screen() sets these before each screen is drawn.  The overview keeps a
// 2:1 shape so it looks square with 8x16 fonts.
int SCREEN_X = 80, SCREEN_Y = 25;
int MAP_COLS = 50, MAP_ROWS = 25;
int PANEL_X = 50, PANEL_W = 30;
// Snakeskin: the world is drawn in pixels when there's room - a square of
// PIX_SIZE pixels, its top-left corner at (PIX_OX, PIX_OY).  Otherwise the old
// character overview.
bool PIX_ON = false;
// Snakeskin: the political map in play keeps to your chart (legends_browser)
bool POL_FOG = false;
std::vector<int> POL_WATERS;           // whose waters each tile is, while that page is up

bool fog_tile(Worldmap* world, int x, int y) { return POL_FOG && !world->charted(x, y); }
bool fog_place(Worldmap* world, int s)
{
  if (!POL_FOG) return false;
  Hist_settlement &st = world->history.settlements[s];
  if (st.state == SETTLEMENT_ALIVE) return world->chart_harbors && !world->chart_harbors->count(s);
  return !world->seen(st.pos.x, st.pos.y);
}
int PIX_SIZE = 255, PIX_OX = 0, PIX_OY = 0;
int PICK_RING = -1;    // settlement the start picker has under its cursor
bool GEN_KEEP = false; // worldgen for Manage worlds: Enter keeps the world

void fit_screen()
{
  SCREEN_X = TERM_COLS;
  SCREEN_Y = TERM_ROWS;
  PANEL_W = (SCREEN_X >= 110 ? 40 : 30);
  MAP_ROWS = SCREEN_Y;
  MAP_COLS = std::min(SCREEN_X - PANEL_W, MAP_ROWS * 2);
  PANEL_X = MAP_COLS;
  PANEL_W = SCREEN_X - PANEL_X;
// Pixels, if the font and window allow at least one per world tile
  int fw = 0, fh = 0, pw = 0, ph = 0;
  get_font_size(fw, fh);
  unsigned int* buf = tiles_buffer(pw, ph);
  PIX_ON = false;
  if (buf && fw > 0 && fh > 0) {
    int avail_w = std::min(pw, (SCREEN_X - 34) * fw);
    int avail_h = std::min(ph, SCREEN_Y * fh);
    int mpw = std::min(avail_w, avail_h);
    if (mpw >= WORLDMAP_SIZE) {
      PIX_ON = true;
      PIX_SIZE = mpw;
      MAP_COLS = (mpw + fw - 1) / fw + 1;
      PIX_OX = (MAP_COLS * fw - mpw) / 2;
      PIX_OY = (avail_h - mpw) / 2;
      PANEL_X = MAP_COLS;
      PANEL_W = SCREEN_X - PANEL_X;
    }
  }
}

// Snakeskin: the part of the world the pixel map shows.  Every conversion
// between tiles and pixels goes through here.
struct World_view
{
  int zoom;              // 1 (all of it), 2, 4, 8
  mutable double cx, cy; // the tile in the middle
  mutable int size;      // of the world that was for
  int grab_x, grab_y;    // the mouse has hold of the map here (-1: no)
  World_view() { reset(); }
  void reset() { zoom = 1; size = 0; fit(); grab_x = grab_y = -1; }
// Another world, another size: back to its middle, or there'd be map past the edges
  void fit() const
  {
    if (size == WORLDMAP_SIZE) return;
    size = WORLDMAP_SIZE;
    cx = cy = size / 2.0;
  }
  double span() const { return WORLDMAP_SIZE / (double)zoom; }     // tiles across
  void clamp()
  {
    fit();
    double half = span() / 2;
    cx = std::max(half, std::min(WORLDMAP_SIZE - half, cx));
    cy = std::max(half, std::min(WORLDMAP_SIZE - half, cy));
  }
  double left() const { fit(); return cx - span() / 2; }
  double top() const { fit(); return cy - span() / 2; }
// The tile under a pixel of the map; the pixel at the middle of a tile
  int tile_x(int px) const { return tile(left() + (px - PIX_OX) * span() / PIX_SIZE); }
  int tile_y(int py) const { return tile(top() + (py - PIX_OY) * span() / PIX_SIZE); }
  int pixel_x(int tx) const { return PIX_OX + (int)floor((tx + 0.5 - left()) * PIX_SIZE / span()); }
  int pixel_y(int ty) const { return PIX_OY + (int)floor((ty + 0.5 - top()) * PIX_SIZE / span()); }
  bool on_map(int px, int py) const
  {
    return PIX_ON && px >= PIX_OX && py >= PIX_OY && px < PIX_OX + PIX_SIZE && py < PIX_OY + PIX_SIZE;
  }
  void zoom_to(int z)
  {
    zoom = std::max(1, std::min(8, z));
    clamp();
  }
private:
  int tile(double t) const { return std::max(0, std::min(WORLDMAP_SIZE - 1, (int)floor(t))); }
};
World_view VIEW;

// The mouse, on a screen with the map: the wheel zooms about the pointer, and
// a press and drag moves the map.  True if the map has to be drawn again.
bool view_mouse(long ch)
{
  int mx, my;
  if (!mouse_pixel(mx, my) || !PIX_ON) return false;
  if (ch == KEY_MOUSE_WHEEL_UP || ch == KEY_MOUSE_WHEEL_DOWN) {
    int was = VIEW.zoom;
    int z = (ch == KEY_MOUSE_WHEEL_UP) ? was * 2 : was / 2;
    if (z < 1 || z > 8) return false;
    double fx = 0.5, fy = 0.5;                 // where the pointer is across the map
    if (VIEW.on_map(mx, my)) {
      fx = (mx - PIX_OX) / (double)PIX_SIZE;
      fy = (my - PIX_OY) / (double)PIX_SIZE;
    }
    double tx = VIEW.left() + fx * VIEW.span(), ty = VIEW.top() + fy * VIEW.span();
    VIEW.zoom = z;
    VIEW.cx = tx - (fx - 0.5) * VIEW.span();
    VIEW.cy = ty - (fy - 0.5) * VIEW.span();
    VIEW.clamp();
    return true;
  }
  if (ch == KEY_MOUSE_CLICK) {
    VIEW.grab_x = VIEW.on_map(mx, my) ? mx : -1;
    VIEW.grab_y = my;
    return false;
  }
  if (ch == KEY_MOUSE_MOVE) {
    if (!mouse_down() || VIEW.grab_x < 0 || VIEW.zoom == 1) {
      if (!mouse_down()) VIEW.grab_x = -1;
      return false;
    }
    VIEW.cx -= (mx - VIEW.grab_x) * VIEW.span() / PIX_SIZE;
    VIEW.cy -= (my - VIEW.grab_y) * VIEW.span() / PIX_SIZE;
    VIEW.grab_x = mx;
    VIEW.grab_y = my;
    VIEW.clamp();
    return true;
  }
  return false;
}

// The keys: [ ] and z zoom everywhere; with scroll, + - too, and the arrows or
// number keys move the map.  True if it was one of them.
bool view_key(long ch, bool scroll)
{
  if (!PIX_ON) return false;
  if (ch == ']' || (scroll && (ch == '+' || ch == '='))) {
    VIEW.zoom_to(VIEW.zoom * 2);
    return true;
  }
  if (ch == '[' || (scroll && ch == '-')) {
    VIEW.zoom_to(VIEW.zoom / 2);
    return true;
  }
  if (ch == 'z' || ch == 'Z') {
    VIEW.zoom_to(VIEW.zoom == 8 ? 1 : VIEW.zoom * 2);
    return true;
  }
  if (!scroll) return false;
  int dx = 0, dy = 0;
  if (ch == KEY_LEFT || ch == '4' || ch == '7' || ch == '1') dx = -1;
  if (ch == KEY_RIGHT || ch == '6' || ch == '9' || ch == '3') dx = 1;
  if (ch == KEY_UP || ch == '8' || ch == '7' || ch == '9') dy = -1;
  if (ch == KEY_DOWN || ch == '2' || ch == '1' || ch == '3') dy = 1;
  if (!dx && !dy) return false;
  VIEW.cx += dx * VIEW.span() / 8;
  VIEW.cy += dy * VIEW.span() / 8;
  VIEW.clamp();
  return true;
}

std::string view_place(Worldmap* world, int px, int py);
long view_input(Worldmap* world, int col, int row, int width);
const long VIEW_MOVED = -2;     // view_input: draw the map again

void draw_world_pixels(Worldmap* world, bool political, bool final);
void rename_screen(Worldmap* world);

struct Line
{
  std::string text;
  nc_color color;
  Line(std::string T = "", nc_color C = c_ltgray) : text(T), color(C) { }
};

std::vector<std::string> wrap(const std::string &text, int width)
{
  std::vector<std::string> ret;
  std::stringstream words(text);
  std::string word, line;
  while (words >> word) {
    if (!line.empty() && line.size() + 1 + word.size() > width) {
      ret.push_back(line);
      line = "";
    }
    line += (line.empty() ? "" : " ") + word;
    while (line.size() > width) {
      ret.push_back(line.substr(0, width));
      line = line.substr(width);
    }
  }
  if (!line.empty()) {
    ret.push_back(line);
  }
  return ret;
}

void add_wrapped(std::vector<Line> &lines, const std::string &text,
                 nc_color color, int width, int indent = 0)
{
  std::vector<std::string> w = wrap(text, width - indent);
  for (int i = 0; i < w.size(); i++) {
    lines.push_back(Line(std::string(indent, ' ') + w[i], color));
  }
}

std::string lower(std::string s)
{
  for (int i = 0; i < s.size(); i++) {
    if (s[i] >= 'A' && s[i] <= 'Z') {
      s[i] = s[i] - 'A' + 'a';
    }
  }
  return s;
}

// "the Salt Gulls" -> "salt gulls", for case-insensitive searching
std::string search_key(const std::string &name)
{
  std::string key = lower(name);
  if (key.compare(0, 4, "the ") == 0) {
    key = key.substr(4);
  }
  return key;
}

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

void put(Window &w, int x, int y, nc_color fg, int maxlen, const std::string &s)
{
  w.putstr_n(x, y, fg, c_black, maxlen, "%s", s.c_str());
}

// Every event in the chronicle that mentions `name`
void add_events_about(std::vector<Line> &lines, History &h,
                      const std::string &name, int width)
{
  std::string key = search_key(name);
  int found = 0;
  lines.push_back(Line(""));
  lines.push_back(Line("History", c_yellow));
  for (int i = 0; i < h.events.size(); i++) {
    if (lower(h.events[i].text).find(key) != std::string::npos) {
      add_wrapped(lines, num(h.events[i].year) + ": " + h.events[i].text,
                  c_ltgray, width, 2);
      found++;
    }
  }
  if (found == 0) {
    lines.push_back(Line("  Nothing recorded.", c_dkgray));
  }
}

// ---------------------------------------------------------------------------
// Generic list and text pages

// A scrolling list; returns the chosen index or -1 for Esc.
int list_menu(const std::string &title, const std::string &subtitle,
              const std::vector<Line> &items, int &sel)
{
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  int top = 0, rows = SCREEN_Y - 4;
  if (items.empty()) {
    sel = 0;
  }
  while (true) {
    w.clear();
    put(w, 1, 0, c_ltblue, SCREEN_X - 2, title);
    put(w, 1, 1, c_dkgray, SCREEN_X - 2, subtitle);
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    for (int i = 0; i < rows && top + i < items.size(); i++) {
      int n = top + i;
      nc_color fg = items[n].color;
      if (n == sel) {
        w.putstr_n(1, 2 + i, c_black, c_ltgray, SCREEN_X - 2, "%s",
                   items[n].text.c_str());
      } else {
        put(w, 1, 2 + i, fg, SCREEN_X - 2, items[n].text);
      }
    }
    if (items.empty()) {
      put(w, 1, 3, c_dkgray, 40, "Nothing here.");
    }
    put(w, 1, SCREEN_Y - 1, c_dkgray, SCREEN_X - 2,
        "j/k or arrows: move   space/-: page   Enter: open   Esc: back");
    w.refresh();
    long ch = input();
    int count = items.size();
    if (ch == KEY_ESC || ch == 'q') {
      return -1;
    } else if ((ch == '\n' || ch == 'l' || ch == KEY_RIGHT) && count > 0) {
      return sel;
    } else if (ch == 'j' || ch == KEY_DOWN || ch == '2') {
      sel = std::min(count - 1, sel + 1);
    } else if (ch == 'k' || ch == KEY_UP || ch == '8') {
      sel = std::max(0, sel - 1);
    } else if (ch == ' ' || ch == '>') {
      sel = std::min(count - 1, sel + rows);
    } else if (ch == '-' || ch == '<') {
      sel = std::max(0, sel - rows);
    }
    if (sel < 0) sel = 0;
  }
}

// Snakeskin: eh / eid - a faction whose emblem goes in the top right corner
const int EMBLEM_COLS = 18;      // room the emblem takes on a page (columns)

void text_page(const std::string &title, nc_color title_color,
               const std::vector<Line> &lines, History* eh = NULL, int eid = -1)
{
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  int top = 0, rows = SCREEN_Y - 3;
  int max_top = std::max(0, (int)lines.size() - rows);
  while (true) {
    w.clear();
    put(w, 1, 0, title_color, SCREEN_X - 2, title);
    for (int i = 0; i < rows && top + i < lines.size(); i++) {
      put(w, 1, 1 + i, lines[top + i].color, SCREEN_X - 2,
          lines[top + i].text);
    }
    std::string hint = "j/k: scroll   space/-: page   Esc: back";
    if (lines.size() > rows) {
      hint += "   (" + num(top + 1) + "-" +
              num(std::min((int)lines.size(), top + rows)) + " of " +
              num(lines.size()) + ")";
    }
    put(w, 1, SCREEN_Y - 1, c_dkgray, SCREEN_X - 2, hint);
    w.refresh();
    if (eh && eid >= 0) {
      int fw, fh;
      get_font_size(fw, fh);
      int size = EMBLEM_COLS * fw - fw;
      draw_faction_emblem(*eh, eid, (SCREEN_X - EMBLEM_COLS) * fw, fh, size);
    }
    long ch = input();
    if (ch == KEY_ESC || ch == 'q' || ch == 'h' || ch == KEY_LEFT) {
      return;
    } else if (ch == 'j' || ch == KEY_DOWN || ch == '2') {
      top = std::min(max_top, top + 1);
    } else if (ch == 'k' || ch == KEY_UP || ch == '8') {
      top = std::max(0, top - 1);
    } else if (ch == ' ' || ch == '>' || ch == '\n') {
      top = std::min(max_top, top + rows);
    } else if (ch == '-' || ch == '<') {
      top = std::max(0, top - rows);
    }
  }
}

// ---------------------------------------------------------------------------
// Legends pages

const char* STATE_NAMES[] = { "wild", "settled", "bandit lair", "ruins",
                              "mainland" };
const char* FATE_NAMES[] = { "standing", "overrun", "razed", "abandoned" };

std::string faction_years(Hist_faction &f)
{
  return num(f.founded) + "-" + (f.ended == -1 ? std::string("") :
                                  num(f.ended));
}

void figure_page(History &h, int id);

void faction_page(History &h, int id)
{
  Hist_faction &f = h.factions[id];
  std::vector<Line> lines;
  int W = SCREEN_X - 2 - EMBLEM_COLS;          // the emblem sits top right
  lines.push_back(Line(faction_type_name(f.type), c_ltgray));
  lines.push_back(Line("Their emblem: " + emblem_description(h, id) + ".", c_ltgray));
  std::string founded = "Founded in " + num(f.founded);
  if (f.parent != -1) {
    founded += ", breaking away from " + h.factions[f.parent].name;
  }
  add_wrapped(lines, founded + ".", c_ltgray, W);
  if (f.ended != -1) {
    lines.push_back(Line("Destroyed in " + num(f.ended) + ".", c_ltred));
  } else {
    if (f.leader != -1) {
      lines.push_back(Line("Led by " + h.figures[f.leader].full_name() + ".",
                           c_white));
    }
    int people = 0;
    std::vector<int> held;
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].faction == id &&
          h.settlements[s].state == SETTLEMENT_ALIVE) {
        people += h.settlements[s].population;
        held.push_back(s);
      }
    }
    lines.push_back(Line(num(people) + " people, wealth " + num(f.wealth) +
                         ".", c_ltgray));
    lines.push_back(Line(""));
    lines.push_back(Line("Holds", c_yellow));
    for (int k = 0; k < held.size(); k++) {
      Hist_settlement &s = h.settlements[held[k]];
      lines.push_back(Line("  " + s.name + " on " +
                           h.islands[s.island].name + " (" +
                           num(s.population) + " people)", f.color));
    }
    std::string wars, allies;
    for (int o = 0; o < h.factions.size(); o++) {
      if (o == id || h.factions[o].ended != -1) {
        continue;
      }
      if (f.war_since[o] != -1) {
        wars += (wars.empty() ? "" : ", ") + h.factions[o].name;
      }
      if (f.allied[o]) {
        allies += (allies.empty() ? "" : ", ") + h.factions[o].name;
      }
    }
    lines.push_back(Line(""));
    add_wrapped(lines, "At war with: " + (wars.empty() ? "no one" : wars),
                wars.empty() ? c_ltgray : c_ltred, W);
    add_wrapped(lines, "Allies: " + (allies.empty() ? "none" : allies),
                allies.empty() ? c_ltgray : c_ltgreen, W);
  }
  lines.push_back(Line(""));
  lines.push_back(Line("People of note", c_yellow));
  for (int i = 0; i < h.figures.size(); i++) {
    Hist_figure &p = h.figures[i];
    if (p.faction != id) {
      continue;
    }
    std::string t = "  " + p.full_name() + " (" + num(p.born) + "-" +
                    (p.died == -1 ? std::string("") : num(p.died)) + ")";
    if (p.died != -1 && !p.fate.empty()) {
      t += ", " + p.fate;
    }
    add_wrapped(lines, t, p.died == -1 ? c_white : c_ltgray, W, 0);
  }
  add_events_about(lines, h, f.name, W);
  text_page(f.name, f.ended == -1 ? f.color : c_dkgray, lines, &h, id);
}

void settlement_page(History &h, int id)
{
  Hist_settlement &s = h.settlements[id];
  Hist_faction &f = h.factions[s.faction];
  std::vector<Line> lines;
  int W = SCREEN_X - 2 - EMBLEM_COLS;
  lines.push_back(Line("On " + h.islands[s.island].name + ", founded in " +
                       num(s.founded) + ".", c_ltgray));
  if (s.state == SETTLEMENT_ALIVE) {
    lines.push_back(Line("Held by " + f.name + ".", f.color));
    lines.push_back(Line(num(s.population) + " people. Walls: " +
                         (s.defense == 0 ? std::string("none") :
                          num(s.defense) + "%") + ".", c_ltgray));
  } else {
    lines.push_back(Line(std::string("Last held by ") + f.name + ".",
                         c_ltgray));
    lines.push_back(Line(std::string(FATE_NAMES[s.state]) + " in " +
                         num(s.ended) + ".", c_ltred));
  }
  add_events_about(lines, h, s.name, W);
  text_page(s.name, s.state == SETTLEMENT_ALIVE ? f.color : c_dkgray, lines,
            s.state == SETTLEMENT_ALIVE ? &h : NULL, s.faction);
}

void island_page(History &h, int id)
{
  Hist_island &isl = h.islands[id];
  std::vector<Line> lines;
  int W = SCREEN_X - 2;
  lines.push_back(Line("Size " + num(isl.size) + " (world tiles). Danger " +
                       num(isl.danger) + " of 100.", c_ltgray));
  lines.push_back(Line(std::string("Now: ") + STATE_NAMES[h.island_state(id)] +
                       ".", c_white));
  lines.push_back(Line(""));
  lines.push_back(Line("Settlements", c_yellow));
  bool any = false;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.island != id) {
      continue;
    }
    any = true;
    std::string t = "  " + set.name + " (" + num(set.founded) + "-" +
                    (set.ended == -1 ? std::string("") : num(set.ended)) +
                    "), " + h.factions[set.faction].name;
    if (set.state != SETTLEMENT_ALIVE) {
      t += ", " + std::string(FATE_NAMES[set.state]);
    }
    add_wrapped(lines, t, set.state == SETTLEMENT_ALIVE ?
                h.factions[set.faction].color : c_ltgray, W);
  }
  if (!any) {
    lines.push_back(Line("  None, ever.", c_dkgray));
  }
  if (isl.name != "the mainland") {
    add_events_about(lines, h, isl.name, W);
  }
  text_page(isl.name, c_white, lines);
}

void figure_page(History &h, int id)
{
  Hist_figure &p = h.figures[id];
  std::vector<Line> lines;
  int W = SCREEN_X - 2;
  if (p.faction >= 0) {
    lines.push_back(Line("Of " + h.factions[p.faction].name + ".",
                         h.factions[p.faction].color));
  }
  lines.push_back(Line("Born " + num(p.born) + ".", c_ltgray));
  if (p.died == -1) {
    lines.push_back(Line("Alive, aged " + num(h.present_year - p.born) + ".",
                         c_white));
  } else {
    add_wrapped(lines, "Died " + num(p.died) + " aged " +
                num(p.died - p.born) + (p.fate.empty() ? "" : ": " + p.fate) +
                ".", c_ltred, W);
  }
  add_events_about(lines, h, p.name, W);
  text_page(p.full_name(), c_white, lines);
}

void chronicle_page(History &h)
{
  std::vector<Line> lines;
  int W = SCREEN_X - 2, last = -99999;
  for (int i = 0; i < h.events.size(); i++) {
    if (h.events[i].text.empty()) {
      continue;
    }
    if (h.events[i].year != last) {
      if (last != -99999) {
        lines.push_back(Line(""));
      }
      last = h.events[i].year;
      lines.push_back(Line(num(last) + "  (year " +
                           num(last - h.fall_year) + ")", c_yellow));
    }
    add_wrapped(lines, h.events[i].text, c_ltgray, W, 2);
  }
  text_page("The Chronicle of the Islands", c_ltblue, lines);
}

void political_page(Worldmap* world)
{
  History &h = world->history;
  POL_WATERS.assign(WORLDMAP_SIZE * WORLDMAP_SIZE, -1);
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      if (world->get_altitude(x, y) > 0 || fog_tile(world, x, y)) continue;
      int f = h.waters_of(Point(x, y));
      if (!POL_FOG || world->faction_known(f)) POL_WATERS[x * WORLDMAP_SIZE + y] = f;
    }
  }
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  long ch = VIEW_MOVED;
  while (ch == VIEW_MOVED) {
  w.clear();
  if (!PIX_ON) draw_world_overview(w, world, 0, 0, MAP_COLS, MAP_ROWS, true);
  put(w, PANEL_X + 1, 0, c_ltblue, PANEL_W - 2, "Who holds the islands");
  int y = 2;
  std::vector<std::pair<int, unsigned int> > swatch;   // row, map colour
  for (int f = 0; f < h.factions.size() && y < SCREEN_Y - 8; f++) {
    if (h.factions[f].ended != -1 || (POL_FOG && !world->faction_known(f))) {
      continue;
    }
    w.putch(PANEL_X + 1, y, h.factions[f].color, c_black, '#');
    swatch.push_back(std::make_pair(y, h.factions[f].rgb));
    std::vector<std::string> nm = wrap(h.factions[f].name, PANEL_W - 4);
    for (int k = 0; k < nm.size() && y < SCREEN_Y - 8; k++) {
      put(w, PANEL_X + 3, y++, c_ltgray, PANEL_W - 4, nm[k]);
    }
  }
  y++;
  w.putch(PANEL_X + 1, y, c_red, c_black, '#');
  put(w, PANEL_X + 3, y++, c_ltgray, PANEL_W - 4, "the mainland (dead)");
  w.putch(PANEL_X + 1, y, c_dkgray, c_black, '#');
  put(w, PANEL_X + 3, y++, c_ltgray, PANEL_W - 4, "ruins");
  w.putch(PANEL_X + 1, y, c_ltgray, c_black, '#');
  put(w, PANEL_X + 3, y++, c_ltgray, PANEL_W - 4, "wild, never settled");
  if (PIX_ON) put(w, PANEL_X + 1, SCREEN_Y - 2, c_dkgray, PANEL_W - 2, "Arrows: scroll   + -: zoom");
  put(w, PANEL_X + 1, SCREEN_Y - 1, c_dkgray, PANEL_W - 2, "Any other key: back");
  w.refresh();
  if (PIX_ON) {
    draw_world_pixels(world, true, true);
// Snakeskin: the key in the factions' own map colours, over the # marks
    int fw, fh, pw, ph;
    get_font_size(fw, fh);
    unsigned int* px = tiles_buffer(pw, ph);
    for (int i = 0; px && i < swatch.size(); i++) {
      int x0 = (PANEL_X + 1) * fw, y0 = swatch[i].first * fh;
      int sz = std::min(fw, fh) - 2;
      int top = y0 + (fh - sz) / 2;
      for (int yy = top - 1; yy <= top + sz; yy++) {
        for (int xx = x0 - 1; xx <= x0 + sz; xx++) {
          if (xx < 0 || yy < 0 || xx >= pw || yy >= ph) continue;
          bool edge = (yy == top - 1 || yy == top + sz || xx == x0 - 1 || xx == x0 + sz);
          px[yy * pw + xx] = edge ? 0x000000 : swatch[i].second;
        }
      }
    }
    present_screen();
  }
  ch = view_input(world, PANEL_X + 1, SCREEN_Y - 3, PANEL_W - 2);
  }
  POL_WATERS.clear();
}

// ---------------------------------------------------------------------------
// Snakeskin: rename anything before you start - the world, factions,
// settlements, islands, people.  The chronicle is rewritten to match.

void rename_everywhere(History &h, const std::string &from, const std::string &to)
{
  if (from.empty() || from == to) return;
  for (int i = 0; i < h.events.size(); i++) {
    std::string &t = h.events[i].text;
    size_t p = 0;
    while ((p = t.find(from, p)) != std::string::npos) {
      t.replace(p, from.size(), to);
      p += to.size();
    }
  }
}

void rename_screen(Worldmap* world)
{
  History &h = world->history;
  int cat_sel = 0;
  while (true) {
    std::vector<Line> cats;
    cats.push_back(Line("The world itself (" + world->get_name() + ")", c_white));
    cats.push_back(Line("Factions", c_ltblue));
    cats.push_back(Line("Settlements", c_ltgreen));
    cats.push_back(Line("Islands", c_yellow));
    cats.push_back(Line("People", c_ltgray));
    int c = list_menu("RENAME", "Pick what to rename - anything you leave stays as it is",
                      cats, cat_sel);
    if (c < 0) return;
    if (c == 0) {
      std::string n = string_input_popup("New name for the world (blank: keep %s):",
                                         world->get_name().c_str());
      if (!n.empty()) world->set_name(n);
      continue;
    }
// The list for this kind
    std::vector<int> ids;
    std::vector<Line> items;
    if (c == 1) {
      for (int i = 0; i < h.factions.size(); i++) {
        if (h.factions[i].ended != -1) continue;
        ids.push_back(i);
        items.push_back(Line(h.factions[i].name + "  (" +
                             faction_type_name(h.factions[i].type) + ")", h.factions[i].color));
      }
    } else if (c == 2) {
      for (int i = 0; i < h.settlements.size(); i++) {
        ids.push_back(i);
        bool alive = h.settlements[i].state == SETTLEMENT_ALIVE;
        items.push_back(Line(h.settlements[i].name + (alive ? "" : "  (ruins)"),
                             alive ? h.factions[h.settlements[i].faction].color : c_dkgray));
      }
    } else if (c == 3) {
      for (int i = 0; i < h.islands.size(); i++) {
        if (h.islands[i].size < 6 || h.islands[i].name.empty()) continue;
        ids.push_back(i);
        items.push_back(Line(h.islands[i].name, c_yellow));
      }
    } else {
      for (int i = 0; i < h.figures.size(); i++) {
        if (h.figures[i].died != -1) continue;
        ids.push_back(i);
        items.push_back(Line(h.figures[i].full_name(), c_ltgray));
      }
    }
    int sel = 0;
    while (true) {
      int k = list_menu(cats[c].text, "Enter: rename   Esc: back", items, sel);
      if (k < 0) break;
      int id = ids[k];
      std::string old = c == 1 ? h.factions[id].name : c == 2 ? h.settlements[id].name :
                        c == 3 ? h.islands[id].name : h.figures[id].name;
      std::string n = string_input_popup("New name (blank: keep %s):", old.c_str());
      if (n.empty()) continue;
      if (c == 4) {
        std::string old_full = h.figures[id].full_name();
        h.figures[id].name = n;
        rename_everywhere(h, old_full, h.figures[id].full_name());
        rename_everywhere(h, old, n);
        items[k].text = h.figures[id].full_name();
        continue;
      }
      if (c == 1) h.factions[id].name = n;
      if (c == 2) h.settlements[id].name = n;
      if (c == 3) h.islands[id].name = n;
      rename_everywhere(h, old, n);
      items[k].text = n;
    }
  }
}

// ---------------------------------------------------------------------------
// The worldgen screen

Window* gen_win = NULL;
bool gen_skip = false;
int gen_seen = 0;
std::string gen_stage;
std::vector<Line> gen_log;

void collect_events(History &h)
{
  if (gen_seen > h.events.size()) {
    gen_seen = 0;
  }
  for (; gen_seen < h.events.size(); gen_seen++) {
    if (h.events[gen_seen].text.empty()) {
      continue;
    }
    std::vector<std::string> w = wrap(h.events[gen_seen].text, PANEL_W - 4);
    for (int i = 0; i < w.size(); i++) {
      gen_log.push_back(Line((i == 0 ? "" : " ") + w[i], c_ltgray));
    }
  }
  if (gen_log.size() > 200) {
    gen_log.erase(gen_log.begin(), gen_log.end() - 100);
  }
}

void draw_gen_panel(Worldmap* world, int year, bool final)
{
  Window &w = *gen_win;
  History &h = world->history;
  w.clear_area(PANEL_X, 0, SCREEN_X - 1, SCREEN_Y - 1);
  for (int y = 0; y < SCREEN_Y; y++) {
    w.putch(PANEL_X, y, c_dkgray, c_black, LINE_XOXO);
  }
  put(w, PANEL_X + 2, 0, c_ltblue, PANEL_W - 3,
      world->get_name().empty() ? "A NEW WORLD" : world->get_name());

  int alive_f = 0, alive_s = 0, ruins = 0, gangs = 0;
  for (int f = 0; f < h.factions.size(); f++) {
    if (h.factions[f].ended == -1) {
      alive_f++;
      if (h.factions[f].type == FACTION_BANDITS) gangs++;
    }
  }
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state == SETTLEMENT_ALIVE) alive_s++;
    else ruins++;
  }

  if (!final) {
    put(w, PANEL_X + 2, 1, c_yellow, PANEL_W - 3,
        year > 0 ? "Writing history" : gen_stage);
    if (year > 0) {
      put(w, PANEL_X + 2, 2, c_white, PANEL_W - 3, "Year " + num(year) +
          ", " + num(year - h.fall_year) + " after the Fall");
      put(w, PANEL_X + 2, 3, c_ltgray, PANEL_W - 3, num(alive_f) +
          " factions, " + num(alive_s) + " settlements");
    }
    int rows = SCREEN_Y - 6;
    int start = std::max(0, (int)gen_log.size() - rows);
    for (int i = 0; start + i < gen_log.size(); i++) {
      bool newest = (start + i >= (int)gen_log.size() - 3);
      put(w, PANEL_X + 2, 5 + i, newest ? c_white : c_ltgray, PANEL_W - 3,
          gen_log[start + i].text);
    }
    put(w, PANEL_X + 2, SCREEN_Y - 1, c_dkgray, PANEL_W - 3,
        gen_skip ? "Hurrying..." : "Any key: hurry up");
    return;
  }

  int y = 2;
  std::vector<std::string> l;
  l = wrap("The dead took " + h.mainland_city + " in " + num(h.fall_year) +
           ". It is now " + num(h.present_year) + ".", PANEL_W - 3);
  for (int i = 0; i < l.size(); i++) put(w, PANEL_X + 2, y++, c_white,
                                         PANEL_W - 3, l[i]);
  y++;
  put(w, PANEL_X + 2, y++, c_ltgray, PANEL_W - 3, num(alive_f) +
      " factions survive,");
  put(w, PANEL_X + 2, y++, c_ltgray, PANEL_W - 3, num(alive_s) +
      " settlements stand,");
  put(w, PANEL_X + 2, y++, c_ltgray, PANEL_W - 3, num(ruins) +
      " lie in ruins.");
  put(w, PANEL_X + 2, y++, gangs ? c_ltred : c_ltgray, PANEL_W - 3,
      num(gangs) + (gangs == 1 ? " bandit gang" : " bandit gangs") +
      " at large.");
  put(w, PANEL_X + 2, y++, c_dkgray, PANEL_W - 3, num(h.events.size()) +
      " events recorded.");
  y++;

// The key to the map
  y++;
  put(w, PANEL_X + 2, y++, c_ltblue, PANEL_W - 3, "The map");
  w.putch(PANEL_X + 2, y, c_blue, c_black, '#');
  put(w, PANEL_X + 4, y++, c_ltgray, PANEL_W - 5, "home waters, calm");
  w.putch(PANEL_X + 2, y, c_dkgray, c_black, '#');
  put(w, PANEL_X + 4, y++, c_ltgray, PANEL_W - 5,
      "heavy seas - need a sound hull");
  w.putch(PANEL_X + 2, y, c_ltgray, c_black, ':');
  put(w, PANEL_X + 4, y++, c_ltgray, PANEL_W - 5,
      "storm belt - stoutest hulls only");
  w.putch(PANEL_X + 2, y, c_red, c_black, '#');
  put(w, PANEL_X + 4, y++, c_ltgray, PANEL_W - 5, "the dead mainland");
  w.putch(PANEL_X + 2, y, c_ltgray, c_black, '*');
  put(w, PANEL_X + 4, y++, c_ltgray, PANEL_W - 5,
      "settlement (hollow = ruin)");
  w.putch(PANEL_X + 2, y, c_white, c_black, 'o');
  put(w, PANEL_X + 4, y++, c_ltgray, PANEL_W - 5, "where you start");
// The latest history, as much as fits
  y++;
  int last = SCREEN_Y - 11;
  if (y < last - 2) {
    put(w, PANEL_X + 2, y++, c_ltblue, PANEL_W - 3, "Lately");
    std::vector<std::string> recent;
    for (int e = (int)h.events.size() - 1; e >= 0; e--) {
      if (h.events[e].text.empty()) continue;
      std::vector<std::string> wl = wrap(h.events[e].text, PANEL_W - 4);
      if (recent.size() + wl.size() > last - y) break;
      for (int k = (int)wl.size() - 1; k >= 0; k--) {
        recent.insert(recent.begin(), (k == 0 ? "" : " ") + wl[k]);
      }
    }
    for (int k = 0; k < recent.size(); k++) {
      put(w, PANEL_X + 2, y++, c_ltgray, PANEL_W - 3, recent[k]);
    }
  }
  put(w, PANEL_X + 2, SCREEN_Y - 9, c_dkgray, PANEL_W - 3,
      "Seed " + world->params.seed_label() + ", " + world->params.text(WP_SIZE));
  y = SCREEN_Y - 8;
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3,
      GEN_KEEP ? "Enter  keep this world" : "Enter  choose where you start");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "a      advance 10 years");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "r      reroll");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "l      read the legends");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "p      political map");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "n      rename anything");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "Esc    back to the settings");
  if (PIX_ON) {
    put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "arrows scroll the map, + - zoom");
  }
}

void gen_progress(Worldmap* world, std::string stage, int year)
{
  if (!gen_win) {
    return;
  }
  if (!stage.empty()) {
    gen_stage = stage;
    gen_log.push_back(Line(stage + "...", c_dkgray));
  }
  collect_events(world->history);
// When hurrying, only redraw every ten years
  if (gen_skip && year > 0 && (year - world->history.fall_year) % 10 != 0) {
    return;
  }
  if (!PIX_ON) {
    draw_world_overview(*gen_win, world, 0, 0, MAP_COLS, MAP_ROWS, false);
  }
  draw_gen_panel(world, year, false);
  gen_win->refresh();
  if (PIX_ON) {
    draw_world_pixels(world, false, false);
    present_screen();
  }
  int delay = gen_skip ? 1 : (year > 0 ? 70 : 350);
  timeout(delay);
  long ch = getch();
  timeout(-1);
  if (ch != ERR) {
    gen_skip = true;
  }
}

// ---------------------------------------------------------------------------
// The world in pixels: the land shaded by height and lit from the north-west,
// its terrain showing through, shallows round every coast; then history on
// top - each living faction's islands washed in its colour, ruined islands
// greyed, the dead mainland reddened, and every settlement a dot (hollow
// once it's a ruin).  final: the world is finished (rough water shows).
// political: the faction wash is stronger.

const int NC_RGB[17][3] = {
  {0, 0, 0}, {192, 192, 192}, {192, 0, 0}, {0, 160, 0}, {0, 0, 200},
  {0, 160, 160}, {180, 0, 180}, {150, 90, 20}, {96, 96, 96},
  {255, 255, 255}, {255, 80, 80}, {80, 255, 80}, {90, 140, 255},
  {90, 255, 255}, {255, 140, 200}, {255, 255, 80}, {0, 0, 0},
};

inline unsigned int pix_rgb(int r, int g, int b)
{
  r = std::max(0, std::min(255, r));
  g = std::max(0, std::min(255, g));
  b = std::max(0, std::min(255, b));
  return (r << 16) | (g << 8) | b;
}

// Zoomed in: the names of the settlements, and closer still of the islands
// too, wherever there's room for them
void draw_view_names(Worldmap* world, int R)
{
  History &h = world->history;
  int fw, fh;
  get_font_size(fw, fh);
  struct Name { std::string s; int x, y; unsigned int rgb; };
  std::vector<Name> names;
  for (int pass = 0; pass < 2; pass++) {             // the living first
    for (int k = 0; k < h.settlements.size(); k++) {
      Hist_settlement &st = h.settlements[k];
      bool alive = st.state == SETTLEMENT_ALIVE;
      if (alive != (pass == 0) || (!alive && VIEW.zoom < 4) || fog_place(world, k)) continue;
      Name n = { st.name, VIEW.pixel_x(st.pos.x), VIEW.pixel_y(st.pos.y) - R - fh - 1,
                 alive ? 0xFFFFFFu : 0xA0A0A0u };
      if (VIEW.on_map(n.x, n.y + R + fh + 1)) names.push_back(n);
    }
  }
  if (VIEW.zoom >= 4) {
    for (int k = 0; k < h.islands.size(); k++) {
      Hist_island &isl = h.islands[k];
      if (isl.name.empty() || isl.size < 6 || isl.id == world->get_mainland_id() ||
          fog_tile(world, isl.center.x, isl.center.y)) continue;
      Name n = { isl.name, VIEW.pixel_x(isl.center.x), VIEW.pixel_y(isl.center.y) - fh / 2, 0xF0E0A0u };
      if (VIEW.on_map(n.x, n.y)) names.push_back(n);
    }
  }
  std::vector<Name> put_down;
  for (int k = 0; k < names.size(); k++) {
    Name n = names[k];
    int w = n.s.size() * fw;
    n.x = std::max(PIX_OX + 2, std::min(PIX_OX + PIX_SIZE - w - 2, n.x - w / 2));
    n.y = std::max(PIX_OY + 1, std::min(PIX_OY + PIX_SIZE - fh - 1, n.y));
    bool room = true;
    for (int i = 0; i < put_down.size() && room; i++) {
      Name &o = put_down[i];
      room = n.x > o.x + (int)o.s.size() * fw + 4 || o.x > n.x + w + 4 || abs(n.y - o.y) >= fh;
    }
    if (!room) continue;
    put_down.push_back(n);
    tiles_text(n.x, n.y, n.s.c_str(), n.rgb, true);
  }
}

void draw_world_pixels(Worldmap* world, bool political, bool final)
{
  int pw, ph;
  unsigned int* px = tiles_buffer(pw, ph);
  if (!px) return;
  const int W = WORLDMAP_SIZE, M = PIX_SIZE;
  std::vector<unsigned int> tile_col(W * W, 0);
  const int vx0 = VIEW.tile_x(PIX_OX), vx1 = VIEW.tile_x(PIX_OX + M - 1),
            vy0 = VIEW.tile_y(PIX_OY), vy1 = VIEW.tile_y(PIX_OY + M - 1);
  History &h = world->history;
// Each island's wash: -1 none, else an RGB plus strength
  std::map<int, int> wash_rgb, wash_a;
  if (!h.islands.empty()) {
    std::vector<int> ids = world->get_island_ids();
    for (int k = 0; k < ids.size(); k++) {
      int id = ids[k];
      int c = -1, a = 0;
      switch (h.island_state(id)) {
        case ISLAND_MAINLAND: c = pix_rgb(150, 30, 25); a = 70; break;
        case ISLAND_RUINS:    c = pix_rgb(70, 70, 70);  a = 120; break;
        case ISLAND_WILD:     break;
        default: {
          Hist_island* hi = h.get_island(id);
          if (hi && hi->settlement >= 0 && hi->settlement < h.settlements.size() &&
              (hi->second != -1 || !fog_place(world, hi->settlement))) {
            int f = h.settlements[hi->settlement].faction;
            if (f >= 0 && f < h.factions.size()) {
              unsigned int q = h.factions[f].rgb;
              c = pix_rgb((q >> 16) & 255, (q >> 8) & 255, q & 255);
              a = political ? 150 : 95;
            }
          }
        }
      }
      if (c != -1) {
        wash_rgb[id] = c;
        wash_a[id] = a;
      }
    }
  }
  for (int x = vx0; x <= vx1; x++) {
    for (int y = vy0; y <= vy1; y++) {
      int alt = world->get_altitude(x, y);
      if (fog_tile(world, x, y)) continue;                    // off your chart: black
      unsigned int base = POL_FOG ? chart_pixel(world, x, y) : world_pixel(world, x, y, final);
      int r = (base >> 16) & 255, g = (base >> 8) & 255, b = base & 255;
      if (alt > 0) {
// History's mark on it
        int id = world->get_island_id(x, y);
        std::map<int, int>::iterator it = wash_rgb.find(id);
        if (it != wash_rgb.end()) {
          int c = it->second, a = wash_a[id];
// A shared island: each part washed in its nearest settlement's colours
          Hist_island* hi = h.get_island(id);
          if (hi && hi->second != -1) {
            int s = h.settlement_near(id, Point(x, y));
            int f = (s >= 0) ? h.settlements[s].faction : -1;
            if (s >= 0 && fog_place(world, s)) {
              tile_col[x * W + y] = base;
              continue;
            }
            if (f >= 0 && f < h.factions.size()) {
              unsigned int q = h.factions[f].rgb;
              c = pix_rgb((q >> 16) & 255, (q >> 8) & 255, q & 255);
            }
          }
          if (c == pix_rgb(70, 70, 70)) {        // ruins: drain the colour
            int grey = (r + g + b) / 3;
            r = (r * (255 - a) + grey * a) / 255 * 3 / 4;
            g = (g * (255 - a) + grey * a) / 255 * 3 / 4;
            b = (b * (255 - a) + grey * a) / 255 * 3 / 4;
          } else {
            r = (r * (255 - a) + ((c >> 16) & 255) * a) / 255;
            g = (g * (255 - a) + ((c >> 8) & 255) * a) / 255;
            b = (b * (255 - a) + (c & 255) * a) / 255;
          }
        }
      } else if (political && !POL_WATERS.empty() && POL_WATERS[x * W + y] >= 0) {
// Whose waters: a thin wash of their colour, and a line where they end
        int f = POL_WATERS[x * W + y];
        bool edge = false;
        const int nx[] = { 1, -1, 0, 0 }, ny[] = { 0, 0, 1, -1 };
        for (int k = 0; k < 4 && !edge; k++) {
          int ax = x + nx[k], ay = y + ny[k];
          edge = ax >= 0 && ay >= 0 && ax < W && ay < W && world->get_altitude(ax, ay) <= 0 &&
                 !fog_tile(world, ax, ay) && POL_WATERS[ax * W + ay] != f;
        }
        unsigned int q = h.factions[f].rgb;
        int a = edge ? 130 : 42;
        r = (r * (255 - a) + ((q >> 16) & 255) * a) / 255;
        g = (g * (255 - a) + ((q >> 8) & 255) * a) / 255;
        b = (b * (255 - a) + (q & 255) * a) / 255;
      }
      tile_col[x * W + y] = pix_rgb(r, g, b);
    }
  }
  std::vector<int> col_tile(M);
  for (int xx = 0; xx < M; xx++) col_tile[xx] = VIEW.tile_x(PIX_OX + xx) * W;
  for (int yy = 0; yy < M; yy++) {
    int py = PIX_OY + yy;
    if (py < 0 || py >= ph) continue;
    unsigned int* row = px + py * pw;
    int ty = VIEW.tile_y(py);
    for (int xx = 0; xx < M; xx++) {
      int pxx = PIX_OX + xx;
      if (pxx >= 0 && pxx < pw) row[pxx] = tile_col[col_tile[xx] + ty];
    }
  }
// Settlements: ruins first, so the living draw on top
  int R = std::max(2, M / W + 1) + (VIEW.zoom > 1 ? VIEW.zoom / 2 : 0);
  for (int pass = 0; pass < 2; pass++) {
    for (int k = 0; k < h.settlements.size(); k++) {
      Hist_settlement &st = h.settlements[k];
      bool alive = (st.state == SETTLEMENT_ALIVE);
      if (alive != (pass == 1) || fog_place(world, k)) continue;
      int cx = VIEW.pixel_x(st.pos.x), cy = VIEW.pixel_y(st.pos.y);
      unsigned int fill = pix_rgb(90, 90, 90);
      if (alive && st.faction >= 0 && st.faction < h.factions.size()) {
        unsigned int q = h.factions[st.faction].rgb;
        fill = pix_rgb((q >> 16) & 255, (q >> 8) & 255, q & 255);
      }
      for (int dy = -R - 1; dy <= R + 1; dy++) {
        for (int dx = -R - 1; dx <= R + 1; dx++) {
          int X = cx + dx, Y = cy + dy;
          if (X < 0 || Y < 0 || X >= pw || Y >= ph || !VIEW.on_map(X, Y)) continue;
          bool edge = (abs(dx) == R + 1 || abs(dy) == R + 1);
          bool inner = (abs(dx) < R && abs(dy) < R);
          if (edge) px[Y * pw + X] = 0x000000;
          else if (alive || !inner) px[Y * pw + X] = fill;
        }
      }
    }
  }
// Where you start: a white ring round the starting settlement
  int ring_s = (PICK_RING >= 0) ? PICK_RING : world->start_settlement;
  if (final && ring_s >= 0 && ring_s < h.settlements.size() && !fog_place(world, ring_s)) {
    for (int k = ring_s; k == ring_s; k++) {
      Hist_settlement &st = h.settlements[k];
      if (st.state != SETTLEMENT_ALIVE && PICK_RING < 0) continue;   // castaways: picker only
      int cx = VIEW.pixel_x(st.pos.x), cy = VIEW.pixel_y(st.pos.y);
      int rr = R + 5;
      for (int a = 0; a < 360; a += 2) {
        int X = cx + (int)(rr * cos(a * 3.14159f / 180)),
            Y = cy + (int)(rr * sin(a * 3.14159f / 180));
        if (X >= 0 && Y >= 0 && X < pw && Y < ph && VIEW.on_map(X, Y)) px[Y * pw + X] = 0xFFFFFF;
      }
      break;
    }
  }
  if (VIEW.zoom > 1 && final) draw_view_names(world, R);
}

// What's at a pixel of the map, in a few words
std::string view_place(Worldmap* world, int px, int py)
{
  if (!VIEW.on_map(px, py)) return "";
  int x = VIEW.tile_x(px), y = VIEW.tile_y(py);
  History &h = world->history;
  if (fog_tile(world, x, y)) return "Uncharted";
  int best = -1, best_d = (VIEW.zoom >= 4 ? 2 : 4);
  for (int s = 0; s < h.settlements.size(); s++) {
    if (fog_place(world, s)) continue;
    int d = rl_dist(h.settlements[s].pos, Point(x, y));
    if (d < best_d || (d == best_d && best >= 0 && h.settlements[s].state == SETTLEMENT_ALIVE)) {
      best = s;
      best_d = d;
    }
  }
  if (best >= 0) {
    Hist_settlement &st = h.settlements[best];
    if (st.state != SETTLEMENT_ALIVE) return "The ruins of " + st.name;
    return st.name + ", " + h.factions[st.faction].name;
  }
  if (world->get_altitude(x, y) > 0) {
    int id = world->get_island_id(x, y);
    if (id == world->get_mainland_id()) return "The dead mainland";
    Hist_island* isl = h.get_island(id);
    World_terrain* t = world->get_tile(x, y)->terrain;
    std::string s = isl && !isl->name.empty() ? isl->name : "A nameless islet";
    return t ? s + ", " + t->get_name() : s;
  }
  if (!POL_WATERS.empty() && POL_WATERS[x * WORLDMAP_SIZE + y] >= 0) {
    return "The waters of " + h.factions[POL_WATERS[x * WORLDMAP_SIZE + y]].name;
  }
  int r = world->roughness(x, y);
  return r >= 2 ? "The storm belt" : r == 1 ? "Heavy seas" : "Calm water";
}

// A key on a screen with the map: moves of the map come back as VIEW_MOVED,
// and what's under the pointer is told in the row given.
long view_input(Worldmap* world, int col, int row, int width)
{
  Window info(col, row, width, 1);
  std::string told;
  mouse_events(true);
  long ret;
  while (true) {
    long ch = input();
    if (ch == KEY_MOUSE_MOVE || ch == KEY_MOUSE_CLICK || ch == KEY_MOUSE_WHEEL_UP ||
        ch == KEY_MOUSE_WHEEL_DOWN) {
      if (view_mouse(ch)) { ret = VIEW_MOVED; break; }
      int mx, my;
      std::string s = mouse_pixel(mx, my) ? view_place(world, mx, my) : "";
      if (s != told) {
        info.clear();
        put(info, 0, 0, c_white, width, s);
        info.refresh();
        told = s;
      }
      continue;
    }
    ret = view_key(ch, true) ? VIEW_MOVED : ch;
    break;
  }
  mouse_events(false);
  return ret;
}

} // namespace

// ---------------------------------------------------------------------------

void draw_world_overview(Window &w, Worldmap* world, int ox, int oy,
                         int cols, int rows, bool political)
{
  const int W = WORLDMAP_SIZE;
  History &h = world->history;
// Settlement markers per cell: living beats ruined
  std::vector<int> mark(cols * rows, -1);
  for (int s = 0; s < h.settlements.size(); s++) {
    if (fog_place(world, s)) continue;
    int cx = h.settlements[s].pos.x * cols / W,
        cy = h.settlements[s].pos.y * rows / W;
    if (cx < 0 || cx >= cols || cy < 0 || cy >= rows) {
      continue;
    }
    int &m = mark[cx * rows + cy];
    if (m == -1 || h.settlements[s].state == SETTLEMENT_ALIVE) {
      m = s;
    }
  }

  for (int cx = 0; cx < cols; cx++) {
    for (int cy = 0; cy < rows; cy++) {
      int x0 = cx * W / cols, x1 = (cx + 1) * W / cols;
      int y0 = cy * W / rows, y1 = (cy + 1) * W / rows;
      int land = 0, total = 0, alt_sum = 0, depth_sum = 0, sea = 0, coast = 0;
      World_terrain* ter[8];
      int ter_count[8], nter = 0;
      int isl[4], isl_count[4], nisl = 0;
      if (fog_tile(world, (x0 + x1) / 2, (y0 + y1) / 2)) continue;
      for (int x = x0; x < x1; x++) {
        for (int y = y0; y < y1; y++) {
          total++;
          int alt = world->get_altitude(x, y);
          if (alt <= 0) {
            sea++;
            depth_sum += alt;
            continue;
          }
          land++;
          alt_sum += alt;
          World_terrain* t = world->get_tile(x, y)->terrain;
// Coasts are drawn as their island's inland terrain, if it has any
          if (t && (t->name == "beach" || t->name == "salt marsh" ||
                    t->name == "mangrove" || t->name == "beach_shipwreck")) {
            coast++;
            t = NULL;
          }
          if (t) {
            int k = 0;
            while (k < nter && ter[k] != t) k++;
            if (k == nter && nter < 8) {
              ter[nter] = t;
              ter_count[nter++] = 0;
            }
            if (k < nter) ter_count[k]++;
          }
          int id = world->get_island_id(x, y);
          int k = 0;
          while (k < nisl && isl[k] != id) k++;
          if (k == nisl && nisl < 4) {
            isl[nisl] = id;
            isl_count[nisl++] = 0;
          }
          if (k < nisl) isl_count[k]++;
        }
      }
      glyph g('~', c_blue, c_black);
      if (land > 0) {
        if (land * 100 < total * 12) {
          // a sliver of coast or a rock: leave it as sea
        } else if (land * 100 < total * 35) {
          g = glyph('.', c_yellow, c_black);     // small island or coast
        } else if (nter > 0) {
          int best = 0;
          for (int k = 1; k < nter; k++) {
            if (ter_count[k] > ter_count[best]) best = k;
          }
          g = ter[best]->sym;
          g.bg = c_black;
          if (ter[best]->has_flag(WTF_LINE_DRAWING)) {
            g.symbol = '+';
          }
        } else if (coast > 0) {                  // all coast
          g = glyph('.', c_yellow, c_black);
        } else {                                 // terrain not decided yet
          int a = alt_sum / land;
          g = (a > 600 ? glyph('^', c_white, c_black) :
               a > 300 ? glyph('^', c_brown, c_black) :
                         glyph('.', c_green, c_black));
        }
        if (political && g.symbol != '~') {
          int best = 0;
          for (int k = 1; k < nisl; k++) {
            if (isl_count[k] > isl_count[best]) best = k;
          }
          int id = (nisl > 0 ? isl[best] : -1);
          switch (h.islands.empty() ? ISLAND_WILD : h.island_state(id)) {
            case ISLAND_MAINLAND: g.fg = c_red; break;
            case ISLAND_RUINS:    g.fg = c_dkgray; break;
            case ISLAND_WILD:     g.fg = c_ltgray; break;
            default: {
              Hist_island* hi = h.get_island(id);
              if (fog_place(world, hi->settlement)) break;
              g.fg = h.factions[h.settlements[hi->settlement].faction].color;
              g.symbol = '#';
            }
          }
        }
      }
      int m = mark[cx * rows + cy];
      if (m != -1) {
        Hist_settlement &s = h.settlements[m];
        g = glyph('*', s.state == SETTLEMENT_ALIVE ?
                       h.factions[s.faction].color : c_dkgray, c_black);
      }
      w.putglyph(ox + cx, oy + cy, g);
    }
  }
}

// Snakeskin: the settings a world is made with: its name, the kind of world
// (presets), the seed, then the sliders in two columns, the one picked
// explained at the foot.  A blank name or seed is rolled.  False if the player
// backs out.
bool world_settings_screen(Worldmap* world)
{
  World_params &p = world->params;
  std::string name = world->get_name(), problem;
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  const int ROW_NAME = 0, ROW_PRESET = 1, ROW_SEED = 2, ROW_FIRST = 3,
            ROWS = ROW_FIRST + WP_MAX, HALF = (WP_MAX + 1) / 2;
  const int COLW = (SCREEN_X - 4) / 2, BAR = COLW - 22;
  int sel = ROW_PRESET, who = 0;       // who: 0 a random handful, then WORLD_PEOPLES
  while (true) {
    int preset = -1;
    for (int i = 0; i < NUM_WORLD_PRESETS; i++) {
      if (p.same_settings(world_preset(i).p)) preset = i;
    }
    w.clear();
    w.outline();
    put(w, SCREEN_X / 2 - 8, 0, c_white, 17, "< Create World >");

    const char* heads[ROW_FIRST] = { "World name:", "Kind of world:", "Seed:" };
    for (int r = 0; r < ROW_FIRST; r++) {
      bool on = (r == sel);
      std::string v = (r == ROW_NAME) ? name :
                      (r == ROW_PRESET) ? (preset < 0 ? "Custom" : world_preset(preset).name) :
                      p.seed_label();
      nc_color fg = (r == ROW_NAME) ? c_magenta : c_ltgray;
      if (v.empty() && !on) {
        v = "random";
        fg = c_dkgray;
      }
      if (on) v = (r == ROW_PRESET) ? "< " + v + " >" : v + "_";
      put(w, 4, 2 + r, on ? c_white : c_ltgray, 15, heads[r]);
      w.putstr_n(20, 2 + r, on ? c_white : fg, on ? c_blue : c_black, 30, "%s", v.c_str());
    }

    for (int k = 0; k < WP_MAX; k++) {
      const World_param_def &d = WORLD_PARAM_DEFS[k];
      bool on = (sel == ROW_FIRST + k);
      nc_color bg = on ? c_blue : c_black;
      int x = 4 + (k / HALF) * COLW, y = 6 + (k % HALF) * 3;
      int at = (p[k] - d.lo) * (BAR - 1) / (d.hi - d.lo),
          normal = (d.normal - d.lo) * (BAR - 1) / (d.hi - d.lo);
      put(w, x, y, on ? c_white : c_ltgray, COLW - 2, d.name);
      if (k == WP_PEOPLES) {               // not a slider: who's in, who's out
        int px = x, py = y + 1;
        for (int i = 0; i <= NUM_WORLD_PEOPLES; i++) {
          std::string s = i == 0 ? "random" : WORLD_PEOPLES[i - 1].name;
          bool in = i == 0 ? p[k] == 0 : (p[k] & (1 << WORLD_PEOPLES[i - 1].type)) != 0;
          if (px + (int)s.size() > x + COLW - 2) { px = x; py++; }
          w.putstr_n(px, py, in ? c_yellow : c_dkgray, on && who == i ? c_blue : c_black, s.size(),
                     "%s", s.c_str());
          px += s.size() + 1;
        }
        continue;
      }
      for (int i = 0; i < BAR; i++) {
        w.putch(x + i, y + 1, on ? c_white : c_ltgray, bg, i == normal ? '+' : '-');
      }
      if (at > 0)       w.putch(x + at - 1, y + 1, c_yellow, bg, '<');
      w.putch(x + at, y + 1, c_yellow, bg, '|');
      if (at < BAR - 1) w.putch(x + at + 1, y + 1, c_yellow, bg, '>');
      if (on) {
        w.putch(x - 2, y + 1, c_yellow, c_blue, '<');
        w.putch(x - 1, y + 1, c_yellow, c_blue, ' ');
        w.putch(x + BAR, y + 1, c_yellow, c_blue, ' ');
        w.putch(x + BAR + 1, y + 1, c_yellow, c_blue, '>');
      }
      std::string v = p.text(k);
      put(w, x + BAR + 3, y + 1, p[k] == d.normal ? c_ltgray : c_white, 17, v);
    }

    const char* keys = "fra";
    const char* words[3] = { "Finish", "Reset", "Randomize" };
    int x = SCREEN_X / 2 - 27;
    const int by = 6 + HALF * 3 + 1;
    for (int i = 0; i < 3; i++) {
      w.putstr(x, by, c_yellow, c_black, "[ ][");
      w.putch(x + 1, by, c_ltgreen, c_black, keys[i]);
      w.putstr(x + 5, by, c_white, c_black, words[i]);
      w.putch(x + 6 + std::string(words[i]).size(), by, c_yellow, c_black, ']');
      x += 20;
    }

    for (int i = 1; i < SCREEN_X - 1; i++) w.putch(i, by + 1, c_dkgray, c_black, LINE_OXOX);
    std::string about, usual;
    if (sel == ROW_NAME) {
      about = "What this world is called. Left blank, it names itself.";
    } else if (sel == ROW_PRESET) {
      about = preset < 0 ? "Your own mix." : world_preset(preset).about;
    } else if (sel == ROW_SEED) {
      about = "Letters, numbers or both. The same seed and settings make the same world. Left blank, it's rolled.";
    } else {
      World_params n = p;
      int k = sel - ROW_FIRST;
      n.set(k, WORLD_PARAM_DEFS[k].normal);
      about = WORLD_PARAM_DEFS[k].about;
      if (n.text(k) != "normal") usual = "Normally " + n.text(k);
    }
    std::vector<std::string> al = wrap(about, SCREEN_X - 8);
    for (int i = 0; i < al.size() && i < 2; i++) put(w, 4, by + 2 + i, c_ltgray, SCREEN_X - 6, al[i]);
    put(w, 4, by + 4, c_dkgray, SCREEN_X - 6, usual);
    if (!problem.empty()) put(w, 4, by + 5, c_ltred, SCREEN_X - 6, problem);
    put(w, 4, SCREEN_Y - 3, c_dkgray, SCREEN_X - 6,
        sel == ROW_NAME ? "Type a name   Up/Down: choose   Enter: finish   Esc: back" :
        sel == ROW_SEED ? "Type letters or numbers   Up/Down: choose   Enter: finish   Esc: back" :
        sel == ROW_FIRST + WP_PEOPLES ?
        "Up/Down: choose   Left/Right: which people   Space: in or out   Enter: finish   Esc: back" :
        "Up/Down: choose   Left/Right: change   Tab: other side   Enter: finish   Esc: back");
    w.refresh();

    long ch = input();
    problem = "";
    if (sel == ROW_NAME) {
      if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
        if (!name.empty()) name.erase(name.size() - 1);
        continue;
      }
      if (((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
           ch == '-' || ch == '\'' || (ch == ' ' && !name.empty()))) {
        if (name.size() < 24) name += (char)ch;      // only what a folder name can hold
        continue;
      }
    } else if (sel == ROW_SEED) {
      if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) {
        if (p.seed_label().size() < SEED_LETTERS) p.set_seed(p.seed_label() + (char)ch);
        continue;
      }
      if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
        std::string s = p.seed_label();
        if (!s.empty()) p.set_seed(s.substr(0, s.size() - 1));
        continue;
      }
    }
    int step = 0;
    if (ch == KEY_ESC) {
      return false;
    } else if (ch == '\n' || ch == 'f' || ch == 'F') {
      while (!name.empty() && name[name.size() - 1] == ' ') name.erase(name.size() - 1);
      if (!name.empty()) problem = world_name_problem(name);
      if (problem.empty()) {
        world->set_name(name);
        return true;
      }
      sel = ROW_NAME;
    } else if (ch == 'r' || ch == 'R') {
      p = World_params();
    } else if (ch == 'a' || ch == 'A') {
      p.randomize();
    } else if (ch == KEY_DOWN || ch == 'j' || ch == '2') {
      sel = (sel + 1) % ROWS;
    } else if (ch == KEY_UP || ch == 'k' || ch == '8') {
      sel = (sel + ROWS - 1) % ROWS;
    } else if (ch == '\t') {
      sel = (sel < ROW_FIRST) ? ROW_FIRST : ROW_FIRST + (sel - ROW_FIRST + HALF) % WP_MAX;
    } else if (ch == KEY_LEFT || ch == 'h' || ch == '4') {
      step = -1;
    } else if (ch == KEY_RIGHT || ch == 'l' || ch == '6') {
      step = 1;
    }
    if (sel == ROW_FIRST + WP_PEOPLES) {
      who = (who + step + NUM_WORLD_PEOPLES + 1) % (NUM_WORLD_PEOPLES + 1);
      if (ch == ' ') {                     // settlers' bit: picked by hand, even if it's nobody else
        int v = p[WP_PEOPLES];
        p.set(WP_PEOPLES, who == 0 ? (v ? 0 : 1 << FACTION_SETTLERS) :
              (v | (1 << FACTION_SETTLERS)) ^ (1 << WORLD_PEOPLES[who - 1].type));
      }
      continue;
    }
    if (step && sel == ROW_PRESET) {
      std::string seed = p.seed_label();
      p = world_preset(preset < 0 ? 0 : (preset + step + NUM_WORLD_PRESETS) %
                                        NUM_WORLD_PRESETS).p;
      p.set_seed(seed);
    } else if (step && sel >= ROW_FIRST) {
      int k = sel - ROW_FIRST;
      p.set(k, p[k] + step * WORLD_PARAM_DEFS[k].step);
    }
  }
}

bool worldgen_screen(Worldmap* world, bool pick_start)
{
// Snakeskin: the settings first; they start as they were left last time
  world->params = NEW_WORLD;
  if (!world_settings_screen(world)) return false;
  GEN_KEEP = !pick_start;
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  gen_win = &w;
  while (true) {
    NEW_WORLD = world->params;
    NEW_WORLD.set_seed("");
    VIEW.reset();
    gen_skip = false;
    gen_seen = 0;
    gen_log.clear();
    gen_stage = "";
    w.clear();
    WORLDGEN_PROGRESS = gen_progress;
    world->generate();
    WORLDGEN_PROGRESS = NULL;
    collect_events(world->history);

    bool reroll = false;
    while (!reroll) {
      w.clear();
      if (!PIX_ON) draw_world_overview(w, world, 0, 0, MAP_COLS, MAP_ROWS, false);
      draw_gen_panel(world, world->history.present_year, true);
      w.refresh();
      if (PIX_ON) {
        draw_world_pixels(world, false, true);
        present_screen();
      }
      long ch = view_input(world, PANEL_X + 2, SCREEN_Y - 10, PANEL_W - 3);
      if (ch == VIEW_MOVED) continue;
      if (ch == '\n') {
        if (!pick_start || start_picker(world)) {
          gen_win = NULL;
          GEN_KEEP = false;
          return true;
        }
      } else if (ch == KEY_ESC) {
// Back to the settings, this world's seed among them: the same world again
// with something changed, or a new one with the seed rubbed out
        gen_win = NULL;
        if (!world_settings_screen(world)) {
          GEN_KEEP = false;
          return false;
        }
        gen_win = &w;
        reroll = true;
      } else if (ch == 'r' || ch == 'R') {
        world->params.set_seed("");
        reroll = true;
      } else if (ch == 'l' || ch == 'L') {
        legends_browser(world);
      } else if (ch == 'p' || ch == 'P') {
        political_page(world);
      } else if (ch == 'n' || ch == 'N') {
        rename_screen(world);
      } else if (ch == 'a' || ch == 'A') {   // let history run on
        gen_skip = false;
        WORLDGEN_PROGRESS = gen_progress;
        world->advance_history(10);
        WORLDGEN_PROGRESS = NULL;
        collect_events(world->history);
      }
    }
  }
}


// ---------------------------------------------------------------------------
// Where you start: any living settlement.  The map shows the calm, heavy and
// storm waters as they'd lie round each choice.  Then your role there.

namespace {

std::string skill_list(const Start_role &r)
{
  std::string s;
  for (int k = 0; k < 4; k++) {
    if (r.skill[k] == SKILL_NULL) continue;
    if (!s.empty()) s += ", ";
    s += skill_type_user_name(r.skill[k]) + " " + num(r.level[k]);
  }
  return s;
}

std::string kit_list(const Start_role &r)
{
  std::string s;
  for (int k = 0; k < 6 && r.items[k]; k++) {
    if (!s.empty()) s += ", ";
    std::string n = r.items[k];
    if (!n.empty() && n[0] == '^') n = n.substr(1);     // carried, not worn
// Snakeskin: rounds that come in bundles show how many you get ("2 wood arrow" = 20)
    size_t sp = n.find(' ');
    int cnt = (sp != std::string::npos && sp > 0 && isdigit((unsigned char)n[0]) &&
               n.find('.') > sp) ? atoi(n.c_str()) : 0;
    Item_type* t = cnt ? ITEM_TYPES.lookup_name(n.substr(sp + 1)) : NULL;
    if (t && t->get_class() == ITEM_CLASS_AMMO) {
      Item it(t);
      it.prep_for_generation();
      if (it.charges > 1) n = num(cnt * it.charges) + " " + t->get_name() + "s";
    }
    s += n;
  }
  return s.empty() ? "nothing extra" : s;
}

// Hair, beard, eyes, skin, with the figure beside them
void looks_screen()
{
  Looks &l = START_CHOICE.looks;
  static const char* LABEL[LOOK_MAX] = { "Hair", "Hair color", "Beard", "Eyes", "Skin" };
  Looks was = l;
  bool was_male = START_CHOICE.male;
  int sel = 0;
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  while (true) {
    w.clear();
    put(w, 2, 1, c_ltblue, 60, "YOUR LOOKS");
    for (int i = 0; i < LOOK_MAX; i++) {
      bool on = i != LOOK_BEARD || START_CHOICE.male;
      std::string line = std::string(LABEL[i]) + ":";
      line.resize(13, ' ');
      line += on ? std::string("< ") + looks_name(i, l.part(i)) + " >" : std::string("-");
      if (i == sel) w.putstr_n(2, 4 + i * 2, c_black, c_ltgray, 32, "%-32s", line.c_str());
      else put(w, 2, 4 + i * 2, on ? c_white : c_dkgray, 32, line);
    }
    put(w, 2, SCREEN_Y - 1, c_dkgray, SCREEN_X - 4,
        "up/down: pick   left/right: change   r: surprise me   s: sex   Enter: done   Esc: as it was");
    w.refresh();
    int fw, fh;
    get_font_size(fw, fh);
    int size = std::max(24, std::min(9 * fh, (SCREEN_X - 42) * fw) / 24 * 24);   // the rows' own height
    int px = 40 * fw, py = 3 * fh;
    tiles_fill(px, py, size, size, 0x2A3226);
    draw_look_body(l, START_CHOICE.male, px, py, size, size, true);
    draw_look_hair(l, START_CHOICE.male, px, py, size, size, false);
    long ch = input();
    int step = 0;
    if (ch == KEY_ESC) {
      l = was;
      START_CHOICE.male = was_male;
      return;
    } else if (ch == '\n' || ch == '\r') {
      return;
    } else if (ch == KEY_DOWN || ch == 'j') {
      sel = (sel + 1) % LOOK_MAX;
    } else if (ch == KEY_UP || ch == 'k') {
      sel = (sel + LOOK_MAX - 1) % LOOK_MAX;
    } else if (ch == KEY_RIGHT || ch == 'l' || ch == ' ') {
      step = 1;
    } else if (ch == KEY_LEFT || ch == 'h') {
      step = -1;
    } else if (ch == 'r' || ch == 'R') {
      l.randomize(START_CHOICE.male);
    } else if (ch == 's' || ch == 'S') {
      START_CHOICE.male = !START_CHOICE.male;
    }
    if (step != 0 && (sel != LOOK_BEARD || START_CHOICE.male)) {
      int n = looks_count(sel);
      l.part(sel) = (l.part(sel) + step + n) % n;
    }
  }
}

bool role_screen(Worldmap* world, int s)
{
  History &h = world->history;
  Hist_settlement &st = h.settlements[s];
  Hist_faction &fac = h.factions[st.faction];
  bool castaway = (st.state != SETTLEMENT_ALIVE);
  int kind = castaway ? -1 : (int)fac.type;
  int count = 0;
  const Start_role* roles = start_roles(kind, count);
  int sel = 0;
  static bool name_rolled = false;      // a name we picked, not one typed in
  if (START_CHOICE.name.empty()) {
    START_CHOICE.male = one_in(2);
    START_CHOICE.name = h.random_person_name(START_CHOICE.male);
    name_rolled = true;
  }
  if (!START_CHOICE.looks.set) START_CHOICE.looks.randomize(START_CHOICE.male);
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  while (true) {
    w.clear();
    int x = 2, W = SCREEN_X - 4, y = 1;
    if (castaway) {
      put(w, x, y++, c_ltblue, W, "CAST AWAY");
      put(w, x, y++, c_ltgray, W, "The ruins of " + st.name + " on " + h.islands[st.island].name);
    } else {
      put(w, x, y++, c_ltblue, W, "YOUR PLACE IN " + fac.name);
      put(w, x, y++, c_ltgray, W, st.name + " on " + h.islands[st.island].name +
          ", " + faction_type_name(fac.type));
    }
    y++;
    std::vector<std::string> bl = wrap(start_blurb(kind), W);
    for (int i = 0; i < bl.size(); i++) put(w, x, y++, c_white, W, bl[i]);
    y++;
    for (int i = 0; i < count; i++) {
      std::string line = std::string(1, 'a' + i) + ") " + roles[i].name;
      if (i == sel) {
        w.putstr_n(x, y, c_black, c_ltgray, 24, "%s", line.c_str());
      } else {
        put(w, x, y, c_white, 24, line);
      }
      put(w, x + 26, y, c_ltgray, W - 26, roles[i].line);
      y++;
    }
    y++;
    const Start_role &r = roles[sel];
    put(w, x, y++, c_yellow, W, std::string(r.name));
    put(w, x, y++, c_ltgray, W, "Str " + num(r.str) + "   Dex " + num(r.dex) +
        "   Per " + num(r.per) + "   Int " + num(r.intl));
    put(w, x, y++, c_ltgray, W, "Skills: " + skill_list(r));
    put(w, x, y++, c_ltgray, W, "Kit: " + kit_list(r) +
        (r.cash ? ", $" + num(r.cash) : ""));
    y++;
    put(w, x, y++, c_white, W, "n) Name: " + START_CHOICE.name);
    put(w, x, y++, c_white, W, std::string("s) Sex: ") + (START_CHOICE.male ? "male" : "female"));
    {
      const Looks &l = START_CHOICE.looks;
      std::string s = l.hair == 0 ? std::string("shaved head") :
                      std::string(looks_name(LOOK_HAIR_COLOR, l.hair_color)) + " hair, " +
                      looks_name(LOOK_HAIR, l.hair);
      if (START_CHOICE.male && l.beard > 0) s += std::string(", ") + looks_name(LOOK_BEARD, l.beard);
      put(w, x, y++, c_white, W, "l) Looks: " + s);
    }
    {
      static const char* sname[4] = { "spring", "summer", "autumn", "winter" };
      static const char* sword[4] = { "Normal", "Easy", "Hard", "Brutal" };
      static const nc_color scol[4] = { c_yellow, c_ltgreen, c_ltred, c_red };
      int se = std::max(0, std::min(3, START_CHOICE.season));
      put(w, x, y, c_white, W, std::string("w) Season: ") + sname[se]);
      put(w, x + 19, y++, scol[se], W - 19, sword[se]);
    }
    put(w, x, SCREEN_Y - 1, c_dkgray, W,
        std::string("a-") + char('a' + count - 1) +
        ", j/k: role   n: name   s: sex   l: looks   w: season   Enter: start   Esc: back");
    w.refresh();
    {                                   // and you, as you'll look
      int fw, fh;
      get_font_size(fw, fh);
      int size = 16 * fw / 24 * 24;
      int px = (SCREEN_X - 2) * fw - 16 * fw - size - 3 * fw, py = (SCREEN_Y - 2) * fh - size;
      if (castaway) px = (SCREEN_X - 2) * fw - size;
      draw_look_body(START_CHOICE.looks, START_CHOICE.male, px, py, size, size, true);
      draw_look_hair(START_CHOICE.looks, START_CHOICE.male, px, py, size, size, false);
    }
    if (!castaway) {                    // Snakeskin: your faction's emblem
      int fw, fh;
      get_font_size(fw, fh);
      int size = 16 * fw;
      draw_faction_emblem(h, st.faction, SCREEN_X * fw - size - 2 * fw,
                          (SCREEN_Y - 2) * fh - size, size);
    }
    long ch = input();
    if (ch == KEY_ESC) {
      return false;
    } else if (ch == '\n') {
      START_CHOICE.settlement = s;
      START_CHOICE.role = sel;
      return true;
    } else if (ch >= 'a' && ch < 'a' + count) {
      sel = ch - 'a';
    } else if (ch == 'j' || ch == KEY_DOWN) {
      sel = (sel + 1) % count;
    } else if (ch == 'k' || ch == KEY_UP) {
      sel = (sel + count - 1) % count;
    } else if (ch == 'l' || ch == 'L') {
      looks_screen();
    } else if (ch == 'n' || ch == 'N') {
      std::string nn = string_edit_popup(START_CHOICE.name, "Your name:");
      if (!nn.empty() && nn != START_CHOICE.name) {
        START_CHOICE.name = nn;
        name_rolled = false;
      }
    } else if (ch == 'w' || ch == 'W') {
      static const int order[4] = { 1, 0, 2, 3 };     // summer, spring, autumn, winter
      int at = 0;
      for (int i = 0; i < 4; i++) if (order[i] == START_CHOICE.season) at = i;
      START_CHOICE.season = order[(at + 1) % 4];
    } else if (ch == 's' || ch == 'S') {
      START_CHOICE.male = !START_CHOICE.male;
// A name we rolled gets a first name to match; yours stays as you wrote it
      if (name_rolled) {
        size_t sp = START_CHOICE.name.find(' ');
        std::string surname = (sp == std::string::npos) ? "" : START_CHOICE.name.substr(sp);
        START_CHOICE.name = h.random_first_name(START_CHOICE.male) + surname;
      }
    }
  }
}

} // namespace

// Snakeskin: wait for a key; meanwhile, if `text` is wider than its space,
// scroll it along in a one-line window of its own (a pause at each start).
// Scripted runs just wait (polls never take their keys).
static long input_scrolling(int x, int y, int width, const std::string &text,
                            nc_color fg, nc_color bg)
{
  if (SCRIPT_MODE || width <= 0 || (int)text.size() <= width) return input();
  Window row(x, y, width, 1);
  std::string loop = text + "     ";
  int off = 0, wait = 0;
  flushinp();
  timeout(140);
  long ch;
  while ((ch = getch()) == ERR) {
    if (wait < 8) { wait++; continue; }
    off = (off + 1) % loop.size();
    if (off == 0) wait = 0;
    std::string vis = (loop + loop).substr(off, width);
    row.putstr_n(0, 0, fg, bg, width, "%s", vis.c_str());
    row.refresh();
  }
  timeout(-1);
  return ch;
}

// Snakeskin: which start the mouse is over, as an index into `starts`
// (settlement ids, the picker's order): a row of the list, or on the map the
// start on the island under it, else the nearest within 6 leagues.  -1: none.
int picker_hit(Worldmap* world, const std::vector<int> &starts, int top, int rows,
               int list_top, int list_x, int list_w)
{
  int mx, my;
  if (!mouse_pixel(mx, my)) return -1;
  int fw, fh;
  get_font_size(fw, fh);
  int col = mx / std::max(1, fw), row = my / std::max(1, fh);
  if (col >= list_x && col < list_x + list_w && row >= list_top &&
      row < list_top + rows) {
    int i = top + row - list_top;
    return i < starts.size() ? i : -1;
  }
  if (!VIEW.on_map(mx, my)) return -1;
  Point t(VIEW.tile_x(mx), VIEW.tile_y(my));
  History &h = world->history;
  int island = (world->get_altitude(t.x, t.y) > 0) ? world->get_island_id(t.x, t.y) : -1;
  int best = -1, best_d = 9999;
  for (int i = 0; i < starts.size(); i++) {
    Hist_settlement &st = h.settlements[starts[i]];
    int d = rl_dist(st.pos, t);
    if (island >= 0 && st.island == island) d -= 1000;   // on this island: it wins
    else if (d > 6) continue;
    if (d < best_d) {
      best_d = d;
      best = i;
    }
  }
  return best;
}

bool start_picker(Worldmap* world, bool settled)
{
  History &h = world->history;
  struct Cand { int s, score; std::string why; };
  std::vector<Cand> cands;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state != SETTLEMENT_ALIVE && !castaway_site(world, s)) continue;
    Cand c;
    c.s = s;
    c.score = start_difficulty(world, s, &c.why);
    cands.push_back(c);
  }
  if (cands.empty()) return false;
  for (int i = 1; i < cands.size(); i++) {         // easiest first
    for (int j = i; j > 0 && (cands[j].score < cands[j - 1].score ||
         (cands[j].score == cands[j - 1].score &&
          h.settlements[cands[j].s].name < h.settlements[cands[j - 1].s].name)); j--) {
      std::swap(cands[j], cands[j - 1]);
    }
  }
  int orig = world->start_settlement;
  int sel = 0;
  for (int i = 0; i < cands.size(); i++) {
    if (cands[i].s == orig) sel = i;
  }
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  int previewed = -1, top = 0;
  bool follow = true;                   // zoomed in: bring the one picked into the middle
  while (true) {
    int s = cands[sel].s;
    if (follow) {
      VIEW.fit();
      VIEW.cx = h.settlements[s].pos.x + 0.5;
      VIEW.cy = h.settlements[s].pos.y + 0.5;
      VIEW.clamp();
      follow = false;
    }
    if (previewed != s) {
      world->preview_start(s);
      previewed = s;
    }
    Hist_settlement &st = h.settlements[s];
    Hist_faction &fac = h.factions[st.faction];
    w.clear();
    if (!PIX_ON) draw_world_overview(w, world, 0, 0, MAP_COLS, MAP_ROWS, false);
    for (int y = 0; y < SCREEN_Y; y++) {
      w.putch(PANEL_X, y, c_dkgray, c_black, LINE_XOXO);
    }
    int X = PANEL_X + 2, PW = PANEL_W - 3;
    put(w, X, 0, c_ltblue, PW, "WHERE DO YOU START?");
    int list_top = 2, details = 14;
    int sel_row = list_top;             // Snakeskin: the highlighted row, for scrolling
    std::string sel_text;
    int rows = SCREEN_Y - list_top - details - 1;
// Snakeskin: names in their faction's own map colour, drawn over the text
    struct Tint { int x, y; std::string s; unsigned int rgb; };
    std::vector<Tint> tints;
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    for (int i = 0; i < rows && top + i < cands.size(); i++) {
      Cand &c = cands[top + i];
      Hist_settlement &cs = h.settlements[c.s];
      Hist_faction &cf = h.factions[cs.faction];
      int y = list_top + i;
// Snakeskin: the short kind in the list ("military remnant" overran the
// difficulty); the full one is in the details below
      bool ruin = (cs.state != SETTLEMENT_ALIVE);
      std::string kind = ruin ? "castaway" : faction_type_name(cf.type);
      if (!ruin && cf.type == FACTION_MILITARY) kind = "military";
      if (!ruin && cf.type == FACTION_NOMADS) kind = "nomads";
      if (top + i == sel) {
        sel_row = y;
        sel_text = cs.name.substr(0, 16) + std::string(17 - std::min(16, (int)cs.name.size()), ' ') +
                   (ruin ? std::string("castaway") : faction_type_name(cf.type)) + "  " +
                   difficulty_word(c.score);
        w.putstr_n(X, y, c_black, c_ltgray, PW, "%s", sel_text.c_str());
      } else {
        put(w, X, y, ruin ? c_dkgray : cf.color, 16, cs.name);
        if (!ruin) {
          Tint t = { X, y, cs.name.substr(0, 16), cf.rgb };
          tints.push_back(t);
        }
        put(w, X + 17, y, c_ltgray, 9, kind);
        put(w, X + 27, y, difficulty_color(c.score), PW - 27, difficulty_word(c.score));
      }
    }
    int y = SCREEN_Y - details;
    int emblem_y = y;
    const int EC = 9;                   // Snakeskin: the faction's emblem, right
    bool ruin = (st.state != SETTLEMENT_ALIVE);
    if (ruin) {
      put(w, X, y++, c_ltgray, PW, "Castaway");
      put(w, X, y++, c_white, PW, "Ruins of " + st.name + ", " + h.islands[st.island].name);
      put(w, X, y++, c_ltgray, PW, "nobody left alive");
    } else {
      put(w, X, y, fac.color, PW - EC, fac.name);
      Tint t = { X, y++, fac.name.substr(0, std::max(0, PW - EC)), fac.rgb };
      tints.push_back(t);
      std::vector<std::string> wl = wrap(st.name + ", " + h.islands[st.island].name, PW - EC);
      for (int i = 0; i < wl.size() && i < 2; i++) put(w, X, y++, c_white, PW - EC, wl[i]);
      wl = wrap(faction_type_name(fac.type) + ", " + num(st.population) + " people", PW - EC);
      for (int i = 0; i < wl.size() && i < 2; i++) put(w, X, y++, c_ltgray, PW - EC, wl[i]);
    }
    std::vector<std::string> l = wrap(start_blurb(ruin ? -1 : (int)fac.type), PW - EC);
    for (int i = 0; i < l.size() && i < 3; i++) put(w, X, y++, c_ltgray, PW - EC, l[i]);
    put(w, X, y++, difficulty_color(cands[sel].score), PW,
        difficulty_word(cands[sel].score));
    l = wrap(cands[sel].why, PW);
    for (int i = 0; i < l.size() && i < 3; i++) put(w, X, y++, c_dkgray, PW, l[i]);
    {                       // Snakeskin: the narrow panel cut "Esc: back" short
      const char* hint = "j/k: move   [ ]: zoom   Enter: choose   Esc: back";
      if ((int)strlen(hint) > PW) hint = "j/k move  [ ] zoom  Enter  Esc";
      put(w, X, SCREEN_Y - 1, c_dkgray, PW, hint);
    }
    w.refresh();
    if (!ruin) {
      int fw, fh;
      get_font_size(fw, fh);
      draw_faction_emblem(h, st.faction, (X + PW - EC + 1) * fw, emblem_y * fh, (EC - 1) * fw);
    }
    if (PIX_ON) {
      PICK_RING = s;
      draw_world_pixels(world, false, true);
      PICK_RING = -1;
      for (int i = 0; i < tints.size(); i++) {
        tiles_text_cells(tints[i].x, tints[i].y, tints[i].s.c_str(), tints[i].rgb);
      }
      present_screen();
    }
// Snakeskin: the mouse picks too - over the list, or over an island on the
// map (its start, or the nearest one within a few leagues); a click chooses
    long ch;
    std::vector<int> starts;
    for (int i = 0; i < cands.size(); i++) starts.push_back(cands[i].s);
    mouse_events(true);
    while (true) {
      ch = input_scrolling(X, sel_row, PW, sel_text, c_black, c_ltgray);
      if (ch == KEY_MOUSE_WHEEL_UP || ch == KEY_MOUSE_WHEEL_DOWN) {
        if (view_mouse(ch)) break;
        continue;
      }
      if (ch != KEY_MOUSE_MOVE && ch != KEY_MOUSE_CLICK) break;
      if (ch == KEY_MOUSE_MOVE && mouse_down() && VIEW.grab_x >= 0) {     // dragging the map
        if (view_mouse(ch)) break;
        continue;
      }
      int hit = picker_hit(world, starts, top, rows, list_top, X, PW);
      if (ch == KEY_MOUSE_CLICK) VIEW.grab_x = -1;
      if (hit < 0) {                      // over nothing: a press takes hold of the map
        view_mouse(ch);
        continue;
      }
      if (ch == KEY_MOUSE_CLICK) {
        sel = hit;
        ch = '\n';
        break;
      }
      if (hit != sel) {
        sel = hit;
        break;
      }
    }
    mouse_events(false);
    if (ch == '\n' && cands[sel].s != s) continue;   // clicked another: show it first
    int n = cands.size();
    int was_sel = sel;
    if (view_key(ch, false)) {
      follow = VIEW.zoom > 1;
    } else if (ch == KEY_ESC) {
      if (orig >= 0) world->set_start(orig);
      return false;
    } else if (ch == '\n') {
      if (role_screen(world, s)) {
        if (settled) {
          world->settle_start(s);   // nothing re-placed: the world stays as it was left
        } else {
          world->set_start(s);
        }
        return true;
      }
    } else if (ch == 'j' || ch == KEY_DOWN || ch == '2') {
      sel = std::min(n - 1, sel + 1);
    } else if (ch == 'k' || ch == KEY_UP || ch == '8') {
      sel = std::max(0, sel - 1);
    } else if (ch == ' ' || ch == '>') {
      sel = std::min(n - 1, sel + rows);
    } else if (ch == '-' || ch == '<') {
      sel = std::max(0, sel - rows);
    }
    if (sel != was_sel) follow = true;
  }
}

void legends_browser(Worldmap* world, bool in_play)
{
  History &h = world->history;
  if (h.events.empty()) {
    popup("This world has no recorded history.");
    return;
  }
  int menu_sel = 0, fac_sel = 0, set_sel = 0, isl_sel = 0, fig_sel = 0;
  std::string sub = "The Fall of " + h.mainland_city + " (" +
                    num(h.fall_year) + ") to " + num(h.present_year);
  while (true) {
    std::vector<Line> menu;
    menu.push_back(Line("The Chronicle      everything that happened, year by year"));
    menu.push_back(Line("Factions           " + num(h.factions.size())));
    menu.push_back(Line("Settlements        " + num(h.settlements.size())));
    int named = 0;
    for (int i = 0; i < h.islands.size(); i++) {
      if (h.islands[i].size >= 6) named++;
    }
    menu.push_back(Line("Islands            " + num(named)));
    menu.push_back(Line("People             " + num(h.figures.size())));
    menu.push_back(Line("Political map"));
    int choice = list_menu("LEGENDS OF THE ISLANDS", sub, menu, menu_sel);
    if (choice == -1) {
      return;
    }
    switch (choice) {
      case 0:
        chronicle_page(h);
        break;
      case 1: {
        std::vector<Line> items;
        for (int f = 0; f < h.factions.size(); f++) {
          Hist_faction &fac = h.factions[f];
          items.push_back(Line(fac.name + "  (" + faction_type_name(fac.type) +
                               ", " + faction_years(fac) + ")",
                               fac.ended == -1 ? fac.color : c_dkgray));
        }
        int n;
        while ((n = list_menu("Factions", sub, items, fac_sel)) != -1) {
          faction_page(h, n);
        }
      } break;
      case 2: {
        std::vector<int> order;
        for (int pass = 0; pass < 2; pass++) {
          for (int s = 0; s < h.settlements.size(); s++) {
            if ((h.settlements[s].state == SETTLEMENT_ALIVE) == (pass == 0)) {
              order.push_back(s);
            }
          }
        }
        std::vector<Line> items;
        for (int k = 0; k < order.size(); k++) {
          Hist_settlement &s = h.settlements[order[k]];
          std::string t = s.name + " - " + h.islands[s.island].name + " - ";
          if (s.state == SETTLEMENT_ALIVE) {
            t += h.factions[s.faction].name;
          } else {
            t += std::string(FATE_NAMES[s.state]) + " " + num(s.ended);
          }
          items.push_back(Line(t, s.state == SETTLEMENT_ALIVE ?
                               h.factions[s.faction].color : c_dkgray));
        }
        int n;
        while ((n = list_menu("Settlements", sub, items, set_sel)) != -1) {
          settlement_page(h, order[n]);
        }
      } break;
      case 3: {
        std::vector<int> order;
        for (int i = 0; i < h.islands.size(); i++) {
          if (h.islands[i].size >= 6) {
            order.push_back(i);
          }
        }
        std::vector<Line> items;
        for (int k = 0; k < order.size(); k++) {
          Hist_island &isl = h.islands[order[k]];
          Island_state st = h.island_state(order[k]);
          nc_color c = c_ltgray;
          if (st == ISLAND_SETTLED || st == ISLAND_LAIR) {
            c = h.factions[h.settlements[isl.settlement].faction].color;
          } else if (st == ISLAND_RUINS) {
            c = c_dkgray;
          } else if (st == ISLAND_MAINLAND) {
            c = c_red;
          }
          std::string t = isl.name;
          t += std::string(std::max(1, 24 - (int)t.size()), ' ');
          t += STATE_NAMES[st];
          if (order[k] == 0) {
            t += "  (home)";
          }
          items.push_back(Line(t, c));
        }
        int n;
        while ((n = list_menu("Islands", sub, items, isl_sel)) != -1) {
          island_page(h, order[n]);
        }
      } break;
      case 4: {
        std::vector<int> order;
        for (int pass = 0; pass < 2; pass++) {
          for (int i = 0; i < h.figures.size(); i++) {
            if ((h.figures[i].died == -1) == (pass == 0)) {
              order.push_back(i);
            }
          }
        }
        std::vector<Line> items;
        for (int k = 0; k < order.size(); k++) {
          Hist_figure &p = h.figures[order[k]];
          std::string t = p.full_name() + " (" + num(p.born) + "-" +
                          (p.died == -1 ? std::string("") : num(p.died)) +
                          ")";
          if (p.faction >= 0) {
            t += ", " + h.factions[p.faction].name;
          }
          items.push_back(Line(t, p.died == -1 ? c_white : c_dkgray));
        }
        int n;
        while ((n = list_menu("People", sub, items, fig_sel)) != -1) {
          figure_page(h, order[n]);
        }
      } break;
      case 5:
        POL_FOG = in_play;
        political_page(world);
        POL_FOG = false;
        break;
    }
  }
}
