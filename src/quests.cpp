#include "game.h"
#include "history.h"
#include "monster.h"
#include "window.h"
#include "rng.h"
#include "item_type.h"
#include <algorithm>
#include <sstream>
#include <list>

/* Snakeskin: quests from islanders.
 *
 * Talk to someone (bump them and press t, or c / t at range) and ask for
 * work: each living settlement has one job going at a time, made from the
 * world around it -
 *   bounty   kill bandits from the nearest lair
 *   cull     put down the dead (zombies, or drowned at sea)
 *   courier  carry a letter to another harbor (paid there, on arrival)
 *   fetch    bring them things they're short of (bandages, water, ammo...)
 *   scout    go and look at the ruins of a dead settlement
 *   salvage  haul in floating crates
 * Kills, ruins and flotsam count as they happen; come back and talk to anyone
 * from that settlement to be paid.  Quests pay cash, standing and experience
 * (spend it with K) - with cargo contracts, they're where experience comes
 * from.  A quest past its deadline is dropped and costs a little standing.
 */

namespace {

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

const char* FIRST_NAMES[] = {
  "Mara", "Tomas", "Ines", "Bram", "Lio", "Hester", "Owen", "Sade", "Jory",
  "Petra", "Calum", "Wren", "Isak", "Noor", "Edda", "Rafe", "Tilde", "Moss",
  "Agnes", "Dov", "Kit", "Rosa", "Ansel", "Yara"
};

struct Fetch_kind
{
  const char* item;
  int min, max, value;
  const char* why;
};

const Fetch_kind FETCHES[] = {
  { "bandages",      2, 4, 25, "We've wounded and nothing to bind them with." },
  { "first aid kit", 1, 2, 70, "The healer's out of everything." },
  { "aspirin",       1, 2, 20, "Half the island's down with fever." },
  { "water",         3, 6, 10, "The cistern's gone brackish." },
  { "beans",         2, 4, 12, "The catch has been thin all season." },
  { "MRE (meat)",    2, 3, 20, "We've mouths to feed through the winter." },
  { "rope",          1, 2, 18, "The boats need rigging." },
  { "lighter",       1, 2, 15, "We can't keep the signal fire lit." },
  { "9mm",           1, 2, 40, "The watch is down to their last rounds." },
  { "00 shot",       1, 2, 40, "Something keeps coming up the beach at night." },
  { "hatchet",       1, 1, 35, "We need firewood cut before the storms." },
  { "tree branch",   5, 8,  4, "The smokehouse fire's out and the catch is spoiling." },
  { "wood plank",    3, 5, 10, "The palisade's rotting where the dead push on it." },
  { "rag",           6, 8,  3, "The healer's run out of anything to make dressings." }
};
const int NUM_FETCHES = sizeof(FETCHES) / sizeof(FETCHES[0]);
// What machinists mostly send you for
const Fetch_kind PARTS[] = {
  { "scrap metal",   8, 12,  5, "The furnace is lit and there's nothing to feed it." },
  { "steel bar",     2, 4,  16, "There's a crankshaft on the bench and no steel to finish it." },
  { "steel pipe",    2, 4,  18, "Every fuel line in the shop is weeping." },
  { "data cable",    2, 3,  14, "I've an engine that won't spark for want of good wire." },
  { "wrench",        1, 2,  26, "Somebody's walked off with the big wrenches. Again." },
  { "work gloves",   2, 3,  10, "Two burned hands this week already." }
};
const int NUM_PARTS = sizeof(PARTS) / sizeof(PARTS[0]);

// How many of a thing an item is: its charges (jerky, water) or its stack
int item_qty(Item &it)
{
  if (it.get_type() && it.get_type()->uses_charges()) return std::max(1, it.charges);
  return std::max(1, it.count);
}

// Snakeskin: what you're carrying of a thing, counting what's in bags and
// bottles ("plastic bag of beef jerky (6)" is 6 beef jerky)
int count_items(Player* p, const std::string &name)
{
  int n = 0;
  for (int i = 0; i < p->inventory.size(); i++) {
    Item &it = p->inventory[i];
    if (it.is_rotten() || (!it.contents.empty() && it.contents[0].is_rotten())) continue;
    if (it.get_name() == name) {
      n += item_qty(it);
    } else if (!it.contents.empty() && it.contents[0].get_name() == name) {
      n += item_qty(it.contents[0]);
    }
  }
  if (p->weapon.is_real() && p->weapon.get_name() == name) n += item_qty(p->weapon);
  return n;
}

// Hand n of them over: from stacks and charges first, emptying bags and
// bottles but leaving you the container
void take_items(Player* p, const std::string &name, int n)
{
  for (int i = p->inventory.size() - 1; i >= 0 && n > 0; i--) {
    Item &it = p->inventory[i];
    bool direct = (it.get_name() == name);
    bool inside = !direct && !it.contents.empty() && it.contents[0].get_name() == name;
    if (!direct && !inside) continue;
    Item &thing = direct ? it : it.contents[0];
    if (thing.is_rotten()) continue;           // Snakeskin: they don't want it spoiled
    bool charges = thing.get_type() && thing.get_type()->uses_charges();
    int have = item_qty(thing);
    if (have > n) {
      if (charges) thing.charges -= n; else thing.count -= n;
      n = 0;
    } else {
      n -= have;
      if (direct) p->inventory.erase(p->inventory.begin() + i);
      else it.contents.clear();
    }
  }
}

// Word-wrap for popups
std::string wrap_text(const std::string &text, int width)
{
  std::stringstream words(text), out;
  std::string word;
  int col = 0;
  while (words >> word) {
    if (col > 0 && col + 1 + word.size() > width) {
      out << "\n";
      col = 0;
    } else if (col > 0) {
      out << " ";
      col++;
    }
    out << word;
    col += word.size();
  }
  return out.str();
}

} // namespace

// For other files (port.cpp): how many of a thing you carry, bags included
int quest_item_count(Player* p, const std::string &name)
{
  return count_items(p, name);
}

void quest_take_items(Player* p, const std::string &name, int n)
{
  take_items(p, name, n);
}

// Snakeskin: retrieval quests keep their landmark in target_place as -10 - i
std::string quest_wrap(const std::string &text, int width)
{
  return wrap_text(text, width);
}

int quest_landmark(const Quest &q)
{
  return (q.type == QUEST_RETRIEVE && q.target_place <= -10) ? -10 - q.target_place : -1;
}

struct Retrieve_kind { const char* item; const char* pitch; };
const Retrieve_kind RETRIEVES[] = {
  { "battered logbook", "My brother went out to the old %s on %s for medicine. "
    "He never came back. His logbook will still be there - bring it home." },
  { "strongbox", "Before the Fall my family kept a strongbox at the %s on %s. "
    "Whatever's in it, half of it's yours." },
  { "medicine case", "The doctor took a case of medicine to the %s on %s when the "
    "dead came. We need it more than she does now." },
  { "tin of seed corn", "There's a tin of seed corn at the %s on %s - enough to "
    "plant a field. Bring it and we'll eat next winter." },
  { "bundle of photographs", "My mother's photographs are at the %s on %s. "
    "Everything else is gone. Please." },
};
const Retrieve_kind DRAWINGS =
  { "engine drawings", "There was a firm that built marine engines. Their man had the drawings with him "
    "when he holed up at the %s on %s. We could build from those." };
const int NUM_RETRIEVES = sizeof(RETRIEVES) / sizeof(RETRIEVES[0]);

// The settlement holding the island at this local position, or -1
int Game::settlement_at(Tripoint local)
{
  if (!worldmap) {
    return -1;
  }
  Tripoint a = to_absolute(local);
  Point wt(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
  int s = worldmap->history.settlement_near(worldmap->get_island_id(wt.x, wt.y), wt);
  if (s >= 0) return s;
// Snakeskin: a gate post or a pier can stand on a world tile that isn't the
// island's land (the harbor's sea side): take the living settlement next door
  History &h = worldmap->history;
  int best_d = 2;
  for (int i = 0; i < h.settlements.size(); i++) {
    if (h.settlements[i].state != SETTLEMENT_ALIVE) continue;
    int d = rl_dist(h.settlements[i].pos, wt);
    if (d < best_d) { best_d = d; s = i; }
  }
  return s;
}

// "6 wood planks", "8 tree branches"; names already plural or uncountable stay
static std::string fetch_noun(const std::string &t, int n)
{
  if (n <= 1) return t;
  if (t == "tree branch") return "tree branches";
  if (t == "wood plank" || t == "rope" || t == "rag" || t == "lighter" || t == "rock" ||
      t == "steel bar" || t == "steel pipe" || t == "data cable") return t + "s";
  if (t == "wrench") return "wrenches";
  return t;
}

std::string Game::quest_text(const Quest &q)
{
  History &h = worldmap->history;
  std::string place = (q.target_place >= 0 && q.target_place < h.settlements.size()) ?
                      h.settlements[q.target_place].name : "";
  switch (q.type) {
    case QUEST_BOUNTY:  return "Kill " + num(q.need) + " bandits (" +
                               num(q.have) + "/" + num(q.need) + ")";
    case QUEST_CULL:    return "Put down " + num(q.need) + " " + q.target +
                               (q.target == "drowned" ? "" : "s") + " (" +
                               num(q.have) + "/" + num(q.need) + ")";
    case QUEST_COURIER: return "Carry a letter to " + place;
    case QUEST_RAID:    return "Rob or sink " + num(q.need) + " merchant luggers (" +
                               num(q.have) + "/" + num(q.need) + ")";
    case QUEST_EXTORT:  return "Collect tribute from " + place;
    case QUEST_REACH: {
      if (q.target_place == -3) return "Sail into the storm belt";
      Hist_island* ti = h.get_island(q.target_place);
      return "Reach " + (ti ? ti->name : std::string("the island"));
    }
    case QUEST_HIT:     return "Kill " + num(q.need) + " of " +
                               (q.faction_target >= 0 ?
                                h.factions[q.faction_target].name : std::string("the islanders")) +
                               " (" + num(q.have) + "/" + num(q.need) + ")";
    default: break;
  }
  if (q.target_place == -2 && q.type == QUEST_FETCH) {
    return "Bring " + num(q.need) + " " + fetch_noun(q.target, q.need) + " (for a boat)";
  }
  switch (q.type) {
    case QUEST_FETCH:
      if (q.need > 1 && q.target.compare(0, 9, "crate of ") == 0) {
        return "Bring " + num(q.need) + " crates of " + q.target.substr(9);
      }
      return "Bring " + num(q.need) + " " + fetch_noun(q.target, q.need);
    case QUEST_SCOUT:   return "Look over the ruins of " + place;
    case QUEST_SALVAGE: return "Haul in " + num(q.need) + " floating crates (" +
                               num(q.have) + "/" + num(q.need) + ")";
    case QUEST_RETRIEVE: {
      int L = quest_landmark(q);
      if (L < 0 || L >= worldmap->landmarks.size()) return "Fetch the " + q.target;
      Hist_island* li = h.get_island(worldmap->landmarks[L].island);
      return "Fetch the " + q.target + " from the " + worldmap->landmark_name(L) +
             " on " + (li ? li->name : std::string("an island"));
    }
  }
  return "?";
}

// Make the job a settlement has going today
bool Game::make_quest(int s, Quest &q, int pref)
{
  History &h = worldmap->history;
  Hist_settlement &here = h.settlements[s];
  q = Quest();
  q.giver = s;
  q.faction = here.faction;
  unsigned int seed = s * 7919 + (time.get_turn() / DAYS(1)) * 104729;
  q.giver_name = FIRST_NAMES[seed % (sizeof(FIRST_NAMES) / sizeof(FIRST_NAMES[0]))];
  if (h.factions[here.faction].type == FACTION_BANDITS) q.giver_name = h.bandit_name(!one_in(3));
  q.deadline = time.get_turn() + DAYS(rng(3, 6));
// What's around: the nearest bandit lair, ruins, other harbors
  int lair = -1, lair_d = 9999, ruin = -1, ruin_d = 9999;
  std::vector<int> harbors;
  for (int o = 0; o < h.settlements.size(); o++) {
    Hist_settlement &t = h.settlements[o];
    int d = rl_dist(here.pos, t.pos);
// Snakeskin: only places your boat can get to without being pounded apart
    if (boat.exists && !sea_reachable(here.pos, t.pos, 1)) continue;
    if (t.state == SETTLEMENT_ALIVE && o != s) {
      if (h.factions[t.faction].type == FACTION_BANDITS) {
        if (d < lair_d) { lair_d = d; lair = o; }
      } else if (d >= 8 && d <= 70) {
        harbors.push_back(o);
      }
    } else if (t.state != SETTLEMENT_ALIVE && d <= 50 &&
               !ruins_searched.count(o)) {
      Hist_island* ri = h.get_island(t.island);
      if (ri && !h.resettled(o) && d < ruin_d) { ruin_d = d; ruin = o; }
    }
  }
// Abandoned places in reach, for retrieval jobs
  std::vector<int> places;
  for (int i = 0; i < worldmap->landmarks.size(); i++) {
    int d = rl_dist(here.pos, worldmap->landmarks[i].pos);
    if (boat.exists && !sea_reachable(here.pos, worldmap->landmarks[i].pos, 3)) continue;
    if (d >= 6 && d <= 70) places.push_back(i);
  }
// A bandit at a lair gets gang work
  if (h.factions[here.faction].type == FACTION_BANDITS) {
    return make_gang_quest(s, q);
  }
// pref: 0 anything, 1 a job at sea, 2 a job on this island
  int threat = island_zombies(here.island) >= 8 ? 1 : 0;   // Snakeskin: real dead, not lore
  std::vector<int> kinds;
  if (pref != 2) {
    if (lair != -1 && lair_d <= 60) kinds.push_back(QUEST_BOUNTY);
    if (lair != -1 && lair_d <= 80 && h.factions[here.faction].type == FACTION_MILITARY) {
      kinds.push_back(QUEST_BOUNTY);
      kinds.push_back(QUEST_BOUNTY);
    }
    kinds.push_back(QUEST_CULL);                    // drowned, at sea
    if (!harbors.empty()) kinds.push_back(QUEST_COURIER);
    if (ruin != -1) kinds.push_back(QUEST_SCOUT);
    kinds.push_back(QUEST_SALVAGE);
    if (!places.empty()) {
      kinds.push_back(QUEST_RETRIEVE);
      kinds.push_back(QUEST_RETRIEVE);
    }
  }
  if (pref != 1) {
    kinds.push_back(QUEST_FETCH);
    kinds.push_back(QUEST_FETCH);
    if (threat > 0) kinds.push_back(QUEST_CULL);  // zombies, on the island
  }
  if (kinds.empty()) kinds.push_back(QUEST_FETCH);
  q.type = kinds[rng(0, kinds.size() - 1)];
  int speech = player->skills.get_level(SKILL_SPEECH);
  switch (q.type) {
    case QUEST_BOUNTY:
      q.target = "bandit";
      q.target_place = lair;
      q.need = rng(2, 4);
      q.cash = 70 * q.need;
      q.xp = 45 * q.need;
      q.standing = 12;
      q.pitch = h.factions[h.settlements[lair].faction].name + " out of " +
                h.settlements[lair].name + " keep hitting our boats. Kill " +
                num(q.need) + " of their people - on the water or ashore.";
      break;
    case QUEST_CULL:
      q.target = (pref == 1) ? "drowned" :
                 (pref == 2 || threat > 0) ? (pref == 2 ? "zombie" :
                 (one_in(2) ? "zombie" : "drowned")) : "drowned";
      q.need = (q.target == "zombie") ? std::min((int)rng(4, 8), std::max(2, island_zombies(here.island) / 2)) : rng(3, 5);
      q.cash = 25 * q.need;
      q.xp = 20 * q.need;
      q.standing = 8;
      q.pitch = (q.target == "zombie") ?
        "The dead keep coming ashore in the night. Put down " + num(q.need) +
        " of them, anywhere - it all helps." :
        "Drowned have been clawing at our nets. Kill " + num(q.need) +
        " of them out on the water.";
      break;
    case QUEST_COURIER: {
      q.target_place = harbors[rng(0, harbors.size() - 1)];
      Hist_settlement &t = h.settlements[q.target_place];
      int d = rl_dist(here.pos, t.pos);
      q.need = 1;
      q.cash = 30 + d * 4;
      q.xp = 30 + d * 2;
      q.standing = 6;
      std::string where = t.name + " on " + h.islands[t.island].name + ", " +
                          num(d) + " leagues " + direction_to(here.pos, t.pos);
      const char* openers[] = {
        "I've a letter for my sister at ",
        "The council needs a sealed packet taken to ",
        "My son's been gone a year. This is for the harbor master at ",
        "There's a debt to settle, and the money's in this pouch. It goes to ",
        "Take this list of what we're short of to " };
      q.pitch = std::string(openers[rng(0, 4)]) + where + ". They'll pay "
                "you when it arrives.";
    } break;
    case QUEST_FETCH: {
      bool shop = h.factions[here.faction].type == FACTION_MACHINISTS && !one_in(4);
      const Fetch_kind &f = shop ? PARTS[rng(0, NUM_PARTS - 1)] : FETCHES[rng(0, NUM_FETCHES - 1)];
      q.target = f.item;
      q.need = rng(f.min, f.max);
      q.cash = f.value * q.need * 3 / 2;
      q.xp = 25 + 15 * q.need;
      q.standing = 10;
      q.deadline = 0;               // whenever you can
      q.pitch = std::string(f.why) + " Bring me " + num(q.need) + " " +
                f.item + " and I'll make it worth your while.";
    } break;
    case QUEST_RETRIEVE: {
      int L = places[rng(0, places.size() - 1)];
      Worldmap::Landmark &lm = worldmap->landmarks[L];
      const Retrieve_kind &r = h.factions[here.faction].type == FACTION_MACHINISTS && !one_in(3) ?
                               DRAWINGS : RETRIEVES[rng(0, NUM_RETRIEVES - 1)];
      int d = rl_dist(here.pos, lm.pos);
      Hist_island* li = h.get_island(lm.island);
      q.target = r.item;
      q.target_place = -10 - L;
      q.need = 1;
      q.have = 0;                   // 1 once it's been put in the building
      q.cash = (lm.difficulty == 1 ? 70 : lm.difficulty == 2 ? 160 : 320) + d * 2;
      q.xp = lm.difficulty == 1 ? 50 : lm.difficulty == 2 ? 110 : 200;
      q.standing = 10;
      q.deadline = 0;
      char buf[400];
      snprintf(buf, sizeof(buf), r.pitch, worldmap->landmark_name(L).c_str(),
               li ? li->name.c_str() : "an island");
      const char* warn[] = { "", " It's quiet out there, they say.",
                             " The dead are thick there - go armed.",
                             " Nobody who's gone there has come back. The pay's "
                             "to match." };
      q.pitch = std::string(buf) + " It's " + num(d) + " leagues " +
                direction_to(here.pos, lm.pos) + "." +
                warn[std::max(1, std::min(3, lm.difficulty))];
    } break;
    case QUEST_SCOUT: {
      Hist_settlement &r = h.settlements[ruin];
      q.target_place = ruin;
      q.need = 1;
      q.cash = 60 + ruin_d * 2;
      q.xp = 80;
      q.standing = 6;
      q.pitch = "Nobody's set foot in " + r.name + " on " +
                h.islands[r.island].name + " since " + num(r.ended) + ", " +
                num(ruin_d) + " leagues " + direction_to(here.pos, r.pos) +
                ". Go and see what's left, then come and tell me.";
    } break;
    default:
      q.type = QUEST_SALVAGE;
      q.need = rng(1, 2);
      q.cash = 50 * q.need;
      q.xp = 35 * q.need;
      q.standing = 6;
      q.pitch = "My cousin's boat went down off the reefs with everything "
                "aboard. Haul in " + num(q.need) + " floating crate" +
                (q.need > 1 ? "s" : "") + " - keep what's in them, I just "
                "want to know someone looked.";
      break;
  }
  q.cash = q.cash * (100 + 5 * speech) / 100;   // a good talker gets more
  return true;
}

// Gang work: raid the luggers, squeeze a harbor, or kill someone's people
bool Game::make_gang_quest(int s, Quest &q)
{
  History &h = worldmap->history;
  Hist_settlement &here = h.settlements[s];
  std::vector<int> marks, rivals;
  for (int o = 0; o < h.settlements.size(); o++) {
    Hist_settlement &t = h.settlements[o];
    if (o == s || t.state != SETTLEMENT_ALIVE) continue;
    int d = rl_dist(here.pos, t.pos);
    if (d > 60) continue;
    if (boat.exists && !sea_reachable(here.pos, t.pos, 1)) continue;
    if (h.factions[t.faction].type == FACTION_BANDITS) {
      if (t.faction != here.faction) rivals.push_back(o);
    } else {
      marks.push_back(o);
    }
  }
  std::vector<int> kinds;
  kinds.push_back(QUEST_RAID);
  kinds.push_back(QUEST_RAID);
  if (!marks.empty()) { kinds.push_back(QUEST_EXTORT); kinds.push_back(QUEST_HIT); }
  if (!rivals.empty()) kinds.push_back(QUEST_BOUNTY);
  q.type = kinds[rng(0, kinds.size() - 1)];
  switch (q.type) {
    case QUEST_RAID:
      q.need = rng(1, 3);
      q.cash = 60 * q.need;
      q.xp = 40 * q.need;
      q.standing = 10;
      q.pitch = "The luggers have got fat and careless. Take " + num(q.need) +
                " of them - their cargo, or the boat and all.";
      break;
    case QUEST_EXTORT: {
      q.target_place = marks[rng(0, marks.size() - 1)];
      Hist_settlement &t = h.settlements[q.target_place];
      int d = rl_dist(here.pos, t.pos);
      q.need = 1;
      q.cash = 50 + d * 2;
      q.xp = 60;
      q.standing = 10;
      q.pitch = t.name + " on " + h.islands[t.island].name + ", " + num(d) +
                " leagues " + direction_to(here.pos, t.pos) + ", hasn't paid us "
                "in a while. Go and remind them.";
    } break;
    case QUEST_HIT: {
      int o = marks[rng(0, marks.size() - 1)];
      q.faction_target = h.settlements[o].faction;
      q.target = "islander:" + num(q.faction_target);
      q.need = rng(2, 3);
      q.cash = 80 * q.need;
      q.xp = 50 * q.need;
      q.standing = 12;
      q.pitch = h.factions[q.faction_target].name + " hanged one of ours. Kill " +
                num(q.need) + " of their people - guards, fishermen, I don't care.";
    } break;
    default: {
      int o = rivals[rng(0, rivals.size() - 1)];
      q.type = QUEST_BOUNTY;
      q.target = "bandit";
      q.target_place = o;
      q.need = rng(2, 4);
      q.cash = 70 * q.need;
      q.xp = 45 * q.need;
      q.standing = 12;
      q.pitch = h.factions[h.settlements[o].faction].name + " out of " +
                h.settlements[o].name + " are fishing our waters. Kill " +
                num(q.need) + " of them.";
    }
  }
  q.cash = q.cash * (100 + 5 * player->skills.get_level(SKILL_SPEECH)) / 100;
  return true;
}

// Talking to an islander: news, work, or reporting back
void Game::talk_to_islander(Entity* ent)
{
  if (crew_ship.count(ent->uid)) {      // Snakeskin: a ship's crew
    ship_talk(ent);
    return;
  }
  if (ent->is_monster() && static_cast<Monster*>(ent)->type &&
      static_cast<Monster*>(ent)->type->name == "miner") {   // Snakeskin: the deep camps
    static const char* LINES[] = {
      "\"The seams run thin and red down here. Follow the rust and you'll find iron.\"",
      "\"Keep a light on. The rats come at the dark.\"",
      "\"There were more of us. Some went up and didn't come back. Some went deeper.\"",
      "\"The old workings go on for leagues. Timber's rotten in places - mind your head.\"",
      "\"The dead fall in through the shafts and crawl. Slow, but they don't stop.\"",
      "\"Spiders the size of dogs, past the pools. Don't go alone.\"",
      "\"Nobody taxes you down here. Nobody comes at all.\"",
      "\"Coal burns hotter than wood, and there's more of it than anyone could dig.\""
    };
    std::string who = capitalize(ent->get_name_to_player());
    std::string pname = known_name(ent);
    if (!pname.empty()) who = pname + ", " + ent->get_name_to_player();
    while (true) {
      long ch = popup_getkey("%s.\n\n  a) What's down here?\n  any other key: goodbye", who.c_str());
      if (ch != 'a') break;
      popup("%s", LINES[rng(0, 7)]);
    }
    return;
  }
  History &h = worldmap->history;
  int s = settlement_at(ent->pos);
  std::string who = ent->get_name_to_player();
  std::string pname = known_name(ent);    // Snakeskin: someone you know
  if (!pname.empty()) who = pname + ", " + who;
  bool alive = (s >= 0 && h.settlements[s].state == SETTLEMENT_ALIVE);
// Anything to report here?  Snakeskin: every finished job of this place,
// named by whose it is (anyone here takes the report)
  auto theirs = [&](const Quest &q) {       // a chapter's told at another of your harbors if its own is gone
    return q.giver == s || (q.story && h.settlements[q.giver].state != SETTLEMENT_ALIVE &&
                            h.settlements[s].faction == q.faction);
  };
  int ready = -1;
  std::string ready_line;
  int nready = 0;
  for (int i = 0; alive && i < quests.size(); i++) {
    Quest &q = quests[i];
    if (!theirs(q)) continue;
    if (q.done || ((q.type == QUEST_FETCH || q.type == QUEST_RETRIEVE) &&
                   count_items(player, q.target) >= q.need)) {
      if (ready == -1) ready = i;
      nready++;
      if (nready == 1) {
        if (q.story) {
          ready_line = "Tell " + leader_name() + " it's done";
        } else if (q.giver_uid >= 0 && q.giver_uid == ent->uid) {
          ready_line = "About that job - it's done";
        } else {
          ready_line = "About " + q.giver_name + "'s job - it's done";
        }
      }
    }
  }
  if (nready > 1) ready_line = "About those jobs - they're done";
  while (true) {
    std::string menu = capitalize(who) + ".\n\n  a) What's the news?\n";
    if (alive) menu += "  b) Any work going?\n";
    if (ready != -1) menu += "  c) " + ready_line + ".\n";
    bool story = alive && story_available(s);
    if (story) menu += "  d) " + leader_name() + " wants a word.\n";
    menu += "  e) Tell me about yourself.\n";
    if (alive) menu += "  f) What do you do here?\n";
    menu += "\n  any other key: goodbye";
    draw_all();
    long ch = popup_getkey("%s", menu.c_str());
    if (ch == 'a' || ch == 'A') {
      islander_rumour(ent);
      player->check_mission(MISSION_TALK, "islander");
      return;
    }
    if (alive && (ch == 'b' || ch == 'B')) {
      offer_quest(s, ent);
      return;
    }
    if (ready != -1 && (ch == 'c' || ch == 'C')) {
      for (int i = quests.size() - 1; i >= 0; i--) {     // every one that's done
        Quest &q = quests[i];
        if (!theirs(q)) continue;
        if (q.done || ((q.type == QUEST_FETCH || q.type == QUEST_RETRIEVE) &&
                       count_items(player, q.target) >= q.need)) {
          finish_quest(i);
        }
      }
      return;
    }
    if (story && (ch == 'd' || ch == 'D')) {
      story_offer(s);
      return;
    }
    if (ch == 'e' || ch == 'E') {
      ask_about_self(ent);
      return;
    }
    if (alive && (ch == 'f' || ch == 'F')) {
      ask_about_work(ent);
      return;
    }
    return;
  }
}

int outfitter_price(const std::string &item, int faction_type);   // market.cpp

// Snakeskin: the dead on an island - those still waiting in its spawns and
// those walking the loaded map
int Game::island_zombies(int island)
{
  if (!worldmap || island < 0) return 0;
  int n = 0;
  std::vector<Point> pts = worldmap->get_island_points(island);
  for (int i = 0; i < pts.size(); i++) {
    std::vector<Monster_spawn>* sp = worldmap->get_spawns(pts[i].x, pts[i].y);
    for (int k = 0; sp && k < sp->size(); k++) {
      if ((*sp)[k].genus && (*sp)[k].genus->name == "zombies") n += (*sp)[k].population;
    }
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (!e->is_monster() || e->dead) continue;
    Monster* m = static_cast<Monster*>(e);
    if (!m->type || !m->type->genus || m->type->genus->name != "zombies") continue;
    if (m->type->name == "drowned" || e->pos.z < 0) continue;      // nobody means those in the caves
    Tripoint a = to_absolute(e->pos);
    if (worldmap->get_island_id(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE) == island) n++;
  }
  return n;
}

// Woods or mangroves somewhere on it: branches lying about, trees to fell
bool Game::island_wooded(int island)
{
  if (!worldmap || island < 0) return false;
  std::vector<Point> pts = worldmap->get_island_points(island);
  int woods = 0;
  for (int i = 0; i < pts.size(); i++) {
    Worldmap_tile* t = worldmap->get_tile(pts[i].x, pts[i].y);
    if (!t || !t->terrain) continue;
    const std::string &n = t->terrain->name;
    if (n == "forest" || n == "deep forest" || n == "pine woods" || n == "wild orchard" ||
        n == "mangrove" || n == "burnt woods" || n == "mushroom forest") {
      woods++;
    }
  }
  return woods >= 2;
}

// Snakeskin: your first boat.  Whoever you ask has an old skiff going
// spare, and a job on this island they'll trade it for - one you can
// actually do here, with what the island has and what you can afford.
bool Game::make_first_boat_quest(int s, Quest &q)
{
  History &h = worldmap->history;
  Hist_settlement &here = h.settlements[s];
  q = Quest();
  q.giver = s;
  q.faction = here.faction;
  q.giver_name = FIRST_NAMES[rng(0, sizeof(FIRST_NAMES) / sizeof(FIRST_NAMES[0]) - 1)];
  if (h.factions[here.faction].type == FACTION_BANDITS) q.giver_name = h.bandit_name(!one_in(3));
  q.target_place = -2;                     // the reward is a boat
  q.cash = 0;
  q.xp = 60;
  q.standing = 10;
  q.deadline = 0;
  int ft = h.factions[here.faction].type;
  int dead = island_zombies(here.island);
  bool wooded = island_wooded(here.island);
  struct Afford {                          // ...and there's that much on the shelves
    Game* game;
    int s, ft, cash;
    bool operator()(const char* item, int n) const {
      int p = outfitter_price(item, ft);
      return p > 0 && cash >= p * n && game->outfitter_left(s, item) >= n;
    }
  } afford = { this, s, ft, cash };
  bool axe = best_quality("chopping") >= 2 || afford("hatchet", 1);
  std::vector<int> kinds;
  if (afford("wood plank", 6) || (wooded && axe)) kinds.push_back(0);
  if (afford("rope", 3) || afford("rag", 18) || wooded) kinds.push_back(1);
  if (afford("bandages", 10) || afford("rag", 15)) kinds.push_back(2);
  if (afford("beef jerky", 14)) kinds.push_back(3);
  if (wooded) kinds.push_back(4);
  if (dead >= 6) { kinds.push_back(5); kinds.push_back(5); }
  kinds.push_back(6);                      // stones off the beach: always
  int k = kinds[rng(0, kinds.size() - 1)];
  switch (k) {
    case 0:
      q.type = QUEST_FETCH; q.target = "wood plank"; q.need = 6;
      q.pitch = "My old skiff's sound, but her bottom boards are rotten. "
                "Bring me 6 wood planks - fell a couple of trees and split the "
                "logs, or buy them - and she's yours.";
      break;
    case 1:
      q.type = QUEST_FETCH; q.target = "rope"; q.need = 3;
      q.pitch = "The skiff needs new lines before she'll sail. Bring me 3 "
                "ropes - plait them from rags if you've no money - and she's "
                "yours.";
      break;
    case 2:
      q.type = QUEST_FETCH; q.target = "bandages"; q.need = 10;
      q.pitch = "My boy cut his leg to the bone on the reef. Bring me 10 "
                "bandages - rags will do, if you tear them right - and you "
                "can have his skiff. He won't be sailing for a while.";
      break;
    case 3:
      q.type = QUEST_FETCH; q.target = "beef jerky"; q.need = 14;
      q.pitch = "We've had no catch in a week. Bring me 14 strips of jerky "
                "from the harbor stores and I'll let my old skiff go.";
      break;
    case 4:
      q.type = QUEST_FETCH; q.target = "tree branch"; q.need = 8;
      q.pitch = "I need firewood for the smokehouse before the weather turns. "
                "Bring me 8 tree branches - there's timber all over the "
                "island - and the skiff on the beach is yours.";
      break;
    case 6:
      q.type = QUEST_FETCH; q.target = "rock"; q.need = 10;
      q.pitch = "My nets keep lifting off the bottom. Bring me 10 rocks for "
                "sinkers - the beach is covered in them - and the old skiff's "
                "yours.";
      break;
    default:
      q.type = QUEST_CULL; q.target = "zombie"; q.need = std::min(3, std::max(1, dead / 2));
      q.pitch = "The dead keep coming over the fence at night. Put down " +
                num(q.need) + " of them and you can have my old skiff - I'm "
                "too old to row her anyway.";
      break;
  }
  return true;
}

bool Game::quest_accepted(int s, const Quest &q)
{
  std::stringstream ss;
  ss << q.giver_name << " of " << worldmap->history.settlements[s].name << ":\n\n" <<
        wrap_text("\"" + q.pitch + "\"", 60) << "\n\n";
  if (q.target_place == -2) {
    ss << "Pays: an old skiff, the Gull";
  } else {
    ss << "Pays $" << q.cash << ", " << q.xp << " experience";
    if (q.deadline > 0) ss << ", within " << (q.deadline - time.get_turn()) / HOURS(24) << " days";
  }
  ss << ".\n\nTake the job? (y/n)";
  draw_all();
  long ch = popup_getkey("%s", ss.str().c_str());
  return ch == 'y' || ch == 'Y';
}

const int SWAP_AFTER = HOURS(3);      // how long you try a job before they'll hear of another

// A job you can't get done, handed back for a different one.  False: too soon, or it's finished
bool Game::swap_quest(int s, Entity* ent, int qi)
{
  Quest old = quests[qi];
  if (old.done || old.story || time.get_turn() - old.taken < SWAP_AFTER) return false;
  draw_all();
  long ch = popup_getkey("\"%s. No luck with it?\"\n\n  a) No. Is there anything else?\n"
                         "  any other key: I'm still on it", quest_text(old).c_str());
  if (ch != 'a' && ch != 'A') return true;
  Quest q;
  bool other = false;
  for (int tries = 0; tries < 40 && !other; tries++) {
    if (old.target_place == -2) make_first_boat_quest(s, q);
    else make_quest(s, q, 0);
    other = q.type != old.type || (q.target != old.target && q.type == QUEST_FETCH);
  }
  if (!other) {
    add_msg("\"That's all there is.\"");
    return true;
  }
  if (ent) q.giver_name = person(ent).name;
  if (!quest_accepted(s, q)) {
    add_msg("\"Then the old one stands.\"");
    return true;
  }
  q.taken = time.get_turn();
  q.giver_uid = ent ? ent->uid : -1;
  if (ent) person(ent).known = true;
  if (old.giver_uid >= 0 && old.giver_uid == quest_mark_uid) quest_mark_uid = -1;
  quests[qi] = q;
  if (q.target_place != -2) mark_place(q.target_place);
  if (quest_landmark(q) >= 0) mark_spot(worldmap->landmarks[quest_landmark(q)].pos);
  add_msg("<c=ltcyan>New quest from %s of %s: %s.<c=/>", q.giver_name.c_str(),
          worldmap->history.settlements[s].name.c_str(), quest_text(q).c_str());
  return true;
}

// The dead of an island can run out before you've had your share: guards shoot them too.  The job asks for
// no more than there are, and it's done when there are none
void Game::check_culls()
{
  if (time.get_turn() % 10) return;
  History &h = worldmap->history;
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    if (q.type != QUEST_CULL || q.target != "zombie" || q.done || q.story) continue;
    Hist_settlement &set = h.settlements[q.giver];
    int left = island_zombies(set.island);
    if (q.have + left >= q.need) continue;
    int share = std::max(50, (q.have + left) * 100 / q.need);          // paid for what there was to do
    q.cash = q.cash * share / 100;
    if (q.have + left > 0) q.need = q.have + left;
    if (left > 0) {
      add_msg("<c=ltcyan>Others have put down some of the dead. %s.<c=/>", quest_text(q).c_str());
      continue;
    }
    q.have = q.need;
    q.done = true;
    add_msg("<c=ltcyan>None of the dead are left on %s. Go back to %s and tell them.<c=/>",
            h.islands[set.island].name.c_str(), set.name.c_str());
  }
}

void Game::offer_quest(int s, Entity* ent)
{
// No boat yet: the job on offer earns you one
  if (!boat.exists) {
    for (int i = 0; i < quests.size(); i++) {
      if (quests[i].target_place == -2) {
        if (swap_quest(s, ent, i)) return;
        add_msg("\"Finish the job for %s first - the skiff's waiting.\"",
                quests[i].giver_name.c_str());
        return;
      }
    }
    Quest q;
    make_first_boat_quest(s, q);
    if (ent) q.giver_name = person(ent).name;   // Snakeskin: whoever you asked
    if (quest_accepted(s, q)) {
      q.taken = time.get_turn();
      q.giver_uid = ent ? ent->uid : -1;
      if (ent) person(ent).known = true;
      quests.push_back(q);
      add_msg("<c=ltcyan>New quest from %s: %s.<c=/>",
              q.giver_name.c_str(), quest_text(q).c_str());
    } else {
      add_msg("\"Suit yourself. You'll not get far swimming.\"");
    }
    return;
  }
  History &h = worldmap->history;
  Hist_settlement &set = h.settlements[s];
  if (get_standing(set.faction) <= -15) {
    add_msg("\"Work? Not for the likes of you.\"");
    return;
  }
  if (holds_stolen(set.faction)) {
    add_msg("\"Settle up for the cargo you took first.\"");
    return;
  }
// Snakeskin: a storyline chapter doesn't count; whoever gave you a job wants
// it done first, and a place has work for two of your jobs at once
  int open_here = 0, oldest = -1;
  for (int i = 0; i < quests.size(); i++) {
    if (quests[i].giver != s || quests[i].story || quests[i].target_place == -2) continue;
    if (ent && quests[i].giver_uid >= 0 && quests[i].giver_uid == ent->uid) {
      if (swap_quest(s, ent, i)) return;
      add_msg("\"You've still got my last job: %s.\"",
              quest_text(quests[i]).c_str());
      return;
    }
    open_here++;
    if (!quests[i].done && (oldest < 0 || quests[i].taken < quests[oldest].taken)) oldest = i;
  }
  if (open_here >= 2) {
    if (oldest >= 0 && swap_quest(s, ent, oldest)) return;
    add_msg("\"You've enough of our work on already.\"");
    return;
  }
  int regular = 0;
  for (int i = 0; i < quests.size(); i++) {
    if (!quests[i].story) regular++;
  }
  if (regular >= 5) {
    if (oldest >= 0 && swap_quest(s, ent, oldest)) return;
    add_msg("\"You look like you've enough on your plate.\"");
    return;
  }
  int day = time.get_turn() / DAYS(1);
  if (quest_taken_day.count(s) && quest_taken_day[s] / 4 == day &&
      quest_taken_day[s] % 4 >= 2) {
    add_msg("\"Nothing more today. Come back tomorrow.\"");
    return;
  }
  draw_all();
  int pref = 0;
  if (h.factions[set.faction].type != FACTION_BANDITS) {
    long pick = popup_getkey("\"What kind of work are you after?\"\n\n"
                             "  a) a job on the water - bounties, letters, "
                             "salvage, scouting\n"
                             "  b) a job here on the island - supplies, "
                             "firewood, the dead\n"
                             "  c) whatever needs doing\n\n"
                             "  any other key: never mind");
    pref = (pick == 'a') ? 1 : (pick == 'b') ? 2 : (pick == 'c') ? 0 : -1;
    if (pref == -1) return;
  }
  Quest q;
  make_quest(s, q, pref);
  if (ent) q.giver_name = person(ent).name;     // Snakeskin: whoever you asked
  if (quest_accepted(s, q)) {
    q.taken = time.get_turn();
    q.giver_uid = ent ? ent->uid : -1;
    if (ent) person(ent).known = true;
    quests.push_back(q);
    if (quest_taken_day.count(s) && quest_taken_day[s] / 4 == day) {
      quest_taken_day[s]++;                // jobs taken here today (2 a day)
    } else {
      quest_taken_day[s] = day * 4 + 1;
    }
    mark_place(q.target_place);
    if (quest_landmark(q) >= 0) mark_spot(worldmap->landmarks[quest_landmark(q)].pos);
    add_msg("<c=ltcyan>New quest from %s of %s: %s.<c=/>", q.giver_name.c_str(),
            set.name.c_str(), quest_text(q).c_str());
  } else {
    add_msg("\"Suit yourself.\"");
  }
}

void Game::finish_quest(int i)
{
  History &h = worldmap->history;
  Quest q = quests[i];
  if (q.type == QUEST_FETCH || q.type == QUEST_RETRIEVE) {
    take_items(player, q.target, q.need);
  }
  if (q.giver_uid >= 0 && q.giver_uid == quest_mark_uid) quest_mark_uid = -1;
  quests.erase(quests.begin() + i);
  pay_quest(q, "\"" + std::string(q.type == QUEST_SCOUT ? "So that's what's "
            "left of it. Thank you." : "That's a weight off. Here.") + "\"");
}

void Game::pay_quest(const Quest &q, const std::string &line)
{
  History &h = worldmap->history;
  player->practice_skill(SKILL_SPEECH, 4 + q.xp / 20);    // Snakeskin: settling up trains it
  if (q.target_place == -2 && boat.exists && boat.cls != BOAT_RAFT) {
    cash += 150;                          // you found a boat yourself: money instead
    change_standing(q.faction, q.standing, false);
    add_msg("<c=ltgreen>%s You've a boat already, so %s pays you instead: +$150.<c=/>",
            line.c_str(), q.giver_name.c_str());
    player->gain_experience(q.xp);
    return;
  }
  if (q.target_place == -2) {             // the first boat (a raft gets left on the beach)
    boat = Boat();
    boards.clear();      // boards drawn up boatless knew nothing of what she can reach
    if (!place_boat_near_player()) {
      boat.exists = true;
      boat.pos = to_absolute(player->pos);
    }
    change_standing(q.faction, q.standing, false);
    if (q.giver_uid == -2) {               // Snakeskin: the giver died
      add_msg("<c=ltgreen>\"%s would have wanted you to have her.\" You're handed "
              "the tiller of an old skiff: the Gull. She's yours - moored just "
              "offshore.<c=/>", q.giver_name.c_str());
    } else {
      add_msg("<c=ltgreen>%s %s hands you the tiller of an old skiff: the "
              "Gull. She's yours - moored just offshore.<c=/>", line.c_str(),
              q.giver_name.c_str());
    }
    add_msg("The harbor job board (P) has work now.");
    player->gain_experience(q.xp);
    return;
  }
  cash += q.cash;
  change_standing(q.faction, q.standing, false);
  if (q.story) {
    add_msg("<c=ltgreen>%s %s: +$%d.<c=/>", line.c_str(), q.giver_name.c_str(), q.cash);
    player->gain_experience(q.xp);
    story_chapter_done(q);
    return;
  }
  if (one_in(4)) {                        // and a little something extra
    const char* tins[] = { "tin of red paint", "tin of blue paint", "tin of green paint", "tin of yellow paint", "tin of white paint", "tin of purple paint", "tin of black paint" };
    Item_type* t = ITEM_TYPES.lookup_name(tins[rng(0, 6)]);
    if (t) {
      Item it(t);
      if (!player->add_item(it)) map->add_item(it, player->pos);
      add_msg("\"Here - we've no use for it.\" They hand you a %s.",
              it.get_name().c_str());
    }
  }
  add_msg("<c=ltgreen>%s Quest done for %s of %s: +$%d.<c=/>", line.c_str(),
          q.giver_name.c_str(), h.settlements[q.giver].name.c_str(), q.cash);
  player->gain_experience(q.xp);
}

// A kill, a crate hauled in, a ruin reached, a harbor made: move quests on
void Game::quest_event(int type, const std::string &target, int place)
{
  History &h = worldmap->history;
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    if (q.done) continue;
    bool hit = false;
    if (type == QUEST_BOUNTY && (q.type == QUEST_BOUNTY || q.type == QUEST_CULL ||
                                 q.type == QUEST_HIT) &&
        q.target == target) {
      hit = true;
    } else if (type == QUEST_RAID && q.type == QUEST_RAID) {
      hit = true;
    } else if (type == QUEST_EXTORT && q.type == QUEST_EXTORT &&
               q.target_place == place) {
      hit = true;
    } else if (type == QUEST_SALVAGE && q.type == QUEST_SALVAGE) {
      hit = true;
    } else if (type == QUEST_SCOUT && q.type == QUEST_SCOUT &&
               q.target_place == place) {
      hit = true;
    } else if (type == QUEST_COURIER && q.type == QUEST_COURIER &&
               q.target_place == place) {
// The letter's arrived: paid here and now
      Quest done = q;
      quests.erase(quests.begin() + i);
      i--;
      pay_quest(done, "You hand " + done.giver_name + "'s letter to the harbor "
                "master.");
      continue;
    }
    if (!hit) continue;
    q.have++;
    if (q.have >= q.need) {
      q.done = true;
      add_msg("<c=ltcyan>Quest ready: %s. Go back to %s and tell them.<c=/>",
              quest_text(q).c_str(), h.settlements[q.giver].name.c_str());
    } else {
      add_msg("<c=ltcyan>%s.<c=/>", quest_text(q).c_str());
    }
  }
}

// Every turn: quests past their deadline are dropped
void Game::check_quests()
{
  History &h = worldmap->history;
  find_lost_givers();
  check_culls();
// Retrieval: once you're ashore at the place, the thing is in its main building
  Point wt = player_world_tile();
  for (int i = 0; i < quests.size() && !aboard; i++) {
    Quest &q = quests[i];
    int L = quest_landmark(q);
    if (L < 0 || L >= worldmap->landmarks.size() || q.have != 0) continue;
    Worldmap::Landmark &lm = worldmap->landmarks[L];
    if (rl_dist(wt, lm.pos) > 1) continue;
    Item_type* type = ITEM_TYPES.lookup_name(q.target);
    if (!type) continue;
// Somewhere on the building's floor
    Tripoint origin = to_local(Tripoint(lm.pos.x * SUBMAP_SIZE, lm.pos.y * SUBMAP_SIZE,
                                        player->pos.z));
    Tripoint spot(-1, -1, -1);
    for (int tries = 0; tries < 400 && spot.x < 0; tries++) {
      Tripoint t(origin.x + rng(2, SUBMAP_SIZE - 3), origin.y + rng(2, SUBMAP_SIZE - 3),
                 player->pos.z);
      std::string ter = map->get_name(t);
      bool indoors = ter.find("floor") != std::string::npos;
      if (!map->has_flag(TF_WATER, t) && player->can_move_to(map, t.x, t.y) &&
          (indoors || tries > 300)) {
        spot = t;
      }
    }
    if (spot.x < 0) continue;
    Item it(type);
    map->add_item(it, spot);
    q.have = 1;
    add_msg("<c=ltcyan>If the %s is anywhere, it's in the %s here.<c=/>",
            q.target.c_str(), worldmap->get_name(lm.pos.x, lm.pos.y).c_str());
  }
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    if (!q.done && q.deadline > 0 && time.get_turn() > q.deadline) {
      add_msg("<c=yellow>You ran out of time on %s's job (%s). %s are "
              "disappointed.<c=/>", q.giver_name.c_str(),
              quest_text(q).c_str(), h.factions[q.faction].name.c_str());
      change_standing(q.faction, -5, false);
      quests.erase(quests.begin() + i);
      i--;
    }
  }
}

// One line per quest, for the HUD and the J screen
// Snakeskin: the islander who gave a quest, if they're on the loaded map
Entity* Game::quest_giver(const Quest &q)
{
  if (q.giver_uid < 0) return NULL;
  Entity* e = entities.lookup_uid(q.giver_uid);
  return (e && !e->dead) ? e : NULL;
}

int Game::quest_giver_of(Entity* ent)
{
  if (!ent) return -1;
  for (int i = 0; i < quests.size(); i++) {
    if (quests[i].giver_uid >= 0 && quests[i].giver_uid == ent->uid) return i;
  }
  return -1;
}

bool Game::on_loaded_map(Tripoint p)
{
  return p.x >= 0 && p.y >= 0 && p.x < MAP_SIZE * SUBMAP_SIZE && p.y < MAP_SIZE * SUBMAP_SIZE;
}

// Snakeskin: whoever gave you work has died.  The job stands: anyone in their
// settlement will take it off your hands (giver_uid -2 marks it).
void Game::giver_died(Entity* ent, bool seen)
{
  if (!ent) return;
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    if (q.giver_uid < 0 || q.giver_uid != ent->uid) continue;
    q.giver_uid = -2;
    if (quest_mark_uid == ent->uid) quest_mark_uid = -1;
    if (seen) {
      add_msg("<c=yellow>%s, who gave you work, is dead.<c=/>", q.giver_name.c_str());
    }
  }
}

// Snakeskin: a giver who has gone missing - off the loaded map, or lost to a
// reload (giver_uid -3) - is back in their settlement when you are: somewhere
// in it, out of your sight if there's room.
void Game::find_lost_givers()
{
  if (aboard || !worldmap || !map || !player) return;
  History &h = worldmap->history;
  int here = -1;
  bool looked = false;
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    if (q.story || q.giver_uid == -1 || q.giver_uid == -2) continue;
    if (q.giver < 0 || q.giver >= h.settlements.size() ||
        h.settlements[q.giver].state != SETTLEMENT_ALIVE) continue;
    Entity* g = quest_giver(q);
    if (g && on_loaded_map(g->pos)) continue;          // about
    if (!looked) {
      here = settlement_at(player->pos);
      looked = true;
    }
    if (here != q.giver) continue;
// Somewhere in the settlement, 6-24 tiles off, unseen if possible
    Tripoint spot(-1, -1, -1);
    for (int tries = 0; tries < 600 && spot.x < 0; tries++) {
      Tripoint t(player->pos.x + rng(-24, 24), player->pos.y + rng(-24, 24), player->pos.z);
      if (!on_loaded_map(t) || rl_dist(t, player->pos) < 6) continue;
      if (map->move_cost(t.x, t.y, t.z) <= 0 || map->has_flag(TF_WATER, t) ||
          entities.entity_at(t) || boat_occupies(t)) continue;
      if (settlement_at(t) != q.giver) continue;
      if (tries < 450 && player->can_see(map, t)) continue;
      spot = t;
    }
    if (spot.x < 0) continue;
    if (g) {                                           // wandered off the map
      Tripoint from = g->pos;
      g->pos = spot;
      entities.index_moved(g, from);
      continue;
    }
    bool bandit = h.factions[h.settlements[q.giver].faction].type == FACTION_BANDITS;
    Monster_type* mt = MONSTER_TYPES.lookup_name(bandit ? "bandit" : "settler");
    if (!mt) continue;
    Monster* mon = new Monster(mt);
    mon->pos = spot;
    entities.add_entity(mon);
    Person p;
    std::map<int, Person>::iterator old = people_known.find(q.giver_uid);
    if (q.giver_uid >= 0 && old != people_known.end()) {
      p = old->second;
      people_known.erase(old);
    } else {
      p.male = islander_male(mon->uid, bandit ? "other" : "settler");
    }
    p.name = q.giver_name;
    p.known = true;
    people_known[mon->uid] = p;
    q.giver_uid = mon->uid;
  }
}

// Snakeskin: someone standing where nobody can stand - deep water, a wall -
// who isn't a swimmer or on a ship's deck (left behind when a ship went, a
// gate post whose pier is gone) wades to the nearest dry tile.  Nobody near
// enough: they drown.
void Game::unstick_people()
{
  if (!map || !player) return;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e == player || e->dead || !e->is_monster()) continue;
    if (crew_ship.count(e->uid) && !crew_ashore(e->uid)) continue;    // on deck
    if (ship_covering(e->pos) != -1) continue;                         // a deck
    if (!on_loaded_map(e->pos)) continue;
    Entity_AI ai = e->get_AI();
    if (ai.uses_feature(PATHFEAT_SWIMS) || ai.uses_feature(PATHFEAT_WATER_ONLY)) continue;
    if (map->move_cost(e->pos.x, e->pos.y, e->pos.z) > 0) continue;
    Tripoint best(-1, -1, -1);
    for (int r = 1; r <= 8 && best.x < 0; r++) {
      for (int dx = -r; dx <= r && best.x < 0; dx++) {
        for (int dy = -r; dy <= r && best.x < 0; dy++) {
          if (std::max(abs(dx), abs(dy)) != r) continue;
          Tripoint t(e->pos.x + dx, e->pos.y + dy, e->pos.z);
          if (on_loaded_map(t) && e->can_move_to(map, t.x, t.y, t.z)) best = t;
        }
      }
    }
    if (best.x >= 0) {
      Tripoint from = e->pos;
      e->pos = best;
      entities.index_moved(e, from);
    } else {
      e->dead = true;
      e->killed_by_player = false;
    }
  }
}

std::vector<std::string> Game::quest_lines()
{
  std::vector<std::string> ret;
  History &h = worldmap->history;
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    std::string line = quest_text(q);
    if (q.done) {
      line = "<c=ltgreen>" + line + " - back to " +
             h.settlements[q.giver].name + "<c=/>";
    } else if ((q.type == QUEST_FETCH || q.type == QUEST_RETRIEVE) &&
               count_items(player, q.target) >= q.need) {
      line = "<c=ltgreen>" + line + " - you have them; back to " +
             h.settlements[q.giver].name + "<c=/>";
    } else {
      line += " <c=dkgray>(" + h.settlements[q.giver].name + ")<c=/>";
    }
    ret.push_back(line);
  }
  return ret;
}
