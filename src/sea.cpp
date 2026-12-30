#include "game.h"
#include "navdraw.h"
#include <queue>
#include <functional>
#include "history.h"
#include "window.h"
#include "rng.h"
#include "monster.h"
#include <sstream>
#include <algorithm>
#include <cmath>

/* Snakeskin: dangers at sea - all of them happen on the map.
 *
 * Each time the boat sails into a new world tile there's a chance something
 * finds you (more in dangerous water near the mainland):
 *   storm        weather: the wind shoves the boat, waves batter the hull,
 *                crates go over the side, you can't see far
 *   drowned      the drowned dead swim out of the dark to drag you down
 *                (real monsters - fight them from the deck, or outrun them)
 *   raiders      a bandit skiff comes about and runs you down, shooting; if
 *                it gets alongside, they board and take your cargo
 *   patrol       a cutter from a faction that calls you a thief; it shoots,
 *                and if it catches you, you pay a fine or keep running
 *   flotsam      a sealed crate (furniture) floating in the water: sail onto
 *                it to haul it in - yours to sell
 * Reefs are terrain (see Submap::add_reefs): sailing over one tears the hull.
 * Crates lost over the side in a storm float where they fell (Game::adrift)
 * and can be hauled back.  Lost crates still belong to the contract: pay the
 * issuer for them, or after the deadline pay interest too, or in the end be
 * called a thief (see port.cpp).
 * At hull 0 the boat sinks and you drown.
 */

namespace {

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

std::string type_name(Entity* ent)
{
  if (!ent || !ent->is_monster()) {
    return "";
  }
  Monster* mon = static_cast<Monster*>(ent);
  return mon->type ? mon->type->name : "";
}

bool is_sea_thing(const std::string &name)
{
  return name == "drowned" || name == "raider skiff" ||
         name == "patrol cutter" || name == "merchant lugger";
}

} // namespace

// ---------------------------------------------------------------------------
// Encounters

// Chance of trouble in 10000 for a league sailed here (world_params: WP_TROUBLE)
int Game::sea_trouble_chance(Point here)
{
  int chance = 900 + worldmap->get_danger(here.x, here.y) * 10;    // one in 8 or so
  if (home_kind() != FACTION_BANDITS) chance += raid_weight(here) * 4;   // bandit waters
  chance = chance * WORLD_RULES[WP_TROUBLE] / 100;
  if (TESTING_MODE) {
    chance *= 15;                     // --test: trouble finds you fast
  }
  return chance;
}

// How likely a raid is among the things that can happen here: possible
// anywhere, thicker the nearer you are to a lair, thickest among several
int Game::raid_weight(Point here)
{
  History &h = worldmap->history;
  int w = 0;
  bool any = false;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE || h.factions[set.faction].type != FACTION_BANDITS) continue;
    any = true;
    int reach = h.reach_of(s) * 2, d = rl_dist(here, set.pos);
    if (d < reach) w += 110 * (reach - d) / reach * (reach - d) / reach;
  }
  return any ? 4 + std::min(130, w) : 0;
}

void Game::sea_tick()
{
  if (!aboard || !worldmap) {
    return;
  }
  Point here = player_world_tile();
  if (here == last_sea_tile) {
    return;
  }
  last_sea_tile = here;
  sea_calm++;
  if (port_here() != -1 || worldmap->get_altitude(here.x, here.y) > 0 ||
      sea_calm < 3) {
    return;   // no trouble in harbor, over shallows, or right after trouble
  }
  if (rng(1, 10000) > sea_trouble_chance(here)) {
    return;
  }
  sea_calm = 0;
  sea_encounter();
}

// A water tile (local coords) between min_d and max_d from the boat
Tripoint Game::find_sea_spot(int min_d, int max_d)
{
  for (int tries = 0; tries < 200; tries++) {
    int d = rng(min_d, max_d);
    int dx = rng(-d, d), dy = rng(-d, d);
    if (std::max(abs(dx), abs(dy)) < min_d) {
      continue;
    }
    Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
    if (map->has_flag(TF_WATER, p) && !entities.entity_at(p) &&
        map->get_name(p) != "reef" && !boat_occupies(p)) {
      return p;
    }
  }
  return Tripoint(-1, -1, -1);
}

bool Game::spawn_sea_monster(std::string name, int min_d, int max_d)
{
  Monster_type* type = MONSTER_TYPES.lookup_name(name);
  if (!type) {
    return false;
  }
  Tripoint p = find_sea_spot(min_d, max_d);
  if (p.x == -1) {
    return false;
  }
  Monster* mon = new Monster(type);
  mon->pos = p;
  entities.add_entity(mon);
  last_sea_spawn = mon->uid;
  return true;
}

// Snakeskin: a spot on the water just past the edge of the view (and out of
// sight), for things that sail in rather than pop up in front of you
Tripoint Game::find_sea_spot_offscreen()
{
  const int N = MAP_SIZE * SUBMAP_SIZE;
  int cols, rows;
  view_cells(cols, rows);
  int hx = cols / 2 + 1, hy = rows / 2 + 1;
  for (int tries = 0; tries < 400; tries++) {
    int dx = rng(-(hx + 10), hx + 10), dy = rng(-(hy + 10), hy + 10);
    int past = std::max(abs(dx) - hx, abs(dy) - hy);
    if (past < 2) continue;                    // still on screen
    Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
    if (p.x < 2 || p.y < 2 || p.x >= N - 2 || p.y >= N - 2) continue;
    if (!map->has_flag(TF_WATER, p) || entities.entity_at(p) ||
        map->get_name(p) == "reef" || boat_occupies(p)) continue;
    if (tries < 300 && player_sees(p)) continue;
    return p;
  }
  return Tripoint(-1, -1, -1);
}

bool Game::spawn_sea_monster_offscreen(std::string name)
{
  Monster_type* type = MONSTER_TYPES.lookup_name(name);
  Tripoint p = type ? find_sea_spot_offscreen() : Tripoint(-1, -1, -1);
  if (p.x == -1) {
    return false;
  }
  Monster* mon = new Monster(type);
  mon->pos = p;
  entities.add_entity(mon);
  last_sea_spawn = mon->uid;
  return true;
}

// Snakeskin: is the last thing spawned at sea where you can see it?
static bool spawn_seen()
{
  Entity* e = GAME.entities.lookup_uid(GAME.last_sea_spawn);
  return e && GAME.player_sees(e->pos);
}

// "To the north" for something out of sight
static std::string toward(Tripoint p)
{
  Direction_full d = get_general_direction(GAME.player->pos, p);
  return d == DIRFULL_NULL ? std::string("close by") :
         "to the " + Direction_name(d);
}

// Snakeskin: raiders - a real boat out of the gang's nearest lair (a hull
// you can see, crewed by the gang), coming in from over the horizon.
// bandit_fac < 0: the nearest gang.
bool Game::send_raiders(int bandit_fac)
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  int lair = -1, lair_d = 9999;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
    int f = h.settlements[s].faction;
    if (bandit_fac >= 0 ? f != bandit_fac : h.factions[f].type != FACTION_BANDITS) continue;
    int d = rl_dist(here, h.settlements[s].pos);
    if (d < lair_d) { lair_d = d; lair = s; }
  }
  int before = next_ship_id;
  if (lair < 0 || !spawn_ship(SHIP_BANDIT, lair, false) || !ships.count(before)) {
    return false;
  }
  raider_faction = h.settlements[lair].faction;
  Ship_info &si = ships[before];
  si.dest = Point(to_absolute(player->pos).x, to_absolute(player->pos).y);
  si.goal = Point(-1, -1);
  add_msg("<c=ltred>Somewhere %s, an outboard motor opens up.<c=/>",
          toward(to_local(si.pos)).c_str());
  return true;
}

void Game::sea_encounter()
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  int danger = worldmap->get_danger(here.x, here.y);

// Nearest bandit lair, and any harbor of a faction that wants you hanged
  int bandit_dist = 999, bandit_fac = -1;
  patrol_faction = -1;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE) {
      continue;
    }
    int d = rl_dist(here, set.pos);
    if (h.factions[set.faction].type == FACTION_BANDITS) {
      if (d < bandit_dist) {
        bandit_dist = d;
        bandit_fac = set.faction;
      }
    } else if (d <= 25 && get_standing(set.faction) <= -40) {
      patrol_faction = set.faction;
    }
  }

  int w_storm = (storm_left > 0 ? 0 : 22), w_dead = 12 + danger / 2;
  int w_raid = (bandit_fac == -1) ? 0 : raid_weight(here);
  bool bandit = (home_kind() == FACTION_BANDITS);
  if (bandit) w_raid = 0;             // your own kind leave you be
  int owner = merchant_owner(here);
  int w_merchant = (owner == -1) ? 0 : bandit ? 30 : 10;
  int w_patrol = (patrol_faction == -1) ? 0 : 35;
  int w_flot = 5;                     // Snakeskin: a lone crate is a rare find
// Snakeskin: the quieter things that happen at sea
  int w_castaway = 8, w_bottle = 10, w_derelict = 8, w_shoal = 8,
      w_fog = (fog_left > 0 ? 0 : 8), w_beast = 5, w_trader = 7;
  w_storm = (storm_left > 0 ? 0 : 14);
  int roll = rng(1, w_storm + w_dead + w_raid + w_patrol + w_flot + w_castaway +
                    w_bottle + w_derelict + w_shoal + w_fog + w_beast +
                    w_trader + w_merchant);

  if ((roll -= w_merchant) <= 0) {
    spawn_merchant(owner);         // she sails in; you'll see her come
    return;
  }

  if ((roll -= w_castaway) <= 0) {
    if (drift_in(DRIFT_RAFT)) {
      add_msg("<c=ltcyan>Somewhere %s, someone is shouting for help.<c=/>",
              toward(to_local(drifters.back().pos)).c_str());
    } else {
      drift_in(DRIFT_BOTTLE);          // too close to land for anyone to be lost here
    }
    return;
  }
  if ((roll -= w_bottle) <= 0) {
    drift_in(DRIFT_BOTTLE);
    return;
  }
  if ((roll -= w_derelict) <= 0) {
    drift_in(DRIFT_WRECK);
    return;
  }
  if ((roll -= w_shoal) <= 0) {
    int nets = boat_part_count("net");
    if (nets > 0) {
      Item_type* fish = ITEM_TYPES.lookup_name("raw fish");
      int got = 0;
      for (int i = 0; fish && i < 2 + nets; i++) {
        Item it(fish);
        if (player->add_item(it)) got++;
      }
      add_msg("<c=ltcyan>Gulls dive on a shoal boiling at the surface. You "
              "run the net through it and haul in %d fish.<c=/>", got);
    } else {
      add_msg("Gulls dive screaming on a shoal boiling at the surface. With "
              "a fishing net you'd eat well tonight.");
    }
    return;
  }
  if ((roll -= w_fog) <= 0) {
    fog_left = rng(HOURS(1) / 2, HOURS(1));
    add_msg("<c=ltgray>A fog bank rolls over the water. You can barely see "
            "your own bow.<c=/>");
    return;
  }
  if ((roll -= w_beast) <= 0) {
    if (one_in(3)) {
      damage_hull(rng(1, 3), "Something huge rises under the keel and the "
                  "whole boat lurches!");
    } else {
      add_msg("<c=ltblue>A long grey back breaks the surface beside you, "
              "blows, and slides under again. Whatever it was, it was bigger "
              "than the %s.<c=/>", boat.name.c_str());
    }
    return;
  }
  if ((roll -= w_trader) <= 0) {
    if (owner != -1) spawn_merchant(owner);   // a trader's lugger comes to hail you
    return;
  }

  if ((roll -= w_storm) <= 0) {
    storm_left = rng(HOURS(1) / 2, HOURS(1) + HOURS(1) / 2);
    const int dirs[8][2] = { {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1},
                             {0,-1}, {1,-1} };
    int d = rng(0, 7);
    wind_dx = dirs[d][0];
    wind_dy = dirs[d][1];
    add_msg("<c=ltblue>The sky goes the colour of a bruise. A storm is "
            "coming in hard from the %s!<c=/>",
            direction_to(Point(wind_dx, wind_dy), Point(0, 0)).c_str());
    return;
  }

  if ((roll -= w_dead) <= 0) {
    int n = rng(2, 3) + danger / 30, made = 0;
    for (int i = 0; i < n; i++) {
      made += (spawn_sea_monster("drowned", 4, 7) && spawn_seen()) ? 1 : 0;
    }
    if (made > 0) {                      // only if you see one surface
      add_msg("<c=ltred>Grey shapes break the surface around you. The "
              "drowned dead are swimming for the %s.<c=/>", boat.name.c_str());
    }
    return;
  }

  if ((roll -= w_raid) <= 0) {
    send_raiders(bandit_fac);
    return;
  }

  if ((roll -= w_patrol) <= 0) {
    if (spawn_sea_monster_offscreen("patrol cutter")) {
      cutter_faction[last_sea_spawn] = patrol_faction;   // whose cutter it is
      Entity* cu = entities.lookup_uid(last_sea_spawn);
      if (spawn_seen()) {
        add_msg("<c=yellow>A cutter flying the colours of %s comes up on your "
                "quarter. \"Heave to, %s!\"<c=/>",
                h.factions[patrol_faction].name.c_str(),
                grudge_text(patrol_faction, 0).c_str());
      } else if (cu) {
        add_msg("<c=yellow>A hail comes across the water from %s: \"Heave to, %s!\"<c=/>",
                toward(cu->pos).c_str(), grudge_text(patrol_faction, 0).c_str());
      }
    }
    return;
  }

  drift_in(DRIFT_CRATE);
}

// ---------------------------------------------------------------------------
// Things adrift: they're out there before you see them.  Each is put down past
// the edge of the view, somewhere ahead of the bow, and you hear of it only
// when it comes into sight.

// Open water off the view and roughly ahead, with `clear` tiles free all round
// (offshore: no land in the world tiles round it, so nobody could have swum in)
Tripoint Game::find_drift_spot(int clear, bool offshore)
{
  const int N = MAP_SIZE * SUBMAP_SIZE;
  int cols, rows;
  view_cells(cols, rows);
  int hx = cols / 2 + 1, hy = rows / 2 + 1;
  float bl = std::sqrt((float)(boat.headx * boat.headx + boat.heady * boat.heady));
  for (int tries = 0; tries < 600; tries++) {
    int dx = rng(-(hx + 14), hx + 14), dy = rng(-(hy + 14), hy + 14);
    if (std::max(abs(dx) - hx, abs(dy) - hy) < clear + 2) continue;   // on screen
    float dl = std::sqrt((float)(dx * dx + dy * dy));
    if (tries < 400 && bl > 0 &&
        (dx * boat.headx + dy * boat.heady) / (dl * bl) < 0.85f) continue;
    Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
    if (p.x < 12 || p.y < 12 || p.x >= N - 12 || p.y >= N - 12) continue;
    bool ok = true;
    for (int x = -clear; x <= clear && ok; x++) {
      for (int y = -clear; y <= clear && ok; y++) {
        Tripoint q(p.x + x, p.y + y, p.z);
        ok = map->has_flag(TF_WATER, q) && map->get_name(q) != "reef" &&
             !map->furniture_at(q) && !entities.entity_at(q) && !boat_occupies(q) && !ship_at(q);
      }
    }
    if (ok && offshore) {
      Tripoint a = to_absolute(p);
      int wx = a.x / SUBMAP_SIZE, wy = a.y / SUBMAP_SIZE;
      int far_off = tries < 300 ? 3 : 2;       // leagues of open sea all round
      for (int x = -far_off; x <= far_off && ok; x++) {
        for (int y = -far_off; y <= far_off && ok; y++) {
          int tx = wx + x, ty = wy + y;
          if (tx < 0 || ty < 0 || tx >= WORLDMAP_SIZE || ty >= WORLDMAP_SIZE) continue;
          ok = worldmap->get_altitude(tx, ty) <= 0;
        }
      }
    }
    if (ok) return p;
  }
  return Tripoint(-1, -1, -1);
}

bool Game::drift_in(int kind)
{
  const char* names[] = { "floating crate", "castaway raft", "message bottle", "floating crate" };
  Furniture_type* type = FURNITURE_TYPES.lookup_name(names[kind]);
  Tripoint p = find_drift_spot(kind == DRIFT_WRECK ? 3 : 0, kind == DRIFT_RAFT);
  if (p.x == -1 || !type) {
    return false;
  }
  Drifter dr;
  dr.pos = to_absolute(p);
  dr.kind = kind;
  dr.ship = -1;
  auto float_one = [&](Tripoint at) {
    Furniture f;
    f.set_type(type);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, at);
  };
  if (kind != DRIFT_WRECK) {
    float_one(p);
    drifters.push_back(dr);
    return true;
  }
// A fishing boat on her side: a real hull, nobody at the helm, almost full of
// water, with what was on her deck floating round her
  Ship_info si;
  si.faction = si.home = -1;
  si.kind = SHIP_FISHER;
  si.cls = one_in(3) ? 0 : 2;
  si.pos = dr.pos;
  bool ew = one_in(2);
  si.hx = ew ? (one_in(2) ? 1 : -1) : 0;
  si.hy = ew ? 0 : (one_in(2) ? 1 : -1);
  si.dest = Point(si.pos.x, si.pos.y);
  si.goal = Point(-1, -1);
  si.next_move = 0;
  si.sated = si.angry = si.owned = si.fetch = si.recall = false;
  si.derelict = true;
  si.stuck = si.fetch_stuck = si.shore_quiet = 0;
  si.best_d = 999999;
  si.hull_max = si.cls == 2 ? 90 : 40;
  si.hull = si.hull_max / 6;
  const char* stores[] = { "raw fish", "rope", "rag", "water" };
  for (int k = 0; k < 4; k++) {
    Item_type* it = ITEM_TYPES.lookup_name(stores[k]);
    if (!it || !one_in(2)) continue;
    Item item(it);
    item.prep_for_generation();
    si.hold.push_back(item);
  }
  dr.ship = next_ship_id++;
  ships[dr.ship] = si;
  int made = 0, want = rng(1, 2);
  for (int i = 0; i < 40 && made < want; i++) {
    Tripoint c(p.x + rng(-3, 3), p.y + rng(-3, 3), p.z);
    if (!map->has_flag(TF_WATER, c) || map->furniture_at(c) || ship_at(c)) continue;
    float_one(c);
    made++;
  }
  if (one_in(2)) {                       // her crew never left her
    Monster_type* mt = MONSTER_TYPES.lookup_name("drowned");
    std::vector<Tripoint> hull = ship_tiles(p, si, si.hx, si.hy);
    int n = rng(1, 2);
    for (int i = 0; mt && i < n; i++) {
      Tripoint at = hull[rng(0, hull.size() - 1)];
      if (entities.entity_at(at)) continue;
      Monster* mon = new Monster(mt);
      mon->pos = at;
      entities.add_entity(mon);
    }
  }
  drifters.push_back(dr);
  return true;
}

void Game::drift_sighted()
{
  if (drifters.empty()) return;
  int cols, rows;
  view_cells(cols, rows);
  for (int i = 0; i < (int)drifters.size(); i++) {
    Drifter dr = drifters[i];
    Tripoint p = to_local(dr.pos);
    int d = rl_dist(player->pos, p);
    bool gone = d > 120;
    if (dr.kind == DRIFT_WRECK) gone = gone || !ships.count(dr.ship);
    else gone = gone || (d < 100 && !map->furniture_at(p));
    if (!gone) {
      if (abs(p.x - player->pos.x) > cols / 2 || abs(p.y - player->pos.y) > rows / 2 ||
          (dr.kind == DRIFT_BOTTLE && d > 10) || !player_sees(p)) continue;
      if (dr.kind == DRIFT_WRECK) {
        bool dead = false;
        for (std::list<Entity*>::iterator it = entities.instances.begin();
             it != entities.instances.end() && !dead; it++) {
          dead = type_name(*it) == "drowned" && !(*it)->dead && ship_covering((*it)->pos) == dr.ship;
        }
        add_msg("<c=yellow>A fishing boat wallows on her side, half sunk, her cargo "
                "spilled across the water.%s<c=/>",
                dead ? " Her crew are still aboard - and still moving." : "");
      } else if (dr.kind == DRIFT_RAFT) {
        add_msg("<c=ltcyan>Someone's waving from a raft lashed out of doors and "
                "barrels. A castaway!<c=/>");
      } else if (dr.kind == DRIFT_BOTTLE) {
        add_msg("Something glints on the swell - a corked bottle with paper inside.");
      } else {
        add_msg("A sealed crate rides low on the swell.");
      }
    }
    drifters.erase(drifters.begin() + i);
    i--;
  }
}

// ---------------------------------------------------------------------------
// Every turn

void Game::sea_update()
{
  if (!worldmap || !player || game_over) {
    return;
  }
  drift_sighted();
  if (fog_left > 0 && --fog_left == 0) {
    add_msg("The fog thins and lifts.");
  }
  History &h = worldmap->history;

// Storms
  if (storm_left > 0) {
    storm_left--;
    if (storm_left == 0) {
      add_msg("<c=ltblue>The storm blows itself out.<c=/>");
    } else if (aboard) {
      set_temp_light_level(6);
      if (one_in(4)) {   // the wind shoves the boat
        int nx = player->pos.x + wind_dx, ny = player->pos.y + wind_dy;
        Tripoint t(nx, ny, player->pos.z);
        boat_try_move(wind_dx, wind_dy, boat.headx, boat.heady, false, NULL);
      }
      if (rng(1, 1000) <= 10) {
        damage_hull(rng(1, 3), "A wave slams into the hull.");
      }
      if (rng(1, 1000) <= 2 && hold_used() > 0) {
        int lost = lose_cargo(1);
        add_msg("<c=ltred>A crate breaks loose and goes over the side!%s<c=/>",
                cargo_loss_text(lost).c_str());
      }
    }
  }

// Things at sea
  std::list<Entity*>::iterator it = entities.instances.begin();
  while (it != entities.instances.end()) {
    Entity* ent = *it;
    std::string name = type_name(ent);
    if (!is_sea_thing(name) || ent->dead) {
      it++;
      continue;
    }
    int d = aboard ? hull_distance(ent->pos) : rl_dist(ent->pos, player->pos);
    bool gone = false;
    if (d > 45) {
      gone = true;            // left behind
    } else if (name == "merchant lugger") {
      merchant_tick(ent, d, gone);
    } else if (name == "drowned" && aboard && d <= 1 && one_in(8)) {
      damage_hull(1, "A drowned thing claws at the planks.");
    } else if (name == "raider skiff") {
      if (d > 4 && one_in(60)) {   // a long chase isn't worth their fuel
        add_msg("The raider skiff sheers off and gives up the chase.");
        gone = true;
      } else if (aboard && d <= 12 && d > 1 && rng(1, 100) <= 6) {
        damage_hull(rng(1, 3), "Rifle rounds splinter the gunwale.");
      }
      if (aboard && d <= 1 && one_in(2)) {   // alongside: they board
        std::string gang = (raider_faction >= 0 ?
                            h.factions[raider_faction].name :
                            std::string("The raiders"));
        if (hold_used() > 0) {
          int taken = seize_cargo(std::max(1, (int)(hold_used() *
                                                    rng(50, 100) / 100)));
          add_msg("<c=ltred>%s swarm over the side and take %d %s, then "
                  "cast off laughing.%s<c=/>", gang.c_str(), taken,
                  taken == 1 ? "crate" : "crates",
                  cargo_loss_text(taken).c_str());
        } else {
          int taken = cash / 2;
          cash -= taken;
          add_msg("<c=ltred>%s board you, find an empty hold, and take $%d "
                  "instead.<c=/>", gang.c_str(), taken);
        }
        gone = true;
      }
    } else if (name == "patrol cutter") {
      if (d > 4 && one_in(80)) {
        add_msg("The cutter turns back for its harbor.");
        gone = true;
      } else if (aboard && d <= 14 && d > 1 && rng(1, 100) <= 5) {
        damage_hull(rng(2, 5), "The cutter's deck gun hammers your hull.");
      }
// Each cutter remembers whose it is, and asks once in a while, not every turn
      int pf = cutter_faction.count(ent->uid) ? cutter_faction[ent->uid] :
                                                patrol_faction;
      bool may_ask = !cutter_asked.count(ent->uid) ||
                     time.get_turn() >= cutter_asked[ent->uid];
      if (aboard && d <= 1 && pf >= 0 && may_ask) {
        int fine = 40 + std::max(0, -get_standing(pf)) * 2;
        std::string fac = h.factions[pf].name;
        draw_all();
        if (cash >= fine &&
            query_yn("The cutter comes alongside. %s demand $%d for %s. "
                     "Pay?", capitalize(fac).c_str(), fine,
                     grudge_text(pf, 2).c_str())) {
          cash -= fine;
          change_standing(pf, 25, false);
          add_msg("You pay %s $%d. They let you go - for now.", fac.c_str(),
                  fine);
          gone = true;
        } else {
          cutter_asked[ent->uid] = time.get_turn() + 60;
          add_msg("<c=yellow>\"Then we'll take it out of your hide.\"<c=/>");
        }
      }
    }
    if (gone && !game_over) {
      it = entities.erase(it);   // keeps the pool's bookkeeping right
      delete ent;
    } else {
      it++;
    }
  }
}

void Game::haul_flotsam()
{
  if (hold_used() >= boat.hold_max) {
    add_msg("Your hold is full; the crate bumps along the hull and drifts "
            "away.");
    return;
  }
  if (one_in(5)) {
    add_msg("It's stove in and empty, and a swollen body is tangled in its ropes. "
            "You let them both drift.");
    return;
  }
// Snakeskin: most of what floats is worthless by the time you reach it, and
// what's left is mostly cheap
  if (rng(1, 100) <= 40) {
    const char* junk[] = { "It's stove in and full of seawater - nothing worth keeping.",
                           "Waterlogged rubbish. You let it drift.",
                           "Rotten fish and broken glass. You push it off with the boathook." };
    add_msg("%s", junk[rng(0, 2)]);
    return;
  }
  const char* goods[] = { "salvage", "food", "fuel", "medical supplies",
                          "liquor" };
  int values[] = { 60, 40, 80, 120, 90 };
  const int weight[] = { 40, 30, 15, 5, 10 };
  int k = 0, r = rng(1, 100);
  while (k < 4 && (r -= weight[k]) > 0) k++;
  Contract c;
  c.cargo = goods[k];
  c.crates = 1;
  c.lost = 0;
  c.value = values[k];
  c.from = c.to = -1;
  c.faction = -1;
  c.pay = 0;
  c.deadline = 2000000000;
  c.overdue = false;
  contracts.push_back(c);
  player->check_mission(MISSION_SALVAGE, "flotsam");
  quest_event(QUEST_SALVAGE, "");
  add_msg("<c=ltgreen>You haul in a crate of %s.<c=/>", goods[k]);
}

void Game::check_flotsam(Tripoint local)
{
  Furniture* f = map->furniture_at(local);
  Tripoint fa = to_absolute(local);
  std::map<Point, Adrift_crate, Pointcomp>::iterator lost =
    adrift.find(Point(fa.x, fa.y));
  if (lost != adrift.end() && (!f || f->get_name() != "floating crate")) {
    adrift.erase(lost);                  // smashed or dragged off: gone
    lost = adrift.end();
  }
  if (lost != adrift.end()) {            // one of yours, lost over the side
    if (boat.exists && hold_used() >= boat.hold_max) {
      add_msg("Your hold is full; the crate bumps along the hull.");
      return;
    }
    Adrift_crate ad = lost->second;
    adrift.erase(lost);
    map->clear_furniture(local);
    recover_crate(ad);
  } else if (f && f->get_name() == "floating crate") {
    map->clear_furniture(local);
    haul_flotsam();
  } else if (f && f->get_name() == "castaway raft") {
    map->clear_furniture(local);
    rescue_castaway();
  } else if (f && f->get_name() == "message bottle") {
    map->clear_furniture(local);
    read_bottle();
  }
}

// A castaway: grateful, and they know these waters
void Game::rescue_castaway()
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  const char* kit[] = { "water", "rope", "9mm", "bandages", "lighter",
                        "hunting knife" };
  Item_type* t = ITEM_TYPES.lookup_name(kit[rng(0, 5)]);
  std::string gift;
  if (t) {
    Item it(t);
    it.prep_for_generation();
    gift = it.get_name();
    if (!player->add_item(it)) map->add_item(it, player->pos);
  }
// They point you at the nearest harbor you don't know yet
  int best = -1, best_d = 9999;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE || known_harbors.count(s)) continue;
    int d = rl_dist(here, set.pos);
    if (d < best_d) { best_d = d; best = s; }
  }
  add_msg("<c=ltgreen>You haul a half-drowned fisherman over the side. He "
          "presses his %s on you - all he has.<c=/>", gift.c_str());
  if (best != -1) {
    know_harbor(best);
    reveal_chart(h.settlements[best].pos, 3, true);
    add_msg("\"I'm from %s, %d leagues %s. If you're ever there, they'll "
            "remember you.\"",
            h.settlements[best].name.c_str(), best_d,
            direction_to(here, h.settlements[best].pos).c_str());
    change_standing(h.settlements[best].faction, 8, false);
  }
  player->gain_experience(30);
}

// Water ripples: vary the sea's glyphs by world position (drifting slowly
// with time) so you can see yourself moving; and a wake behind the boat.
void Game::draw_sea_overlay()
{
  if (!w_map || !player) {
    return;
  }
  int winx = w_map->sizex(), winy = w_map->sizey();
  int turn = time.get_turn();
  bool tiles = (TILES_MODE && tiles_ready());   // tiles draw their own water
  for (int x = 0; !tiles && x < winx; x++) {
    for (int y = 0; y < winy; y++) {
      if (w_map->glyphat(x, y).symbol != '~') {
        continue;   // not showing water here (unseen, or something on it)
      }
      Tripoint loc(player->pos.x + x - winx / 2, player->pos.y + y - winy / 2,
                   player->pos.z);
// Only open sea gets ripples; take the colour from the terrain itself
// (glyphat's colours don't map back to nc_color reliably).
      std::string ter = map->get_name(loc);
      if (ter != "deep salt water" && ter != "shallow salt water" &&
          ter != "deep water" && ter != "shallow water") {
        continue;
      }
      Terrain* t = TERRAIN.lookup_name(ter);
      if (!t) {
        continue;
      }
      glyph g = t->sym;
      Tripoint a = to_absolute(loc);
      unsigned int hsh = (unsigned int)(a.x * 73856093) ^
                         (unsigned int)(a.y * 19349663);
      int v = (int)((hsh % 1000) + turn / 5) % 9;
      if (v == 0) {
        w_map->putglyph(x, y, glyph('~', c_ltcyan, g.bg));
      } else if (v == 4) {
        w_map->putglyph(x, y, glyph('-', g.fg, g.bg));
      } else if (v == 7) {
        w_map->putglyph(x, y, glyph(' ', g.fg, g.bg));
      }
    }
  }
  if (aboard && at_helm && boat.exists && !tiles) {   // the steering cursor
    int sx = steer_hx, sy = steer_hy;
    if (sx == 0 && sy == 0) { sx = boat.headx; sy = boat.heady; }
    Tripoint deck = to_local(boat.pos);
    int d = BOAT_CLASSES[boat.cls].length / 2 + 2;
    put_map_glyph(Tripoint(deck.x + sx * d, deck.y + sy * d, deck.z),
                  glyph('X', c_ltcyan, c_black));
  }
  if (!aboard || tiles) {    // tiles draw the wake as foam
    return;
  }
  for (int i = 0; i < wake.size(); i++) {
    Tripoint loc = to_local(wake[i]);
    if (loc.z != player->pos.z || !map->has_flag(TF_WATER, loc) ||
        entities.entity_at(loc) || map->furniture_at(loc)) {
      continue;
    }
    bool fresh = (i >= (int)wake.size() - 3);
    put_map_glyph(loc, glyph(fresh ? '~' : '-', fresh ? c_white : c_ltgray,
                             c_black));
  }
}

// The HUD minimap, centered on you, with harbors, your route and target
void Game::update_minimap(cuss::element* minimap)
{
  ensure_chart();
// Snakeskin: in pixels when we can (draw_pixel_minimap, after the HUD is
// drawn); the element is blanked so the text map doesn't show through
  if (pixel_screen_ok()) {
    mm_on = true;
    mm_x = minimap->posx;
    mm_y = minimap->posy;
    mm_w = minimap->sizex;
    mm_h = minimap->sizey;
    for (int x = 0; x < mm_w; x++) {
      for (int y = 0; y < mm_h; y++) {
        minimap->set_data(glyph(' ', c_black, c_black), x, y);
      }
    }
    return;
  }
  mm_on = false;
  History &h = worldmap->history;
  Point here = player_world_tile();
  int sx = minimap->sizex, sy = minimap->sizey;
  int cx = here.x - sx / 2, cy = here.y - sy / 2;
  Point target(-9, -9);
  if (nav_target >= 0) {
    target = h.settlements[nav_target].pos;
  }
  for (int x = 0; x < sx; x++) {
    for (int y = 0; y < sy; y++) {
      int tx = cx + x, ty = cy + y;
      glyph g = worldmap->chart_glyph(tx, ty);
      Point p(tx, ty);
      for (int i = 0; i < contracts.size(); i++) {
        if (contracts[i].to >= 0 && contracts[i].crates > 0 &&
            h.settlements[contracts[i].to].pos == p) {
          g = glyph('!', c_yellow, c_black);
        }
      }
      if (p == target) {
        g = glyph('X', c_pink, c_black);
      }
      if (tx == here.x && ty == here.y) {
        g = glyph('@', c_white, aboard ? c_blue : c_black);
      }
      minimap->set_data(g, x, y);
    }
  }
}

// ---------------------------------------------------------------------------
// Cargo and hull

int Game::lose_cargo(int crates)
{
  int lost = 0;
  while (crates > 0 && hold_used() > 0) {
    std::vector<int> stacks;
    for (int i = 0; i < contracts.size(); i++) {
      if (contracts[i].crates > 0) stacks.push_back(i);
    }
    Contract &c = contracts[stacks[rng(0, stacks.size() - 1)]];
    c.crates--;
    c.lost++;
    crates--;
    lost++;
    float_crate(c);
  }
// Your own goods leave the books; contract cargo stays owed
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].crates == 0) {
      contracts.erase(contracts.begin() + i);
      i--;
    }
  }
  return lost;
}

// The crate that just went over bobs up near the hull, still whose it was
bool Game::float_crate(const Contract &c)
{
  Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
  if (!crate) return false;
  for (int tries = 0; tries < 30; tries++) {
    Tripoint p = find_sea_spot(1, 3);
    if (p.x == -1) return false;
    Tripoint a = to_absolute(p);
    if (map->furniture_at(p) || ship_at(p) || adrift.count(Point(a.x, a.y))) {
      continue;
    }
    Furniture f;
    f.set_type(crate);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, p);
    Adrift_crate ad;
    ad.cargo = c.cargo;
    ad.value = c.value;
    ad.from = c.from;
    ad.to = c.to;
    ad.faction = c.faction;
    adrift[Point(a.x, a.y)] = ad;
    return true;
  }
  return false;
}

// Back aboard: into the load it was lost from, if that's still on the books
// (else it's paid for or written off, and yours)
void Game::recover_crate(const Adrift_crate &a)
{
  for (int i = 0; a.faction >= 0 && i < contracts.size(); i++) {
    Contract &c = contracts[i];
    if (c.faction == a.faction && c.to == a.to && c.from == a.from &&
        c.cargo == a.cargo && c.lost > 0) {
      c.crates++;
      c.lost--;
      add_msg("<c=ltgreen>You haul the lost crate of %s back aboard.<c=/>",
              a.cargo.c_str());
      return;
    }
  }
  int own = -1;
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].cargo == a.cargo) own = i;
  }
  if (own == -1) {
    Contract c;
    c.cargo = a.cargo;
    c.value = a.value;
    c.deadline = 2000000000;
    contracts.push_back(c);
    own = contracts.size() - 1;
  }
  contracts[own].crates++;
  add_msg("<c=ltgreen>You haul your crate of %s back aboard.<c=/>",
          a.cargo.c_str());
}

// Take the most valuable crates first (raiders know what they want)
int Game::seize_cargo(int crates)
{
  int taken = 0;
  while (crates > 0 && hold_used() > 0) {
    int best = -1;
    for (int i = 0; i < contracts.size(); i++) {
      if (contracts[i].crates > 0 &&
          (best == -1 || contracts[i].value > contracts[best].value)) {
        best = i;
      }
    }
    contracts[best].crates--;
    contracts[best].lost++;
    crates--;
    taken++;
  }
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].crates == 0) {
      contracts.erase(contracts.begin() + i);
      i--;
    }
  }
  return taken;
}

std::string Game::cargo_loss_text(int lost)
{
  bool owed = false;
  for (int i = 0; i < contracts.size(); i++) {
    owed = owed || (contracts[i].lost > 0 && contracts[i].faction >= 0);
  }
  if (lost <= 0 || !owed) {
    return "";
  }
  return std::string(" Whoever hired you will still expect ") +
         (lost == 1 ? "it." : "them.");
}

void Game::damage_hull(int amount, std::string why)
{
  if (game_over) {
    return;
  }
  boat.hull -= amount;
  add_msg("<c=ltred>%s The %s takes %d damage (hull %d/%d).<c=/>", why.c_str(),
          boat.name.c_str(), amount, std::max(0, boat.hull), boat.hull_max);
  if (boat.hull <= 0) {
    boat.hull = 0;
    draw_all();
    boat_sunk();                              // swim.cpp: into the water
  }
}

// ---------------------------------------------------------------------------
// Navigation: mark a harbor on the chart.  The chart (M) and minimap ring it,
// and the HUD gives its distance and bearing; no route - you find the way.


bool Game::set_nav_target(int s, bool quiet)
{
  nav_target = -1;
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size()) {
    return false;
  }
  Point start = player_world_tile(), goal = h.settlements[s].pos;
  nav_target = s;
  know_harbor(s);
  if (!quiet) add_msg("<c=ltblue>You mark %s on your chart (M): %d leagues %s.<c=/>",
          h.settlements[s].name.c_str(), rl_dist(start, goal),
          direction_to(start, goal).c_str());
  return true;
}

std::string Game::nav_heading()
{
  if (nav_target < 0 || !worldmap) {
    return "";
  }
  History &h = worldmap->history;
  Point here = player_world_tile();
  if (port_here() == nav_target) {         // made it
    nav_target = -1;
    return "";
  }
// Where it lies as the crow flies; finding the way there is up to you
  Point goal = h.settlements[nav_target].pos;
  return h.settlements[nav_target].name + " " + num(rl_dist(here, goal)) +
         " lg " + direction_to(here, goal);
}



// ---------------------------------------------------------------------------
// Rough water.  Seaworthiness is the boat's class (skiff 0 .. coaster 3) plus
// its plating; heavy seas need 2, the storm belt 4.  A boat that isn't up to
// it takes a beating every few tiles.

int Game::seaworthiness()
{
  return boat_rank(boat.cls) + boat.plating;
}

// Snakeskin: can your boat get from a harbor (world tile) to within radius of
// a target over sea she's built for?  Heavy seas need 2, the storm belt 4.
// One flood over the world's sea tiles, kept until you move on or refit.
bool Game::sea_reachable(Point from, Point target, int radius)
{
  if (!worldmap) return true;
  const int W = WORLDMAP_SIZE;
  int worth = seaworthiness();
  if (from != sea_reach_from || worth != sea_reach_worth ||
      sea_reach.size() != W * W) {
    sea_reach_from = from;
    sea_reach_worth = worth;
    sea_reach.assign(W * W, 0);
    std::vector<int> q;
    for (int dx = -2; dx <= 2; dx++) {     // the water off the harbor
      for (int dy = -2; dy <= 2; dy++) {
        int x = from.x + dx, y = from.y + dy;
        if (x < 0 || y < 0 || x >= W || y >= W) continue;
        q.push_back(x * W + y);
        sea_reach[x * W + y] = 1;
      }
    }
    for (int i = 0; i < q.size(); i++) {
      int x = q[i] / W, y = q[i] % W;
      for (int k = 0; k < 8; k++) {
        const int ox[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, oy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
        int nx = x + ox[k], ny = y + oy[k];
        if (nx < 0 || ny < 0 || nx >= W || ny >= W || sea_reach[nx * W + ny]) continue;
        Worldmap_tile* t = worldmap->get_tile(nx, ny);
        bool river = worldmap->sea_river(nx, ny);    // Snakeskin: up a river, calm
        if (!river && (!t || !t->terrain || !t->terrain->has_flag(WTF_WATER) ||
                       !t->terrain->has_flag(WTF_SALTY))) continue;
        int r = river ? 0 : worldmap->roughness(nx, ny);
        int need = (r == 2) ? 4 : (r == 1) ? 2 : 0;
        if (need > worth) continue;
        sea_reach[nx * W + ny] = 1;
        q.push_back(nx * W + ny);
      }
    }
  }
  for (int dx = -radius; dx <= radius; dx++) {
    for (int dy = -radius; dy <= radius; dy++) {
      int x = target.x + dx, y = target.y + dy;
      if (x >= 0 && y >= 0 && x < W && y < W && sea_reach[x * W + y]) return true;
    }
  }
  return false;
}

void Game::rough_water_tick(Point wt)
{
  if (!aboard || !worldmap) return;
  int r = worldmap->roughness(wt.x, wt.y);
  int need = (r == 2) ? 4 : (r == 1) ? 2 : 0;
  int have = seaworthiness();
  if (r != last_rough) {
    if (r > last_rough) {
      add_msg(r == 1 ?
        "<c=cyan>The swell builds into long grey rollers - heavy seas.%s<c=/>" :
        "<c=white>Walls of white water march out of the murk. The storm belt.%s<c=/>",
        have >= need ? "" : " Your boat isn't built for this.");
    } else {
      add_msg("The sea eases.");
    }
    last_rough = r;
  }
  if (r == 0 || have >= need) return;
  int short_by = need - have;
  if (rng(1, 100) <= 10 + 10 * short_by) {
    damage_hull(rng(1, 2 + short_by + r),
                r == 1 ? "A big sea breaks over the bow!" :
                         "The boat falls off a wave and slams down hard!");
  }
}
