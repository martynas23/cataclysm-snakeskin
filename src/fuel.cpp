#include "game.h"
#include "history.h"
#include "window.h"
#include "rng.h"
#include <algorithm>

/* Snakeskin: diesel.
 *
 * Every boat but the raft has a tank (Boat_class::tank, litres) and burns
 * Boat_class::burn millilitres a tile at ahead 2; Boat::fuel is in
 * millilitres.  A stock skiff makes 70 leagues on a tank, at about 40 cents a
 * league.  Easing off saves fuel, a higher throttle, engine work and outboards
 * cost it.  With the tank dry she still makes her slowest speed
 * (Game::max_throttle).
 *
 * Diesel comes from harbors (u on the harbor screen), merchant luggers, crates
 * of fuel, diesel cans (an item whose charges are litres) and the tanks of
 * empty ships.
 */

const std::string DIESEL_CAN = "diesel can";
const int CAN_LITRES = 10, CAN_PRICE = 12;
const int DIESEL_CENTS = 80;                  // a litre, before the harbor's own prices

namespace {
std::string num(int n) { return std::to_string(n); }

int cost_of(int ml, int cents)                // dollars, rounded up
{
  return (int)(((long long)ml * cents + 99999) / 100000);
}
}

// Millilitres a tile at this throttle
int Boat::burn_rate(int throttle)
{
  static const int EASE[] = { 0, 75, 100, 125, 150 };
  int motors = std::count(deck.begin(), deck.end(), std::string("motor"));
  int t = std::min(4, std::abs(throttle));
  int ml = BOAT_CLASSES[cls].burn * EASE[t] / 100 * (100 + 10 * engine + 15 * motors) / 100;
  return (ml * (100 - 15 * tuning) + 50) / 100;
}

// She's made a tile under power
void Game::burn_fuel()
{
  if (boat.fuel_max <= 0 || boat.fuel <= 0) return;
  int before = boat.fuel;
  boat.fuel = std::max(0, boat.fuel - boat.burn_rate(throttle));
  if (boat.fuel == 0) {
    throttle = std::max(-1, std::min(max_throttle(), throttle));
    add_msg("<c=ltred>The engine coughs and dies. The tank's dry.<c=/> You rig a scrap of "
            "canvas, and the %s wallows on.", boat.name.c_str());
    player->activity = Player_activity();
  } else if (before * 10LL > boat.fuel_max && boat.fuel * 10LL <= boat.fuel_max) {
    add_msg("<c=ltred>The %s's tank is nearly dry.<c=/>", boat.name.c_str());
  } else if (before * 4LL > boat.fuel_max && boat.fuel * 4LL <= boat.fuel_max) {
    add_msg("<c=yellow>The %s is down to a quarter of a tank.<c=/>", boat.name.c_str());
  }
}

// Diesel into cans with room in your pack and, at your boat, her lockers.
// Whole litres; returns how many went in (or would).
int Game::fill_cans(int litres, bool pour)
{
  int put = 0;
  for (int pass = 0; pass < (near_boat() ? 2 : 1); pass++) {
    std::vector<Item> &v = pass == 0 ? player->inventory : boat.lockers;
    for (int i = 0; i < v.size() && put < litres; i++) {
      if (!v[i].is_real() || v[i].get_type()->name != DIESEL_CAN) continue;
      int n = std::min(litres - put, CAN_LITRES - v[i].charges);
      if (n <= 0) continue;
      if (pour) v[i].charges += n;
      put += n;
    }
  }
  return put;
}

// Apply a diesel can: into your boat's tank
void Game::use_diesel_can(Item it)
{
  if (it.charges <= 0) {
    add_msg("The can's empty.");
    return;
  }
  if (!near_boat()) {
    add_msg("You need to be at your boat to fuel her.");
    return;
  }
  if (boat.fuel_max <= 0) {
    add_msg("There's no engine on the %s.", boat.name.c_str());
    return;
  }
  int n = std::min(it.charges, (boat.fuel_max - boat.fuel + 500) / 1000);
  if (n <= 0) {
    add_msg("The %s's tank is full.", boat.name.c_str());
    return;
  }
  n = amount_popup("Pour into the " + boat.name + "'s tank", "litres", it.charges, n);
  if (n <= 0) return;
  for (int i = 0; i < player->inventory.size(); i++) {
    if (player->inventory[i].get_uid() != it.get_uid()) continue;
    player->inventory[i].charges -= n;
    boat.fuel = std::min(boat.fuel_max, boat.fuel + n * 1000);
    add_msg("You pour %d litre%s of diesel into the %s's tank.", n, n == 1 ? "" : "s",
            boat.name.c_str());
    player->use_ap(200);
    return;
  }
  add_msg("You need the can in your hands to pour it.");
}

// A crate of fuel broken open: into the tank at your boat, the rest in cans
void Game::unpack_fuel()
{
  int left = 4 * CAN_LITRES;
  if (near_boat() && boat.fuel_max > 0) {
    int n = std::min(left, (boat.fuel_max - boat.fuel + 500) / 1000);
    if (n > 0) {
      boat.fuel = std::min(boat.fuel_max, boat.fuel + n * 1000);
      left -= n;
      add_msg("You pour %d litre%s of diesel into the %s's tank.", n, n == 1 ? "" : "s",
              boat.name.c_str());
    }
  }
  Item_type* type = ITEM_TYPES.lookup_name(DIESEL_CAN);
  bool dropped = false;
  while (type && left > 0) {
    Item it(type);
    it.charges = std::min(CAN_LITRES, left);
    left -= it.charges;
    if (stow_item(it)) continue;
    if (near_boat() && stow_aboard(it, true)) continue;
    map->add_item(it, player->pos);
    dropped = true;
  }
  if (dropped) add_msg("You can't carry it all; the rest goes at your feet.");
}

// Cents a litre here: the market's price for fuel, within reason
int Game::diesel_price(int s)
{
  int f = std::max(80, std::min(125, price_factor(s, commodity_index("fuel"))));
  int barter = std::min(10, player->skills.get_level(SKILL_BARTER));
  return DIESEL_CENTS * f / 100 * (100 - 2 * barter) / 100;
}

// u at a harbor: the fuel dock.  Returns what to say about it ("" = nothing).
std::string Game::fuel_dock(int s, bool &good)
{
  good = false;
  int cents = diesel_price(s);
  int room = std::max(0, boat.exists ? boat.fuel_max - boat.fuel : 0);
  int cans = fill_cans(1000000, false) * 1000;
  int can_cost = CAN_PRICE + cost_of(CAN_LITRES * 1000, cents);
  std::string price = "$" + num(cents / 100) + (cents % 100 < 10 ? ".0" : ".") + num(cents % 100);
  std::string m = "Diesel, " + price + " a litre.\n\n";
  if (boat.exists && boat.fuel_max > 0) {
    m += "  a) fill the " + boat.name + "'s tank (" + num(boat.fuel / 1000) + "/" +
         num(boat.fuel_max / 1000) + " L)  " + (room > 0 ? "$" + num(cost_of(room, cents)) : "full") + "\n";
  }
  if (cans > 0) m += "  b) fill your cans (" + num(cans / 1000) + " L)  $" + num(cost_of(cans, cents)) + "\n";
  m += "  c) a full " + num(CAN_LITRES) + " L can  $" + num(can_cost) + "\n\n";
  m += "  You have $" + num(cash) + ".   Any other key: nothing";
  long ch = popup_getkey("%s", m.c_str());
  if (ch == 'c') {
    if (cash < can_cost) return "You can't afford that.";
    Item it(ITEM_TYPES.lookup_name(DIESEL_CAN));
    if (!stow_item(it) && !(near_boat() && stow_aboard(it, true))) return "You've no room for that.";
    cash -= can_cost;
    good = true;
    return "Bought a can of diesel for $" + num(can_cost) + ".";
  }
  int want = (ch == 'a') ? room : (ch == 'b') ? cans : 0;
  if (want <= 0) return "";
  auto price_of = [&](int litres) { return cost_of(std::min(want, litres * 1000), cents); };
  int full = (want + 999) / 1000, offer = full;
  while (offer > 0 && price_of(offer) > cash) offer--;
  if (offer <= 0) return "You can't afford any.";
  int litres = amount_popup(ch == 'a' ? "Fill the " + boat.name + "'s tank" : std::string("Fill your cans"),
                            "litres", full, offer, price_of, 0, m);
  if (litres <= 0) return "";
  int ml = std::min(want, litres * 1000), cost = price_of(litres);
  cash -= cost;
  if (ch == 'a') boat.fuel += ml;
  else fill_cans(ml / 1000, true);
  good = true;
  return "They pump " + num(litres) + " L of diesel " +
         (ch == 'a' ? "into the " + boat.name : std::string("into your cans")) + " for $" +
         num(cost) + ".";
}

// What's in an empty ship's tank (settled the first time anyone looks)
int& Game::ship_fuel(int id)
{
  Ship_info &si = ships[id];
  if (si.owned) return si.stored.fuel;
  if (si.fuel < 0) si.fuel = BOAT_CLASSES[si.cls].tank * 10 * rng(10, 60);
  return si.fuel;
}

// Her diesel into your boat, if she's near enough, then your cans.  Whole
// litres, `most` at the outside; returns how many went over (or would).
int Game::siphon_ship(int id, int most, bool pour)
{
  int &from = ship_fuel(id);
  int litres = std::min(most, from / 1000), tank = 0;
  if (boat_beside_ship(id)) {
    tank = std::min(litres, (boat.fuel_max - boat.fuel + 500) / 1000);
  }
  if (pour && tank > 0) boat.fuel = std::min(boat.fuel_max, boat.fuel + tank * 1000);
  int moved = tank + fill_cans(litres - tank, pour);
  if (pour) from -= moved * 1000;
  return moved;
}
