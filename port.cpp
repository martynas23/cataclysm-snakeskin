#include "game.h"
#include "history.h"
#include "window.h"
#include "rng.h"
#include <sstream>
#include <algorithm>
#include <math.h>

/* Deadwater: harbors, cargo contracts and faction standing.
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
const Cargo_kind TRADER_CARGO[] = {
  { "salvage", 60 }, { "fuel", 80 }, { "tools", 70 }, { "liquor", 90 },
  { "ammunition", 150 }
};

#define COUNT(arr) (int)(sizeof(arr) / sizeof(arr[0]))

Cargo_kind pick_cargo(Faction_type type)
{
  switch (type) {
    case FACTION_MILITARY: return MILITARY_CARGO[rng(0, COUNT(MILITARY_CARGO) - 1)];
    case FACTION_FAITH:    return FAITH_CARGO[rng(0, COUNT(FAITH_CARGO) - 1)];
    case FACTION_TRADERS:  return TRADER_CARGO[rng(0, COUNT(TRADER_CARGO) - 1)];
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
  w.putstr_n(x, y, fg, c_black, 80 - x, "%s", s.c_str());
}

std::string crates_of(int crates, const std::string &cargo)
{
  return num(crates) + (crates == 1 ? " crate of " : " crates of ") + cargo;
}

// Job board keys skip 'd', which is deliver
const char OFFER_KEYS[] = "abcefg";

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
        rl_dist(here.pos, d.pos) > 150) {
      continue;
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
    c.crates = rng(1, 4);
    c.value = kind.value;
    c.from = s;
    c.to = t;
    c.faction = fac;
    int dist = rl_dist(here.pos, h.settlements[t].pos);
    c.pay = c.crates * c.value * 15 / 100 + dist * c.crates + 10;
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
  Window w(0, 0, 80, 25);
  std::string note;
  nc_color note_col = c_ltgray;

  while (true) {
    Hist_settlement &set = h.settlements[s];
    Hist_faction &fac = h.factions[set.faction];
    bool lair = (fac.type == FACTION_BANDITS);
    int st = get_standing(set.faction);
    bool hostile = (!lair && st <= -40);
    bool no_work = (!lair && st <= -15);
    if (!lair && (boards.count(s) == 0 ||
                  time.get_turn() - boards[s].turn_made >= HOURS(12))) {
      generate_board(s);
    }
    std::vector<Contract> &offers = boards[s].offers;

    w.clear();
    put(w, 1, 0, fac.color, set.name + (lair ? ", a bandit lair" : " harbor"));
    put(w, 1, 1, c_ltgray, "Held by " + fac.name + " (" +
        faction_type_name(fac.type) + "), on " +
        h.islands[set.island].name + ".");
    if (lair) {
      put(w, 1, 2, c_ltred, "Nobody here asks where cargo came from.");
    } else {
      w.putstr_n(1, 2, c_ltgray, c_black, 20, "Your standing: ");
      put(w, 16, 2, standing_color(st), standing_text(st) + " (" +
          (st > 0 ? "+" : "") + num(st) + ")");
    }
    put(w, 1, 3, c_yellow, "Cash $" + num(cash) + "    Hold " +
        num(hold_used()) + "/" + num(boat.hold_max) + " crates");

    int y = 5;
    if (hostile) {
      put(w, 1, y++, c_ltred, "The harbor guards raise their rifles as you "
          "come in. Thieves aren't welcome at " + set.name + ".");
    } else {
      if (!lair) {
        put(w, 1, y++, c_white, "JOB BOARD");
        if (no_work) {
          put(w, 3, y++, c_yellow, "The harbor master won't give work to "
              "someone with your reputation.");
        } else if (offers.empty()) {
          put(w, 3, y++, c_dkgray, "Nothing posted. Try again tomorrow.");
        }
        for (int i = 0; !no_work && i < offers.size(); i++) {
          Contract &c = offers[i];
          Hist_settlement &d = h.settlements[c.to];
          int dist = rl_dist(set.pos, d.pos);
          int time_allowed = dist * TURNS_PER_LEAGUE * 3 + HOURS(2);
          std::string line = std::string(1, OFFER_KEYS[i]) + ") " +
            crates_of(c.crates, c.cargo) + " to " + d.name + " (" +
            h.islands[d.island].name + ")";
          w.putstr_n(3, y, c_ltgray, c_black, 46, "%s", line.c_str());
          put(w, 50, y, c_ltgray, num(dist) + " lg " +
              direction_to(set.pos, d.pos));
          put(w, 61, y++, c_green, "$" + num(c.pay) + ", " +
              turns_text(time_allowed));
        }
        y++;
      }
      put(w, 1, y++, c_white, "YOUR HOLD");
      if (contracts.empty()) {
        put(w, 3, y++, c_dkgray, "Empty.");
      }
      for (int i = 0; i < contracts.size() && y < 21; i++) {
        Contract &c = contracts[i];
        Hist_settlement &d = h.settlements[c.to];
        std::string line = num(i + 1) + ") " + crates_of(c.crates, c.cargo) +
                           " for " + d.name;
        nc_color col = c_ltgray;
        if (c.to == s) {
          line += "  - deliver here!";
          col = c_ltgreen;
        } else if (c.overdue) {
          line += "  - overdue, now stolen";
          col = c_ltred;
        } else {
          line += ", due in " + turns_text(c.deadline - time.get_turn());
        }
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
    std::string keys = "Esc: leave";
    if (!hostile) {
      if (!lair && !no_work && !offers.empty()) keys += "   " +
        std::string(OFFER_KEYS, offers.size()) + ": take a job";
      keys += "   d: deliver   1-9: sell cargo";
    }
    put(w, 1, 24, c_dkgray, keys);
    w.refresh();

    long ch = input();
    note = "";
    if (ch == KEY_ESC || ch == 'q') {
      return;
    }
    if (hostile) {
      continue;
    }

    int oi = (lair || no_work) ? -1 : offer_index(ch, offers.size());
    if (oi != -1) {
      Contract c = offers[oi];
      if (hold_used() + c.crates > boat.hold_max) {
        note = "Your hold can't take " + num(c.crates) + " more crates.";
        note_col = c_yellow;
        continue;
      }
      int dist = rl_dist(set.pos, h.settlements[c.to].pos);
      c.deadline = time.get_turn() + dist * TURNS_PER_LEAGUE * 3 + HOURS(2);
      contracts.push_back(c);
      offers.erase(offers.begin() + oi);
      note = "Dockhands load " + crates_of(c.crates, c.cargo) + " into the " +
             boat.name + "'s hold. Get them to " +
             h.settlements[c.to].name + " within " +
             turns_text(c.deadline - time.get_turn()) + ".";
      note_col = c_ltgreen;

    } else if (ch == 'd' || ch == 'D') {
      int paid = 0, count = 0;
      for (int i = 0; i < contracts.size(); i++) {
        Contract &c = contracts[i];
        if (c.to != s) {
          continue;
        }
        int pay = c.overdue ? c.pay / 2 : c.pay;
        paid += pay;
        count++;
        if (c.overdue) {
          change_standing(c.faction, 25, false);   // late beats never
        } else {
          change_standing(c.faction, 6, false);
          if (set.faction != c.faction) {
            change_standing(set.faction, 3, false);
          }
        }
        contracts.erase(contracts.begin() + i);
        i--;
      }
      if (count == 0) {
        note = "Nothing in your hold is bound for " + set.name + ".";
        note_col = c_yellow;
      } else {
        cash += paid;
        note = "Delivered " + num(count) + (count == 1 ? " load" : " loads") +
               ". You're paid $" + num(paid) + ".";
        note_col = c_ltgreen;
        add_msg("<c=ltgreen>Delivered cargo at %s for $%d.<c=/>",
                set.name.c_str(), paid);
      }

    } else if (ch >= '1' && ch <= '9' && ch - '1' < (int)contracts.size()) {
      int i = ch - '1';
      Contract c = contracts[i];
      if (c.to == s && !c.overdue) {
        note = "That cargo is meant for here - press d to deliver it and "
               "get paid.";
        note_col = c_yellow;
        continue;
      }
      if (!lair && (c.faction == set.faction || fac.allied[c.faction])) {
        note = "\"We know whose crates those are.\" The harbor master won't "
               "touch them, and won't forget you tried.";
        note_col = c_ltred;
        change_standing(set.faction, -10, false);
        continue;
      }
      int price = c.crates * c.value * (lair ? 8 : 5) / 10;
      cash += price;
      contracts.erase(contracts.begin() + i);
      note = "You sell " + crates_of(c.crates, c.cargo) + " for $" +
             num(price) + ".";
      note_col = c_yellow;
      if (!c.overdue) {
        change_standing(c.faction, -40, true);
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
  Window w(0, 0, 80, 25);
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
    Hist_settlement &d = h.settlements[c.to];
    std::string line = crates_of(c.crates, c.cargo) + " for " + d.name +
                       " (" + h.islands[d.island].name + "), " +
                       num(rl_dist(here, d.pos)) + " lg " +
                       direction_to(here, d.pos);
    put(w, 1, y++, c_white, num(i + 1) + ") " + line);
    if (c.overdue) {
      put(w, 4, y++, c_ltred, "OVERDUE. " + h.factions[c.faction].name +
          " count it as stolen. Late delivery still pays half.");
    } else {
      put(w, 4, y++, c_ltgray, "Pays $" + num(c.pay) + " from " +
          h.factions[c.faction].name + ", due in " +
          turns_text(c.deadline - time.get_turn()) + ".");
    }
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
      "1-9: set course for that cargo's harbor   ") +
      "h: all harbors   other keys: back");
  w.refresh();
  long ch = input();
  if (ch >= '1' && ch <= '9' && ch - '1' < (int)contracts.size()) {
    set_course(contracts[ch - '1'].to);
    return;
  }
  if (ch != 'h' && ch != 'H') {
    return;
  }
// Every harbor, nearest first; pick one to set a course
  std::vector<int> ports;
  for (int t = 0; t < h.settlements.size(); t++) {
    if (h.settlements[t].state == SETTLEMENT_ALIVE) {
      ports.push_back(t);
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
  const char* keys = "abcdefghijklmnopqrstuvw";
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
    }
  }
  put(w, 1, 24, c_dkgray, "letter: set course   other keys: back");
  w.refresh();
  ch = input();
  for (int k = 0; k < ports.size() && keys[k]; k++) {
    if (ch == keys[k]) {
      set_course(ports[k]);
    }
  }
}

// ---------------------------------------------------------------------------
// Autopilot.  Plans a route over open sea (world tiles) to the water beside a
// harbor, then steers there a tile at a time.  Any keypress takes the helm.

bool Game::set_course(int s)
{
  course.clear();
  course_port = -1;
  if (!aboard || !boat.exists) {
    add_msg("You need to be aboard the %s to set a course.", boat.name.c_str());
    return false;
  }
  History &h = worldmap->history;
  const int W = WORLDMAP_SIZE;
  Point start = player_world_tile(), goal = h.settlements[s].pos;
  if (rl_dist(start, goal) <= 1) {
    add_msg("You're already at %s.", h.settlements[s].name.c_str());
    return false;
  }
// Breadth-first over sea tiles, 8-connected
  std::vector<int> from(W * W, -2);
  std::vector<int> queue;
  queue.push_back(start.x * W + start.y);
  from[start.x * W + start.y] = -1;
  int found = -1;
  for (int qi = 0; qi < queue.size() && found == -1; qi++) {
    int cur = queue[qi], cx = cur / W, cy = cur % W;
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        int nx = cx + dx, ny = cy + dy;
        if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= W || ny >= W) {
          continue;
        }
        int n = nx * W + ny;
        if (from[n] != -2 || worldmap->get_altitude(nx, ny) > 0) {
          continue;
        }
        from[n] = cur;
        if (rl_dist(Point(nx, ny), goal) <= 1) {
          found = n;
        }
        queue.push_back(n);
      }
    }
  }
  if (found == -1) {
    add_msg("You can't find a way by sea to %s.", h.settlements[s].name.c_str());
    return false;
  }
  for (int n = found; n != -1 && from[n] != -1; n = from[n]) {
    course.insert(course.begin(), Point(n / W, n % W));
  }
  course_port = s;
  add_msg("<c=ltblue>You set a course for %s, %d leagues %s. Press any key to "
          "take the helm.<c=/>", h.settlements[s].name.c_str(),
          rl_dist(start, goal), direction_to(start, goal).c_str());
  return true;
}

bool Game::autopilot_step()
{
  if (course.empty()) {
    return false;
  }
  History &h = worldmap->history;
// Any key takes the helm back
  timeout(1);
  long ch = getch();
  timeout(-1);
  if (ch != ERR || !aboard) {
    course.clear();
    add_msg("You take the helm.");
    player->use_ap(player->action_points);
    return false;
  }
  if (course_port != -1 && port_here() == course_port) {
    course.clear();
    add_msg("<c=ltblue>The %s comes alongside %s.<c=/>", boat.name.c_str(),
            h.settlements[course_port].name.c_str());
    player->use_ap(player->action_points);
    return false;
  }
  Point here = player_world_tile();
  while (!course.empty() && course[0] == here) {
    course.erase(course.begin());
  }
  if (course.empty()) {
    player->use_ap(player->action_points);
    return false;
  }
// Steer for the middle of the next waypoint tile
  Tripoint goal(course[0].x * SUBMAP_SIZE + SUBMAP_SIZE / 2,
                course[0].y * SUBMAP_SIZE + SUBMAP_SIZE / 2, boat.pos.z);
  int dx = (goal.x > boat.pos.x) - (goal.x < boat.pos.x);
  int dy = (goal.y > boat.pos.y) - (goal.y < boat.pos.y);
  int tries[6][2] = { { dx, dy }, { dx, 0 }, { 0, dy },
                      { dx, -dy }, { -dx, dy }, { dy, dx } };
  for (int t = 0; t < 6; t++) {
    int tx = tries[t][0], ty = tries[t][1];
    if (tx == 0 && ty == 0) {
      continue;
    }
    int nx = player->pos.x + tx, ny = player->pos.y + ty;
    if (map->has_flag(TF_WATER, nx, ny, player->pos.z) &&
        !entities.entity_at(nx, ny, player->pos.z)) {
      player_move(tx, ty);
      return true;
    }
  }
  course.clear();
  add_msg("Something blocks the way. You take the helm.");
  player->use_ap(player->action_points);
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
    if (!c.overdue && time.get_turn() >= c.deadline) {
      c.overdue = true;
      change_standing(c.faction, -40, true);
      add_msg("<c=ltred>You've missed the deadline for %s bound for %s. %s "
              "will call you a thief.<c=/>",
              crates_of(c.crates, c.cargo).c_str(),
              h.settlements[c.to].name.c_str(),
              h.factions[c.faction].name.c_str());
    }
  }
  int p = port_here();
  if (p != last_port) {
    last_port = p;
    if (p != -1) {
      Hist_settlement &s = h.settlements[p];
      if (h.factions[s.faction].type == FACTION_BANDITS) {
        add_msg("You drift in to %s, a lair of %s. Press <c=yellow>P<c=/> if "
                "you've something to sell.", s.name.c_str(),
                h.factions[s.faction].name.c_str());
      } else {
        bool cargo = false;
        for (int i = 0; i < contracts.size(); i++) {
          cargo = cargo || (contracts[i].to == p);
        }
        add_msg("You come alongside %s harbor (%s). Press <c=yellow>P<c=/> "
                "to %s.", s.name.c_str(), h.factions[s.faction].name.c_str(),
                cargo ? "deliver your cargo" : "see the job board");
      }
    }
  }
}
