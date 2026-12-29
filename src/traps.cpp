// Snakeskin: traps you build (construction category "traps").
//
// Thirteen kinds, from a fibre snare to a forged leg-hold trap.  Each is a
// terrain (data/terrain.dat) with a record in Game::traps (absolute tile ->
// kind, catches left, burning turns, the ground it was set on), saved in the
// XTRA block.  Nothing walks round a trap: zombies, animals and islanders all
// step into them (Entity::move_to calls trap_step).  An islander or a ship's
// crewman caught or hurt by one of yours is your attack on them - their people
// turn on you as if you'd struck the blow.  You know where your own traps are
// and step round them, except in the dark.
//
// Pits fill: every body in one (corpses on its square) takes a place, and a
// full pit is walked across.  `e` on a trap resets it, hauls out the bodies,
// covers a pit again, lights a fire trench, takes it apart or picks a leg-hold
// trap up.  A tripwire rattles loud enough to wake you and lights any fire
// trench within three squares.

#include <algorithm>
#include "game.h"
#include "globals.h"
#include "rng.h"
#include "window.h"
#include "monster.h"
#include "monster_type.h"
#include "field.h"
#include "entity_ai.h"

bool tillable_terrain(const std::string &ter);                      // farming.cpp
bool is_islander(Entity* ent);                                       // islanders.cpp

namespace {

enum { TK_SNARE = 0, TK_TRIPWIRE, TK_STAKE_PIT, TK_NAILS, TK_GLASS, TK_DEADFALL, TK_NET,
       TK_SPIKE_PIT, TK_FIRE, TK_SPEAR, TK_LOG, TK_IRON_PIT, TK_LEGHOLD, TK_MAX };

struct Trap_kind {
  const char* armed;      // terrain while it's set
  const char* sprung;     // terrain once it's gone off (pits: uncovered; trench: burning)
  const char* name;       // what it's called in messages
  int uses;               // catches before it's spent (0 = it doesn't wear out)
  int bodies;             // a pit: bodies it holds before it's walked across
  int reset_min;          // minutes to set it again
};

const Trap_kind KINDS[TK_MAX] = {
  { "snare",                  "sprung snare",         "snare",          0, 0, 5 },
  { "tripwire",               "snapped tripwire",     "tripwire",       0, 0, 5 },
  { "stake pit",              "",                     "stake pit",      3, 2, 0 },
  { "nail board",             "",                     "nail board",     8, 0, 0 },
  { "broken glass",           "",                     "broken glass",  12, 0, 0 },
  { "deadfall",               "sprung deadfall",      "deadfall",       0, 0, 30 },
  { "net trap",               "sprung net trap",      "net trap",       0, 0, 20 },
  { "covered spike pit",      "spike pit",            "spike pit",      6, 3, 0 },
  { "fire trench",            "burning trench",       "fire trench",    0, 0, 0 },
  { "spring spear",           "sprung spring spear",  "spring spear",   5, 0, 15 },
  { "swinging log",           "swung log",            "swinging log",   0, 0, 30 },
  { "covered iron spike pit", "iron spike pit",       "iron spike pit", 0, 3, 0 },
  { "leg-hold trap",          "sprung leg-hold trap", "leg-hold trap",  0, 0, 5 },
};

const int BURN_TURNS = 80;        // a lit trench burns this many turns (8 minutes)

// Which trap a terrain is, and whether it's in its second state (sprung,
// uncovered, burning).  -1: not a trap.
int kind_of(const std::string &ter, bool &second)
{
  for (int k = 0; k < TK_MAX; k++) {
    if (ter == KINDS[k].armed) { second = false; return k; }
    if (KINDS[k].sprung[0] && ter == KINDS[k].sprung) { second = true; return k; }
  }
  second = false;
  return -1;
}

bool is_pit(int k)
{
  return k == TK_STAKE_PIT || k == TK_SPIKE_PIT || k == TK_IRON_PIT;
}

// Set (it goes off when stepped on) in this state
bool live(int k, bool second)
{
  if (k == TK_SPIKE_PIT || k == TK_IRON_PIT) return true;   // uncovered still bites
  if (k == TK_FIRE) return second;                          // only while it burns
  return !second;
}

std::string genus(Entity* e)
{
  if (!e || !e->is_monster()) return "";
  Monster* m = static_cast<Monster*>(e);
  return m->type && m->type->genus ? m->type->genus->name : "";
}

int size_of(Entity* e)
{
  if (!e || !e->is_monster()) return MON_SIZE_MEDIUM;
  Monster* m = static_cast<Monster*>(e);
  int s = m->type ? m->type->size : MON_SIZE_MEDIUM;
  return s == MON_SIZE_NULL ? MON_SIZE_MEDIUM : s;
}

bool is_person(Entity* e)
{
  std::string g = genus(e);
  return e->is_player() || g == "people" || g == "bandits";
}

int corpses_at(Tripoint local)
{
  std::vector<Item>* it = GAME.map->items_at(local);
  int n = 0;
  if (!it) return 0;
  for (int i = 0; i < it->size(); i++) {
    if ((*it)[i].get_item_class() == ITEM_CLASS_CORPSE) n++;
  }
  return n;
}

void set_ter(Tripoint local, const std::string &name)
{
  Tile* t = GAME.map->get_tile(local);
  Terrain* ter = TERRAIN.lookup_name(name);
  if (t && ter) t->set_terrain(ter);
}

std::string cap(std::string s)
{
  if (!s.empty()) s[0] = toupper(s[0]);
  return s;
}

int roll_dice(int n, int s)
{
  int r = 0;
  for (int i = 0; i < n; i++) r += rng(1, s);
  return r;
}

void give_back(const std::string &item, int n, Tripoint where)
{
  Item_type* t = ITEM_TYPES.lookup_name(item);
  if (!t) return;
  for (int i = 0; i < n; i++) {
    Item it(t);
    it.prep_for_generation();
    if (!GAME.player->add_item(it)) GAME.map->add_item(it, where);
  }
}

} // namespace

bool trap_terrain(const std::string &ter)
{
  bool second;
  return kind_of(ter, second) >= 0;
}

// Ground a pit can be dug in (site_ok, needs "pit_site"; a dug pit counts too)
bool pit_ground(const std::string &ter)
{
  return tillable_terrain(ter) || ter == "sand" || ter == "beach sand" || ter == "mud" ||
         ter == "ash" || ter == "earth floor" || ter == "dry grass" || ter == "hole";
}

// The record for a trap terrain at local; one is made for a trap that has none
// (built before this was tracked), and one whose square isn't a trap now is dropped.
Game::Trap* Game::trap_at(Tripoint local, int *kind, bool *second)
{
  Tile* t = map ? map->get_tile(local) : NULL;
  Tripoint abs = to_absolute(local);
  bool sec = false;
  if (!t || !t->terrain) return NULL;       // not loaded: leave its record be
  int k = kind_of(t->terrain->name, sec);
  if (k < 0) {
    traps.erase(abs);
    return NULL;
  }
  std::map<Tripoint, Trap, Tripointcomp>::iterator it = traps.find(abs);
  if (it == traps.end() || it->second.kind != k) {
    Trap tr;
    tr.kind = k;
    tr.uses = KINDS[k].uses;
    tr.burn = 0;
    tr.under = is_pit(k) || k == TK_FIRE ? "dirt" : "grass";
    traps[abs] = tr;
  }
  if (kind) *kind = k;
  if (second) *second = sec;
  return &traps[abs];
}

void Game::trap_built(Tripoint local, const std::string &under)
{
  int k;
  bool sec;
  Trap* tr = trap_at(local, &k, &sec);
  if (!tr) return;
  tr->uses = KINDS[k].uses;
  tr->burn = 0;
  if (!under.empty() && !trap_terrain(under) && under != "hole") tr->under = under;
}

// Its catches are used up: a pit is an empty hole again, the rest leave the
// ground they were set on
void Game::trap_spent(Tripoint local, int k)
{
  Trap* tr = trap_at(local);
  std::string under = tr ? tr->under : "dirt";
  traps.erase(to_absolute(local));
  set_ter(local, is_pit(k) || k == TK_FIRE ? "hole" : under);
}

// Someone's caught: counts as your attack if they're islanders or a ship's crew
void Game::trap_provokes(Monster* m)
{
  if (!m) return;
  if (crew_ship.count(m->uid)) {
    m->angry = true;
    ship_provoked(crew_ship[m->uid]);
  } else if (is_islander(m)) {
    m->angry = true;
    m->asleep = false;
    provoke_islanders(m->pos);
  } else {
    m->angry = true;
  }
}

// A trap goes off under whoever just stepped onto local.  from: where they came from.
// Returns true if something happened.
bool Game::trap_step(Entity* who, Tripoint from)
{
  if (!who || !map || trap_busy) return false;
  Tripoint p = who->pos;
  int k;
  bool sec;
  Trap* tr = trap_at(p, &k, &sec);
  if (!tr || !live(k, sec)) return false;
  if (who->is_monster()) {
    Entity_AI ai = who->get_AI();
    if (ai.uses_feature(PATHFEAT_WATER_ONLY)) return false;
  }
  int size = size_of(who);
  bool you = who->is_player();
  Monster* m = you ? NULL : static_cast<Monster*>(who);

// You know where your own traps are: you step round them, unless it's too
// dark to see them
  if (you) {
    if (get_light_level() > 3 || !one_in(3)) {
      player->use_ap(50);
      return false;
    }
  }
// A pit full of bodies is walked across
  if (KINDS[k].bodies > 0 && corpses_at(p) >= KINDS[k].bodies) return false;
// Too small to set some of them off
  if (size == MON_SIZE_TINY &&
      (k == TK_TRIPWIRE || k == TK_SPEAR || k == TK_LOG || k == TK_LEGHOLD ||
       ((k == TK_SPIKE_PIT || k == TK_IRON_PIT) && !sec))) {
    return false;
  }

  bool seen = you || player_sees(p);
  std::string who_s = you ? "you" : m->get_name_definite();
  std::string Who = cap(who_s);
  std::string yours = you ? "your own " : "your ";
  std::string tname = KINDS[k].name;
  int dmg = 0, hold = 0, slow = 0;
  Damage_type dt = DAMAGE_PIERCE;
  bool pinned = false, attack = true, wear = false, spring = false, ruin = false;
  std::string msg;
  bool small = size <= MON_SIZE_SMALL, large = size == MON_SIZE_LARGE, huge = size >= MON_SIZE_HUGE;

  switch (k) {
    case TK_SNARE:
      spring = true;
      if (small) {
        dmg = rng(1, 4); dt = DAMAGE_BASH; hold = rng(20, 40); pinned = true;
        msg = Who + (you ? " are" : " is") + " caught in " + yours + "snare!";
      } else if (large || huge) {
        attack = false;
        msg = Who + (you ? " tear" : " tears") + " through " + yours + "snare.";
      } else {
        hold = 1;
        msg = Who + (you ? " are" : " is") + " snagged by " + yours + "snare.";
      }
      break;
    case TK_TRIPWIRE: {
      attack = false;
      if (one_in(5)) spring = true;
      if (seen) add_msg("%s", (Who + (you ? " trip " : " trips ") + yours + "tripwire.").c_str());
      Sound snd("a clatter of bottles!", 30);
      trap_alarm = rl_dist(p, player->pos) < snd.volume && !you;
      if (seen) wake_sleepers(p, snd.volume);   // (what you see needs no "you hear")
      else make_sound(snd, p);
// it sets light to any fire trench within three squares
      for (int dx = -3; dx <= 3; dx++) {
        for (int dy = -3; dy <= 3; dy++) {
          Tripoint q(p.x + dx, p.y + dy, p.z);
          int qk;
          bool qs;
          Trap* qt = trap_at(q, &qk, &qs);
          if (qt && qk == TK_FIRE && !qs) trap_light(q);
        }
      }
      break;
    }
    case TK_STAKE_PIT:
      dmg = roll_dice(1, 8) + 2; wear = true; pinned = true;
      hold = small ? 3 : large ? 1 : huge ? 0 : rng(1, 2);
      msg = Who + (you ? " fall" : " falls") + " into " + yours + "stake pit!";
      break;
    case TK_NAILS:
      dmg = roll_dice(1, 6) + 1; wear = true; slow = 100;
      msg = Who + (you ? " step" : " steps") + " on " + yours + "nail board.";
      break;
    case TK_GLASS:
      dt = DAMAGE_CUT; wear = true;
      dmg = roll_dice(1, 4) * (is_person(who) ? 1 : 2);        // the barefoot dead and the beasts
      msg = Who + (you ? " tread" : " treads") + " on " + yours + "broken glass.";
      if (!you && !seen) make_sound(Sound("the crunch of glass.", 10), p);
      break;
    case TK_DEADFALL:
      dt = DAMAGE_BASH; dmg = roll_dice(2, 10); spring = true; pinned = true;
      hold = small ? 4 : large ? 1 : huge ? 0 : 2;
      msg = cap(yours) + "deadfall comes down on " + (you ? "you" : who_s) + "!";
      break;
    case TK_NET:
      spring = true;
      if (huge) {
        ruin = true;
        msg = Who + (you ? " tear" : " tears") + " " + yours + "net trap to pieces.";
      } else {
        pinned = true;
        hold = is_person(who) ? rng(3, 5) : small ? rng(10, 15) : rng(6, 10);
        msg = cap(yours) + "net trap snaps up round " + (you ? "you" : who_s) + "!";
      }
      break;
    case TK_SPIKE_PIT:
    case TK_IRON_PIT:
      if (k == TK_SPIKE_PIT) {
        dmg = roll_dice(2, 8) + 2;
        hold = small ? 5 : large ? 2 : huge ? 1 : rng(3, 5);
        wear = true;
      } else {
        dmg = roll_dice(3, 10) + 5;
        hold = small ? 6 : large ? rng(2, 3) : huge ? 1 : rng(4, 6);
      }
      pinned = true;
      spring = !sec;                       // the cover goes
      msg = Who + (you ? " fall" : " falls") + " onto the " +
            (k == TK_IRON_PIT ? "iron " : "") + "spikes of " + yours + tname + "!";
      break;
    case TK_FIRE:
      dt = DAMAGE_FIRE; dmg = roll_dice(2, 6);
      msg = Who + (you ? " step" : " steps") + " into " + yours + "burning trench!";
      break;
    case TK_SPEAR:
      dmg = roll_dice(2, 10); spring = true; wear = true;
      msg = cap(yours) + "spring spear whips across into " + (you ? "you" : who_s) + "!";
      break;
    case TK_LOG: {
      dt = DAMAGE_BASH; dmg = roll_dice(3, 10); spring = true;
      msg = cap(yours) + "swinging log slams into " + (you ? "you" : who_s) + "!";
      slow = 100;                          // knocked flat for a moment
// knocked back where it came from, if there's room
      if (!(from == p) && rl_dist(from, p) == 1 && who->can_move_to(map, from)) {
        Tripoint was = who->pos;
        who->pos = from;
        entities.index_moved(who, was);
      }
      break;
    }
    case TK_LEGHOLD:
      dmg = roll_dice(2, 8); spring = true;
      if (huge) {
        msg = Who + (you ? " wrench" : " wrenches") + " free of " + yours + "leg-hold trap.";
      } else {
        hold = is_person(who) ? rng(5, 8) : large ? rng(3, 5) : rng(10, 20);
        msg = cap(yours) + "leg-hold trap snaps shut on " + (you ? "you" : who_s) + "!";
      }
      break;
  }

  if (seen && !msg.empty()) {
    add_msg(you || (m && is_islander(m)) ? "<c=ltred>%s<c=/>" : "%s", msg.c_str());
  }
  trap_busy = true;
  if (you) {
    if (dmg > 0) {
      player->take_damage(dt, dmg, "your own " + tname,
                          one_in(2) ? BODY_PART_LEFT_LEG : BODY_PART_RIGHT_LEG);
    }
    player->use_ap(100 * hold + slow);
  } else if (m) {
    if (attack) trap_provokes(m);
    if (dmg > 0) {
      bool was = player_acting;
      player_acting = attack;              // your blow: kill credit, grudges
      m->take_damage(dt, dmg, "your " + tname,
                     (k == TK_LOG || k == TK_SPEAR) ? BODY_PART_TORSO :
                     one_in(2) ? BODY_PART_LEFT_LEG : BODY_PART_RIGHT_LEG);
      player_acting = was;
      if (m->dead) m->trap_kill = true;
    }
    if (hold > 0) {
      m->trapped = std::max(m->trapped, hold);
      m->trap_pinned = pinned;
    }
    if (slow > 0) m->action_points -= slow;
  }
  trap_busy = false;

// What's left of it
  Tripoint at = p;
  if (ruin) {
    trap_spent(at, k);
  } else {
    if (wear && tr->uses > 0 && --tr->uses <= 0) {
      if (seen) add_msg("%s %s spent.", cap(yours).c_str(),
                        (tname + (k == TK_SPEAR ? "'s stakes are" : " is")).c_str());
      trap_spent(at, k);
    } else if (spring && KINDS[k].sprung[0]) {
      set_ter(at, KINDS[k].sprung);
    }
  }
  return true;
}

// A fire trench goes up
void Game::trap_light(Tripoint local)
{
  int k;
  bool sec;
  Trap* tr = trap_at(local, &k, &sec);
  if (!tr || k != TK_FIRE) return;
  tr->burn = BURN_TURNS;
  set_ter(local, KINDS[TK_FIRE].sprung);
  Field_type* fire = FIELDS.lookup_name("fire");
  if (fire) map->add_field(Field(fire, 1, "your fire trench"), local);
  if (player_sees(local)) add_msg("<c=yellow>Your fire trench goes up in flames.<c=/>");
}

// Every turn: trenches burn, and what's caught in one burns with it
void Game::trap_tick()
{
  if (!map) return;
  std::vector<Tripoint> out;
  Field_type* fire = FIELDS.lookup_name("fire");
  for (std::map<Tripoint, Trap, Tripointcomp>::iterator it = traps.begin();
       it != traps.end(); it++) {
    if (it->second.kind != TK_FIRE || it->second.burn <= 0) continue;
    Tripoint l = to_local(it->first);
    Tile* t = map->get_tile(l);
    if (!t) continue;                      // not loaded: it waits
    if (--it->second.burn <= 0) {
      out.push_back(l);
      continue;
    }
    if (fire && (!t->field.is_valid() || t->field.type != fire)) {   // (rain puts it out)
      map->add_field(Field(fire, 1, "your fire trench"), l);
    }
    Entity* e = entities.entity_at(l);
    if (e && e != player && e->is_monster() && one_in(2)) {
      Monster* m = static_cast<Monster*>(e);
      bool was = player_acting;
      player_acting = true;
      m->take_damage(DAMAGE_FIRE, roll_dice(1, 6), "your fire trench");
      player_acting = was;
      if (m->dead) m->trap_kill = true;
    }
  }
  for (int i = 0; i < out.size(); i++) {
    if (player_sees(out[i])) add_msg("Your fire trench burns out.");
    trap_spent(out[i], TK_FIRE);
  }
}

// `e` on a trap of yours (or a pit with bodies in it)
bool Game::trap_interact(Tripoint local)
{
  int k;
  bool sec;
  Tile* t = map->get_tile(local);
  if (!t || !t->terrain || !trap_terrain(t->terrain->name)) return false;
  Trap* tr = trap_at(local, &k, &sec);
  if (!tr) return false;
  std::string tname = KINDS[k].name;
  std::vector<std::string> opts;
  std::vector<int> acts;            // 1 reset, 2 bodies, 3 cover, 4 restake, 5 light, 6 take apart, 7 pick up
  int bodies = corpses_at(local);
  if (KINDS[k].sprung[0] && sec && !is_pit(k) && k != TK_FIRE) {
    opts.push_back("Set it again"); acts.push_back(1);
  }
  if (bodies > 0 && is_pit(k)) {
    opts.push_back("Haul out the bodies"); acts.push_back(2);
  }
  if ((k == TK_SPIKE_PIT || k == TK_IRON_PIT) && sec) {
    opts.push_back("Cover it again (4 tree branches, 3 plant fibre)"); acts.push_back(3);
  }
  if ((k == TK_STAKE_PIT || k == TK_SPIKE_PIT) && tr->uses < KINDS[k].uses) {
    int need = k == TK_STAKE_PIT ? 6 : 8;
    opts.push_back("Fit new stakes (" + std::to_string(need) + " wooden stakes)"); acts.push_back(4);
  }
  if (k == TK_FIRE && !sec) {
    opts.push_back("Set it alight"); acts.push_back(5);
  }
  if (k == TK_LEGHOLD) {
    opts.push_back("Pick it up"); acts.push_back(7);
  } else if (!is_pit(k) && k != TK_FIRE) {
    opts.push_back("Take it apart"); acts.push_back(6);
  }
  std::string head = "Your " + tname;
  if (k == TK_FIRE && sec) head += " is burning.";
  else if (is_pit(k) && bodies >= KINDS[k].bodies) head += " is full of bodies.";
  else if (is_pit(k) && bodies > 0) head += bodies == 1 ? " has a body in it." : " has bodies in it.";
  else if (KINDS[k].sprung[0] && sec && !is_pit(k)) head += " has gone off.";
  else head += " is set.";
  if (opts.empty()) {
    add_msg("%s", head.c_str());
    return true;
  }
  int pick = menu_vec(head.c_str(), opts);
  if (pick < 0 || pick >= (int)acts.size()) return true;
  switch (acts[pick]) {
    case 1:
      set_ter(local, KINDS[k].armed);
      player->use_ap(100 * MINUTES(KINDS[k].reset_min) / 10);
      add_msg("You set your %s again.", tname.c_str());
      break;
    case 2: {
// over the edge onto the nearest open square
      std::vector<Item>* items = map->items_at(local);
      Tripoint dump = player->pos;
      for (int dx = -1; dx <= 1; dx++) {
        for (int dy = -1; dy <= 1; dy++) {
          Tripoint q(local.x + dx, local.y + dy, local.z);
          if (rl_dist(q, player->pos) <= 1 && !(q == local) && map->move_cost(q) > 0 &&
              !trap_terrain(map->get_name(q))) {
            dump = q;
          }
        }
      }
      std::vector<Item> keep, moved;
      for (int i = 0; items && i < items->size(); i++) {
        if ((*items)[i].get_item_class() == ITEM_CLASS_CORPSE) moved.push_back((*items)[i]);
        else keep.push_back((*items)[i]);
      }
      if (items) *items = keep;
      for (int i = 0; i < moved.size(); i++) map->add_item(moved[i], dump);
      player->use_ap(300 * (int)moved.size());
      add_msg(moved.size() == 1 ? "You haul the body out of the pit." :
                                  "You haul the bodies out of the pit.");
      break;
    }
    case 3:
      if (have_amount("tree branch") < 4 || have_amount("plant fibre") < 3) {
        add_msg("You need 4 tree branches and 3 plant fibre to cover it.");
        break;
      }
      use_amount("tree branch", 4);
      use_amount("plant fibre", 3);
      set_ter(local, KINDS[k].armed);
      player->use_ap(100 * MINUTES(15) / 10);
      add_msg("You cover your %s again.", tname.c_str());
      break;
    case 4: {
      int need = k == TK_STAKE_PIT ? 6 : 8;
      if (have_amount("wooden stake") < need) {
        add_msg("You need %d wooden stakes.", need);
        break;
      }
      use_amount("wooden stake", need);
      tr->uses = KINDS[k].uses;
      player->use_ap(100 * MINUTES(20) / 10);
      add_msg("You fit new stakes in your %s.", tname.c_str());
      break;
    }
    case 5:
      if (best_quality("fire") < 1 && !near_station("fire")) {
        add_msg("You've nothing to light it with.");
        break;
      }
      player->use_ap(100);
      trap_light(local);
      break;
    case 6: {
      static const char* const back[TK_MAX][2] = {
        { "plant fibre", "" }, { "rope", "" }, { "", "" }, { "wood plank", "" }, { "", "" },
        { "log", "tree branch" }, { "fishing net", "rope" }, { "", "" }, { "", "" },
        { "wooden stake", "rope" }, { "log", "rope" }, { "", "" }, { "", "" } };
      static const int nback[TK_MAX][2] = {
        { 1, 0 }, { 1, 0 }, { 0, 0 }, { 1, 0 }, { 0, 0 }, { 1, 2 }, { 1, 1 }, { 0, 0 },
        { 0, 0 }, { 2, 1 }, { 2, 2 }, { 0, 0 }, { 0, 0 } };
      for (int j = 0; j < 2; j++) {
        if (back[k][j][0]) give_back(back[k][j], nback[k][j], player->pos);
      }
      trap_spent(local, k);
      player->use_ap(100 * MINUTES(10) / 10);
      add_msg("You take your %s apart.", tname.c_str());
      break;
    }
    case 7:
      give_back("leg-hold trap", 1, player->pos);
      trap_spent(local, k);
      player->use_ap(200);
      add_msg("You pick up your leg-hold trap.");
      break;
  }
  return true;
}

void Game::trap_save(std::ostream &out)
{
  out << "traps " << traps.size() << "\n";
  for (std::map<Tripoint, Trap, Tripointcomp>::iterator it = traps.begin();
       it != traps.end(); it++) {
    std::string u = it->second.under;
    for (size_t i = 0; i < u.size(); i++) if (u[i] == ' ') u[i] = '_';
    out << it->first.x << " " << it->first.y << " " << it->first.z << " " <<
           it->second.kind << " " << it->second.uses << " " << it->second.burn << " " <<
           (u.empty() ? "dirt" : u) << "\n";
  }
}

void Game::trap_load(std::istream &in)
{
  int n = 0;
  in >> n;
  for (int i = 0; i < n; i++) {
    Tripoint p;
    Trap tr;
    in >> p.x >> p.y >> p.z >> tr.kind >> tr.uses >> tr.burn >> tr.under;
    for (size_t c = 0; c < tr.under.size(); c++) if (tr.under[c] == '_') tr.under[c] = ' ';
    if (tr.kind >= 0 && tr.kind < TK_MAX) traps[p] = tr;
  }
}

// Test: {traps:x} logs every trap of yours
std::string Game::trap_report()
{
  std::string s = "traps: " + std::to_string(traps.size()) + " (light " +
                  std::to_string(get_light_level()) + ")";
  for (std::map<Tripoint, Trap, Tripointcomp>::iterator it = traps.begin();
       it != traps.end(); it++) {
    Tripoint l = to_local(it->first);
    Tile* t = map->get_tile(l);
    s += "; " + std::string(KINDS[it->second.kind].name) + " at " +
         std::to_string(l.x - player->pos.x) + "," + std::to_string(l.y - player->pos.y) +
         " (" + (t && t->terrain ? t->terrain->name : std::string("?")) + ", uses " +
         std::to_string(it->second.uses) + ", burn " + std::to_string(it->second.burn) +
         ", under " + it->second.under + ", bodies " + std::to_string(t ? corpses_at(l) : 0) + ")";
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    if (!(*it)->is_monster() || (*it)->dead) continue;
    Monster* m = static_cast<Monster*>(*it);
    if (m->trapped <= 0) continue;
    s += "; held: " + m->get_name() + " at " + std::to_string(m->pos.x - player->pos.x) + "," +
         std::to_string(m->pos.y - player->pos.y) + " for " + std::to_string(m->trapped) +
         (m->trap_pinned ? " pinned" : "");
  }
  return s;
}
