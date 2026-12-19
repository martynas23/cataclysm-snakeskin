// Snakeskin: spoiling food, and curing meat and fish to keep it (2026-12-19).
//
// Food with `spoils:` (hours at 15 C) ages by the warmth where it lies: frozen
// it keeps, in a cellar it keeps longer, in summer it goes fast.  Item::rot is
// minutes of spoiling at 15 C, Item::rot_turn the turn it was last brought up
// to date.  Everything carried, stowed or lying on the loaded map is aged every
// hour; a place that's been off the map catches up when it next loads, from the
// day-by-day warmth of where it lay (no weather).
//
// Curing: salt (bought, found, or boiled out of sea water), then a drying rack
// (sun and dry air; rain soaks it, cellars are too damp) or a smoking rack (a
// lit fire beside it, and you there to tend it - off the loaded map the fire's
// out).  What hangs there is kept in `racks`, not on the ground.
#include "game.h"
#include "globals.h"
#include "rng.h"
#include "window.h"
#include "map.h"
#include "player.h"
#include <algorithm>
#include <sstream>

bool farm_terrain(const std::string &ter);

namespace {

const int CURE_DONE = 1000;
const int RACK_MAX = 12;                  // pieces on one rack

// What a rack turns things into: kind 0 drying, 1 smoking
struct Cure { int kind; const char* in; const char* out; };
const Cure CURES[] = {
  { 0, "raw meat", "dried meat" }, { 0, "raw fish", "dried fish" },
  { 0, "salted meat", "cured meat" }, { 0, "salted fish", "salt fish" },
  { 0, "apple", "dried fruit" }, { 0, "pear", "dried fruit" },
  { 0, "plums", "dried fruit" }, { 0, "cherries", "dried fruit" },
  { 1, "raw meat", "smoked meat" }, { 1, "raw fish", "smoked fish" },
  { 1, "salted meat", "smoked meat" }, { 1, "salted fish", "smoked fish" },
};
const int NUM_CURES = sizeof(CURES) / sizeof(CURES[0]);

const char* cure_out(int kind, const std::string &in)
{
  for (int i = 0; i < NUM_CURES; i++) {
    if (CURES[i].kind == kind && in == CURES[i].in) return CURES[i].out;
  }
  return NULL;
}

bool salted(const std::string &n)
{
  return n == "salted meat" || n == "salted fish";
}

// How fast food spoils at this warmth, against 1.0 at 15 C
float rot_rate(float c)
{
  if (c <= 0.0f) return 0.0f;                         // frozen
  if (c < 5.0f) return 0.15f + c * 0.05f;
  if (c < 15.0f) return 0.4f + (c - 5.0f) * 0.06f;
  return std::min(3.0f, 1.0f + (c - 15.0f) * 0.06f);
}

int rack_pieces(const Game::Rack &r)
{
  int n = 0;
  for (int i = 0; i < r.items.size(); i++) n += std::max(1, r.items[i].it.count);
  return n;
}

// A name without colour tags, for menus that print text as it is
std::string plain_name(Item &it)
{
  std::string s = it.get_name_full(), out;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '<') {
      size_t e = s.find('>', i);
      if (e != std::string::npos) { i = e; continue; }
    }
    out += s[i];
  }
  return out;
}

const char* rack_name(int kind)
{
  return kind == 1 ? "smoking rack" : "drying rack";
}

}  // namespace

// The rack's look for the tiles view and the camera: pieces hanging (0 none),
// how many are cured, any rotten.  False: no rack record there
bool rack_look(int ax, int ay, int az, int &kind, int &pieces, int &cured, bool &rotten)
{
  std::map<Tripoint, Game::Rack, Tripointcomp>::iterator it = GAME.racks.find(Tripoint(ax, ay, az));
  if (it == GAME.racks.end()) return false;
  kind = it->second.kind;
  pieces = cured = 0;
  rotten = false;
  for (int i = 0; i < it->second.items.size(); i++) {
    Game::Rack_item &ri = it->second.items[i];
    int n = std::max(1, ri.it.count);
    pieces += n;
    if (ri.done >= CURE_DONE) cured += n;
    if (ri.it.is_rotten()) rotten = true;
  }
  return true;
}

// ---- Ageing ------------------------------------------------------------------

void Game::age_food(Item &it, int wx, int wy, int z, int now)
{
  for (int i = 0; i < it.contents.size(); i++) age_food(it.contents[i], wx, wy, z, now);
  if (!it.perishable()) return;
  if (it.rot_turn < 0 || it.rot_turn > now) {         // new, or a clock gone back
    it.rot_turn = now;
    return;
  }
  int el = now - it.rot_turn;
  if (el < MINUTES(1)) return;
  float add = 0;
  if (el <= HOURS(2)) {
    add = (el / (float)MINUTES(1)) * rot_rate(air_at(wx, wy, z, now));
  } else {                                            // catching up: 3-hour steps
    int t = it.rot_turn, steps = 0;
    while (t < now) {
      int dt = std::min(HOURS(3), now - t);
      if (steps++ > 1200) {                           // over five months: the rest at today's rate
        dt = now - t;
      }
      add += (dt / (float)MINUTES(1)) * rot_rate(air_at(wx, wy, z, t + dt / 2));
      t += dt;
    }
  }
  int cap = it.spoil_minutes() * 3;                   // past rotten it doesn't matter
  it.rot = std::min(cap, it.rot + (int)(add + 0.5f));
  it.rot_turn = now;
}

void Game::age_all_food(int now)
{
  if (!worldmap) return;
  Point pw = player_world_tile();
  int pz = player ? player->pos.z : 0;
  for (int i = 0; i < player->inventory.size(); i++) {
    age_food(player->inventory[i], pw.x, pw.y, pz, now);
  }
  if (player->weapon.is_real()) age_food(player->weapon, pw.x, pw.y, pz, now);
  if (boat.exists) {
    int bx = boat.pos.x / SUBMAP_SIZE, by = boat.pos.y / SUBMAP_SIZE;
    for (int i = 0; i < boat.lockers.size(); i++) age_food(boat.lockers[i], bx, by, 0, now);
  }
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    Ship_info &si = it->second;
    int sx = si.pos.x / SUBMAP_SIZE, sy = si.pos.y / SUBMAP_SIZE;
    for (int i = 0; i < si.hold.size(); i++) age_food(si.hold[i], sx, sy, 0, now);
    if (si.owned) {
      for (int i = 0; i < si.stored.lockers.size(); i++) age_food(si.stored.lockers[i], sx, sy, 0, now);
    }
  }
// Everything on the loaded map, each submap by its own world tile and level
  for (int i = 0; i < MAP_SIZE; i++) {
    for (int j = 0; j < MAP_SIZE; j++) {
      for (int k = 0; k < VERTICAL_MAP_SIZE * 2 + 1; k++) {
        Submap* sm = map->loaded_submap(i, j, k);
        if (!sm) continue;
        int wx = map->posx + i, wy = map->posy + j, z = map->posz + k - VERTICAL_MAP_SIZE;
        for (int x = 0; x < SUBMAP_SIZE; x++) {
          for (int y = 0; y < SUBMAP_SIZE; y++) {
            std::vector<Item> &items = sm->tiles[x][y].items;
            for (int n = 0; n < items.size(); n++) age_food(items[n], wx, wy, z, now);
          }
        }
      }
    }
  }
}

void Game::food_tick()
{
  if (!map || !player) return;
  if (minute_timer(10)) rack_tick_now();
  if (minute_timer(60)) age_all_food(time.get_turn());
}

void Game::food_poison_heave()
{
  if (player && player->has_activity()) {
    player->activity = Player_activity();
  }
}

// ---- Racks -------------------------------------------------------------------

void Game::rack_built(Tripoint local, int kind)
{
  Tripoint abs = to_absolute(local);
  Rack r;
  r.kind = kind;
  if (racks.count(abs)) r.items = racks[abs].items;   // rebuilt over what still hung there
  racks[abs] = r;
}

namespace {

// A tile of the loaded map, by absolute position; NULL if it isn't loaded
Tile* loaded_tile(Tripoint abs, Tripoint &local)
{
  local = GAME.to_local(abs);
  if (local.x < 0 || local.y < 0 || local.x >= SUBMAP_SIZE * MAP_SIZE ||
      local.y >= SUBMAP_SIZE * MAP_SIZE ||
      local.z < GAME.map->posz - VERTICAL_MAP_SIZE || local.z > GAME.map->posz + VERTICAL_MAP_SIZE) {
    return NULL;
  }
  return GAME.map->get_tile(local);
}

bool fire_beside(Tripoint local)
{
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tile* t = GAME.map->get_tile(local.x + dx, local.y + dy, local.z);
      if (t && t->field.is_valid() && t->field.type &&
          (t->field.type->name == "hearth fire" || t->field.type->name == "fire")) {
        return true;
      }
    }
  }
  return false;
}

}  // namespace

// How a rack is doing now: progress per 10 minutes for plain meat (salted
// is faster), how fast what hangs there spoils against the open air, a note
const char* rack_conditions(Tripoint abs, int kind, int &rate, float &rot_mult, int &setback)
{
  Game &g = GAME;
  Tripoint local;
  Tile* t = loaded_tile(abs, local);
  rate = 0;
  rot_mult = 1.0f;
  setback = 0;
  float air = g.air_at(abs.x / SUBMAP_SIZE, abs.y / SUBMAP_SIZE, abs.z, g.time.get_turn());
  int w = g.weather_now();
  bool wet = w == WEATHER_DRIZZLE || w == WEATHER_RAIN || w == WEATHER_THUNDER ||
             w == WEATHER_SNOW || w == WEATHER_BLIZZARD;
  bool indoors = t && t->has_flag(TF_INDOORS);
  if (kind == 1) {                                    // smoking: a fire, and you about
    if (!t || !fire_beside(local)) {
      rot_mult = 1.0f;
      return "No fire beside it - nothing's smoking.";
    }
    rate = 17;                                        // ~10 hours
    rot_mult = 0.3f;
    if (wet && !indoors) {
      rate = 12;
      return "Smoke curls up through the rain.";
    }
    return "Smoke curls up through it.";
  }
// Drying
  if (abs.z < 0) {
    rate = 1;
    rot_mult = 0.8f;
    return "Too damp down here - it barely dries.";
  }
  if (wet && !indoors) {
    setback = 8;
    rot_mult = 1.0f;
    return w == WEATHER_SNOW || w == WEATHER_BLIZZARD ? "Snow is settling on it." :
                                                        "Rain is soaking it.";
  }
  bool day = g.time.daylight() > 0.5f;
  float f;
  const char* note;
  if (indoors) { f = 0.5f; note = "Drying slowly, out of the weather."; }
  else if (w == WEATHER_FOG) { f = 0.15f; note = "The fog keeps it damp."; }
  else if (w == WEATHER_CLEAR) { f = day ? 1.6f : 0.5f; note = day ? "Drying well in the sun." : "Drying slowly in the night air."; }
  else { f = day ? 1.0f : 0.4f; note = "Drying under the cloud."; }
  if (air <= 0.0f) { f *= 0.3f; note = "Freezing - it dries, but slowly."; }
  else if (air < 8.0f) f *= 0.6f;
  else if (air > 25.0f) f *= 1.3f;
  rate = std::max(1, (int)(6 * f + 0.5f));            // ~28 hours in good sun
  rot_mult = 0.6f;
  return note;
}

void Game::rack_tick_now()
{
  int now = time.get_turn();
  for (std::map<Tripoint, Rack, Tripointcomp>::iterator it = racks.begin(); it != racks.end(); ) {
    Tripoint abs = it->first;
    Rack &r = it->second;
// Gone (smashed, taken apart, burned)?  What hung there falls where it stood
    Tripoint local;
    Tile* t = loaded_tile(abs, local);
    if (t && (!t->terrain || t->terrain->name != rack_name(r.kind))) {
      for (int i = 0; i < r.items.size(); i++) map->add_item(r.items[i].it, local);
      racks.erase(it++);
      continue;
    }
    int rate, setback;
    float rot_mult;
    rack_conditions(abs, r.kind, rate, rot_mult, setback);
    float air = air_at(abs.x / SUBMAP_SIZE, abs.y / SUBMAP_SIZE, abs.z, now);
    for (int i = 0; i < r.items.size(); i++) {
      Rack_item &ri = r.items[i];
      Item &food = ri.it;
      if (ri.done >= CURE_DONE) {                     // cured: keeps like it does anywhere
        age_food(food, abs.x / SUBMAP_SIZE, abs.y / SUBMAP_SIZE, abs.z, now);
        continue;
      }
      food.rot_turn = now;                            // aged here by hand
      if (food.is_rotten()) continue;                 // too late
      bool salt = salted(food.get_name());
      float rm = rot_mult * (salt ? 0.4f : 1.0f) * (ri.done >= CURE_DONE / 2 ? 0.5f : 1.0f);
      food.rot = std::min(food.spoil_minutes() * 3,
                          food.rot + (int)(10 * rot_rate(air) * rm + 0.5f));
      if (food.is_rotten()) continue;
      int gain = rate;
      if (salt) gain = gain * 3 / 2;
      ri.done = std::max(0, ri.done + gain - setback);
      if (ri.done >= CURE_DONE) {
        const char* out = cure_out(r.kind, food.get_name());
        Item_type* ot = out ? ITEM_TYPES.lookup_name(out) : NULL;
        if (ot) {
          float frac = food.rot_fraction();
          int n = std::max(1, food.count);
          Item made(ot);
          made.count = n;
          made.set_rot_fraction(frac);
          made.rot_turn = now;
          ri.it = made;
        }
        ri.done = CURE_DONE;
      }
    }
    it++;
  }
}

bool Game::rack_interact(Tripoint local)
{
  Tile* t = map->get_tile(local);
  if (!t || !t->terrain) return false;
  std::string ter = t->terrain->name;
  int kind = ter == "drying rack" ? 0 : ter == "smoking rack" ? 1 : -1;
  if (kind < 0) return false;
  Tripoint abs = to_absolute(local);
  if (!racks.count(abs) || racks[abs].kind != kind) {  // one from before, or rebuilt as the other kind
    Rack nr;
    nr.kind = kind;
    if (racks.count(abs)) nr.items = racks[abs].items;
    racks[abs] = nr;
  }
  for (;;) {
    Rack &r = racks[abs];
    int rate, setback;
    float rot_mult;
    std::string head = std::string("The ") + rack_name(kind) + ": " +
                       rack_conditions(abs, kind, rate, rot_mult, setback);
    std::vector<std::string> opts;
    std::vector<int> act;                             // 0..99 hang inventory index, 100 done, 101 all
    for (int i = 0; i < r.items.size(); i++) {
      Rack_item &ri = r.items[i];
      std::string state = ri.it.is_rotten() ? "rotten" :
                          ri.done >= CURE_DONE ? "ready" :
                          std::to_string(ri.done * 100 / CURE_DONE) + "% " +
                          (kind ? "smoked" : "dried");
      head += "\n  " + plain_name(ri.it) + " - " + state;
    }
    if (r.items.empty()) head += "\n  Nothing hangs on it.";
    int room = RACK_MAX - rack_pieces(r);
    for (int i = 0; i < player->inventory.size() && opts.size() < 8; i++) {
      Item &it = player->inventory[i];
      if (!cure_out(kind, it.get_name()) || room <= 0) continue;
      if (it.is_rotten()) continue;
      opts.push_back("Hang up " + plain_name(it));
      act.push_back(i);
    }
    bool any_done = false;
    for (int i = 0; i < r.items.size(); i++) {
      if (r.items[i].done >= CURE_DONE || r.items[i].it.is_rotten()) any_done = true;
    }
    if (any_done) { opts.push_back("Take down what's ready (and anything spoiled)"); act.push_back(100); }
    if (!r.items.empty()) { opts.push_back("Take everything down"); act.push_back(101); }
    if (opts.empty()) {
      bool has_any = false;
      for (int i = 0; i < player->inventory.size(); i++) {
        if (cure_out(kind, player->inventory[i].get_name())) has_any = true;
      }
      add_msg("%s", room <= 0 ? "The rack is full." :
              has_any ? "What you have to hang up has spoiled." :
              kind ? "You've nothing to smoke - raw or salted meat or fish." :
                     "You've nothing to dry - raw or salted meat or fish, or fruit.");
      return true;
    }
    int pick = menu_vec(head.c_str(), opts);
    if (pick < 0 || pick >= act.size()) return true;
    int a = act[pick];
    if (a < 100) {
      Item &it = player->inventory[a];
      int n = std::min(room, std::max(1, it.count));
      Item hung = player->remove_item_uid(it.get_uid(), n);
      if (!hung.is_real()) return true;
      hung.new_uid();                     // not the uid of what's left in your pack
      if (hung.rot_turn < 0) hung.rot_turn = time.get_turn();
      Rack_item ri;
      ri.it = hung;
      ri.it.count = n;
      ri.done = 0;
      r.items.push_back(ri);
      player->use_ap(100);
      add_msg("You hang %s on the %s.", plain_name(ri.it).c_str(), rack_name(kind));
      return true;
    }
    bool all = (a == 101);
    if (all) {
      bool half = false;
      for (int i = 0; i < r.items.size(); i++) {
        if (r.items[i].done < CURE_DONE && r.items[i].done > 0 && !r.items[i].it.is_rotten()) half = true;
      }
      if (half && !query_yn("Some of it isn't done - take it down anyway?  It starts over.")) return true;
    }
    int took = 0, dropped = 0;
    for (int i = 0; i < r.items.size(); i++) {
      Rack_item &ri = r.items[i];
      if (!all && ri.done < CURE_DONE && !ri.it.is_rotten()) continue;
      took++;
      if (!player->add_item(ri.it)) {
        map->add_item(ri.it, player->pos);
        dropped++;
      }
      r.items.erase(r.items.begin() + i);
      i--;
    }
    player->use_ap(100);
    if (took) add_msg("You take it down from the %s.%s", rack_name(kind),
                      dropped ? " Some of it goes at your feet." : "");
    return true;
  }
}

// "sea water" for near_station: salt water beside you (the sea, a salt marsh)
bool Game::near_sea_water()
{
  if (!worldmap || player->pos.z != 0) return false;
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
      Tile* t = map->get_tile(p);
      if (!t || !t->terrain) continue;
      std::string n = t->terrain->name;
      if (n.find("water") == std::string::npos || n == "seeping water") continue;
      Tripoint a = to_absolute(p);
      int wx = a.x / SUBMAP_SIZE, wy = a.y / SUBMAP_SIZE;
// The shore's water lies in the coast's own world tile: salt if the sea is
// that tile or the next one (not a lake or a river inland)
      World_terrain* own = worldmap->get_tile(wx, wy)->terrain;
      if (own && own->has_flag(WTF_SALTY)) return true;
      bool fresh = own && (own->name == "lake" || own->name == "river" || own->name == "pond");
      for (int ox = -1; ox <= 1 && !fresh; ox++) {
        for (int oy = -1; oy <= 1; oy++) {
          World_terrain* wt = worldmap->get_tile(wx + ox, wy + oy)->terrain;
          if (wt && wt->has_flag(WTF_SALTY)) return true;
        }
      }
    }
  }
  return false;
}

// ---- Save, test log ------------------------------------------------------------

void Game::curing_save(std::ostream &out)
{
  out << "racks " << racks.size() << "\n";
  for (std::map<Tripoint, Rack, Tripointcomp>::iterator it = racks.begin(); it != racks.end(); it++) {
    out << it->first.x << " " << it->first.y << " " << it->first.z << " " << it->second.kind <<
           " " << it->second.items.size() << "\n";
    for (int i = 0; i < it->second.items.size(); i++) {
      out << it->second.items[i].done << "\n" << it->second.items[i].it.save_data() << "\n";
    }
  }
}

void Game::curing_load(std::istream &in)
{
  int n = 0;
  in >> n;
  for (int i = 0; i < n; i++) {
    Tripoint p;
    Rack r;
    int ni = 0;
    in >> p.x >> p.y >> p.z >> r.kind >> ni;
    for (int k = 0; k < ni; k++) {
      Rack_item ri;
      in >> ri.done;
      if (!ri.it.load_data(in)) break;
      r.items.push_back(ri);
    }
    racks[p] = r;
  }
}

std::string Game::curing_report()
{
  std::stringstream ss;
  ss << racks.size() << " racks";
  for (std::map<Tripoint, Rack, Tripointcomp>::iterator it = racks.begin(); it != racks.end(); it++) {
    Tripoint l = to_local(it->first);
    ss << "; " << rack_name(it->second.kind) << " at " << l.x - player->pos.x << "," <<
          l.y - player->pos.y << ":";
    for (int i = 0; i < it->second.items.size(); i++) {
      Rack_item &ri = it->second.items[i];
      ss << " " << ri.it.get_name() << " x" << std::max(1, ri.it.count) << " " << ri.done / 10 <<
            "% rot " << (int)(ri.it.rot_fraction() * 100) << "%";
    }
  }
  ss << "; food:";
  for (int i = 0; i < player->inventory.size(); i++) {
    Item &it = player->inventory[i];
    if (!it.perishable()) continue;
    ss << " " << it.get_name() << " x" << std::max(1, it.count) << " rot " <<
          (int)(it.rot_fraction() * 100) << "%" << (it.is_rotten() ? " ROTTEN" : "");
  }
  return ss.str();
}
