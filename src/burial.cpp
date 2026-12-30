#include "game.h"
#include "monster.h"
#include "rng.h"
#include "globals.h"
#include "stringfunc.h"
#include "pathfind.h"
#include "mapgen.h"
#include "window.h"
int quest_item_count(Player* p, const std::string &name);   // quests.cpp
#include <algorithm>
#include <sstream>

/* Snakeskin: islanders bury their dead.  Every harbor but a bandit lair has a
 * fenced churchyard (port_gen.cpp, randomize_port) with rows of grave plots,
 * some already filled.  When one of the people (a settler, a guard) lies dead
 * in a living settlement, by day a free islander nearby walks to the body,
 * lifts it, carries it to an empty plot (one beside an old grave first, or
 * fresh ground by the graves once the churchyard is full), digs for a few
 * minutes and leaves a fresh grave.  Danger near, or anger, and the body is
 * set down until later.
 */

namespace {

bool is_body(Item &it)
{
  return it.get_item_class() == ITEM_CLASS_CORPSE && it.get_corpse() && it.get_corpse()->genus &&
         it.get_corpse()->genus->name == "people";
}

bool is_grave(Tile* t)
{
  return t && t->terrain && (t->terrain->name == "grave" || t->terrain->name == "fresh grave");
}

std::string dead_name(Item &it)
{
  return std::string("the dead ") + (it.get_corpse() ? it.get_corpse()->get_name() : "man");
}

const int DIG_TURNS = 30;     // three minutes with a spade

} // namespace

// A plot for a body at `spot` (local): an empty plot beside a filled one,
// nearest first; any empty plot; or, the churchyard full, open ground right
// beside the graves.  Tripoint(-1, -1, -1) if there's nowhere.
Tripoint Game::burial_plot(Tripoint spot)
{
  std::set<Point, Pointcomp> taken;
  for (std::map<int, Burial>::iterator it = burials.begin(); it != burials.end(); it++) {
    taken.insert(Point(it->second.plot.x, it->second.plot.y));
  }
  Tripoint best(-1, -1, -1), spare(-1, -1, -1);
  int best_score = 99999, spare_d = 99999;
  for (int dx = -40; dx <= 40; dx++) {
    for (int dy = -40; dy <= 40; dy++) {
      Tripoint p(spot.x + dx, spot.y + dy, spot.z);
      Tile* t = map->get_tile(p);
      if (!t || !t->terrain) continue;
      Tripoint a = to_absolute(p);
      if (taken.count(Point(a.x, a.y))) continue;
      const std::string &n = t->terrain->name;
      int d = rl_dist(p, spot);
      if (n == "grave plot") {
        bool beside = is_grave(map->get_tile(Tripoint(p.x - 1, p.y, p.z))) ||
                      is_grave(map->get_tile(Tripoint(p.x + 1, p.y, p.z)));
        int score = d + (beside ? 0 : 200);
        if (score < best_score) { best_score = score; best = p; }
      } else if (best.x < 0 && (n == "grass" || n == "dirt") && d < spare_d &&
                 !t->furniture.is_real() && t->items.empty() &&
                 !entities.entity_at(p)) {
// The churchyard is full: open ground right beside a grave, outdoors
        bool by = false;
        for (int ox = -1; ox <= 1 && !by; ox++) {
          for (int oy = -1; oy <= 1 && !by; oy++) {
            by = (ox || oy) && is_grave(map->get_tile(Tripoint(p.x + ox, p.y + oy, p.z)));
          }
        }
        if (by && !t->terrain->has_flag(TF_INDOORS)) { spare_d = d; spare = p; }
      }
    }
  }
  return best.x >= 0 ? best : spare;
}

// Every 20 turns by day: a body in a settlement and a free islander near it
void Game::burials_tick()
{
// Bearers who died or went: what they carried falls where they were
  for (std::map<int, Burial>::iterator it = burials.begin(); it != burials.end(); ) {
    Entity* e = entities.lookup_uid(it->first);
    if (!e || e->dead) {
      if (it->second.stage >= 1) {
        Tripoint l = to_local(it->second.last);
        map->add_item(it->second.corpse, l.x, l.y, l.z);
      }
      burials.erase(it++);
    } else {
      it++;
    }
  }
  if (time.get_turn() % 20 != 0 || time.people_asleep() || !worldmap || burials.size() >= 4) {
    return;
  }
  History &h = worldmap->history;
  std::set<int> claimed;
  for (std::map<int, Burial>::iterator it = burials.begin(); it != burials.end(); it++) {
    claimed.insert(it->second.body_uid);
  }
  for (std::map<int, int>::iterator it = burial_retry.begin(); it != burial_retry.end(); ) {
    if (it->second <= time.get_turn()) burial_retry.erase(it++);
    else claimed.insert((it++)->first);
  }
  Tripoint pp = player->pos;
  for (int dx = -60; dx <= 60; dx++) {
    for (int dy = -60; dy <= 60; dy++) {
      Tripoint p(pp.x + dx, pp.y + dy, pp.z);
      Tile* t = map->get_tile(p);
      if (!t || t->items.empty()) continue;
      for (int i = 0; i < t->items.size(); i++) {
        Item &body = t->items[i];
        if (!is_body(body) || claimed.count(body.get_uid())) continue;
// In a living settlement (not a lair): its village or by its harbor
        int s = settlement_at(p);
        if (s < 0 || h.settlements[s].state != SETTLEMENT_ALIVE ||
            h.factions[h.settlements[s].faction].type == FACTION_BANDITS) continue;
        Tripoint a = to_absolute(p);
        Point wt(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
        if (worldmap->footprint_settlement(wt.x, wt.y) != s &&
            rl_dist(wt, h.settlements[s].pos) > 1) continue;
// A free islander: awake, not at a post, not angry, not crew, not busy
        Monster* bearer = NULL;
        int best_d = 31;
        for (std::list<Entity*>::iterator it = entities.instances.begin();
             it != entities.instances.end(); it++) {
          Entity* e = *it;
          if (!e->is_monster() || e->dead || e->pos.z != p.z) continue;
          Monster* m = static_cast<Monster*>(e);
          if (!m->type || !m->type->genus || m->type->genus->name != "people") continue;
          if (m->angry || m->asleep || m->has_post || crew_ship.count(m->uid) ||
              burials.count(m->uid)) continue;
          int d = rl_dist(m->pos, p);
          if (d < best_d) { best_d = d; bearer = m; }
        }
        if (!bearer) continue;
        Tripoint plot = burial_plot(p);
        if (plot.x < 0) continue;
        Burial b;
        b.stage = 0;
        b.body = a;
        b.body_uid = body.get_uid();
        b.plot = to_absolute(plot);
        b.work = 0;
        b.stuck = 0;
        b.last = to_absolute(bearer->pos);
        b.path_x = b.path_y = -99999;
        burials[bearer->uid] = b;
        return;                       // one at a time
      }
    }
  }
}

// One step along the way to `target` (local).  False if there's no way.
bool Game::burial_step(Monster* m, Burial &b, Tripoint target)
{
  if (b.path.empty() || b.path_x != map->posx || b.path_y != map->posy) {
    Generic_map gm = map->get_movement_map(m->get_AI(), m->pos, target);
// Go round anyone standing close by (they may not move)
    for (int dx = -3; dx <= 3; dx++) {
      for (int dy = -3; dy <= 3; dy++) {
        Tripoint q(m->pos.x + dx, m->pos.y + dy, m->pos.z);
        if ((dx || dy) && q != target && entities.entity_at(q)) {
          int gx = q.x - gm.x_offset, gy = q.y - gm.y_offset, gz = q.z - gm.z_offset;
          if (gx >= 0 && gy >= 0 && gz >= 0) gm.set_cost(gx, gy, gz, 0);
        }
      }
    }
    Pathfinder pf(gm);
    b.path = pf.get_path(PATH_A_STAR, m->pos, target);
    b.path_x = map->posx;
    b.path_y = map->posy;
    while (!b.path.empty() && b.path[0] == m->pos) b.path.erase_step(0);
    if (b.path.empty()) return false;
  }
  Tripoint next = b.path[0];
  if (rl_dist(next, m->pos) > 1) {
    b.path.clear();
    m->pause();
    return ++b.stuck < 40;
  }
  if (entities.entity_at(next)) {          // someone in the way: go round
    b.path.clear();
    m->pause();
    return ++b.stuck < 60;
  }
  if (m->can_move_to(map, next.x, next.y, next.z)) {
    m->move_to(map, next);
    b.path.erase_step(0);
    return true;
  }
  if (map->apply_signal("open", next, m)) {  // a door
    m->pause();
    return true;
  }
  b.path.clear();
  m->pause();
  return ++b.stuck < 40;
}

// The bearer's turn.  False if it has no burial to see to (or gives it up).
bool Game::burial_turn(Monster* m)
{
  std::map<int, Burial>::iterator it = burials.find(m->uid);
  if (it == burials.end()) return false;
  Burial &b = it->second;
  b.last = to_absolute(m->pos);
  bool danger = m->angry;
  for (std::list<Entity*>::iterator e = entities.instances.begin();
       !danger && e != entities.instances.end(); e++) {
    if (*e != m && !(*e)->dead && rl_dist((*e)->pos, m->pos) <= 7 && m->is_enemy(*e)) {
      danger = true;
    }
  }
  bool seen = player->can_see(map, m->pos);
  if (danger) {                   // set the body down and see to the trouble
    if (b.stage >= 1) {
      map->add_item(b.corpse, m->pos.x, m->pos.y, m->pos.z);
    }
    burial_retry[b.body_uid] = time.get_turn() + MINUTES(10);
    burials.erase(it);
    return false;
  }
  if (b.stage == 0) {
    Tripoint at = to_local(b.body);
    if (m->pos == at) {
      Tile* t = map->get_tile(at);
      int k = -1;
      for (int i = 0; t && i < t->items.size(); i++) {
        if (t->items[i].get_uid() == b.body_uid) k = i;
      }
      if (k < 0) {                // someone took it
        burials.erase(it);
        m->pause();
        return true;
      }
      b.corpse = t->items[k];
      t->items.erase(t->items.begin() + k);
      b.stage = 1;
      b.path.clear();
      b.stuck = 0;
      if (seen) {
        add_msg("%s lifts %s.", capitalize(m->get_name_to_player()).c_str(),
                dead_name(b.corpse).c_str());
      }
      m->pause();
      return true;
    }
    if (!burial_step(m, b, at)) {
      burial_retry[b.body_uid] = time.get_turn() + HOURS(1);
      burials.erase(it);
      m->pause();
    }
    return true;
  }
  Tripoint plot = to_local(b.plot);
  if (b.stage == 1) {
    if (m->pos == plot) {
      b.stage = 2;
      b.work = 0;
      if (seen) {
        add_msg("%s starts to dig a grave.", capitalize(m->get_name_to_player()).c_str());
      }
      m->pause();
      return true;
    }
    if (!burial_step(m, b, plot)) {     // no way there: set it down here
      map->add_item(b.corpse, m->pos.x, m->pos.y, m->pos.z);
      burial_retry[b.body_uid] = time.get_turn() + HOURS(1);
      burials.erase(it);
      m->pause();
    }
    return true;
  }
// Digging
  if (m->pos != plot) {
    b.stage = 1;
    m->pause();
    return true;
  }
  if (++b.work < DIG_TURNS) {
    m->pause();
    return true;
  }
  Tile* t = map->get_tile(plot);
  Terrain* fresh = TERRAIN.lookup_name("fresh grave");
  if (t && fresh) t->set_terrain(fresh);
  grave_names.erase(Point(b.plot.x, b.plot.y));
  grave_text(plot, true);                // the name carved on the cross
  grave_buried[Point(b.plot.x, b.plot.y)] = time.get_turn();
  if (seen) {
    add_msg("%s buries %s.", capitalize(m->get_name_to_player()).c_str(),
            dead_name(b.corpse).c_str());
  }
  burials.erase(it);
  m->pause();
  return true;
}

// Before saving: anyone carrying a body sets it down (burials aren't saved)
void Game::drop_burial_bodies()
{
  for (std::map<int, Burial>::iterator it = burials.begin(); it != burials.end(); it++) {
    if (it->second.stage < 1) continue;
    Entity* e = entities.lookup_uid(it->first);
    Tripoint l = e ? e->pos : to_local(it->second.last);
    map->add_item(it->second.corpse, l.x, l.y, l.z);
  }
  burials.clear();
}

// ---------------------------------------------------------------------------
// Headstones and grave robbing.  `e` on a grave reads what's written on it
// (made up the first time anyone looks, then kept: grave_names) and offers to
// dig it up - an hour's work with a shovel or spade.  An islander of the
// place who sees you at it and you're shunned on the spot (property_crime
// with crime_grave).  Graves in ruins and lonely churchyards are nobody's.

namespace {

const char* EPITAPHS[] = {
  "Home from the sea.", "Rest easy now.", "Taken too soon.", "Kept the light burning.",
  "Fished these waters all their days.", "Beloved, and missed.",
  "The dead never had this one.", "Sleep sound.", "Gone on ahead.",
  "Until the tide turns.", "Who held the gate.", "Safe harbour at last.",
  "We will not forget.", "Found peace on the water."
};

bool is_grave_name(const std::string &n)
{
  return n == "grave" || n == "fresh grave";
}

} // namespace

std::string Game::grave_text(Tripoint local, bool fresh)
{
  Tripoint a = to_absolute(local);
  Point key(a.x, a.y);
  if (grave_names.count(key)) return grave_names[key];
  History &h = worldmap->history;
  int s = settlement_at(local);
  int now = time.get_year();
  int from = (s >= 0) ? h.settlements[s].founded : now - 40;
  int died = fresh ? now : rng(std::min(from, now), now);
  int born = died - rng(16, 82);
  std::string name = h.random_person_name(one_in(2));
  std::stringstream ss;
  if (fresh) {
    ss << "Carved on the cross: " << name << ", " << season_name(time.get_season()) << " " << died << ".";
  } else {
    ss << "The headstone reads: " << name << ", " << born << "-" << died << ". \"" <<
          EPITAPHS[rng(0, sizeof(EPITAPHS) / sizeof(EPITAPHS[0]) - 1)] << "\"";
  }
  grave_names[key] = ss.str();
  return ss.str();
}

bool Game::grave_interact(Tripoint t)
{
  std::string ter = map->get_name(t);
  if (!is_grave_name(ter)) return false;
  bool fresh = (ter == "fresh grave");
  std::string text = grave_text(t, fresh);
  long ch = popup_getkey("%s\n\n  a) Dig it up", text.c_str());
  if (ch != 'a' && ch != 'A') {
    return true;
  }
  if (best_quality("digging") < 2) {   // a spade or shovel (data/qualities.dat)
    add_msg("You have nothing to dig with.");
    return true;
  }
  start_work(WORK_DIG_GRAVE, fresh ? 1 : 0, t, -1, "", fresh ? 25 : 60,
             "digging up the grave");
  if (property_crime_grave(t)) {
    player->activity = Player_activity();
  }
  return true;
}

// Seen at it?  (each turn of the digging)
bool Game::property_crime_grave(Tripoint t)
{
  crime_grave = true;
  Entity* w = property_crime(t, GRUDGE_DAMAGE);
  crime_grave = false;
  return w != NULL;
}

void Game::finish_dig_grave()
{
  Tripoint t = work.target;
  Tile* tile = map->get_tile(t);
  if (!tile || !is_grave_name(map->get_name(t))) return;
  Terrain* open = TERRAIN.lookup_name("open grave");
  if (open) tile->set_terrain(open);
  Tripoint a = to_absolute(t);
  Point key(a.x, a.y);
  grave_names.erase(key);
  bool fresh = (work.index == 1);
// How long the body's been in the ground: under two days it's still whole,
// under a season and a half it's rotting, after that it's bones.  The old
// graves are years old.
  int age = 999;                                  // days
  if (fresh) {
    age = grave_buried.count(key) ? (time.get_turn() - grave_buried[key]) / DAYS(1) : 10;
  }
  grave_buried.erase(key);
  int state = (age < 2) ? 0 : (age < 30) ? 1 : 2;
  if (state == 0) {
    Item_type* ct = ITEM_TYPES.lookup_name("corpse");
    Monster_type* who = MONSTER_TYPES.lookup_name(one_in(4) ? "guard" : "settler");
    if (ct) {
      Item body(ct);
      if (who) body.set_corpse(who);
      body.set_body(body.get_uid(), faction_at(t));
      map->add_item(body, t);
    }
  } else {
    Item_type* bt = ITEM_TYPES.lookup_name(state == 1 ? "rotting body" : "skeleton");
    if (bt) map->add_item(Item(bt), t);
  }
  Item_group* g = ITEM_GROUPS.lookup_name(fresh ? "items_grave_fresh" : "items_grave");
  int n = 0;
  for (int k = 0; g && k < rng(1, 3); k++) {
    Item_type* it = g->pick_type();
    if (!it) continue;
    map->add_item(Item(it), t);
    n++;
  }
  if (state == 0) {
    add_msg("You open the grave. The body is still whole in its shroud.");
  } else if (state == 1) {
    add_msg("You open the grave. The stench hits you first; the body is rotting in its shroud.");
  } else {
    add_msg(fresh ? "You open the grave. Nothing left but bones." :
            n ? "You break into the coffin. Bones, and what they were buried with." :
                "You break into the coffin. Only bones.");
  }
  player->practice_skill(SKILL_CONSTRUCTION, 3);   // digging
}
