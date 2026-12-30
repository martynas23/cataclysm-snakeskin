// Snakeskin: ships about their business.  Fishing boats lie off the coasts
// with their nets out, traders run between harbors, patrols sweep the waters
// round their home, nomad boats wander, and bandit boats hunt.  They're
// spawned out of sight round the player (more near busy harbors), sail
// themselves, and are quietly removed once well over the horizon.
//
// A ship is a vessel, not a creature: a hull (Ship_info: owner, kind, class,
// heading, absolute position, hull points, hold) with her crew - ordinary
// settlers, guards or bandits - standing on her deck and carried along with
// her.  Shoot the crew and they shoot back (or run); with nobody left aboard
// she drifts, and alongside you can strip her (e).  Enough shot into her
// planking and she sinks.  c on one of her crew hails her: news, trade,
// fish.  Bandit crews come for you unless you're one of theirs.

#include "game.h"
#include "globals.h"
#include "rng.h"
#include "window.h"
#include <cmath>
#include <sstream>
#include <set>
#include <algorithm>

namespace {

const char* SHIP_NAME[SHIP_KIND_MAX] = { "fishing boat", "trading ship", "patrol boat",
                                         "nomad boat", "bandit boat" };

const char* ship_word(const Ship_info &si)
{
  return si.lugger ? "merchant lugger" : si.cannon ? "bandit gunboat" : SHIP_NAME[si.kind];
}

// The cardinal heading nearest a direction (hulls draw clean on the four
// headings; ships edge sideways for the rest)
void heading_to(float dx, float dy, int &hx, int &hy)
{
  if (std::fabs(dx) < 0.001f && std::fabs(dy) < 0.001f) return;
  if (std::fabs(dx) >= std::fabs(dy)) { hx = dx > 0 ? 1 : -1; hy = 0; }
  else                                { hx = 0; hy = dy > 0 ? 1 : -1; }
}

int hull_for(int cls)
{
  const int h[4] = { 40, 80, 90, 160 };
  if (cls == BOAT_RAFT) return 20;
  return h[std::max(0, std::min(3, cls))];
}

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

} // namespace

const char* ship_kind_name(int k)
{
  return (k >= 0 && k < SHIP_KIND_MAX) ? SHIP_NAME[k] : "ship";
}

bool ship_swamped(const Ship_info &si)
{
  return si.derelict && !si.owned && si.hull * 4 <= si.hull_max;
}

Tripoint Game::ship_local(const Ship_info &si)
{
  return to_local(si.pos);
}

std::vector<Tripoint> Game::ship_tiles(Tripoint centre, const Ship_info &si, int hx, int hy)
{
  std::vector<Point> off = boat_offsets(BOAT_CLASSES[si.cls].length, boat_beam(si.cls),
                                        hx, hy);
  std::vector<Tripoint> ret;
  for (int i = 0; i < off.size(); i++) {
    ret.push_back(Tripoint(centre.x + off[i].x, centre.y + off[i].y, centre.z));
  }
  return ret;
}

int Game::ship_covering(Tripoint local)
{
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    Tripoint c = ship_local(it->second);
    if (rl_dist(c, local) > 5 || c.z != local.z) continue;
    std::vector<Tripoint> t = ship_tiles(c, it->second, it->second.hx, it->second.hy);
    for (int i = 0; i < t.size(); i++) {
      if (t[i] == local) return it->first;
    }
  }
  return -1;
}

bool Game::ship_at(Tripoint local, int ignore_id)
{
  if (ships.empty()) {
    return false;
  }
  int id = ship_covering(local);
  return id != -1 && id != ignore_id;
}

bool Game::ship_hostile(const Ship_info &si)
{
  if (si.derelict || si.sated) {
    return false;
  }
  if (si.angry) {
    return true;
  }
  if (si.kind == SHIP_BANDIT) {
    return !(home_kind() == FACTION_BANDITS && get_standing(si.faction) > -20);
  }
  if (si.kind == SHIP_PATROL) {
    return si.faction >= 0 && get_standing(si.faction) <= -40;
  }
  return false;
}

bool Game::ships_at_war(const Ship_info &a, const Ship_info &b)
{
  if (a.derelict || b.derelict) return false;
  if ((a.kind == SHIP_BANDIT) != (b.kind == SHIP_BANDIT)) return true;
// Snakeskin: and boats of factions at war with each other
  History &h = worldmap->history;
  if (a.faction < 0 || b.faction < 0 || a.faction == b.faction ||
      a.faction >= h.factions.size() || b.faction >= h.factions.size() ||
      b.faction >= h.factions[a.faction].war_since.size()) return false;
  return h.factions[a.faction].war_since[b.faction] != -1;
}

// Who a crewman fights: you if his ship is against you, and the dead
bool Game::crew_enemy(Entity* crewman, Entity* other)
{
  if (!crew_ship.count(crewman->uid) || !ships.count(crew_ship[crewman->uid])) {
    return false;
  }
  if (other->is_player()) {
    return ship_hostile(ships[crew_ship[crewman->uid]]);
  }
// Another ship's crew: bandits and honest boats fight on sight
  if (crew_ship.count(other->uid) && ships.count(crew_ship[other->uid])) {
    return ships_at_war(ships[crew_ship[crewman->uid]], ships[crew_ship[other->uid]]);
  }
  Monster* m = other->is_monster() ? static_cast<Monster*>(other) : NULL;
  std::string g = (m && m->type && m->type->genus) ? m->type->genus->name : "";
  return g == "zombies" || (m && m->type && m->type->name == "drowned");
}

int Game::faction_of(Entity* ent)
{
  if (ent && crew_ship.count(ent->uid) && ships.count(crew_ship[ent->uid])) {
    return ships[crew_ship[ent->uid]].faction;
  }
  return ent ? faction_at(ent->pos) : -1;
}

// You fired on her or her crew
void Game::ship_provoked(int id)
{
  if (!ships.count(id)) {
    return;
  }
  Ship_info &si = ships[id];
  if (!si.angry) {
    si.angry = true;
    si.sated = false;
    if (si.faction >= 0 && si.kind != SHIP_BANDIT) {
      change_standing(si.faction, -10, false);
      add_grudge(si.faction, GRUDGE_BLOOD);
    }
    add_msg("<c=yellow>Shouts carry across the water from the %s.<c=/>", ship_word(si));
  }
  for (int i = 0; i < si.crew.size(); i++) {
    Entity* e = entities.lookup_uid(si.crew[i]);
    if (e && e->is_monster()) {
      static_cast<Monster*>(e)->angry = true;
    }
  }
}

int Game::ship_paint(int faction)
{
  if (faction < 0 || !worldmap) return 0;
  nc_color c = worldmap->history.factions[faction].color;
  if (c == c_red || c == c_ltred) return 1;
  if (c == c_blue || c == c_ltblue || c == c_cyan || c == c_ltcyan) return 2;
  if (c == c_green || c == c_ltgreen) return 3;
  if (c == c_yellow || c == c_brown) return 4;
  if (c == c_white || c == c_ltgray) return 5;
  if (c == c_magenta || c == c_pink) return 6;
  return 7;
}

// The nearest ship whose hull is within max_d of yours (or of you, ashore)
int Game::ship_alongside(int max_d)
{
  int best = -1, best_d = 9999;
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    Ship_info &si = it->second;
    std::vector<Tripoint> t = ship_tiles(ship_local(si), si, si.hx, si.hy);
    int d = 9999;
    for (int i = 0; i < t.size(); i++) {
      d = std::min(d, aboard ? hull_distance(t[i]) : rl_dist(t[i], player->pos));
    }
    if (d <= max_d && d < best_d) {
      best_d = d;
      best = it->first;
    }
  }
  return best;
}

void Game::remove_ship(int id)
{
  if (!ships.count(id)) {
    return;
  }
  if (on_ship == id) {                        // she's going: off her deck
    on_ship = -1;
    Tripoint here = player->pos;
    std::vector<Tripoint> hull = boat_tiles();
    for (int i = 0; i < hull.size(); i++) {
      if (rl_dist(hull[i], here) <= 2 && !entities.entity_at(hull[i])) {
        board_boat(hull[i]);
        break;
      }
    }
  }
  std::set<int> crew(ships[id].crew.begin(), ships[id].crew.end());
  std::list<Entity*>::iterator it = entities.instances.begin();
  while (it != entities.instances.end()) {
    Entity* e = *it;
    if (crew.count(e->uid)) {
      crew_ship.erase(e->uid);
      it = entities.erase(it);
      delete e;
    } else {
      it++;
    }
  }
  ships.erase(id);
}

// Shot into her planking (or a shell through it)
void Game::ship_hull_hit(Tripoint local, int damage)
{
  int id = ship_covering(local);
  if (id == -1 || damage <= 0) {
    return;
  }
  Ship_info &si = ships[id];
  int before = si.hull;
  si.hull -= std::max(1, damage / 3);
  if (player_acting) {
    ship_provoked(id);
  }
  if (si.hull <= 0) {
    ship_sink(id, player_acting);
  } else if (before * 2 > si.hull_max && si.hull * 2 <= si.hull_max) {
    add_msg("<c=yellow>The %s is holed and settling.<c=/>", ship_word(si));
  }
}

void Game::ship_sink(int id, bool by_you)
{
  if (!ships.count(id)) {
    return;
  }
  Ship_info si = ships[id];
  Tripoint c = ship_local(si);
  int crates = (si.kind == SHIP_TRADER) ? rng(2, 4) : (si.kind == SHIP_NOMAD) ? rng(1, 2) : 0;
  Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
  int made = 0;
  remove_ship(id);                            // her crew go down with her
  for (int i = 0; crate && i < 30 && made < crates; i++) {
    Tripoint p(c.x + rng(-3, 3), c.y + rng(-3, 3), c.z);
    if (!map->has_flag(TF_WATER, p) || map->furniture_at(p) || boat_occupies(p)) continue;
    Furniture f;
    f.set_type(crate);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, p);
    made++;
  }
  if (player_sees(c)) {                  // out of sight, you don't know
    add_msg("<c=yellow>The %s goes down%s.%s<c=/>", ship_word(si),
            si.crew.empty() ? "" : " with all hands",
            made > 0 ? " Crates bob up where she sank." : "");
  }
  if (by_you && si.faction >= 0 && si.kind != SHIP_BANDIT) {
    change_standing(si.faction, -20, false);
    add_grudge(si.faction, GRUDGE_BLOOD);
  }
  if (by_you && si.kind != SHIP_BANDIT && si.home >= 0) {
    quest_event(QUEST_RAID, "");
  }
}

// A new ship of this kind out of settlement s: out of sight (or, for the
// debug key, a few tiles off), crewed, bound somewhere
bool Game::spawn_ship(int kind, int s, bool close, bool lugger)
{
  History &h = worldmap->history;
  const int N = MAP_SIZE * SUBMAP_SIZE;
  int sight = std::min(30, player->sight_range(get_light_level()));
  Point here = player_world_tile();
  Ship_info si;
  si.home = s;
  si.faction = h.settlements[s].faction;
  si.kind = kind;
  si.sated = si.angry = si.derelict = false;
  si.owned = false;
  si.fetch = false;
  si.fetch_stuck = 0;
  si.recall = false;
  si.shore_quiet = 0;
  si.stuck = 0;
  si.best_d = 999999;
  si.hx = 1;
  si.hy = 0;
  si.lugger = lugger;
  switch (kind) {
    case SHIP_FISHER: si.cls = one_in(3) ? 2 : 0; break;   // trawler or skiff
    case SHIP_TRADER: si.cls = one_in(2) ? 3 : 1; break;   // coaster or cutter
    case SHIP_PATROL: si.cls = 1; break;
    case SHIP_NOMAD:  si.cls = 2; break;
    default:          si.cls = 0; break;
  }
  if (lugger) si.cls = 1;                   // a lugger is cutter-sized
  if (kind == SHIP_BANDIT && !close && one_in(gunboat_odds(s))) si.cannon = true;
  if (kind == SHIP_BANDIT && want_gunboat) si.cannon = true;
  want_gunboat = false;
  if (si.cannon) si.cls = 3;                // a stolen coaster with a gun on her bow
  si.hull = si.hull_max = hull_for(si.cls);
// Her crew
  std::vector<std::string> crew;
  switch (kind) {
    case SHIP_FISHER: crew.push_back("settler"); if (si.cls == 2) crew.push_back("settler"); break;
    case SHIP_TRADER: crew.push_back("settler"); crew.push_back("guard");
                      if (si.cls == 3) crew.push_back("settler"); break;
    case SHIP_PATROL: crew.push_back("guard"); crew.push_back("guard");
                      if (one_in(2)) crew.push_back("guard"); break;
    case SHIP_NOMAD:  crew.push_back("settler"); crew.push_back("settler"); break;
    default:          crew.push_back("bandit rifleman"); crew.push_back("bandit"); break;
  }
  if (si.cannon) {
    crew.push_back("bandit rifleman");
    crew.push_back("bandit");
    crew.push_back("bandit");
  }
// Bound for: another harbor (traders), round home (patrols), anywhere (the rest)
  Point bound = here;
  if (kind == SHIP_TRADER) {
    for (int tries = 0; tries < 20; tries++) {
      int o = rng(0, h.settlements.size() - 1);
      if (o != s && h.settlements[o].state == SETTLEMENT_ALIVE &&
          rl_dist(h.settlements[o].pos, here) <= 50) {
        bound = h.settlements[o].pos;
        break;
      }
    }
  } else if (kind == SHIP_PATROL) {
    bound = Point(h.settlements[s].pos.x + rng(-10, 10), h.settlements[s].pos.y + rng(-10, 10));
  } else {
    bound = Point(here.x + rng(-25, 25), here.y + rng(-25, 25));
  }
  si.goal = Point(bound.x * SUBMAP_SIZE + SUBMAP_SIZE / 2, bound.y * SUBMAP_SIZE + SUBMAP_SIZE / 2);
  Tripoint me = to_absolute(player->pos);
  for (int tries = 0; tries < 60; tries++) {
    Tripoint p;
    if (close) {
      p = find_sea_spot(2, 5);
      if (p.x == -1) continue;
    } else {
      float ang = rng(0, 359) * 3.14159265f / 180.0f;
      int vc, vr;                               // Snakeskin: past the view's edge too
      view_cells(vc, vr);
      int far_r = std::max(sight, std::max(vc, vr) / 2 + 2);
      int r = rng(far_r + 4, far_r + 16);
      p = Tripoint(player->pos.x + (int)(cosf(ang) * r), player->pos.y + (int)(sinf(ang) * r),
                   player->pos.z);
      if (p.x < 12 || p.y < 12 || p.x >= N - 12 || p.y >= N - 12) continue;
      if (map->senses(player->pos, p, sight + 4, SENSE_SIGHT)) continue;
    }
    Tripoint a = to_absolute(p);
    Point wt(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
    if (close) {
      si.dest = Point(a.x, a.y);
      si.goal = Point(-1, -1);
    } else if (kind == SHIP_FISHER) {
      bool coast = false;
      for (int dx = -1; dx <= 1 && !coast; dx++) {
        for (int dy = -1; dy <= 1 && !coast; dy++) {
          coast = worldmap->get_altitude(wt.x + dx, wt.y + dy) > 0;
        }
      }
      if (!coast) continue;
// She comes in to fish somewhere off this stretch of coast, near you
      Tripoint spot = find_sea_spot(4, 12);
      if (spot.x == -1) continue;
      Tripoint sa = to_absolute(spot);
      si.dest = Point(sa.x, sa.y);
      si.goal = Point(-1, -1);
    } else {
// Her course takes her past you, well off to one side, then on
      float px = -(float)(me.y - a.y), py = (float)(me.x - a.x);
      float pl = std::sqrt(px * px + py * py);
      if (pl < 1) pl = 1;
      int side = rng(6, 12) * (one_in(2) ? 1 : -1);
      si.dest = Point(me.x + (me.x - a.x) / 3 + (int)(px / pl * side),
                      me.y + (me.y - a.y) / 3 + (int)(py / pl * side));
      Tripoint dl = to_local(Tripoint(si.dest.x, si.dest.y, 0));
      if (!map->has_flag(TF_WATER, dl)) {
        si.dest = Point(me.x + (me.x - a.x) / 3 - (int)(px / pl * side),
                        me.y + (me.y - a.y) / 3 - (int)(py / pl * side));
        dl = to_local(Tripoint(si.dest.x, si.dest.y, 0));
        if (!map->has_flag(TF_WATER, dl)) {
          si.dest = si.goal;                    // no passing by: straight on
          si.goal = Point(-1, -1);
        }
      }
    }
    heading_to(si.dest.x - a.x, si.dest.y - a.y, si.hx, si.hy);
    std::vector<Tripoint> t = ship_tiles(p, si, si.hx, si.hy);
    bool ok = t.size() >= crew.size();
    for (int k = 0; k < t.size() && ok; k++) {
      ok = map->has_flag(TF_WATER, t[k]) && map->get_name(t[k]) != "reef" &&
           !entities.entity_at(t[k]) && !boat_occupies(t[k]) && !ship_at(t[k]) &&
           !(t[k] == player->pos);
    }
    if (!ok) continue;
    si.pos = a;
    si.next_move = time.get_turn() + rng(1, 4);
    int id = next_ship_id++;
// Crew on deck, middle first
    std::sort(t.begin(), t.end(), [p](const Tripoint &p1, const Tripoint &p2) {
      int d1 = rl_dist(p1, p), d2 = rl_dist(p2, p);
      return d1 < d2 || (d1 == d2 && p1.x * 1000 + p1.y < p2.x * 1000 + p2.y);
    });
    for (int c = 0; c < crew.size(); c++) {
      Monster_type* mt = MONSTER_TYPES.lookup_name(crew[c]);
      if (!mt) continue;
      Monster* mon = new Monster(mt);
      mon->pos = t[c];
      mon->has_post = true;
      entities.add_entity(mon);
      si.crew.push_back(mon->uid);
      crew_ship[mon->uid] = id;
    }
// Her stores
    const char* stores[SHIP_KIND_MAX][3] = {
      { "raw fish", "raw fish", "rope" }, { "water", "rope", "beef jerky" },
      { "5.56 NATO", "bandages", "water" }, { "water", "raw fish", "rag" },
      { "whisky", "bundle of money", "rum" } };
    for (int k = 0; k < 3; k++) {
      Item_type* it = ITEM_TYPES.lookup_name(stores[kind][k]);
      if (it && !one_in(3)) {
        Item item(it);
        item.prep_for_generation();
        si.hold.push_back(item);
      }
    }
    ships[id] = si;
    return true;
  }
  return false;
}

void Game::ships_tick()
{
  if (!worldmap || !map || !player) {
    return;
  }
  History &h = worldmap->history;
  const int N = MAP_SIZE * SUBMAP_SIZE;
  int turn = time.get_turn();
  int sight = std::min(30, player->sight_range(get_light_level()));
  Point here = player_world_tile();

  std::vector<int> ids;
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    ids.push_back(it->first);
  }
  for (int n = 0; n < ids.size(); n++) {
    int id = ids[n];
    if (!ships.count(id)) continue;
    Ship_info &si = ships[id];
    Tripoint lp = ship_local(si);
// Her crew: forget the dead; with nobody left she drifts
    for (int i = 0; i < si.crew.size(); i++) {
      Entity* e = entities.lookup_uid(si.crew[i]);
      if (!e || e->dead) {
        crew_ship.erase(si.crew[i]);
        si.ashore.erase(si.crew[i]);
        si.crew.erase(si.crew.begin() + i);
        i--;
      }
    }
    if (si.crew.empty() && !si.derelict) {
      si.derelict = true;
      if (player_sees(to_local(si.pos))) {
        add_msg("The %s drifts, nobody left at her helm.", ship_word(si));
      }
    }
    std::vector<Tripoint> cur = ship_tiles(lp, si, si.hx, si.hy);
    int d = 9999;
    for (int i = 0; i < cur.size(); i++) {
      d = std::min(d, aboard ? hull_distance(cur[i]) : rl_dist(cur[i], player->pos));
    }
    if ((lp.x < 8 || lp.y < 8 || lp.x >= N - 8 || lp.y >= N - 8 ||
         d > (ship_swamped(si) ? 90 : sight + (si.ashore.empty() ? 30 : 70))) && on_ship != id && !si.owned &&
        !si.fetch && !(si.lugger && !si.hailed && d <= 60)) {
      remove_ship(id);                        // over the horizon
      continue;
    }
// Stripped and emptied: nothing holds her up any more
    if (si.stripped && si.hold.empty() && on_ship != id) {
      if (d <= sight) add_msg("The bare hull settles and goes under.");
      remove_ship(id);
      continue;
    }
    bool hostile = ship_hostile(si);
// Bandits alongside board you
    if (hostile && aboard && si.kind == SHIP_BANDIT && d <= 2 && one_in(2)) {
      std::string gang = si.faction >= 0 ? h.factions[si.faction].name :
                                           std::string("The bandits");
      if (hold_used() > 0) {
        int taken = seize_cargo(std::max(1, (int)(hold_used() * rng(50, 100) / 100)));
        add_msg("<c=ltred>%s swarm over the side and take %d %s, then cast off "
                "laughing.%s<c=/>", capitalize(gang).c_str(), taken,
                taken == 1 ? "crate" : "crates", cargo_loss_text(taken).c_str());
      } else {
        int taken = cash / 2;
        cash -= taken;
        add_msg("<c=ltred>%s board you, find an empty hold, and take $%d "
                "instead.<c=/>", capitalize(gang).c_str(), taken);
      }
      si.sated = true;
      si.angry = false;
      for (int i = 0; i < si.crew.size(); i++) {
        Entity* e = entities.lookup_uid(si.crew[i]);
        if (e && e->is_monster()) static_cast<Monster*>(e)->angry = false;
      }
      hostile = false;
    }
// A landing party: after you on foot while you're ashore; back aboard once
// you're gone, out of their sight for a while, or they've no quarrel left
    bool on_land = !aboard && on_ship < 0 && !map->has_flag(TF_WATER, player->pos);
    bool fights_ = (si.kind == SHIP_PATROL || si.kind == SHIP_BANDIT);
    if (hostile && fights_ && on_land && si.ashore.empty() && !si.recall &&
        !si.derelict && d <= 24) {
      land_crew(id);
    }
    if (!si.ashore.empty() && !si.recall) {
      bool sees = false, strayed = false;
      for (std::set<int>::iterator it = si.ashore.begin(); it != si.ashore.end(); it++) {
        Entity* e = entities.lookup_uid(*it);
        if (!e) continue;
        if (rl_dist(e->pos, player->pos) <= 15 &&
            e->can_sense(map, player->pos.x, player->pos.y)) {
          sees = true;
        }
        if (rl_dist(e->pos, lp) > 45) strayed = true;
      }
      si.shore_quiet = sees ? 0 : si.shore_quiet + 1;
      if (!on_land || !hostile || strayed || si.shore_quiet >= 30) {
        si.recall = true;
      }
    }
    if (si.recall && si.ashore.empty()) {     // all back aboard (or dead): off she goes
      si.recall = false;
      if (!si.crew.empty()) {
        si.sated = true;
        si.angry = false;
        si.dest = Point(si.pos.x + rng(-300, 300), si.pos.y + rng(-300, 300));
        si.goal = Point(-1, -1);
        si.best_d = 999999;
      }
    }
    if (si.fetch) {
      if (!stranded() || hostile || si.derelict || si.crew.empty()) {
        si.fetch = false;                     // you've got out of it, or she can't help now
      } else if (d <= (swimming() ? 1 : 3)) {
        rescue_by(id);
        return;                               // the map moved under everyone
      }
    }
// A merchant lugger: you see her come, and she hails you once she's alongside
// (a bandit has to run her down first)
    bool bandit_me = (home_kind() == FACTION_BANDITS);
    if (si.lugger && !si.derelict) {
      bool seen = false;
      for (int i = 0; i < cur.size() && !seen; i++) seen = player_sees(cur[i]);
      if (seen && !si.sighted) {
        si.sighted = true;
        if (!si.hailed) {
          add_msg("A merchant lugger out of %s is standing %s you.",
                  h.settlements[si.home].name.c_str(),
                  bandit_me ? "away from" : "toward");
        }
      }
      if (seen && !si.hailed && !si.angry && !hostile && aboard &&
          d <= (bandit_me ? 1 : 2)) {
        lugger_hail(id);
        if (!ships.count(id)) continue;
      }
    }
    bool hailing = si.lugger && !si.hailed && !si.angry && !bandit_me && aboard && d <= 40;
    bool running = si.lugger && !si.hailed && bandit_me && d <= 14;
// Sailing
    if (si.cannon) {
      ship_cannon(id, d);
      if (game_over) return;
      if (!ships.count(id)) continue;
    }
    if (si.derelict || (turn < si.next_move && !si.fetch) || !si.ashore.empty() || on_ship == id) {
      continue;
    }
// A gunboat lies off and shells you till there's little fight left in your boat
    if (si.cannon && hostile && aboard && d <= 9 && boat.hull * 3 > boat.hull_max) {
      si.next_move = turn + 2;
      continue;
    }
    int speed = (si.kind == SHIP_PATROL || si.kind == SHIP_BANDIT || hailing) ? 1 : 2;
    if (si.cannon) speed = 2;                 // big, and slow
    si.next_move = turn + speed;
    Tripoint a = si.pos;
    bool there = rl_dist(Point(a.x, a.y), si.dest) <= 3;
    bool fishing = (si.kind == SHIP_FISHER && !si.angry && !si.fetch);
    if (fishing && there && !one_in(600)) {
      continue;                               // nets out: she lies where she is
    }
    if (fishing && there) {                   // shifting to a new spot
      si.dest = Point(a.x + rng(-15, 15), a.y + rng(-15, 15));
      si.best_d = 999999;
    }
    bool fights = (si.kind == SHIP_PATROL || si.kind == SHIP_BANDIT);
// The nearest ship she's at war with: patrols and bandits go for each other
// (and bandits for any honest boat); honest boats run from bandits
    int foe = -1, foe_d = 9999;
    for (std::map<int, Ship_info>::iterator ot = ships.begin(); ot != ships.end(); ot++) {
      if (ot->first == id || !ships_at_war(si, ot->second)) continue;
      int od = rl_dist(Point(si.pos.x, si.pos.y), Point(ot->second.pos.x, ot->second.pos.y));
      if (od < foe_d) {
        foe_d = od;
        foe = ot->first;
      }
    }
    float dx, dy;
    if (si.fetch || hailing) {                // coming for you
      dx = player->pos.x - lp.x;
      dy = player->pos.y - lp.y;
    } else if (running) {                     // a bandit's boat: crowd on sail
      dx = lp.x - player->pos.x;
      dy = lp.y - player->pos.y;
    } else if (hostile && fights && d <= 30) {       // after you
      dx = player->pos.x - lp.x;
      dy = player->pos.y - lp.y;
    } else if (si.angry && !fights && d <= 25) {   // away from you
      dx = lp.x - player->pos.x;
      dy = lp.y - player->pos.y;
    } else if (foe != -1 && fights && foe_d <= 25 && foe_d > 2) {   // after her
      dx = ships[foe].pos.x - si.pos.x;
      dy = ships[foe].pos.y - si.pos.y;
    } else if (foe != -1 && !fights && foe_d <= 15) {               // away from her
      dx = si.pos.x - ships[foe].pos.x;
      dy = si.pos.y - ships[foe].pos.y;
    } else {
      if (there && si.kind != SHIP_FISHER) {  // past you: on to where she's bound
        if (si.goal.x >= 0) {
          si.dest = si.goal;
          si.goal = Point(-1, -1);
        } else {
          si.dest = Point(a.x + rng(-300, 300), a.y + rng(-300, 300));
        }
        si.best_d = 999999;
      }
      dx = si.dest.x - a.x;
      dy = si.dest.y - a.y;
    }
    int want_x = si.hx, want_y = si.hy;
    heading_to(dx, dy, want_x, want_y);
// Moves to try: ahead with a sideways edge toward the minor axis now and
// then, plain ahead, the other axis, the turns, then astern
    float ax = std::fabs(dx), ay = std::fabs(dy);
    int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
    bool edge = (want_x != 0) ? (ay > 0.5f && rng(0, (int)ax) < (int)ay)
                              : (ax > 0.5f && rng(0, (int)ay) < (int)ax);
    int tries_[6][4] = {
      { want_x + (want_x == 0 && edge ? sx : 0), want_y + (want_y == 0 && edge ? sy : 0),
        want_x, want_y },
      { want_x, want_y, want_x, want_y },
      { want_x == 0 ? sx : 0, want_y == 0 ? sy : 0, want_x == 0 ? sx : 0, want_y == 0 ? sy : 0 },
      { want_y, want_x, want_y, want_x },
      { -want_y, -want_x, -want_y, -want_x },
      { -want_x, -want_y, -want_x, -want_y } };
    std::set<int> mine(si.crew.begin(), si.crew.end());
    for (int o = 0; o < 6; o++) {
      int mx = tries_[o][0], my = tries_[o][1];
      int hx = tries_[o][2], hy = tries_[o][3];
      if (hx == 0 && hy == 0) continue;
      Tripoint np(lp.x + mx, lp.y + my, lp.z);
      std::vector<Tripoint> t = ship_tiles(np, si, hx, hy);
      bool ok = true;
      for (int k = 0; k < t.size() && ok; k++) {
        Tripoint p = t[k];
        Entity* e = entities.entity_at(p);
        ok = p.x >= 1 && p.y >= 1 && p.x < N - 1 && p.y < N - 1 &&
             map->has_flag(TF_WATER, p) && map->get_name(p) != "reef" &&
             !boat_occupies(p) && (!e || mine.count(e->uid)) && !ship_at(p, id) &&
             !(p == player->pos);
      }
      if (!ok) continue;
// Move her, and her crew to their places on deck, middle first
      si.pos = Tripoint(si.pos.x + mx, si.pos.y + my, si.pos.z);
      si.hx = hx;
      si.hy = hy;
      std::sort(t.begin(), t.end(), [np](const Tripoint &p1, const Tripoint &p2) {
        int d1 = rl_dist(p1, np), d2 = rl_dist(p2, np);
        return d1 < d2 || (d1 == d2 && p1.x * 1000 + p1.y < p2.x * 1000 + p2.y);
      });
      for (int c = 0, k = 0; c < si.crew.size() && k < t.size(); c++) {
        if (si.ashore.count(si.crew[c])) continue;
        Entity* e = entities.lookup_uid(si.crew[c]);
        if (e) e->pos = t[k++];
      }
      break;
    }
    if (si.fetch) {                           // can't get any nearer (a reef, the shore)
      if (si.pos == a) {
        if (++si.fetch_stuck >= 25) {
          si.fetch = false;
          add_msg("The %s can't get any closer, and sails on.", ship_word(si));
        }
      } else {
        si.fetch_stuck = 0;
      }
      continue;
    }
    int dnow = rl_dist(Point(si.pos.x, si.pos.y), si.dest);
    if (dnow < si.best_d) {
      si.best_d = dnow;
      si.stuck = 0;
    } else if (++si.stuck >= 12) {            // hemmed in: give that point up
      si.stuck = 0;
      si.best_d = 999999;
      if (si.goal.x >= 0) {
        si.dest = si.goal;
        si.goal = Point(-1, -1);
      } else {
        si.dest = Point(a.x + rng(-300, 300), a.y + rng(-300, 300));
      }
    }
  }

// ---- New arrivals, now and then, from over the horizon
  if (turn % 20 != 0 || turn < ship_spawn_wait) {
    return;
  }
  if (worldmap->get_altitude(here.x, here.y) > 0 && !aboard && port_here() == -1) {
    bool sea = false;
    for (int dx = -2; dx <= 2 && !sea; dx++) {
      for (int dy = -2; dy <= 2 && !sea; dy++) {
        sea = worldmap->get_altitude(here.x + dx, here.y + dy) <= 0;
      }
    }
    if (!sea) return;
  }
  std::vector<int> nearby, weight;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE) continue;
    int dist = rl_dist(here, set.pos);
    if (dist > 22) continue;
    nearby.push_back(s);
    weight.push_back(60 / (dist + 3) + 1);
  }
  int want = std::min(7, 1 + (int)nearby.size());
  if (worldmap->roughness(here.x, here.y) >= 2) want = std::min(want, 1);
  if (ships.size() >= want) {
    return;
  }
  int s = -1;
  if (!nearby.empty()) {
    int total = 0;
    for (int i = 0; i < weight.size(); i++) total += weight[i];
    int r = rng(1, total);
    for (int i = 0; i < nearby.size() && s == -1; i++) {
      if ((r -= weight[i]) <= 0) s = nearby[i];
    }
  } else if (one_in(3)) {
    s = rng(0, h.settlements.size() - 1);     // a stranger passing far out
    if (h.settlements[s].state != SETTLEMENT_ALIVE) return;
  } else {
    return;
  }
  Faction_type ft = h.factions[h.settlements[s].faction].type;
  int kind;
  switch (ft) {
    case FACTION_BANDITS:  kind = SHIP_BANDIT; break;
    case FACTION_TRADERS:  kind = one_in(5) ? SHIP_FISHER : SHIP_TRADER; break;
    case FACTION_MILITARY: kind = one_in(3) ? SHIP_FISHER : SHIP_PATROL; break;
    case FACTION_NOMADS:   kind = one_in(3) ? SHIP_FISHER : SHIP_NOMAD; break;
    default:               kind = one_in(4) ? SHIP_TRADER : SHIP_FISHER; break;
  }
  if (!spawn_ship(kind, s, false)) {
    ship_spawn_wait = turn + 100;             // no room just now: try later
  }
}

// ---- Bandit gunboats.  Rare, and out of the bigger lairs' own waters mostly:
// one bandit ship in so many carries a cannon.
int Game::gunboat_odds(int lair)
{
  Hist_settlement &set = worldmap->history.settlements[lair];
  int d = rl_dist(player_world_tile(), set.pos);
  bool big = set.population >= 55;            // (the lairs that deal in cannon: yard_level)
  if (d <= 20) return big ? 9 : 30;
  return big && d <= 35 ? 30 : 100;
}

// She trains her gun on you, then fires every minute or so; a small boat
// going fast is hard to hit
void Game::ship_cannon(int id, int d)
{
  Ship_info &si = ships[id];
  int turn = time.get_turn();
  if (si.derelict || !ship_hostile(si) || si.crew.size() <= si.ashore.size() || on_ship == id ||
      d < 3 || d > 22) return;
  Tripoint lp = ship_local(si);
  Tripoint muzzle(lp.x + si.hx * 2, lp.y + si.hy * 2, lp.z);
  if (!map->senses(muzzle, player->pos, 24, SENSE_SIGHT)) return;
  bool seen = player_sees(muzzle) || player_sees(lp);
  if (!si.trained) {
    si.trained = true;
    si.cannon_ready = turn + rng(4, 6);
    if (seen) {
      add_msg("<c=ltred>%s, a bandit gunboat swings a deck cannon round at you.<c=/>",
              d <= 5 ? "Close by" : ("To the " + Direction_name(get_general_direction(player->pos, lp))).c_str());
    }
    return;
  }
  if (turn < si.cannon_ready) return;
  si.cannon_ready = turn + rng(9, 13);
// Where it falls
  bool hit = aboard && rng(1, 100) <= std::max(12, 54 - 2 * d - 8 * std::abs(throttle));
  std::vector<Tripoint> deck;
  if (aboard) deck = boat_tiles();
  Tripoint fall = player->pos;
  if (hit && !deck.empty()) {
    fall = deck[rng(0, deck.size() - 1)];
  } else {
    int near_by = aboard ? 2 : 1;
    for (int tries = 0; tries < 30; tries++) {
      fall = Tripoint(player->pos.x + rng(-4, 4), player->pos.y + rng(-4, 4), player->pos.z);
      if (rl_dist(fall, player->pos) >= near_by && !(aboard && boat_occupies(fall)) &&
          !(boat.exists && boat_occupies(fall)) && ship_covering(fall) == -1) break;
    }
  }
// A wall or a cliff in the way takes it
  std::vector<Tripoint> path = line_to(muzzle, fall);
  int end = path.size() - 1;
  for (int i = 0; i < path.size(); i++) {
    if (map->move_cost(path[i]) == 0 && !map->has_flag(TF_WATER, path[i])) {
      end = i;
      hit = false;
      break;
    }
  }
  if (end < 0) return;
  fall = path[end];
  make_sound("a cannon's roar", 60, muzzle);
  animate_projectile(path, end, muzzle, true);
  if (hit) {
    if (rl_dist(fall, player->pos) <= 1) {
      player->take_damage(DAMAGE_PIERCE, rng(5, 12), "splinters from a cannon shell", random_body_part_to_hit());
      add_msg("<c=ltred>Splinters fly past your face.<c=/>");
    }
    damage_hull(rng(9, 16), "A cannon shell smashes through her planking!");
    return;
  }
  if (map->has_flag(TF_WATER, fall)) {
    if (player_sees(fall)) {
      add_msg("A shell throws up a column of water %s.", rl_dist(fall, player->pos) <= 3 ?
              "close enough to soak you" : "wide of you");
    }
    return;
  }
  Explosion expl;                             // among the trees or houses ashore
  expl.radius = Dice(0, 1, 1);
  expl.force = Dice(3, 8, 8);
  expl.shrapnel_count = Dice(1, 2, 0);
  expl.shrapnel_damage = Dice(1, 6, 2);
  expl.field_name = "smoke";
  expl.field_chance = 40;
  expl.field_duration = Dice(2, 10, 5);
  expl.reason = "a gunboat's cannon";
  if (player_sees(fall)) add_msg("<c=ltred>A shell bursts %s!<c=/>",
                                 rl_dist(fall, player->pos) <= 3 ? "right by you" : "in the ground");
  expl.explode(fall);
}

std::string Game::ship_label(const Ship_info &si)
{
  if (si.owned) return "the " + si.stored.name;
  if (!si.derelict) return std::string("the ") + ship_word(si);
  return std::string(ship_swamped(si) ? "the wrecked " : "the abandoned ") + ship_word(si);
}

// ---- Landing parties

bool Game::shore_tile(Tripoint p)
{
  const int N = MAP_SIZE * SUBMAP_SIZE;
  return p.x >= 1 && p.y >= 1 && p.x < N - 1 && p.y < N - 1 &&
         !map->has_flag(TF_WATER, p) && map->move_cost(p.x, p.y, p.z) > 0 &&
         !entities.entity_at(p) && !boat_occupies(p) && ship_covering(p) == -1 &&
         !(p == player->pos);
}

bool Game::crew_ashore(int uid)
{
  return crew_ship.count(uid) && ships.count(crew_ship[uid]) &&
         ships[crew_ship[uid]].ashore.count(uid);
}

void Game::land_crew(int id)
{
  Ship_info &si = ships[id];
  std::vector<Tripoint> hull = ship_tiles(ship_local(si), si, si.hx, si.hy);
// Snakeskin: over the side onto the beach, or into the shallows to wade in
// (anything but deep water, a couple of steps from her)
  std::vector<Tripoint> spots;
  const int N = MAP_SIZE * SUBMAP_SIZE;
  for (int i = 0; i < hull.size(); i++) {
    for (int dx = -2; dx <= 2; dx++) {
      for (int dy = -2; dy <= 2; dy++) {
        Tripoint p(hull[i].x + dx, hull[i].y + dy, hull[i].z);
        if (p.x < 1 || p.y < 1 || p.x >= N - 1 || p.y >= N - 1) continue;
        if (map->move_cost(p.x, p.y, p.z) <= 0 || entities.entity_at(p) ||
            boat_occupies(p) || ship_covering(p) != -1 || p == player->pos) continue;
        if (std::find(spots.begin(), spots.end(), p) == spots.end()) spots.push_back(p);
      }
    }
  }
  bool any_dry = false;
  for (int i = 0; i < spots.size(); i++) any_dry = any_dry || !map->has_flag(TF_WATER, spots[i]);
  if (spots.empty()) {
    return;                                   // deep water all round her yet
  }
  Tripoint you = player->pos;
  Map* mp = map;
  std::sort(spots.begin(), spots.end(), [you, mp](const Tripoint &a, const Tripoint &b) {
    bool wa = mp->has_flag(TF_WATER, a), wb = mp->has_flag(TF_WATER, b);
    if (wa != wb) return !wa;                 // dry land first
    return rl_dist(a, you) < rl_dist(b, you);
  });
// A rifleman stays aboard to cover them when there are three or more
  int keep = -1;
  if (si.crew.size() >= 3) {
    keep = si.crew[0];
    for (int c = 0; c < si.crew.size(); c++) {
      Entity* e = entities.lookup_uid(si.crew[c]);
      if (e && e->is_monster() && static_cast<Monster*>(e)->type &&
          static_cast<Monster*>(e)->type->name == "bandit rifleman") {
        keep = si.crew[c];
        break;
      }
    }
  }
  bool seen = false;
  int k = 0;
  for (int c = 0; c < si.crew.size(); c++) {
    if (si.crew[c] == keep) continue;
    Entity* e = entities.lookup_uid(si.crew[c]);
    if (!e || e->dead) continue;
    while (k < spots.size() && entities.entity_at(spots[k])) k++;
    if (k >= spots.size()) break;
    e->pos = spots[k++];
    si.ashore.insert(si.crew[c]);
    if (player->can_sense(map, e->pos.x, e->pos.y)) seen = true;
  }
  si.shore_quiet = 0;
  if (seen && !si.ashore.empty()) {
    std::string who = si.faction >= 0 ? worldmap->history.factions[si.faction].name :
                                        std::string("the crew");
    add_msg(any_dry ? "<c=ltred>%s leap ashore from the %s.<c=/>" :
                      "<c=ltred>%s go over the side of the %s and wade in after you.<c=/>",
            capitalize(who).c_str(), ship_word(si));
  }
}

// A recalled crewman walks back to her and climbs aboard (out of your sight he
// just gets there). Returns false if he's not on his way back.
bool Game::crew_return(Monster* m)
{
  if (!crew_ship.count(m->uid) || !ships.count(crew_ship[m->uid])) return false;
  Ship_info &si = ships[crew_ship[m->uid]];
  if (!si.recall || !si.ashore.count(m->uid)) return false;
  std::vector<Tripoint> hull = ship_tiles(ship_local(si), si, si.hx, si.hy);
  int best = 9999;
  for (int i = 0; i < hull.size(); i++) best = std::min(best, rl_dist(hull[i], m->pos));
  bool unseen = !player->can_sense(map, m->pos.x, m->pos.y);
  if (best <= 1 || unseen) {
    for (int i = 0; i < hull.size(); i++) {
      if (!entities.entity_at(hull[i])) {
        Tripoint was = m->pos;
        m->pos = hull[i];
        entities.index_moved(m, was);
        si.ashore.erase(m->uid);
        m->use_ap(100);
        return true;
      }
    }
  }
// Still a fight if you stand in his way
  m->make_plans();
  if (m->plan.target_entity && m->can_attack(m->plan.target_entity) &&
      (!m->plan.target_entity->is_player() || ship_hostile(si))) {
    m->attack(m->plan.target_entity);
    return true;
  }
  Tripoint step = m->pos;
  int step_d = best;
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tripoint p(m->pos.x + dx, m->pos.y + dy, m->pos.z);
      if ((dx || dy) && m->can_move_to(map, p)) {
        int dd = 9999;
        for (int i = 0; i < hull.size(); i++) dd = std::min(dd, rl_dist(hull[i], p));
        if (dd < step_d) {
          step_d = dd;
          step = p;
        }
      }
    }
  }
  if (step == m->pos) m->pause();
  else m->move_to(map, step);
  return true;
}

// c on one of her crew: hail her
// A merchant lugger alongside: trade with her, or rob her
void Game::lugger_hail(int id)
{
  Ship_info &si = ships[id];
  History &h = worldmap->history;
  bool bandit = (home_kind() == FACTION_BANDITS);
  si.hailed = true;
  std::string from = h.settlements[si.home].name;
  std::string owner = si.faction >= 0 ? h.factions[si.faction].name : std::string("nobody you know");
  std::stringstream m;
  if (bandit) {
    m << "You run down the merchant lugger out of " << from << ". Her crew stand "
         "at the rail, watching you.\n\n";
  } else {
    m << "A merchant lugger out of " << from << " (" << owner << ") comes "
         "alongside, her master grinning.\n\"Short of anything, friend?\"\n\n";
  }
  int room = fill_bottles(false, 0);
  m << "  a) 3 bottles of water    $14\n";
  if (room > 0) m << "  w) fill your bottles     $" << room << "\n";
  m << "  b) 2 bandages            $18\n";
  if (boat.guns_mg) m << "  c) 50 machine gun rounds $55\n";
  int litres = std::min(20, (boat.fuel_max - boat.fuel + 500) / 1000);   // she can spare a little
  auto diesel_for = [&](int l) { return l * diesel_price(si.home) * 3 / 200 + 1; };
  int diesel = diesel_for(litres);
  if (litres > 0) {
    std::string d = "  d) " + num(litres) + " L of diesel";
    m << d << std::string(27 - d.size(), ' ') << "$" << diesel << "\n";
  }
  m << "  t) look over her goods\n"
       "  r) rob her\n\n"
       "  You have $" << cash << ".   Any other key: let her go";
  draw_all();
  long ch = popup_getkey("%s", m.str().c_str());
// Whatever happens, she goes on her way after
  si.dest = si.goal.x >= 0 ? si.goal : Point(si.pos.x + rng(-300, 300), si.pos.y + rng(-300, 300));
  si.goal = Point(-1, -1);
  si.best_d = 999999;
  if (ch == 'r' || ch == 'R') {
    rob_merchant(NULL, si.faction);
    si.angry = true;                          // she runs, and her guard remembers
    return;
  }
  if (ch == 't' || ch == 'T') {
    outfitter_menu(si.home, true);
    erase();
    return;
  }
  if ((ch == 'w' && room > 0) || (ch == 'd' && litres > 0)) {
    int &want = ch == 'w' ? room : litres;
    auto price = [&](int n) { return ch == 'w' ? n : diesel_for(n); };
    int offer = want;
    while (offer > 0 && price(offer) > cash) offer--;
    if (offer > 0) {
      draw_all();
      want = amount_popup(ch == 'w' ? "Fill your bottles" : "Diesel for the " + boat.name,
                          ch == 'w' ? "drinks" : "litres", want, offer, price);
      if (want <= 0) {
        add_msg("The lugger stands off.");
        return;
      }
      diesel = diesel_for(litres);
    }
  }
  int cost = (ch == 'a') ? 14 : (ch == 'b') ? 18 : (ch == 'c' && boat.guns_mg) ? 55 :
             (ch == 'w' && room > 0) ? room : (ch == 'd' && litres > 0) ? diesel : 0;
  if (cost == 0) {
    add_msg("The lugger stands off.");
    return;
  }
  if (cash < cost) {
    add_msg("\"Come back when you've the money.\" The lugger stands off.");
    return;
  }
  cash -= cost;
  if (ch == 'w') {
    fill_bottles(true, room);
  } else if (ch == 'c') {
    boat.mg_ammo += 50;
  } else if (ch == 'd') {
    boat.fuel = std::min(boat.fuel_max, boat.fuel + litres * 1000);
  } else {
    Item_type* t = ITEM_TYPES.lookup_name(ch == 'a' ? "water" : "bandages");
    for (int i = 0; t && i < (ch == 'a' ? 3 : 2); i++) {
      Item it(t);
      it.prep_for_generation();
      if (!player->add_item(it)) map->add_item(it, player->pos);
    }
  }
  add_msg("You pay $%d. \"Fair winds.\"", cost);
}

void Game::ship_talk(Entity* crewman)
{
  if (!crew_ship.count(crewman->uid) || !ships.count(crew_ship[crewman->uid])) {
    return;
  }
  Ship_info &si = ships[crew_ship[crewman->uid]];
  History &h = worldmap->history;
  if (ship_hostile(si)) {
    add_msg("The %s's crew answer with curses.", ship_word(si));
    return;
  }
  std::string from = h.settlements[si.home].name;
  std::string fac = h.factions[si.faction].name;
  bool trades = (si.kind == SHIP_TRADER || si.kind == SHIP_NOMAD);
  bool fish = (si.kind == SHIP_FISHER);
  std::stringstream menu;
  menu << "The " << ship_word(si) << " out of " << from << " (" << fac <<
          ") hails you back.\n\n  a) Ask for news\n";
  if (trades) menu << "  b) Trade\n";
  if (fish) menu << "  b) Buy fish (3 for $9)\n";
  menu << "\n  Any other key: carry on";
  draw_all();
  long ch = popup_getkey("%s", menu.str().c_str());
  if (ch == 'a') {
    islander_rumour(crewman, si.home);
  } else if (ch == 'b' && trades) {
    outfitter_menu(si.home, true);
    erase();
  } else if (ch == 'b' && fish) {
    if (cash < 9) {
      add_msg("\"Come back with money.\"");
    } else {
      Item_type* t = ITEM_TYPES.lookup_name("raw fish");
      for (int i = 0; t && i < 3; i++) {
        Item it(t);
        it.prep_for_generation();
        if (!player->add_item(it)) map->add_item(it, player->pos);
      }
      cash -= 9;
      add_msg("They pass three fish across. \"Fresh this morning.\"");
    }
  }
  player->use_ap(100);
}

// Into your pack if it fits; otherwise no questions asked, it stays put
bool Game::stow_item(Item it)
{
  if (player->current_weight() + it.get_weight() > player->maximum_weight() ||
      player->current_volume() + it.get_volume() > player->maximum_volume()) {
    return false;
  }
  return player->add_item(it);
}

// Step from your deck, a pier or the shore onto a ship alongside: an empty one,
// a friendly one (she heaves to while you're aboard), or an enemy's, to fight
bool Game::step_onto_ship(Tripoint target)
{
  int id = ship_covering(target);
  if (id == -1 || entities.entity_at(target)) {
    return false;
  }
  if (aboard) {
    aboard = false;
    at_helm = false;
  }
  on_ship = id;
  player->pos = target;
  player->use_ap(150);
  Ship_info &si = ships[id];
  if (si.derelict) {
    add_msg("You climb across onto %s.", ship_label(si).c_str());
  } else if (ship_hostile(si)) {
    add_msg("<c=ltred>You go over the side of the %s, into the middle of her crew!<c=/>", ship_word(si));
  } else {
    add_msg("You climb aboard the %s. Her crew heave to.", ship_word(si));
  }
  return true;
}

// Your boat lies close enough to swing things across to her
bool Game::boat_beside_ship(int id)
{
  if (!boat.exists || !ships.count(id)) return false;
  Tripoint sc = ship_local(ships[id]);
  std::vector<Tripoint> hull_tiles = boat_tiles();
  for (int i = 0; i < hull_tiles.size(); i++) {
    if (rl_dist(hull_tiles[i], sc) <= 6) return true;
  }
  return false;
}

// What's aboard her: a kind of thing at a time or all that fits, into your pack
// or across into your own boat's lockers.  What you leave stays in her hold.
void Game::ship_hold_menu(int id, int mode)
{
  extern int TERM_COLS, TERM_ROWS;
  if (!ships.count(id)) {
    return;
  }
  std::string note;
  Row_picker pick;
  const bool lockers = boat_beside_ship(id);
  while (ships.count(id)) {
    pick.begin();
    std::vector<Item> &hold = ships[id].hold;
    std::vector<std::string> kinds;          // one row for all of a kind
    std::vector<int> count;
    for (int i = 0; i < hold.size(); i++) {
      std::string n = hold[i].get_name_full();
      int k = std::find(kinds.begin(), kinds.end(), n) - kinds.begin();
      if (k == kinds.size()) {
        kinds.push_back(n);
        count.push_back(0);
      }
      count[k]++;
    }
    Window w(0, 0, TERM_COLS, TERM_ROWS);
    w.clear();
    std::string title = std::string("ABOARD ") + ship_label(ships[id]);
    for (int c = 0; c < title.size(); c++) title[c] = toupper(title[c]);
    w.putstr_n(1, 0, c_ltblue, c_black, TERM_COLS - 2, "%s%s", title.c_str(),
               mode == 2 ? "  (what you leave goes over the side)" : "");
    w.putstr_n(1, 1, c_ltgray, c_black, TERM_COLS - 2, "Carrying %d/%d weight, %d/%d volume",
               player->current_weight(), player->maximum_weight(),
               player->current_volume(), player->maximum_volume());
    if (lockers) {
      int used = 0;
      for (int i = 0; i < boat.lockers.size(); i++) used += boat.lockers[i].get_volume();
      w.putstr_n(1, 2, c_ltgray, c_black, TERM_COLS - 2, "The %s's lockers: %d/%d volume",
                 boat.name.c_str(), used, boat.locker_room());
    }
    if (hold.empty()) {
      w.putstr_n(1, 4, c_dkgray, c_black, TERM_COLS - 2, "Nothing left aboard.");
    }
    int shown = std::min(std::min((int)kinds.size(), 26), TERM_ROWS - 8);
    for (int i = 0; i < shown; i++) {
      std::string row = std::string(1, char('a' + i)) + ") " + kinds[i] +
                        (count[i] > 1 ? " x" + num(count[i]) : "");
      w.putstr_n(1, 4 + i, c_ltgray, c_black, 60, "%s", row.c_str());
      pick.add(1, 4 + i, 50, 'a' + i, row);
    }
    if (kinds.size() > shown) {
      w.putstr_raw(1, 4 + shown, c_dkgray, c_black, "...and more under it");
    }
    if (!note.empty()) {
      w.putstr_n(1, TERM_ROWS - 3, c_yellow, c_black, TERM_COLS - 2, "%s", note.c_str());
    }
    w.putstr_n(1, TERM_ROWS - 1, c_dkgray, c_black, TERM_COLS - 2, "%s", lockers ?
               "a-z: take   A-Z: into your lockers   ,: take all   .: all into your lockers   Esc: done" :
               "a-z: take   ,: take all that fits   arrows+Enter: take   Esc: done");
    pick.draw(w);
    w.refresh();
    long ch = input();
    if (ch == '\n' && pick.rows.empty()) break;
    ch = pick.key(ch);
    if (ch == 0) continue;
    note = "";
    if (ch == KEY_ESC) {                 // (q is an item's letter)
      break;
    }
    bool stow = lockers && (ch == '.' || (ch >= 'A' && ch <= 'Z'));
    std::string only;                    // one kind, or everything
    if (ch >= 'a' && ch < 'a' + shown) only = kinds[ch - 'a'];
    else if (stow && ch != '.' && ch < 'A' + shown) only = kinds[ch - 'A'];
    else if (ch != ',' && !(stow && ch == '.')) continue;
    int most = hold.size();
    if (!only.empty()) {
      most = count[std::find(kinds.begin(), kinds.end(), only) - kinds.begin()];
      most = amount_popup((stow ? "Stow " : "Take ") + only, "aboard", most, most);
      if (most <= 0) continue;
    }
    int took = 0, left = 0;
    for (int i = 0; i < hold.size() && took + left < most; i++) {
      if (!only.empty() && hold[i].get_name_full() != only) continue;
      if (stow ? stow_aboard(hold[i], true) : stow_item(hold[i])) {
        hold.erase(hold.begin() + i);
        i--;
        took++;
      } else {
        left++;
      }
    }
    std::string what = !only.empty() ? only + (took > 1 ? " x" + num(took) : "") :
                       num(took) + (took == 1 ? " thing" : " things");
    if (took == 0) {
      note = left == 0 ? "" : only.empty() ? "No room for any of it." : "No room for " + only + ".";
    } else {
      note = (stow ? "You stow " + what + " in the " + boat.name + "'s lockers" :
                     "You take " + what) + (left > 0 ? "; the rest won't fit." : ".");
    }
  }
  erase();
}

// e on or beside a ship nobody's sailing: search her, or strip her bare
bool Game::ship_interact()
{
  int id = on_ship >= 0 ? on_ship : ship_alongside(2);
  if (id == -1 || !ships.count(id) || !ships[id].derelict) {
    return false;
  }
  Ship_info si = ships[id];
  if (si.stripped) {                       // only what came off her is left to see to
    ship_hold_menu(id, 0);
    player->use_ap(100);
    return true;
  }
  draw_all();
  std::string label = ship_label(si);
  label[0] = toupper(label[0]);
  int tank = ship_swamped(si) ? 0 : ship_fuel(id) / 1000;      // litres (sea water, in a wreck)
  long ch = popup_getkey("%s.\n\n  a) Search her (%d %s aboard)\n"
                         "  b) Strip her for timber and fittings (an hour)\n%s\n"
                         "  Any other key: leave her",
                         label.c_str(), (int)si.hold.size(),
                         si.hold.size() == 1 ? "thing" : "things",
                         tank > 0 ? ("  c) Siphon her tank (" + num(tank) + " L)\n").c_str() : "");
  if (ch == 'c' && tank > 0) {
    int n = siphon_ship(id, tank, false);
    if (n <= 0) {
      add_msg("You've nowhere to put her diesel.");
      return true;
    }
    draw_all();
    n = amount_popup("Siphon her tank", "litres", tank, n);
    if (n <= 0) return true;
    siphon_ship(id, n);
    add_msg("You siphon %d litre%s of diesel out of her.", n, n == 1 ? "" : "s");
    player->use_ap(500);
    return true;
  }
  if (ch == 'a') {
    ship_hold_menu(id, 0);
    player->use_ap(100);
    return true;
  }
  if (ch != 'b') {
    return true;
  }
  if (!aboard && on_ship < 0 && map->has_flag(TF_WATER, player->pos) && !wadeable(player->pos)) {
    add_msg("You can't work on her treading water.");
    return true;
  }
  if (aboard) throttle = 0;
  start_work(WORK_STRIP, id, ship_local(si), -1, "", 60,
             std::string("stripping the ") + ship_word(si));
  return true;
}

// The hour's work is done.  What came off her lies in her hold till you've
// moved it; a trader's crates go into yours, or over the side.
void Game::finish_strip_ship(int id)
{
  if (!ships.count(id) || !ships[id].derelict || ships[id].stripped) return;
  Ship_info si = ships[id];
  Tripoint sc = ship_local(si);
  std::vector<Tripoint> deck = ship_tiles(sc, si, si.hx, si.hy);
  int reach = 9999;
  for (int i = 0; i < deck.size(); i++) {
    reach = std::min(reach, aboard ? hull_distance(deck[i]) : rl_dist(deck[i], player->pos));
  }
  if (on_ship != id && reach > 3) {
    add_msg("The %s has drifted out of reach.", ship_word(si));
    return;
  }
// What comes off her: timber and fittings by size, her gear, her stores
  std::vector<std::pair<std::string, int> > haul;
  haul.push_back(std::make_pair(std::string("wood plank"), 2 + si.cls * 2));
  haul.push_back(std::make_pair(std::string("nails"), 1));
  haul.push_back(std::make_pair(std::string("rope"), rng(1, 2)));
  haul.push_back(std::make_pair(std::string("rag"), rng(1, 3)));
  haul.push_back(std::make_pair(std::string("scrap metal"), rng(1, 2 + si.cls)));
  if (si.kind == SHIP_FISHER && !one_in(3)) haul.push_back(std::make_pair(std::string("fishing net"), 1));
  if (si.kind == SHIP_PATROL && one_in(3)) haul.push_back(std::make_pair(std::string("deck machine gun"), 1));
  if (si.cannon) haul.push_back(std::make_pair(std::string("deck cannon"), 1));
  if (si.kind == SHIP_NOMAD && one_in(3)) haul.push_back(std::make_pair(std::string("solar still"), 1));
  if (si.kind == SHIP_TRADER && one_in(3)) haul.push_back(std::make_pair(std::string("deck lantern"), 1));
  for (int i = 0; i < haul.size(); i++) {
    Item_type* t = ITEM_TYPES.lookup_name(haul[i].first);
    for (int k = 0; t && k < haul[i].second; k++) {
      Item it(t);
      it.prep_for_generation();
      ships[id].hold.push_back(it);
    }
  }
// Her diesel: into your boat and cans, then a can or two of her own
  int litres = 0;
  if (!ship_swamped(si)) {
    litres = siphon_ship(id);
    Item_type* can = ITEM_TYPES.lookup_name("diesel can");
    for (int k = 0; can && k < 2 && ship_fuel(id) >= 1000; k++) {
      Item it(can);
      it.charges = std::min(10, ship_fuel(id) / 1000);
      ship_fuel(id) -= it.charges * 1000;
      ships[id].hold.push_back(it);
    }
    ship_fuel(id) = 0;
  }
// A trader's cargo: into your hold while there's room, the rest over the side
  int cargo = (si.kind == SHIP_TRADER) ? rng(2, 4) : (si.kind == SHIP_NOMAD) ? 1 : 0;
  int crates = 0, floated = 0;
  if (boat_beside_ship(id)) {
    const char* goods[] = { "salvage", "food", "fuel", "medical supplies", "liquor" };
    int values[] = { 60, 40, 80, 120, 90 };
    for (; crates < cargo && hold_used() < boat.hold_max; crates++) {
      int k = rng(0, 4);
      Contract ct;
      ct.cargo = goods[k];
      ct.crates = 1;
      ct.lost = 0;
      ct.value = values[k];
      ct.from = ct.to = -1;
      ct.faction = -1;
      ct.pay = 0;
      ct.deadline = 2000000000;
      ct.overdue = false;
      contracts.push_back(ct);
    }
  }
  Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
  for (int tries = 0; crate && tries < 60 && crates + floated < cargo; tries++) {
    Tripoint p(sc.x + rng(-3, 3), sc.y + rng(-3, 3), sc.z);
    if (!map->has_flag(TF_WATER, p) || map->furniture_at(p) || ship_at(p) || boat_occupies(p)) continue;
    Furniture f;
    f.set_type(crate);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, p);
    floated++;
  }
  ships[id].stripped = true;
  ships[id].hull = std::min(ships[id].hull, ships[id].hull_max / 6);   // open to the sea
  std::stringstream ss;
  ss << "You strip the " << ship_word(si) << " of everything worth having";
  if (crates > 0) ss << ", and swing " << crates << (crates == 1 ? " crate" : " crates") <<
                  " of her cargo into your hold";
  if (floated > 0) ss << "; " << floated << (floated == 1 ? " crate goes" : " crates go") <<
                  " over the side";
  if (litres > 0) ss << ". You drain " << litres << (litres == 1 ? " litre" : " litres") << " of diesel from her tank";
  ss << ". She's settling.";
  add_msg("%s", ss.str().c_str());
  ship_hold_menu(id, 0);
}

// Test mode (D l): a ship of the given kind a few tiles off
bool Game::debug_spawn_ship(int kind)
{
  if (kind == SHIP_KIND_MAX) {                // the gunboat
    kind = SHIP_BANDIT;
    want_gunboat = true;
  }
  History &h = worldmap->history;
  Point here = player_world_tile();
  int best = -1, best_d = 9999;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
    Faction_type ft = h.factions[h.settlements[s].faction].type;
    if ((kind == SHIP_BANDIT) != (ft == FACTION_BANDITS)) continue;
    if (kind == SHIP_PATROL && ft != FACTION_MILITARY) continue;
    int d = rl_dist(here, h.settlements[s].pos);
    if (d < best_d) { best_d = d; best = s; }
  }
  return best != -1 && spawn_ship(kind, best, true);
}
