#include "game.h"
#include "history.h"
#include "monster.h"
#include "window.h"
#include "rng.h"
#include <algorithm>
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
        rl_dist(here, r.pos) < 60 && !worldmap->seen(r.pos.x, r.pos.y)) {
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
    if (d > 50 || worldmap->seen(L.pos.x, L.pos.y)) continue;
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
  int now = GAME.time.get_hour() * 60 + GAME.time.get_minute();      // they don't all turn in at once
  if (now > 12 * 60 && now < GAME.time.sunset_minute() + 60 + uid * 37 % 150) night = false;
  if (!night || !sleeper()) {
    if (asleep) asleep = false;
    bed_tries = 0;
    return false;
  }
  if (asleep) {
    pause();
    return true;
  }
  if (GAME.bed_down(this)) return true;
// No bed of their own to go to: anywhere under a roof will do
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

// Snakeskin: asking islanders about themselves.  Each one you meet gets a
// name and an age the first time it matters (a quest giver keeps the name
// they gave); asked, they tell you one thing - their name, their age, what
// they think of their own people or of some other faction - or tell you to
// mind your own business.  How they say it depends on who they are: bandits
// sneer, medics are kind, the faithful preach, soldiers keep it short.
namespace {
const char* PERSON_NAMES[] = {
  "Mara", "Tomas", "Ines", "Bram", "Lio", "Hester", "Owen", "Sade", "Jory",
  "Petra", "Calum", "Wren", "Isak", "Noor", "Edda", "Rafe", "Tilde", "Moss",
  "Agnes", "Dov", "Kit", "Rosa", "Ansel", "Yara", "Gideon", "Lark", "Fen",
  "Orla", "Silas", "Bea", "Corin", "Ada", "Tobin", "Maeve", "Jonah", "Ruth",
  "Elio", "Signe", "Hal", "Nell", "Arlo", "Vesna", "Cato", "Pim", "Della"
};
std::string num_str(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}
const char* pick_line(const std::vector<std::string> &v, std::string &out)
{
  out = v[rng(0, v.size() - 1)];
  return out.c_str();
}
std::string replace_all(std::string s, const std::string &a, const std::string &b)
{
  for (size_t p = s.find(a); p != std::string::npos; p = s.find(a, p + b.size())) {
    s.replace(p, a.size(), b);
  }
  return s;
}
}

Person& Game::person(Entity* ent)
{
  std::map<int, Person>::iterator it = people_known.find(ent->uid);
  if (it != people_known.end()) {
    return it->second;
  }
  Person p;
  unsigned int hsh = (unsigned int)ent->uid * 2654435761u + 977u;
  p.male = islander_male(ent->uid, ent->get_name() == "settler" ? "settler" : "other");
  int gang = worldmap ? faction_of(ent) : -1;
  bool bandit = worldmap && (ent->get_name().compare(0, 6, "bandit") == 0 ||
                (gang >= 0 && gang < worldmap->history.factions.size() &&
                 worldmap->history.factions[gang].type == FACTION_BANDITS));
  p.name = bandit ? worldmap->history.bandit_name(p.male) :
           worldmap ? worldmap->history.random_first_name(p.male) :
           PERSON_NAMES[(hsh >> 8) % (sizeof(PERSON_NAMES) / sizeof(PERSON_NAMES[0]))];
  std::string n = ent->get_name();
  bool fighter = (n == "guard" || n == "militiaman" || n == "veteran guard" ||
                  n == "bandit" || n == "bandit rifleman");
  p.age = fighter ? 18 + (hsh >> 3) % 38 : 15 + (hsh >> 3) % 66;
  int qg = quest_giver_of(ent);
  if (qg >= 0) {
    p.name = quests[qg].giver_name;
    p.known = true;
  }
  people_known[ent->uid] = p;
  return people_known[ent->uid];
}

std::string Game::known_name(Entity* ent)
{
  if (!ent) return "";
  int qg = quest_giver_of(ent);
  if (qg >= 0) return quests[qg].giver_name;
  std::map<int, Person>::iterator it = people_known.find(ent->uid);
  return (it != people_known.end() && it->second.known) ? it->second.name : "";
}

void Game::ask_about_self(Entity* ent)
{
  History &h = worldmap->history;
  int fac = faction_of(ent);
  if (fac < 0 || fac >= h.factions.size()) {
    return;
  }
  Hist_faction &mine = h.factions[fac];
  int type = mine.type;
  Person &p = person(ent);
  std::string who = p.known ? p.name : capitalize(ent->get_name_to_player());
  std::string said;
  int day = time.get_turn() / DAYS(1);
  if (p.asked_day != day) {
    p.asked_day = day;
    p.asked = 0;
  }
// Enough questions for one day
  if (p.asked >= 3) {
    std::vector<std::string> v;
    switch (type) {
      case FACTION_BANDITS:  v.push_back("\"Keep asking and see what happens.\"");
                             v.push_back("\"I said all I'm saying. Walk.\""); break;
      case FACTION_MEDICS:   v.push_back("\"I've patients waiting, love. Another time.\""); break;
      case FACTION_MILITARY: v.push_back("\"That'll do. Move along.\""); break;
      case FACTION_FAITH:    v.push_back("\"Enough talk. Go with grace.\""); break;
      case FACTION_MACHINISTS: v.push_back("\"Shift's not over. Talk to me after.\""); break;
      default:               v.push_back("\"That's enough about me for one day.\"");
                             v.push_back("\"You ask a lot of questions.\""); break;
    }
    add_msg("%s: %s", who.c_str(), pick_line(v, said));
    return;
  }
  p.asked++;
// Some won't say: bandits and soldiers most, medics hardly ever; fewer
// still if they don't like you
  int refuse = (type == FACTION_BANDITS) ? 40 : (type == FACTION_MILITARY) ? 30 :
               (type == FACTION_NOMADS) ? 25 : (type == FACTION_FAITH) ? 10 :
               (type == FACTION_MEDICS) ? 5 : 15;
  int st = get_standing(fac);
  if (st < 0) refuse += 20;
  else if (st >= 40) refuse /= 2;
  player->practice_skill(SKILL_SPEECH, rng(1, 100) <= refuse ? 1 : 2);   // Snakeskin: talk trains it
  if (rng(1, 100) <= refuse) {
    std::vector<std::string> v;
    switch (type) {
      case FACTION_BANDITS:
        v.push_back("\"What's it to you? Get out of my face.\"");
        v.push_back("\"Ask me that again and I'll open you up.\"");
        v.push_back("\"I don't tell marks my business.\"");
        break;
      case FACTION_MILITARY:
        v.push_back("\"That's not something I discuss with civilians.\"");
        v.push_back("\"Name and number are for my commander. Not you.\"");
        break;
      case FACTION_MEDICS:
        v.push_back("\"Oh, there's nothing interesting about me, really.\"");
        break;
      case FACTION_FAITH:
        v.push_back("\"Who I was doesn't matter. Only who we serve.\"");
        break;
      case FACTION_NOMADS:
        v.push_back("\"Sea folk don't hand out their stories to strangers.\"");
        v.push_back("\"Maybe when you've shared a fire with us.\"");
        break;
      case FACTION_TRADERS:
        v.push_back("\"Information's worth money. You're not paying.\"");
        break;
      case FACTION_MACHINISTS:
        v.push_back("\"Can't hear you over the lathe.\"");
        v.push_back("\"Mind the belts. And mind your own business.\"");
        break;
      default:
        v.push_back("\"I'd rather keep myself to myself, if it's all the same.\"");
        v.push_back("\"Why d'you want to know?\"");
        break;
    }
    add_msg("%s: %s", who.c_str(), pick_line(v, said));
    return;
  }
// What they'll talk about
  int year = time.get_year();
  std::vector<int> others;               // factions they have a view on
  for (int o = 0; o < h.factions.size(); o++) {
    if (o != fac && h.factions[o].ended == -1 && h.factions[o].founded <= year) {
      others.push_back(o);
    }
  }
  std::vector<int> topics;
  if (!p.known) { topics.push_back(0); topics.push_back(0); topics.push_back(0); }
  topics.push_back(1); topics.push_back(1);
  topics.push_back(2); topics.push_back(2);
  if (!others.empty()) { topics.push_back(3); topics.push_back(3); }
  if (home_faction >= 0 && home_faction != fac &&
      home_faction < h.factions.size() && h.factions[home_faction].ended == -1) {
    topics.push_back(4);
  }
  int topic = topics[rng(0, topics.size() - 1)];
  for (int tries = 0; tries < 6 && topic == p.last_topic && topic != 3; tries++) {
    topic = topics[rng(0, topics.size() - 1)];
  }
  p.last_topic = topic;
  std::vector<std::string> v;
  std::string them = mine.name;
  if (topic == 0) {                      // their name
    switch (type) {
      case FACTION_BANDITS:  v.push_back("\"%N. Remember it, so you know who to run from.\"");
                             v.push_back("\"Folk call me %N. Don't wear it out.\""); break;
      case FACTION_MEDICS:   v.push_back("\"I'm %N. Come and find me if you get hurt.\"");
                             v.push_back("\"%N. Lovely to meet you.\""); break;
      case FACTION_MILITARY: v.push_back("\"%N.\"");
                             v.push_back("\"%N. That's all you need.\""); break;
      case FACTION_FAITH:    v.push_back("\"I am %N, a servant of %F.\""); break;
      case FACTION_NOMADS:   v.push_back("\"The water calls me %N.\"");
                             v.push_back("\"%N, off the hulks.\""); break;
      case FACTION_TRADERS:  v.push_back("\"%N. If you're buying, I'm your %N.\""); break;
      case FACTION_MACHINISTS: v.push_back("\"%N. I'd shake your hand, but look at it.\"");
                             v.push_back("\"%N. If it turns, I've had it in pieces.\""); break;
      default:               v.push_back("\"I'm %N.\"");
                             v.push_back("\"Name's %N. Pleased to meet you.\""); break;
    }
    p.known = true;
    who = p.name;
  } else if (topic == 1) {               // their age
    int born = year - p.age;
    bool before = born < h.fall_year;
    std::string s = "\"I'm %A";
    if (before && h.fall_year - born >= 12) s += ". Old enough to remember the world before the Fall";
    else if (before) s += ". I was a child when the dead got up";
    else if (born - h.fall_year <= 2) s += ". Born in the first years after the Fall";
    else s += ". Never known anything but the islands";
    s += ".\"";
    switch (type) {
      case FACTION_BANDITS:
        v.push_back(s.substr(0, s.size() - 2) + ", and I've outlived better than you.\"");
        v.push_back("\"Old enough to have buried a few of your sort. %A, if you must know.\"");
        break;
      case FACTION_MEDICS:
        v.push_back(s);
        v.push_back("\"%A this winter. My knees are older.\"");
        break;
      case FACTION_MILITARY:
        v.push_back("\"%A. Signed on at %S.\"");
        break;
      case FACTION_MACHINISTS:
        v.push_back(s);
        v.push_back("\"%A. The lathe's older. Runs better, too.\"");
        break;
      default:
        v.push_back(s);
        break;
    }
  } else if (topic == 2) {               // their own people
    switch (type) {
      case FACTION_BANDITS:
        v.push_back("\"%F take what we want. Nobody out here stops us.\"");
        v.push_back("\"%F look after their own. Everyone else is meat.\"");
        v.push_back("\"Best crew on the water, %F. The rest are sheep.\"");
        break;
      case FACTION_MEDICS:
        v.push_back("\"%F try to keep people alive. It's not much, but it's something.\"");
        v.push_back("\"We'll patch up anyone who comes to us - that's what %F are for.\"");
        break;
      case FACTION_MILITARY:
        v.push_back("\"%F hold the line. Somebody has to.\"");
        v.push_back("\"Discipline kept %F alive when the rest went under.\"");
        break;
      case FACTION_FAITH:
        v.push_back("\"%F were spared for a reason. We burn the dead and keep the faith.\"");
        v.push_back("\"There is grace in %F. You could find it too.\"");
        break;
      case FACTION_TRADERS:
        v.push_back("\"%F keep the islands fed. Without our hulls, everyone starves.\"");
        v.push_back("\"Good people, %F, as long as the books balance.\"");
        break;
      case FACTION_NOMADS:
        v.push_back("\"%F don't stay. Staying is how you die.\"");
        v.push_back("\"We go where the fish go. %F have always been like that.\"");
        break;
      case FACTION_MACHINISTS:
        v.push_back("\"%F built half the engines you hear out there. The good half.\"");
        v.push_back("\"Nobody else can cast a cylinder head. That's %F, and that's all of it.\"");
        break;
      default:
        v.push_back("\"%F are good folk. Hard work, but we get by.\"");
        v.push_back("\"Can't complain about %F. Well - I can, but I won't.\"");
        v.push_back("\"There's worse places than with %F.\"");
        break;
    }
  } else {                               // another faction, or yours
    int o = (topic == 4) ? home_faction : others[rng(0, others.size() - 1)];
    if (topic == 3) {                    // rather one they feel strongly about
      for (int tries = 0; tries < 4; tries++) {
        int c = others[rng(0, others.size() - 1)];
        if (mine.war_since[c] != -1 || mine.allied[c] || abs(mine.relations[c]) >= 40) {
          o = c;
          break;
        }
      }
    }
    them = h.factions[o].name;
    bool war = mine.war_since[o] != -1, ally = mine.allied[o];
    int rel = mine.relations[o];
    bool bandit_o = h.factions[o].type == FACTION_BANDITS;
    int mood = war ? -2 : (ally || rel >= 40) ? 2 : (rel <= -40 || bandit_o) ? -1 : 0;
    if (topic == 4 && get_standing(fac) < -10) mood = std::min(mood, -1);
    switch (type) {
      case FACTION_BANDITS:
        if (mood >= 2) v.push_back("\"%F? We drink with them. Doesn't mean I'd turn my back.\"");
        else if (mood <= -2) v.push_back("\"%F? I'll hang the lot of them from their own masts.\"");
        else if (bandit_o) v.push_back("\"%F are pups playing pirate. They'll learn.\"");
        else {
          v.push_back("\"%F? Fat and soft. Easy pickings.\"");
          v.push_back("\"%F pay us or they bleed. Their choice.\"");
        }
        break;
      case FACTION_MEDICS:
        if (mood <= -2) v.push_back("\"We're at odds with %F, I'm sorry to say. I'd still stitch them up.\"");
        else if (bandit_o) v.push_back("\"%F hurt so many people. But a wound is a wound.\"");
        else if (mood >= 1) v.push_back("\"%F are good friends to us. Kind people.\"");
        else v.push_back("\"%F? I don't judge. Everyone bleeds the same.\"");
        break;
      case FACTION_MILITARY:
        if (mood <= -2) v.push_back("\"%F are the enemy. Shoot on sight.\"");
        else if (bandit_o) v.push_back("\"%F are vermin. We'll clear them out.\"");
        else if (mood >= 1) v.push_back("\"%F are reliable. Good allies.\"");
        else if (mood < 0) v.push_back("\"%F? I don't trust them.\"");
        else v.push_back("\"%F keep out of our way. That suits me.\"");
        break;
      case FACTION_FAITH:
        if (mood <= -2) v.push_back("\"%F have turned from the light. They'll answer for it.\"");
        else if (bandit_o) v.push_back("\"%F are lost souls. Pray they find their way before the sea takes them.\"");
        else if (mood >= 1) v.push_back("\"%F are good people. We pray for them.\"");
        else v.push_back("\"%F could be saved, if they'd listen.\"");
        break;
      case FACTION_TRADERS:
        if (mood <= -2) v.push_back("\"War with %F is bad for business. Very bad.\"");
        else if (bandit_o) v.push_back("\"%F cost us three hulls last year. Pirates.\"");
        else if (mood >= 1) v.push_back("\"%F pay on time. Can't ask more than that.\"");
        else v.push_back("\"%F? They haggle like misers, but they buy.\"");
        break;
      case FACTION_NOMADS:
        if (mood <= -2) v.push_back("\"%F chase us off every beach. We'll remember.\"");
        else if (mood >= 1) v.push_back("\"%F let us drop anchor. That's friendship, out here.\"");
        else v.push_back("\"%F build walls and call it living. Not for us.\"");
        break;
      case FACTION_MACHINISTS:
        if (mood <= -2) v.push_back("\"%F? Not one bolt goes to them. Not one.\"");
        else if (bandit_o) v.push_back("\"%F bring us engines with holes in them and other people's names on them.\"");
        else if (mood >= 1) v.push_back("\"%F look after their engines. I like that in people.\"");
        else v.push_back("\"%F run them dry, run them hot, and then ask why they stopped.\"");
        break;
      default:
        if (mood <= -2) v.push_back("\"We're at war with %F. My cousin went out with the boats and didn't come back.\"");
        else if (bandit_o) v.push_back("\"%F? Pray they never come here.\"");
        else if (mood >= 1) v.push_back("\"%F are decent sorts. We trade a bit.\"");
        else if (mood < 0) v.push_back("\"Don't much care for %F, truth be told.\"");
        else v.push_back("\"%F keep to themselves. Can't say more than that.\"");
        break;
    }
    if (topic == 4 && mood < 0 && type != FACTION_MEDICS) {
      v.clear();
      v.push_back(type == FACTION_BANDITS ? "\"Your lot, %F? I'd sell you to the dead for a bottle.\"" :
                  "\"You're with %F, aren't you? Can't say I'm fond of them.\"");
    }
  }
  pick_line(v, said);
  said = replace_all(said, "%N", p.name);
  said = replace_all(said, "%F", them);
  said = replace_all(said, "%A", num_str(p.age));
  said = replace_all(said, "%S", num_str(std::max(16, (int)(p.age - rng(2, 12)))));
  if (said.size() > 1 && said[0] == '"' && said[1] >= 'a' && said[1] <= 'z') {
    said[1] = said[1] - 'a' + 'A';       // "the Red Sharks..." opens a sentence
  }
  add_msg("%s: %s", who.c_str(), said.c_str());
}
