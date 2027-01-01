#include "game.h"
int quest_item_count(Player* p, const std::string &name);  // quests.cpp
#include "history.h"
#include "window.h"
#include "rng.h"
#include <sstream>
#include <algorithm>
#include <math.h>

/* Snakeskin: harbors, cargo contracts and faction standing.
 *
 * Every living settlement has a harbor (a "port" world tile on its coast).
 * At a harbor (press P, or examine the job board) you can:
 *  - take contracts off the job board: carry N crates of something to another
 *    settlement by a deadline, for pay on delivery;
 *  - deliver cargo bound for this harbor;
 *  - sell cargo from your hold - which is theft if it was a contract.
 * Theft (selling contract cargo, or simply missing the deadline) costs you a
 * lot of standing with the faction that hired you, some with its allies, and
 * wins you a little with its enemies.  Bad standing closes job boards, then
 * whole harbors.  Bandit lairs give no work but fence anything, no questions.
 */

namespace {

struct Cargo_kind
{
  const char* name;
  int value;     // per crate
};

const Cargo_kind SETTLER_CARGO[] = {
  { "food", 40 }, { "medical supplies", 120 }, { "seed stock", 60 },
  { "tools", 70 }, { "fresh water", 30 }
};
const Cargo_kind MILITARY_CARGO[] = {
  { "ammunition", 150 }, { "rifles", 200 }, { "fuel", 80 },
  { "medical supplies", 120 }
};
const Cargo_kind FAITH_CARGO[] = {
  { "food", 40 }, { "medical supplies", 120 }, { "lamp oil", 50 },
  { "blankets", 35 }
};
const Cargo_kind NOMAD_CARGO[] = {
  { "salt fish", 35 }, { "rope and canvas", 50 }, { "salvage", 60 },
  { "fresh water", 30 }
};
const Cargo_kind MEDIC_CARGO[] = {
  { "medical supplies", 120 }, { "blankets", 35 }, { "fresh water", 30 },
  { "food", 40 }
};
const Cargo_kind MACHINIST_CARGO[] = {
  { "tools", 70 }, { "salvage", 60 }, { "fuel", 80 }, { "engine parts", 110 },
  { "engine parts", 110 }
};
const Cargo_kind TRADER_CARGO[] = {
  { "salvage", 60 }, { "fuel", 80 }, { "tools", 70 }, { "liquor", 90 },
  { "ammunition", 150 }
};

#define COUNT(arr) (int)(sizeof(arr) / sizeof(arr[0]))

const int DEBT_GRACE = DAYS(3);   // how long a late load stays a debt, not a theft

Cargo_kind pick_cargo(Faction_type type)
{
  switch (type) {
    case FACTION_MILITARY: return MILITARY_CARGO[rng(0, COUNT(MILITARY_CARGO) - 1)];
    case FACTION_FAITH:    return FAITH_CARGO[rng(0, COUNT(FAITH_CARGO) - 1)];
    case FACTION_TRADERS:  return TRADER_CARGO[rng(0, COUNT(TRADER_CARGO) - 1)];
    case FACTION_NOMADS:   return NOMAD_CARGO[rng(0, COUNT(NOMAD_CARGO) - 1)];
    case FACTION_MEDICS:   return MEDIC_CARGO[rng(0, COUNT(MEDIC_CARGO) - 1)];
    case FACTION_MACHINISTS: return MACHINIST_CARGO[rng(0, COUNT(MACHINIST_CARGO) - 1)];
    default:               return SETTLER_CARGO[rng(0, COUNT(SETTLER_CARGO) - 1)];
  }
}

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

void put(Window &w, int x, int y, nc_color fg, const std::string &s)
{
  w.putstr_n(x, y, fg, c_black, std::max(1, w.sizex() - x - 1), "%s", s.c_str());   // Snakeskin: the window's width, not 80
}

std::string crates_of(int crates, const std::string &cargo)
{
  return num(crates) + (crates == 1 ? " crate of " : " crates of ") + cargo;
}

// Job board keys skip c, d, m, o, q, r and y, which are menu commands
const char OFFER_KEYS[] = "abefgh";

int offer_index(long ch, int count)
{
  for (int i = 0; i < count && OFFER_KEYS[i]; i++) {
    if (ch == OFFER_KEYS[i]) {
      return i;
    }
  }
  return -1;
}

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Rough sailing time: 25 tiles per world tile, about 2 tiles a turn
const int TURNS_PER_LEAGUE = 13;

} // namespace

Point Game::player_world_tile()
{
  Tripoint abs = (aboard && boat.exists) ? boat.pos : to_absolute(player->pos);
  return Point(abs.x / SUBMAP_SIZE, abs.y / SUBMAP_SIZE);
}

int Game::port_here()
{
  if (!worldmap || !player) {
    return -1;
  }
  History &h = worldmap->history;
  Point here = player_world_tile();
  int best = -1, best_d = 99;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state != SETTLEMENT_ALIVE) {
      continue;
    }
    int d = rl_dist(here, h.settlements[s].pos);
    if (d <= 1 && d < best_d) {
      best = s;
      best_d = d;
    }
  }
  return best;
}

int Game::get_standing(int faction)
{
  if (faction < 0 || !worldmap) {
    return 0;
  }
  if (faction >= standing.size()) {
    standing.resize(worldmap->history.factions.size(), 0);
  }
  return (faction < standing.size() ? standing[faction] : 0);
}

void Game::change_standing(int faction, int amount, bool spread)
{
  if (faction < 0) {
    return;
  }
  get_standing(faction);
  History &h = worldmap->history;
  standing[faction] = std::max(-100, std::min(100, standing[faction] + amount));
// Word gets around: allies share the grudge, enemies enjoy it
  if (spread && amount < 0) {
    for (int o = 0; o < h.factions.size(); o++) {
      if (o == faction || h.factions[o].ended != -1) {
        continue;
      }
      get_standing(o);
      if (h.factions[faction].allied[o]) {
        standing[o] = std::max(-100, standing[o] + amount / 3);
      } else if (h.factions[faction].war_since[o] != -1) {
        standing[o] = std::min(100, standing[o] - amount / 8);
      }
    }
  }
}

std::string Game::standing_text(int value)
{
  if (value >= 50)  return "trusted";
  if (value >= 15)  return "friendly";
  if (value > -15)  return "neutral";
  if (value > -40)  return "distrusted";
  return "hostile";
}

nc_color Game::standing_color(int value)
{
  if (value >= 50)  return c_ltgreen;
  if (value >= 15)  return c_green;
  if (value > -15)  return c_ltgray;
  if (value > -40)  return c_yellow;
  return c_ltred;
}

int Game::hold_used()
{
  int ret = 0;
  for (int i = 0; i < contracts.size(); i++) {
    ret += contracts[i].crates;
  }
  return ret;
}

std::string Game::direction_to(Point from, Point to)
{
  int dx = to.x - from.x, dy = to.y - from.y;
  if (dx == 0 && dy == 0) {
    return "here";
  }
  const char* names[8] = { "E", "SE", "S", "SW", "W", "NW", "N", "NE" };
  double ang = atan2((double)dy, (double)dx);           // y grows southward
  int oct = (int)floor(ang / (M_PI / 4) + 0.5);
  oct = ((oct % 8) + 8) % 8;
  return names[oct];
}

std::string Game::turns_text(int turns)
{
  int minutes = turns * SECONDS_IN_TURN / 60;
  if (minutes < 60) {
    return num(minutes) + "m";
  }
  return num(minutes / 60) + "h " + num(minutes % 60) + "m";
}

// Snakeskin: what a delivery pays.  You're paid for the voyage: so much a league,
// and more a league the further it is.  Extra crates, dear goods and bad waters
// add to that by a share - four crates next door never beat one across the world.
int voyage_pay(int dist, int crates, int value, int danger)
{
  static const float LOAD[] = { 1.0f, 1.0f, 1.25f, 1.45f, 1.6f };
  float rate = std::min(6.0f, 2.5f + dist / 20.0f);
  float load = LOAD[std::max(1, std::min(4, crates))];
  float goods = 0.85f + value / 400.0f;
  float risk = 1.0f + danger / 250.0f;
  return 8 + (int)(dist * rate * load * goods * risk);
}

void Game::generate_board(int s)
{
  History &h = worldmap->history;
  Port_board &b = boards[s];
  b.turn_made = time.get_turn();
  b.offers.clear();
  Hist_settlement &here = h.settlements[s];
  int fac = here.faction;
  if (h.factions[fac].type == FACTION_BANDITS) {
    return;
  }
// Anywhere this faction would ship to: not bandits, not enemies
  std::vector<int> dests;
  for (int t = 0; t < h.settlements.size(); t++) {
    Hist_settlement &d = h.settlements[t];
    if (t == s || d.state != SETTLEMENT_ALIVE ||
        h.factions[d.faction].type == FACTION_BANDITS ||
        h.factions[fac].war_since[d.faction] != -1 ||
        rl_dist(here.pos, d.pos) > (boat.exists ? 60 + boat_rank(boat.cls) * 30 : 150)) {
      continue;                          // a skiff's board keeps to 60 lg
    }
    if (boat.exists && !sea_reachable(here.pos, d.pos, 1)) {
      continue;                          // Snakeskin: past seas your boat can't take
    }
    dests.push_back(t);
  }
  if (dests.empty()) {
    return;
  }
  int n = rng(3, 5);   // at most 6 (OFFER_KEYS)
  std::vector<int> weight;
  int total = 0;
  for (int k = 0; k < dests.size(); k++) {   // nearer harbors post more work
    weight.push_back(4000 / (rl_dist(here.pos, h.settlements[dests[k]].pos) + 10));
    total += weight.back();
  }
  for (int i = 0; i < n; i++) {
    int roll = rng(1, total), t = dests.back();
    for (int k = 0; k < dests.size(); k++) {
      roll -= weight[k];
      if (roll <= 0) {
        t = dests[k];
        break;
      }
    }
    Cargo_kind kind = pick_cargo(h.factions[fac].type);
    Contract c;
    c.cargo = kind.name;
    c.lost = 0;
    c.value = kind.value;
    c.from = s;
    c.to = t;
    c.faction = fac;
    int dist = rl_dist(here.pos, h.settlements[t].pos);
// Snakeskin: a hop next door is a crate or three; a big load is for a long haul
    c.crates = dist < 10 ? rng(1, 3) : dist < 25 ? rng(1, 4) : rng(2, 4);
    if (boat.exists) c.crates = std::min(c.crates, std::max(1, boat.hold_max));
    c.pay = voyage_pay(dist, c.crates, c.value, worldmap->get_danger(h.settlements[t].pos.x,
                                                                     h.settlements[t].pos.y));
    if (h.factions[fac].type == FACTION_TRADERS) c.pay = c.pay * 5 / 4;  // they pay well
    c.deadline = 0;       // set when accepted
    c.overdue = false;
    b.offers.push_back(c);
  }
}

void Game::port_menu(int s)
{
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size()) {
    return;
  }
  extern int TERM_COLS, TERM_ROWS;
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  std::string note;
  nc_color note_col = c_ltgray;
  Row_picker pick;

  while (true) {
    Hist_settlement &set = h.settlements[s];
    Hist_faction &fac = h.factions[set.faction];
    bool lair = (fac.type == FACTION_BANDITS);
    int st = get_standing(set.faction);
    bool hostile = (!lair && st <= -40);
    bool debtor = (!lair && holds_stolen(set.faction));
    bool no_work = (!lair && (st <= -15 || debtor));
    if (!lair && (boards.count(s) == 0 ||
                  time.get_turn() - boards[s].turn_made >= HOURS(12))) {
      generate_board(s);
    }
    std::vector<Contract> &offers = boards[s].offers;

    w.clear();
    pick.begin();
    put(w, 1, 0, fac.color, set.name + (lair ? ", a bandit lair" : " harbor"));
    int dead = island_zombies(set.island);    // Snakeskin: the dead really there
    put(w, 1, 1, c_ltgray, "Held by " + fac.name + " (" +
        faction_type_name(fac.type) + "), " + num(set.population) + " people, on " +
        h.islands[set.island].name + " - " +
        (dead == 0 ? "quiet." : dead < 40 ? "troubled by the dead." :
         "half overrun."));
    if (lair) {
      put(w, 1, 2, c_ltred, "Nobody here asks where cargo came from.");
    } else {
      w.putstr_n(1, 2, c_ltgray, c_black, 20, "Your standing: ");
      put(w, 16, 2, standing_color(st), standing_text(st) + " (" +
          (st > 0 ? "+" : "") + num(st) + ")");
    }
    if (boat.exists) {
      put(w, 1, 3, c_yellow, "Cash $" + num(cash) + "    Hold " +
          num(hold_used()) + "/" + num(boat.hold_max) + " crates    Hull " +
          num(boat.hull) + "/" + num(boat.hull_max) +
          (boat.fuel_max > 0 ? "    Diesel " + num((boat.fuel + 999) / 1000) + "/" +
                               num(boat.fuel_max / 1000) + " L" : ""));
    } else {
      put(w, 1, 3, c_yellow, "Cash $" + num(cash) + "    No boat yet");
    }
    int repair_cost = (lair ? 5 : fac.type == FACTION_NOMADS ? 2 : 3);
    if (player->skills.get_level(SKILL_MECHANICS) >= 3) {
      repair_cost--;            // you do half the work yourself
    }

    int y = 5;
    if (hostile) {
      put(w, 1, y++, c_ltred, "The harbor guards raise their rifles as you "
          "come in.");
      put(w, 1, y++, c_ltred, grudge_text(set.faction, 1) + " at " +
          set.name + ".");
      if (home_kind() == FACTION_BANDITS && boat.exists) {
        y++;
        put(w, 1, y++, c_yellow, "x) demand tribute");
      }
    } else {
      if (!lair && !boat.exists) {
        put(w, 1, y++, c_white, "JOB BOARD");
        put(w, 3, y++, c_dkgray, "Cargo work needs a boat.");
        put(w, 3, y++, c_dkgray, "The islanders (c) may have work for you.");
        y++;
      } else if (!lair) {
        put(w, 1, y++, c_white, "JOB BOARD");
        if (debtor) {
          put(w, 3, y++, c_yellow, "\"No work for you till our cargo's "
              "delivered or paid for.\"");
        } else if (no_work) {
          put(w, 3, y++, c_yellow, "The harbor master won't give work to "
              "someone with your reputation.");
        } else if (offers.empty()) {
          put(w, 3, y++, c_dkgray, "Nothing posted. Try again tomorrow.");
        }
        for (int i = 0; !no_work && i < offers.size(); i++) {
          Contract &c = offers[i];
          Hist_settlement &d = h.settlements[c.to];
          int dist = rl_dist(set.pos, d.pos);
          int time_allowed = dist * TURNS_PER_LEAGUE * 2 + HOURS(1);
          std::string line = std::string(1, OFFER_KEYS[i]) + ") " +
            crates_of(c.crates, c.cargo) + " to " + d.name + " (" +
            h.islands[d.island].name + ")";
          w.putstr_n(3, y, c_ltgray, c_black, 70, "%s", line.c_str());
          pick.add(3, y, 70, OFFER_KEYS[i], line);
          put(w, 75, y, c_ltgray, num(dist) + " lg " +
              direction_to(set.pos, d.pos));
          put(w, 87, y++, c_green, "$" + num(c.pay) + ", " +
              turns_text(time_allowed));
        }
        y++;
      }
      if (boat.exists) put(w, 1, y++, c_white, "YOUR HOLD");
      if (contracts.empty() && boat.exists) {
        put(w, 3, y++, c_dkgray, "Empty.");
      }
      for (int i = 0; i < contracts.size() && y < 21; i++) {
        Contract &c = contracts[i];
        std::string line = num(i + 1) + ") " + crates_of(c.crates, c.cargo);
        nc_color col = c_ltgray;
        if (c.faction < 0) {
          put(w, 3, y++, c_ltgray, line + ", your own goods");
          continue;
        }
        Hist_settlement &d = h.settlements[c.to];
        line += " for " + d.name;
        if (c.lost > 0) {
          line += " (" + num(c.lost) + " lost)";
        }
        if (c.to == s && c.crates > 0) {
          col = c_ltgreen;                       // Enter delivers it
        } else if (c.thief) {
          line += "  - overdue, now stolen";
          col = c_ltred;
        } else if (c.overdue) {
          line += "  - late, $" + num(late_fee(c, c.crates + c.lost)) +
                  " interest, theft in " +
                  turns_text(c.deadline + DEBT_GRACE - time.get_turn());
          col = c_yellow;
        } else {
          line += ", due in " + turns_text(c.deadline - time.get_turn());
        }
        long key = (c.to == s && c.crates > 0) ? 'd' : '1' + i;
        if (i < 9 || key == 'd') pick.add(3, y, std::min(90, (int)line.size()), key, line);
        put(w, 3, y++, col, line);
      }
    }

    if (!note.empty()) {
      std::vector<std::string> lines;
      std::string rest = note;
      while (rest.size() > 78) {
        int cut = rest.rfind(' ', 78);
        if (cut <= 0) cut = 78;
        lines.push_back(rest.substr(0, cut));
        rest = rest.substr(cut + 1);
      }
      lines.push_back(rest);
      for (int i = 0; i < lines.size() && i < 2; i++) {
        put(w, 1, 21 + i, note_col, lines[i]);
      }
    }
// Two lines of keys: they don't fit in 80 columns any more
    std::string keys = "Esc: leave", keys2;
    if (!hostile) {
      if (!lair && !no_work && !offers.empty() && boat.exists) keys += "   " +
        std::string(OFFER_KEYS, offers.size()) + ": see a job";
      if (boat.exists) {
        keys += "   d: deliver   1-9: sell";
        keys2 = "m: market   o: outfitter   y: shipyard   n: charts";
        if (fac.type == FACTION_MEDICS) keys2 += "   h: see the doctor";
      } else {
        keys2 = "m: market   o: outfitter   n: charts";
        if (fac.type == FACTION_MEDICS) keys2 += "   h: see the doctor";
      }
      if (boat.hull < boat.hull_max) keys2 += "   r: repair ($" +
                                              num(repair_cost) + "/pt)";
      keys2 += "   u: fuel   s: smith";
      if (!photos.empty()) keys2 += "   p: photos";
      bool owes = false;
      for (int i = 0; i < contracts.size(); i++) {
        owes = owes || (contracts[i].lost > 0 &&
                        (contracts[i].faction == set.faction ||
                         contracts[i].to == s));
      }
      if (owes) keys2 += "   <c=yellow>c: pay for lost cargo<c=/>";
    }
    put(w, 1, 23, c_dkgray, keys);
    put(w, 1, 24, c_dkgray, keys2);
    pick.draw(w);
    w.refresh();

    long ch = pick.key(input());
    if (ch == 0) continue;
    note = "";
    if (ch >= '1' && ch <= '9' && ch - '1' < (int)contracts.size()) {
      Contract &c = contracts[ch - '1'];         // meant for here: hand it over
      if (c.faction >= 0 && c.to == s && c.crates > 0 && !c.thief) ch = 'd';
    }
    if (ch == KEY_ESC || ch == 'q') {
      return;
    }
    if (hostile) {
      if ((ch == 'x' || ch == 'X') && home_kind() == FACTION_BANDITS && boat.exists) {
        note = demand_tribute(s);
        note_col = c_yellow;
      }
      continue;
    }
    if (ch == 'n') {
      buy_charts(s);
      continue;
    }
    if (ch == 'h' && fac.type == FACTION_MEDICS) {
      clinic(s);
      continue;
    }
    if (ch == 'u') {
      bool good = false;
      note = fuel_dock(s, good);
      note_col = good ? c_ltgreen : c_yellow;
      continue;
    }
    if (ch == 's') {
      smith_menu(s);
      continue;
    }
    if (ch == 'p' && !photos.empty()) {
      sell_photos(s);
      continue;
    }

    int oi = (lair || no_work || !boat.exists) ? -1 :
             offer_index(ch, offers.size());
    if (oi != -1 && !boat.exists) {
      note = "You need a boat to carry cargo. Talk to the islanders (c).";
      note_col = c_yellow;
      continue;
    }
    if (oi != -1) {
      Contract c = offers[oi];
      if (hold_used() + c.crates > boat.hold_max) {
        note = "Your hold can't take " + num(c.crates) + " more crates.";
        note_col = c_yellow;
        continue;
      }
// Snakeskin: see where it goes on the chart first; Enter there takes it
      if (!preview_job(c.to, crates_of(c.crates, c.cargo) + ", $" + num(c.pay))) {
        continue;
      }
      int dist = rl_dist(set.pos, h.settlements[c.to].pos);
      c.deadline = time.get_turn() + dist * TURNS_PER_LEAGUE * 2 + HOURS(1);
      contracts.push_back(c);
      mark_place(c.to);                // they tell you where it's going
      offers.erase(offers.begin() + oi);
      note = "Dockhands load " + crates_of(c.crates, c.cargo) + " into the " +
             boat.name + "'s hold. Get them to " +
             h.settlements[c.to].name + " within " +
             turns_text(c.deadline - time.get_turn()) + ".";
      note_col = c_ltgreen;

    } else if (ch == 'd' || ch == 'D') {
      int paid = 0, count = 0, interest = 0;
      for (int i = 0; i < contracts.size(); i++) {
        Contract &c = contracts[i];
        if (c.to != s || c.crates == 0) {
          continue;
        }
        int pay = c.thief ? c.pay / 2 : c.pay;
// A quick run - well inside the time allowed - earns a bonus
        int trip = (c.from >= 0 && c.to >= 0) ?
                   rl_dist(h.settlements[c.from].pos, h.settlements[c.to].pos) : 0;
        if (!c.overdue && c.from >= 0 && c.to >= 0 && trip >= 5) {   // not for a hop
          int window = trip * TURNS_PER_LEAGUE * 2 + HOURS(1);
          if (c.deadline - time.get_turn() > window * 2 / 5) {
            pay += pay / 5;
            add_msg("<c=ltgreen>\"That was quick!\" A bonus for the fast "
                    "run.<c=/>");
          }
        }
        if (c.lost > 0) {      // short delivery: paid for what arrives
          pay = pay * c.crates / (c.crates + c.lost);
        }
        int fee = late_fee(c, c.crates);   // late: interest comes out of it
        pay -= fee;
        interest += fee;
        paid += pay;
        count++;
        if (c.thief) {
          change_standing(c.faction, 25, false);   // late beats never
        } else if (c.overdue) {
          change_standing(c.faction, 2, false);
        } else {
          change_standing(c.faction, 6, false);
          if (set.faction != c.faction) {
            change_standing(set.faction, 3, false);
          }
        }
        if (c.lost > 0) {      // the rest is still owed
          c.crates = 0;
          continue;
        }
        contracts.erase(contracts.begin() + i);
        i--;
      }
      if (count == 0) {
        note = "Nothing in your hold is bound for " + set.name + ".";
        note_col = c_yellow;
      } else {
        paid = std::max(paid, -cash);       // they take what you have
        cash += paid;
        player->check_mission(MISSION_DELIVER, "contract", count);
        player->gain_experience(15 * count + std::max(0, paid) / 8);
        note = "Delivered " + num(count) + (count == 1 ? " load" : " loads") +
               (paid >= 0 ? ". You're paid $" + num(paid) :
                            ". It costs you $" + num(-paid)) +
               (interest > 0 ? " after $" + num(interest) +
                               " interest for the late run." : ".");
        note_col = (interest > 0) ? c_yellow : c_ltgreen;
        add_msg("<c=ltgreen>Delivered cargo at %s for $%d.<c=/>",
                set.name.c_str(), paid);
      }

    } else if (ch == 'm') {
      market_menu(s);

    } else if (ch == 'o') {
      outfitter_menu(s);

    } else if (ch == 'y') {
// Shipyard: standing sets the prices; lairs sell guns at a markup
      int pct = lair ? 125 : (st >= 50 ? 85 : st >= 15 ? 95 : 100);
      if (!boat.exists) {
        buy_boat_menu(s, pct);               // no boat: they'll sell you one
        continue;
      }
      shipyard_menu(s, lair, pct);

    } else if (ch == 'r' && boat.hull < boat.hull_max) {
      int points = std::min(boat.hull_max - boat.hull, cash / repair_cost);
      if (points <= 0) {
        note = "You can't afford any repairs.";
        note_col = c_yellow;
      } else {
        points = amount_popup("Repair the " + boat.name + " (hull " + num(boat.hull) + "/" +
                              num(boat.hull_max) + ")", "points", boat.hull_max - boat.hull, points,
                              [&](int n) { return n * repair_cost; });
        if (points <= 0) continue;
        boat.hull += points;
        cash -= points * repair_cost;
        note = "Shipwrights patch " + num(points) + " points of hull for $" +
               num(points * repair_cost) + ".";
        note_col = c_ltgreen;
      }

    } else if (ch == 'c') {
      int owed = 0;
      for (int i = 0; i < contracts.size(); i++) {
        Contract &c = contracts[i];
        if (c.lost > 0 && (c.faction == set.faction || c.to == s)) {
          owed += c.lost * c.value + late_fee(c, c.lost);
        }
      }
      if (owed == 0) {
        continue;
      }
      if (cash < owed) {
        note = "Making good the lost cargo would cost $" + num(owed) +
               ". You don't have it.";
        note_col = c_yellow;
        continue;
      }
      cash -= owed;
      for (int i = 0; i < contracts.size(); i++) {
        Contract &c = contracts[i];
        if (c.lost > 0 && (c.faction == set.faction || c.to == s)) {
// Paid for, not delivered: the fee for those crates is gone for good
          if (c.crates + c.lost > 0) {
            c.pay = c.pay * c.crates / (c.crates + c.lost);
          }
          if (c.thief && c.crates == 0) {
            change_standing(c.faction, 25, false);   // squared, if late
          }
          c.lost = 0;
          if (c.crates == 0) {
            contracts.erase(contracts.begin() + i);
            i--;
          }
        }
      }
      change_standing(set.faction, -2, false);
      note = "You pay $" + num(owed) + " for the cargo you lost. The harbor "
             "master grumbles, but your name stays clean.";
      note_col = c_ltgreen;

    } else if (ch >= '1' && ch <= '9' && ch - '1' < (int)contracts.size()) {
      int i = ch - '1';
      Contract c = contracts[i];
      if (c.crates == 0) {
        note = "There's nothing left of that load to sell.";
        note_col = c_yellow;
        continue;
      }
      if (!lair && c.faction >= 0 &&
          (c.faction == set.faction || fac.allied[c.faction])) {
        note = "\"We know whose crates those are.\" The harbor master won't "
               "touch them, and won't forget you tried.";
        note_col = c_ltred;
        change_standing(set.faction, -10, false);
        continue;
      }
      bool own = (c.faction < 0);
      int ci = commodity_index(c.cargo);
// Your own goods sell at this market's price for them
      auto price_of = [&](int n) {
        if (own && ci >= 0) return sale_price(s, ci, n);
        return n * c.value * (own ? (lair ? 7 : 6) : (lair ? 7 : 5)) / 10;
      };
      int n = amount_popup("Sell " + c.cargo, "crates", c.crates, c.crates, price_of);
      if (n <= 0) continue;
      if (own) {
        player->check_mission(MISSION_TRADE, "crate", n);
      }
      int price = price_of(n);
      if (own && ci >= 0) {
        Market_state &mk = market_for(s);
        mk.sold[ci] += n;
        mk.stock[ci] += n;
      }
      cash += price;
      if (!own) {              // sold, not delivered: every crate is still owed
        contracts[i].lost += n;
        contracts[i].crates -= n;
        contracts[i].overdue = true;
        contracts[i].thief = true;
      } else if (c.lost > 0 || n < c.crates) {
        contracts[i].crates -= n;
      } else {
        contracts.erase(contracts.begin() + i);
      }
      note = "You sell " + crates_of(n, c.cargo) + " for $" +
             num(price) + ".";
      note_col = c_yellow;
      if (!own && !c.thief) {
        change_standing(c.faction, -40, true);
        add_grudge(c.faction, GRUDGE_THEFT);
        note += " Word will reach " + h.factions[c.faction].name +
                " that you're a thief.";
        note_col = c_ltred;
        add_msg("<c=ltred>You sold cargo you were hired to carry. %s will "
                "call you a thief.<c=/>", h.factions[c.faction].name.c_str());
      }
    }
  }
}

void Game::contracts_screen()
{
  History &h = worldmap->history;
  extern int TERM_COLS, TERM_ROWS;
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  w.clear();
  Point here = player_world_tile();
  put(w, 1, 0, c_ltblue, "CARGO AND STANDING");
  put(w, 1, 1, c_yellow, "Cash $" + num(cash) + "    Hold " +
      num(hold_used()) + "/" + num(boat.hold_max) + " crates");
  int y = 3;
  if (contracts.empty()) {
    put(w, 1, y++, c_dkgray, "Your hold is empty. Harbor job boards (P at a "
        "harbor) have work.");
  }
  for (int i = 0; i < contracts.size() && y < 14; i++) {
    Contract &c = contracts[i];
    if (c.faction < 0) {
      put(w, 1, y++, c_white, num(i + 1) + ") " +
          crates_of(c.crates, c.cargo) + ", your own goods");
      put(w, 4, y++, c_ltgray, "Sell it at any harbor.");
      continue;
    }
    Hist_settlement &d = h.settlements[c.to];
    std::string line = crates_of(c.crates, c.cargo) + " for " + d.name +
                       " (" + h.islands[d.island].name + "), " +
                       num(rl_dist(here, d.pos)) + " lg " +
                       direction_to(here, d.pos);
    put(w, 1, y++, c_white, num(i + 1) + ") " + line);
    if (c.lost > 0 && !c.thief) {
      put(w, 4, y++, c_ltred, num(c.lost) + " lost at sea. " +
          h.factions[c.faction].name + " will want $" +
          num(c.lost * c.value + late_fee(c, c.lost)) + " for them.");
    }
    if (c.thief && c.crates == 0) {
      put(w, 4, y++, c_ltred, "STOLEN. " + h.factions[c.faction].name +
          " want $" + num(c.lost * c.value) + " for it, and have no work "
          "for you till then.");
    } else if (c.thief) {
      put(w, 4, y++, c_ltred, "OVERDUE. " + h.factions[c.faction].name +
          " count it as stolen. Late delivery still pays half.");
    } else if (c.overdue) {
      put(w, 4, y++, c_yellow, "LATE. Pays $" + num(c.pay) + " less $" +
          num(late_fee(c, c.crates)) + " interest, more each day. Theft in " +
          turns_text(c.deadline + DEBT_GRACE - time.get_turn()) + ".");
    } else {
      put(w, 4, y++, c_ltgray, "Pays $" + num(c.pay) + " from " +
          h.factions[c.faction].name + ", due in " +
          turns_text(c.deadline - time.get_turn()) + ".");
    }
  }
  y++;
  put(w, 1, y++, c_white, "QUESTS");
  std::vector<std::string> ql = quest_lines();
  if (ql.empty()) {
    put(w, 3, y++, c_dkgray, "None. Talk to islanders (c) and ask for work.");
  }
  for (int i = 0; i < ql.size() && y < 22; i++) {
    put(w, 1, y++, c_ltgray, std::string(1, char('a' + i)) + ") " + ql[i]);
  }
  y++;
  put(w, 1, y++, c_white, "STANDING");
  for (int f = 0; f < h.factions.size() && y < 24; f++) {
    if (h.factions[f].ended != -1) {
      continue;
    }
    int st = get_standing(f);
    put(w, 3, y, h.factions[f].color, h.factions[f].name);
    if (h.factions[f].type == FACTION_BANDITS) {
      put(w, 50, y++, c_ltred, "bandits");
    } else {
      put(w, 50, y++, standing_color(st), standing_text(st) + " (" +
          (st > 0 ? "+" : "") + num(st) + ")");
    }
  }
  put(w, 1, 24, c_dkgray, std::string(contracts.empty() ? "" :
      "1-9: mark that cargo's harbor on the chart   ") +
      (quests.empty() ? "" : "a-e: a quest   ") +
      "h: all harbors   other keys: back");
  w.refresh();
  long ch = input();
  if (ch >= '1' && ch <= '9' && ch - '1' < (int)contracts.size()) {
    if (contracts[ch - '1'].to >= 0) {
      set_nav_target(contracts[ch - '1'].to);
    }
    return;
  }
// A quest: who gave it and where they are; chart it from there
  if (ch >= 'a' && ch <= 'e' && ch - 'a' < (int)quests.size()) {
    quest_details(ch - 'a');
    return;
  }
  if (ch != 'h' && ch != 'H') {
    return;
  }
  harbors_list();
}

void Game::quest_details(int qi)
{
  History &h = worldmap->history;
  Quest &q = quests[qi];
  Hist_settlement &gs = h.settlements[q.giver];
  std::stringstream ss;
  ss << quest_lines()[qi] << "\n\n";
  std::string kind = "";
  Entity* g = quest_giver(q);
  if (g) kind = ", " + std::string(g->is_monster() ? static_cast<Monster*>(g)->get_name_indefinite() : "");
  ss << "From " << q.giver_name << kind << " of " << gs.name << " (" <<
        h.factions[q.faction].name << ").\n";
  if (q.deadline > 0 && !q.done) {
    int left = q.deadline - time.get_turn();
    ss << (left > 0 ? "Due in " + turns_text(left) + "." : std::string("Overdue.")) << "\n";
  }
  if (q.cash > 0) ss << "Pays $" << q.cash << ".\n";
  ss << "\n";
// Where the giver is: only if they're about here (the loaded map, within
// two leagues or so); otherwise just where their home lies
  bool near_here = g && on_loaded_map(g->pos);   // Snakeskin: anywhere about here
  if (near_here) {
    int d = rl_dist(g->pos, player->pos);
    int dx = g->pos.x - player->pos.x, dy = g->pos.y - player->pos.y;
    std::string dir = std::string(dy < 0 ? "north" : dy > 0 ? "south" : "") +
                      (dx > 0 ? "east" : dx < 0 ? "west" : "");
    if (dir.empty()) dir = "here";
    ss << q.giver_name << " is " << d << (d == 1 ? " tile " : " tiles ") << dir;
    if (g->is_monster() && static_cast<Monster*>(g)->asleep) ss << ", asleep";
    ss << ".\n";
  } else {
    Point here = player_world_tile();
    int d = rl_dist(here, gs.pos);
    if (d <= 1 && q.giver_uid == -2) {
      ss << q.giver_name << " is dead. Anyone in " << gs.name << " can settle it.\n";
    } else if (d <= 1) ss << "You don't see " << q.giver_name << " about.\n";
    else ss << gs.name << " is " << d << " lg " << direction_to(here, gs.pos) << ".\n";
  }
  ss << "\n  c) chart it\n";
  if (near_here) {
    ss << (quest_mark_uid == q.giver_uid ? "  m) unmark " : "  m) mark ") << q.giver_name << "\n";
  }
  ss << "  any other key: back";
  draw_all();
  long ch = popup_getkey("%s", ss.str().c_str());
  if (near_here && (ch == 'm' || ch == 'M')) {
    quest_mark_uid = (quest_mark_uid == q.giver_uid) ? -1 : q.giver_uid;
    return;
  }
  if (ch != 'c' && ch != 'C') {
    return;
  }
// Chart where it takes you (or back to whoever gave it)
  {
    if (q.type == QUEST_RETRIEVE && !q.done &&
        quest_item_count(player, q.target) < q.need) {
      int L = (q.target_place <= -10) ? -10 - q.target_place : -1;
      if (L >= 0 && L < worldmap->landmarks.size()) {
        mark_spot(worldmap->landmarks[L].pos);
        add_msg("<c=ltblue>The %s is on your chart (M).<c=/>",
                worldmap->landmark_name(L).c_str());
      }
      return;
    }
    int dest = (q.done || q.type == QUEST_FETCH || q.type == QUEST_RETRIEVE ||
                q.target_place < 0) ? q.giver : q.target_place;
    set_nav_target(dest);
    return;
  }
}

void Game::harbors_list()
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  extern int TERM_COLS, TERM_ROWS;
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  long ch;
// Every harbor, nearest first; pick one to set a course
  std::vector<int> ports;
  for (int t = 0; t < h.settlements.size(); t++) {
    if (h.settlements[t].state == SETTLEMENT_ALIVE && known_harbors.count(t)) {
      ports.push_back(t);              // only the ones you've heard of
    }
  }
  for (int a = 0; a < ports.size(); a++) {
    for (int b = a + 1; b < ports.size(); b++) {
      if (rl_dist(here, h.settlements[ports[b]].pos) <
          rl_dist(here, h.settlements[ports[a]].pos)) {
        std::swap(ports[a], ports[b]);
      }
    }
  }
  const char* keys = "abcdefghijklmnopqrstuv";   // 22 fit on screen
  w.clear();
  put(w, 1, 0, c_ltblue, "HARBORS, NEAREST FIRST");
  for (int k = 0; k < ports.size() && keys[k]; k++) {
    Hist_settlement &t = h.settlements[ports[k]];
    Hist_faction &f = h.factions[t.faction];
    std::string line = std::string(1, keys[k]) + ") " + t.name + " (" +
                       h.islands[t.island].name + ")";
    w.putstr_n(1, 1 + k, f.color, c_black, 40, "%s", line.c_str());
    put(w, 42, 1 + k, c_ltgray, num(rl_dist(here, t.pos)) + " lg " +
        direction_to(here, t.pos));
    if (f.type == FACTION_BANDITS) {
      put(w, 54, 1 + k, c_ltred, "bandit fence");
    } else {
      int st = get_standing(t.faction);
      put(w, 54, 1 + k, standing_color(st), standing_text(st));
// What they are says what they make and what they'll pay for (market.cpp)
      const char* kind[] = { "settlers", "military", "faith", "traders" };
      put(w, 66, 1 + k, c_dkgray, f.type < 4 ? kind[f.type] : "");
    }
  }
  put(w, 1, 24, c_dkgray, "letter: mark it on the chart   other keys: back");
  w.refresh();
  ch = input();
  for (int k = 0; k < ports.size() && keys[k]; k++) {
    if (ch == keys[k]) {
      set_nav_target(ports[k]);
    }
  }
}

// A late load costs interest on what the goods are worth: 5% at once and 5%
// more each day, until DEBT_GRACE runs out and it's theft
int Game::late_percent(const Contract &c)
{
  if (c.faction < 0 || !c.overdue || c.thief) return 0;
  int days = std::max(0, time.get_turn() - c.deadline) / DAYS(1);
  return 5 + 5 * std::min(days, DEBT_GRACE / DAYS(1));
}

int Game::late_fee(const Contract &c, int crates)
{
  return crates * c.value * late_percent(c) / 100;
}

// A load of theirs you never delivered or paid for: no work till it's settled
bool Game::holds_stolen(int faction)
{
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].thief && contracts[i].faction == faction &&
        contracts[i].crates + contracts[i].lost > 0) {
      return true;
    }
  }
  return false;
}

void Game::check_contracts()
{
  if (!worldmap || !player) {
    return;
  }
  History &h = worldmap->history;
  for (int i = 0; i < contracts.size(); i++) {
    Contract &c = contracts[i];
    if (c.faction >= 0 && !c.overdue && time.get_turn() >= c.deadline) {
      c.overdue = true;
      add_msg("<c=yellow>You've missed the deadline for %s bound for %s. %s "
              "will want interest on it.<c=/>",
              crates_of(c.crates + c.lost, c.cargo).c_str(),
              h.settlements[c.to].name.c_str(),
              capitalize(h.factions[c.faction].name).c_str());
    }
    if (c.faction >= 0 && c.overdue && !c.thief &&
        time.get_turn() >= c.deadline + DEBT_GRACE) {
      c.thief = true;
      change_standing(c.faction, -40, true);
      add_grudge(c.faction, GRUDGE_THEFT);
      add_msg("<c=ltred>%s have waited long enough for the %s bound for %s. "
              "They call you a thief.<c=/>",
              capitalize(h.factions[c.faction].name).c_str(), c.cargo.c_str(),
              h.settlements[c.to].name.c_str());
    }
  }
  track_goals();
  track_story();
  check_quests();
  unstick_people();
  int p = port_here();
  if (p != last_port) {
    last_port = p;
    if (p != -1 && p == nav_target) {
      nav_target = -1;
    }
    if (p != -1 && aboard) {           // arriving by boat, not walking past
      Hist_settlement &s = h.settlements[p];
      if (h.factions[s.faction].type == FACTION_BANDITS) {
        add_msg("You drift in to %s, a lair of %s. Press <c=yellow>P<c=/> if "
                "you've something to sell.", s.name.c_str(),
                h.factions[s.faction].name.c_str());
      } else {
        bool cargo = false;
        for (int i = 0; i < contracts.size(); i++) {
          cargo = cargo || (contracts[i].to == p && contracts[i].crates > 0);
        }
        add_msg("You come alongside %s harbor (%s). Press <c=yellow>P<c=/> "
                "to %s.", s.name.c_str(), h.factions[s.faction].name.c_str(),
                cargo ? "deliver your cargo" : "see the job board");
      }
    }
  }
}

// Snakeskin: crossing into a people's waters.  Each marks them its own way; you
// hear of it once, not every time you tack across the line.
void Game::enter_waters(Point wt)
{
  History &h = worldmap->history;
  int f = h.waters_of(wt);
  if (f == waters_now) return;
  bool known_before = waters_now != -2;     // -2: just loaded or begun
  waters_now = f;
  if (f < 0) return;
  bool met = factions_met.count(f) > 0;
  factions_met.insert(f);
  int turn = time.get_turn();
  if (!known_before) {
    waters_told = f;
    waters_told_turn = turn;
    return;
  }
  if (met && f == waters_told && turn - waters_told_turn < DAYS(1)) return;
  waters_told = f;
  waters_told_turn = turn;
  Hist_faction &fac = h.factions[f];
  const char* mark = "A painted buoy slides by";
  switch (fac.type) {
    case FACTION_MILITARY: mark = "A grey buoy slides by, stencilled with a fleet number"; break;
    case FACTION_FAITH:    mark = "A bell buoy tolls on the swell, a cross painted on its side"; break;
    case FACTION_TRADERS:  mark = "A line of bright channel buoys bobs past"; break;
    case FACTION_MEDICS:   mark = "A white buoy with a red cross slides by"; break;
    case FACTION_MACHINISTS: mark = "An oil drum buoy clanks by, a cogwheel welded on top"; break;
    case FACTION_SETTLERS: mark = "Crab-pot floats dot the swell, all painted alike"; break;
    case FACTION_BANDITS:  mark = "A burnt hull lies awash, a black rag nailed to the stump of her mast"; break;
    default: break;
  }
  bool foe = attacks_on_sight(f);
  add_msg("%s%s: the waters of %s.%s", foe ? "<c=ltred>" : "", mark, fac.name.c_str(),
          foe ? "<c=/>" : "");
}

// Snakeskin goals that count as you go: a new harbor, a league sailed, a
// ruin searched.  Called every turn from check_contracts().
void Game::track_goals()
{
  if (!worldmap || !player) {
    return;
  }
  History &h = worldmap->history;
  Point wt = player_world_tile();
  int p = port_here();
// The chart fills in as you sail
  ensure_chart();
// ...as far as you can see: fog, a storm or the dark close it in
  int sight = player->sight_range(get_light_level());
  int see = aboard ? 2 : 1;
  if (sight < 10) see = 0;
  else if (sight < 20) see--;
  reveal_chart(wt, see);
  if (p != -1 && !known_harbors.count(p)) {
    know_harbor(p);
    reveal_chart(wt, 4, true);          // the harbor folk tell you the area
  }
  if (p != -1) {
    quest_event(QUEST_COURIER, "", p);    // a letter for this harbor?
  }
  if (p != -1 && !ports_visited.count(p)) {
    bool first = ports_visited.empty();   // where you start doesn't count
    ports_visited.insert(p);
    if (!first) {
      player->check_mission(MISSION_VISIT, "harbor");
    }
  }
  if (aboard && wt != last_goal_tile) {
    if (last_goal_tile.x >= 0) {
      player->check_mission(MISSION_SAIL, "league");
      if (at_helm) player->practice_skill(SKILL_DRIVING, 2);   // seamanship
    }
  }
  if (aboard && wt != last_goal_tile) enter_waters(wt);
  notes_tick();
  last_goal_tile = aboard ? wt : Point(-1, -1);
  if (!aboard) {
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &set = h.settlements[s];
      if (set.state != SETTLEMENT_ALIVE && set.pos == wt &&
          !ruins_searched.count(s)) {
        if (!h.resettled(s)) {
          ruins_searched.insert(s);
          add_msg("You walk among what's left of %s.", set.name.c_str());
          player->check_mission(MISSION_EXPLORE, "ruins");
          quest_event(QUEST_SCOUT, "", s);
        }
      }
    }
  }
}

// Snakeskin: the chart.  A new game starts with what's right around you.
void Game::ensure_chart()
{
  if (!worldmap || !player) {
    return;
  }
  if (chart.empty()) {
    chart.assign(WORLDMAP_SIZE * WORLDMAP_SIZE, 0);
    reveal_chart(player_world_tile(), 2);
    know_harbor(port_here());
    int home = worldmap->start_settlement;
    if (home >= 0 && home < worldmap->history.settlements.size() &&
        worldmap->history.settlements[home].state == SETTLEMENT_ALIVE) {
      know_harbor(home);
    }
  }
  worldmap->chart_known = &chart;
  worldmap->chart_harbors = &known_harbors;
  worldmap->chart_factions = &factions_met;
}

// whole_islands: you've been told of it or bought it (charts, harbor talk,
// leads): any island the circle touches is charted whole, with two leagues of
// water round it, but only in outline.  When it was about one place (a small
// circle), that spot is marked as if seen.  Otherwise it's what you see
// yourself, sailing or walking by.
void Game::reveal_chart(Point c, int r, bool whole_islands)
{
  if (chart.empty()) {
    return;
  }
  std::set<int> touched;
  for (int x = c.x - r; x <= c.x + r; x++) {
    for (int y = c.y - r; y <= c.y + r; y++) {
      if (x >= 0 && y >= 0 && x < WORLDMAP_SIZE && y < WORLDMAP_SIZE &&
          (x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) <= r * r + r) {
        char &mark = chart[x * WORLDMAP_SIZE + y];
        if (!whole_islands || (r <= 3 && x == c.x && y == c.y)) mark = CHART_SEEN;
        else if (mark == CHART_NONE) mark = CHART_OUTLINE;
        if (whole_islands && worldmap) {
          int id = worldmap->get_island_id(x, y);
          if (id >= 0) touched.insert(id);
        }
      }
    }
  }
  for (std::set<int>::iterator it = touched.begin(); it != touched.end(); it++) {
    reveal_island(*it, 2);
  }
}

// Work marks where you're bound and no more: what the island looks like you
// see when you get there (the user: no outlines for a delivery)
void Game::mark_spot(Point p)
{
  ensure_chart();
  reveal_chart(p, 0);
}

void Game::mark_place(int s)
{
  if (!worldmap || s < 0 || s >= worldmap->history.settlements.size()) return;
  know_harbor(s);                      // a living one shows by itself
  Hist_settlement &set = worldmap->history.settlements[s];
  if (set.state != SETTLEMENT_ALIVE) mark_spot(set.pos);
}

void Game::know_harbor(int s)
{
  if (s >= 0 && worldmap && s < worldmap->history.settlements.size()) {
    known_harbors.insert(s);
  }
}

// Charts for sale at a harbor
void Game::buy_charts(int s)
{
  ensure_chart();
  History &h = worldmap->history;
  Hist_settlement &set = h.settlements[s];
  Hist_faction &fac = h.factions[set.faction];
  int barter = std::min(10, player->skills.get_level(SKILL_BARTER));
  int pct = (fac.type == FACTION_TRADERS ? 80 : 100) - 3 * barter;
  int p_local = 40 * pct / 100, p_region = 140 * pct / 100,
      p_faction = 60 * pct / 100, p_all = 250 * pct / 100,
      p_lairs = 90 * pct / 100;
  bool traders = (fac.type == FACTION_TRADERS),
       military = (fac.type == FACTION_MILITARY);
// Snakeskin: the prices line up in a column after the longest offer, so a
// long faction name can't push them out of line
  bool nomads = (fac.type == FACTION_NOMADS);
  int p_routes = 110 * pct / 100;
  std::vector<std::pair<std::string, std::string> > rows;
  rows.push_back(std::make_pair(std::string("a) These waters (15 leagues around)"), "$" + num(p_local)));
  rows.push_back(std::make_pair(std::string("b) The wider sea (35 leagues around)"), "$" + num(p_region)));
  rows.push_back(std::make_pair("c) Every harbor of " + fac.name + " and friends", "$" + num(p_faction)));
  rows.push_back(std::make_pair(std::string("i) One island and its waters..."), std::string("(by distance)")));
  if (traders) rows.push_back(std::make_pair(std::string("d) Every harbor in the islands"), "$" + num(p_all)));
  if (military || traders) {
    rows.push_back(std::make_pair(std::string("e) Where the bandits nest (50 leagues)"), "$" + num(p_lairs)));
  }
  if (nomads) {
    rows.push_back(std::make_pair(std::string("r) Nomad sea-roads: harbors and abandoned places, 70 lg"),
                                  "$" + num(p_routes)));
  }
  int col = 0;
  for (int i = 0; i < rows.size(); i++) col = std::max(col, (int)rows[i].first.size());
  std::stringstream menu;
  menu << "CHARTS - " << set.name << "    You have $" << cash << "\n\n";
  for (int i = 0; i < rows.size(); i++) {
    menu << "  " << rows[i].first << std::string(col + 3 - rows[i].first.size(), ' ') <<
            rows[i].second << "\n";
  }
  menu << "\n  any other key: back";
  draw_all();
  long ch = popup_getkey("%s", menu.str().c_str());
  if (ch == 'i') {
    buy_island_chart(s, pct);
    return;
  }
  if (ch == 'r' && nomads) {
    if (cash < p_routes) {
      popup("That's $%d. You don't have it.", p_routes);
      return;
    }
    cash -= p_routes;
    int found = 0;
    for (int o = 0; o < h.settlements.size(); o++) {
      Hist_settlement &t = h.settlements[o];
      if (t.state != SETTLEMENT_ALIVE || rl_dist(t.pos, set.pos) > 70) continue;
      if (!known_harbors.count(o)) found++;
      know_harbor(o);
      reveal_chart(t.pos, 1, true);
    }
    for (int i = 0; i < worldmap->landmarks.size(); i++) {
      Point lp = worldmap->landmarks[i].pos;
      if (rl_dist(lp, set.pos) > 70) continue;
      if (chart[lp.x * WORLDMAP_SIZE + lp.y] != CHART_SEEN) found++;
      reveal_chart(lp, 1, true);
    }
    add_msg("<c=ltgreen>The navigator chalks their sea-roads onto your chart: "
            "%d new places (M).<c=/>", found);
    return;
  }
  int cost = 0;
  std::string what;
  if (ch == 'a') { cost = p_local; what = "a chart of these waters"; }
  else if (ch == 'b') { cost = p_region; what = "a chart of the wider sea"; }
  else if (ch == 'c') { cost = p_faction; what = "a list of " + fac.name + "'s harbors"; }
  else if (ch == 'd' && traders) { cost = p_all; what = "the harbor master's own chart"; }
  else if (ch == 'e' && (military || traders)) { cost = p_lairs; what = "a chart of the bandit nests"; }
  else return;
  if (cash < cost) {
    popup("That's $%d. You don't have it.", cost);
    return;
  }
  cash -= cost;
  int found = 0;
  if (ch == 'a' || ch == 'b') {
    int r = (ch == 'a') ? 15 : 35;
    reveal_chart(set.pos, r, true);
    for (int o = 0; o < h.settlements.size(); o++) {
      Point op = h.settlements[o].pos;
      if (h.settlements[o].state == SETTLEMENT_ALIVE &&
          chart[op.x * WORLDMAP_SIZE + op.y] &&
          !known_harbors.count(o)) {
        know_harbor(o);
        found++;
      }
    }
  } else {
    for (int o = 0; o < h.settlements.size(); o++) {
      Hist_settlement &t = h.settlements[o];
      if (t.state != SETTLEMENT_ALIVE || known_harbors.count(o)) continue;
      bool want = false;
      if (ch == 'c') want = (t.faction == set.faction ||
                             fac.allied[t.faction]);
      if (ch == 'd') want = (h.factions[t.faction].type != FACTION_BANDITS);
      if (ch == 'e') want = (h.factions[t.faction].type == FACTION_BANDITS &&
                             rl_dist(t.pos, set.pos) <= 50);
      if (want) {
        know_harbor(o);
        reveal_chart(t.pos, 2, true);
        found++;
      }
    }
  }
  add_msg("<c=ltgreen>You buy %s for $%d. %d new place%s on your chart (M).<c=/>",
          what.c_str(), cost, found, found == 1 ? "" : "s");
}

// Snakeskin: a chart of one island and three leagues round it.  The harbor
// master lists the nearer islands you haven't fully charted; the price goes
// with the distance and the size.
void Game::buy_island_chart(int s, int pct)
{
  History &h = worldmap->history;
  Hist_settlement &set = h.settlements[s];
  struct Offer { int id; int dist; int price; std::string name, size; };
  std::vector<Offer> offers;
  for (int i = 0; i < h.islands.size(); i++) {
    Hist_island &isl = h.islands[i];
    if (isl.id == worldmap->get_mainland_id() || isl.size < 6) continue;
    int d = rl_dist(set.pos, isl.center);
    if (d > 70 || d < 10) continue;      // nearer ones you'll see sailing
    std::vector<Point> pts = worldmap->get_island_points(isl.id);
    int unknown = 0;
    for (int k = 0; k < pts.size(); k++) {
      if (!chart[pts[k].x * WORLDMAP_SIZE + pts[k].y]) unknown++;
    }
    if (unknown == 0) continue;
    Offer o;
    o.id = isl.id;
    o.dist = d;
    o.price = (15 + isl.size / 6 + d / 2) * pct / 100;
    o.name = isl.name;
    o.size = isl.size < 40 ? "small" : isl.size < 150 ? "middling" : "large";
    int k = 0;
    while (k < offers.size() && offers[k].dist <= d) k++;
    offers.insert(offers.begin() + k, o);
  }
  if (offers.size() > 9) offers.resize(9);
  if (offers.empty()) {
    popup("The harbor master has no island charts you don't already have.");
    return;
  }
  std::stringstream menu;
  menu << "A CHART OF ONE ISLAND - " << set.name << "    You have $" << cash <<
          "\nIts outline and the waters round it. What's ashore you find out yourself.\n\n";
  for (int i = 0; i < offers.size(); i++) {
    Offer &o = offers[i];
    char line[160];
    snprintf(line, sizeof(line), "  %d) %-22s %-8s %3d lg %-3s  $%d\n", i + 1,
             o.name.c_str(), o.size.c_str(), o.dist,
             direction_to(set.pos, h.get_island(o.id) ?
                          h.get_island(o.id)->center : set.pos).c_str(),
             o.price);
    menu << line;
  }
  menu << "\n  any other key: back";
  draw_all();
  long ch = popup_getkey("%s", menu.str().c_str());
  int pick = ch - '1';
  if (pick < 0 || pick >= offers.size()) return;
  Offer &o = offers[pick];
  if (cash < o.price) {
    popup("That's $%d. You don't have it.", o.price);
    return;
  }
  cash -= o.price;
  reveal_island(o.id, 3);
  int found = 0;
  for (int k = 0; k < h.settlements.size(); k++) {
    Point p = h.settlements[k].pos;
    if (h.settlements[k].state == SETTLEMENT_ALIVE && !known_harbors.count(k) &&
        chart[p.x * WORLDMAP_SIZE + p.y]) {
      know_harbor(k);
      found++;
    }
  }
  add_msg("<c=ltgreen>You buy a chart of %s for $%d%s. It's on your chart (M).<c=/>",
          o.name.c_str(), o.price, found ? ", harbor and all" : "");
}

// Snakeskin: a medics' harbor - the doctor patches you up, for a price
// Snakeskin: the smith mends your gear back to good order (||) for money;
// military and machinist harbors also reinforce guns and blades (++), traders anything.
// Soldiers are cheap on guns, settlers and nomads on tools and blades,
// settlers and the faithful on clothes; bandit fences charge more for all.
bool Game::smith_reinforces(Item &it, int s)
{
  int ft = worldmap->history.factions[worldmap->history.settlements[s].faction].type;
  if (ft == FACTION_TRADERS) return true;
  return (ft == FACTION_MILITARY || ft == FACTION_MACHINISTS) && it.get_item_class() != ITEM_CLASS_CLOTHING;
}

int Game::smith_price(Item &it, int s, bool reinforce)
{
  History &h = worldmap->history;
  int fac = h.settlements[s].faction, ft = h.factions[fac].type;
  int v = std::max(10, item_value(it));
  int cost = reinforce ? v * 60 / 100 + 25 : 5 + v * it.wear * 15 / 100;
  int f = 100;
  if (it.get_item_class() == ITEM_CLASS_LAUNCHER) {
    f = ft == FACTION_MILITARY ? 60 : ft == FACTION_TRADERS ? 90 :
        ft == FACTION_BANDITS ? 140 : 110;
  } else if (it.get_item_class() == ITEM_CLASS_CLOTHING) {
    f = (ft == FACTION_SETTLERS || ft == FACTION_FAITH) ? 80 :
        ft == FACTION_BANDITS ? 140 : 100;
  } else {
    f = ft == FACTION_MACHINISTS ? 60 : ft == FACTION_SETTLERS ? 70 : ft == FACTION_NOMADS ? 80 :
        ft == FACTION_BANDITS ? 140 : 100;
  }
  if (get_standing(fac) >= 50) f = f * 80 / 100;
  return std::max(3, cost * f / 100);
}

void Game::smith_menu(int s)
{
  while (true) {
    std::vector<Item*> gear;
    std::vector<bool> reinf;
    std::vector<Item*> all;
    if (player->weapon.is_real()) all.push_back(&player->weapon);
    for (int i = 0; i < player->items_worn.size(); i++) all.push_back(&player->items_worn[i]);
    for (int i = 0; i < player->inventory.size(); i++) all.push_back(&player->inventory[i]);
    for (int i = 0; i < all.size() && gear.size() < 20; i++) {
      Item &it = *all[i];
      if (!it.has_condition()) continue;
      if (it.wear > 0) { gear.push_back(&it); reinf.push_back(false); }
      else if (it.wear == 0 && smith_reinforces(it, s)) { gear.push_back(&it); reinf.push_back(true); }
    }
    if (gear.empty()) {
      popup("The smith looks over your gear. \"Nothing here I can do better.\"");
      return;
    }
    std::stringstream ss;
    ss << "The smith looks over your gear.  You have $" << cash << ".\n\n";
    for (int i = 0; i < gear.size(); i++) {
      ss << "  " << char('a' + i) << ") " << gear[i]->condition_bar(false) << " " <<
            gear[i]->display_name() << "  -  " << (reinf[i] ? "reinforce, $" : "mend, $") <<
            smith_price(*gear[i], s, reinf[i]) << "\n";
    }
    ss << "\n  any other key: done";
    long ch = popup_getkey("%s", ss.str().c_str());
    int k = ch - 'a';
    if (k < 0 || k >= gear.size()) return;
    Item &it = *gear[k];
    int cost = smith_price(it, s, reinf[k]);
    if (cash < cost) {
      popup("\"That's $%d. Come back when you have it.\"", cost);
      continue;
    }
    cash -= cost;
    it.wear = reinf[k] ? -1 : 0;
    add_msg(reinf[k] ? "<c=ltgreen>The smith reinforces your %s for $%d.<c=/>" :
                       "<c=ltgreen>The smith puts your %s back in good order for $%d.<c=/>",
            it.display_name().c_str(), cost);
  }
}

void Game::clinic(int s)
{
  History &h = worldmap->history;
  int missing = 0;
  for (int i = 0; i < HP_PART_MAX; i++) {
    missing += std::max(0, player->max_hp[i] - player->current_hp[i]);
  }
  if (missing == 0) {
    popup("The doctor looks you over. \"Nothing wrong with you. Next!\"");
    return;
  }
  int st = get_standing(h.settlements[s].faction);
  int cost = std::max(5, missing * (st >= 50 ? 1 : 2));
  if (!query_yn("The doctor can set you right: %d points of hurt, $%d. Pay?",
                missing, cost)) {
    return;
  }
  if (cash < cost) {
    popup("\"Come back when you can pay.\"");
    return;
  }
  cash -= cost;
  for (int i = 0; i < HP_PART_MAX; i++) {
    player->current_hp[i] = player->max_hp[i];
  }
  add_msg("<c=ltgreen>The doctor stitches, splints and bandages you. You feel "
          "whole again.<c=/>");
}

// Snakeskin: the job board's preview - the sea chart with the job's harbor
// marked, the cursor on it.  True if the player takes the job (Enter).
bool Game::preview_job(int to, const std::string &what)
{
  if (to < 0 || to >= worldmap->history.settlements.size()) return true;
  prepare_chart();
  Worldmap *wm = worldmap;
  wm->chart_target = to;
  wm->chart_job = what;
  wm->chart_accepted = false;
  Point dest = wm->history.settlements[to].pos;
  wm->get_point(dest.x, dest.y);
  bool took = wm->chart_accepted;
  wm->chart_job = "";
  wm->chart_accepted = false;
  wm->chart_target = nav_target;
  erase();
  return took;
}
