// Snakeskin: in the water.  A sunk boat no longer kills you outright - you
// swim.  Deep water wears you out fast (sooner with a heavy pack or in rough
// seas) and then drowns you; holding on to floating wreckage stops the drain,
// shallows or land let you get your breath back, an empty ship or your own
// boat can be climbed, and a friendly crew will haul you aboard and put you
// ashore at their harbor.  Also: taking an abandoned ship for your own.
#include "game.h"
#include "globals.h"
#include "window.h"
#include "rng.h"
#include "monster.h"
#include <algorithm>
#include <sstream>

const char* ship_kind_name(int k);
std::string save_str(const std::string &s);
std::string load_str(std::istream &in);

namespace {
// turns of hard swimming in calm water, unladen (a diver lasts half as long again)
#define BREATH_MAX (GAME.role_is("Diver") ? 120 : 80)
const char* NEW_NAMES[] = { "Kittiwake", "Second Chance", "Tern", "Driftwood", "Salt Wife",
                            "Lucky Ann", "Fulmar", "Black Dog", "Whelk", "Marigold" };
}

namespace {
bool deep_water(Map* map, Tripoint p)
{
  Tile* t = map->get_tile(p);
  return t && t->terrain && map->has_flag(TF_WATER, p) && t->terrain->movecost == 0;
}
}

bool Game::swimming()
{
  return player && map && !aboard && on_ship < 0 && deep_water(map, player->pos);
}

bool Game::stranded()
{
  return swimming() || (!aboard && on_ship < 0 && !boat.exists);
}

bool Game::clinging()
{
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Furniture* f = map->furniture_at(player->pos + Point(dx, dy));
      if (f && f->get_name() == "floating crate") return true;
    }
  }
  return false;
}

// A step into deep water (swimming already, or going in on purpose)
bool Game::swim_move(Tripoint target)
{
  if (!deep_water(map, target) || boat_occupies(target) || ship_covering(target) != -1) {
    return false;
  }
  if (!swimming() && !msg_query_yn("Swim out into deep water?")) {
    return true;
  }
  if (!swimming()) {
    add_msg("You wade out until the bottom drops away, and swim.");
  }
  player->pos = target;
  player->use_ap(220);
  return true;
}

// Every turn: wear out in deep water, get your breath back out of it
void Game::swim_tick()
{
  if (game_over || !player) {
    return;
  }
  if (!swimming()) {
    if (swim_breath < BREATH_MAX) swim_breath = std::min(BREATH_MAX, swim_breath + 3);
    return;
  }
  int was = swim_breath;
  int drain = 1;
  if (player->current_weight() * 10 > player->maximum_weight() * 6) drain++;
  if (worldmap && worldmap->roughness(player_world_tile().x, player_world_tile().y) >= 1) drain++;
  swim_breath -= drain;
  if (was > BREATH_MAX / 2 && swim_breath <= BREATH_MAX / 2) {
    add_msg("<c=yellow>Your arms are getting heavy.<c=/>");
  } else if (was > BREATH_MAX / 5 && swim_breath <= BREATH_MAX / 5) {
    add_msg("<c=ltred>You're struggling to keep your head above water.<c=/>");
  }
  if (swim_breath <= 0) {
    swim_breath = 0;
    add_msg("<c=red>You go under and swallow seawater.<c=/>");
    player->take_damage_no_armor(DAMAGE_BASH, rng(5, 9), "drowning", BODY_PART_TORSO);
    player->activity = Player_activity();
  }
}

// Your boat is gone: into the water, wreckage around you
void Game::boat_sunk()
{
  std::string name = boat.name;
  Tripoint here = player->pos;
  bool was_aboard = aboard;
  boat.exists = false;
  aboard = false;
  at_helm = false;
  throttle = 0;
  if (!was_aboard) {
    add_msg("<c=red>The %s goes down at her moorings.<c=/>", name.c_str());
    return;
  }
// Bits of her come up: something to hold on to, now and then
  Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
  int made = 0, want = rng(0, 2);
  for (int i = 0; crate && i < 40 && made < want; i++) {
    Tripoint p(here.x + rng(-3, 3), here.y + rng(-3, 3), here.z);
    if (p == here || !map->has_flag(TF_WATER, p) || map->furniture_at(p) ||
        ship_covering(p) != -1) continue;
    Furniture f;
    f.set_type(crate);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, p);
    made++;
  }
  swim_breath = BREATH_MAX;
  popup("Water pours through the broken hull faster than you can bail. The %s rolls "
        "over and sinks, taking everything in her hold with her, and you're in the sea.",
        name.c_str());
  add_msg("<c=red>The %s goes down. You're in the water.<c=/>", name.c_str());
}

// Swimming into a ship's side: a friendly crew haul you out and carry you home
bool Game::rescue_aboard(Tripoint target)
{
  if (!swimming()) return false;
  int id = ship_covering(target);
  if (id == -1 || !ships.count(id)) return false;
  Ship_info &si = ships[id];
  if (si.derelict || ship_hostile(si) || si.crew.empty()) return false;
  History &h = worldmap->history;
  if (si.home < 0 || si.home >= h.settlements.size() ||
      h.settlements[si.home].state != SETTLEMENT_ALIVE) {
    return false;
  }
  rescue_by(id);
  return true;
}

void Game::rescue_by(int id)
{
  Ship_info &si = ships[id];
  History &h = worldmap->history;
  int home = si.home;
  bool wet = swimming();
  std::string kind = ship_kind_name(si.kind);
  std::string where = h.settlements[home].name;
  Point dest = h.settlements[home].pos;
  int hours = std::max(1, rl_dist(player_world_tile(), dest) / 6 + 1);
  if (wet) {
    popup("Hands reach down from the %s and haul you over the side. They wrap you in "
          "a blanket and carry you to %s.", kind.c_str(), where.c_str());
  } else {
    popup("The %s's crew row in and take you off, and carry you to %s.",
          kind.c_str(), where.c_str());
  }
  remove_ship(id);
  debug_teleport_quiet(dest);
  time += HOURS(hours);
  for (int i = 0; i < HP_PART_MAX; i++) body_wet[i] = std::min(body_wet[i], 40);
  swim_breath = BREATH_MAX;
  know_harbor(home);
  add_msg("The crew of the %s put you ashore at %s.", kind.c_str(), where.c_str());
}

// Shout and wave: the nearest friendly ship you can see turns to pick you up
void Game::hail_for_help()
{
  player->use_ap(100);
  make_sound("someone shouting", 15, player->pos);
  int sight = std::min(30, player->sight_range(get_light_level()));
  History &h = worldmap->history;
  int best = -1, best_d = 9999;
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    Ship_info &si = it->second;
    if (si.derelict || si.crew.empty() || ship_hostile(si) || si.home < 0 ||
        si.home >= h.settlements.size() || h.settlements[si.home].state != SETTLEMENT_ALIVE) {
      continue;
    }
    std::vector<Tripoint> hull = ship_tiles(ship_local(si), si, si.hx, si.hy);
    int d = 9999;
    bool seen = false;
    for (int i = 0; i < hull.size(); i++) {
      d = std::min(d, rl_dist(hull[i], player->pos));
      seen = seen || player->can_sense(map, hull[i].x, hull[i].y);
    }
    if (seen && d <= sight && d < best_d) {
      best_d = d;
      best = it->first;
    }
  }
  if (best == -1) {
    add_msg("You shout and wave. Nobody answers.");
    return;
  }
  Ship_info &si = ships[best];
  if (si.fetch) {
    add_msg("You shout and wave. The %s is coming.", ship_kind_name(si.kind));
    return;
  }
  si.fetch = true;
  si.fetch_stuck = 0;
  add_msg("You shout and wave. Someone aboard the %s waves back, and she turns toward you.",
          ship_kind_name(si.kind));
}

// Taking an abandoned ship: she's yours, and the boat you had is left adrift
bool Game::claim_ship(int id)
{
  if (!ships.count(id) || !ships[id].derelict) return false;
  if (ship_swamped(ships[id])) {
    add_msg("She's half under water. She'll never sail again.");
    return true;
  }
  Ship_info si = ships[id];
  std::string kind = si.cannon ? "bandit gunboat" : ship_kind_name(si.kind);
  bool had = boat.exists;
  std::string what = si.owned ? "the " + si.stored.name : "the abandoned " + kind;
  if (had) {
    if (!query_yn("Take %s and leave the %s moored here?", what.c_str(), boat.name.c_str())) {
      return true;
    }
  } else if (!si.owned && !query_yn("Take the abandoned %s for your own?", kind.c_str())) {
    return true;
  }
  if (!ships[id].hold.empty()) {
    ship_hold_menu(id, 2);
    if (!ships.count(id)) return true;
  }
  std::string name;
  if (!si.owned) {
    name = string_input_popup("Name her:");
    if (name.empty()) name = NEW_NAMES[rng(0, sizeof(NEW_NAMES) / sizeof(NEW_NAMES[0]) - 1)];
  }
  Tripoint deck = ship_local(si);
// The old boat drifts where you left her, an empty ship like any other
  if (had) {
    Ship_info old;
    old.faction = -1;
    old.home = -1;
    old.kind = (boat.cls == 1 || boat.cls == 3) ? SHIP_TRADER : SHIP_FISHER;
    old.cls = boat.cls;
    old.pos = boat.pos;
    old.hx = (boat.headx != 0 && boat.heady != 0) ? boat.headx : boat.headx;
    old.hy = (boat.headx != 0 && boat.heady != 0) ? 0 : boat.heady;
    old.dest = Point(old.pos.x, old.pos.y);
    old.goal = Point(-1, -1);
    old.next_move = 0;
    old.sated = old.angry = false;
    old.derelict = true;
    old.stuck = 0;
    old.best_d = 999999;
    old.hull = std::max(1, boat.hull);
    old.hull_max = std::max(old.hull, boat.hull_max);
    old.recall = false;
    old.shore_quiet = 0;
    old.owned = true;
    old.fetch = false;
    old.fetch_stuck = 0;
    old.stored = boat;
    boat.exists = false;
    ships[next_ship_id++] = old;
  }
  int tank = ship_fuel(id);
  ships[id].hold.clear();
  on_ship = -1;
  ships.erase(id);
  Boat nb;
  if (si.owned) {
    nb = si.stored;                          // one of yours: just as you left her
    nb.exists = true;
    nb.hull = std::max(1, std::min(si.hull, nb.hull_max));
  } else {
    nb.exists = true;
    nb.name = name;
    nb.cls = si.cls;
    nb.paint = (si.kind == SHIP_BANDIT) ? 7 : ship_paint(si.faction);
    nb.recompute();
    if (si.cannon) {                         // a gunboat keeps her gun, on her foredeck
      std::vector<Point> slots = deck_slots(nb.cls);
      int best = -1, best_d = 9999;
      for (int i = 0; i < slots.size() && i < nb.deck.size(); i++) {
        int d = abs(slots[i].x - 2) * 2 + abs(slots[i].y);
        if (nb.deck[i].empty() && d < best_d) { best_d = d; best = i; }
      }
      if (best >= 0) nb.deck[best] = "cannon";
      nb.shells = rng(2, 6);
      nb.recompute();
    }
    nb.hull = std::max(1, si.hull * nb.hull_max / std::max(1, si.hull_max));
    nb.fuel = std::min(tank, nb.fuel_max);
  }
  nb.pos = to_absolute(deck);
  nb.headx = si.hx;
  nb.heady = si.hy;
  boat = nb;
  aboard = true;
  player->pos = deck;
  throttle = 0;
  at_helm = true;
  deck_uv = Point(0, 0);
  steer_hx = boat.headx;
  steer_hy = boat.heady;
  add_msg("You take the helm of the %s, a %s (hull %d/%d).", boat.name.c_str(),
          boat.class_name().c_str(), boat.hull, boat.hull_max);
  return true;
}

// A whole boat on one line (the fleet block of the save)
std::string Game::boat_save_line(const Boat &b)
{
  std::stringstream ss;
  ss << save_str(b.name) << " " << b.cls << " " << b.plating << " " << b.engine << " " <<
        b.hold_level << " " << b.invested << " " << b.guns_mg << " " << b.guns_cannon << " " <<
        b.mg_ammo << " " << b.shells << " " << b.paint << " " << b.deck.size();
  for (int i = 0; i < b.deck.size(); i++) ss << " " << save_str(b.deck[i]);
  return ss.str();
}

Boat Game::boat_load_line(std::istream &in)
{
  Boat b;
  b.name = load_str(in);
  int n = 0;
  in >> b.cls >> b.plating >> b.engine >> b.hold_level >> b.invested >> b.guns_mg >>
        b.guns_cannon >> b.mg_ammo >> b.shells >> b.paint >> n;
  b.deck.clear();
  for (int i = 0; i < n; i++) b.deck.push_back(load_str(in));
  b.exists = false;
  b.recompute();
  b.fuel = b.fuel_max;                       // XTRA "fleetfuel" says otherwise
  return b;
}

