/* Snakeskin: what townspeople do with themselves when nothing's wrong.  Each has a trade (from their uid) and goes
 * between its places in town: fishing off the shore, gardens, benches and forges, the stores, a grave, company round a
 * table or a fire; free guards walk a round.  Burials, sleep, fights and flight come first (Monster::take_turn).
 * Not saved: they pick something else to do.
 */
#include <algorithm>
#include "game.h"
#include "globals.h"
#include "map.h"
#include "monster.h"
#include "player.h"
#include "rng.h"

bool farm_terrain(const std::string &ter);   // farming.cpp
bool is_tree_name(const std::string &ter);   // plants.cpp
int fruit_season(const std::string &ter);
int marked_tree(const std::string &ter);

namespace {

const int FAR_OFF = 70;            // further from you than this they just drift about
const int WALK_MAX = 45;

int thing_kind(const std::string &n)
{
  static const char* const COMPANY[] = { "fountain", "bench", "affixed bench", "table", "affixed table", "fire pit", "fireplace",
                                         "stone fireplace", "chair", "campfire" };
  static const char* const CRAFT[] = { "workbench", "rough workbench", "forge", "anvil", "stone anvil", "counter", "stove",
                                       "wood stove" };
  for (const char* c : COMPANY) if (n == c) return ROUTINE_COMPANY;
  for (const char* c : CRAFT) if (n == c) return ROUTINE_CRAFT;
  if (n == "crate" || n == "tall crate") return ROUTINE_STORES;
  if (n == "grave" || n == "fresh grave") return ROUTINE_GRAVE;
  if (n == "dirt mound" || farm_terrain(n)) return ROUTINE_GARDEN;
  if (n == "stone path" || n == "pavement" || n == "white pavement" || n == "wooden pier") return ROUTINE_PATROL;
  return ROUTINE_NONE;
}

unsigned int trade_number(Monster* m) { return (unsigned int)(m->uid * 2654435761u) >> 16; }

int trade_of(Monster* m)
{
  const std::string &n = m->type->name;
  unsigned int t = trade_number(m);
  static const int GANG[] = { ROUTINE_FISH, ROUTINE_STORES, ROUTINE_WOOD, ROUTINE_PATROL, ROUTINE_COOK, ROUTINE_CRAFT, ROUTINE_BUILD };
  if (n == "bandit") return GANG[t % 7];
  if (n != "settler") return ROUTINE_PATROL;
  static const int TRADES[] = { ROUTINE_FISH, ROUTINE_GARDEN, ROUTINE_WOOD, ROUTINE_COOK, ROUTINE_BUILD, ROUTINE_CRAFT,
                                ROUTINE_FISH, ROUTINE_GARDEN, ROUTINE_WOOD, ROUTINE_STORES, ROUTINE_BUILD };
  return TRADES[t % 11];
}

bool dry_floor(Map* map, Tripoint p)
{
  int cost = map->move_cost(p);
  return cost > 0 && cost <= 150 && !map->has_flag(TF_WATER, p);
}

}

// The places in town to do each thing, those on the loaded map
Town_places &Game::town_places(int s)
{
  Town_places &t = places_in_town[s];
  int now = time.get_turn();
  if (t.posx == map->posx && t.posy == map->posy && now < t.made + 200 && now >= t.made) return t;
  t.posx = map->posx;
  t.posy = map->posy;
  t.made = now;
  for (int k = 0; k < ROUTINE_MAX; k++) t.of[k].clear();
  t.trees.clear();
  t.stumps.clear();
  t.windows.clear();
  t.lamps.clear();
  t.broken.clear();
  if (now > t.no_way_since + 3000 || now < t.no_way_since) {
    t.no_way.clear();
    t.no_way_tries.clear();
    t.no_way_since = now;
  }
  std::map<Terrain*, int> kinds;
  std::vector<Point> tiles = worldmap->settlement_tiles(s);
  for (int i = 0; i < tiles.size(); i++) {
    Tripoint corner = to_local(Tripoint(tiles[i].x * SUBMAP_SIZE, tiles[i].y * SUBMAP_SIZE, 0));
    if (corner.x < 0 || corner.y < 0 || corner.x >= MAP_SIZE * SUBMAP_SIZE || corner.y >= MAP_SIZE * SUBMAP_SIZE) continue;
    for (int x = corner.x; x < corner.x + SUBMAP_SIZE; x++) {
      for (int y = corner.y; y < corner.y + SUBMAP_SIZE; y++) {
        Tile* tile = map->get_tile(x, y, 0);
        if (!tile || !tile->terrain) continue;
        int k;
        if (tile->furniture.is_real()) {
          k = thing_kind(tile->furniture.get_name());
        } else {
          std::map<Terrain*, int>::iterator f = kinds.find(tile->terrain);
          if (f == kinds.end()) f = kinds.insert(std::make_pair(tile->terrain, thing_kind(tile->terrain->name))).first;
          k = f->second;
        }
        Tripoint p(x, y, 0);
        const std::string &tn = tile->terrain->name;
        if (tn == "lamp post") t.lamps.push_back(to_absolute(p));
        else if (tn == "window") t.windows.push_back(to_absolute(p));
        if (x > 1 && y > 1 && x < MAP_SIZE * SUBMAP_SIZE - 2 && y < MAP_SIZE * SUBMAP_SIZE - 2) find_broken(s, t, p);
        if (k != ROUTINE_NONE && (k != ROUTINE_PATROL || (x * 7 + y * 13) % 11 == 0)) t.of[k].push_back(to_absolute(p));
        if ((x + y) % 3 || !dry_floor(map, p) || map->has_flag(TF_INDOORS, p)) continue;
        for (int d = 0; d < 4; d++) {                       // the water's edge
          Point dir(d == 0 ? 1 : d == 1 ? -1 : 0, d == 2 ? 1 : d == 3 ? -1 : 0);
          if (!map->has_flag(TF_WATER, p + dir)) continue;
          t.of[ROUTINE_FISH].push_back(to_absolute(p));
          break;
        }
      }
    }
  }
// Trees in the country round it, rather than the ones in the lanes
  std::set<Point, Pointcomp> round;
  for (int i = 0; i < tiles.size(); i++) {
    for (int k = 0; k < 9; k++) round.insert(Point(tiles[i].x + k / 3 - 1, tiles[i].y + k % 3 - 1));
  }
  for (std::set<Point, Pointcomp>::iterator it = round.begin(); it != round.end(); it++) {
    if (std::find(tiles.begin(), tiles.end(), *it) != tiles.end()) continue;
    Tripoint corner = to_local(Tripoint(it->x * SUBMAP_SIZE, it->y * SUBMAP_SIZE, 0));
    if (corner.x < 0 || corner.y < 0 || corner.x >= MAP_SIZE * SUBMAP_SIZE || corner.y >= MAP_SIZE * SUBMAP_SIZE) continue;
    for (int k = 0; k < SUBMAP_SIZE * SUBMAP_SIZE; k++) {
      Tripoint p(corner.x + k / SUBMAP_SIZE, corner.y + k % SUBMAP_SIZE, 0);
      Tile* tile = map->get_tile(p);
      if (!tile || !tile->terrain) continue;
      const std::string &n = tile->terrain->name;
      bool tree = is_tree_name(n) && n != "small tree" && fruit_season(n) < 0 && marked_tree(n) < 0;
      if (tree) t.trees.push_back(to_absolute(p));
      else if (n == "stump") t.stumps.push_back(to_absolute(p));
    }
  }
  pick_piles(s, t);
  find_rooms(s, t);
  Point harbor(worldmap->history.settlements[s].pos.x - map->posx, worldmap->history.settlements[s].pos.y - map->posy);
  if (harbor.x > 2 && harbor.y > 2 && harbor.x < MAP_SIZE - 3 && harbor.y < MAP_SIZE - 3) {      // all of it's here
    settle_town(s, t);
    hang_lamps(s, t);
  }
  return t;
}

// Somewhere to stand for that.  False: nowhere near, or all taken
bool Game::find_routine(Monster* m, Routine &r, int s, int kind, int reach)
{
  const std::vector<Tripoint> &all = town_places(s).of[kind];
  if (all.empty()) return false;
  bool wet = weather_now() >= WEATHER_DRIZZLE;
  int best = 9999;
  for (int tries = 0; tries < 14; tries++) {
    Tripoint thing = to_local(all[rng(0, all.size() - 1)]), at = thing, where = thing;
    int d = rl_dist(m->pos, thing);
    if (d > reach || (kind == ROUTINE_GARDEN && reach < 20 && d == 0)) continue;
    if (kind == ROUTINE_FISH) {
      int worth = 0;
      for (int k = 0; k < 4; k++) {
        Tripoint w;
        int got = cast_lands(at, Point(k == 0 ? 1 : k == 1 ? -1 : 0, k == 2 ? 1 : k == 3 ? -1 : 0), w);
        if (got > worth) { worth = got; where = w; }
      }
      if (!worth) continue;
    }
    bool stand = kind == ROUTINE_FISH || kind == ROUTINE_PATROL || kind == ROUTINE_COMPANY;
    if (!stand || !dry_floor(map, at) || entities.entity_at(at)) {       // beside it, then
      int from = rng(0, 7), k = 0;
      static const int OX[8] = { 0, 1, 0, -1, 1, 1, -1, -1 }, OY[8] = { 1, 0, -1, 0, 1, -1, 1, -1 };
      for (; k < 8; k++) {
        at = thing + Point(OX[(from + k) % 8], OY[(from + k) % 8]);
        Entity* e = entities.entity_at(at);
        if (dry_floor(map, at) && (!e || e == m)) break;
      }
      if (k == 8) continue;
    }
    Tripoint abs = to_absolute(at);
    int score = d + rng(0, 15) - (wet && map->has_flag(TF_INDOORS, at) ? 30 : 0);
    bool taken = false;
    for (std::map<int, Routine>::iterator it = routines.begin(); it != routines.end() && !taken; it++) {
      if (it->first == m->uid || it->second.kind == ROUTINE_NONE) continue;
      int apart = rl_dist(it->second.at, abs);
      taken = apart == 0 || (kind == ROUTINE_FISH && it->second.kind == kind && apart < 3);
      if (kind == ROUTINE_COMPANY && it->second.kind == kind && apart <= 2) score -= 12;    // where there's someone to talk to
    }
    if (taken || score >= best) continue;
    best = score;
    r.at = abs;
    r.thing = to_absolute(where);
  }
  if (best == 9999) return false;
  r.kind = kind;
  r.path.clear();
  r.stuck = 0;
  r.rest = time.get_turn() + rng(15, 40);
  return true;
}

void Game::pick_routine(Monster* m, Routine &r)
{
  r.kind = ROUTINE_NONE;
  r.until = time.get_turn() + rng(30, 60);
  int s = settlement_at(m->pos);
  if (s < 0 || worldmap->history.settlements[s].state != SETTLEMENT_ALIVE) return;
  const std::string &n = m->type->name;
  unsigned int trade = trade_number(m);
  std::vector<int> want;
  int roll = rng(1, 100);
  if (n != "settler" && n != "bandit") {                                // free guards
    if (roll > 80 && !time.people_asleep()) want.push_back(ROUTINE_COMPANY);
    want.push_back(ROUTINE_PATROL);
  } else if (time.daylight() < 0.9f || weather_now() >= WEATHER_RAIN || roll <= 30) {
    want.push_back(ROUTINE_COMPANY);
  } else if (roll <= 34) {
    want.push_back(ROUTINE_GRAVE);
  } else {
    std::vector<int> also = trades_covered(m, s);
    if (std::find(also.begin(), also.end(), (int)ROUTINE_FISH) != also.end()) want.push_back(ROUTINE_FISH);
    want.push_back(trade_of(m));
  }
  static const int ELSE[] = { ROUTINE_CRAFT, ROUTINE_STORES, ROUTINE_COMPANY, ROUTINE_PATROL };
  for (int i = 0; i < 4; i++) want.push_back(ELSE[(i + trade) % 4]);
  for (int i = 0; i < want.size(); i++) {
    if (!find_routine(m, r, s, want[i], WALK_MAX)) continue;
    r.until = time.get_turn() + rng(120, 450);
    return;
  }
}

// Where they'll sleep: a bed nobody has, else a bit of floor in one of the houses, near by and not too crowded
bool Game::find_bed(Monster* m, Routine &r)
{
  r.has_bed = false;
  Town_places &t = town_places(r.town);
  std::set<Tripoint, Tripointcomp> taken;
  for (std::map<int, Routine>::iterator it = routines.begin(); it != routines.end(); it++) {
    if (it->first != m->uid && it->second.has_bed) taken.insert(it->second.bed);
  }
  int best = 99999;
  for (int i = 0; i < t.rooms.size(); i++) {
    const std::vector<Tripoint> &tiles = t.rooms[i].tiles;
    if (tiles.empty() || rl_dist(to_local(tiles[0]), m->pos) > 90) continue;
    int sleepers = 0;
    for (int k = 0; k < tiles.size(); k++) sleepers += taken.count(tiles[k]);
    if (sleepers > tiles.size() / 4) continue;
    for (int k = 0; k < tiles.size(); k++) {
      if (taken.count(tiles[k]) || r.no_bed.count(tiles[k])) continue;
      Tripoint p = to_local(tiles[k]);
      Tile* tile = map->get_tile(p);
      if (!tile || !tile->terrain || map->move_cost(p) <= 0 || (tile->field.is_valid() && tile->field.type)) continue;
      bool bed = tile->terrain->name == "bed";
      if (!bed && (tile->furniture.is_real() || !tile->items.empty() || !dry_floor(map, p) || tile->terrain->name.find("stairs") != std::string::npos)) continue;
      Entity* e = entities.entity_at(p);
      if (e && e != m) continue;
      int score = rl_dist(p, m->pos) + sleepers * 5 - (bed ? 60 : 0);
      if (score >= best) continue;
      bool door = false;
      for (int d = 0; d < 9 && !door && !bed; d++) {
        Tile* q = map->get_tile(p.x + d / 3 - 1, p.y + d % 3 - 1, p.z);
        door = q && q->terrain && q->terrain->name.find("door") != std::string::npos;
      }
      if (door) continue;
      best = score;
      r.bed = tiles[k];
      r.has_bed = true;
    }
  }
  r.to_bed = Walk();
  return r.has_bed;
}

bool Game::bed_down(Monster* m)
{
  if (!worldmap || m->pos.z != 0 || crew_ship.count(m->uid)) return false;
  Routine &r = routines[m->uid];
  r.where = to_absolute(m->pos);
  int s = settlement_at(m->pos);
  if (s >= 0) r.town = s;
  if (r.town < 0 || r.beds_tried >= 4 || worldmap->history.settlements[r.town].state != SETTLEMENT_ALIVE) return false;
  if (r.has_bed) {
    Entity* e = entities.entity_at(to_local(r.bed));
    if (e && e != m) r.has_bed = false;
  }
  if (!r.has_bed && !find_bed(m, r)) { r.beds_tried = 99; return false; }
  Tripoint to = to_local(r.bed);
  if (m->pos == to) {
    m->asleep = true;
    m->pause();
    return true;
  }
  if (rl_dist(m->pos, player->pos) > FAR_OFF) {          // where you can't see them they get there in their own time
    if (++r.away >= rl_dist(m->pos, to) * 3 / 2 && rl_dist(to, player->pos) > WALK_MAX) {
      Tripoint from = m->pos;
      r.away = 0;
      m->pos = to;
      entities.index_moved(m, from);
    }
    if (rl_dist(to, player->pos) > WALK_MAX) { m->pause(); return true; }
  }
  Walk &w = r.to_bed;
  int now = time.get_turn();
  bool route = w.path.empty() || w.path_x != map->posx || w.path_y != map->posy;
  if (routine_route != now) {
    routine_route = now;
    routine_routes = 0;
  }
  if (route && ((now + m->uid) % 3 || routine_routes >= 4)) { m->pause(); return true; }
  if (route) routine_routes++;
  Tripoint from = m->pos;
  bool way = burial_step(m, w, to, true);
  if (m->pos != from) w.stuck = 0;
  if (!way) {
    r.no_bed.insert(r.bed);
    r.has_bed = false;
    r.beds_tried++;
    m->pause();
  }
  return true;
}

// Trades are as they fall, and a town without a sawyer would never build: someone else does that work as well as their own
std::vector<int> Game::trades_covered(Monster* m, int s)
{
  Town_places &t = town_places(s);
  if (t.covers_made != t.made) {
    t.covers_made = t.made;
    t.covers.clear();
    std::map<int, std::vector<Monster*> > has;
    for (std::list<Entity*>::iterator it = entities.instances.begin(); it != entities.instances.end(); it++) {
      if (!(*it)->is_monster() || (*it)->dead) continue;
      Monster* o = static_cast<Monster*>(*it);
      if (!o->type || (o->type->name != "settler" && o->type->name != "bandit") || o->has_post || o->angry || o->pos.z != 0 ||
          crew_ship.count(o->uid) || settlement_at(o->pos) != s) continue;
      has[trade_of(o)].push_back(o);
    }
    static const int NEEDED[5][7] = {                // who'd do it, the likeliest first
      { ROUTINE_WOOD,  ROUTINE_BUILD, ROUTINE_CRAFT, ROUTINE_STORES, ROUTINE_GARDEN, ROUTINE_FISH, ROUTINE_PATROL },
      { ROUTINE_CRAFT, ROUTINE_BUILD, ROUTINE_WOOD, ROUTINE_STORES, ROUTINE_COOK, ROUTINE_FISH, ROUTINE_GARDEN },
      { ROUTINE_BUILD, ROUTINE_CRAFT, ROUTINE_WOOD, ROUTINE_STORES, ROUTINE_GARDEN, ROUTINE_FISH, ROUTINE_PATROL },
      { ROUTINE_COOK,  ROUTINE_STORES, ROUTINE_GARDEN, ROUTINE_FISH, ROUTINE_CRAFT, ROUTINE_PATROL, ROUTINE_WOOD },
      { ROUTINE_FISH,  ROUTINE_COOK, ROUTINE_STORES, ROUTINE_GARDEN, ROUTINE_PATROL, ROUTINE_BUILD, ROUTINE_WOOD } };
    for (int i = 0; i < 5; i++) {
      if (!has[NEEDED[i][0]].empty()) continue;
      Monster* who = NULL;
      int best = 99999;
      for (int k = 1; k < 7; k++) {
        const std::vector<Monster*> &all = has[NEEDED[i][k]];
        for (int q = 0; q < all.size(); q++) {
          int score = k * 10 + (all.size() == 1 ? 15 : 0) + (t.covers.count(all[q]->uid) ? 25 : 0);
          if (score < best) { best = score; who = all[q]; }
        }
      }
      if (who) t.covers[who->uid].push_back(NEEDED[i][0]);
    }
  }
  std::map<int, std::vector<int> >::iterator it = t.covers.find(m->uid);
  return it == t.covers.end() ? std::vector<int>() : it->second;
}

// A townsperson's turn with nothing to fight or flee.  False: they've nothing to do
bool Game::routine_turn(Monster* m)
{
  if (!worldmap || m->has_post || m->angry || m->pos.z != 0 || !m->type || !m->type->genus || m->type->name == "miner" ||
      (m->type->genus->name != "people" && m->type->genus->name != "bandits") || crew_ship.count(m->uid)) return false;
  bool far_off = rl_dist(m->pos, player->pos) > FAR_OFF;
  if (far_off && m->type->name != "settler" && m->type->name != "bandit") return false;
  int now = time.get_turn();
  Routine &r = routines[m->uid];
  r.where = to_absolute(m->pos);
  r.beds_tried = 0;
  r.no_bed.clear();
  if (r.job.empty() && (now >= r.until || now < r.last)) {
    int s = settlement_at(m->pos);
    if (s >= 0) r.town = s;
    bool works = s >= 0 && worldmap->history.settlements[s].state == SETTLEMENT_ALIVE && (m->type->name == "settler" || m->type->name == "bandit");
    bool found = false;
    if (works && (!r.load.empty() || !one_in(5))) {
      std::vector<int> trades = trades_covered(m, s);
      trades.insert(trades.begin() + (trades.empty() ? 0 : rng(0, trades.size())), trade_of(m));
      for (int i = 0; i < trades.size() && !found; i++) found = find_job(m, r, s, trades[i]);
    }
    if (found) r.kind = ROUTINE_NONE;
    else if (!far_off) pick_routine(m, r);
    else r.until = now + rng(30, 60);
  }
  r.last = now;
  if (!r.job.empty()) {
    Tripoint to = to_local(r.job[0].at);
    if (far_off && m->pos != to) {                 // where you can't see them they get there in their own time
      if (++r.away < rl_dist(m->pos, to) * 3 / 2) { m->pause(); return true; }
      r.away = 0;
      if (entities.entity_at(to) && !stand_beside(m, to_local(r.job[0].thing), to, false)) { drop_job(m, r, false); m->pause(); return true; }
      if (rl_dist(to, player->pos) > WALK_MAX) {
        Tripoint from = m->pos;
        r.job[0].at = to_absolute(to);
        m->pos = to;
        entities.index_moved(m, from);
      }
    }
    return job_turn(m, r);
  }
  if (far_off) return false;
  if (r.kind == ROUTINE_NONE) return false;
  Tripoint at = to_local(r.at);
  if (m->pos != at) {
    r.there = false;
    Entity* e = entities.entity_at(at);
    if ((e && e != m) || rl_dist(m->pos, at) > WALK_MAX + 20) {      // someone's there now
      r.until = now;
      m->pause();
      return true;
    }
    bool route = r.path.empty() || r.path_x != map->posx || r.path_y != map->posy;
    if (routine_route != now) {
      routine_route = now;
      routine_routes = 0;
    }
    if (one_in(3) || (route && ((now + m->uid) % 3 || routine_routes >= 4))) {   // no hurry; and they take turns to think
      m->pause();
      return true;
    }
    if (route) routine_routes++;
    Tripoint from = m->pos;
    bool way = burial_step(m, r, at, true);
    if (m->pos != from) r.stuck = 0;
    if (!way) {
      r.kind = ROUTINE_NONE;
      r.until = now + rng(30, 60);
      m->pause();
    }
    return true;
  }
  r.there = true;
  m->pause();
  if (r.kind == ROUTINE_FISH) {
    Item_type* fish = one_in(300) && town_stock(settlement_at(m->pos), "raw") < 30 ? ITEM_TYPES.lookup_name("raw fish") : NULL;
    if (fish) {
      Item item(fish);
      item.prep_for_generation();
      r.load.push_back(item);
      if (r.load.size() >= 3) r.until = now;                         // enough to carry home
      if (rl_dist(m->pos, player->pos) <= 15 && player->can_see(map, m->pos)) {
        add_msg("%s lands a fish.", capitalize(m->get_name_to_player()).c_str());
      }
    }
  } else if (now >= r.rest && (r.kind == ROUTINE_GARDEN || r.kind == ROUTINE_STORES || r.kind == ROUTINE_PATROL)) {
    int s = settlement_at(m->pos), kind = r.kind;                    // along the row, to the next stack, on with the round
    if (s < 0 || !find_routine(m, r, s, kind, kind == ROUTINE_PATROL ? WALK_MAX : 12)) r.rest = now + 20;
    else if (kind == ROUTINE_PATROL) r.rest = now + rng(5, 12);
  }
  return true;
}

// What they're at, for the lists: "" for nothing in particular
std::string Game::routine_text(Entity* e)
{
  std::map<int, Routine>::iterator it = routines.find(e->uid);
  if (it == routines.end() || time.get_turn() - it->second.last > 1) return "";
  Routine &r = it->second;
  if (!r.job.empty()) return job_text(r);
  if (r.kind == ROUTINE_PATROL) {
    std::string n = e->is_monster() && static_cast<Monster*>(e)->type ? static_cast<Monster*>(e)->type->name : "";
    return n == "settler" || n == "bandit" ? "" : "on patrol";
  }
  if (!r.there) return "";
  switch (r.kind) {
    case ROUTINE_FISH:   return "fishing";
    case ROUTINE_GARDEN: return "gardening";
    case ROUTINE_CRAFT:  return "working";
    case ROUTINE_STORES: return "sorting stores";
    case ROUTINE_GRAVE:  return "at a grave";
    case ROUTINE_COMPANY:
      for (std::map<int, Routine>::iterator o = routines.begin(); o != routines.end(); o++) {
        if (o->first != it->first && o->second.kind == ROUTINE_COMPANY && o->second.there &&
            time.get_turn() - o->second.last <= 1 && rl_dist(o->second.at, r.at) <= 2) return "talking";
      }
      return "resting";
  }
  return "";
}

// What's in their hands for it: the end of a tileset overlay_wielded_ id
std::string Game::routine_tool(int uid)
{
  std::map<int, Routine>::iterator it = routines.find(uid);
  if (it == routines.end() || !it->second.there || time.get_turn() - it->second.last > 1) return "";
  Routine &r = it->second;
  if (!r.job.empty()) return job_tool(r);
  if (r.kind == ROUTINE_FISH) return "fishing_rod_basic";
  if (r.kind == ROUTINE_GARDEN) return "hoe";
  if (r.kind != ROUTINE_CRAFT) return "";
  std::string n = map->get_name(to_local(r.thing));
  return n.find("anvil") != std::string::npos || n.find("forge") != std::string::npos || n.find("workbench") != std::string::npos ? "hammer" : "";
}

// "What do you do here?"  Those who trust you say (always the same answer: it's their trade); the rest don't
void Game::ask_about_work(Entity* ent)
{
  int fac = faction_of(ent);
  if (!ent->is_monster() || fac < 0 || fac >= worldmap->history.factions.size()) return;
  Monster* m = static_cast<Monster*>(ent);
  int kind = worldmap->history.factions[fac].type, standing = get_standing(fac);
  std::string who = capitalize(ent->get_name_to_player()), name = known_name(ent), said;
  if (!name.empty()) who = name;
  unsigned int h = trade_number(m) / 7;
  auto pick = [&](std::vector<std::string> v) { return v[h % v.size()]; };
  if (standing < (name.empty() ? 15 : 5)) {          // someone whose name you know takes less winning over
    said = kind == FACTION_BANDITS ? pick({ "I do whatever I like. Move.", "Who's asking? Who sent you?" }) :
           kind == FACTION_MILITARY ? pick({ "My duties are my business.", "You've no need to know that." }) :
           kind == FACTION_MEDICS ? pick({ "This and that. Are you hurt? No? Then excuse me." }) :
           kind == FACTION_TRADERS ? pick({ "I mind my own business. It pays better.", "Ask me when your credit's good here." }) :
           kind == FACTION_NOMADS ? pick({ "We don't know you well enough for that.", "Things. On boats." }) :
           pick({ "I don't know you. Ask someone else.", "I keep busy. That's all you need to know.",
                  "Folk who ask that are usually counting heads." });
    add_msg("%s: \"%s\"", who.c_str(), said.c_str());
    return;
  }
  if (m->has_post) {
    said = pick({ "I stand here. Anything dead comes up that road, it stops here.", "I keep this post till I'm relieved, and nobody's ever early.",
                  "Watching. Mostly it's gulls. I like it when it's gulls." });
  } else {
    switch (trade_of(m)) {
      case ROUTINE_FISH:
        said = pick({ "I fish. Off the shore, most days, with a rod and whatever luck I've got.",
                      "I keep the pots full. Early and late is when they bite. The rest of the day I just like the quiet.",
                      "Fishing. My hands smell of it and so does my bed." });
        break;
      case ROUTINE_GARDEN:
        said = pick({ "The gardens are mine to look after. Cabbages don't shoot at you.",
                      "I dig, I plant, I weed. Then it rains wrong and I do it again.",
                      "I grow things. Half of what you eat here had my hands on it." });
        break;
      case ROUTINE_CRAFT:
        said = kind == FACTION_MEDICS ? pick({ "I boil the bandages and hold people down. Somebody has to.", "I make up the medicines. What we can still make." }) :
               kind == FACTION_TRADERS ? pick({ "I keep the counter. Everything passes over it sooner or later.", "I mend what comes in broken and we sell it as new. Nearly new." }) :
               kind == FACTION_FAITH ? pick({ "I cook for whoever comes to the door. We don't turn people away.", "I make candles, mend benches. It's prayer too, if you do it right." }) :
               pick({ "I mend things. Nets, hinges, boots. Nobody's making new ones.", "I cook, mostly, and fix what breaks. Something always breaks.",
                      "I work with my hands. Give me a bench and a dry roof and I'm happy." });
        break;
      case ROUTINE_WOOD:
        said = pick({ "I cut wood. We burn it, we build with it, we never have enough of it.", "I'm out past the last houses with an axe, mostly. I listen more than I chop.",
                      "Trees. I take one down, I put one in. My father never bothered with the second part." });
        break;
      case ROUTINE_COOK:
        said = pick({ "I cook what comes in before it turns. Fish, mostly. Ask me about fish.", "I keep the stove going. If it's gone soft, it goes in the pot.",
                      "I feed them. They complain, and then they come back with the same bowl." });
        break;
      case ROUTINE_BUILD:
        said = pick({ "I build. Walls, roofs, doors. Something knocks them down and I build them again.", "I mend houses. Give me planks and dry weather and I'll put you up a new one.",
                      "Carpentry. Measure twice, because there's no more wood till somebody cuts it." });
        break;
      case ROUTINE_STORES:
        said = kind == FACTION_BANDITS ? pick({ "I count what we take. Then I count it again, because of who I live with.", "I mind the loot. Keep your hands where I can see them." }) :
               pick({ "I mind the stores. I know how many days of food we've got. I don't tell people.", "I count crates. If one goes missing, I hear about it." });
        break;
      default:
        said = kind == FACTION_BANDITS ? pick({ "I walk about looking like trouble. It saves having any.", "I keep an eye out for boats. Slow ones." }) :
               pick({ "I walk the rounds. Shore, lanes, gates, shore again.", "I'm on patrol. I know every loose board in this place.",
                      "I go round and see that everyone's still breathing. And that the ones who aren't stay down." });
    }
  }
  int s = m->has_post || (m->type->name != "settler" && m->type->name != "bandit") ? -1 : settlement_at(m->pos);
  std::vector<int> also = s >= 0 ? trades_covered(m, s) : std::vector<int>();
  for (int i = 0; i < also.size(); i++) {
    said += also[i] == ROUTINE_WOOD ? " I fell the trees too. Nobody else will." : also[i] == ROUTINE_CRAFT ? " I saw the planks as well. Somebody has to." :
            also[i] == ROUTINE_FISH ? " I fish a bit too, or there'd be nothing in the pot." :
            also[i] == ROUTINE_BUILD ? " And if a wall comes down, I'm the one who puts it up." : " And I do the cooking, such as it is.";
  }
  if (!m->has_post && routine_text(m) == "resting" && h % 2) said += " Not just now, though. Just now I'm sitting.";
  add_msg("%s: \"%s\"", who.c_str(), said.c_str());
}

int town_trade(Monster* m) { return trade_of(m); }
