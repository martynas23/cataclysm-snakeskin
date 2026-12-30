#include "game.h"
#include "history.h"
#include "window.h"
#include "rng.h"
#include "explosion.h"
#include "damage_set.h"
#include <sstream>
#include <algorithm>

/* Snakeskin: boats, shipyards and boat guns.
 *
 * Every boat is of a class (skiff, cutter, trawler, coaster) that sets its
 * size, hull, hold, gun mounts and speed.  On top of that a shipyard sells
 * upgrade levels - hull plating, engine work, hold expansion - and guns for
 * the mounts: a machine gun (bursts that tear limbs) and a deck cannon (slow,
 * explosive, knocks down walls).  You can buy a whole new boat; the old one is
 * traded in for half its class price plus half of what you put into it, and
 * your guns move across if the new boat has the mounts.
 * Machinists' harbors do engine work no other yard can, tune the engine to burn
 * less, and fit motors cheaply (Game::engine_pct).
 * Bandit lairs run a black market: guns and ammo only, at a markup.
 *
 * Firing (v): pick a gun if you have both, then a target.
 */

const Boat_class BOAT_CLASSES[] = {
// name       hull hold mounts len move  price  tank burn  description
  { "skiff",    60,   6,  1,    3,  50,     0,   35,  20,
    "small open boat - cheap, nimble, fragile" },
  { "cutter",   90,   8,  2,    5,  38,  2200,   60,  30,
    "narrow, fast patrol boat built for chasing" },
  { "trawler", 130,  14,  2,    5,  55,  1600,   90,  36,
    "sturdy fishing boat with a deep hold" },
  { "coaster", 220,  26,  3,    7,  64,  4200,  160,  56,
    "slow freighter - huge hold, thick hull" },
  { "raft",     25,   2,  0,    3,  95,     0,    0,   0,      // BOAT_RAFT: built, not bought
    "lashed logs - slow, wet, gets you off the island" }
};

int boat_price(int cls)
{
  if (cls == 0) return 350;              // a used skiff
  return BOAT_CLASSES[cls].price;
}
const int NUM_BOAT_CLASSES = 4;

const int MAX_PLATING = 3, MAX_ENGINE = 2, WORKS_ENGINE = 4, MAX_TUNING = 3, MAX_HOLD = 2;
const int MG_PRICE = 400, CANNON_PRICE = 650;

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

const char* PLATING_NAMES[] = { "riveted plate", "double plating",
                                "armoured belt" };
const char* ENGINE_NAMES[]  = { "engine overhaul", "salvaged diesel", "rebuilt marine diesel",
                                "twin turbo diesel" };
const int ENGINE_PRICES[] = { 200, 400, 700, 1100 };
const char* TUNING_NAMES[]  = { "injectors cleaned and set", "fuel pump rebuilt", "balanced crankshaft" };
const char* HOLD_NAMES[]    = { "hold expansion", "cargo deck" };

} // namespace

void Boat::recompute()
{
  const Boat_class &c = BOAT_CLASSES[cls];
// Snakeskin: the deck (workshop.cpp, helm.cpp): one slot per hull tile, the
// wheel amidships.  A deck laid out for another hull (an older save, a
// class change) is re-laid: parts keep their order, the wheel goes in, and
// what doesn't fit is dropped (the shipyard refunds it - see fit_deck).
  std::vector<Point> slots = deck_slots(cls);
  int cells = slots.size(), helm = helm_slot(cls);
  bool fresh = deck.empty();
  if (deck.size() != cells || (helm >= 0 && deck[helm] != "helm")) {
    std::vector<std::string> parts;
    for (int i = 0; i < deck.size(); i++) {
      if (!deck[i].empty() && deck[i] != "helm") parts.push_back(deck[i]);
    }
    deck.assign(cells, "");
    if (helm >= 0) deck[helm] = "helm";
    int k = 0;
    for (int i = 0; i < cells && k < parts.size(); i++) {
      if (deck[i].empty()) deck[i] = parts[k++];
    }
  }
  for (int i = 0; fresh && i < cells && (guns_mg > 0 || guns_cannon > 0); i++) {
    if (!deck[i].empty()) continue;
    if (guns_mg > 0) { deck[i] = "mg"; guns_mg--; }
    else { deck[i] = "cannon"; guns_cannon--; }
  }
  int lockers = 0, plates = 0, motors = 0;
  guns_mg = guns_cannon = 0;
  for (int i = 0; i < deck.size(); i++) {
    if (deck[i] == "locker") lockers++;
    if (deck[i] == "plate") plates++;
    if (deck[i] == "motor") motors++;
    if (deck[i] == "mg") guns_mg++;
    if (deck[i] == "cannon") guns_cannon++;
  }
  int damage = hull_max - hull;
  hull_max  = c.hull * (100 + 20 * plating) / 100 + 12 * plates;
  hull      = std::max(1, hull_max - std::max(0, damage));
  hold_max  = c.hold + (c.hold / 2) * hold_level + 2 * lockers;
  move_cost = std::max(engine > MAX_ENGINE ? 17 : 20, c.move_cost - 7 * engine - 10 * motors);
  fuel_max  = c.tank * 1000;
  fuel      = std::max(0, std::min(fuel, fuel_max));
  length    = c.length;
  mounts    = c.mounts;
}

std::string Boat::class_name()
{
  return BOAT_CLASSES[cls].name;
}

int Boat::speed_rating()
{
  return 5000 / std::max(10, move_cost);   // 100 = the Gull as you start
}

// ---------------------------------------------------------------------------

// Snakeskin: what a harbor's yard can manage goes by how many hands it has.
// 0: a slip and a shed - skiffs and small jobs.  1: trawlers, engines, a machine
// gun.  2: the few big yards: cutters, coasters, deck cannon.  A lair only deals
// in guns: 2 has cannon.  The navy's harbors do more with fewer people, and the
// biggest town afloat always has a big yard.
int Game::yard_level(int s)
{
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size()) return 0;
  Faction_type ft = h.factions[h.settlements[s].faction].type;
  int pop = h.settlements[s].population;
  if (ft == FACTION_BANDITS) return pop >= 55 ? 2 : 1;
  int most = 0;
  for (int i = 0; i < h.settlements.size(); i++) {
    if (h.settlements[i].state != SETTLEMENT_ALIVE ||
        h.factions[h.settlements[i].faction].type == FACTION_BANDITS) continue;
    most = std::max(most, h.settlements[i].population);
  }
  if (pop >= most) return 2;
  if (ft == FACTION_MILITARY) pop = pop * 5 / 4;
  return pop >= 400 ? 2 : pop >= 140 ? 1 : 0;
}

// The machinists do engines for less than anyone, and at half the usual price for
// one of their own who has built the great engine (story.cpp)
int Game::engine_pct(int s)
{
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size()) return 0;
  int f = h.settlements[s].faction;
  if (h.factions[f].type != FACTION_MACHINISTS) return 0;
  return f == home_faction && story_chapter > 5 ? 50 : 70;
}

static const int BOAT_YARD[] = { 0, 2, 1, 2 };           // skiff, cutter, trawler, coaster
static const char* TOO_BIG = "\"Not here. You'd want a bigger harbor for that.\"";

// No boat at all: the yard will sell you one outright
void Game::buy_boat_menu(int s, int price_pct)
{
  extern int TERM_COLS, TERM_ROWS;
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  History &h = worldmap->history;
  std::string note;
  nc_color note_col = c_yellow;
  const int level = yard_level(s);
  while (true) {
    w.clear();
    put(w, 1, 0, c_ltblue, "SHIPYARD - " + h.settlements[s].name);
    put(w, 1, 1, c_ltgray, "\"No boat? We'll find you one.\"");
    put(w, 1, 3, c_yellow, "Cash $" + num(cash) +
        (price_pct != 100 ? "    (prices " + std::string(price_pct < 100 ?
         "discounted " : "marked up ") + num(abs(price_pct - 100)) + "%)" : ""));
    put(w, 1, 5, c_white, "BOATS FOR SALE");
    int y = 6;
    for (int k = 0; k < NUM_BOAT_CLASSES; k++) {
      const Boat_class &nc = BOAT_CLASSES[k];
      int price = boat_price(k) * price_pct / 100;
      bool here = level >= BOAT_YARD[k];
      put(w, 3, y, here ? c_ltgray : c_dkgray, num(k + 1) + ") " + (k == 0 ? "used " : "") + nc.name +
          ": hull " + num(nc.hull) + ", hold " + num(nc.hold) + ", " + num(nc.mounts) +
          (nc.mounts == 1 ? " mount" : " mounts") + ", speed " + num(5000 / nc.move_cost));
      put(w, 60, y, !here || price > cash ? c_dkgray : c_green, here ? "$" + num(price) : "not here");
      w.putstr_n(70, y++, c_dkgray, c_black, TERM_COLS - 71, "%s", nc.desc);
    }
    if (!note.empty()) put(w, 1, y + 1, note_col, note);
    put(w, 1, TERM_ROWS - 1, c_dkgray, "number: buy   Esc: back");
    w.refresh();
    long ch = input();
    note = "";
    if (ch == KEY_ESC || ch == 'q') return;
    if (ch < '1' || ch >= '1' + NUM_BOAT_CLASSES) continue;
    int k = ch - '1';
    int price = boat_price(k) * price_pct / 100;
    if (level < BOAT_YARD[k]) {
      note = TOO_BIG;
      continue;
    }
    if (cash < price) {
      note = "You can't afford a " + std::string(BOAT_CLASSES[k].name) + ".";
      continue;
    }
    if (!query_yn("Buy the %s%s for $%d?", k == 0 ? "used " : "",
                  BOAT_CLASSES[k].name, price)) {
      continue;
    }
    Boat nb;
    nb.cls = k;
    nb.name = (k == 0) ? "Gull" : "Tern";
    nb.recompute();
    nb.hull = nb.hull_max;
    nb.fuel = nb.fuel_max;
    nb.invested = 0;
    Boat old = boat;
    boat = nb;
    if (!place_boat_near_player()) {
      boat = old;
      note = "\"There's no water here to put her in.\"";
      continue;
    }
    cash -= price;
    boards.clear();                        // job boards redo what she can reach
    add_msg("<c=ltgreen>You buy the %s, a %s, for $%d. She's moored just offshore.<c=/>",
            boat.name.c_str(), BOAT_CLASSES[k].name, price);
    return;
  }
}

void Game::shipyard_menu(int s, bool black_market, int price_pct)
{
  extern int TERM_COLS, TERM_ROWS;
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  std::string note;
  nc_color note_col = c_ltgray;
  History &h = worldmap->history;
  const int level = yard_level(s);
  const int works = black_market ? 0 : engine_pct(s);
  const int top_engine = works ? WORKS_ENGINE : MAX_ENGINE;

  while (true) {
    const Boat_class &bc = BOAT_CLASSES[boat.cls];
// What this yard is up to: each level of the work, and the guns
    const bool can_plate = boat.plating < 1 + level, can_engine = boat.engine < top_engine &&
                 (works ? boat.engine < WORKS_ENGINE - 1 || level >= 1 : level >= 1 + boat.engine),
               can_hold = boat.hold_level < 1 + level, can_mg = level >= 1, can_cannon = level >= 2;
    int mult = 100 + 60 * boat_rank(boat.cls);    // bigger boats cost more to work on
    int cost_plate  = 120 * (boat.plating + 1) * mult / 100 * price_pct / 100;
    int cost_engine = boat.engine >= WORKS_ENGINE ? 0 :
                      ENGINE_PRICES[boat.engine] * mult / 100 * price_pct / 100 * (works ? works : 100) / 100;
    int cost_tuning = 45 * (boat.tuning + 1) * mult / 100 * price_pct / 100 * works / 70;
    int cost_hold   = 150 * (boat.hold_level + 1) * mult / 100 * price_pct / 100;
    int cost_mg     = MG_PRICE * price_pct / 100;
    int cost_cannon = CANNON_PRICE * price_pct / 100;
    int cost_rounds = 40 * price_pct / 100;     // 50 rounds
    int cost_shells = 60 * price_pct / 100;     // 5 shells
// The hull and upgrades; guns move to the new boat if they fit, and only
// the ones that don't are bought back (at half price)
    int trade_in    = (bc.price + boat.invested) / 2;

    w.clear();
    put(w, 1, 0, c_ltblue, black_market ? "BLACK MARKET - " +
        h.settlements[s].name : "SHIPYARD - " + h.settlements[s].name);
    put(w, 1, 1, c_white, "The " + boat.name + ", a " + boat.class_name() +
        ": hull " + num(boat.hull) + "/" + num(boat.hull_max) + ", hold " +
        num(boat.hold_max) + ", speed " + num(boat.speed_rating()) +
        ", length " + num(boat.length));
    std::string guns = "Mounts " + num(boat.mounts_used()) + "/" +
                       num(boat.mounts) + ":";
    if (boat.guns_mg) guns += " machine gun x" + num(boat.guns_mg) + " (" +
                              num(boat.mg_ammo) + " rounds)";
    if (boat.guns_cannon) guns += " deck cannon x" + num(boat.guns_cannon) +
                                  " (" + num(boat.shells) + " shells)";
    if (boat.mounts_used() == 0) guns += " empty";
    put(w, 1, 2, c_ltgray, guns);
    put(w, 1, 3, c_yellow, "Cash $" + num(cash) +
        (price_pct != 100 ? "    (prices " + std::string(price_pct < 100 ?
         "discounted " : "marked up ") + num(abs(price_pct - 100)) + "%)" : ""));

    int y = 5;
    bool free_mount = boat.mounts_used() < boat.mounts;
    bool raft = (boat.cls == BOAT_RAFT);
    if (raft && !black_market) {
      put(w, 1, y++, c_white, "WORK ON YOUR BOAT");
      put(w, 3, y++, c_dkgray, "\"Nothing we can do with logs and rope. Trade her in.\"");
    } else if (!black_market) {
      put(w, 1, y++, c_white, "WORK ON YOUR BOAT");
      if (boat.plating < MAX_PLATING) {
        put(w, 3, y++, can_plate ? c_ltgray : c_dkgray, std::string("a) ") +
            PLATING_NAMES[boat.plating] + " (+" + num(bc.hull / 5) +
            " hull)  " + (can_plate ? "$" + num(cost_plate) : "not here"));
      } else {
        put(w, 3, y++, c_dkgray, "a) hull plating: fully armoured");
      }
      if (boat.engine < top_engine) {
        put(w, 3, y++, can_engine ? c_ltgray : c_dkgray, std::string("b) ") +
            ENGINE_NAMES[boat.engine] + " (faster)  " +
            (can_engine ? "$" + num(cost_engine) : "not here"));
      } else {
        put(w, 3, y++, c_dkgray, boat.engine >= WORKS_ENGINE ? "b) engine: as fast as she'll go" :
            "b) engine: as good as this yard can make it");
      }
      if (works) {
        put(w, 3, y++, boat.tuning < MAX_TUNING ? c_ltgray : c_dkgray, boat.tuning < MAX_TUNING ?
            std::string("t) ") + TUNING_NAMES[boat.tuning] + " (burns less diesel)  $" + num(cost_tuning) :
            "t) tuning: she sips it");
      }
      if (boat.hold_level < MAX_HOLD) {
        put(w, 3, y++, can_hold ? c_ltgray : c_dkgray, std::string("c) ") +
            HOLD_NAMES[boat.hold_level] + " (+" + num(bc.hold / 2) +
            " crates)  " + (can_hold ? "$" + num(cost_hold) : "not here"));
      } else {
        put(w, 3, y++, c_dkgray, "c) hold: no more room");
      }
    }
    put(w, 1, y++, c_white, "GUNS AND AMMO");
    put(w, 3, y++, free_mount && can_mg ? c_ltgray : c_dkgray,
        "d) mount a machine gun - bursts, tears limbs  " + (can_mg ? "$" + num(cost_mg) : "not here"));
    put(w, 3, y++, free_mount && can_cannon ? c_ltgray : c_dkgray,
        "e) mount a deck cannon - explosive, breaks walls  " +
        (can_cannon ? "$" + num(cost_cannon) : "not here"));
    put(w, 3, y++, boat.guns_mg && can_mg ? c_ltgray : c_dkgray,
        "f) 50 machine gun rounds  " + (can_mg ? "$" + num(cost_rounds) : "not here"));
    put(w, 3, y++, boat.guns_cannon && can_cannon ? c_ltgray : c_dkgray,
        "g) 5 cannon shells  " + (can_cannon ? "$" + num(cost_shells) : "not here"));
    if (!black_market) {
      put(w, 3, y++, c_ltgray, "h) rename your boat");
      put(w, 3, y++, c_ltgray, "p) fit out the deck: lockers, plating, motors, "
          "nets, bunks...");
      y++;
      put(w, 1, y++, c_white, "NEW BOATS  (your " + boat.class_name() +
          " trades in for $" + num(trade_in) + ")");
      for (int k = 0; k < NUM_BOAT_CLASSES; k++) {
        if (k == boat.cls) {
          continue;
        }
        const Boat_class &nc = BOAT_CLASSES[k];
        int price = boat_price(k) * price_pct / 100;
        bool here = level >= BOAT_YARD[k];
        put(w, 3, y, here ? c_ltgray : c_dkgray, num(k + 1) + ") " + nc.name + ": hull " +
            num(nc.hull) + ", hold " + num(nc.hold) + ", " + num(nc.mounts) +
            (nc.mounts == 1 ? " mount" : " mounts") + ", speed " +
            num(5000 / nc.move_cost));
        put(w, 56, y, !here || price - trade_in > cash ? c_dkgray : c_green, !here ? "not here" :
            "$" + num(price) + " (net " + (price - trade_in < 0 ? "+$" : "$") +
            num(abs(price - trade_in)) +
            ")");
// Snakeskin: the description on the same row (two rows a boat ran into the
// message line)
        put(w, 76, y++, c_dkgray, std::string(nc.desc).substr(0, 43));
      }
    }
    if (!note.empty()) {
      put(w, 1, 23, note_col, note + std::string(std::max(0, 110 - (int)note.size()), ' '));
    }
    put(w, 1, 24, c_dkgray, "letter/number: buy   Esc: back");
    w.refresh();

    long ch = input();
    note = "";
    note_col = c_yellow;
    if (ch == KEY_ESC || ch == 'q') {
      return;
    }
    int spend = -1;
    std::string what;
    bool work = !black_market && !raft;
    if ((work && ((ch == 'a' && boat.plating < MAX_PLATING && !can_plate) ||
                  (ch == 'b' && boat.engine < top_engine && !can_engine) ||
                  (ch == 'c' && boat.hold_level < MAX_HOLD && !can_hold))) ||
        ((ch == 'd' || ch == 'f') && !can_mg) || ((ch == 'e' || ch == 'g') && !can_cannon) ||
        (!black_market && ch >= '1' && ch < '1' + NUM_BOAT_CLASSES && ch - '1' != boat.cls &&
         level < BOAT_YARD[ch - '1'])) {
      note = black_market ? "\"Haven't got one. Ask a bigger crew.\"" : TOO_BIG;
      continue;
    }
    if (!black_market && !raft && ch == 'a' && boat.plating < MAX_PLATING) {
      if (cash >= cost_plate) {
        what = PLATING_NAMES[boat.plating];
        spend = cost_plate;
        boat.plating++;
        boat.invested += cost_plate;
      }
    } else if (work && ch == 'b' && boat.engine >= top_engine && boat.engine < WORKS_ENGINE) {
      bool any = false;
      for (int i = 0; i < h.settlements.size() && !any; i++) {
        any = h.settlements[i].state == SETTLEMENT_ALIVE && engine_pct(i) > 0;
      }
      note = any ? "\"That's as far as I can take her. You'd want machinists.\"" :
                   "\"That's as far as anyone can take her.\"";
      continue;
    } else if (work && works && ch == 't' && boat.tuning < MAX_TUNING) {
      if (cash >= cost_tuning) {
        what = TUNING_NAMES[boat.tuning];
        spend = cost_tuning;
        boat.tuning++;
        boat.invested += cost_tuning;
      }
    } else if (!black_market && !raft && ch == 'b' && boat.engine < top_engine) {
      if (cash >= cost_engine) {
        what = ENGINE_NAMES[boat.engine];
        spend = cost_engine;
        boat.engine++;
        boat.invested += cost_engine;
      }
    } else if (!black_market && !raft && ch == 'c' && boat.hold_level < MAX_HOLD) {
      if (cash >= cost_hold) {
        what = HOLD_NAMES[boat.hold_level];
        spend = cost_hold;
        boat.hold_level++;
        boat.invested += cost_hold;
      }
    } else if ((ch == 'd' || ch == 'e') && !free_mount) {
      note = "Every mount on the " + boat.name + " is taken. A bigger boat "
             "has more.";
      continue;
    } else if (ch == 'd' || ch == 'e') {
      int cost = (ch == 'd') ? cost_mg : cost_cannon;
      int free_sq = -1;
      for (int i = boat.deck.size() - 1; i >= 0 && free_sq == -1; i--) {
        if (boat.deck[i].empty()) free_sq = i;      // from the bow back
      }
      if (free_sq == -1) {
        note = "No free space for a gun. Clear a square (p).";
        continue;
      }
      if (cash >= cost) {
        what = (ch == 'd') ? "a machine gun, with 50 rounds" :
                             "a deck cannon, with 5 shells";
        spend = cost;
        boat.deck[free_sq] = (ch == 'd') ? "mg" : "cannon";
        if (ch == 'd') boat.mg_ammo += 50;
        else boat.shells += 5;
      }
    } else if (!black_market && ch == 'p') {
      boat_editor(true, price_pct, level, works > 0);
      continue;
    } else if (ch == 'f' && boat.guns_mg) {
      if (cash >= cost_rounds) {
        what = "50 rounds";
        spend = cost_rounds;
        boat.mg_ammo += 50;
      }
    } else if (ch == 'g' && boat.guns_cannon) {
      if (cash >= cost_shells) {
        what = "5 shells";
        spend = cost_shells;
        boat.shells += 5;
      }
    } else if (!black_market && ch == 'h') {
      std::string n = string_input_popup("What will you call her?");
      if (!n.empty()) {
        boat.name = n.substr(0, 20);
        note = "She's the " + boat.name + " now.";
        note_col = c_ltgreen;
      }
      continue;
    } else if (!black_market && ch >= '1' && ch < '1' + NUM_BOAT_CLASSES &&
               ch - '1' != boat.cls) {
      int k = ch - '1';
      const Boat_class &nc = BOAT_CLASSES[k];
      int net = boat_price(k) * price_pct / 100 - trade_in;
      if (cash < net) {
        note = "You can't afford a " + std::string(nc.name) + ", even with "
               "the trade-in.";
        continue;
      }
      if (hold_used() > nc.hold) {
        note = "Your cargo won't fit in a " + std::string(nc.name) + "'s hold.";
        continue;
      }
      if (net >= 0 && !query_yn("Trade in the %s for a %s, paying $%d?",
                                boat.name.c_str(), nc.name, net)) {
        continue;
      }
      if (net < 0 && !query_yn("Trade in the %s for a %s? The yard pays you "
                               "$%d on top.", boat.name.c_str(), nc.name,
                               -net)) {
        continue;
      }
      cash -= net;            // negative: you're paid the difference
// Guns move across if they fit; the rest are sold with the old boat
// Deck parts move across where they fit; the rest are sold (half price)
      int old_cls = boat.cls;
      std::vector<std::string> old_deck = boat.deck;
      boat.cls = k;
      boat.recompute();
      if (!relocate_boat()) {              // nowhere in this harbor she fits
        boat.cls = old_cls;
        boat.deck = old_deck;
        boat.recompute();
        cash += net;
        note = "There's no berth in this harbor a " + std::string(nc.name) +
               " would fit. Try a bigger harbor.";
        continue;
      }
      boat.plating = boat.engine = boat.hold_level = boat.tuning = 0;
      boat.invested = 0;
      int sold = fit_deck(old_deck);
      cash += sold;
      boat.hull_max = boat.hull = 1;   // recompute() gives a fresh hull
      boat.recompute();
      boat.hull = boat.hull_max;
      boat.fuel = boat.fuel_max;
      note = "The " + boat.name + " is a " + std::string(nc.name) + " now." +
             (sold ? " Parts that wouldn't fit went with the old boat (+$" +
                     num(sold) + ")." : "");
      note_col = c_ltgreen;
      add_msg("<c=ltgreen>You buy a %s and christen her the %s.<c=/>",
              nc.name, boat.name.c_str());
      player->check_mission(MISSION_OUTFIT, "boat");
      continue;
    } else {
      continue;
    }
    if (spend < 0) {
      note = "You can't afford that.";
      continue;
    }
    cash -= spend;
    boat.recompute();
    player->check_mission(MISSION_OUTFIT, "boat");
    note = "Done: " + what + " for $" + num(spend) + ".";
    note_col = c_ltgreen;
  }
}

// ---------------------------------------------------------------------------
// Boat guns

void Game::fire_boat_guns()
{
  if (!aboard) {
    add_msg("You need to be aboard the %s to use her guns.", boat.name.c_str());
    return;
  }
  if (boat.mounts_used() == 0) {
    add_msg("The %s has no guns. Shipyards mount them.", boat.name.c_str());
    return;
  }
  bool use_cannon = (boat.guns_cannon > 0 && boat.guns_mg == 0);
  if (boat.guns_cannon > 0 && boat.guns_mg > 0) {
    long ch = popup_getkey("Fire which gun?  (m) machine gun, %d rounds   "
                           "(c) cannon, %d shells", boat.mg_ammo, boat.shells);
    if (ch == 'c' || ch == 'C') {
      use_cannon = true;
    } else if (ch != 'm' && ch != 'M') {
      add_msg("Never mind.");
      return;
    }
  }

  if (!use_cannon) {
    if (boat.mg_ammo <= 0) {
      add_msg("The machine gun's ammo box is empty.");
      return;
    }
    Tripoint target = aim_boat_gun(18, "machine gun");
    if (target.x == -1) {
      add_msg("Never mind.");
      return;
    }
    Ranged_attack att;
    att.verb_second = "rake";
    att.verb_third = "rakes";
    att.range = 18;
    att.rounds = std::min(boat.mg_ammo, 5 * boat.guns_mg);
    att.speed = 100;
    att.variance = Dice(3, 10, 0);
    att.damage[DAMAGE_PIERCE] = 14;
    boat.mg_ammo -= att.rounds;
    Entity* ent = entities.entity_at(target);
    if (ent) {
      last_target = ent->uid;
    }
    add_msg("The machine gun hammers out a burst.");
    make_sound("a machine gun's chatter", 40, player->pos);
    launch_projectile(player, Item(), att, gun_tile("mg"), target);
    player->use_ap(100);
    return;
  }

// Cannon
  if (boat.shells <= 0) {
    add_msg("You're out of cannon shells.");
    return;
  }
  if (time.get_turn() < boat.cannon_ready) {
    add_msg("The cannon's still being reloaded.");
    return;
  }
  Tripoint target = aim_boat_gun(20, "cannon");
  if (target.x == -1) {
    add_msg("Never mind.");
    return;
  }
// Long shots scatter a little
  Tripoint muzzle = gun_tile("cannon");
  int range = rl_dist(muzzle, target);
  if (range > 8 && rng(1, 100) <= 35) {
    target.x += rng(-1, 1);
    target.y += rng(-1, 1);
  }
// The shell bursts on the first thing in its path: a wall, a boat, a body
  std::vector<Tripoint> path = line_to(muzzle, target);
  Tripoint impact = target;
  for (int i = 0; i < path.size(); i++) {
    Tripoint p = path[i];
    if (entities.entity_at(p) ||
        (map->move_cost(p) == 0 && !map->has_flag(TF_WATER, p))) {
      impact = p;
      break;
    }
  }
  boat.shells--;
  boat.cannon_ready = time.get_turn() + 3;
  add_msg("<c=yellow>BOOM! The deck cannon kicks back and a shell screams "
          "away.<c=/>");
  make_sound("a cannon's roar", 60, player->pos);
  Explosion expl;
  expl.radius = Dice(1, 2, 0);
  expl.force = Dice(6, 10, 40);           // ~73 at the centre: walls go
  expl.shrapnel_count = Dice(1, 4, 0);
  expl.shrapnel_damage = Dice(2, 6, 4);
  expl.field_name = "smoke";
  expl.field_chance = 40;
  expl.field_duration = Dice(3, 10, 10);
  expl.reason = "your cannon";
// The shell itself smashes whatever it strikes - two shells bring down a
// wooden wall - before the blast spreads.
  if (map->move_cost(impact) == 0 && !map->has_flag(TF_WATER, impact)) {
    Damage_set direct;
    direct.set_damage(DAMAGE_BASH, 220);
    map->damage(impact, direct);
  }
  expl.explode(impact);
  player->use_ap(150);
}

// Aiming a boat gun: a cursor that starts on the nearest thing you can see,
// moved with direction keys; Enter (or v again) fires, Esc cancels.  Unlike
// the hand-weapon target selector it will happily aim at a wall.
Tripoint Game::aim_boat_gun(int range, std::string gun)
{
  Tripoint t = player->pos;
  Entity* nearest = entities.closest_seen_by(player, range);
  if (nearest) {
    t = nearest->pos;
  }
  add_msg("<c=yellow>Aim the %s: direction keys to move, Enter or v to fire, "
          "Esc to cancel.<c=/>", gun.c_str());
  while (true) {
    draw_all();
    std::vector<Tripoint> path = line_to(player->pos, t);
    for (int i = 0; i + 1 < path.size(); i++) {
      if (map->has_flag(TF_WATER, path[i]) && !entities.entity_at(path[i])) {
        put_map_glyph(path[i], glyph('.', c_yellow, c_black));
      }
    }
    if (t != player->pos) {
      put_map_glyph(t, glyph('X', c_ltred, c_black));
    }
    refresh_map_view();
    long ch = input();
    if (ch == KEY_ESC || ch == 'q' || ch == 'Q') {
      return Tripoint(-1, -1, -1);
    }
    if ((ch == '\n' || ch == 'v' || ch == 'f') && t != player->pos) {
      return t;
    }
    Point d = input_direction(ch);
    if (d.x == -2) {
      continue;
    }
    Tripoint n(t.x + d.x, t.y + d.y, t.z);
    if (rl_dist(player->pos, n) <= range) {
      t = n;
    }
  }
}

// The boat is drawn over every tile of her footprint (boat_shape.cpp).
void Game::draw_boat_hull(Tripoint b)
{
  long bow = '>';
  if      (boat.headx ==  0 && boat.heady == -1) bow = '^';
  else if (boat.headx ==  0 && boat.heady ==  1) bow = 'v';
  else if (boat.headx == -1 && boat.heady ==  0) bow = '<';
  else if (boat.headx ==  1 && boat.heady == -1) bow = '/';
  else if (boat.headx == -1 && boat.heady ==  1) bow = '/';
  else if (boat.headx == -1 && boat.heady == -1) bow = '\\';
  else if (boat.headx ==  1 && boat.heady ==  1) bow = '\\';
  long side = (boat.headx != 0 && boat.heady == 0) ? '=' :
              (boat.headx == 0 ? 'H' : '#');
  nc_color col = (boat.guns_mg || boat.guns_cannon) ? c_ltgray : c_brown;
// Snakeskin: every tile of the footprint; the bow row gets the bow glyph
  std::vector<Tripoint> t = boat_footprint(b, boat.headx, boat.heady);
  int best_u = -9999;
  for (int i = 0; i < t.size(); i++) {
    int u = (t[i].x - b.x) * boat.headx + (t[i].y - b.y) * boat.heady;
    if (u > best_u) best_u = u;
  }
  for (int i = 0; i < t.size(); i++) {
    Tripoint p = t[i];
    if (p == b || entities.entity_at(p) || map->furniture_at(p)) {
      continue;
    }
    int u = (p.x - b.x) * boat.headx + (p.y - b.y) * boat.heady;
    put_map_glyph(p, glyph(u == best_u ? bow : side, col, c_black));
  }
}
