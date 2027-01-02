// Snakeskin: farming and rainwater - food and water that come back.
//
// Till a plot (construction "till a plot": a digging tool on open soil), then
// `e` on the tilled soil to sow what you carry: a potato, a sheaf of wheat, or
// a seed from a packet.  A crop grows while it isn't winter (growth stops in
// winter and starts again in spring); the soil shows it coming up (planted ->
// young -> growing -> ripe), and `e` on a ripe one harvests it.  Left ripe too
// long, it goes over and is lost.  Botany finds a little more at harvest.
//
// A rain barrel (construction, needs a funnel) catches the rain, snow and
// storms that fall on it, up to 40 drinks; `e` to drink or fill your bottles.
//
// Both are tracked by absolute tile in Game::crops / Game::rain_water and
// saved in the XTRA block (savegame.cpp).  The terrain is put in step with the
// record whenever its square is loaded; a square no longer soil or barrel
// (dug up, smashed, built over) drops its record.

#include <algorithm>
#include "game.h"
#include "globals.h"
#include "rng.h"
#include "window.h"

int quest_item_count(Player* p, const std::string &name);           // quests.cpp
void quest_take_items(Player* p, const std::string &name, int n);

namespace {

struct Crop_kind {
  const char* name;        // what's growing ("potatoes")
  const char* seed;        // item sown (one portion)
  int days;                // growing days to ripe (winter doesn't count)
  const char* yield;
  int lo, hi;
  const char* seed_back;   // seed returned on harvest (portions), or ""
  int seed_lo, seed_hi;
};

const Crop_kind CROPS[] = {
  { "potatoes", "potato",        10, "potato",  4, 7, "",              0, 0 },
  { "carrots",  "carrot seeds",   8, "carrot",  3, 6, "carrot seeds",  2, 4 },
  { "cabbage",  "cabbage seeds", 12, "cabbage", 1, 2, "cabbage seeds", 2, 3 },
  { "wheat",    "wheat",         14, "wheat",   3, 5, "",              0, 0 },
};
const int NUM_CROPS = sizeof(CROPS) / sizeof(CROPS[0]);

const int RAIN_MAX = 40;          // drinks a barrel holds
const int WET_MAX = 2 * 24 * 60;  // a watering (or rain) keeps the soil moist two days
const int WITHER = 4 * 24 * 60;   // dry this long while growing, and it dies
const int DAY_MIN = 24 * 60;

int need_minutes(int kind)
{
  return CROPS[kind].days * DAY_MIN;
}

// Stage terrain for how far a crop has come
const char* stage_terrain(const Game::Crop &c)
{
  int need = need_minutes(c.kind);
  if (c.grown >= need) return "ripe crop";
  if (c.grown * 2 >= need) return "growing crop";
  if (c.grown * 7 >= need) return "young crop";
  return "planted soil";
}

// Drinks of water in the watering cans you carry; take = pour that many out
int can_water(Player* p, int take)
{
  int have = 0;
  for (int i = 0; i < p->inventory.size(); i++) {
    Item &c = p->inventory[i];
    if (c.get_name().find("watering can") == std::string::npos) continue;
    for (int k = 0; k < (int)c.contents.size(); k++) {
      if (c.contents[k].get_name() != "water") continue;
      int use = std::min(take, c.contents[k].charges);
      c.contents[k].charges -= use;
      take -= use;
      have += c.contents[k].charges + use;
      if (c.contents[k].charges <= 0) {
        c.contents.erase(c.contents.begin() + k);
        k--;
      }
    }
  }
  return have;
}

}  // namespace

bool crop_terrain(const std::string &ter)
{
  return ter == "planted soil" || ter == "young crop" || ter == "growing crop" ||
         ter == "ripe crop";
}

bool farm_terrain(const std::string &ter)
{
  return ter == "tilled soil" || ter == "rain barrel" || crop_terrain(ter) ||
         ter == "drying rack" || ter == "smoking rack";
}

// Open soil a plot can be dug in (site_ok, needs "soil")
bool tillable_terrain(const std::string &ter)
{
  return ter == "grass" || ter == "dirt" || ter == "tall grass" || ter == "dry grass" ||
         ter == "wildflowers" || ter == "bluebells" || ter == "dirt mound" ||
         ter == "underbrush" || ter == "field" || ter == "heather";
}

// For the tiles view: what's sown at (ax, ay) on the ground, how far on
// (0 sown, 1 young, 2 growing, 3 ripe), and whether the soil is moist.
// False if nothing is.
bool crop_look(int ax, int ay, int &kind, int &stage, bool &wet)
{
  std::map<Tripoint, Game::Crop, Tripointcomp>::iterator it =
    GAME.crops.find(Tripoint(ax, ay, 0));
  if (it == GAME.crops.end()) return false;
  const Game::Crop &c = it->second;
  int need = need_minutes(c.kind);
  kind = c.kind;
  stage = (c.grown >= need) ? 3 : (c.grown * 2 >= need) ? 2 : (c.grown * 7 >= need) ? 1 : 0;
  wet = c.wet > 0 || c.grown >= need;
  return true;
}

std::string Game::crop_name(Tripoint abs)
{
  std::map<Tripoint, Crop, Tripointcomp>::iterator it = crops.find(abs);
  if (it == crops.end()) return "";
  return CROPS[it->second.kind].name;
}

// What a townsperson would do with that plot: 1 water it, 2 harvest it, 3 sow it, 0 leave it be
int crop_wants(Tripoint abs)
{
  Tile* t = GAME.map->get_tile(GAME.to_local(abs));
  if (!t || !t->terrain || t->furniture.is_real()) return 0;
  std::map<Tripoint, Game::Crop, Tripointcomp>::iterator it = GAME.crops.find(abs);
  bool winter = GAME.time.get_season() == SEASON_WINTER;
  if (it == GAME.crops.end()) {
    const std::string &n = t->terrain->name;
    return !winter && (n == "dirt mound" || n == "tilled soil" || crop_terrain(n)) ? 3 : 0;
  }
  if (it->second.grown >= need_minutes(it->second.kind)) return 2;
  return !winter && it->second.wet < WET_MAX / 2 ? 1 : 0;
}

// A bed of one thing, so far along
void Game::town_sow(Tripoint abs, int percent)
{
  Tile* t = map->get_tile(to_local(abs));
  if (!t) return;
  Crop c;
  c.kind = ((abs.x / 5) * 7 + (abs.y / 5) * 3) % NUM_CROPS;
  c.grown = need_minutes(c.kind) / 100 * percent;
  c.wet = WET_MAX;
  c.dry = 0;
  crops[abs] = c;
  Terrain* ter = TERRAIN.lookup_name(stage_terrain(c));
  if (ter) t->set_terrain(ter);
}

void Game::town_tend(Tripoint abs, std::vector<Item> &load)
{
  int want = crop_wants(abs);
  if (want == 3) town_sow(abs, 0);
  else if (want == 1) { crops[abs].wet = WET_MAX; crops[abs].dry = 0; }
  if (want != 2) return;
  const Crop_kind &ck = CROPS[crops[abs].kind];
  Item_type* type = ITEM_TYPES.lookup_name(ck.yield);
  for (int i = rng(ck.lo, ck.hi); type && i > 0; i--) {
    Item item(type);
    item.prep_for_generation();
    load.push_back(item);
  }
  crops.erase(abs);
  Tile* t = map->get_tile(to_local(abs));
  Terrain* soil = TERRAIN.lookup_name("tilled soil");
  if (t && soil) t->set_terrain(soil);
}

void Game::rain_barrel_built(Tripoint local)
{
  rain_water[to_absolute(local)] = 0;
}

// Every 10 minutes: crops grow (not in winter), barrels catch what falls
void Game::farm_tick()
{
  if (!map || !minute_timer(10)) return;
  farm_tick_now();
}

void Game::farm_tick_now()
{
  if (!map) return;
  bool winter = (time.get_season() == SEASON_WINTER);
  bool summer = (time.get_season() == SEASON_SUMMER);
  int wx = weather_now();
  bool raining = (wx == WEATHER_DRIZZLE || wx == WEATHER_RAIN || wx == WEATHER_THUNDER);
  for (std::map<Tripoint, Crop, Tripointcomp>::iterator it = crops.begin();
       it != crops.end(); ) {
    Game::Crop &c = it->second;
    bool ripe = (c.grown >= need_minutes(c.kind));
    if (raining) c.wet = WET_MAX;                  // the rain waters every plot
    if (!winter) {
      if (ripe) {
        c.grown += 10;                             // ripe: it only ages now
      } else if (c.wet > 0) {
        c.grown += 10;
        c.dry = 0;
      } else {
        c.dry += 10;                               // dry soil: no growth, and it suffers
      }
      c.wet = std::max(0, c.wet - (summer ? 15 : 10));
    }
    bool withered = !ripe && c.grown > 0 && c.dry >= WITHER;
    Tile* t = map->get_tile(to_local(it->first));
    if ((!t || !t->terrain) && worldmap && !built_by_you.count(Point(it->first.x, it->first.y))) {     // a town looks after its own
      int s = worldmap->footprint_settlement(it->first.x / SUBMAP_SIZE, it->first.y / SUBMAP_SIZE);
      if (s >= 0 && worldmap->history.settlements[s].state == SETTLEMENT_ALIVE) {
        c.wet = WET_MAX;
        c.dry = 0;
        if (c.grown >= need_minutes(c.kind) * 5 / 4) c.grown = 0;
        withered = false;
      }
    }
    if (t && t->terrain) {
      if (!crop_terrain(t->terrain->name)) {        // dug, built over, trampled flat
        crops.erase(it++);
        continue;
      }
      if (withered || c.grown >= need_minutes(c.kind) * 8 / 5) {   // dried out, or gone over
        Terrain* soil = TERRAIN.lookup_name("tilled soil");
        if (soil) t->set_terrain(soil);
        crops.erase(it++);
        continue;
      }
      const char* want = stage_terrain(c);
      if (t->terrain->name != want) {
        Terrain* ter = TERRAIN.lookup_name(want);
        if (ter) t->set_terrain(ter);
      }
    } else if (c.grown >= need_minutes(c.kind) * 8 / 5) {
      c.grown = need_minutes(c.kind) * 8 / 5;     // out of sight: it waits (decided on return)
    } else if (withered) {
      c.dry = WITHER;
    }
    it++;
  }
// Rain: drizzle 1 drink an hour, rain 3, a thunderstorm 6; snow and
// blizzards catch less (it drifts off the funnel)
  int w = weather_now(), chance = 0;   // in 60ths: drinks per hour x 10
  switch (w) {
    case WEATHER_DRIZZLE:      chance = 10; break;
    case WEATHER_RAIN:         chance = 30; break;
    case WEATHER_THUNDER: chance = 60; break;
    case WEATHER_SNOW:         chance = 5;  break;
    case WEATHER_BLIZZARD:     chance = 15; break;
    default: break;
  }
  for (std::map<Tripoint, int, Tripointcomp>::iterator it = rain_water.begin();
       it != rain_water.end(); ) {
    Tile* t = map->get_tile(to_local(it->first));
    if (t && t->terrain && t->terrain->name != "rain barrel") {
      rain_water.erase(it++);
      continue;
    }
    int add = chance / 60;
    if (rng(1, 60) <= chance % 60) add++;
    it->second = std::min(RAIN_MAX, it->second + add);
    it++;
  }
}

// e on tilled soil, a crop, or a rain barrel
bool Game::farm_interact(Tripoint local)
{
  Tile* t = map->get_tile(local);
  if (!t || !t->terrain) return false;
  std::string ter = t->terrain->name;
  if (!farm_terrain(ter)) return false;
  Tripoint abs = to_absolute(local);

  if (ter == "rain barrel") {
    if (!rain_water.count(abs)) rain_water[abs] = 0;   // one built before this was tracked
    int &have = rain_water[abs];
    if (have <= 0) {
      add_msg("The rain barrel is dry.");
      return true;
    }
    int room = fill_bottles(false, 0);
    std::vector<std::string> opts;
    opts.push_back("Drink from it");
    if (room > 0) opts.push_back("Fill your bottles");
    std::string head = "The rain barrel holds " + std::to_string(have) +
                       (have == 1 ? " drink." : " drinks.");
    int pick = menu_vec(head.c_str(), opts);
    if (pick == 0) {
      int n = 0;
      while (have > 0 && player->thirst > 0 && n < 6) {
        player->thirst = std::max(0, player->thirst - 30);
        have--;
        n++;
      }
      player->use_ap(100 * std::max(1, n));
      add_msg(n == 0 ? "You aren't thirsty." : "You drink your fill of rainwater.");
    } else if (pick == 1) {
      int put = amount_popup("Fill your bottles", "drinks", room, std::min(room, have));
      if (put <= 0) return true;
      fill_bottles(true, put);
      have -= put;
      player->use_ap(150);
      add_msg(put == room ? "You fill your bottles from the rain barrel." :
                            "You put some rainwater in your bottles.");
    }
    return true;
  }

  if (ter == "tilled soil") {
    if (local.z != 0) {                    // farming is for the open ground only
      add_msg("Nothing would grow here.");
      return true;
    }
    std::vector<std::string> opts;
    std::vector<int> kinds;
    for (int k = 0; k < NUM_CROPS; k++) {
      int n = quest_item_count(player, CROPS[k].seed);
      if (n <= 0) continue;
      opts.push_back(std::string("Sow ") + CROPS[k].name + " (" + std::to_string(n) + " " +
                     CROPS[k].seed + ")");
      kinds.push_back(k);
    }
    if (opts.empty()) {
      add_msg("You've nothing to sow: a potato, a sheaf of wheat, or carrot or cabbage seeds.");
      return true;
    }
    int pick = menu_vec("Sow what?", opts);
    if (pick < 0 || pick >= (int)kinds.size()) return true;
    int k = kinds[pick];
    quest_take_items(player, CROPS[k].seed, 1);
    Game::Crop c;
    c.kind = k;
    c.grown = 0;
    c.wet = 0;
    c.dry = 0;
    crops[abs] = c;
    Terrain* sown = TERRAIN.lookup_name("planted soil");
    if (sown) t->set_terrain(sown);
    player->use_ap(300);
    player->practice_skill(SKILL_BOTANY, 1);
    add_msg("You sow %s. The ground wants water.", CROPS[k].name);
    if (time.get_season() == SEASON_WINTER) add_msg("Nothing will come up before spring.");
    return true;
  }

// A crop
  std::map<Tripoint, Crop, Tripointcomp>::iterator it = crops.find(abs);
  if (it == crops.end()) {                // soil with no record (made by a test, or lost)
    add_msg("Whatever was sown here has come to nothing.");
    Terrain* soil = TERRAIN.lookup_name("tilled soil");
    if (soil) t->set_terrain(soil);
    return true;
  }
  Game::Crop c = it->second;
  const Crop_kind &ck = CROPS[c.kind];
  int need = need_minutes(c.kind);
  if (c.grown < need) {
    int days = (need - c.grown + DAY_MIN - 1) / DAY_MIN;
    if (c.wet < WET_MAX / 2 && time.get_season() != SEASON_WINTER) {
// A watering can does this plot and every crop round it that wants water
      if (can_water(player, 0) > 0) {
        int n = 0;
        for (int dx = -1; dx <= 1; dx++) {
          for (int dy = -1; dy <= 1; dy++) {
            Tripoint q(abs.x + dx, abs.y + dy, abs.z);
            std::map<Tripoint, Crop, Tripointcomp>::iterator ci = crops.find(q);
            if (ci == crops.end() || ci->second.wet >= WET_MAX / 2 ||
                ci->second.grown >= need_minutes(ci->second.kind)) continue;
            if (can_water(player, 0) <= 0) break;
            can_water(player, 1);
            ci->second.wet = WET_MAX;
            ci->second.dry = 0;
            n++;
          }
        }
        player->use_ap(100 + 50 * n);
        player->practice_skill(SKILL_BOTANY, 1);
        if (n <= 1) add_msg("You water the %s.", ck.name);
        else add_msg("You water the %s and the plots round them (%d in all).", ck.name, n);
        return true;
      }
// Else a drink from your bottles, else from a rain barrel close by
      bool done = false;
      if (quest_item_count(player, "water") > 0) {
        quest_take_items(player, "water", 1);
        done = true;
      } else {
        for (std::map<Tripoint, int, Tripointcomp>::iterator b = rain_water.begin();
             b != rain_water.end(); b++) {
          if (b->second > 0 && b->first.z == abs.z &&
              rl_dist(Point(b->first.x, b->first.y), Point(abs.x, abs.y)) <= 4) {
            b->second--;
            done = true;
            break;
          }
        }
      }
      if (done) {
        it->second.wet = WET_MAX;
        it->second.dry = 0;
        player->use_ap(150);
        player->practice_skill(SKILL_BOTANY, 1);
        add_msg("You water the %s.", ck.name);
        return true;
      }
      if (c.wet <= 0) {
        add_msg("The soil round the %s is dry. They need water.", ck.name);
        return true;
      }
    }
    if (time.get_season() == SEASON_WINTER) {
      add_msg("The %s wait out the winter.", ck.name);
    } else {
      add_msg("The %s are coming on - about %d day%s to go.", ck.name, days,
              days == 1 ? "" : "s");
    }
    return true;
  }
  std::map<int, std::pair<int, int> > had = carried_snapshot();
  int bot = player->skills.get_level(SKILL_BOTANY);
  int n = rng(ck.lo, ck.hi) + bot / 3;
  Item_type* type = ITEM_TYPES.lookup_name(ck.yield);
  for (int i = 0; type && i < n; i++) {
    Item item(type);
    item.prep_for_generation();
    if (!player->add_item(item)) map->add_item(item, player->pos);
  }
  if (ck.seed_back[0]) {
    Item_type* st = ITEM_TYPES.lookup_name(ck.seed_back);
    if (st) {
      Item item(st);
      item.prep_for_generation();
      item.charges = rng(ck.seed_lo, ck.seed_hi);
      if (!player->add_item(item)) map->add_item(item, player->pos);
    }
  }
  crops.erase(it);
  Terrain* soil = TERRAIN.lookup_name("tilled soil");
  if (soil) t->set_terrain(soil);
  player->use_ap(400);
  player->practice_skill(SKILL_BOTANY, 3);
  add_msg("You harvest the %s.", ck.name);
  theft_check(had, local);
  return true;
}

// Save lines (XTRA): "crops n" then "x y z kind grown"; "rain n" then "x y z drinks"
void Game::farm_save(std::ostream &out)
{
  out << "crops2 " << crops.size() << "\n";
  for (std::map<Tripoint, Crop, Tripointcomp>::iterator it = crops.begin();
       it != crops.end(); it++) {
    out << it->first.x << " " << it->first.y << " " << it->first.z << " " <<
           it->second.kind << " " << it->second.grown << " " << it->second.wet << " " <<
           it->second.dry << "\n";
  }
  out << "rain " << rain_water.size() << "\n";
  for (std::map<Tripoint, int, Tripointcomp>::iterator it = rain_water.begin();
       it != rain_water.end(); it++) {
    out << it->first.x << " " << it->first.y << " " << it->first.z << " " << it->second << "\n";
  }
}

void Game::farm_load(std::istream &in, const std::string &tag)
{
  int n = 0;
  in >> n;
  for (int i = 0; i < n; i++) {
    Tripoint p;
    if (tag == "crops" || tag == "crops2") {
      Game::Crop c;
      in >> p.x >> p.y >> p.z >> c.kind >> c.grown;
      c.wet = WET_MAX;                        // "crops" (before watering): moist
      c.dry = 0;
      if (tag == "crops2") in >> c.wet >> c.dry;
      if (c.kind >= 0 && c.kind < NUM_CROPS) crops[p] = c;
    } else {
      int d = 0;
      in >> p.x >> p.y >> p.z >> d;
      rain_water[p] = std::max(0, std::min(RAIN_MAX, d));
    }
  }
}

// Test: {farm:x} logs every crop and barrel
std::string Game::farm_report()
{
  std::string s = "farm: " + std::to_string(crops.size()) + " crops";
  for (std::map<Tripoint, Crop, Tripointcomp>::iterator it = crops.begin();
       it != crops.end(); it++) {
    Tripoint l = to_local(it->first);
    Tile* t = map->get_tile(l);
    s += "; " + std::string(CROPS[it->second.kind].name) + " " +
         std::to_string(it->second.grown * 100 / need_minutes(it->second.kind)) + "% at " +
         std::to_string(l.x - player->pos.x) + "," + std::to_string(l.y - player->pos.y) +
         " (" + (t && t->terrain ? t->terrain->name : std::string("?")) + ", wet " +
         std::to_string(it->second.wet / 60) + "h, dry " + std::to_string(it->second.dry / 60) + "h)";
  }
  s += "; " + std::to_string(rain_water.size()) + " barrels";
  for (std::map<Tripoint, int, Tripointcomp>::iterator it = rain_water.begin();
       it != rain_water.end(); it++) {
    s += " " + std::to_string(it->second);
  }
  return s;
}
