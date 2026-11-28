#include "game.h"
#include "history.h"
#include "monster.h"
#include "window.h"
#include "rng.h"
#include <sstream>

/* Snakeskin: the people on the islands.
 *
 * Settlers and guards (genus "people") live in villages around harbors;
 * bandits (genus "bandits") in camps.  Islanders are friendly unless you're
 * hostile with the faction that holds their island - then guards shoot.
 * Walking into an islander lets you talk (rumours drawn from the chronicle)
 * or attack them, which costs you dearly with their faction.
 */

namespace {

std::string genus_of(Entity* ent)
{
  if (!ent || !ent->is_monster()) {
    return "";
  }
  Monster* mon = static_cast<Monster*>(ent);
  return (mon->type && mon->type->genus) ? mon->type->genus->name : "";
}

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

} // namespace

// Islanders you can talk to: people, and bandits of a gang that'll have you
bool is_islander(Entity* ent)
{
  std::string g = genus_of(ent);
  if (g == "people") return true;
  return g == "bandits" && !static_cast<Monster*>(ent)->angry &&
         GAME.gang_friendly_at(ent->pos);
}

// Islanders: enemies are anything not of their people, and the player only
// if the player is hostile with the faction holding this island.
bool Monster::is_enemy(Entity* ent)
{
  if (!ent || ent->uid == uid) {
    return false;
  }
  if (genus_of(this) == "people") {
    if (ent->is_player()) {
      return angry || GAME.people_hostile_at(pos);
    }
    return genus_of(ent) != "people";
  }
  if (type && type->name == "merchant lugger") {
    return false;             // a merchant runs; she never fights
  }
  if (genus_of(this) == "bandits" && ent->is_player()) {
    return angry || !GAME.gang_friendly_at(pos);
  }
  return Entity::is_enemy(ent);
}

// The faction holding the island at this local position, or -1
int Game::faction_at(Tripoint local)
{
  if (!worldmap) {
    return -1;
  }
  Tripoint a = to_absolute(local);
  int id = worldmap->get_island_id(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
  Hist_island* isl = worldmap->history.get_island(id);
  int s = worldmap->history.settlement_near(id, Point(a.x / SUBMAP_SIZE,
                                                      a.y / SUBMAP_SIZE));
  if (!isl || s == -1) {
    return -1;
  }
  return worldmap->history.settlements[s].faction;
}

bool Game::people_hostile_at(Tripoint local)
{
  int fac = faction_at(local);
  return fac >= 0 && get_standing(fac) <= -40;
}

// Walking into a friendly islander.  Returns true if the move is used up
// (talked, or decided against it); false means go ahead and attack.
bool Game::meet_islander(Entity* ent)
{
  int fac = faction_at(ent->pos);
  History &h = worldmap->history;
  std::string who = ent->get_name_to_player();
  draw_all();
  long ch = popup_getkey("%s.  (t)alk   (a)ttack   any other key: leave them be",
                         who.c_str());
  if (ch == 't' || ch == 'T') {
    talk_to_islander(ent);
    player->use_ap(100);
    return true;
  }
  if (ch == 'a' || ch == 'A') {
    std::string fname = fac >= 0 ? h.factions[fac].name : "their people";
    if (query_yn("Attack %s? %s won't forgive it.", who.c_str(),
                 fname.c_str())) {
      if (ent->is_monster()) {
        static_cast<Monster*>(ent)->angry = true;
      }
      provoke_islanders(ent->pos);
      return false;
    }
  }
  return true;
}

void Game::add_grudge(int faction, int kind)
{
  if (faction < 0) {
    return;
  }
  if (faction >= grudge.size()) {
    grudge.resize(faction + 1, 0);
  }
  grudge[faction] |= kind;
}

// What a faction calls you, by what you did to them.  form 0: what they
// hail you as ("thief"); 1: why the harbor's shut to you; 2: what a fine is
// for.
std::string Game::grudge_text(int faction, int form)
{
  int g = (faction >= 0 && faction < grudge.size()) ? grudge[faction] : 0;
  bool theft = g & GRUDGE_THEFT, blood = g & GRUDGE_BLOOD,
       damage = g & GRUDGE_DAMAGE;
  if (form == 0) {
    return (theft && blood) ? "murdering thief" : blood ? "murderer" :
           (theft && damage) ? "thieving vandal" : theft ? "thief" :
           damage ? "vandal" : "outlaw";
  }
  std::vector<std::string> what;
  if (form == 1) {
    if (theft) what.push_back("Thieves");
    if (blood) what.push_back(what.empty() ? "Killers" : "killers");
    if (damage) what.push_back(what.empty() ? "Vandals" : "vandals");
    if (what.empty()) return "Their friends' enemies aren't welcome";
  } else {
    if (theft) what.push_back("your thefts");
    if (blood) what.push_back("the blood you spilled");
    if (damage) what.push_back("the damage you did");
    if (what.empty()) return "your crimes against their friends";
  }
  std::string s;
  for (int i = 0; i < what.size(); i++) {
    if (i > 0) s += (i == what.size() - 1) ? " and " : ", ";
    s += what[i];
  }
  return form == 1 ? s + " aren't welcome" : s;
}

// You drew blood on an island: its faction turns on you, and every islander
// within earshot takes up the fight (or runs, if they're hurt).
void Game::provoke_islanders(Tripoint where)
{
  int fac = faction_at(where);
  add_grudge(fac, GRUDGE_BLOOD);
  if (fac >= 0 && get_standing(fac) > -60) {
    change_standing(fac, -60 - get_standing(fac), true);
    add_msg("<c=ltred>%s turn on you!<c=/>",
            worldmap->history.factions[fac].name.c_str());
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (is_islander(e) && rl_dist(e->pos, where) <= 30) {
      static_cast<Monster*>(e)->angry = true;
    }
  }
}

void Game::islander_rumour(Entity* ent)
{
  History &h = worldmap->history;
  int fac = faction_at(ent->pos);
  Tripoint a = to_absolute(ent->pos);
  Point here(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
  Hist_island* isl = h.get_island(worldmap->get_island_id(here.x, here.y));
  int near_s = isl ? h.settlement_near(isl->id, here) : -1;
  std::string place = (near_s != -1) ? h.settlements[near_s].name :
                                       "these islands";
  std::string who = ent->get_name_to_player();
  bool guard = (ent->get_name() == "guard");

  std::vector<std::string> lines;
  if (fac >= 0) {
    lines.push_back("\"Welcome to " + place + ". We're " + h.factions[fac].name +
                    " here.\"");
    if (guard) {
      lines.push_back("\"Keep your weapons down in " + place + " and we'll get "
                      "along fine.\"");
    }
    lines.push_back("\"The harbor master posts work on the job board, if "
                    "you've a boat and a strong back.\"");
  }
// Rumours: something from the chronicle about this place or its people
  std::string fkey = (fac >= 0 ? h.factions[fac].name : std::string("@@"));
  if (fkey.compare(0, 4, "the ") == 0) {
    fkey = fkey.substr(4);
  }
  std::vector<int> about;
  for (int i = 0; i < h.events.size(); i++) {
    const std::string &t = h.events[i].text;
    if ((fac >= 0 && t.find(fkey) != std::string::npos) ||
        t.find(place) != std::string::npos) {
      about.push_back(i);
    }
  }
  if (!about.empty()) {
    int e = about[rng(std::max(0, (int)about.size() - 6), about.size() - 1)];
    lines.push_back("\"My grandmother used to talk about " +
                    num(h.events[e].year) + ". " + h.events[e].text + "\"");
  }
// How safe it is beyond the walls
  if (isl && isl->settlement != -1) {
    int threat = h.island_threat(isl->id);
    lines.push_back(threat == 0 ?
      "\"It's quiet here. We cleared the island years ago - you can walk "
      "anywhere.\"" : threat == 1 ?
      "\"Mind yourself past the fence. The odd one still comes up out of the "
      "trees.\"" :
      "\"Don't go past the gate unless you have to. The dead hold most of " +
      isl->name + " - we only keep what's inside the stockade.\"");
  }
// A warning: the nearest bandit lair
  int best = -1, best_d = 9999;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state == SETTLEMENT_ALIVE &&
        h.factions[h.settlements[s].faction].type == FACTION_BANDITS) {
      int d = rl_dist(here, h.settlements[s].pos);
      if (d < best_d) {
        best_d = d;
        best = s;
      }
    }
  }
  std::string nest_line, place_line;
  int place_i = -1;
  if (best != -1) {
    nest_line = "\"Watch yourself out there. " +
                h.factions[h.settlements[best].faction].name +
                " keep a nest at " + h.settlements[best].name + ", " +
                num(best_d) + " leagues " +
                direction_to(here, h.settlements[best].pos) + " of here.\"";
    lines.push_back("\"Watch yourself out there. " +
                    h.factions[h.settlements[best].faction].name +
                    " keep a nest at " + h.settlements[best].name + ", " +
                    num(best_d) + " leagues " +
                    direction_to(here, h.settlements[best].pos) + " of here.\"");
  }
// Ruins worth a look
  for (int tries = 0; tries < 20; tries++) {
    int s = rng(0, h.settlements.size() - 1);
    Hist_settlement &r = h.settlements[s];
    Hist_island* ri = h.get_island(r.island);
    if (r.state != SETTLEMENT_ALIVE && ri && !h.resettled(s) &&
        rl_dist(here, r.pos) < 60) {
      std::string how = (r.state == SETTLEMENT_OVERRUN ? "the dead took it" :
                         r.state == SETTLEMENT_RAZED ? "raiders burned it" :
                                                       "the last of them left");
      lines.push_back("\"There's nothing left of " + r.name + " on " +
                      ri->name + " - " + how + " in " + num(r.ended) +
                      ". Scavengers say there's still stuff in the ruins.\"");
      break;
    }
  }
// Trade gossip
  std::string tip = price_rumour(here);
  if (!tip.empty()) {
    lines.push_back(tip);
    lines.push_back(tip);   // traders love to talk prices
  }
// An abandoned place you haven't charted
  for (int tries = 0; tries < 12 && !worldmap->landmarks.empty(); tries++) {
    int i = rng(0, worldmap->landmarks.size() - 1);
    Worldmap::Landmark &L = worldmap->landmarks[i];
    int d = rl_dist(here, L.pos);
    if (d > 50 || worldmap->charted(L.pos.x, L.pos.y)) continue;
    Hist_island* li = h.get_island(L.island);
    const char* how[] = { "",
      "Quiet, they say - picked over, but there'll be something.",
      "The dead are thick there. Nobody goes alone.",
      "Nobody who's gone in has come back out. If there's anything left in "
      "these islands worth having, it's there." };
    place_line = "\"There's an old " + worldmap->landmark_name(i) + " on " +
                 (li ? li->name : std::string("an island")) + ", " + num(d) +
                 " leagues " + direction_to(here, L.pos) + ". " +
                 how[std::max(1, std::min(3, L.difficulty))] + "\"";
    place_i = i;
    lines.push_back(place_line);
    lines.push_back(place_line);
    break;
  }
  if (lines.empty()) {
    lines.push_back("\"...\"");
  }
  std::string said = lines[rng(0, lines.size() - 1)];
  add_msg("%s: %s", who.c_str(), said.c_str());
// What you're told goes on your chart
  if (!nest_line.empty() && said == nest_line) {
    know_harbor(best);
  }
  if (place_i >= 0 && said == place_line) {
    reveal_chart(worldmap->landmarks[place_i].pos, 1, true);
  }
}
