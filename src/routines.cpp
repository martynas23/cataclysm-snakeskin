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
  if (n == "bandit") return t % 3 == 0 ? ROUTINE_FISH : t % 3 == 1 ? ROUTINE_STORES : ROUTINE_PATROL;
  if (n != "settler") return ROUTINE_PATROL;
  static const int TRADES[] = { ROUTINE_FISH, ROUTINE_GARDEN, ROUTINE_CRAFT, ROUTINE_FISH, ROUTINE_GARDEN, ROUTINE_CRAFT, ROUTINE_STORES };
  return TRADES[t % 7];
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

// A townsperson's turn with nothing to fight or flee.  False: they've nothing to do
bool Game::routine_turn(Monster* m)
{
  if (!worldmap || m->has_post || m->angry || m->pos.z != 0 || !m->type || !m->type->genus || m->type->name == "miner" ||
      (m->type->genus->name != "people" && m->type->genus->name != "bandits") || crew_ship.count(m->uid) ||
      rl_dist(m->pos, player->pos) > FAR_OFF) return false;
  int now = time.get_turn();
  Routine &r = routines[m->uid];
  if (now >= r.until || now < r.last) pick_routine(m, r);
  r.last = now;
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
    bool way = burial_step(m, r, at);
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
    if (one_in(300) && rl_dist(m->pos, player->pos) <= 15 && player->can_see(map, m->pos)) {
      add_msg("%s lands a fish.", capitalize(m->get_name_to_player()).c_str());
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
  if (!m->has_post && routine_text(m) == "resting" && h % 2) said += " Not just now, though. Just now I'm sitting.";
  add_msg("%s: \"%s\"", who.c_str(), said.c_str());
}
