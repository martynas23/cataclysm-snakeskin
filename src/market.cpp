#include "game.h"
#include "history.h"
#include "window.h"
#include "rng.h"
#include <sstream>
#include <algorithm>

/* Snakeskin: settlement trading.
 *
 * Market (m at a harbor): crates of goods bought and sold for the hold.  Each
 * settlement prices each good differently - what its faction makes is cheap,
 * what it needs is dear; crowded or starving islands pay a fortune for food;
 * dangerous waters push up medicine and ammunition; war pushes up guns.
 * Buying a lot pushes the price up, selling a lot pushes it down, and stock
 * refills daily.  Buy low, sail, sell high.
 *
 * Outfitter (o at a harbor): provisions and gear for yourself, and a buyer for
 * what you've scavenged.
 *
 * Bandit lairs trade too: cheap guns and liquor, and they buy anything - at a
 * thief's price.
 */

struct Commodity
{
  const char* name;
  int value;     // base price of a crate
};

const Commodity COMMODITIES[] = {
  { "food",             40 },
  { "fresh water",      30 },
  { "seed stock",       60 },
  { "tools",            70 },
  { "salvage",          60 },
  { "fuel",             80 },
  { "liquor",           90 },
  { "medical supplies", 120 },
  { "ammunition",       150 },
  { "rifles",           200 }
};
const int NUM_COMMODITIES = 10;

enum { C_FOOD = 0, C_WATER, C_SEED, C_TOOLS, C_SALVAGE, C_FUEL, C_LIQUOR,
       C_MEDICAL, C_AMMO, C_RIFLES };

namespace {

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

void put(Window &w, int x, int y, nc_color fg, const std::string &s)
{
  w.putstr_n(x, y, fg, c_black, std::max(1, w.sizex() - x - 1), "%s", s.c_str());
}

// Stable pseudo-random 0..999 from a few numbers
int hash3(int a, int b, int c)
{
  unsigned int h = (unsigned int)(a * 73856093) ^ (unsigned int)(b * 19349663) ^
                   (unsigned int)(c * 83492791);
  h ^= h >> 13;
  h *= 0x5bd1e995;
  h ^= h >> 15;
  return (int)(h % 1000);
}

} // namespace

int commodity_value(int c)
{
  return (c >= 0 && c < NUM_COMMODITIES) ? COMMODITIES[c].value : 50;
}

int commodity_index(const std::string &name)
{
  for (int i = 0; i < NUM_COMMODITIES; i++) {
    if (name == COMMODITIES[i].name) {
      return i;
    }
  }
  return -1;
}

// How a settlement values a good, x100 (100 = the base price)
int Game::price_factor(int s, int c)
{
  History &h = worldmap->history;
  Hist_settlement &set = h.settlements[s];
  Hist_faction &fac = h.factions[set.faction];
  Hist_island &isl = h.islands[set.island];
  float m = 1.0f;
  switch (fac.type) {
    case FACTION_SETTLERS:
      if (c == C_FOOD || c == C_SEED || c == C_WATER) m *= 0.7f;
      if (c == C_TOOLS || c == C_RIFLES) m *= 1.2f;
      break;
    case FACTION_MILITARY:
      if (c == C_AMMO || c == C_RIFLES) m *= 0.75f;
      if (c == C_FOOD || c == C_MEDICAL || c == C_LIQUOR) m *= 1.25f;
      break;
    case FACTION_FAITH:
      if (c == C_FOOD || c == C_SEED) m *= 0.8f;
      if (c == C_MEDICAL) m *= 1.3f;
      if (c == C_LIQUOR) m *= 0.85f;
      break;
    case FACTION_TRADERS:
      if (c == C_SALVAGE || c == C_LIQUOR || c == C_FUEL) m *= 0.75f;
      if (c == C_FOOD || c == C_SEED) m *= 1.15f;
      break;
    case FACTION_BANDITS:
      if (c == C_RIFLES || c == C_AMMO || c == C_LIQUOR) m *= 0.8f;
      if (c == C_MEDICAL || c == C_FOOD) m *= 1.3f;
      break;
    case FACTION_NOMADS:
      if (c == C_SALVAGE || c == C_FOOD) m *= 0.8f;
      if (c == C_TOOLS || c == C_FUEL) m *= 1.25f;
      break;
    case FACTION_MEDICS:
      if (c == C_MEDICAL) m *= 0.6f;
      if (c == C_LIQUOR || c == C_RIFLES) m *= 1.3f;
      break;
    case FACTION_MACHINISTS:                    // tools out, scrap iron in
      if (c == C_TOOLS) m *= 0.65f;
      if (c == C_SALVAGE) m *= 1.35f;
      if (c == C_FOOD || c == C_SEED) m *= 1.2f;
      break;
    default:
      break;
  }
// Hungry mouths
  if (set.starving) {
    if (c == C_FOOD) m *= 2.0f;
    if (c == C_SEED || c == C_WATER) m *= 1.3f;
  } else if (isl.capacity > 0 && set.population * 10 > isl.capacity * 8) {
    if (c == C_FOOD) m *= 1.5f;
    if (c == C_WATER) m *= 1.2f;
  } else if (isl.capacity > 0 && set.population * 10 < isl.capacity * 3) {
    if (c == C_FOOD) m *= 0.8f;
  }
// Dangerous waters
  if (c == C_MEDICAL || c == C_AMMO) {
    m *= 1.0f + isl.danger / 150.0f;
  }
// War
  bool war = false;
  for (int o = 0; o < h.factions.size(); o++) {
    if (o != set.faction && fac.war_since[o] != -1 && h.factions[o].ended == -1 &&
        h.factions[o].type != FACTION_BANDITS) {
      war = true;
    }
  }
  if (war) {
    if (c == C_AMMO || c == C_RIFLES) m *= 1.3f;
    if (c == C_MEDICAL) m *= 1.15f;
  }
// Local quirks, and the day's drift
  int day = time.get_turn() / DAYS(1);
  m *= 0.9f + hash3(s, c, 7) / 5000.0f;            // 0.9 .. 1.1
  m *= 0.95f + hash3(s, c, day) / 10000.0f;        // 0.95 .. 1.05
  return std::max(30, (int)(m * 100));
}

Market_state& Game::market_for(int s)
{
  int day = time.get_turn() / DAYS(1);
  Market_state &mk = markets[s];
  if (mk.day != day) {
    mk.day = day;
    mk.stock.assign(NUM_COMMODITIES, 0);
    mk.bought.assign(NUM_COMMODITIES, 0);
    mk.sold.assign(NUM_COMMODITIES, 0);
    for (int c = 0; c < NUM_COMMODITIES; c++) {
      int f = price_factor(s, c);
      int base = f < 85 ? 8 : f < 110 ? 4 : 1;     // they sell what they make
      mk.stock[c] = std::max(0, base + hash3(s, c, day) % 5 - 2);
    }
  }
  return mk;
}

int Game::buy_price(int s, int c)
{
  Market_state &mk = market_for(s);
  int p = COMMODITIES[c].value * price_factor(s, c) / 100;
  p = p * 108 / 100;
  p = p * (100 - 2 * std::min(10, player->skills.get_level(SKILL_BARTER))) / 100;
  return p * (100 + 6 * mk.bought[c]) / 100;     // dearer as you clear them out
}

int Game::sell_price(int s, int c)
{
  Market_state &mk = market_for(s);
  int p = COMMODITIES[c].value * price_factor(s, c) / 100;
  p = p * 92 / 100;
  p = p * (100 + 2 * std::min(10, player->skills.get_level(SKILL_BARTER))) / 100;
  return std::max(1, p * std::max(55, 100 - 7 * mk.sold[c]) / 100);
}

// n crates at once: each fetches less than the last
int Game::sale_price(int s, int c, int n)
{
  Market_state &mk = market_for(s);
  int sum = 0, had = mk.sold[c];
  for (int k = 0; k < n; k++, mk.sold[c]++) sum += sell_price(s, c);
  mk.sold[c] = had;
  return sum;
}

// Crates of a good you own (your own goods, not contract cargo)
int Game::own_crates(int c)
{
  int n = 0;
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].cargo == COMMODITIES[c].name) {
      n += contracts[i].crates;
    }
  }
  return n;
}

void Game::add_own_crate(int c)
{
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].cargo == COMMODITIES[c].name) {
      contracts[i].crates++;
      return;
    }
  }
  Contract k;
  k.cargo = COMMODITIES[c].name;
  k.crates = 1;
  k.lost = 0;
  k.value = COMMODITIES[c].value;
  k.from = k.to = -1;
  k.faction = -1;
  k.pay = 0;
  k.deadline = 2000000000;
  k.overdue = false;
  contracts.push_back(k);
}

bool Game::remove_own_crate(int c)
{
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].cargo == COMMODITIES[c].name &&
        contracts[i].crates > 0) {
      contracts[i].crates--;
      if (contracts[i].crates == 0) {
        contracts.erase(contracts.begin() + i);
      }
      return true;
    }
  }
  return false;
}

void Game::market_menu(int s)
{
  History &h = worldmap->history;
  Window w(0, 0, 80, 25);
  std::string note;
  nc_color note_col = c_ltgray;
  const char* buy_keys  = "abcdefghij";
  const char* sell_keys = "ABCDEFGHIJ";
  Row_picker pick;
  while (true) {
    Hist_settlement &set = h.settlements[s];
    Market_state &mk = market_for(s);
    bool lair = (h.factions[set.faction].type == FACTION_BANDITS);
    w.clear();
    pick.begin();
    put(w, 1, 0, h.factions[set.faction].color, (lair ? "BLACK MARKET - " :
        "MARKET - ") + set.name);
    put(w, 1, 1, c_yellow, "Cash $" + num(cash) + "    Hold " +
        num(hold_used()) + "/" + num(boat.hold_max) + " crates");
    put(w, 3, 3, c_white, "Goods");
    put(w, 24, 3, c_white, "Buy");
    put(w, 32, 3, c_white, "Sell");
    put(w, 40, 3, c_white, "Stock");
    put(w, 48, 3, c_white, "Yours");
    for (int c = 0; c < NUM_COMMODITIES; c++) {
      int y = 4 + c;
      int f = price_factor(s, c);
      nc_color col = f < 85 ? c_ltgreen : f > 125 ? c_yellow : c_ltgray;
      put(w, 1, y, col, std::string(1, buy_keys[c]) + "/" +
          std::string(1, sell_keys[c]) + " " + COMMODITIES[c].name);
      pick.add(1, y, 22, buy_keys[c], std::string(1, buy_keys[c]) + "/" +
               std::string(1, sell_keys[c]) + " " + COMMODITIES[c].name);
      put(w, 24, y, mk.stock[c] > 0 ? col : c_dkgray, "$" + num(buy_price(s, c)));
      put(w, 32, y, col, "$" + num(sell_price(s, c)));
      put(w, 40, y, c_ltgray, num(mk.stock[c]));
      int mine = own_crates(c);
      put(w, 48, y, mine ? c_white : c_dkgray, num(mine));
      if (f < 85) put(w, 56, y, c_ltgreen, "cheap here");
      else if (f > 125) put(w, 56, y, c_yellow, "in demand");
    }
    if (!note.empty()) {
      put(w, 1, 22, note_col, note);
    }
    put(w, 1, 24, c_dkgray, "a-j: buy   A-J: sell   arrows+Enter: buy   Esc: back");
    pick.draw(w);
    w.refresh();
    long ch = pick.key(input());
    if (ch == 0) continue;
    note = "";
    if (ch == KEY_ESC || ch == 'q') {
      return;
    }
    for (int c = 0; c < NUM_COMMODITIES; c++) {
      if (ch == buy_keys[c]) {
        int p = buy_price(s, c);
        if (mk.stock[c] <= 0) {
          note = "They're out of " + std::string(COMMODITIES[c].name) + ".";
          note_col = c_yellow;
        } else if (cash < p) {
          note = "You can't afford it.";
          note_col = c_yellow;
        } else if (hold_used() >= boat.hold_max) {
          note = "Your hold is full.";
          note_col = c_yellow;
        } else {
          auto price = [&](int n) {            // each one dearer than the last
            int sum = 0, had = mk.bought[c];
            for (int k = 0; k < n; k++, mk.bought[c]++) sum += buy_price(s, c);
            mk.bought[c] = had;
            return sum;
          };
          int offer = std::min(mk.stock[c], boat.hold_max - hold_used());
          while (offer > 1 && price(offer) > cash) offer--;
          int n = amount_popup("Buy " + std::string(COMMODITIES[c].name), "crates",
                               mk.stock[c], offer, price, 1);
          if (n <= 0) break;
          p = price(n);
          cash -= p;
          mk.stock[c] -= n;
          mk.bought[c] += n;
          for (int k = 0; k < n; k++) add_own_crate(c);
          note = "Bought " + (n == 1 ? std::string("a crate") : num(n) + " crates") + " of " +
                 COMMODITIES[c].name + " for $" + num(p) + ".";
          note_col = c_ltgreen;
        }
      } else if (ch == sell_keys[c]) {
        if (own_crates(c) <= 0) {
          note = "You have no " + std::string(COMMODITIES[c].name) +
                 " of your own to sell.";
          note_col = c_yellow;
        } else {
          int own = own_crates(c);
          int n = amount_popup("Sell " + std::string(COMMODITIES[c].name), "crates", own, own,
                               [&](int k) { return sale_price(s, c, k); });
          if (n <= 0) break;
          int p = sale_price(s, c, n);
          for (int k = 0; k < n; k++) remove_own_crate(c);
          cash += p;
          player->check_mission(MISSION_TRADE, "crate", n);
          mk.sold[c] += n;
          mk.stock[c] += n;
          note = "Sold " + (n == 1 ? std::string("a crate") : num(n) + " crates") + " of " +
                 COMMODITIES[c].name + " for $" + num(p) + ".";
          note_col = c_ltgreen;
        }
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Outfitter: provisions for you, and a buyer for what you scavenge

struct Ware
{
  const char* item;
  int price;
  int faction_mask;   // bit per Faction_type that stocks it; 0 = everyone
};

const Ware WARES[] = {
  { "water",          6, 0 },    // with its bottle (a refill is $1 a drink)
  { "beef jerky",     6, 0 },
  { "MRE (meat)",    12, 0 },
  { "bandages",       8, 0 },
  { "first aid kit", 45, 0 },
  { "lighter",        5, 0 },
  { "flashlight",    20, 0 },
  { "rope",          10, 0 },
  { "wood plank",     8, 0 },
  { "tin of white paint", 30, (1 << FACTION_SETTLERS) },
  { "tin of red paint",   40, (1 << FACTION_TRADERS) },
  { "tin of black paint", 40, (1 << FACTION_BANDITS) },
  { "nails",         15, 0 },
  { "rag",            2, 0 },
  { "tarp",          15, 0 },
  { "plastic bottle", 3, 0 },
  { "batteries",      6, 0 },
  { "9mm",           40, (1 << FACTION_MILITARY) | (1 << FACTION_TRADERS) |
                         (1 << FACTION_BANDITS) },
  { "Glock 19",     220, (1 << FACTION_MILITARY) | (1 << FACTION_TRADERS) |
                         (1 << FACTION_BANDITS) },
  { "00 shot",       35, (1 << FACTION_SETTLERS) | (1 << FACTION_MILITARY) |
                         (1 << FACTION_BANDITS) |
                          (1 << FACTION_MACHINISTS) },
  { "Remington 870", 300, (1 << FACTION_SETTLERS) | (1 << FACTION_MILITARY) |
                          (1 << FACTION_MACHINISTS) },
  { "7.62 NATO",     55, (1 << FACTION_MILITARY) | (1 << FACTION_BANDITS) },
  { "FN FAL",       650, (1 << FACTION_MILITARY) },
  { "AK-47",        420, (1 << FACTION_BANDITS) },
  { "7.62x39mm",     40, (1 << FACTION_BANDITS) },
  { "Ruger Mini-14", 380, (1 << FACTION_TRADERS) },
  { "5.56 NATO",     45, (1 << FACTION_TRADERS) },
  { "aspirin",        6, (1 << FACTION_MEDICS) | (1 << FACTION_FAITH) },
  { "codeine",       18, (1 << FACTION_MEDICS) },
  { "Basic First Aid", 30, (1 << FACTION_MEDICS) },
  { "dry rice",       5, (1 << FACTION_SETTLERS) | (1 << FACTION_FAITH) },
  { "Ruger 10/22",  160, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) },
  { ".22 LR",        20, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) },
// Snakeskin: farming (farming.cpp)
  { "potato",         3, (1 << FACTION_SETTLERS) | (1 << FACTION_FAITH) |
                         (1 << FACTION_NOMADS) | (1 << FACTION_MEDICS) },
  { "carrot seeds",   5, (1 << FACTION_SETTLERS) | (1 << FACTION_FAITH) |
                         (1 << FACTION_MEDICS) | (1 << FACTION_TRADERS) },
  { "cabbage seeds",  5, (1 << FACTION_SETTLERS) | (1 << FACTION_FAITH) |
                         (1 << FACTION_NOMADS) | (1 << FACTION_TRADERS) },
  { "funnel",         4, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) |
                         (1 << FACTION_TRADERS) |
                          (1 << FACTION_MACHINISTS) },
  { "watering can",  20, (1 << FACTION_SETTLERS) | (1 << FACTION_FAITH) },
  { "salt",           3, (1 << FACTION_TRADERS) | (1 << FACTION_NOMADS) |
                         (1 << FACTION_FAITH) | (1 << FACTION_MILITARY) | (1 << FACTION_MEDICS) },
  { "wooden bucket", 12, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) },
  { "5 L water tank", 30, (1 << FACTION_TRADERS) | (1 << FACTION_MILITARY) |
                          (1 << FACTION_NOMADS) |
                          (1 << FACTION_MACHINISTS) },
  { "10 L water tank", 55, (1 << FACTION_TRADERS) | (1 << FACTION_MILITARY) |
                          (1 << FACTION_MACHINISTS) }
};

// Snakeskin: each kind of faction is good at something, and it shows in the
// outfitter's prices
int ware_price(const Ware &w, Faction_type ft)
{
  int p = w.price;
  std::string n = w.item;
  bool med = (n == "bandages" || n == "first aid kit" || n == "aspirin" ||
              n == "codeine" || n == "Basic First Aid");
  bool gun = (n == "9mm" || n == "Glock 19" || n == "00 shot" ||
              n == "Remington 870" || n == "7.62 NATO" || n == "FN FAL" ||
              n == "Ruger Mini-14" || n == "5.56 NATO" || n == "AK-47" ||
              n == "7.62x39mm");
  bool food = (n == "water" || n == "beef jerky" || n == "MRE (meat)" ||
               n == "dry rice" || n == "beans");
  bool sea = (n == "rope" || n == "tarp" || n == "plastic bottle" ||
              n == "wood plank" || n == "nails");
  bool iron = (n == "hammer" || n == "screwdriver" || n == "wrench" || n == "hand saw" ||
               n == "shovel" || n == "pickaxe" || n == "crowbar" || n == "hatchet" || n == "tongs" ||
               n == "steel pipe" || n == "steel bar" || n == "scrap metal" || n == "nails" ||
               n == "data cable");
  switch (ft) {
    case FACTION_MACHINISTS: if (iron) p = p * 70 / 100; break;
    case FACTION_MEDICS:   if (med) p = p * 60 / 100; break;
    case FACTION_MILITARY: if (gun) p = p * 80 / 100; break;
    case FACTION_SETTLERS: if (food) p = p * 70 / 100; break;
    case FACTION_NOMADS:   if (sea) p = p * 60 / 100; break;
    case FACTION_TRADERS:  p = p * 90 / 100; break;
    case FACTION_BANDITS:  p = p * 120 / 100; break;
    default: break;
  }
  return std::max(1, p);
}
const int NUM_WARES = sizeof(WARES) / sizeof(WARES[0]);

// Snakeskin: the tools page (Tab): blades, tools and smithing stock
const Ware TOOLS[] = {
  { "pocket knife",   12, 0 },
  { "hunting knife",  35, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) |
                          (1 << FACTION_MILITARY) },
  { "hammer",         25, 0 },
  { "screwdriver",    12, 0 },
  { "wrench",         20, 0 },
  { "hand saw",       22, 0 },
  { "shovel",         25, 0 },
  { "pickaxe",        40, (1 << FACTION_SETTLERS) | (1 << FACTION_MILITARY) |
                          (1 << FACTION_MACHINISTS) },
  { "crowbar",        25, 0 },
  { "hatchet",        30, 0 },
  { "large axe",      55, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) },
  { "machete",        45, 0 },
  { "sewing kit",     15, 0 },
  { "whetstone",       8, 0 },
  { "fishing rod",    18, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) },
  { "camera",         60, (1 << FACTION_SETTLERS) | (1 << FACTION_TRADERS) |
                          (1 << FACTION_FAITH) | (1 << FACTION_MEDICS) },
  { "cooking pot",    18, 0 },
  { "steel pipe",     14, (1 << FACTION_TRADERS) |
                          (1 << FACTION_MACHINISTS) },
  { "scrap metal",     4, 0 },
  { "steel bar",      12, (1 << FACTION_MILITARY) | (1 << FACTION_TRADERS) |
                          (1 << FACTION_MACHINISTS) },
  { "charcoal",        3, 0 },
  { "leather scrap",   6, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) },
  { "wood arrow",     10, (1 << FACTION_NOMADS) | (1 << FACTION_SETTLERS) },
  { "short bow",      60, (1 << FACTION_NOMADS) },
  { "9mm AP",               70, (1 << FACTION_MILITARY) | (1 << FACTION_BANDITS) },
  { "5.56 NATO AP",         75, (1 << FACTION_MILITARY) },
  { "7.62 NATO AP",         90, (1 << FACTION_MILITARY) },
  { "7.62 NATO match",      80, (1 << FACTION_MILITARY) },
  { "shotgun slug",         45, (1 << FACTION_MILITARY) | (1 << FACTION_BANDITS) },
  { "5.56 NATO incendiary", 80, (1 << FACTION_BANDITS) },
  { "7.62 NATO incendiary", 95, (1 << FACTION_BANDITS) },
  { "5.56 NATO hollow point", 60, (1 << FACTION_BANDITS) },
  { "dragon's breath",      70, (1 << FACTION_BANDITS) },
  { "lock pick",            35, (1 << FACTION_BANDITS) },
  { "Simple Structures", 35, 0 },
  { "The DIY Handbook",  35, 0 },
  { "How to Fix Anything", 70, (1 << FACTION_MILITARY) | (1 << FACTION_TRADERS) |
                          (1 << FACTION_MACHINISTS) },
  { "23 Camping Tips",   30, (1 << FACTION_SETTLERS) | (1 << FACTION_NOMADS) |
                             (1 << FACTION_FAITH) },
  { "tongs",             18, (1 << FACTION_MACHINISTS) },
  { "data cable",         8, (1 << FACTION_MACHINISTS) },
  { "Universal Car Repair", 45, (1 << FACTION_MACHINISTS) },
  { "Mechanical Engineering", 90, (1 << FACTION_MACHINISTS) },
  { "Orienteering and You", 60, (1 << FACTION_NOMADS) | (1 << FACTION_TRADERS) },
  { "weather radio",    150, 0 },
};
const int NUM_TOOLS = sizeof(TOOLS) / sizeof(TOOLS[0]);

// Snakeskin: what an outfitter of this kind of faction asks for one of
// `item` (either page), or -1 if they don't stock it
int outfitter_price(const std::string &item, int faction_type)
{
  for (int pass = 0; pass < 2; pass++) {
    const Ware* list = pass == 0 ? WARES : TOOLS;
    int n = pass == 0 ? NUM_WARES : NUM_TOOLS;
    for (int i = 0; i < n; i++) {
      if (item != list[i].item) continue;
      if (list[i].faction_mask && !(list[i].faction_mask & (1 << faction_type))) return -1;
      return ware_price(list[i], Faction_type(faction_type));
    }
  }
  return -1;
}

// Snakeskin: the outfitter's second page (Tab): clothes for the weather
const Ware CLOTHES[] = {
  { "t shirt",         5, 0 }, { "wool sweater",   30, 0 },
  { "jean jacket",    30, 0 }, { "leather jacket", 60, 0 },
  { "puffy coat",     70, 0 }, { "oilskin coat",   55, 0 },
  { "wool hat",       12, 0 }, { "scarf",           8, 0 },
  { "work gloves",     8, 0 },
  { "leather gloves", 15, 0 }, { "wool mittens",   12, 0 },
  { "jeans",          15, 0 }, { "leather pants",  45, 0 },
  { "sneakers",       15, 0 }, { "boots",          30, 0 },
  { "sou'wester",     18, 0 }, { "sea boots",      40, 0 },
  { "fisherman's sweater", 45, 0 }, { "wool socks",      6, 0 },
  { "long johns",     20, 0 }, { "straw hat",       6, 0 },
  { "linen shirt",    10, 0 }, { "wetsuit",       120, (1 << FACTION_TRADERS) | (1 << FACTION_NOMADS) },
  { "wool blanket",   20, 0 },
};
const int NUM_CLOTHES = sizeof(CLOTHES) / sizeof(CLOTHES[0]);

// What a buyer gives for one of your items
int item_value_fresh(Item &it);
int Game::item_value(Item &it)
{
  if (!it.is_real()) {
    return 0;
  }
  int fr = it.freshness();                 // Snakeskin: spoiling food
  if (fr == 2) return 0;
  int v = item_value_fresh(it);
  return fr == 1 ? std::max(1, v / 2) : v;
}

int item_value_fresh(Item &it)
{
  std::string n = it.get_name();
  int each = std::max(1, it.get_item_class() == ITEM_CLASS_AMMO ? 1 : it.count);
  if (it.get_type()->name == "diesel can") return (3 + it.charges * 3 / 10) * each;
  for (int i = 0; i < NUM_WARES; i++) {
    if (n == WARES[i].item) {
      if (it.get_item_class() == ITEM_CLASS_AMMO) {    // a part-used box: what's left in it
        int box = static_cast<Item_type_ammo*>(it.get_type())->count;
        if (box > 0) return WARES[i].price / 2 * std::min(it.charges, box * 1000) / box;
      }
      return std::max(1, WARES[i].price / 2) * each;   // stacks sell by count
    }
  }
  for (int i = 0; i < NUM_CLOTHES; i++) {
    if (n == CLOTHES[i].item) {
      return std::max(1, CLOTHES[i].price / 2) * each;
    }
  }
  for (int i = 0; i < NUM_TOOLS; i++) {
    if (n == TOOLS[i].item) {
      return std::max(1, TOOLS[i].price / 2) * each;
    }
  }
// Snakeskin: jewelry and the like
  static const struct { const char* item; int value; } VALUABLES[] = {
    { "gold ring", 25 }, { "diamond", 90 }, { "diamond necklace", 75 }
  };
  for (int i = 0; i < 3; i++) {
    if (n == VALUABLES[i].item) return VALUABLES[i].value * each;
  }
  if (it.get_item_class() == ITEM_CLASS_MISC && it.get_type()) {
    int dmg = 0;
    for (int d = 0; d < DAMAGE_MAX; d++) dmg += it.get_type()->damage[d];
    if (dmg > 0) return std::max(1, dmg / 2 + 2) * each;   // a weapon
  }
  switch (it.get_item_class()) {
    case ITEM_CLASS_LAUNCHER:  return 90;
    case ITEM_CLASS_AMMO:      return std::max(2, it.count / 2);
    case ITEM_CLASS_FOOD:      return 3;
    case ITEM_CLASS_TOOL:      return 10;
    case ITEM_CLASS_CLOTHING:  return 6;
    case ITEM_CLASS_BOOK:      return 5;
    case ITEM_CLASS_CONTAINER: return 2;
    default:                   return 1;
  }
}

// ---------------------------------------------------------------------------
// Snakeskin: the shelves.  What an outfitter has follows from the place, the
// item and the week: plenty of the cheap things, a rifle now and then, more in
// a town than a hamlet, and some weeks nothing.  The staples never run out for
// long.  What you buy is gone till the next delivery; what you sell goes on sale.

const int SHOP_LUGGER = 100000, SHOP_DAYS = 2;

int Game::outfitter_left(int s, const std::string &item, bool lugger)
{
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size()) return 0;
  Hist_settlement &set = h.settlements[s];
  int price = -1;
  for (int pass = 0; pass < 3 && price < 0; pass++) {
    const Ware* list = pass == 0 ? WARES : pass == 1 ? TOOLS : CLOTHES;
    int n = pass == 0 ? NUM_WARES : pass == 1 ? NUM_TOOLS : NUM_CLOTHES;
    for (int i = 0; i < n; i++) {
      if (item == list[i].item) { price = list[i].price; break; }
    }
  }
  if (price < 0) return 0;
  int key = s + (lugger ? SHOP_LUGGER : 0);
  int period = (time.get_turn() / DAYS(1) + s) / SHOP_DAYS;
  Shop_state &st = shops[key];
  if (st.period != period) {               // a delivery: shelves filled, half your things sold on
    st.period = period;
    for (std::map<std::string, int>::iterator it = st.delta.begin(); it != st.delta.end(); ) {
      it->second = std::max(0, it->second) / 2;
      if (it->second == 0) st.delta.erase(it++);
      else it++;
    }
  }
  int id = 7;
  for (int i = 0; i < item.size(); i++) id = id * 31 + (unsigned char)item[i];
  int place = set.pos.x * 1009 + set.pos.y + (lugger ? 7919 : 0);
  int size = lugger ? 60 : set.population;
  int chance = price <= 15 ? 86 : price <= 45 ? 70 : price <= 100 ? 50 : price <= 300 ? 36 : 24;
  chance = std::min(93, chance + std::max(-14, std::min(24, (size - 100) / 10)));
  int most = price <= 3 ? 20 : price <= 15 ? 12 : price <= 45 ? 6 : price <= 100 ? 3 :
             price <= 300 ? 2 : 1;
  float scale = std::max(0.6f, std::min(1.6f, 0.6f + size / 400.0f));
  most = std::max(1, (int)(most * scale + 0.5f));
  int have = 0;
  if (hash3(place, id, period) % 100 < chance) {
    have = 1 + hash3(id, period, place + 17) % most;
  }
  if (item == "water" || item == "beef jerky" || item == "bandages" || item == "rope") {
    have = std::max(have, 3 + hash3(place, period, id) % 3);      // the staples
  }
  std::map<std::string, int>::iterator d = st.delta.find(item);
  if (d != st.delta.end()) have += d->second;
  return std::max(0, have);
}

// A ware as the shop lists it, with how much you get for the price: "9mm (50
// rounds)".  The word goes if it won't fit in `room` letters.
static std::string ware_label(const std::string &item, int room)
{
  std::string name = item == "water" ? "bottle of water" : item;       // it comes in one
  Item it(ITEM_TYPES.lookup_name(item));
  it.prep_for_generation();
  Item &in = it.contents.empty() ? it : it.contents[0];
  int n = in.get_type()->uses_charges() ? in.charges : in.count;
  if (n <= 1 || item == "flashlight") return name;      // (that's its battery)
  std::string unit;
  if (item == "water") unit = " drinks";
  else if (item == "diesel can") unit = " L";
  else if (in.get_item_class() == ITEM_CLASS_AMMO && item != "nails" && item != "batteries" &&
           item.find("arrow") == std::string::npos && item.find("bolt") == std::string::npos) {
    unit = " rounds";
  }
  std::string full = name + " (" + num(n) + unit + ")";
  return (int)full.size() <= room ? full : name + " (" + num(n) + ")";
}

void Game::outfitter_menu(int s, bool lugger)
{
  History &h = worldmap->history;
  extern int TERM_COLS, TERM_ROWS;
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  std::string note;
  nc_color note_col = c_ltgray;
  Hist_settlement &set = h.settlements[s];
  Faction_type ft = h.factions[set.faction].type;
  int markup = 100;                     // see ware_price for who's cheap at what
  std::vector<int> stock;
  int page = 0;                         // Tab: provisions -> tools -> clothes
  int sell_top = 0;                     // first of your things on show
  const char* PAGE_NAMES[] = { "provisions", "tools", "clothes" };
  const Ware* WARES = ::WARES;
  Row_picker pick;
  while (true) {
    bool clothes = (page == 2);
    WARES = page == 2 ? CLOTHES : page == 1 ? TOOLS : ::WARES;
    int count = page == 2 ? NUM_CLOTHES : page == 1 ? NUM_TOOLS : NUM_WARES;
    stock.clear();
    for (int i = 0; i < count; i++) {
      if (WARES[i].faction_mask == 0 || (WARES[i].faction_mask & (1 << ft))) {
        if (ITEM_TYPES.lookup_name(WARES[i].item)) {
          stock.push_back(i);
        }
      }
    }
    w.clear();
    pick.begin();
    put(w, 1, 0, h.factions[set.faction].color, "OUTFITTER - " + set.name);
    put(w, 1, 1, c_yellow, "Cash $" + num(cash));
    put(w, 1, 3, c_white, clothes ? "FOR SALE - CLOTHES" :
                          page == 1 ? "FOR SALE - TOOLS" : "FOR SALE");
// Two columns of wares (a-z)
    const int NAME_W = 30, COL_W = 39, PACK_X = 79;
    for (int k = 0; k < stock.size() && k < 26; k++) {
      int col = k / 16, row = k % 16;
      std::string wn = ware_label(WARES[stock[k]].item, NAME_W - 3);
      int left = outfitter_left(s, WARES[stock[k]].item, lugger);
      w.putstr_n(1 + col * COL_W, 4 + row, left > 0 ? c_ltgray : c_dkgray, c_black, NAME_W, "%s",
                 (std::string(1, 'a' + k) + ") " + wn).c_str());
      pick.add(1 + col * COL_W, 4 + row, NAME_W, 'a' + k, std::string(1, 'a' + k) + ") " + wn);
      if (left > 0) {
        put(w, 1 + NAME_W + col * COL_W, 4 + row, c_green,
            "$" + num(ware_price(WARES[stock[k]], ft) * markup / 100));
        put(w, 6 + NAME_W + col * COL_W, 4 + row, c_ltgray, "x" + num(left));
      } else {
        put(w, 1 + NAME_W + col * COL_W, 4 + row, c_dkgray, "none");
      }
    }
    std::vector<Item> &inv = player->inventory;
    const int SELL_ROWS = 26;                        // A-Z; < > for the rest
    if (sell_top >= (int)inv.size()) sell_top = std::max(0, ((int)inv.size() - 1) / SELL_ROWS * SELL_ROWS);
    bool more = inv.size() > SELL_ROWS;
    int selling = std::min(SELL_ROWS, (int)inv.size() - sell_top);
    put(w, PACK_X, 3, c_white, "YOUR PACK (they'll buy)" +
        (more ? "  " + num(sell_top + 1) + "-" + num(sell_top + selling) + " of " + num(inv.size()) : ""));
    for (int k = 0; k < selling; k++) {
      Item &mine = inv[sell_top + k];
      std::string n = mine.get_name_full();
      w.putstr_n(PACK_X, 4 + k, c_ltgray, c_black, 33, "%s",
                 (std::string(1, 'A' + k) + ") " + n).c_str());
      pick.add(PACK_X, 4 + k, 33, 'A' + k, std::string(1, 'A' + k) + ") " + n);
      put(w, 113, 4 + k, c_yellow, "$" + num(item_value(mine)));
    }
    if (inv.empty()) {
      put(w, PACK_X, 4, c_dkgray, "Nothing to sell.");
    }
    int room = (page == 0) ? fill_bottles(false, 0) : 0;
    if (page == 0) {
      put(w, 1, 21, room > 0 ? c_ltgray : c_dkgray,
          room > 0 ? "+) fill your bottles with fresh water  $1 a drink (" + num(room) + ")" :
                     "+) fill your bottles (none empty)");
      pick.add(1, 21, 26, '+', room > 0 ? "+) fill your bottles" : "+) fill your bottles (none empty)");
    }
    if (!note.empty()) {
      put(w, 1, TERM_ROWS - 3, note_col, note);
    }
    put(w, 1, TERM_ROWS - 1, c_dkgray, std::string("a-z: buy   A-Z: sell from your pack   ") +
        (more ? "< >: more of your pack   " : "") + "Tab: " +
        PAGE_NAMES[(page + 1) % 3] + "   arrows+Enter   Esc: back");
    pick.draw(w);
    w.refresh();
    long ch = pick.key(input());
    if (ch == 0) continue;
    note = "";
    if (ch == KEY_ESC) {                 // (q is a ware's letter)
      return;
    }
    if (ch == '>' || ch == '<') {
      if (ch == '>' && sell_top + SELL_ROWS < (int)inv.size()) sell_top += SELL_ROWS;
      if (ch == '<') sell_top = std::max(0, sell_top - SELL_ROWS);
      continue;
    }
    if (ch == '\t') {
      page = (page + 1) % 3;
      continue;
    }
    if (ch == '+' && page == 0) {
      int n = std::min(room, cash);
      if (room <= 0) {
        note = "Your bottles are full.";
        note_col = c_yellow;
      } else if (n <= 0) {
        note = "You can't afford that.";
        note_col = c_yellow;
      } else {
        n = amount_popup("Fill your bottles", "drinks", room, n, [](int k) { return k; });
        if (n <= 0) continue;
        fill_bottles(true, n);
        cash -= n;
        note = "They fill your bottles: " + num(n) + " drink" + (n == 1 ? "" : "s") +
               " for $" + num(n) + ".";
        note_col = c_ltgreen;
      }
      continue;
    }
    if (ch >= 'a' && ch < 'a' + (int)std::min((int)stock.size(), 26)) {
      const Ware &wr = WARES[stock[ch - 'a']];
      int p = ware_price(wr, ft) * markup / 100;
      if (outfitter_left(s, wr.item, lugger) <= 0) {
        note = one_in(2) ? "\"Sold the last of it. Try us after the next delivery.\"" :
                           "\"None of that at the moment.\"";
        note_col = c_yellow;
        continue;
      }
      if (cash < p) {
        note = "You can't afford that.";
        note_col = c_yellow;
        continue;
      }
      int left = outfitter_left(s, wr.item, lugger);
      std::string label = ware_label(wr.item, 60);
      int want = amount_popup("Buy " + label, "in stock", left, std::min(left, cash / std::max(1, p)),
                              [&](int k) { return k * p; }, 1);
      if (want <= 0) continue;
      int got = 0;
      while (got < want) {
        Item it(ITEM_TYPES.lookup_name(wr.item));
        it.prep_for_generation();          // water comes in its bottle
        if (got == 0 ? !player->add_item(it) : !stow_item(it)) break;
        got++;
      }
      if (got == 0) {
        note = "You've no room to carry that.";
        note_col = c_yellow;
        continue;
      }
      cash -= p * got;
      shops[s + (lugger ? SHOP_LUGGER : 0)].delta[wr.item] -= got;
      player->practice_skill(SKILL_BARTER, got + p * got / 40);
      note = "Bought " + (got > 1 ? num(got) + " x " : std::string("")) + label + " for $" +
             num(p * got) + "." + (got < want ? " You've no room for more." : "");
      note_col = c_ltgreen;
    } else if (ch >= 'A' && ch < 'A' + selling) {
      int k = sell_top + ch - 'A';
      if (inv[k].is_rotten()) {
        note = "Nobody wants that - it's rotten.";
        note_col = c_yellow;
        continue;
      }
      int p = item_value(inv[k]);
      if (p <= 0) {
        note = "That's not worth anything to them.";
        note_col = c_yellow;
        continue;
      }
      std::string n = inv[k].get_name_full();
      Item_class ic = inv[k].get_item_class();
      if (ic != ITEM_CLASS_AMMO && ic != ITEM_CLASS_FOOD) {      // it goes on her shelves
        outfitter_left(s, inv[k].get_name(), lugger);            // (restocked first, if due)
        shops[s + (lugger ? SHOP_LUGGER : 0)].delta[inv[k].get_name()] += std::max(1, inv[k].count);
      }
      inv.erase(inv.begin() + k);
      cash += p;
      player->practice_skill(SKILL_BARTER, 1 + p / 40);
      note = "Sold " + n + " for $" + num(p) + ".";
      note_col = c_ltgreen;
    }
  }
}

// A price tip for the islanders' gossip: somewhere nearby that pays well for
// something, or sells it cheap.  Empty if nothing stands out.
std::string Game::price_rumour(Point here)
{
  History &h = worldmap->history;
  for (int tries = 0; tries < 30; tries++) {
    int s = rng(0, h.settlements.size() - 1);
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE || rl_dist(here, set.pos) > 70 ||
        rl_dist(here, set.pos) < 3) {
      continue;
    }
    int c = rng(0, NUM_COMMODITIES - 1);
    int f = price_factor(s, c);
    std::string where = set.name + ", " + num(rl_dist(here, set.pos)) +
                        " leagues " + direction_to(here, set.pos);
    if (f > 135) {
      return "\"I hear " + std::string(COMMODITIES[c].name) + " fetches a "
             "fortune in " + where + ".\"";
    }
    if (f < 75) {
      return "\"They practically give " + std::string(COMMODITIES[c].name) +
             " away at " + where + ".\"";
    }
  }
  return "";
}

// Snakeskin: what water can be carried in - bottles, cans, tanks, buckets
// (a paper box or a plastic bag got filled before)
bool water_vessel(Item &c)
{
  std::string n = c.get_name();
  return n.find("bottle") != std::string::npos || n == "can" ||
         n.find("water tank") != std::string::npos || n.find("watering can") != std::string::npos ||
         n == "wooden bucket" || n == "wooden cask";
}

// Snakeskin: room for water in the bottles you carry (empty ones, or ones
// with water in them), in drinks.  fill: pour in up to `most` drinks.
int Game::fill_bottles(bool fill, int most)
{
  Item_type* water = ITEM_TYPES.lookup_name("water");
  if (!water || !player) return 0;
  int per = std::max(1, water->volume);
  int total = 0;
  for (int i = 0; i < player->inventory.size(); i++) {
    Item &c = player->inventory[i];
    if (c.get_item_class() != ITEM_CLASS_CONTAINER || !water_vessel(c)) continue;
    int have = 0;
    bool only_water = true;
    for (int k = 0; k < c.contents.size(); k++) {
      if (c.contents[k].get_name() == "water") have += c.contents[k].charges;
      else only_water = false;
    }
    if (!only_water) continue;
    int room = c.get_volume_capacity() / per - have;
    if (room <= 0) continue;
    if (fill) {
      int put = std::min(room, most - total);
      if (put <= 0) break;
      Item w(water);
      w.charges = have + put;
      c.contents.clear();
      c.contents.push_back(w);
      total += put;
    } else {
      total += room;
    }
  }
  return total;
}
