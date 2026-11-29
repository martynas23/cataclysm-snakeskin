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
  if (GAME.crew_ship.count(ent->uid) && GAME.ships.count(GAME.crew_ship[ent->uid])) {
    return !GAME.ship_hostile(GAME.ships[GAME.crew_ship[ent->uid]]);   // a ship's crew
  }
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
  if (GAME.crew_ship.count(uid)) {      // a ship's crew (ships.cpp)
    return GAME.crew_enemy(this, ent);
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
  int s = settlement_at(local);     // falls back to the harbor next door
  if (s == -1) {
    return -1;
  }
  return worldmap->history.settlements[s].faction;
}

// Snakeskin: who keeps watch depends on how big the place is.  Under 150
// people mostly militia; under 450 guards; bigger, more and more veterans.
// A military faction counts half again.
Monster_type* Game::guard_for(Tripoint local)
{
  Monster_type *mil = MONSTER_TYPES.lookup_name("militiaman"),
               *grd = MONSTER_TYPES.lookup_name("guard"),
               *vet = MONSTER_TYPES.lookup_name("veteran guard");
  int s = settlement_at(local);
  if (s < 0 || !worldmap || !mil || !grd || !vet) return grd;
  Hist_settlement &set = worldmap->history.settlements[s];
  int pop = set.population;
  if (worldmap->history.factions[set.faction].type == FACTION_MILITARY) pop = pop * 3 / 2;
  int r = rng(1, 100);
  if (pop < 150) return r <= 70 ? mil : grd;
  if (pop < 450) return r <= 15 ? mil : r <= 90 ? grd : vet;
  if (pop < 800) return r <= 55 ? grd : vet;
  return r <= 25 ? grd : vet;
}

// Bandit gangs fight anyone but their own (and a bandit in their good books);
// everyone else once your standing with them is down to -40
bool Game::attacks_on_sight(int faction)
{
  if (faction < 0 || !worldmap || faction >= worldmap->history.factions.size()) {
    return false;
  }
  if (worldmap->history.factions[faction].type == FACTION_BANDITS) {
    return !(home_kind() == FACTION_BANDITS && get_standing(faction) > -20);
  }
  return get_standing(faction) <= -40;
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
  if (ent->is_monster() && static_cast<Monster*>(ent)->asleep) {
    Monster* m = static_cast<Monster*>(ent);
    m->asleep = false;
    m->awake_until = time.get_turn() + HOURS(1) / 2;
    add_msg("You shake %s awake.", who.c_str());
  }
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
    if (is_islander(e) && !GAME.crew_ship.count(e->uid) && rl_dist(e->pos, where) <= 40) {
      static_cast<Monster*>(e)->angry = true;
      static_cast<Monster*>(e)->asleep = false;
    }
  }
}

void Game::islander_rumour(Entity* ent, int ship_home)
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
  bool guard = (ent->get_name() == "guard" || ent->get_name() == "militiaman" ||
                ent->get_name() == "veteran guard");

  std::vector<std::string> lines;
// Snakeskin: a ship's crew talk about home, not the island they're off
  if (ship_home >= 0) {
    fac = h.settlements[ship_home].faction;
    place = h.settlements[ship_home].name;
    isl = NULL;
    guard = false;
    who = "the skipper";
    lines.push_back("\"We're out of " + place + ". " + capitalize(h.factions[fac].name) +
                    ".\"");
  }
  if (fac >= 0 && ship_home < 0) {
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
  for (int i = 0; i < h.events.size() && i < live_events; i++) {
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
// News you don't have yet.  Each kind prefers what isn't on your chart, so
// asking around keeps paying off until you know the waters; what's said goes
// on the chart with a little water round it.
  struct Tip { std::string line; int harbor; Point spot; };
  std::vector<Tip> tips;
// The nearest bandit nest you haven't heard of
  {
    int best = -1, best_d = 71;
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &t = h.settlements[s];
      if (t.state != SETTLEMENT_ALIVE || known_harbors.count(s) ||
          h.factions[t.faction].type != FACTION_BANDITS) continue;
      int d = rl_dist(here, t.pos);
      if (d < best_d) { best_d = d; best = s; }
    }
    if (best != -1) {
      Hist_settlement &t = h.settlements[best];
      Tip tip;
      tip.line = "\"Watch yourself out there. " + h.factions[t.faction].name +
                 " keep a nest at " + t.name + ", " + num(best_d) + " leagues " +
                 direction_to(here, t.pos) + " of here.\"";
      tip.harbor = best;
      tip.spot = t.pos;
      tips.push_back(tip);
    }
  }
// A harbor you haven't heard of
  {
    std::vector<int> nearby;
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &t = h.settlements[s];
      if (t.state != SETTLEMENT_ALIVE || known_harbors.count(s) ||
          h.factions[t.faction].type == FACTION_BANDITS) continue;
      int d = rl_dist(here, t.pos);
      if (d >= 3 && d <= 50) nearby.push_back(s);
    }
    if (!nearby.empty()) {
      int s = nearby[rng(0, nearby.size() - 1)];
      Hist_settlement &t = h.settlements[s];
      Tip tip;
      tip.line = "\"" + capitalize(h.factions[t.faction].name) + " hold " + t.name +
                 " on " + h.islands[t.island].name + ", " + num(rl_dist(here, t.pos)) +
                 " leagues " + direction_to(here, t.pos) + ". They'll trade with "
                 "anyone who pays.\"";
      tip.harbor = s;
      tip.spot = t.pos;
      tips.push_back(tip);
    }
  }
// Ruins you haven't charted
  for (int tries = 0; tries < 30; tries++) {
    int s = rng(0, h.settlements.size() - 1);
    Hist_settlement &r = h.settlements[s];
    Hist_island* ri = h.get_island(r.island);
    if (r.state != SETTLEMENT_ALIVE && ri && !h.resettled(s) &&
        rl_dist(here, r.pos) < 60 && !worldmap->charted(r.pos.x, r.pos.y)) {
      std::string how = (r.state == SETTLEMENT_OVERRUN ? "the dead took it" :
                         r.state == SETTLEMENT_RAZED ? "raiders burned it" :
                                                       "the last of them left");
      Tip tip;
      tip.line = "\"There's nothing left of " + r.name + " on " + ri->name + ", " +
                 num(rl_dist(here, r.pos)) + " leagues " + direction_to(here, r.pos) +
                 " - " + how + " in " + num(r.ended) +
                 ". Scavengers say there's still stuff in the ruins.\"";
      tip.harbor = -1;
      tip.spot = r.pos;
      tips.push_back(tip);
      break;
    }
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
    Tip tip;
    tip.line = "\"There's an old " + worldmap->landmark_name(i) + " on " +
               (li ? li->name : std::string("an island")) + ", " + num(d) +
               " leagues " + direction_to(here, L.pos) + ". " +
               how[std::max(1, std::min(3, L.difficulty))] + "\"";
    tip.harbor = -1;
    tip.spot = L.pos;
    tips.push_back(tip);
    break;
  }
// What's happened out there lately (history in play, live_world.cpp)
  {
    std::vector<int> recent;
    for (int i = std::max(live_events, (int)h.events.size() - 10);
         i < h.events.size(); i++) {
      if (h.events[i].year >= time.get_year() - 1) recent.push_back(i);
    }
    if (!recent.empty()) {
      Tip tip;
      const char* lead[] = { "Have you heard? ", "Word came in on the last boat. ",
                             "They're saying ", "News from out there: " };
      std::string text = h.events[recent[rng(0, recent.size() - 1)]].text;
      std::string l = lead[rng(0, 3)];
      if (l == "They're saying " && !text.empty() && text[0] >= 'A' && text[0] <= 'Z' &&
          text.compare(0, 2, "A ") != 0) {
        text[0] = text[0] - 'A' + 'a';
      }
      tip.line = "\"" + l + text + "\"";
      tip.harbor = -1;
      tip.spot = Point(-1, -1);
      tips.push_back(tip);
    }
  }
// News outweighs small talk: each tip twice
  for (int i = 0; i < tips.size(); i++) {
    lines.push_back(tips[i].line);
    lines.push_back(tips[i].line);
  }
// Trade gossip
  std::string tip = price_rumour(here);
  if (!tip.empty()) {
    lines.push_back(tip);
  }
  if (lines.empty()) {
    lines.push_back("\"...\"");
  }
  std::string said = lines[rng(0, lines.size() - 1)];
  add_msg("%s: %s", capitalize(who).c_str(), said.c_str());
// What you're told goes on your chart
  for (int i = 0; i < tips.size(); i++) {
    if (said != tips[i].line) continue;
    if (tips[i].harbor >= 0) know_harbor(tips[i].harbor);
    if (tips[i].spot.x >= 0) reveal_chart(tips[i].spot, 1, true);
  }
}


// ---------------------------------------------------------------------------
// Night.  Settlers and plain bandits go indoors after dark and sleep until
// dawn; gate guards keep their posts, and every other guard (half of them)
// and bandit riflemen walk the streets.  A sleeper sees nothing; noise and
// pain wake them.

bool Monster::sleeper()
{
  if (!type || angry || has_post) return false;
  const std::string &n = type->name;
  if (n == "settler" || n == "bandit") return true;
  if (n == "guard" || n == "militiaman") return (uid % 2) == 0;   // half the free guards turn in
  return false;
}

bool Monster::night_turn()
{
  bool night = GAME.time.people_asleep() && GAME.time.get_turn() >= awake_until;
  if (!night || !sleeper()) {
    if (asleep) asleep = false;
    bed_tries = 0;
    return false;
  }
  if (asleep) {
    pause();
    return true;
  }
// Looking for a bed: anywhere under a roof will do
  Tile* here = GAME.map->get_tile(pos);
  bool indoors = here && here->terrain && (here->terrain->has_flag(TF_INDOORS) ||
                 here->terrain->name.find("floor") != std::string::npos);
  if (indoors || bed_tries > 40) {
    asleep = true;
    pause();
    return true;
  }
  bed_tries++;
  Tripoint best(-1, -1, -1);
  int best_d = 9999;
  for (int dx = -12; dx <= 12; dx++) {
    for (int dy = -12; dy <= 12; dy++) {
      Tripoint p(pos.x + dx, pos.y + dy, pos.z);
      Tile* t = GAME.map->get_tile(p);
      if (!t || !t->terrain) continue;
      if (!(t->terrain->has_flag(TF_INDOORS) ||
            t->terrain->name.find("floor") != std::string::npos)) continue;
      if (GAME.entities.entity_at(p)) continue;
      int d = rl_dist(pos, p);
      if (d < best_d) { best_d = d; best = p; }
    }
  }
  if (best.x < 0) {
    bed_tries = 99;           // nowhere near: sleep where you stand
    pause();
    return true;
  }
// One step toward it; open a door on the way if there's one
  Tripoint step = pos;
  int step_d = best_d;
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      if (!dx && !dy) continue;
      Tripoint p(pos.x + dx, pos.y + dy, pos.z);
      int d = rl_dist(p, best);
      if (d >= step_d) continue;
      if (can_move_to(GAME.map, p.x, p.y, p.z)) {
        step = p;
        step_d = d;
      } else if (GAME.map->apply_signal("open", p, this)) {
        pause();
        return true;
      }
    }
  }
  if (step == pos) {
    bed_tries += 4;
    pause();
    return true;
  }
  move_to(GAME.map, step);
  return true;
}

// A loud noise wakes the sleepers in earshot for an hour
void Game::wake_sleepers(Tripoint pos, int volume)
{
  if (volume < 12) return;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (!e->is_monster()) continue;
    Monster* m = static_cast<Monster*>(e);
    if (rl_dist(m->pos, pos) > volume / 2) continue;
    if (m->asleep || m->sleeper()) {
      m->asleep = false;
      m->awake_until = time.get_turn() + HOURS(1);
    }
  }
}
