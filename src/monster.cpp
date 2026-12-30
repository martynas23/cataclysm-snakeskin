#include "monster.h"
#include "rng.h"
#include "globals.h"
#include "game.h"
#include "player.h"
#include "monster_ability.h"
#include <algorithm>
#include <sstream>
#include <cstdio>

Monster::Monster()
{
  dead = false;
  killed_by_player = false;
  angry = false;
  has_post = false;
  asleep = false;
  shots_fired = 0;
  bed_tries = 0;
  awake_until = 0;
  current_hp = 0;
  max_hp = 0;
  type = NULL;
  action_points = 0;
  special_timer = 0;
  summons_used = 0;
  parent_uid = -1;
}

Monster::Monster(std::string name)
{
  dead = false;
  killed_by_player = false;
  angry = false;
  has_post = false;
  asleep = false;
  shots_fired = 0;
  bed_tries = 0;
  awake_until = 0;
  current_hp = 0;
  max_hp = 0;
  type = NULL;
  action_points = 0;
  special_timer = 0;
  summons_used = 0;
  parent_uid = -1;
  set_type(name);
}

Monster::Monster(Monster_type* newtype)
{
  dead = false;
  killed_by_player = false;
  angry = false;
  has_post = false;
  asleep = false;
  shots_fired = 0;
  bed_tries = 0;
  awake_until = 0;
  current_hp = 0;
  max_hp = 0;
  type = NULL;
  action_points = 0;
  special_timer = 0;
  summons_used = 0;
  parent_uid = -1;
  set_type(newtype);
}

void Monster::set_type(std::string name)
{
  Monster_type* newtype = MONSTER_TYPES.lookup_name(name);
  if (!newtype) {
    debugmsg("Monster::set_type(%s) - no such monster", name.c_str());
    return;
  }
  set_type(MONSTER_TYPES.lookup_name(name));
}

void Monster::set_type(Monster_type* newtype)
{
  dead = false;
  killed_by_player = false;
  angry = false;
  has_post = false;
  asleep = false;
  shots_fired = 0;
  bed_tries = 0;
  awake_until = 0;
  type = newtype;
  if (type) {
    current_hp = type->hp_dice.roll();
    max_hp = current_hp;
  } else {
    debugmsg("Monster::set_type(NULL)!");
  }
  action_points = 0;
}

Monster::~Monster()
{
}

glyph Monster::get_glyph()
{
  if (type) {
    return type->sym;
  }
  return glyph();
}

std::string Monster::get_data_name()
{
  if (type) {
    return type->get_data_name();
  }
  return "Typeless Monster";
}

std::string Monster::get_name()
{
  if (type) {
    return type->get_name();
  }
  return "Typeless Monster";
}

// TODO: Include possesive if it's friendly (e.g. "your dog")
std::string Monster::get_name_to_player()
{
  return get_name_definite();
}

std::string Monster::get_possessive()
{
  std::stringstream ret;
  ret << get_name_definite() << "'s";
  return ret.str();
}

std::string Monster::get_name_indefinite()
{
// TODO: Support a/an
// TODO: For unique monsters - redirect to definite=
  std::stringstream ret;
  ret << "a " << get_name();
  return ret.str();
}

std::string Monster::get_name_definite()
{
  std::stringstream ret;
  ret << "the " << get_name();
  return ret.str();
}

void Monster::die()
{
  Entity::die();

  if (parent_uid >= 0) {  // Reduce the parent's summons_used
    Entity* parent = GAME.entities.lookup_uid(parent_uid);
    if (parent && parent->summons_used > 0) {
      parent->summons_used--;
    }
  }
// Drop a corpse.  Snakeskin: a crewman goes over the side; what he had on
// him stays in his ship's hold, for whoever strips her
  if (type && GAME.crew_ship.count(uid) && !GAME.crew_ashore(uid)) {
    GAME.loot_into_ship = GAME.crew_ship[uid];
    drop_loot();
    GAME.loot_into_ship = -1;
  } else if (type) {
    Item corpse( ITEM_TYPES.lookup_name("corpse") );
    corpse.set_corpse(type);
    corpse.set_body(uid, GAME.faction_of(this));
    GAME.map->add_item( corpse, pos.x, pos.y, pos.z );
    drop_loot();
  }
}

// Snakeskin: people carry things.  What islanders and bandits had on them
// lands where they fell: clothes, tools, food, weapons and ammo, money.
namespace {
struct Loot { const char* name; int pct; };
int DROP_FIRED = -1;     // the dead one's rounds used; -1: not armed

// The everyday round an islander's gun takes
const char* npc_ammo_for(const std::string &gun)
{
  if (gun == "FN FAL") return "7.62 NATO";
  if (gun == "AK-47") return "7.62x39mm";
  if (gun == "Ruger Mini-14") return "5.56 NATO";
  if (gun == "Remington 870" || gun == "2-barreled shotgun") return "00 shot";
  if (gun == "Ruger 10/22") return ".22 LR";
  return NULL;
}

void drop_from(const Loot* table, int n, Tripoint pos)
{
  for (int i = 0; i < n; i++) {
    Item_type* t = ITEM_TYPES.lookup_name(table[i].name);
    if (!t) continue;
// Snakeskin: a gun comes through in working order at the table's chance;
// otherwise, usually, a battered one
    bool good = rng(1, 100) <= table[i].pct;
    bool gun = (t->get_class() == ITEM_CLASS_LAUNCHER);
    if (!good && (!gun || rng(1, 100) > 75)) continue;
    Item it(t);
    if (gun) it.wear = good ? (one_in(5) ? 1 : 0) : rng(2, 4);
// Snakeskin: what's left of their ammo - a full magazine and one or two spare
// to begin with, less every round they fired at you; whatever's left goes in
// the gun first, the rest in a box beside it
    if (gun && DROP_FIRED >= 0) {
      const char* an = npc_ammo_for(t->name);
      Item_type* at = an ? ITEM_TYPES.lookup_name(an) : NULL;
      if (at) {
        int cap = std::max(1, (int)static_cast<Item_type_launcher*>(t)->capacity);
        int left = std::max(0, (int)(cap * rng(2, 3)) - DROP_FIRED);
        int loaded = std::min(cap, left);
        if (left > cap && DROP_FIRED % cap != 0) loaded = cap - DROP_FIRED % cap;
        if (loaded > 0) {
          it.ammo = at;
          it.charges = loaded;
        }
        if (left - loaded > 0) {
          Item box(at);
          box.charges = left - loaded;
          GAME.map->add_item(box, pos.x, pos.y, pos.z);
        }
      }
      DROP_FIRED = -1;                     // one gun's worth
    }
    it.prep_for_generation();
    if (GAME.loot_into_ship >= 0 && GAME.ships.count(GAME.loot_into_ship)) {
      GAME.ships[GAME.loot_into_ship].hold.push_back(it);
    } else {
      GAME.map->add_item(it, pos.x, pos.y, pos.z);
    }
  }
}
// One of a list, pct of the time
void drop_one(const char* const* names, int n, int pct, Tripoint pos)
{
  if (rng(1, 100) > pct || n <= 0) return;
  Loot l = { names[rng(0, n - 1)], 100 };
  drop_from(&l, 1, pos);
}
}

void Monster::drop_loot()
{
  if (!type) return;
  DROP_FIRED = shots_fired;
  std::string n = type->name;
  const char* shirts[] = { "t shirt", "dress shirt", "tank top", "wool sweater" };
  const char* shoes[] = { "sneakers", "boots", "oxfords" };
  const char* tools[] = { "hammer", "hoe", "pitchfork", "hatchet", "wrench",
                          "rake", "screwdriver", "spade", "pruner" };
  const char* food[] = { "beef jerky", "dry rice", "water", "beans", "SPAM",
                         "MRE (meat)" };
  const char* blades[] = { "machete", "combat knife", "hunting knife", "pocket knife" };
  const char* booze[] = { "whisky", "rum", "vodka", "cigarettes" };
// Snakeskin: animals are meat (cook it over a fire, data/recipes.dat)
  {
    bool crab = n.find("crab") != std::string::npos;
    int lo = 0, hi = 0;
    if (n.find("rabbit") != std::string::npos) { lo = 1; hi = 2; }
    else if (n == "dog" || n == "demented dog") { lo = 2; hi = 3; }
    else if (n == "wolf") { lo = 3; hi = 4; }
    else if (n == "hermit crab") { lo = 1; hi = 1; }
    else if (n == "giant crab") { lo = 2; hi = 4; }
    else if (n == "gargantuan crab") { lo = 5; hi = 8; }
    const Loot meat = { crab ? "crab meat" : "raw meat", 100 };
    for (int k = rng(lo, hi); k > 0; k--) drop_from(&meat, 1, pos);
    if (hi > 0) return;
  }
// The dead were people once: what they died in, and what was in their pockets
  std::string genus = (type->genus ? type->genus->name : "");
  if (genus == "zombies" || n.find("drowned") != std::string::npos) {
    const char* tops[] = { "t shirt", "t shirt", "dress shirt", "tank top",
                           "wool sweater", "jean jacket" };
    const char* bottoms[] = { "jeans", "jeans", "cargo pants", "skirt" };
    const char* feet[] = { "sneakers", "boots", "oxfords" };
    const char* pockets[] = { "lighter", "cigarettes", "pocket knife",
                              "beef jerky", "bundle of money", "bandages",
                              "batteries", "aspirin" };
    drop_one(tops, 6, 75, pos);
    drop_one(bottoms, 4, 45, pos);
    drop_one(feet, 3, 30, pos);
// The drowned went down in sea gear
    if (n.find("drowned") != std::string::npos) {
      const Loot sea[] = { { "oilskin coat", 12 }, { "sea boots", 15 }, { "sou'wester", 10 },
                           { "fisherman's sweater", 15 }, { "wool socks", 15 } };
      drop_from(sea, sizeof(sea) / sizeof(sea[0]), pos);
    }
    const Loot l[] = { { "rag", 30 }, { "rag", 15 } };
    drop_from(l, sizeof(l) / sizeof(l[0]), pos);
    drop_one(pockets, 8, 20, pos);
    if (n == "zombie brute" || n == "horde brute") {
      const Loot b[] = { { "work gloves", 30 }, { "hard hat", 20 },
                         { "steel-toed boots", 20 } };
      drop_from(b, sizeof(b) / sizeof(b[0]), pos);
    }
    return;
  }
  if (n == "settler") {
    drop_one(shirts, 4, 80, pos);
    drop_one(shoes, 3, 60, pos);
    const Loot l[] = { { "jeans", 50 }, { "rag", 30 }, { "rope", 10 },
                       { "bundle of money", 10 }, { "work gloves", 15 },
                       { "wool socks", 25 }, { "fisherman's sweater", 12 },
                       { "wool hat", 15 }, { "sewing kit", 8 } };
    drop_from(l, sizeof(l) / sizeof(l[0]), pos);
    drop_one(tools, 9, 50, pos);
    drop_one(food, 6, 40, pos);
  } else if (n == "guard") {
    const Loot l[] = { { "Ruger Mini-14", 35 },
                       { "baton", 50 }, { "boots", 70 }, { "cargo pants", 50 },
                       { "jean jacket", 40 }, { "bandages", 40 }, { "water", 40 },
                       { "cap", 30 }, { "ballistic vest", 6 }, { "combat helmet", 5 } };
    drop_from(l, sizeof(l) / sizeof(l[0]), pos);
  } else if (n == "militiaman") {
    const Loot l[] = { { "Remington 870", 18 }, { "2-barreled shotgun", 15 },
                       { "jeans", 60 }, { "work gloves", 25 }, { "boots", 50 },
                       { "jean jacket", 30 }, { "wool hat", 20 }, { "bandages", 25 } };
    drop_from(l, sizeof(l) / sizeof(l[0]), pos);
  } else if (n == "veteran guard") {
    const Loot l[] = { { "FN FAL", 22 }, { "Ruger Mini-14", 25 }, { "7.62 NATO AP", 12 },
                       { "baton", 40 }, { "combat boots", 30 },
                       { "combat trousers", 25 }, { "ballistic vest", 25 },
                       { "combat helmet", 18 }, { "tactical gloves", 15 }, { "bandages", 50 },
                       { "first aid kit", 10 } };
    drop_from(l, sizeof(l) / sizeof(l[0]), pos);
  } else if (n == "bandit" || n == "bandit rifleman") {
    drop_one(blades, 4, 70, pos);
    drop_one(booze, 4, 50, pos);
    const Loot l[] = { { "leather jacket", 40 }, { "bandana", 50 },
                       { "boots", 40 }, { "cargo pants", 40 },
                       { "bundle of money", 30 }, { "bandages", 20 } };
    drop_from(l, sizeof(l) / sizeof(l[0]), pos);
    if (n == "bandit rifleman") {
      const Loot r[] = { { "AK-47", 30 }, { "7.62x39mm", 12 }, { "plate carrier", 3 },
                         { "combat boots", 8 } };
      drop_from(r, sizeof(r) / sizeof(r[0]), pos);
    }
  }
}

bool Monster::has_sense(Sense_type sense)
{
  if (!sense) {
    return false;
  }
  return type->has_sense(sense);
}

Entity_AI Monster::get_AI()
{
  if (!type) {
    return Entity_AI();
  }
  return type->AI;
}

int Monster::get_genus_uid()
{
  if (!type || !type->genus) {
    return -1;
  }
  return type->genus->uid;
}

int Monster::get_speed()
{
  if (!type) {
    return 0;
  }
  return type->speed;
}

void Monster::make_plans()
{
// TODO: Don't hard-code this, add a "don't cancel plan" function or something
  if (plan.is_active() && plan.goal_type == AIGOAL_FLEE) {
    return;
  }
  Entity_AI AI = get_AI();
  Entity* old_target = plan.target_entity;
  std::vector<Tripoint> old_path = plan.path.get_points();
  bool found_goal = false;
  {
    Perf_timer pt(PERF_VICTIM);
    for (int i = 0; !found_goal && i < AI.goals.size(); i++) {
      found_goal = try_goal(AI.goals[i]);
    }
  }
  if (!found_goal) {
// TODO: Straight line / pinball wandering
    return;
  }
// Snakeskin: the dead don't plan a route from afar - they shamble straight at
// what they want (take_turn steps them); a path only once they're close
  bool dead = type && type->genus && type->genus->name == "zombies";
  if (dead && rl_dist(pos, plan.target_point) > 10) {
    plan.path.clear();
    return;
  }
// A path to the same target that still ends next to it is good for now
  if (old_target && plan.target_entity == old_target && !old_path.empty() &&
      rl_dist(old_path.back(), plan.target_point) <= 1 &&
      rl_dist(old_path.front(), pos) <= 1) {
    return;
  }
  Perf_timer pt(PERF_PATH);
  plan.generate_path_to_target(AI, pos);
}

bool Monster::try_goal(AI_goal goal)
{
  switch (goal) {

    case AIGOAL_NULL: // Shouldn't happen
      return false;

    case AIGOAL_ATTACK_ENEMIES:
    case AIGOAL_ATTACK_NEUTRALS:
      return pick_attack_victim();

    case AIGOAL_FLEE:
      return pick_flee_target();

    case AIGOAL_EAT_CORPSES:  // TODO: This.
      return false;

    case AIGOAL_COLLECT_ITEMS: // TODO: This.
      return false;

    default:
      debugmsg("Monster::try_goal doesn't know how to handle %s!",
               AI_goal_name(goal).c_str());
      return false;

  }
  return false;
}

bool Monster::pick_attack_victim()
{
// TODO: Include an estimate of the target's strength relative to our own
// TODO: Differentiate between "attacking aggresors" and "preying upon randos"
  int closest = 0;
  std::vector<Entity*> best;
  Entity_pool *pool = &(GAME.entities);
  for (std::list<Entity*>::iterator it = pool->instances.begin();
       it != pool->instances.end();
       it++) {
    Entity* tmp = (*it);
// Snakeskin: nobody past 60 tiles can be sensed anyway; a horde is thousands
    if (std::abs(tmp->pos.x - pos.x) > 60 || std::abs(tmp->pos.y - pos.y) > 60) continue;
// Not us, not in our genus, and we can sense them
    if (is_enemy(tmp) && can_sense(tmp)) {
      int dist = rl_dist(pos, tmp->pos);
      if (closest == 0 || dist < closest) {
        closest = dist;
        best.clear();
        best.push_back(tmp);
      } else if (dist == closest) {
        best.push_back(tmp);
      }
    }
  }

  if (best.empty()) {
    return false;
  }
  int index = rng(0, best.size() - 1);
  Entity_AI AI = get_AI();
  plan.set_target( AIGOAL_ATTACK_ENEMIES, best[index], AI.attention_span );
  return true;
}

// Snakeskin: run only when badly hurt and something hostile is in sight,
// and run away from it (upstream ran to a random map corner, always).
bool Monster::pick_flee_target()
{
  if (max_hp <= 0 || current_hp * 100 / max_hp >= 35) {
    return false;
  }
  Entity* threat = NULL;
  int best = 999;
  Entity_pool *pool = &(GAME.entities);
  for (std::list<Entity*>::iterator it = pool->instances.begin();
       it != pool->instances.end(); it++) {
    Entity* tmp = (*it);
    if (is_enemy(tmp) && can_sense(tmp)) {
      int d = rl_dist(pos, tmp->pos);
      if (d < best) {
        best = d;
        threat = tmp;
      }
    }
  }
  if (!threat || best > 12) {
    return false;
  }
  int map_max = MAP_SIZE * SUBMAP_SIZE - 1;
  int dx = pos.x - threat->pos.x, dy = pos.y - threat->pos.y;
  if (dx == 0 && dy == 0) dx = 1;
  Tripoint flee_target(pos.x + dx * 8, pos.y + dy * 8, pos.z);
  flee_target.x = std::max(0, std::min(map_max, flee_target.x));
  flee_target.y = std::max(0, std::min(map_max, flee_target.y));
  Entity_AI AI = get_AI();
  plan.set_target( AIGOAL_FLEE, flee_target, AI.attention_span );
  return true;
}

std::vector<Ranged_attack> Monster::get_ranged_attacks()
{
  if (!type) {
    return std::vector<Ranged_attack>();
  }
  return type->ranged_attacks;
}

void Monster::take_turn()
{
  if (action_points <= 0 || dead) {
    return;
  }
// Snakeskin: on a level that isn't loaded (two or more from yours) there's
// no ground to walk on - wait for it
  if (!GAME.map->get_tile(pos)) {
    pause();
    return;
  }
// Snakeskin: held by one of your traps (traps.cpp).  In a pit or a net there's
// nothing to do but struggle; caught by the leg, it still fights what's in reach
  if (trapped > 0) {
    trapped--;
    if (!trap_pinned) {
      make_plans();
      if (plan.target_entity && can_attack(plan.target_entity)) {
        attack(plan.target_entity);
        return;
      }
    }
    pause();
    return;
  }
// Snakeskin: a ship's crew keep to her deck (she carries them); they fight
// from where they stand
  if (GAME.crew_ship.count(uid) && GAME.crew_ashore(uid)) {
// ...unless they've jumped ashore after you: then they hunt you on foot, and
// head back aboard when they're called
    if (GAME.crew_return(this)) {
      return;
    }
    make_plans();
    if (special_timer > 0) special_timer--;
    if (!plan.is_active()) {
      pause();
      return;
    }
    plan.update();
    if (plan.target_entity && can_attack(plan.target_entity)) {
      attack(plan.target_entity);
    } else if (special_timer <= 0 && plan.target_entity &&
               can_attack_ranged(plan.target_entity) && rng(1, 100) <= 60) {
      attack_ranged(plan.target_entity, pick_ranged_attack(plan.target_entity));
    } else if (can_move_to(GAME.map, plan.next_step()) &&
               rl_dist(pos, plan.next_step()) <= 1) {
      move_to(GAME.map, plan.next_step());
      plan.erase_step();
    } else {
      plan.clear();
      pause();
    }
    return;
  }
  if (GAME.crew_ship.count(uid)) {
    make_plans();
    if (special_timer > 0) special_timer--;
    if (plan.target_entity && can_attack(plan.target_entity)) {
      attack(plan.target_entity);
    } else if (special_timer <= 0 && plan.target_entity &&
               can_attack_ranged(plan.target_entity) && rng(1, 100) <= 35 &&
               !(plan.target_entity->is_player() && GAME.aboard &&
                 type && type->genus && type->genus->name == "bandits" &&
                 rl_dist(pos, plan.target_entity->pos) <= 5)) {
// (a pitching deck spoils most shots; bandits close in to board, not to sink
// what they mean to rob)
      attack_ranged(plan.target_entity, pick_ranged_attack(plan.target_entity));
    } else {
      pause();
    }
    return;
  }
  if (GAME.burial_turn(this)) {       // Snakeskin: seeing a body to its grave
    return;
  }
  if (night_turn()) {
    return;
  }
// Snakeskin: the dead far off (past 40 tiles, nothing to chase) idle - no
// hunt for victims, an aimless shuffle now and then.  A mainland horde is
// thousands strong and every hunt looks at everyone else on the map.
  if (type && type->genus && type->genus->name == "zombies" && !plan.is_active() &&
      rl_dist(pos, GAME.player->pos) > 40) {
    if (one_in(8)) {
      wander();
    } else {
      pause();
    }
    return;
  }
// TODO: Move make_plans() outside of this function?
  make_plans();
/*
*/

// Make some noise!
  if (type) {
    Sound snd = type->get_sound( has_target() );
    if (snd.valid()) {
      snd.description = get_name_indefinite() + " " + snd.description;
      if (snd.volume >= 15) {
        snd.description += "!";
      } else {
        snd.description += ".";
      }
      GAME.make_sound(snd, pos);
    }
  }
  
  if (!plan.is_active()) {
    wander();
    return;
  }
  plan.update();
// Snakeskin: what it's after is right above, past a shut hatch over the steps
// it stands on: people try it, the rest batter at it
  if (plan.target_entity && plan.target_entity->pos.z == pos.z + 1 &&
      GAME.map->has_flag(TF_STAIRS_UP, pos)) {
    Tripoint up(pos.x, pos.y, pos.z + 1);
    if (level_step_blocked(up)) {
      Tile* t = GAME.map->get_tile(up);
      std::string hn = t && t->terrain ? t->terrain->name : "";
      if (hn == "closed hatch" && opens_doors() &&
          GAME.map->apply_signal("open", up, this)) {
        pause();
        return;
      }
      if (can_smash(GAME.map, up)) {
        smash(GAME.map, up);
        return;
      }
    }
  }
  if (special_timer > 0) {
    special_timer--;
  } else {
    use_ability();
  }

  if (plan.target_entity && can_attack(plan.target_entity)) {
    attack(plan.target_entity);

  } else if (special_timer <= 0 && plan.target_entity &&
             can_attack_ranged(plan.target_entity)) {

    Perf_timer pt(PERF_ACT);
    attack_ranged(plan.target_entity, pick_ranged_attack(plan.target_entity));

  } else if (plan.path.empty() && plan.target_point.x >= 0) {
// Snakeskin: no path (far off): a step straight toward it, sidling round
// whoever's in the way; smash what blocks the way
    Tripoint goal = plan.target_point;
    Tripoint best = pos;
    int best_d = rl_dist(pos, goal), best_e = 999999;
    Tripoint smash_at(-1, -1, -1);
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        if (!dx && !dy) continue;
        Tripoint p(pos.x + dx, pos.y + dy, pos.z);
        int d = rl_dist(p, goal);
        int e = (p.x - goal.x) * (p.x - goal.x) + (p.y - goal.y) * (p.y - goal.y);
        if (d > rl_dist(pos, goal)) continue;
        if (can_move_to(GAME.map, p)) {
          if (d < best_d || (d == best_d && e < best_e)) {
            best_d = d;
            best_e = e;
            best = p;
          }
        } else if (d < rl_dist(pos, goal) && smash_at.x < 0 && can_smash(GAME.map, p) &&
                   !GAME.entities.entity_at(p)) {
          smash_at = p;
        }
      }
    }
    if (!(best == pos)) {
      move_to(GAME.map, best);
    } else if (smash_at.x >= 0 && opens_doors() &&
               GAME.map->apply_signal("open", smash_at, this)) {
      pause();                     // Snakeskin: people try the handle first
    } else if (smash_at.x >= 0) {
      smash(GAME.map, smash_at);
    } else {
      pause();
    }

  } else if (plan.next_step().z != pos.z && level_step_blocked(plan.next_step())) {
// Snakeskin: the way up or down is shut (a hatch, or the path went stale)
    Tripoint hatch = plan.next_step();
    std::string hn = GAME.map->get_tile(hatch) && GAME.map->get_tile(hatch)->terrain ?
                     GAME.map->get_tile(hatch)->terrain->name : "";
    if (hn == "closed hatch" && opens_doors() &&
        GAME.map->apply_signal("open", hatch, this)) {
      pause();
    } else if ((hn == "closed hatch" || hn == "barred hatch") &&
               can_smash(GAME.map, hatch)) {
      smash(GAME.map, hatch);       // something below, at the hatch
    } else {
      plan.clear();
      pause();
    }

  } else if (can_move_to(GAME.map, plan.next_step())) {

// Snakeskin: a path can go stale when the map shifts under a fast boat; if
// the next step isn't next to us, forget the plan and make a new one next turn
// (upstream popped a debug message and teleported the monster).
    if (rl_dist(pos, plan.next_step()) > 1) {
      plan.clear();
      pause();
    } else {
      move_to(GAME.map, plan.next_step());
      plan.erase_step();
    }

  } else if (opens_doors() && GAME.map->apply_signal("open", plan.next_step(), this)) {
    pause();                       // Snakeskin: people try the handle first

  } else if (can_smash(GAME.map, plan.next_step())) {

    smash(GAME.map, plan.next_step());

  } else {
/*
    Most likely, an entity is in our way
    TODO: Check if we want to attack that enemy
    Tripoint next = plan.next_step();
    plan.generate_path_to_target(get_AI(), pos);
*/
    pause();
  }
}

// Snakeskin: a step to another level needs the stairs, and no shut hatch over
// them going up
bool Monster::level_step_blocked(Tripoint to)
{
  if (to.z < pos.z) {
    return !GAME.map->has_flag(TF_STAIRS_DOWN, pos);
  }
  if (!GAME.map->has_flag(TF_STAIRS_UP, pos)) {
    return true;
  }
  Tile* t = GAME.map->get_tile(to);
  std::string n = t && t->terrain ? t->terrain->name : "";
  return n == "closed hatch" || n == "barred hatch";
}

bool Monster::opens_doors()
{
  return type && type->genus &&
         (type->genus->name == "people" || type->genus->name == "bandits");
}

void Monster::use_ability()
{
  if (special_timer > 0 || !type) {
    return;
  }
  Monster_ability* abil = type->get_ability();
  if (!abil || current_hp < abil->HP_cost) {
    return;
  }
  if (abil->effect(this)) {
    action_points -= abil->AP_cost;
    current_hp -= abil->HP_cost;
    special_timer += abil->frequency;
  }
}

/*
bool Monster::can_sense(Entity* entity)
{
  if (!entity) {
    return false;
  }
// Do it in order of lowest resource cost to highest!
  if (has_sense(SENSE_OMNISCIENT)) {
    return true;
  }
// TODO: require that the target is warm-blooded
  if (has_sense(SENSE_INFRARED)) {
    return true;
  }
// TODO: Use a range other than 15
  if (has_sense(SENSE_SIGHT) &&
      GAME.map->senses(pos, entity->pos, 15, SENSE_SIGHT)) {
    return true;
  }
// TODO:  Use a range other than 10
  if (has_sense(SENSE_SMELL) &&
      GAME.map->senses(pos, entity->pos, entity->get_smell(), SENSE_SMELL)) {
    return true;
  }
// TODO: Other senses (e.g. echolocation)
  return false;
}
*/

Attack Monster::base_attack()
{
  if (!type || type->attacks.empty()) {
    return Attack();
  }
  int index = rng(1, type->total_attack_weight);
  for (int i = 0; i < type->attacks.size(); i++) {
    index -= type->attacks[i].weight;
    if (index <= 0) {
      return type->attacks[i];
    }
  }
  return type->attacks.back();
}

int Monster::hit_roll(int bonus)
{
  int max = (type ? type->accuracy : 0);
  if (max <= 0) {
    return 0;
  }
  return rng(0, max) + bonus;
}

int Monster::dodge_roll()
{
  int max = (type ? type->dodge : 0);
  if (max <= 0) {
    return 0;
  }
  return rng(0, max);
}

void Monster::take_damage(Damage_type damtype, int damage, std::string reason,
                          Body_part part)
{
// Snakeskin: a bullet's penetration (GAME.hit_armor_divisor, x10) cuts armour
  damage -= rng(0, get_armor(damtype) * 10 / std::max(1, GAME.hit_armor_divisor));
  take_damage_no_armor(damtype, damage, reason, part);
}

void Monster::take_damage_no_armor(Damage_type damtype, int damage,
                                   std::string reason, Body_part part)
{
// Snakeskin: anything you hurt holds it against you, and islanders call
// their whole island down on you
  if (damage > 0) {
    asleep = false;
  shots_fired = 0;
  }
  if (GAME.player_acting && damage > 0) {
// (ask before getting angry: an angry bandit no longer counts as one of the
// islanders, so his whole camp never heard about it)
    bool islander = is_islander(this);
    angry = true;
    if (GAME.crew_ship.count(uid)) {
      GAME.ship_provoked(GAME.crew_ship[uid]);
    } else if (islander) {
      GAME.provoke_islanders(pos);
    }
  }
  current_hp -= damage;
  if (current_hp <= 0) {
    dead = true;
/* TODO:  This is inefficient.  Maybe make a wrapper struct for damage reasons,
 *        which has a flag "is_the_player"?
 *        (Then again, this inefficiency doesn't actually matter).
 */
// Snakeskin: ranged hits capitalise the shooter ("You") for their message,
// and boat guns and shells kill during your own action - count those too
    if (reason.find("you") != std::string::npos ||
        reason.find("You") != std::string::npos || GAME.player_acting) {
      killed_by_player = true;
    }
  }
}

void Monster::absorb_damage(Damage_type damtype, int& damage, Body_part part)
{
// Entity::absorb_damage() runs it through any clothing we're wearing.
  Entity::absorb_damage(damtype, damage, part);
// Monsters also get innate armor!
  damage -= get_armor(damtype);
  if (damage < 0) damage = 0;       // Snakeskin: a hit the hide stops doesn't heal
}

void Monster::heal_damage(int damage, HP_part part)
{
  current_hp += damage;
  if (current_hp > max_hp) {
    current_hp = max_hp;
  }
}

int Monster::get_armor(Damage_type damtype, Body_part part)
{
  if (!type) {
    return 0;
  }
  return type->armor[damtype];
}

// TODO: Rewrite this function.
void Monster::wander()
{
// Snakeskin: a gate guard stands his post, and walks back to it
  if (has_post) {
    Tripoint home = GAME.to_local(post);
    if (rl_dist(pos, home) <= 1) {
      pause();
      return;
    }
    Tripoint best = pos;
    int best_d = rl_dist(pos, home);
    for (int x = pos.x - 1; x <= pos.x + 1; x++) {
      for (int y = pos.y - 1; y <= pos.y + 1; y++) {
        if (rl_dist(Tripoint(x, y, pos.z), home) < best_d &&
            can_move_to(GAME.map, x, y, pos.z)) {
          best_d = rl_dist(Tripoint(x, y, pos.z), home);
          best = Tripoint(x, y, pos.z);
        }
      }
    }
    if (best == pos) pause();
    else move_to(GAME.map, best);
    return;
  }
  std::vector<Tripoint> open_points;
  for (int x = pos.x - 1; x <= pos.x + 1; x++) {
    for (int y = pos.y - 1; y <= pos.y + 1; y++) {
      if (can_move_to(GAME.map, x, y, pos.z)) {
        open_points.push_back( Tripoint(x, y, pos.z) );
      }
    }
  }
  if (open_points.empty()) {
    pause();
  } else {
    move_to(GAME.map, open_points[ rng(0, open_points.size() - 1) ]);
  }
}

void Monster::pause()
{
  action_points = 0;
}

/*
void Monster::shift(int shiftx, int shifty)
{
  Entity::shift(shiftx, shifty);
  plan.shift(shiftx, shifty);
}
*/

