#include "game.h"
#include "globals.h"
#include "history.h"
#include "window.h"
#include "rng.h"
#include "stringfunc.h"
#include <sstream>
#include <algorithm>
#include <cstdlib>

/* Snakeskin: messages in bottles, and what they lead to.
 *
 * A bottle's note is kept (N lists them).  Some are only somebody's last words.
 * The rest tell where something was buried: so many paces from a marked tree, on
 * an island some leagues from one with a name.  That's all you get: nothing goes
 * on the chart and no distance is given (the user: a note that shows you the
 * island isn't realistic).  The place is real: when the island's map
 * is first loaded, one of its trees there is given the mark (or one is grown),
 * and the chest lies where the note says.  Digging there (e, or a pit) turns
 * it up.
 */

bool pit_ground(const std::string &ter);          // traps.cpp

namespace {

const int NOTE_WORDS = 0, NOTE_CACHE = 1, NOTE_RUINS = 2, NOTE_OWN = 3;

bool is_cache(const Sea_note &n) { return n.kind == NOTE_CACHE || n.kind == NOTE_RUINS; }
const int MARK_KINDS = 3;
const char* MARK_TERRAIN[MARK_KINDS] = { "lightning-struck tree", "cross-cut oak", "rag-tied pine" };
const char* MARK_TEXT[MARK_KINDS] = { "the lightning-struck tree",
                                      "the oak with a cross cut in its bark",
                                      "the pine with a red rag tied round it" };
const char* MARK_TITLE[MARK_KINDS] = { "The lightning-struck tree", "The oak with the cross",
                                       "The pine with the red rag" };
const int DIG_REACH = 32;        // tiles from the marked tree e will dig in

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

std::string compass(Point from, Point to)
{
  int dx = to.x - from.x, dy = to.y - from.y;
  bool ew = abs(dx) * 5 >= abs(dy) * 2, ns = abs(dy) * 5 >= abs(dx) * 2;
  std::string s = ns ? (dy < 0 ? "north" : "south") : "";
  if (ew) s += dx < 0 ? "west" : "east";
  return s;
}

std::string paces(int dx, int dy)
{
  std::string s;
  if (dy != 0) s = num(abs(dy)) + " paces " + (dy < 0 ? "north" : "south");
  if (dx != 0) {
    s += dy != 0 ? " and " + num(abs(dx)) + (dx < 0 ? " west" : " east") :
                   num(abs(dx)) + " paces " + (dx < 0 ? "west" : "east");
  }
  return s;
}

void fill_in(std::string &s, const std::string &key, const std::string &v)
{
  size_t p;
  while ((p = s.find(key)) != std::string::npos) s.replace(p, key.size(), v);
}

} // namespace

// The island a note goes by: a named one close to `at`, on your chart if any is
int Game::note_landmark(Point at, int not_this)
{
  History &h = worldmap->history;
  int best = -1, best_v = 9999;
  for (int i = 0; i < h.islands.size(); i++) {
    Hist_island &isl = h.islands[i];
    if (i == not_this || isl.name.empty() || isl.size < 6 ||
        isl.id == worldmap->get_mainland_id()) continue;
    int d = rl_dist(isl.center, at);
    if (d < 3 || d > 16) continue;
    int v = d + (worldmap->charted(isl.center.x, isl.center.y) ? 0 : 20);
    if (v < best_v) {
      best_v = v;
      best = i;
    }
  }
  return best;
}

// Somewhere to have buried it: a wild islet or a dead settlement, in reach
bool Game::make_cache_note(Sea_note &n, bool ruins)
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  struct Site { Point at; int isl, ref, place; };
  std::vector<Site> sites;
  for (int pass = 0; pass < 2 && sites.empty(); pass++) {   // first where your boat can go
    for (int i = 0; i < h.islands.size(); i++) {
      Hist_island &isl = h.islands[i];
      if (isl.id == worldmap->get_mainland_id() || isl.settlement != -1 || isl.size < 4 ||
          (!ruins && isl.size > 60)) continue;
      int d = rl_dist(here, isl.center);
      if (d < 8 || d > (pass == 0 ? 60 : 80) ||
          worldmap->get_danger(isl.center.x, isl.center.y) > 80) continue;
      bool used = false;
      for (int k = 0; k < sea_notes.size(); k++) {
        used = used || (sea_notes[k].island == i && !sea_notes[k].found);
      }
      if (used) continue;
      Site s;
      s.isl = i;
      s.place = -1;
      s.ref = note_landmark(isl.center, i);
      if (ruins) {
        s.place = isl.last_settlement;
        if (s.place < 0 || h.resettled(s.place)) continue;
        if (s.ref < 0) continue;
        s.at = h.settlements[s.place].pos;
      } else {
        if (s.ref < 0 || isl.last_settlement != -1) continue;
        std::vector<Point> pts = worldmap->get_island_points(isl.id);
        std::vector<Point> good;
        for (int k = 0; k < pts.size(); k++) {
          if (worldmap->landmark_at(pts[k].x, pts[k].y) == -1 &&
              worldmap->footprint_settlement(pts[k].x, pts[k].y) == -1) good.push_back(pts[k]);
        }
        if (good.empty()) continue;
        s.at = good[rng(0, good.size() - 1)];
      }
      if (pass == 0 && boat.exists && !sea_reachable(here, s.at, 3)) continue;
      sites.push_back(s);
    }

  }
  if (sites.empty()) return false;
// Rather one told from an island you know: nothing else says where to look
  std::vector<Site> told;
  for (int i = 0; i < sites.size(); i++) {
    Point c = h.islands[sites[i].ref].center;
    if (worldmap->charted(c.x, c.y)) told.push_back(sites[i]);
  }
  if (!told.empty()) sites = told;
  Site s = sites[rng(0, sites.size() - 1)];
  Hist_island &isl = h.islands[s.isl], &ref = h.islands[s.ref];
  n.kind = ruins ? NOTE_RUINS : NOTE_CACHE;
  n.island = s.isl;
  n.tile = s.at;
  n.mark = rng(0, MARK_KINDS - 1);
  n.dx = n.dy = 0;
  int a = rng(6, 21) * (one_in(2) ? 1 : -1), b = rng(4, 12) * (one_in(2) ? 1 : -1);
  if (one_in(3)) {
    n.dx = a * 2 / 3;
    n.dy = b;
  } else if (one_in(2)) {
    n.dx = a;
  } else {
    n.dy = a;
  }
  n.chart = ref.center;
  std::string text;
  int d = rl_dist(ref.center, s.at);
  std::string where = isl.size <= 7 ? "an islet" : isl.size <= 18 ? "a small island" : "an island";
  where += d <= 4 ? " a few leagues " : d <= 11 ? " several leagues " : " a dozen leagues or more ";
  where += compass(ref.center, s.at) + " of " + ref.name;
  if (isl.size > 14 && rl_dist(isl.center, s.at) >= 2) {
    where += ", on the " + compass(isl.center, s.at) + " side";
  }
  if (ruins) {
    const char* say[] = {
      "We held the village as long as we could. What was left we put in the ground, PACES of TREE. "
      "It's ISLAND. Whoever finds this, take it. We won't be back.",
      "They came over the wall in the night and the village is finished. I buried what I could "
      "carry PACES of TREE and swam for it. If you want it, look for ISLAND.",
    };
    text = say[rng(0, 1)];
    n.title = "What was left of the village";
  } else {
    const char* say[] = {
      "PACES of TREE. ISLAND. That's all I'll put on paper.",
      "I can't go back for it, so somebody ought to. It's on ISLAND. Find TREE, go PACES, and dig.",
      "If you're reading this we never made it home. Everything we had worth keeping is buried "
      "on ISLAND, PACES of TREE.",
      "It's where we said, on ISLAND. PACES of TREE. Don't tell your brother.",
      "They were gaining on us, so we put in at ISLAND and buried the chest. Look for TREE. "
      "PACES of it. Took us under an hour with one spade.",
    };
    text = say[rng(0, 4)];
    n.title = MARK_TITLE[n.mark];
  }
  fill_in(text, "ISLAND", where);
  fill_in(text, "PACES", paces(n.dx, n.dy));
  fill_in(text, "TREE", MARK_TEXT[n.mark]);
  for (int i = 0; i < text.size(); i++) {               // a sentence starts with a capital
    if (i == 0 || (i > 1 && text[i - 1] == ' ' && text[i - 2] == '.')) text[i] = toupper(text[i]);
  }
  n.text = text;
  return true;
}

// Only words: who they were, or what to keep away from
bool Game::make_words_note(Sea_note &n)
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  std::vector<int> places, isles;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (rl_dist(here, h.settlements[s].pos) <= 70 &&
        h.factions[h.settlements[s].faction].type != FACTION_BANDITS) places.push_back(s);
  }
  for (int i = 0; i < h.islands.size(); i++) {
    Hist_island &isl = h.islands[i];
    if (isl.id != worldmap->get_mainland_id() && !isl.name.empty() && isl.size >= 8 &&
        isl.settlement == -1 && rl_dist(here, isl.center) <= 60) isles.push_back(i);
  }
  n.kind = NOTE_WORDS;
  if (!places.empty() && (isles.empty() || one_in(2))) {
    int s = places[rng(0, places.size() - 1)];
    std::string who = h.random_person_name(one_in(2));
    const char* say[] = {
      "To whoever finds this. I was NAME, of PLACE. I kept a good boat. Tell them it was quick.",
      "Day nineteen adrift. Rain at last. If anyone at PLACE still asks after me, say NAME was "
      "steering for home.",
      "NAME, of PLACE. Three of us left on the raft and water for two. I've told them I'm "
      "not thirsty.",
    };
    n.text = say[rng(0, 2)];
    fill_in(n.text, "NAME", who);
    fill_in(n.text, "PLACE", h.settlements[s].name);
    n.title = "A letter from " + who;
    n.island = h.settlements[s].island;
    n.chart = h.settlements[s].pos;
    return true;
  }
  if (isles.empty()) return false;
  int i = isles[rng(0, isles.size() - 1)];
  const char* say[] = {
    "Don't put in at ISLE. We heard someone calling from the beach and rowed for it. It was "
    "only their throats still working.",
    "We're on ISLE. There were six of us. The fire's been out two nights and I can hear them "
    "on the shingle.",
    "Good water on ISLE, and nobody there when we left. That was the spring. I can't speak "
    "for it now.",
  };
  n.text = say[rng(0, 2)];
  fill_in(n.text, "ISLE", h.islands[i].name);
  n.title = "A warning about " + h.islands[i].name;
  n.island = i;
  n.chart = h.islands[i].center;
  return true;
}

// A message in a bottle.  want: a NOTE_ kind for tests, or -1
void Game::read_bottle(int want)
{
  ensure_chart();
  Sea_note n;
  n.turn = time.get_turn();
  int kind = want >= 0 ? want : (one_in(4) ? NOTE_WORDS : one_in(4) ? NOTE_RUINS : NOTE_CACHE);
  bool ok = kind == NOTE_WORDS ? false : make_cache_note(n, kind == NOTE_RUINS);
  if (!ok && kind == NOTE_RUINS) ok = make_cache_note(n, false);
  if (!ok) ok = make_words_note(n);
  if (!ok) {
    add_msg("The note inside has bled into a blue smear.");
    return;
  }
  sea_notes.push_back(n);
  add_msg("<c=ltcyan>The note is water-stained but legible: \"%s\"<c=/>", n.text.c_str());
}

// The marked tree and the chest: put on the map the first time it's loaded
bool Game::place_cache(Sea_note &n)
{
  Tripoint c = to_local(Tripoint(n.tile.x * SUBMAP_SIZE + SUBMAP_SIZE / 2,
                                 n.tile.y * SUBMAP_SIZE + SUBMAP_SIZE / 2, 0));
  const int N = MAP_SIZE * SUBMAP_SIZE, R = SUBMAP_SIZE + SUBMAP_SIZE / 2;
  if (c.x - R < 0 || c.y - R < 0 || c.x + R >= N || c.y + R >= N) return false;
  Terrain* mark = TERRAIN.lookup_name(MARK_TERRAIN[n.mark]);
  if (!mark) return false;
  Tripoint best(-1, -1, 0);
  int best_v = -1;
  for (int x = c.x - R; x <= c.x + R; x++) {
    for (int y = c.y - R; y <= c.y + R; y++) {
      Tripoint chest(x + n.dx, y + n.dy, 0);
      if (chest.x < 1 || chest.y < 1 || chest.x >= N - 1 || chest.y >= N - 1) continue;
      Tripoint t(x, y, 0);
      std::string ter = map->get_name(t);
      bool tree = is_tree_name(ter);
      if ((!tree && !pit_ground(ter)) || !pit_ground(map->get_name(chest))) continue;
      if (map->furniture_at(t) || map->furniture_at(chest) || map->item_count(t) > 0 ||
          map->item_count(chest) > 0 || map->has_flag(TF_INDOORS, t) ||
          map->has_flag(TF_INDOORS, chest) || entities.entity_at(t)) continue;
      Tripoint a = to_absolute(t), b = to_absolute(chest);
      if (built_by_you.count(Point(a.x, a.y)) || built_by_you.count(Point(b.x, b.y))) continue;
      int v = (tree ? 100 : 0) + rng(0, 9) + (rl_dist(t, c) <= SUBMAP_SIZE / 2 ? 30 : 0);
      for (int dx = -1; dx <= 1 && !tree; dx++) {          // one that wasn't there: up off the beach
        for (int dy = -1; dy <= 1; dy++) {
          if (map->has_flag(TF_WATER, Tripoint(x + dx, y + dy, 0))) v = std::max(0, v - 8);
        }
      }
      for (int dx = -1; dx <= 1 && v > best_v; dx++) {     // clear ground round the chest
        for (int dy = -1; dy <= 1; dy++) {
          if (is_tree_name(map->get_name(Tripoint(chest.x + dx, chest.y + dy, 0)))) v = std::max(0, v - 5);
        }
      }
      if (v > best_v) {
        best_v = v;
        best = t;
      }
    }
  }
  if (best_v < 0) return false;
  map->get_tile(best)->set_terrain(mark);
  n.tree = to_absolute(best);
  n.cache = Tripoint(n.tree.x + n.dx, n.tree.y + n.dy, 0);
  n.placed = true;
  return true;
}

// Every turn: islands with something on them coming onto the map; a marked
// tree coming into sight
void Game::notes_tick()
{
  Point wt = player_world_tile();
  for (int i = 0; i < sea_notes.size(); i++) {
    Sea_note &n = sea_notes[i];
    if (!is_cache(n) || n.found || rl_dist(wt, n.tile) > MAP_SIZE / 2) continue;
    if (!n.placed) {
      if (n.tried == wt) continue;               // once a league
      n.tried = wt;
      if (!place_cache(n) && rl_dist(wt, n.tile) <= 3) {   // no ground for it there: next door
        std::vector<Point> pts = worldmap->get_island_points(worldmap->history.islands[n.island].id);
        if (!pts.empty()) n.tile = pts[rng(0, pts.size() - 1)];
      }
      continue;
    }
    if (n.spotted || player->pos.z != 0) continue;
    Tripoint t = to_local(n.tree);
    if (rl_dist(player->pos, t) <= 40 && player_sees(t) && map->get_name(t) == MARK_TERRAIN[n.mark]) {
      n.spotted = true;
      add_msg("<c=ltcyan>There it is: %s.<c=/>", MARK_TEXT[n.mark]);
    }
  }
}

// Is this ground you'd dig for something a note speaks of?
bool Game::cache_ground(Tripoint t)
{
  if (t.z != 0 || map->has_flag(TF_INDOORS, t) || map->furniture_at(t) ||
      !pit_ground(map->get_name(t))) return false;
  Tripoint a = to_absolute(t);
  for (int i = 0; i < sea_notes.size(); i++) {
    Sea_note &n = sea_notes[i];
    if (n.placed && n.spotted && !n.found && rl_dist(a, n.tree) <= DIG_REACH) return true;
  }
  return false;
}

bool Game::dig_for_cache(Tripoint t)
{
  if (!cache_ground(t)) return false;
  int q = best_quality("digging");
  if (q < 1) {
    if (forage_spot(t)) return false;
    add_msg("You have nothing to dig with.");
    return true;
  }
  if (map->get_name(t) == "dirt mound") {
    add_msg("This ground's been turned over already.");
    return true;
  }
  start_work(WORK_DIG_CACHE, 0, t, -1, "", q >= 2 ? 20 : 45, "digging");
  return true;
}

// The digging's done at t: is it here?  (any pit you dig counts too)
bool Game::cache_dug(Tripoint t)
{
  Tripoint a = to_absolute(t);
  for (int i = 0; i < sea_notes.size(); i++) {
    Sea_note &n = sea_notes[i];
    if (!n.placed || n.found || a.z != 0 || rl_dist(a, n.cache) > 1) continue;
    n.found = true;
    int danger = worldmap->get_danger(n.tile.x, n.tile.y);
    Item_group* g = ITEM_GROUPS.lookup_name("items_sea_chest");
    Item_group* gems = ITEM_GROUPS.lookup_name("items_sea_chest_valuables");
    int things = rng(2, 3) + (danger > 45), jewels = rng(2, 4) + (danger > 25);
    for (int k = 0; k < things + jewels; k++) {
      Item_group* from = k < things ? g : gems;
      Item_type* it = from ? from->pick_type() : NULL;
      if (!it) continue;
      Item item(it);
      item.prep_for_generation();
      map->add_item(item, player->pos);
    }
    int notes = rng(6, 18) * 10 + danger;
    cash += notes;
    add_msg("<c=ltgreen>The spade strikes wood. A sea chest, its lid gone soft: $%d in a tobacco "
            "tin, and more under it.<c=/>", notes);
    player->gain_experience(40);
    return true;
  }
  return false;
}

void Game::finish_dig_cache()
{
  Tripoint t = work.target;
  Terrain* mound = TERRAIN.lookup_name("dirt mound");
  Tile* tile = map->get_tile(t);
  if (tile && mound && pit_ground(map->get_name(t))) tile->set_terrain(mound);
  if (!cache_dug(t)) add_msg("You dig down to your waist. Nothing but earth.");
}

// A page to write on, beside the list.  Enter starts a new line, the arrows
// move about, Esc is done.  A "%" or a colour tag is only so much ink here.
static std::string plain(const std::string &s)       // no colour tags out of what you typed
{
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '<' && i + 1 < s.size() && s[i + 1] == 'c') o += "< ";
    else o += s[i];
  }
  return o;
}

static void write_page(const std::string &title, std::string &text)
{
  extern int TERM_COLS, TERM_ROWS;
  const int X = 47, W = std::min(66, TERM_COLS - X - 2), Y = 5, ROWS = TERM_ROWS - Y - 3;
  const size_t MOST = 2000;
  size_t at = text.size();
  int top = 0;
  while (true) {
// Where each line starts: wrapped at a space, or at a line break
    std::vector<size_t> starts(1, 0);
    size_t space = std::string::npos;
    for (size_t i = 0; i < text.size(); i++) {
      if (text[i] == '\n') {
        starts.push_back(i + 1);
        space = std::string::npos;
        continue;
      }
      if (text[i] == ' ') space = i;
      if ((int)(i - starts.back()) >= W) {
        starts.push_back(space != std::string::npos && space >= starts.back() ? space + 1 : i);
        space = std::string::npos;
      }
    }
    int line = 0;
    while (line + 1 < (int)starts.size() && starts[line + 1] <= at) line++;
    int col = at - starts[line];
    if (line < top) top = line;
    if (line >= top + ROWS) top = line - ROWS + 1;
    Window w(X - 1, 1, TERM_COLS - X + 1, TERM_ROWS - 1);
    w.clear();
    for (int i = 0; i < title.size() && i < W; i++) w.putch(1 + i, 1, c_white, c_black, title[i]);
    for (int r = 0; r < ROWS && top + r < (int)starts.size(); r++) {
      size_t a = starts[top + r], b = top + r + 1 < (int)starts.size() ? starts[top + r + 1] : text.size();
      for (size_t i = a; i < b; i++) {
        if (text[i] != '\n') w.putch(1 + (i - a), Y - 1 + r, c_ltgray, c_black, (unsigned char)text[i]);
      }
    }
    char under = at < text.size() && text[at] != '\n' ? text[at] : ' ';
    w.putch(1 + col, Y - 1 + line - top, c_black, c_ltgray, (unsigned char)under);
    w.putstr_raw(1, TERM_ROWS - 2, c_dkgray, c_black, "Type away.   Enter: new line   Esc: done");
    w.refresh();
    long ch = getch();
    if (ch == KEY_ESC) return;
    if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
      if (at > 0) text.erase(--at, 1);
    } else if (ch == KEY_LEFT) {
      if (at > 0) at--;
    } else if (ch == KEY_RIGHT) {
      if (at < text.size()) at++;
    } else if (ch == KEY_UP || ch == KEY_DOWN) {
      int to = line + (ch == KEY_UP ? -1 : 1);
      if (to < 0) at = 0;
      else if (to >= (int)starts.size()) at = text.size();
      else {
        size_t last = to + 1 < (int)starts.size() ? starts[to + 1] - 1 : text.size();
        at = std::min(starts[to] + col, last);
      }
    } else if (text.size() < MOST && (ch == '\n' || ch == '\r' || (ch >= 32 && ch < 127))) {
      text.insert(at++, 1, ch == '\r' ? '\n' : (char)ch);
    }
  }
}

void write_note(Sea_note &n)
{
  write_page(plain(n.title), n.text);
}

// N: the notes you've kept
void Game::notes_screen()
{
  extern int TERM_COLS, TERM_ROWS;
  ensure_chart();
  History &h = worldmap->history;
  Row_picker pick;
  const int LIST_W = 44, TX = LIST_W + 3, TW = TERM_COLS - TX - 2;
  int top = 0;
  int fw, fh;
  get_font_size(fw, fh);
  mouse_events(true);
  while (true) {
    Window w(0, 0, TERM_COLS, TERM_ROWS);
    w.clear();
    pick.begin();
    w.putstr_raw(1, 0, c_ltblue, c_black, "NOTES");
    const int rows = TERM_ROWS - 5, count = sea_notes.size();
    if (count == 0) {
      w.putstr_raw(1, 2, c_dkgray, c_black, "Nothing yet.");
    }
    if (pick.sel >= count) pick.sel = std::max(0, count - 1);
    top = std::max(0, std::min(top, pick.sel));
    if (pick.sel >= top + rows) top = pick.sel - rows + 1;
    for (int k = 0; k < count; k++) {               // newest first
      Sea_note &n = sea_notes[count - 1 - k];
      std::string row = plain(n.title);
      if ((int)row.size() > LIST_W - 10) row.resize(LIST_W - 10);
      if (n.found) row += std::string(LIST_W - 7 - row.size(), ' ') + "found";
      int y = 2 + k - top;
      bool on = y >= 2 && y < 2 + rows;
      if (on) w.putstr_n(1, y, n.kind == NOTE_OWN ? c_white : n.found || !is_cache(n) ? c_ltgray : c_ltcyan, c_black,
                         LIST_W - 1, "%s", row.c_str());
      pick.add(1, on ? y : TERM_ROWS + 1, LIST_W - 1, 1000 + k, row);
    }
    int goto_row = -1;
    if (count > 0) {
      Sea_note &n = sea_notes[count - 1 - pick.sel];
      for (int y = 2; y < TERM_ROWS - 2; y++) w.putch(LIST_W + 1, y, c_dkgray, c_black, LINE_XOXO);
      int y = 2;
      w.putstr_n(TX, y++, c_white, c_black, TW, "%s", plain(n.title).c_str());
      Time when(n.turn);
      w.putstr_n(TX, y++, c_dkgray, c_black, TW, n.kind == NOTE_OWN ? "Written %s" :
                 "Out of the sea, %s", when.get_text().c_str());
      y++;
      std::vector<std::string> lines;
      if (n.kind == NOTE_OWN) {
        std::stringstream paras(plain(n.text));
        std::string para;
        while (std::getline(paras, para)) {
          if (para.empty()) { lines.push_back(""); continue; }
          std::vector<std::string> part = break_into_lines(para, std::min(TW, 66));
          lines.insert(lines.end(), part.begin(), part.end());
        }
      } else {
        lines = break_into_lines("\"" + n.text + "\"", std::min(TW, 66));
      }
      for (int i = 0; i < lines.size() && y < TERM_ROWS - 5; i++) {
        w.putstr_n(TX, y++, c_ltgray, c_black, TW, "%s", lines[i].c_str());
      }
      y++;
      if (n.found) {
        w.putstr_raw(TX, y++, c_ltgreen, c_black, "You dug it up.");
      } else if (n.spotted) {
        w.putstr_raw(TX, y++, c_ltcyan, c_black, "You've found the tree.");
      }
      y++;
      if (n.kind == NOTE_OWN) {                     // where you wrote it; a bottle's you work out
        Hist_island* hi = h.get_island(worldmap->get_island_id(n.chart.x, n.chart.y));
        goto_row = y;
        int away = rl_dist(player_world_tile(), n.chart);
        std::string where = !worldmap->charted(n.chart.x, n.chart.y) ? "Uncharted" :
                            hi ? hi->name : "Open sea";
        where += ", ";
        where += away == 0 ? "where you are" : num(away) + " leagues " +
                 direction_to(player_world_tile(), n.chart);
        w.putstr_n(TX, y, c_yellow, c_black, TW, "%s", where.c_str());
        w.putstr_n(TX, y + 1, c_dkgray, c_black, TW, "%s", n.mark == 1 ? "On the chart" : "Not on the chart");
      }
      pick.draw(w);
    }
    bool own = count > 0 && sea_notes[count - 1 - pick.sel].kind == NOTE_OWN;
    w.putstr_raw(1, TERM_ROWS - 1, c_dkgray, c_black, count == 0 ? "w: write a note   Esc: done" :
                 own ? "w: write a note   e: change it   t: retitle   m: on or off the chart   "
                       "d: throw away   Enter: show there   Esc: done" :
                       "w: write a note   d: throw away   Esc: done");
    w.refresh();
    long ch = input();
    if (ch == KEY_ESC || ch == 'q' || ch == 'Q' || ch == 'N') break;
    bool show = false;
    if (ch == 'w' || ch == 'W') {                   // one of your own, about here
      mouse_events(false);
      std::string title = string_input_popup("Title:");
      Sea_note n;
      n.kind = NOTE_OWN;
      n.turn = time.get_turn();
      n.chart = n.tile = player_world_tile();
      n.island = -1;
      write_page(plain(title.empty() ? "A note" : title), n.text);
      if (!title.empty() || !n.text.empty()) {
        if (title.empty()) {                        // its first words will do
          title = n.text.substr(0, n.text.find('\n'));
          if (title.size() > 30) title = title.substr(0, 30) + "...";
        }
        n.title = title;
        sea_notes.push_back(n);
        pick.sel = 0;
      }
      mouse_events(true);
      continue;
    }
    if (own && ch == 'm') {
      Sea_note &n = sea_notes[count - 1 - pick.sel];
      n.mark = n.mark == 1 ? 0 : 1;
      continue;
    }
    if (own && (ch == 'e' || ch == 't')) {
      Sea_note &n = sea_notes[count - 1 - pick.sel];
      mouse_events(false);
      if (ch == 'e') {
        write_page(plain(n.title), n.text);
      } else {
        std::string t = string_edit_popup(n.title, "Title:");
        if (!t.empty()) n.title = t;
      }
      mouse_events(true);
      continue;
    }
    if (count > 0 && ch == 'd') {
      mouse_events(false);
      if (query_yn("Throw this note away?")) {
        sea_notes.erase(sea_notes.begin() + (count - 1 - pick.sel));
      }
      mouse_events(true);
      continue;
    }
    if (ch == KEY_MOUSE_CLICK) {
      int mx, my;
      if (!mouse_pixel(mx, my)) continue;
      int cx = mx / fw, cy = my / fh, row = cy - 2 + top;
      if (cx <= LIST_W && cy >= 2 && cy < 2 + rows && row < count) {
        show = row == pick.sel;                     // a second click: the chart
        pick.sel = row;
      } else if (goto_row >= 0 && cy == goto_row && cx >= TX) {
        show = true;
      }
    } else {
      show = pick.key(ch) >= 1000 && (ch == '\n' || ch == '\r');
    }
    if (show && count > 0 && sea_notes[count - 1 - pick.sel].kind == NOTE_OWN) {
      Sea_note &n = sea_notes[count - 1 - pick.sel];
      mouse_events(false);
      prepare_chart();
      worldmap->get_point(n.chart.x, n.chart.y);
      erase();
      mouse_events(true);
    }
  }
  mouse_events(false);
  erase();
}
