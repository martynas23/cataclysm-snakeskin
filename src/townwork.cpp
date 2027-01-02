/* Snakeskin: the work townspeople really do.  A job is a few steps (Job_step): walk there, work so many turns, and
 * something changes - a tree comes down, its log goes on the pile in the storeroom, planks come off the bench, fish and
 * crops go in the crates, the cook cooks them and everyone eats, what's broken gets mended, and a house goes up.
 * Everything is real: the things are on the tiles (and can be stolen).  Jobs aren't saved; what's in people's arms is put
 * in the stores first (town_put_down).  What people do when there's no work: routines.cpp.
 */
#include <algorithm>
#include "game.h"
#include "globals.h"
#include "map.h"
#include "monster.h"
#include "player.h"
#include "rng.h"

bool is_tree_name(const std::string &ter);       // plants.cpp
int fruit_season(const std::string &ter);
int marked_tree(const std::string &ter);
bool tillable_terrain(const std::string &ter);   // farming.cpp
int crop_wants(Tripoint abs);
int town_trade(Monster* m);                      // routines.cpp

namespace {

const int E = SUBMAP_SIZE * MAP_SIZE;
const int PLANKS_A_LOG = 6, LOADS = 6;

bool has(const std::string &s, const char* what) { return s.find(what) != std::string::npos; }
bool on_map(Tripoint p) { return p.x >= 1 && p.y >= 1 && p.x < E - 1 && p.y < E - 1; }

Item make_item(const char* name)
{
  Item_type* type = ITEM_TYPES.lookup_name(name);
  Item item(type);
  if (type) item.prep_for_generation();
  return item;
}

bool is_wood(const std::string &n) { return n == "log" || n == "wood plank" || n == "tree branch"; }
const char* cooked_from(const std::string &n)
{
  return n == "raw fish" ? "cooked fish" : n == "raw meat" ? "cooked meat" : n == "potato" ? "baked potato" : NULL;
}

// "meal": what's fit to eat, the cooked and the quick to spoil first; "raw": what a cook cooks; "rotten"; else by name.
// 0 no, higher is better
int wanted(Item &it, const std::string &what)
{
  if (!it.is_real()) return 0;
  std::string n = it.get_name();
  if (what == "meal" || what == "raw" || what == "rotten") {
    if (it.get_item_class() != ITEM_CLASS_FOOD) return 0;
    if (what == "rotten") return it.is_rotten();
    if (it.is_rotten()) return 0;
    if (what == "raw") return !cooked_from(n) ? 0 : n == "potato" ? 1 : 3;
    if (n == "raw fish" || n == "raw meat" || static_cast<Item_type_food*>(it.get_type())->food < 16) return 0;
    return it.perishable() ? 2 + (int)(it.rot_fraction() * 8) : 1;
  }
  return n == what;
}

bool dry_ground(Map* map, Tripoint p)
{
  int cost = map->move_cost(p);
  return cost > 0 && cost <= 200 && !map->has_flag(TF_WATER, p);
}

bool is_wall(const std::string &n) { return has(n, "wall") && !has(n, "short"); }
bool shuts(const std::string &n) { return is_wall(n) || has(n, "door") || has(n, "window"); }

}

// Somewhere beside it to stand (or on it), nearest to them
bool Game::stand_beside(Monster* m, Tripoint thing, Tripoint &at, bool on_it)
{
  int best = 9999;
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      if (!dx && !dy && !on_it) continue;
      Tripoint p(thing.x + dx, thing.y + dy, thing.z);
      if (!on_map(p) || !dry_ground(map, p)) continue;
      Entity* e = entities.entity_at(p);
      if (e && e != m) continue;
      int d = rl_dist(m->pos, p) * 4 + abs(dx) + abs(dy);
      if (d < best) { best = d; at = p; }
    }
  }
  return best < 9999;
}

// How many of those are in the stores
int Game::town_stock(int s, const std::string &what)
{
  Town_places &t = town_places(s);
  int n = 0;
  for (int pass = 0; pass < 2; pass++) {
    const std::vector<Tripoint> &all = pass ? t.piles : t.of[ROUTINE_STORES];
    for (int i = 0; i < all.size(); i++) {
      Tile* tile = map->get_tile(to_local(all[i]));
      for (int k = 0; tile && k < tile->items.size(); k++) n += wanted(tile->items[k], what) > 0;
    }
  }
  return n;
}

// The best place in the stores to get that from.  False: there's none
bool Game::town_find(int s, const std::string &what, Tripoint &where)
{
  Town_places &t = town_places(s);
  int best = 0;
  for (int pass = 0; pass < 2; pass++) {
    const std::vector<Tripoint> &all = pass ? t.piles : t.of[ROUTINE_STORES];
    for (int i = 0; i < all.size(); i++) {
      if (t.no_way.count(all[i])) continue;
      Tile* tile = map->get_tile(to_local(all[i]));
      for (int k = 0; tile && k < tile->items.size(); k++) {
        if (yours_on_ground.count(tile->items[k].get_uid())) continue;
        int w = wanted(tile->items[k], what);
        if (w > best) { best = w; where = all[i]; }
      }
    }
  }
  return best > 0;
}

// Where that goes: wood on the piles (logs on one, planks on the other), the rest in a crate with room
bool Game::town_store(int s, const std::string &what, Tripoint from, Tripoint &where)
{
  Town_places &t = town_places(s);
  if (is_wood(what) || t.of[ROUTINE_STORES].empty()) {
    if (t.piles.empty()) return false;
    where = t.piles[what == "wood plank" ? t.piles.size() - 1 : 0];
    return !t.no_way.count(where);
  }
  const std::vector<Tripoint> &all = t.of[ROUTINE_STORES];
  int best = 99999;
  for (int i = 0; i < all.size(); i++) {
    Tripoint l = to_local(all[i]);
    Tile* tile = map->get_tile(l);
    if (!tile || t.no_way.count(all[i])) continue;
    int score = rl_dist(l, from) + 12 * std::max(0, (int)tile->items.size() - 8);
    if (score < best) { best = score; where = all[i]; }
  }
  return best < 99999;
}

// Where the wood's piled: clear floor in the building with the most crates, away from the door; no stores, open
// ground in the middle of things.  Where there's wood lying already, there
void Game::pick_piles(int s, Town_places &t)
{
  if (!t.piles.empty()) {                                     // where it's always been
    Tripoint p = to_local(t.piles[0]);
    Tile* tile = on_map(p) ? map->get_tile(p) : NULL;
    if (tile && tile->terrain && !tile->furniture.is_real() && dry_ground(map, p) && !t.no_way.count(t.piles[0])) return;
  }
  t.piles.clear();
  std::vector<std::pair<int, Tripoint> > spots;
  bool crates = !t.of[ROUTINE_STORES].empty();
  const std::vector<Tripoint> &round = crates ? t.of[ROUTINE_STORES] : t.of[ROUTINE_COMPANY];
  std::set<Tripoint, Tripointcomp> tried;
  for (int i = 0; i < round.size(); i++) {
    Tripoint c = to_local(round[i]);
    for (int dx = -2; dx <= 2; dx++) {
      for (int dy = -2; dy <= 2; dy++) {
        Tripoint p(c.x + dx, c.y + dy, 0);
        if (!on_map(p) || !tried.insert(p).second) continue;
        Tile* tile = map->get_tile(p);
        if (!tile || !tile->terrain || tile->furniture.is_real() || tile->terrain->has_flag(TF_STAIRS_UP) ||
            !dry_ground(map, p) || (crates && !map->has_flag(TF_INDOORS, p)) || has(tile->terrain->name, "door") ||
            (!crates && !tillable_terrain(tile->terrain->name))) continue;
        int score = 0;
        for (int k = 0; k < tile->items.size(); k++) if (is_wood(tile->items[k].get_name())) score = 500;
        for (int a = -3; a <= 3; a++) {
          for (int b = -3; b <= 3; b++) {
            Tile* n = map->get_tile(p.x + a, p.y + b, 0);
            if (!n || !n->terrain) continue;
            if (n->furniture.is_real() && has(n->furniture.get_name(), "crate")) score += 10;
            if (has(n->terrain->name, "locked door")) score += 30;
            if (has(n->terrain->name, "door") && abs(a) <= 1 && abs(b) <= 1) score -= 200;
          }
        }
        score = score * 64 - (to_absolute(p).x * 7 + to_absolute(p).y * 3) % 64;     // the same one every time
        spots.push_back(std::make_pair(score, to_absolute(p)));
      }
    }
  }
  if (spots.empty()) return;
  std::sort(spots.begin(), spots.end(), [](const std::pair<int, Tripoint> &a, const std::pair<int, Tripoint> &b) { return a.first > b.first; });
  t.piles.push_back(spots[0].second);
  for (int i = 1; i < spots.size(); i++) {
    if (rl_dist(spots[i].second, spots[0].second) != 1) continue;
    t.piles.push_back(spots[i].second);
    break;
  }
}

// Is someone at that already?
bool Game::job_taken(Monster* m, Tripoint thing)
{
  for (std::map<int, Routine>::iterator it = routines.begin(); it != routines.end(); it++) {
    if (it->first == m->uid) continue;
    for (int i = 0; i < it->second.job.size(); i++) {
      const Job_step &j = it->second.job[i];
      if (j.thing == thing && j.kind != STEP_TAKE && j.kind != STEP_PUT) return true;
    }
  }
  return false;
}

bool Game::add_step(Monster* m, Routine &r, int kind, Tripoint thing, int turns, const std::string &what, int n)
{
  Tripoint at;
  Tile* t = map->get_tile(to_local(thing));
  bool on_it = kind == STEP_PUT || kind == STEP_TAKE ? t && !t->furniture.is_real() : kind == STEP_TEND;
  if (!t || !stand_beside(m, to_local(thing), at, on_it)) return false;
  Job_step j;
  j.kind = kind;
  j.thing = thing;
  j.at = to_absolute(at);
  j.turns = turns;
  j.what = what;
  j.n = n;
  r.job.push_back(j);
  return true;
}

// Work for them, if there is any
bool Game::find_job(Monster* m, Routine &r, int s, int trade)
{
  r.job.clear();
  r.worked = 0;
  r.stuck = 0;
  r.path.clear();
  Town_places &t = town_places(s);
  Tripoint thing, from;
  if (!r.load.empty()) {                            // first get rid of what they're carrying
    if (!town_store(s, r.load[0].get_name(), m->pos, thing) || !add_step(m, r, STEP_PUT, thing, 2, "", 0)) {
      for (int i = 0; i < r.load.size(); i++) map->add_item(r.load[i], m->pos);
      r.load.clear();
      return false;
    }
    return true;
  }
  int hour = time.get_hour(), pop = worldmap->history.settlements[s].population;
  bool dark = time.daylight() < 0.6f, evening = hour >= 16, wet = weather_now() >= WEATHER_RAIN;
// Something to eat, twice a day
  int meal = time.get_turn() / DAYS(1) * 2 + (evening ? 1 : 0);
  if (r.ate != meal && (hour == 12 || hour == 13 || (hour >= 17 && hour <= 21)) && one_in(2)) {
    Routine seat;
    if (town_find(s, "meal", thing) && add_step(m, r, STEP_TAKE, thing, 3, "meal", 1) &&
        find_routine(m, seat, s, ROUTINE_COMPANY, 45)) {
      Job_step j;
      j.kind = STEP_EAT;
      j.at = seat.at;
      j.thing = seat.thing;
      j.turns = rng(40, 70);
      j.n = meal;
      r.job.push_back(j);
      return true;
    }
    r.job.clear();
  }
// A fire for the evening
  if (dark && one_in(2) && (town_find(s, "tree branch", from) || town_find(s, "log", from))) {
    for (int i = 0; i < t.of[ROUTINE_COMPANY].size() + t.of[ROUTINE_CRAFT].size(); i++) {
      int nc = t.of[ROUTINE_COMPANY].size();
      thing = i < nc ? t.of[ROUTINE_COMPANY][i] : t.of[ROUTINE_CRAFT][i - nc];
      Tripoint l = to_local(thing);
      if (!is_hearth(map->get_name(l)) || map->get_name(l) == "forge" || hearth_burning(l) > 100 || t.no_way.count(thing) ||
          job_taken(m, thing) || rl_dist(m->pos, l) > 45 || built_by_you.count(Point(thing.x, thing.y))) continue;
      bool log = town_stock(s, "tree branch") == 0;
      if (add_step(m, r, STEP_TAKE, from, 3, log ? "log" : "tree branch", log ? 1 : 3) &&
          add_step(m, r, STEP_FIRE, thing, 10, "", 0)) return true;
      r.job.clear();
    }
  }
  if (dark) return false;
  int planks = town_stock(s, "wood plank"), logs = town_stock(s, "log");
  auto pick = [&](const std::vector<Tripoint> &all, int reach) {
    for (int tries = 0; tries < 12 && !all.empty(); tries++) {
      thing = all[rng(0, all.size() - 1)];
      if (!t.no_way.count(thing) && rl_dist(m->pos, to_local(thing)) <= reach && !job_taken(m, thing)) return true;
    }
    return false;
  };
  auto beast = [&](Tripoint abs) {                  // nobody goes to work beside one of those
    Tripoint l = to_local(abs);
    for (std::list<Entity*>::iterator e = entities.instances.begin(); e != entities.instances.end(); e++) {
      if (!(*e)->dead && rl_dist((*e)->pos, l) <= 14 && !(*e)->is_player() && m->is_enemy(*e)) return true;
    }
    return false;
  };
  switch (trade) {
    case ROUTINE_WOOD: {
      if (wet || t.piles.empty()) return false;
      int today = time.get_turn() / DAYS(1);
      std::pair<int, int> &cut = town_felled[s];
      if (cut.first != today) cut = std::make_pair(today, 0);
      if (one_in(3) && pick(t.stumps, 70) && !beast(thing) && add_step(m, r, STEP_PLANT, thing, 40, "", 0)) return true;
      if (logs < 6 + pop / 60 && cut.second < 4 + pop / 120 && pick(t.trees, 70) && !beast(thing) &&
          add_step(m, r, STEP_FELL, thing, rng(70, 120), "", 0)) {
        return true;
      }
    } break;
    case ROUTINE_CRAFT:
      if (logs > 1 && planks < 36 && town_find(s, "log", from) && pick(t.of[ROUTINE_CRAFT], 60) &&
          add_step(m, r, STEP_TAKE, from, 5, "log", 1) && add_step(m, r, STEP_SAW, thing, rng(60, 90), "", 0)) return true;
      break;
    case ROUTINE_COOK: {
      std::vector<Tripoint> fires;
      for (int k = 0; k < 2; k++) {
        const std::vector<Tripoint> &all = t.of[k ? ROUTINE_COMPANY : ROUTINE_CRAFT];
        for (int i = 0; i < all.size(); i++) {
          std::string n = map->get_name(to_local(all[i]));
          if (n == "stove" || (n != "forge" && is_hearth(n))) fires.push_back(all[i]);
        }
      }
      if (town_find(s, "raw", from) && pick(fires, 60) && add_step(m, r, STEP_TAKE, from, 5, "raw", LOADS) &&
          add_step(m, r, STEP_COOK, thing, rng(50, 80), "", 0)) return true;
    } break;
    case ROUTINE_GARDEN: {
      std::vector<Tripoint> plots;
      for (int i = 0; i < t.of[ROUTINE_GARDEN].size(); i++) {
        Tripoint a = t.of[ROUTINE_GARDEN][i];
        if (!built_by_you.count(Point(a.x, a.y)) && crop_wants(a) > 0) plots.push_back(a);
      }
      if (!pick(plots, 60)) return false;
      std::sort(plots.begin(), plots.end(), [&](const Tripoint &a, const Tripoint &b) { return rl_dist(a, thing) < rl_dist(b, thing); });
      for (int i = 0; i < plots.size() && r.job.size() < 5 && rl_dist(plots[i], thing) <= 6; i++) {     // along the row
        if (!job_taken(m, plots[i])) add_step(m, r, STEP_TEND, plots[i], rng(12, 22), "", 0);
      }
      return !r.job.empty();
    }
    case ROUTINE_STORES:
      if (town_find(s, "rotten", from) && add_step(m, r, STEP_TAKE, from, 5, "rotten", LOADS) &&
          pick(t.of[ROUTINE_GARDEN], 70) && add_step(m, r, STEP_PUT, thing, 5, "waste", 0)) return true;
      break;
    case ROUTINE_BUILD: {
      std::vector<Site_tile> todo;
      for (int i = 0; i < t.broken.size(); i++) {
        Tripoint a = t.broken[i].at;
        if (!t.no_way.count(a) && !job_taken(m, a) && rl_dist(m->pos, to_local(a)) <= 70) todo.push_back(t.broken[i]);
      }
      bool mend = !todo.empty();
      if (planks < 1 || !town_find(s, "wood plank", from)) return false;
      int crew = 0;                                                  // a few on one house, and it takes them days
      for (std::map<int, Routine>::iterator it = routines.begin(); it != routines.end(); it++) {
        if (it->first == m->uid || it->second.job.empty() || it->second.job.back().kind != STEP_BUILD) continue;
        crew += it->second.town == s;
      }
      if (!mend && !wet && planks >= 6 && crew < 2) {
        std::map<int, std::vector<Site_tile> >::iterator site = town_sites.find(s);
        if (site == town_sites.end() && planks >= 8 && plan_house(s)) site = town_sites.find(s);
        for (int i = 0; site != town_sites.end() && i < site->second.size() && todo.size() < LOADS; i++) {
          if (!job_taken(m, site->second[i].at)) todo.push_back(site->second[i]);
        }
      }
      if (todo.empty() || !add_step(m, r, STEP_TAKE, from, 5, "wood plank", std::min((int)todo.size(), LOADS))) break;
      for (int i = 0; i < todo.size() && i < LOADS; i++) {
        if (i > 0 && rl_dist(todo[i].at, todo[0].at) > 12) continue;
        add_step(m, r, mend ? STEP_MEND : STEP_BUILD, todo[i].at, mend ? rng(90, 150) : rng(1200, 1800), todo[i].what, 0);
      }
      if (r.job.size() > 1) return true;
    } break;
  }
  r.job.clear();
  return false;
}

// A plot by the lane with room for a shed or a cottage.  What goes up there, in order, goes in town_sites
bool Game::plan_house(int s)
{
  int pop = worldmap->history.settlements[s].population, now = time.get_turn();
  std::pair<int, int> &built = town_built[s];                 // how many, and when they may start on the next
  if (pop < 30 || built.first > pop / 120 || now < built.second) return false;
  built.second = now + HOURS(3);                              // no room now: look again later
  std::vector<Point> tiles = worldmap->settlement_tiles(s);
  bool shed = one_in(2);
  const int spots = tiles.size() * SUBMAP_SIZE * SUBMAP_SIZE, from = spots ? rng(0, spots - 1) : 0;
  int bw = shed ? 4 : rng(5, 7), bh = shed ? 4 : rng(5, 6);
  for (int tries = 0; tries < spots * 2; tries++) {            // every spot there is, in no order; then again for a shed
    if (tries == spots) {
      if (shed) break;
      shed = true;
      bw = bh = 4;
    }
    int spot = (from + (long long)tries * 7919) % spots, in = spot % (SUBMAP_SIZE * SUBMAP_SIZE);
    Point w = tiles[spot / (SUBMAP_SIZE * SUBMAP_SIZE)];
    Tripoint c = to_local(Tripoint(w.x * SUBMAP_SIZE + in / SUBMAP_SIZE, w.y * SUBMAP_SIZE + in % SUBMAP_SIZE, 0));
    if (c.x < 2 || c.y < 2 || c.x + bw + 2 >= E || c.y + bh + 2 >= E) continue;
    bool clear = true;
    for (int x = c.x - 1; x <= c.x + bw && clear; x++) {
      for (int y = c.y - 1; y <= c.y + bh && clear; y++) {
        Tile* t = map->get_tile(x, y, 0);
        Tripoint a = to_absolute(Tripoint(x, y, 0));
        clear = t && t->terrain && tillable_terrain(t->terrain->name) && t->terrain->name != "dirt mound" &&
                !t->furniture.is_real() && t->items.empty() && !built_by_you.count(Point(a.x, a.y)) &&
                worldmap->footprint_settlement(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE) == s;
      }
    }
    if (!clear) continue;
    Tripoint mid(c.x + bw / 2, c.y + bh / 2, 0), lane;
    int near_lane = 10;
    const std::vector<Tripoint> &ways = town_places(s).of[ROUTINE_PATROL];
    for (int i = 0; i < ways.size(); i++) {
      int d = rl_dist(to_local(ways[i]), mid);
      if (d < near_lane) { near_lane = d; lane = to_local(ways[i]); }
    }
    if (near_lane == 10) continue;
    Point door;
    int dx = lane.x - mid.x, dy = lane.y - mid.y;
    if (abs(dx) > abs(dy)) door = Point(dx > 0 ? c.x + bw - 1 : c.x, rng(c.y + 1, c.y + bh - 2));
    else door = Point(rng(c.x + 1, c.x + bw - 2), dy > 0 ? c.y + bh - 1 : c.y);
    std::vector<Site_tile> floor, wall, last;
    auto add = [&](std::vector<Site_tile> &to, int x, int y, const char* what) {
      Site_tile st;
      st.at = to_absolute(Tripoint(x, y, 0));
      st.what = what;
      to.push_back(st);
    };
    int windows = shed ? 0 : 3;
    for (int x = c.x; x < c.x + bw; x++) {
      for (int y = c.y; y < c.y + bh; y++) {
        bool ex = x == c.x || x == c.x + bw - 1, ey = y == c.y || y == c.y + bh - 1;
        if (!ex && !ey) { add(floor, x, y, "wood floor"); continue; }
        if (x == door.x && y == door.y) continue;
        bool pane = windows > 0 && !(ex && ey) && abs(x - door.x) + abs(y - door.y) > 1 && one_in(4);
        if (pane) windows--;
        add(wall, x, y, pane ? "window" : "wood wall");
      }
    }
    std::reverse(floor.begin(), floor.end());
    add(last, door.x, door.y, "closed door");
    int things = 0;                                           // along the back wall
    for (int i = 0; i < floor.size() && things < (shed ? 2 : 3); i++) {
      Tripoint p = to_local(floor[i].at);
      if (abs(p.x - door.x) + abs(p.y - door.y) < 3) continue;
      add(last, p.x, p.y, shed ? "+crate" : things == 2 ? "wood stove" : things ? "+table" : "bed");
      things++;
    }
    for (int i = (int)floor.size() - 1; i >= 0 && !shed; i--) {          // and a lamp
      Tripoint p = to_local(floor[i].at);
      bool used = abs(p.x - door.x) + abs(p.y - door.y) < 2;
      for (int k = 0; k < last.size(); k++) used = used || last[k].at == floor[i].at;
      if (used) continue;
      add(last, p.x, p.y, "+oil lamp");
      break;
    }
    std::vector<Site_tile> &site = town_sites[s];
    site = floor;
    site.insert(site.end(), wall.begin(), wall.end());
    site.insert(site.end(), last.begin(), last.end());
    return true;
  }
  return false;
}

// That's as far as they get with it
void Game::drop_job(Monster* m, Routine &r, bool no_way)
{
  if (no_way && !r.job.empty()) {
    int s = settlement_at(m->pos);
    if (s >= 0) {
      Town_places &t = town_places(s);
      if (++t.no_way_tries[r.job[0].thing] >= 2) t.no_way.insert(r.job[0].thing);
    }
  }
  r.job.clear();
  r.path.clear();
  r.worked = r.stuck = 0;
  r.until = time.get_turn() + (r.load.empty() ? rng(10, 30) : 0);
}

// A turn at the job
bool Game::job_turn(Monster* m, Routine &r)
{
  Job_step &j = r.job[0];
  Tripoint at = to_local(j.at), thing = to_local(j.thing);
  if (!on_map(at) || !on_map(thing)) {
    drop_job(m, r, false);
    m->pause();
    return true;
  }
  r.there = m->pos == at;
  if (!r.there) {
    Entity* e = entities.entity_at(at);
    if ((e && e != m && rl_dist(m->pos, at) < 4) || !dry_ground(map, at)) {          // taken, or built on: another side of it
      Tile* t = map->get_tile(thing);
      bool on_it = (j.kind == STEP_PUT || j.kind == STEP_TAKE) && t && !t->furniture.is_real();
      r.path.clear();
      if (++r.stuck > 25 || !stand_beside(m, thing, at, on_it)) drop_job(m, r, false);
      else j.at = to_absolute(at);
      m->pause();
      return true;
    }
    bool route = r.path.empty() || r.path_x != map->posx || r.path_y != map->posy;
    int now = time.get_turn();
    if (routine_route != now) {
      routine_route = now;
      routine_routes = 0;
    }
    if (one_in(5) || (route && ((now + m->uid) % 3 || routine_routes >= 4))) {
      m->pause();
      return true;
    }
    if (route) routine_routes++;
    Tripoint was = m->pos;
    bool way = burial_step(m, r, at, true);
    if (m->pos != was) r.stuck = 0;
    if (!way) {
      drop_job(m, r, true);
      m->pause();
    }
    return true;
  }
  m->pause();
  r.at = j.at;
  r.thing = j.thing;
  if (++r.worked < j.turns) return true;
  Tile* t = map->get_tile(thing);
  int s = settlement_at(m->pos);
  if (!t || !t->terrain || s < 0) {
    drop_job(m, r, false);
    return true;
  }
  bool seen = rl_dist(m->pos, player->pos) <= 12 && player->can_see(map, m->pos), done = true;
  std::string who = seen ? capitalize(m->get_name_to_player()) : "";
  auto become = [&](const char* name) {
    Terrain* ter = TERRAIN.lookup_name(name);
    if (ter) t->set_terrain(ter);
  };
  auto use_plank = [&]() {
    for (int i = 0; i < r.load.size(); i++) {
      if (r.load[i].get_name() != "wood plank") continue;
      r.load.erase(r.load.begin() + i);
      return true;
    }
    return false;
  };
  Job_step step = j;
  switch (step.kind) {
    case STEP_FELL:
      if (!is_tree_name(t->terrain->name)) { done = false; break; }
      become("stump");
      r.load.push_back(make_item("log"));
      for (int i = rng(1, 2); i > 0; i--) r.load.push_back(make_item("tree branch"));
      town_felled[s].second++;
      if (seen) add_msg("%s brings down a tree.", who.c_str());
      break;
    case STEP_PLANT:
      if (t->terrain->name != "stump") { done = false; break; }
      become("small tree");
      saplings[step.thing] = time.get_turn();
      break;
    case STEP_TAKE:
      for (int n = 0; n < step.n; n++) {
        int best = -1, most = 0;
        for (int i = 0; i < t->items.size(); i++) {
          int w = yours_on_ground.count(t->items[i].get_uid()) ? 0 : wanted(t->items[i], step.what);
          if (w > most) { most = w; best = i; }
        }
        if (best < 0) break;
        r.load.push_back(t->items[best]);
        t->items.erase(t->items.begin() + best);
      }
      done = !r.load.empty();
      break;
    case STEP_PUT:
      if (step.what != "waste") t->items.insert(t->items.end(), r.load.begin(), r.load.end());
      r.load.clear();
      break;
    case STEP_TEND:
      town_tend(step.thing, r.load);
      break;
    case STEP_SAW: {
      std::vector<Item> out;
      for (int i = 0; i < r.load.size(); i++) {
        if (r.load[i].get_name() != "log") { out.push_back(r.load[i]); continue; }
        for (int k = 0; k < PLANKS_A_LOG; k++) out.push_back(make_item("wood plank"));
      }
      r.load = out;
    } break;
    case STEP_COOK:
      for (int i = 0; i < r.load.size(); i++) {
        const char* c = cooked_from(r.load[i].get_name());
        if (c) r.load[i] = make_item(c);
      }
      break;
    case STEP_EAT:
      r.load.clear();
      r.ate = step.n;
      break;
    case STEP_FIRE: {
      Field_type* ft = FIELDS.lookup_name("hearth fire");
      if (!ft || !is_hearth(t->terrain->name)) { done = false; break; }
      Field fire(ft, 0, "");
      fire.set_duration(HOURS(3));
      map->add_field(fire, thing);
      r.load.clear();
    } break;
    case STEP_MEND:
    case STEP_BUILD: {
      bool thing_there = step.what[0] == '+';
      Entity* e = entities.entity_at(thing);
      if (e || (t->field.is_valid() && t->field.type)) {       // someone in the way
        r.worked = std::max(0, step.turns - 10);
        if (++r.stuck < 12) return true;
        done = false;
        break;
      }
      if (!use_plank()) { done = false; break; }
      if (thing_there) {
        Furniture_type* f = FURNITURE_TYPES.lookup_name(step.what.substr(1));
        if (f && !t->furniture.is_real()) t->add_furniture(f, get_furniture_uid());
      } else {
        become(step.what.c_str());
      }
      if (step.kind == STEP_MEND) {
        std::vector<Site_tile> &b = town_places(s).broken;
        for (int i = 0; i < b.size(); i++) if (b[i].at == step.thing) b.erase(b.begin() + i--);
        if (seen) add_msg("%s mends the %s.", who.c_str(), map->get_name(thing).c_str());
        break;
      }
      std::map<int, std::vector<Site_tile> >::iterator site = town_sites.find(s);
      for (int i = 0; site != town_sites.end() && i < site->second.size(); i++) {
        if (site->second[i].at == step.thing && site->second[i].what == step.what) site->second.erase(site->second.begin() + i--);
      }
      if (site != town_sites.end() && site->second.empty()) {
        town_sites.erase(site);
        town_built[s].first++;
        town_built[s].second = time.get_turn() + DAYS(2);
        places_in_town[s].made = -9999;                         // there's a new building in town
        if (seen) add_msg("%s drives in the last nail. %s has a new building.", who.c_str(), worldmap->history.settlements[s].name.c_str());
      }
    } break;
  }
  if (!done) {
    drop_job(m, r, false);
    return true;
  }
  r.job.erase(r.job.begin());
  r.path.clear();
  r.worked = r.stuck = 0;
  if (r.job.empty()) r.until = time.get_turn();
  return true;
}

// What was there before it got broken, from what stands round it
void Game::find_broken(int s, Town_places &t, Tripoint p)
{
  Tile* tile = map->get_tile(p);
  Tripoint a = to_absolute(p);
  const std::string &n = tile->terrain->name;
  std::string was;
  if (n == "broken door" || n == "open broken door" || n == "door frame") was = "closed door";
  else if (n == "window frame") was = "window";
  else if (shuts(n) && tile->hp > 0 && tile->hp < tile->terrain->hp * 7 / 10) was = n;
  else if (n == "rubble" || n == "dirt") {
    std::string side[4];
    const int dx[4] = { 0, 0, 1, -1 }, dy[4] = { 1, -1, 0, 0 };
    for (int d = 0; d < 4; d++) {
      Tile* q = map->get_tile(p.x + dx[d], p.y + dy[d], 0);
      if (q && q->terrain) side[d] = q->terrain->name;
    }
    for (int k = 0; k < 4 && was.empty(); k += 2) {
      if (n == "dirt") {                                       // a gap in the town's wall
        if (side[k] == side[k + 1] && (has(side[k], "palisade") || has(side[k], "stockade"))) was = side[k];
      } else if (shuts(side[k]) && shuts(side[k + 1])) {
        was = is_wall(side[k]) ? side[k] : is_wall(side[k + 1]) ? side[k + 1] : "wood wall";
      }
    }
    for (int k = 0; k < 4 && was.empty() && n == "rubble"; k++) if (has(side[k], "floor")) was = side[k];
  }
  if (was.empty() || tile->furniture.is_real() || built_by_you.count(Point(a.x, a.y))) return;
  Site_tile st;
  st.at = a;
  st.what = was;
  t.broken.push_back(st);
}

// The first time you come to a place it's been lived in a while: something growing in the gardens, wood on the pile,
// and lamps along the lanes of a bigger one
void Game::settle_town(int s, Town_places &t)
{
  if (!town_ready.insert(s).second) return;
  int pop = worldmap->history.settlements[s].population;
  for (int i = 0; i < t.of[ROUTINE_GARDEN].size(); i++) {
    Tripoint a = t.of[ROUTINE_GARDEN][i];
    if (!built_by_you.count(Point(a.x, a.y)) && crop_wants(a) == 3 && !one_in(6)) town_sow(a, rng(20, 90));
  }
  for (int i = 0; i < t.piles.size(); i++) {
    Tile* tile = map->get_tile(to_local(t.piles[i]));
    for (int k = rng(3, 6); tile && k > 0; k--) tile->items.push_back(make_item(i ? "wood plank" : "log"));
  }
  Terrain* stove = TERRAIN.lookup_name("wood stove");            // somewhere to cook, in a corner of a few homes
  int stoves = 0;
  for (int i = 0; i < t.rooms.size() && stove && stoves < 2 + pop / 150; i++) {
    for (int k = 0; k < t.rooms[i].tiles.size(); k++) {
      Tripoint p = to_local(t.rooms[i].tiles[k]);
      Tile* tile = map->get_tile(p);
      if (!on_map(p) || !tile || !tile->terrain || !has(tile->terrain->name, "floor") || tile->furniture.is_real() || !tile->items.empty() ||
          entities.entity_at(p) || built_by_you.count(Point(t.rooms[i].tiles[k].x, t.rooms[i].tiles[k].y))) continue;
      int walls = 0, clear = 0;
      bool corner = false, way_in = false;
      for (int d = 0; d < 9; d++) {
        int dx = d / 3 - 1, dy = d % 3 - 1;
        Tile* q = map->get_tile(p.x + dx, p.y + dy, 0);
        if (!q || !q->terrain) continue;
        if (has(q->terrain->name, "door") || has(q->terrain->name, "stairs")) way_in = true;
        if (d == 4) continue;
        if (!dx != !dy) walls += is_wall(q->terrain->name);
        clear += has(q->terrain->name, "floor") && q->move_cost() > 0 && !q->furniture.is_real();
      }
      corner = walls == 2;
      if (!corner || way_in || clear < 2) continue;
      tile->set_terrain(stove);
      t.of[ROUTINE_CRAFT].push_back(t.rooms[i].tiles[k]);
      stoves++;
      break;
    }
  }
  if (pop < LAMP_TOWN) return;
  Terrain* lamp = TERRAIN.lookup_name("lamp post");
  std::vector<Tripoint> up;
  std::vector<Point> tiles = worldmap->settlement_tiles(s);
  Point harbor = worldmap->history.settlements[s].pos;
  std::stable_partition(tiles.begin(), tiles.end(), [&](const Point &w) { return w == harbor; });
  int most = 8 + pop / 40;
  for (int i = -1; i < (int)tiles.size() && lamp; i++) {          // the quay first, then the lanes
    bool quay = i < 0;
    int room = quay ? 5 : std::max(3, (most - (int)up.size()) / (int)(tiles.size() - i)), had = up.size();
    if (tiles.empty()) break;
    Point w = quay ? harbor : tiles[i];
    Tripoint corner = to_local(Tripoint(w.x * SUBMAP_SIZE, w.y * SUBMAP_SIZE, 0));
    for (int k = 0; k < SUBMAP_SIZE * SUBMAP_SIZE && (int)up.size() < had + room; k++) {
      Tripoint p(corner.x + k / SUBMAP_SIZE, corner.y + k % SUBMAP_SIZE, 0), a = to_absolute(p);
      if (p.x < 2 || p.y < 2 || p.x >= E - 2 || p.y >= E - 2) continue;
      Tile* tile = map->get_tile(p);
      if (!tile || !tile->terrain || (!tillable_terrain(tile->terrain->name) && !(quay && has(tile->terrain->name, "sand"))) ||
          tile->terrain->name == "dirt mound" || tile->furniture.is_real() || !tile->items.empty() || entities.entity_at(p) || built_by_you.count(Point(a.x, a.y))) continue;
      bool lane = false, clear = true;
      int open = 0;
      for (int x = -1; x <= 1; x++) {
        for (int y = -1; y <= 1; y++) {
          Tile* q = map->get_tile(p.x + x, p.y + y, 0);
          if (!q || !q->terrain) continue;
          const std::string &n = q->terrain->name;
          if (!x != !y) lane = lane || has(n, "pier") || (!quay && (n == "stone path" || has(n, "pavement")));
          if (!x != !y) open += q->move_cost() > 0;
          if (has(n, "door") || has(n, "stairs") || has(n, "grave")) clear = false;
        }
      }
      for (int u = 0; u < up.size() && clear; u++) clear = rl_dist(up[u], a) >= 9;
      if (!lane || !clear || open < 3) continue;
      tile->set_terrain(lamp);
      up.push_back(a);
    }
  }
  for (int i = 0; i < up.size(); i++) t.lamps.push_back(up[i]);
}

// Doors they came through get shut again (and locked), whoever dies drops what they carried, saplings grow
void Game::town_tick()
{
  int now = time.get_turn();
  for (std::map<Tripoint, Left_door, Tripointcomp>::iterator it = doors_left.begin(); it != doors_left.end(); ) {
    Tripoint p = to_local(it->first);
    Tile* t = on_map(p) ? map->get_tile(p) : NULL;
    if (!t || !t->terrain || t->terrain->name != it->second.open) { doors_left.erase(it++); continue; }
    bool busy = now < it->second.turn + 3 || !t->items.empty();
    for (int k = 0; k < 9 && !busy; k++) {
      Entity* e = entities.entity_at(p.x + k / 3 - 1, p.y + k % 3 - 1, p.z);
      busy = e && (k == 4 || (now < it->second.turn + 12 && e != player));
    }
    if (busy) { it++; continue; }
    Terrain* shut = TERRAIN.lookup_name(it->second.was);
    if (shut) t->set_terrain(shut);
    doors_left.erase(it++);
  }
  if (now % 20 == 0) {
    for (std::map<int, Routine>::iterator it = routines.begin(); it != routines.end(); ) {
      if (now - it->second.last < 20) { it++; continue; }
      Entity* e = entities.lookup_uid(it->first);
      if (e && !e->dead) { it++; continue; }
      Tripoint p = to_local(it->second.where);
      for (int i = 0; i < it->second.load.size(); i++) if (on_map(p)) map->add_item(it->second.load[i], p);
      routines.erase(it++);
    }
  }
  if (now % 600 == 0) {
    Terrain* tree = TERRAIN.lookup_name("tree");
    for (std::map<Tripoint, int, Tripointcomp>::iterator it = saplings.begin(); it != saplings.end(); ) {
      Tripoint p = to_local(it->first);
      Tile* t = on_map(p) ? map->get_tile(p) : NULL;
      if (t && t->terrain && t->terrain->name != "small tree") { saplings.erase(it++); continue; }
      if (!t || !t->terrain || !tree || now < it->second + DAYS(20) || entities.entity_at(p)) { it++; continue; }
      t->set_terrain(tree);
      saplings.erase(it++);
    }
  }
}

// Before a save: what they're carrying goes in the stores, and the doors are shut
void Game::town_put_down()
{
  for (std::map<int, Routine>::iterator it = routines.begin(); it != routines.end(); it++) {
    Routine &r = it->second;
    if (r.load.empty()) continue;
    Tripoint p = to_local(r.where), to;
    int s = on_map(p) ? settlement_at(p) : -1;
    if (s >= 0 && town_store(s, r.load[0].get_name(), p, to)) p = to_local(to);
    Tile* t = on_map(p) ? map->get_tile(p) : NULL;
    if (t) t->items.insert(t->items.end(), r.load.begin(), r.load.end());
  }
  routines.clear();
  for (std::map<Tripoint, Left_door, Tripointcomp>::iterator it = doors_left.begin(); it != doors_left.end(); it++) {
    Tripoint p = to_local(it->first);
    Tile* t = on_map(p) ? map->get_tile(p) : NULL;
    Terrain* shut = TERRAIN.lookup_name(it->second.was);
    if (t && t->terrain && shut && t->terrain->name == it->second.open && !entities.entity_at(p)) t->set_terrain(shut);
  }
  doors_left.clear();
}

// What they're at, for the lists
std::string Game::job_text(Routine &r)
{
  if (r.job.empty()) return "";
  Job_step &j = r.job[0];
  if (r.there) {
    switch (j.kind) {
      case STEP_FELL:  return "felling a tree";
      case STEP_PLANT: return "planting a tree";
      case STEP_TEND:  return "gardening";
      case STEP_SAW:   return "sawing planks";
      case STEP_COOK:  return "cooking";
      case STEP_EAT:   return "eating";
      case STEP_FIRE:  return "lighting a fire";
      case STEP_MEND:  return "mending";
      case STEP_BUILD: return "building";
    }
  }
  return r.load.empty() ? "" : "carrying " + r.load[0].get_name_indefinite();
}

std::string Game::job_tool(Routine &r)
{
  if (r.job.empty() || !r.there) return "";
  switch (r.job[0].kind) {
    case STEP_FELL:  return "hatchet";
    case STEP_PLANT: return "shovel";
    case STEP_TEND:  return "hoe";
    case STEP_SAW:   return "saw";
    case STEP_COOK:  return "knife_butcher";
    case STEP_MEND: case STEP_BUILD: return "hammer";
  }
  return "";
}

// For log.txt: the stores, and how the work stands
std::string Game::town_report()
{
  std::string out;
  for (std::map<int, Town_places>::iterator it = places_in_town.begin(); it != places_in_town.end(); it++) {
    int s = it->first;
    if (!town_ready.count(s)) continue;
    out += "town " + worldmap->history.settlements[s].name;
    static const char* const WHAT[] = { "log", "wood plank", "tree branch", "raw", "meal", "rotten" };
    for (const char* w : WHAT) out += std::string(" ") + w + " " + std::to_string(town_stock(s, w));
    out += " | trees " + std::to_string(it->second.trees.size()) + " felled " + std::to_string(town_felled[s].second) +
           " stumps " + std::to_string(it->second.stumps.size()) + " broken " + std::to_string(it->second.broken.size()) + " site " +
           std::to_string(town_sites.count(s) ? town_sites[s].size() : 0) + " built " + std::to_string(town_built[s].first) +
           " lamps " + std::to_string(it->second.lamps.size()) + " rooms " + std::to_string(it->second.rooms.size()) +
           " no way " + std::to_string(it->second.no_way.size());
    std::map<std::string, int> jobs;
    for (std::list<Entity*>::iterator e = entities.instances.begin(); e != entities.instances.end(); e++) {
      if (!routines.count((*e)->uid) || settlement_at((*e)->pos) != s) continue;
      Routine &r = routines[(*e)->uid];
      std::string n = std::string(1, "nfgcsrtpwkb?"[std::min(11, std::max(0, town_trade(static_cast<Monster*>(*e))))]);
      jobs[n + (r.job.empty() ? "-" : std::to_string(r.job[0].kind)) + (r.load.empty() ? "" : "+")]++;
    }
    for (std::map<int, std::vector<int> >::iterator c = it->second.covers.begin(); c != it->second.covers.end(); c++) {
      for (int i = 0; i < c->second.size(); i++) out += std::string(" covered ") + "nfgcsrtpwkb?"[std::min(11, std::max(0, c->second[i]))];
    }
    out += " weather " + std::to_string((int)weather_now()) + " jobs";
    for (std::map<std::string, int>::iterator j = jobs.begin(); j != jobs.end(); j++) out += " " + j->first + "x" + std::to_string(j->second);
    if (!it->second.piles.empty()) out += " pile " + std::to_string(to_local(it->second.piles[0]).x) + "," + std::to_string(to_local(it->second.piles[0]).y);
    if (town_sites.count(s) && !town_sites[s].empty()) out += " site at " + std::to_string(to_local(town_sites[s].back().at).x) + "," + std::to_string(to_local(town_sites[s].back().at).y);
    out += "\n";
  }
  return out;
}

void Game::town_save(std::ostream &out)
{
  out << "townready " << town_ready.size();
  for (std::set<int>::iterator it = town_ready.begin(); it != town_ready.end(); it++) out << " " << *it;
  out << "\ntownlit " << town_lit.size();
  for (std::set<int>::iterator it = town_lit.begin(); it != town_lit.end(); it++) out << " " << *it;
  out << "\ntownbuilt " << town_built.size();
  for (std::map<int, std::pair<int, int> >::iterator it = town_built.begin(); it != town_built.end(); it++) {
    out << " " << it->first << " " << it->second.first << " " << it->second.second;
  }
  out << "\nsaplings " << saplings.size();
  for (std::map<Tripoint, int, Tripointcomp>::iterator it = saplings.begin(); it != saplings.end(); it++) {
    out << " " << it->first.x << " " << it->first.y << " " << it->second;
  }
  out << "\ntownsites " << town_sites.size();
  for (std::map<int, std::vector<Site_tile> >::iterator it = town_sites.begin(); it != town_sites.end(); it++) {
    out << " " << it->first << " " << it->second.size();
    for (int i = 0; i < it->second.size(); i++) {
      std::string w = it->second[i].what;
      std::replace(w.begin(), w.end(), ' ', '_');
      out << " " << it->second[i].at.x << " " << it->second[i].at.y << " " << w;
    }
  }
  out << "\n";
}

bool Game::town_load(std::istream &in, const std::string &tag)
{
  if (tag != "townready" && tag != "townlit" && tag != "townbuilt" && tag != "saplings" && tag != "townsites") return false;
  int n = 0;
  in >> n;
  for (int i = 0; i < n && in; i++) {
    if (tag == "townready" || tag == "townlit") {
      int s = -1;
      in >> s;
      (tag == "townlit" ? town_lit : town_ready).insert(s);
    } else if (tag == "townbuilt") {
      int s = -1;
      std::pair<int, int> b(0, 0);
      in >> s >> b.first >> b.second;
      town_built[s] = b;
    } else if (tag == "saplings") {
      Tripoint p(0, 0, 0);
      int turn = 0;
      in >> p.x >> p.y >> turn;
      saplings[p] = turn;
    } else {
      int s = -1, k = 0;
      in >> s >> k;
      for (int q = 0; q < k && in; q++) {
        Site_tile st;
        st.at.z = 0;
        in >> st.at.x >> st.at.y >> st.what;
        std::replace(st.what.begin(), st.what.end(), '_', ' ');
        town_sites[s].push_back(st);
      }
    }
  }
  return true;
}
