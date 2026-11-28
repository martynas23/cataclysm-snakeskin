// Snakeskin: ships about their business.  Fishing boats lie off the coasts
// with their nets out, traders run between harbors, patrols sweep the waters
// round their home, nomad boats wander, and bandit boats hunt.  They're
// spawned out of sight round the player (more nearby busy harbors), sail
// themselves here rather than through the monster AI, and are quietly
// removed once well out of sight - so they come and go over the horizon.
//
// Each is a monster (so guns hit her and she can be sunk) plus a Ship_info
// record: owner, home, kind, hull class, heading, destination.  Her hull is a
// real footprint (boat_offsets, centred on the monster); your boat can't sail
// through it and she steers round land, your hull and other ships.
// Alongside, c hails her: news, and trade with traders and fishermen.
// Fire on her and she turns on you (patrols) or runs; sinking her costs you
// with her owners.  Bandit boats come for you unless you're one of theirs.

#include "game.h"
#include "globals.h"
#include "rng.h"
#include "window.h"
#include <cmath>
#include <sstream>
#include <set>

namespace {

const char* SHIP_TYPE[SHIP_KIND_MAX] = { "fishing boat", "trading ship", "patrol boat",
                                         "nomad boat", "bandit boat" };

const int HEADS[8][2] = { {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1}, {0,-1}, {1,-1} };

int head_index(int hx, int hy)
{
  for (int i = 0; i < 8; i++) {
    if (HEADS[i][0] == hx && HEADS[i][1] == hy) return i;
  }
  return 0;
}

// The cardinal heading nearest a direction (ships keep to the four
// headings, where their hulls draw clean, and edge sideways for the rest)
void heading_to(float dx, float dy, int &hx, int &hy)
{
  if (std::fabs(dx) < 0.001f && std::fabs(dy) < 0.001f) return;
  if (std::fabs(dx) >= std::fabs(dy)) { hx = dx > 0 ? 1 : -1; hy = 0; }
  else                                { hx = 0; hy = dy > 0 ? 1 : -1; }
}

int ship_kind_of(const std::string &name)
{
  for (int k = 0; k < SHIP_KIND_MAX; k++) {
    if (name == SHIP_TYPE[k]) return k;
  }
  return -1;
}

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

} // namespace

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

// Is any ship's hull over this tile?
bool Game::ship_at(Tripoint local, int ignore_uid)
{
  if (ships.empty()) {
    return false;
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e->uid == ignore_uid || !ships.count(e->uid)) continue;
    if (rl_dist(e->pos, local) > 5 || e->pos.z != local.z) continue;
    const Ship_info &si = ships[e->uid];
    std::vector<Tripoint> t = ship_tiles(e->pos, si, si.hx, si.hy);
    for (int i = 0; i < t.size(); i++) {
      if (t[i] == local) return true;
    }
  }
  return false;
}

bool Game::ship_hostile(Entity* ent)
{
  if (!ent || !ships.count(ent->uid) || !ent->is_monster()) {
    return false;
  }
  const Ship_info &si = ships[ent->uid];
  Monster* m = static_cast<Monster*>(ent);
  if (si.sated) {
    return false;
  }
  if (m->angry) {
    return si.kind == SHIP_PATROL || si.kind == SHIP_BANDIT;
  }
  if (si.kind == SHIP_BANDIT) {
    return !(home_kind() == FACTION_BANDITS && get_standing(si.faction) > -20);
  }
  if (si.kind == SHIP_PATROL) {
    return si.faction >= 0 && get_standing(si.faction) <= -40;
  }
  return false;
}

// The paint (1 red .. 7 black) nearest a faction's colour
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

// The nearest ship whose hull is within max_d of yours
Entity* Game::ship_alongside(int max_d)
{
  Entity* best = NULL;
  int best_d = 9999;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (!ships.count(e->uid) || e->dead) continue;
    const Ship_info &si = ships[e->uid];
    std::vector<Tripoint> t = ship_tiles(e->pos, si, si.hx, si.hy);
    int d = 9999;
    for (int i = 0; i < t.size(); i++) {
      d = std::min(d, aboard ? hull_distance(t[i]) : rl_dist(t[i], player->pos));
    }
    if (d <= max_d && d < best_d) {
      best_d = d;
      best = e;
    }
  }
  return best;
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

// ---- Forget ships that are gone (sunk elsewhere, dropped off the map)
  if (turn % 20 == 0 && !ships.empty()) {
    std::set<int> alive;
    for (std::list<Entity*>::iterator e = entities.instances.begin();
         e != entities.instances.end(); e++) {
      if (!(*e)->dead) alive.insert((*e)->uid);
    }
    for (std::map<int, Ship_info>::iterator s2 = ships.begin(); s2 != ships.end();) {
      if (alive.count(s2->first)) s2++;
      else ships.erase(s2++);
    }
  }

// ---- Sail, fight, or leave
  std::list<Entity*>::iterator it = entities.instances.begin();
  while (it != entities.instances.end()) {
    Entity* ent = *it;
    if (!ships.count(ent->uid) || ent->dead || !ent->is_monster()) {
      it++;
      continue;
    }
    Ship_info &si = ships[ent->uid];
    Monster* mon = static_cast<Monster*>(ent);
    int d = aboard ? hull_distance(ent->pos) : rl_dist(ent->pos, player->pos);
    bool gone = (ent->pos.x < 8 || ent->pos.y < 8 || ent->pos.x >= N - 8 ||
                 ent->pos.y >= N - 8) || d > sight + 30;   // over the horizon
// Hit: she knows who did it
    if (!mon->angry && mon->current_hp < mon->max_hp) {
      mon->angry = true;
      if (si.faction >= 0 && si.kind != SHIP_BANDIT) {
        change_standing(si.faction, -10, false);
        add_grudge(si.faction, GRUDGE_BLOOD);
      }
      add_msg("<c=yellow>Shouts carry across the water from the %s.<c=/>",
              SHIP_TYPE[si.kind]);
    }
    bool hostile = ship_hostile(ent);
// Fighting: bandits shoot and board, patrols use the deck gun
    if (hostile && aboard && !gone) {
      if (si.kind == SHIP_BANDIT) {
        if (d <= 12 && d > 1 && rng(1, 100) <= 6) {
          damage_hull(rng(1, 3), "Rifle rounds from the bandit boat splinter the gunwale.");
        }
        if (d <= 1 && one_in(2)) {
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
          mon->angry = false;
          hostile = false;
        }
      } else if (si.kind == SHIP_PATROL && d <= 14 && d > 1 && rng(1, 100) <= 5) {
        damage_hull(rng(2, 5), "The patrol boat's deck gun hammers your hull.");
      }
    }
// Sailing
    if (!gone && turn >= si.next_move) {
      int speed = (si.kind == SHIP_PATROL || si.kind == SHIP_BANDIT) ? 1 : 2;
      si.next_move = turn + speed;
      bool fishing = (si.kind == SHIP_FISHER && !mon->angry);
      Tripoint a = to_absolute(ent->pos);
      bool there = rl_dist(Point(a.x, a.y), si.dest) <= 3;
      if (fishing && there && !one_in(600)) {
        // nets out: she lies where she is
      } else {
        if (fishing && there) {               // shifting to a new spot
          si.dest = Point(a.x + rng(-15, 15), a.y + rng(-15, 15)); si.best_d = 999999;
        }
        float dx, dy;
        if (hostile && d <= 30) {             // after you
          dx = player->pos.x - ent->pos.x;
          dy = player->pos.y - ent->pos.y;
        } else if (mon->angry && d <= 25) {   // away from you
          dx = ent->pos.x - player->pos.x;
          dy = ent->pos.y - player->pos.y;
        } else {
          if (there && si.kind != SHIP_FISHER) {   // past you: on to where she's bound
            if (si.goal.x >= 0) {
              si.dest = si.goal; si.best_d = 999999;
              si.goal = Point(-1, -1);
            } else {
              si.dest = Point(a.x + rng(-300, 300), a.y + rng(-300, 300)); si.best_d = 999999;
            }
          }
          dx = si.dest.x - a.x;
          dy = si.dest.y - a.y;
        }
        int want_x = si.hx, want_y = si.hy;
        heading_to(dx, dy, want_x, want_y);
// Moves to try: ahead on her heading with a sideways edge toward the minor
// axis now and then, plain ahead, the other axis, the turns, then astern.
// Each is (step x, step y, heading x, heading y).
        float ax = std::fabs(dx), ay = std::fabs(dy);
        int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
        bool edge = (want_x != 0) ? (ay > 0.5f && rng(0, (int)ax) < (int)ay)
                                  : (ax > 0.5f && rng(0, (int)ay) < (int)ax);
        int tries_[6][4] = {
          { want_x + (want_x == 0 && edge ? sx : 0), want_y + (want_y == 0 && edge ? sy : 0),
            want_x, want_y },
          { want_x, want_y, want_x, want_y },
          { want_x == 0 ? sx : 0, want_y == 0 ? sy : 0,
            want_x == 0 ? sx : 0, want_y == 0 ? sy : 0 },
          { want_y, want_x, want_y, want_x },
          { -want_y, -want_x, -want_y, -want_x },
          { -want_x, -want_y, -want_x, -want_y } };
        for (int o = 0; o < 6; o++) {
          int mx = tries_[o][0], my = tries_[o][1];
          int hx = tries_[o][2], hy = tries_[o][3];
          if (hx == 0 && hy == 0) continue;
          Tripoint np(ent->pos.x + mx, ent->pos.y + my, ent->pos.z);
          std::vector<Tripoint> t = ship_tiles(np, si, hx, hy);
          bool ok = true;
          for (int k = 0; k < t.size() && ok; k++) {
            Tripoint p = t[k];
            Entity* e = entities.entity_at(p);
            ok = p.x >= 1 && p.y >= 1 && p.x < N - 1 && p.y < N - 1 &&
                 map->has_flag(TF_WATER, p) && map->get_name(p) != "reef" &&
                 !boat_occupies(p) && (!e || e == ent) && !ship_at(p, ent->uid) &&
                 !(p == player->pos);
          }
          if (ok) {
            ent->pos = np;
            si.hx = hx;
            si.hy = hy;
            break;
          }
        }
        int dnow = rl_dist(Point(a.x, a.y), si.dest);
        if (dnow < si.best_d) {
          si.best_d = dnow;
          si.stuck = 0;
        } else {
          si.stuck++;
        }
// Hemmed in (a point she can't reach, a pier in the way): give it up
        if (si.stuck >= 12) {
          si.stuck = 0;
          si.best_d = 999999;
          if (si.goal.x >= 0) {
            si.dest = si.goal; si.best_d = 999999;
            si.goal = Point(-1, -1);
          } else {
            si.dest = Point(a.x + rng(-300, 300), a.y + rng(-300, 300)); si.best_d = 999999;
          }
        }
      }
    }
    if (gone) {
      ships.erase(ent->uid);
      it = entities.erase(it);
      delete ent;
    } else {
      it++;
    }
  }

// ---- New arrivals, now and then, from over the horizon
  if (turn % 20 != 0 || turn < ship_spawn_wait) {
    return;
  }
  if (worldmap->get_altitude(here.x, here.y) > 0 && !aboard && port_here() == -1) {
// Ashore inland: only look for ships if there's sea in the loaded map nearby
    bool sea = false;
    for (int dx = -2; dx <= 2 && !sea; dx++) {
      for (int dy = -2; dy <= 2 && !sea; dy++) {
        sea = worldmap->get_altitude(here.x + dx, here.y + dy) <= 0;
      }
    }
    if (!sea) return;
  }
  std::vector<int> nearby;
  std::vector<int> weight;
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
// Whose, and what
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
  Ship_info si;
  si.home = s;
  si.faction = h.settlements[s].faction;
  si.sated = false;
  si.stuck = 0;
  si.best_d = 999999;
  si.hx = 1;
  si.hy = 0;
  Faction_type ft = h.factions[si.faction].type;
  switch (ft) {
    case FACTION_BANDITS:  si.kind = SHIP_BANDIT; break;
    case FACTION_TRADERS:  si.kind = one_in(5) ? SHIP_FISHER : SHIP_TRADER; break;
    case FACTION_MILITARY: si.kind = one_in(3) ? SHIP_FISHER : SHIP_PATROL; break;
    case FACTION_NOMADS:   si.kind = one_in(3) ? SHIP_FISHER : SHIP_NOMAD; break;
    default:               si.kind = one_in(4) ? SHIP_TRADER : SHIP_FISHER; break;
  }
  switch (si.kind) {
    case SHIP_FISHER: si.cls = one_in(3) ? 2 : 0; break;   // trawler or skiff
    case SHIP_TRADER: si.cls = one_in(2) ? 3 : 1; break;   // coaster or cutter
    case SHIP_PATROL: si.cls = 1; break;
    case SHIP_NOMAD:  si.cls = 2; break;
    default:          si.cls = 0; break;
  }
// Bound for: another harbor (traders), round home (patrols), anywhere (nomads)
  Point bound = here;
  if (si.kind == SHIP_TRADER) {
    for (int tries = 0; tries < 20; tries++) {
      int o = rng(0, h.settlements.size() - 1);
      if (o != s && h.settlements[o].state == SETTLEMENT_ALIVE &&
          rl_dist(h.settlements[o].pos, here) <= 50) {
        bound = h.settlements[o].pos;
        break;
      }
    }
  } else if (si.kind == SHIP_PATROL) {
    bound = Point(h.settlements[s].pos.x + rng(-10, 10), h.settlements[s].pos.y + rng(-10, 10));
  } else {
    bound = Point(here.x + rng(-25, 25), here.y + rng(-25, 25));
  }
  si.goal = Point(bound.x * SUBMAP_SIZE + SUBMAP_SIZE / 2, bound.y * SUBMAP_SIZE + SUBMAP_SIZE / 2);
  Tripoint me = to_absolute(player->pos);
  Monster_type* type = MONSTER_TYPES.lookup_name(SHIP_TYPE[si.kind]);
  if (!type) {
    return;
  }
// Where: open water just out of sight (fishing boats nearby a coast)
  for (int tries = 0; tries < 60; tries++) {
    float ang = rng(0, 359) * 3.14159265f / 180.0f;
    int r = rng(sight + 4, sight + 16);
    Tripoint p(player->pos.x + (int)(cosf(ang) * r), player->pos.y + (int)(sinf(ang) * r),
               player->pos.z);
    if (p.x < 12 || p.y < 12 || p.x >= N - 12 || p.y >= N - 12) continue;
    if (map->senses(player->pos, p, sight + 4, SENSE_SIGHT)) continue;
    Tripoint a = to_absolute(p);
    Point wt(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
    if (si.kind == SHIP_FISHER) {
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
// Her course takes her past you, well off to one side, then on to where
// she's bound
      float px = -(float)(me.y - a.y), py = (float)(me.x - a.x);
      float pl = std::sqrt(px * px + py * py);
      if (pl < 1) pl = 1;
      int side = rng(6, 12) * (one_in(2) ? 1 : -1);
      si.dest = Point(me.x + (me.x - a.x) / 3 + (int)(px / pl * side),
                      me.y + (me.y - a.y) / 3 + (int)(py / pl * side));
      Tripoint dl = to_local(Tripoint(si.dest.x, si.dest.y, 0));
      if (!map->has_flag(TF_WATER, dl)) {     // that side's land: the other side
        si.dest = Point(me.x + (me.x - a.x) / 3 - (int)(px / pl * side),
                        me.y + (me.y - a.y) / 3 - (int)(py / pl * side));
        dl = to_local(Tripoint(si.dest.x, si.dest.y, 0));
        if (!map->has_flag(TF_WATER, dl)) {
          si.dest = si.goal; si.best_d = 999999;                    // no passing by: straight on
          si.goal = Point(-1, -1);
        }
      }
    }
    heading_to(si.dest.x - a.x, si.dest.y - a.y, si.hx, si.hy);
    std::vector<Tripoint> t = ship_tiles(p, si, si.hx, si.hy);
    bool ok = true;
    for (int k = 0; k < t.size() && ok; k++) {
      ok = map->has_flag(TF_WATER, t[k]) && map->get_name(t[k]) != "reef" &&
           !entities.entity_at(t[k]) && !boat_occupies(t[k]) && !ship_at(t[k]);
    }
    if (!ok) continue;
    Monster* mon = new Monster(type);
    mon->pos = p;
    entities.add_entity(mon);
    si.next_move = turn + rng(1, 4);
    ships[mon->uid] = si;
    return;
  }
  ship_spawn_wait = turn + 100;               // no room just now: try later
}

// c, alongside: hail her
bool Game::ship_talk()
{
  Entity* ent = ship_alongside(2);
  if (!ent) {
    return false;
  }
  Ship_info &si = ships[ent->uid];
  History &h = worldmap->history;
  if (ship_hostile(ent) || static_cast<Monster*>(ent)->angry) {
    add_msg("The %s's crew answer with curses.", SHIP_TYPE[si.kind]);
    return true;
  }
  std::string from = h.settlements[si.home].name;
  std::string fac = h.factions[si.faction].name;
  bool trades = (si.kind == SHIP_TRADER || si.kind == SHIP_NOMAD);
  bool fish = (si.kind == SHIP_FISHER);
  std::stringstream menu;
  menu << "The " << SHIP_TYPE[si.kind] << " out of " << from << " (" << fac <<
          ") hails you back.\n\n  a) Ask for news\n";
  if (trades) menu << "  b) Trade\n";
  if (fish) menu << "  b) Buy fish (3 for $9)\n";
  menu << "\n  Any other key: carry on";
  draw_all();
  long ch = popup_getkey("%s", menu.str().c_str());
  if (ch == 'a') {
    islander_rumour(ent, si.home);
  } else if (ch == 'b' && trades) {
    outfitter_menu(si.home);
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
  return true;
}

// Sunk by you: her owners won't forget; her cargo floats
void Game::ship_sunk(Entity* ent)
{
  if (!ships.count(ent->uid)) {
    return;
  }
  Ship_info si = ships[ent->uid];
  ships.erase(ent->uid);
  int crates = (si.kind == SHIP_TRADER) ? rng(2, 4) : (si.kind == SHIP_NOMAD) ? rng(1, 2) : 0;
  Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
  int made = 0;
  for (int i = 0; crate && i < 30 && made < crates; i++) {
    Tripoint p(ent->pos.x + rng(-3, 3), ent->pos.y + rng(-3, 3), ent->pos.z);
    if (!map->has_flag(TF_WATER, p) || map->furniture_at(p) || boat_occupies(p)) continue;
    Furniture f;
    f.set_type(crate);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, p);
    made++;
  }
  add_msg("<c=yellow>The %s goes down.%s<c=/>", SHIP_TYPE[si.kind],
          made > 0 ? " Crates bob up where she sank." : "");
  if (si.faction >= 0 && si.kind != SHIP_BANDIT) {
    change_standing(si.faction, -20, false);
    add_grudge(si.faction, GRUDGE_BLOOD);
  }
  if (si.kind == SHIP_TRADER || si.kind == SHIP_FISHER || si.kind == SHIP_NOMAD) {
    quest_event(QUEST_RAID, "");
  }
}

// Test mode (D l): a ship of the given kind a few tiles off
bool Game::debug_spawn_ship(int kind)
{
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
  if (best == -1) {
    return false;
  }
  Ship_info si;
  si.home = best;
  si.faction = h.settlements[best].faction;
  si.kind = kind;
  si.cls = (kind == SHIP_TRADER) ? 3 : (kind == SHIP_PATROL) ? 1 : (kind == SHIP_NOMAD) ? 2 : 0;
  si.hx = 1; si.hy = 0;
  si.sated = false;
  si.stuck = 0;
  si.best_d = 999999;
  si.next_move = time.get_turn() + 5;
  Monster_type* type = MONSTER_TYPES.lookup_name(SHIP_TYPE[kind]);
  for (int tries = 0; type && tries < 40; tries++) {
    Tripoint p = find_sea_spot(2, 4);
    if (p.x == -1) continue;
    std::vector<Tripoint> t = ship_tiles(p, si, si.hx, si.hy);
    bool ok = true;
    for (int k = 0; k < t.size() && ok; k++) {
      ok = map->has_flag(TF_WATER, t[k]) && !entities.entity_at(t[k]) &&
           !boat_occupies(t[k]) && !ship_at(t[k]);
    }
    if (!ok) continue;
    Tripoint a = to_absolute(p);
    si.dest = Point(a.x, a.y);
    si.goal = Point(-1, -1);
    Monster* mon = new Monster(type);
    mon->pos = p;
    entities.add_entity(mon);
    ships[mon->uid] = si;
    return true;
  }
  return false;
}
