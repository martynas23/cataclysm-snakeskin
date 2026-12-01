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
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  w.clear();
  if (!PIX_ON) draw_world_overview(w, world, 0, 0, MAP_COLS, MAP_ROWS, true);
  put(w, PANEL_X + 1, 0, c_ltblue, PANEL_W - 2, "Who holds the islands");
  int y = 2;
  for (int f = 0; f < h.factions.size() && y < SCREEN_Y - 6; f++) {
    if (h.factions[f].ended != -1) {
      continue;
    }
    w.putch(PANEL_X + 1, y, h.factions[f].color, c_black, '#');
    std::vector<std::string> nm = wrap(h.factions[f].name, PANEL_W - 4);
    for (int k = 0; k < nm.size() && y < SCREEN_Y - 6; k++) {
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
  put(w, PANEL_X + 1, SCREEN_Y - 1, c_dkgray, PANEL_W - 2, "Any key: back");
  w.refresh();
  if (PIX_ON) {
    draw_world_pixels(world, true, true);
    present_screen();
  }
  input();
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
  int last = SCREEN_Y - 10;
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
  y = SCREEN_Y - 8;
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3,
      GEN_KEEP ? "Enter  keep this world" : "Enter  choose where you start");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "a      advance 10 years");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "r      reroll");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "l      read the legends");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "p      political map");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "n      rename anything");
  put(w, PANEL_X + 2, y++, c_yellow, PANEL_W - 3, "Esc    back");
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

void draw_world_pixels(Worldmap* world, bool political, bool final)
{
  int pw, ph;
  unsigned int* px = tiles_buffer(pw, ph);
  if (!px) return;
  const int W = WORLDMAP_SIZE, M = PIX_SIZE;
  std::vector<unsigned int> tile_col(W * W, 0);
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
          if (hi && hi->settlement >= 0 && hi->settlement < h.settlements.size()) {
            int f = h.settlements[hi->settlement].faction;
            if (f >= 0 && f < h.factions.size()) {
              const int* q = NC_RGB[h.factions[f].color & 15];
              c = pix_rgb(q[0], q[1], q[2]);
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
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int alt = world->get_altitude(x, y);
      unsigned int base = world_pixel(world, x, y, final);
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
            if (f >= 0 && f < h.factions.size()) {
              const int* q = NC_RGB[h.factions[f].color & 15];
              c = pix_rgb(q[0], q[1], q[2]);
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
      }
      tile_col[x * W + y] = pix_rgb(r, g, b);
    }
  }
  for (int yy = 0; yy < M; yy++) {
    int py = PIX_OY + yy;
    if (py < 0 || py >= ph) continue;
    unsigned int* row = px + py * pw;
    int ty = yy * W / M;
    for (int xx = 0; xx < M; xx++) {
      int pxx = PIX_OX + xx;
      if (pxx >= 0 && pxx < pw) row[pxx] = tile_col[(xx * W / M) * W + ty];
    }
  }
// Settlements: ruins first, so the living draw on top
  int R = std::max(2, M / W + 1);
  for (int pass = 0; pass < 2; pass++) {
    for (int k = 0; k < h.settlements.size(); k++) {
      Hist_settlement &st = h.settlements[k];
      bool alive = (st.state == SETTLEMENT_ALIVE);
      if (alive != (pass == 1)) continue;
      int cx = PIX_OX + (st.pos.x * 2 + 1) * M / (2 * W),
          cy = PIX_OY + (st.pos.y * 2 + 1) * M / (2 * W);
      unsigned int fill = pix_rgb(90, 90, 90);
      if (alive && st.faction >= 0 && st.faction < h.factions.size()) {
        const int* q = NC_RGB[h.factions[st.faction].color & 15];
        fill = pix_rgb(q[0], q[1], q[2]);
      }
      for (int dy = -R - 1; dy <= R + 1; dy++) {
        for (int dx = -R - 1; dx <= R + 1; dx++) {
          int X = cx + dx, Y = cy + dy;
          if (X < 0 || Y < 0 || X >= pw || Y >= ph) continue;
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
  if (final && ring_s >= 0 && ring_s < h.settlements.size()) {
    for (int k = ring_s; k == ring_s; k++) {
      Hist_settlement &st = h.settlements[k];
      if (st.state != SETTLEMENT_ALIVE) continue;
      int cx = PIX_OX + (st.pos.x * 2 + 1) * M / (2 * W),
          cy = PIX_OY + (st.pos.y * 2 + 1) * M / (2 * W);
      int rr = R + 5;
      for (int a = 0; a < 360; a += 2) {
        int X = cx + (int)(rr * cos(a * 3.14159f / 180)),
            Y = cy + (int)(rr * sin(a * 3.14159f / 180));
        if (X >= 0 && Y >= 0 && X < pw && Y < ph) px[Y * pw + X] = 0xFFFFFF;
      }
      break;
    }
  }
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

bool worldgen_screen(Worldmap* world, bool pick_start)
{
  GEN_KEEP = !pick_start;
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  gen_win = &w;
  while (true) {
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
      long ch = input();
      if (ch == '\n') {
        if (!pick_start || start_picker(world)) {
          gen_win = NULL;
          GEN_KEEP = false;
          return true;
        }
      } else if (ch == KEY_ESC) {
        gen_win = NULL;
        GEN_KEEP = false;
        return false;
      } else if (ch == 'r' || ch == 'R') {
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
    s += r.items[k];
  }
  return s.empty() ? "nothing extra" : s;
}

bool role_screen(Worldmap* world, int s)
{
  History &h = world->history;
  Hist_settlement &st = h.settlements[s];
  Hist_faction &fac = h.factions[st.faction];
  int count = 0;
  const Start_role* roles = start_roles(fac.type, count);
  int sel = 0;
  static bool name_rolled = false;      // a name we picked, not one typed in
  if (START_CHOICE.name.empty()) {
    START_CHOICE.male = one_in(2);
    START_CHOICE.name = h.random_person_name(START_CHOICE.male);
    name_rolled = true;
  }
  fit_screen();
  Window w(0, 0, SCREEN_X, SCREEN_Y);
  while (true) {
    w.clear();
    int x = 2, W = SCREEN_X - 4, y = 1;
    put(w, x, y++, c_ltblue, W, "YOUR PLACE IN " + fac.name);
    put(w, x, y++, c_ltgray, W, st.name + " on " + h.islands[st.island].name +
        ", " + faction_type_name(fac.type));
    y++;
    std::vector<std::string> bl = wrap(start_blurb(fac.type), W);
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
      static const char* sname[4] = { "spring", "summer", "autumn", "winter" };
      static const char* sword[4] = { "Normal", "Easy", "Hard", "Brutal" };
      static const nc_color scol[4] = { c_yellow, c_ltgreen, c_ltred, c_red };
      int se = std::max(0, std::min(3, START_CHOICE.season));
      put(w, x, y, c_white, W, std::string("w) Season: ") + sname[se]);
      put(w, x + 19, y++, scol[se], W - 19, sword[se]);
    }
    put(w, x, SCREEN_Y - 1, c_dkgray, W,
        "a-c, j/k: role   n: name   s: sex   w: season   Enter: start   Esc: back");
    w.refresh();
    {                                   // Snakeskin: your faction's emblem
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

bool draw_world_explored(const std::string &world, Window &w, int px, int py, int pw,
                         int ph, std::string &who);      // savegame.cpp

// Snakeskin: Manage worlds (replaces Cataclysm II's 80x24 cuss screen, which
// had no way back and a name editor that ignored the worldgen screen)
int world_manager(std::vector<std::string> &names, int current)
{
  std::sort(names.begin(), names.end());
  int sel = (current >= 0 && current < (int)names.size()) ? current + 1 : 0;
  Worldmap* prev = NULL;
  std::string prev_name, prev_err;
  int top = 0;
  while (true) {
    fit_screen();
    Window w(0, 0, SCREEN_X, SCREEN_Y);
    int n = names.size() + 1;            // row 0: a new world each game
    sel = std::max(0, std::min(sel, n - 1));
    std::string want = (sel > 0) ? names[sel - 1] : "";
    if (want != prev_name) {
      delete prev;
      prev = NULL;
      prev_err.clear();
      prev_name = want;
      if (!want.empty()) {
        prev = new Worldmap;
        if (!prev->load_from_file(SAVE_DIR + "/worlds/" + want + ".map")) {
          delete prev;
          prev = NULL;
          prev_err = "This world's file won't load.";
        }
      }
    }
    w.clear();
// No chart: the islands are for finding out (the user didn't want the whole
// map given away before a game starts)
    if (!prev) {
      std::string msg = !prev_err.empty() ? prev_err :
                        "A new world is made for each new game.";
      std::vector<std::string> l = wrap(msg, std::max(10, MAP_COLS - 8));
      for (int i = 0; i < l.size(); i++) {
        put(w, 4, SCREEN_Y / 2 - 1 + i, prev_err.empty() ? c_ltgray : c_ltred,
            MAP_COLS - 8, l[i]);
      }
    }
    for (int y = 0; y < SCREEN_Y; y++) {
      w.putch(PANEL_X, y, c_dkgray, c_black, LINE_XOXO);
    }
    int X = PANEL_X + 2, PW = PANEL_W - 3;
    put(w, X, 0, c_ltblue, PW, "WORLDS");
    put(w, X, 1, c_dkgray, PW, "New Game starts in the one marked *");
    int list_top = 3, details = 6;
    int rows = SCREEN_Y - list_top - details - 1;
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    for (int i = 0; i < rows && top + i < n; i++) {
      int r = top + i;
      std::string label = (r == 0) ? "A new world each game" : names[r - 1];
      bool chosen = (r == 0) ? (current < 0) : (current == r - 1);
      std::string line = std::string(chosen ? "* " : "  ") + label;
      if (r == sel) {
        w.putstr_n(X, list_top + i, c_black, c_ltgray, PW, "%s",
                   (line + std::string(std::max(0, PW - (int)line.size()), ' ')).c_str());
      } else {
        put(w, X, list_top + i, chosen ? c_yellow : c_ltgray, PW, line);
      }
    }
    int y = 1;
    if (prev) {
      X = 2;
      PW = MAP_COLS - 4;
      History &h = prev->history;
      int alive = 0;
      std::set<int> facs;
      for (int s = 0; s < h.settlements.size(); s++) {
        if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
        alive++;
        facs.insert(h.settlements[s].faction);
      }
      put(w, X, y++, c_white, PW, prev->get_name());
      put(w, X, y++, c_ltgray, PW, "The year " + num(h.present_year));
      put(w, X, y++, c_ltgray, PW, num(alive) + " settlements, " + num((int)facs.size()) +
          " factions");
      put(w, X, y++, c_ltgray, PW, num((int)h.islands.size()) + " islands");
    }
    int chart_y = y + 2;
    X = PANEL_X + 2;
    PW = PANEL_W - 3;
    y = SCREEN_Y - 5;
    put(w, X, y++, c_yellow, PW, "Enter  New Game uses this");
    put(w, X, y++, c_yellow, PW, "c      create a world");
    if (sel > 0) put(w, X, y, c_yellow, PW, "d      delete this world");
    y++;
    put(w, X, y++, c_yellow, PW, "j/k    move");
    put(w, X, y++, c_yellow, PW, "Esc    back");
    w.refresh();
// What you've explored of it (the latest game played there), not the whole map
    if (prev) {
      std::string who;
      if (draw_world_explored(prev_name, w, 2, chart_y + 2, MAP_COLS - 4,
                              SCREEN_Y - chart_y - 3, who)) {
        size_t cut = who.find('|');                   // the date, then whose game
        put(w, 2, chart_y, c_ltblue, MAP_COLS - 4, "Explored by " + who.substr(0, cut));
        put(w, 2, chart_y + 1, c_dkgray, MAP_COLS - 4,
            cut == std::string::npos ? "" : who.substr(cut + 1));
      } else {
        put(w, 2, chart_y, c_dkgray, MAP_COLS - 4, "Nobody has sailed it yet.");
      }
      w.refresh();
      if (pixel_screen_ok()) {
        draw_world_explored(prev_name, w, 2, chart_y + 2, MAP_COLS - 4,
                            SCREEN_Y - chart_y - 3, who);   // pixels over the text pass
      }
    }
    long ch = input();
    if (ch == KEY_UP || ch == 'k' || ch == '8') {
      sel = (sel + n - 1) % n;
    } else if (ch == KEY_DOWN || ch == 'j' || ch == '2') {
      sel = (sel + 1) % n;
    } else if (ch == '\n') {
      delete prev;
      return sel - 1;
    } else if (ch == KEY_ESC || ch == 'q' || ch == 'Q') {
      delete prev;
      return (current < (int)names.size()) ? current : -1;
    } else if (ch == 'c' || ch == 'C') {
      Worldmap* nw = new Worldmap;
      if (worldgen_screen(nw, false)) {
        for (int tries = 0; tries < 50; tries++) {
          bool taken = nw->get_name().empty() ||
                       std::find(names.begin(), names.end(), nw->get_name()) != names.end() ||
                       directory_exists(SAVE_DIR + "/" + nw->get_name()) ||
                       file_exists(SAVE_DIR + "/saves/" + nw->get_name() + ".sav");
          if (!taken) break;
          nw->randomize_name();
        }
        create_directory(SAVE_DIR + "/worlds");
        if (nw->save_to_name()) {
          std::string made = nw->get_name();
          std::string cur_name = (current >= 0 && current < names.size()) ? names[current] : "";
          names.push_back(made);
          std::sort(names.begin(), names.end());
          for (int i = 0; i < names.size(); i++) {
            if (names[i] == made) sel = i + 1;
            if (!cur_name.empty() && names[i] == cur_name) current = i;
          }
        }
      }
      delete nw;
      prev_name = "?";                   // reload the preview
    } else if ((ch == 'd' || ch == 'D') && sel > 0) {
      std::string del = names[sel - 1];
      if (query_yn("Delete the world %s? It can't be undone.", del.c_str())) {
        delete prev;
        prev = NULL;
        prev_name.clear();
        remove_file(SAVE_DIR + "/worlds/" + del + ".map");
        names.erase(names.begin() + sel - 1);
        if (current == sel - 1) current = -1;
        else if (current > sel - 1) current--;
      }
    }
  }
}

bool start_picker(Worldmap* world)
{
  History &h = world->history;
  struct Cand { int s, score; std::string why; };
  std::vector<Cand> cands;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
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
  while (true) {
    int s = cands[sel].s;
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
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    for (int i = 0; i < rows && top + i < cands.size(); i++) {
      Cand &c = cands[top + i];
      Hist_settlement &cs = h.settlements[c.s];
      Hist_faction &cf = h.factions[cs.faction];
      int y = list_top + i;
// Snakeskin: the short kind in the list ("military remnant" overran the
// difficulty); the full one is in the details below
      std::string kind = faction_type_name(cf.type);
      if (cf.type == FACTION_MILITARY) kind = "military";
      if (cf.type == FACTION_NOMADS) kind = "nomads";
      if (top + i == sel) {
        sel_row = y;
        sel_text = cs.name.substr(0, 16) + std::string(17 - std::min(16, (int)cs.name.size()), ' ') +
                   faction_type_name(cf.type) + "  " + difficulty_word(c.score);
        w.putstr_n(X, y, c_black, c_ltgray, PW, "%s", sel_text.c_str());
      } else {
        put(w, X, y, cf.color, 16, cs.name);
        put(w, X + 17, y, c_ltgray, 9, kind);
        put(w, X + 27, y, difficulty_color(c.score), PW - 27, difficulty_word(c.score));
      }
    }
    int y = SCREEN_Y - details;
    int emblem_y = y;
    const int EC = 9;                   // Snakeskin: the faction's emblem, right
    put(w, X, y++, fac.color, PW - EC, fac.name);
    put(w, X, y++, c_white, PW - EC, st.name + ", " + h.islands[st.island].name);
    put(w, X, y++, c_ltgray, PW - EC, faction_type_name(fac.type) + ", " +
        num(st.population) + " people");
    std::vector<std::string> l = wrap(start_blurb(fac.type), PW - EC);
    for (int i = 0; i < l.size() && i < 3; i++) put(w, X, y++, c_ltgray, PW, l[i]);
    put(w, X, y++, difficulty_color(cands[sel].score), PW,
        difficulty_word(cands[sel].score));
    l = wrap(cands[sel].why, PW);
    for (int i = 0; i < l.size() && i < 3; i++) put(w, X, y++, c_dkgray, PW, l[i]);
    {                       // Snakeskin: the narrow panel cut "Esc: back" short
      const char* hint = "j/k: move   Enter: choose   Esc: back";
      if ((int)strlen(hint) > PW) hint = "j/k move  Enter pick  Esc back";
      put(w, X, SCREEN_Y - 1, c_dkgray, PW, hint);
    }
    w.refresh();
    {
      int fw, fh;
      get_font_size(fw, fh);
      draw_faction_emblem(h, st.faction, (X + PW - EC + 1) * fw, emblem_y * fh, (EC - 1) * fw);
    }
    if (PIX_ON) {
      PICK_RING = s;
      draw_world_pixels(world, false, true);
      PICK_RING = -1;
      present_screen();
    }
    long ch = input_scrolling(X, sel_row, PW, sel_text, c_black, c_ltgray);
    int n = cands.size();
    if (ch == KEY_ESC) {
      if (orig >= 0) world->set_start(orig);
      return false;
    } else if (ch == '\n') {
      if (role_screen(world, s)) {
        world->set_start(s);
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
  }
}

void legends_browser(Worldmap* world)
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
        political_page(world);
        break;
    }
  }
}
