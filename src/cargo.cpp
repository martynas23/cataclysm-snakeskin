#include "game.h"
#include "item_type.h"
#include "rng.h"
#include <algorithm>
#include <sstream>

/* Snakeskin: cargo as real items.
 *
 * Contracts (game.h) stay the record of what's in the hold and who it
 * belongs to; the player's inventory mirrors them with one "crate of X" item
 * per crate.  A crate item's charges hold its contract's serial.  The crates
 * weigh nothing on your back - they're in the hold - but they're real items:
 * apply one to break it open and get what's inside (food, medicine, guns...),
 * drop one to leave it somewhere.
 *
 * sync_cargo() runs after every player action and sea update:
 *  - crates you dropped, unpacked or picked up change their contract (a
 *    hired crate that leaves the hold counts as taken - still owed);
 *  - contract changes made by the game (loading, delivery, raiders) add or
 *    remove crate items to match;
 *  - a crate whose contract is gone (picked back up after delivery) becomes
 *    your own goods.
 */

namespace {

const std::string CRATE_PREFIX = "crate of ";

bool is_crate(Item &it)
{
  return it.is_real() &&
         it.get_name().compare(0, CRATE_PREFIX.size(), CRATE_PREFIX) == 0;
}

std::string crate_cargo(Item &it)
{
  return it.get_name().substr(CRATE_PREFIX.size());
}

int count_crates(Player* p, int serial)
{
  int n = 0;
  for (int i = 0; i < p->inventory.size(); i++) {
    if (is_crate(p->inventory[i]) && p->inventory[i].charges == serial) n++;
  }
  return n;
}

void remove_crates(Player* p, int serial, int n)
{
  for (int i = p->inventory.size() - 1; i >= 0 && n > 0; i--) {
    if (is_crate(p->inventory[i]) && p->inventory[i].charges == serial) {
      p->inventory.erase(p->inventory.begin() + i);
      n--;
    }
  }
}

bool add_crates(Player* p, const std::string &cargo, int serial, int n)
{
  Item_type* type = ITEM_TYPES.lookup_name(CRATE_PREFIX + cargo);
  if (!type) {
    return false;
  }
  for (int i = 0; i < n; i++) {
    Item it(type);
    it.charges = serial;
    p->inventory.push_back(it);   // weightless: it's in the hold
  }
  return true;
}

} // namespace

void Game::sync_cargo()
{
  if (!player) {
    return;
  }
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].serial <= 0) {
      contracts[i].serial = next_cargo_serial++;
    }
  }
// Contracts that ended since last time (delivered, forfeited): their crates
// left with them
  for (std::map<int, int>::iterator it = cargo_synced.begin();
       it != cargo_synced.end(); ) {
    bool alive = false;
    for (int i = 0; i < contracts.size() && !alive; i++) {
      alive = (contracts[i].serial == it->first);
    }
    if (!alive) {
      remove_crates(player, it->first, it->second);
      cargo_synced.erase(it++);
    } else {
      it++;
    }
  }
// Crates that belong to no contract (picked back up later): yours now
  for (int i = 0; i < player->inventory.size(); i++) {
    Item &it = player->inventory[i];
    if (!is_crate(it)) continue;
    bool known = false;
    for (int k = 0; k < contracts.size() && !known; k++) {
      known = (contracts[k].serial == it.charges);
    }
    if (known) continue;
    std::string cargo = crate_cargo(it);
    int own = -1;
    for (int k = 0; k < contracts.size(); k++) {
      if (contracts[k].faction < 0 && contracts[k].cargo == cargo) own = k;
    }
    if (own == -1) {
      Contract c;
      c.cargo = cargo;
      c.crates = 0;
      int ci = commodity_index(cargo);
      c.value = (ci >= 0) ? commodity_value(ci) : 50;
      c.deadline = 2000000000;
      c.serial = next_cargo_serial++;
      contracts.push_back(c);
      own = contracts.size() - 1;
      cargo_synced[c.serial] = 0;
    }
    contracts[own].crates++;
    cargo_synced[contracts[own].serial]++;
    it.charges = contracts[own].serial;
  }
// What you did since last time, then make the items match the contracts
  for (int i = 0; i < contracts.size(); i++) {
    Contract &c = contracts[i];
    int have = count_crates(player, c.serial);
    int last = cargo_synced.count(c.serial) ? cargo_synced[c.serial] : have;
    int delta = have - last;
    if (delta != 0) {
      c.crates = std::max(0, c.crates + delta);
      if (c.faction >= 0) {
        c.lost = std::max(0, c.lost - delta);
      }
    }
    if (have > c.crates) {
      remove_crates(player, c.serial, have - c.crates);
    } else if (have < c.crates) {
      add_crates(player, c.cargo, c.serial, c.crates - have);
    }
    cargo_synced[c.serial] = c.crates;
  }
// Your own goods, all gone: drop the empty record
  for (int i = contracts.size() - 1; i >= 0; i--) {
    if (contracts[i].faction < 0 && contracts[i].crates <= 0) {
      cargo_synced.erase(contracts[i].serial);
      contracts.erase(contracts.begin() + i);
    }
  }
}

// After loading: crate items are rebuilt from the contracts
void Game::reset_cargo_items()
{
  if (!player) {
    return;
  }
  for (int i = player->inventory.size() - 1; i >= 0; i--) {
    if (is_crate(player->inventory[i])) {
      player->inventory.erase(player->inventory.begin() + i);
    }
  }
  cargo_synced.clear();
// Snakeskin: serials are saved now (crates left on the ground or deck carry
// theirs); an older save has none and gets new ones
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].serial >= next_cargo_serial) next_cargo_serial = contracts[i].serial + 1;
  }
  sync_cargo();
}

namespace {

// What's in a crate of each cargo: a few fixed things plus picks from a list
void crate_contents(const std::string &cargo, std::vector<std::string> &out)
{
  const char* food[] = { "MRE (meat)", "MRE (vegetable)", "beans", "SPAM",
                         "chicken soup", "beef jerky", "pressed potato",
                         "dry rice", "dry pasta", "tomatoes" };
  const char* tools[] = { "hammer", "wrench", "screwdriver", "crowbar",
                          "shovel", "hatchet", "flashlight", "rope",
                          "lighter", "machete" };
  const char* salvage[] = { "wood plank", "metal pole", "steel pipe", "nails",
                            "rope", "tarp", "data cable", "RAM", "processor",
                            "batteries", "rag" };
  const char* parts[] = { "steel pipe", "data cable", "steel bar", "wrench", "batteries" };
  const char* liquor[] = { "whisky", "vodka", "rum", "tequila", "wine",
                           "beer" };
  const char* ammo[] = { "9mm", ".45 ACP", "00 shot", "5.56 NATO",
                         "7.62 NATO" };
  const char* rifles[] = { "FN FAL", "Ruger Mini-14", "M4A1", "Remington 870" };
  const char* rifle_ammo[] = { "7.62 NATO", "5.56 NATO", "5.56 NATO", "00 shot" };
#define PICK(arr, n) for (int i_ = 0; i_ < (n); i_++) \
    out.push_back(arr[rng(0, sizeof(arr) / sizeof(arr[0]) - 1)])
  if (cargo == "food") {
    PICK(food, 6);
  } else if (cargo == "fresh water") {
    for (int i = 0; i < 6; i++) out.push_back("water");
  } else if (cargo == "seed stock") {
    for (int i = 0; i < 4; i++) out.push_back("birdseed");
    out.push_back("hoe");
  } else if (cargo == "tools") {
    PICK(tools, 3);
  } else if (cargo == "salvage") {
    PICK(salvage, 4);
  } else if (cargo == "liquor") {
    PICK(liquor, 5);
  } else if (cargo == "medical supplies") {
    out.push_back("bandages");
    out.push_back("bandages");
    out.push_back("bandages");
    out.push_back("first aid kit");
    out.push_back("aspirin");
    out.push_back("codeine");
  } else if (cargo == "ammunition") {
    PICK(ammo, 3);
  } else if (cargo == "rifles") {
    int k = rng(0, 3);
    out.push_back(rifles[k]);
    out.push_back(rifle_ammo[k]);
    out.push_back(rifle_ammo[k]);
  } else if (cargo == "lamp oil") {
    out.push_back("lamp oil");
    out.push_back("lamp oil");
    out.push_back("lighter");
    out.push_back("flashlight");
    out.push_back("batteries");
    out.push_back("batteries");
  } else if (cargo == "engine parts") {
    PICK(parts, 4);
    out.push_back("scrap metal");
  } else if (cargo == "blankets") {
    out.push_back("puffy coat");
    out.push_back("wool sweater");
    out.push_back("rag");
    out.push_back("rag");
  }
#undef PICK
}

} // namespace

// Break open a crate and take what's inside.  A hired crate is theft: the
// sync after this action marks it taken, and you'll owe for it.
void Game::unpack_crate(Item crate)
{
  std::string cargo = crate_cargo(crate);
  Contract* owner = NULL;
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].serial == crate.charges) owner = &contracts[i];
  }
  if (owner && owner->faction >= 0) {
    std::string fname = worldmap->history.factions[owner->faction].name;
    if (!query_yn("Break open %s' crate? They'll call it theft.",
                  fname.c_str())) {
      return;
    }
  }
  player->remove_item_uid(crate.get_uid());
  std::vector<std::string> stuff;
  crate_contents(cargo, stuff);
  add_msg("You pry open the crate of %s.", cargo.c_str());
  if (cargo == "fuel") {
    unpack_fuel();              // fuel.cpp
    player->use_ap(150);
    return;
  }
  int dropped = 0, got = 0;
  for (int i = 0; i < stuff.size(); i++) {
    Item_type* type = ITEM_TYPES.lookup_name(stuff[i]);
    if (!type) continue;
    Item it(type);
    it.prep_for_generation();     // water into its bottle, etc.
    got++;
    if (!player->add_item(it)) {  // add_item says what you pick up
      map->add_item(it, player->pos);
      dropped++;
    }
  }
  if (got == 0) {
    add_msg("Nothing in it worth keeping.");
  }
  if (dropped) {
    add_msg("You can't carry it all; the rest goes at your feet.");
  }
  player->use_ap(150);
}
