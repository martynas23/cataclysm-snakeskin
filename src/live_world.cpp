#include "game.h"
#include "history.h"
#include "rng.h"
#include "globals.h"
#include "stringfunc.h"
#include <sstream>
#include <algorithm>

/* Snakeskin: the world goes on while you play.  At every change of season the
 * history simulation takes another step (History::live_season): settlements
 * grow, starve and wall themselves in, the dead overrun some, factions make
 * war and peace and raid each other, colonies go out, nomads move camp,
 * leaders die.  The world map follows (history_changed), and the submaps that
 * changed are rebuilt when you are next out of sight of them
 * (Submap_pool::stale).  Your home settlement never falls.  Work tied to a
 * place that is gone is called off.
 */

namespace {

std::string fate_of(const Hist_settlement &s)
{
  switch (s.state) {
    case SETTLEMENT_OVERRUN:   return "the dead have taken " + s.name;
    case SETTLEMENT_RAZED:     return s.name + " has been burned out";
    case SETTLEMENT_ABANDONED: return s.name + " stands empty";
    default:                   return s.name + " is gone";
  }
}

bool alive(History &h, int s)
{
  return s >= 0 && s < h.settlements.size() &&
         h.settlements[s].state == SETTLEMENT_ALIVE;
}

} // namespace

// Called every turn: one world turn for every season that has begun since.
void Game::season_tick()
{
  int now = time.get_year() * 4 + (int)time.get_season();
  if (world_season < 0 || now < world_season) {
    world_season = now;
    return;
  }
  int n = 0;
  while (world_season < now && n < 8) {
    world_season++;
    n++;
    world_turn(world_season / 4);
  }
  world_season = now;
}

void Game::world_turn(int year)
{
  if (!worldmap) return;
  History &h = worldmap->history;
  if (h.events.empty()) return;
  int nfac = h.factions.size();
  std::vector<int> old_type(nfac);
  for (int f = 0; f < nfac; f++) old_type[f] = h.factions[f].type;
  std::vector<int> changed;
// The story's targets wait for you (story.cpp: story_pick_targets)
  h.keep_set.clear();
  h.keep_isl.clear();
  if (story_chapter >= 1 && story_chapter <= 5) {
    int kind = home_kind();
    if (kind == FACTION_SETTLERS || kind == FACTION_NOMADS || kind == FACTION_MACHINISTS) {
      if (story_target >= 0) h.keep_isl.insert(story_target);
    } else if (kind == FACTION_TRADERS) {
      if (story_target >= 0) h.keep_set.insert(story_target);
      if (story_target2 >= 0) h.keep_isl.insert(story_target2);
    } else if (kind == FACTION_MILITARY || kind == FACTION_BANDITS) {
      if (story_target >= 0) h.keep_set.insert(story_target);
    }
  }
  std::vector<int> before_total(h.settlements.size());
  for (int s = 0; s < h.settlements.size(); s++) before_total[s] = worldmap->people_total(s);
  h.live_season(year, home_settlement, changed);
  town_deaths.clear();
  h.keep_set.clear();
  h.keep_isl.clear();

// Who you are to factions that weren't there before, or turned pirate
  bool bandit = (home_kind() == FACTION_BANDITS);
  get_standing(0);
  standing.resize(h.factions.size(), 0);
  for (int f = 0; f < h.factions.size(); f++) {
    if (f == home_faction) continue;
    bool pirate = (h.factions[f].type == FACTION_BANDITS);
    if (f >= nfac) {
      int p = h.factions[f].parent;
      if (pirate) {
        standing[f] = bandit ? -10 : -60;
      } else if (p >= 0 && p < nfac) {
        standing[f] = standing[p];
      }
    } else if (pirate && old_type[f] != FACTION_BANDITS) {
      standing[f] = bandit ? std::max(standing[f], -10) : std::min(standing[f], -60);
    }
  }

  world_changed(changed);
// Grown or shrunk: as many islanders about as its people warrant
  std::vector<int> moved;
  for (int s = 0; s < before_total.size(); s++) {
    if (h.settlements[s].state == SETTLEMENT_ALIVE &&
        worldmap->people_total(s) != before_total[s]) moved.push_back(s);
  }
  settle_people(moved);
}

// Each tile of these settlements gets its share of islanders (people_target):
// those already about count, the rest wait to turn up when the place is next
// loaded (the tile's spawns); too many and the spare ones out of your sight
// go (moved away, or died in the raid).
void Game::settle_people(const std::vector<int> &sets)
{
  if (sets.empty() || !worldmap) return;
  History &h = worldmap->history;
  Monster_genus *people = MONSTER_GENERA.lookup_name("people"),
                *bandits = MONSTER_GENERA.lookup_name("bandits");
  if (!people || !bandits) return;
// Who's about, by world tile
  std::map<int, std::vector<Entity*> > about;
  std::set<Entity*> drop;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (!e->is_monster() || e->dead || crew_ship.count(e->uid)) continue;
    Monster* m = static_cast<Monster*>(e);
    if (!m->type || !m->type->genus || m->has_post || burials.count(m->uid)) continue;
// Snakeskin: someone who gave you work, or told you their name, stays put
    if (quest_giver_of(e) >= 0) continue;
    if (people_known.count(e->uid) && people_known[e->uid].known) continue;
    if (m->type->genus != people && m->type->genus != bandits) continue;
    Tripoint a = to_absolute(e->pos);
    about[(a.x / SUBMAP_SIZE) * WORLDMAP_SIZE + a.y / SUBMAP_SIZE].push_back(e);
  }
  for (int k = 0; k < sets.size(); k++) {
    int s = sets[k];
    if (s < 0 || s >= h.settlements.size() || h.settlements[s].state != SETTLEMENT_ALIVE) continue;
    Monster_genus* g = (h.factions[h.settlements[s].faction].type == FACTION_BANDITS) ?
                       bandits : people;
    std::vector<Point> tiles = worldmap->settlement_tiles(s);
    for (int i = 0; i < tiles.size(); i++) {
      Point p = tiles[i];
      int want = worldmap->people_target(s, p);
      std::vector<Entity*> &here = about[p.x * WORLDMAP_SIZE + p.y];
      std::vector<Monster_spawn>* sp = worldmap->get_spawns(p.x, p.y);
      if (!sp) continue;
      int pending = 0;
      for (int j = 0; j < sp->size(); j++) {
        if ((*sp)[j].genus == g) pending += (*sp)[j].population;
      }
      int extra = (int)here.size() + pending - want;
      if (extra < 0) {                       // more to come
        Monster_spawn add;
        add.genus = g;
        add.population = -extra;
        sp->push_back(add);
        continue;
      }
      for (int j = 0; j < sp->size() && extra > 0; j++) {   // fewer to come
        if ((*sp)[j].genus != g) continue;
        int cut = std::min(extra, (*sp)[j].population);
        (*sp)[j].population -= cut;
        extra -= cut;
      }
      bool in_view = map && p.x >= map->posx && p.x < map->posx + MAP_SIZE &&
                     p.y >= map->posy && p.y < map->posy + MAP_SIZE;
      for (int j = 0; j < here.size() && extra > 0 && !in_view; j++) {
        drop.insert(here[j]);                // gone, out of your sight
        extra--;
      }
    }
  }
// The spare ones leave no bodies: take them off quietly
  std::list<Entity*>::iterator it = entities.instances.begin();
  while (!drop.empty() && it != entities.instances.end()) {
    Entity* e = *it;
    if (drop.count(e)) {
      drop.erase(e);
      it = entities.erase(it);
      delete e;
    } else {
      it++;
    }
  }
}

// The world moved on under these settlements: the map follows, and work
// for places that are gone is off
void Game::world_changed(const std::vector<int> &changed, bool witnessed)
{
  History &h = worldmap->history;
  if (!changed.empty()) {
    std::vector<Point> tiles = worldmap->history_changed(changed);
    if (!witnessed) SUBMAP_POOL.refresh_tiles(tiles);      // else the place stays as you left it
// The people you met at a place that's gone are gone too (out of your sight:
// creatures keep their place in the world while you're away).  The dead and
// raiders leave bodies; those who moved away leave nothing.
    std::map<int, int> gone;          // world tile -> settlement state there
    for (int i = 0; i < tiles.size(); i++) {
      Point p = tiles[i];
      if (map && p.x >= map->posx && p.x < map->posx + MAP_SIZE &&
          p.y >= map->posy && p.y < map->posy + MAP_SIZE) continue;
      int s = worldmap->footprint_settlement(p.x, p.y);
      for (int k = 0; k < changed.size(); k++) {
        if (h.settlements[changed[k]].pos == p) s = changed[k];
      }
      int state = (s >= 0) ? h.settlements[s].state : SETTLEMENT_ABANDONED;
      if (state != SETTLEMENT_ALIVE) gone[p.x * WORLDMAP_SIZE + p.y] = state;
    }
    std::list<Entity*>::iterator it = entities.instances.begin();
    while (!gone.empty() && it != entities.instances.end()) {
      Entity* e = *it;
      std::string g;
      if (e->is_monster()) {
        Monster* m = static_cast<Monster*>(e);
        if (m->type && m->type->genus) g = m->type->genus->name;
      }
      Tripoint a = to_absolute(e->pos);
      int key = (a.x / SUBMAP_SIZE) * WORLDMAP_SIZE + a.y / SUBMAP_SIZE;
      if (e->dead || (g != "people" && g != "bandits") || crew_ship.count(e->uid) ||
          !gone.count(key)) {
        it++;
        continue;
      }
      if (gone[key] == SETTLEMENT_ABANDONED) {
        it = entities.erase(it);
        delete e;
      } else {
        e->dead = true;
        it++;
      }
    }
    clean_up_dead_entities();
    settle_people(changed);
  }
  std::set<int> told;
  if (witnessed) told.insert(changed.begin(), changed.end());
  for (int i = 0; i < contracts.size(); i++) {
    Contract &c = contracts[i];
    if (c.faction < 0 || alive(h, c.to)) continue;
    if (c.to >= 0 && c.to < h.settlements.size() && !told.count(c.to)) {
      add_msg("<c=yellow>Word reaches you: %s.<c=/>", fate_of(h.settlements[c.to]).c_str());
      told.insert(c.to);
    }
    if (c.crates > 0) {
      add_msg("The crates you carry for %s are yours now.",
              h.settlements[c.to].name.c_str());
    }
    c.faction = -1;
    c.pay = 0;
    c.lost = 0;
    c.overdue = false;
  }
  for (int i = (int)quests.size() - 1; i >= 0; i--) {
    Quest &q = quests[i];
    if (q.story) {                     // told at any of your people's harbors, while there is one
      if (home_faction >= 0 && !h.living_settlements(home_faction).empty()) continue;
      add_msg("<c=yellow>%s are no more.<c=/>", h.factions[q.faction].name.c_str());
      quests.erase(quests.begin() + i);
      continue;
    }
    int gone = -1;
    if (q.giver >= 0 && !alive(h, q.giver)) {
      gone = q.giver;
    } else if ((q.type == QUEST_COURIER || q.type == QUEST_EXTORT) &&
               q.target_place >= 0 && !alive(h, q.target_place)) {
      gone = q.target_place;
    }
    if (gone < 0 && q.type == QUEST_HIT && q.faction_target >= 0 &&
        q.faction_target < h.factions.size() &&
        (h.factions[q.faction_target].ended != -1 ||
         h.living_settlements(q.faction_target).empty())) {
      add_msg("<c=yellow>Word reaches you: %s are no more.<c=/>",
              h.factions[q.faction_target].name.c_str());
      add_msg("%s's job is off.", q.giver_name.c_str());
      quests.erase(quests.begin() + i);
      continue;
    }
    if (gone < 0) continue;
    if (!told.count(gone)) {
      add_msg("<c=yellow>Word reaches you: %s.<c=/>", fate_of(h.settlements[gone]).c_str());
      told.insert(gone);
    }
    add_msg("%s's job is off.", q.giver_name.c_str());
    quests.erase(quests.begin() + i);
  }
}

// ---- Towns that die while you're about

static bool one_of_theirs(Entity* e, bool lair)
{
  if (!e->is_monster() || e->pos.z < 0) return false;
  Monster* m = static_cast<Monster*>(e);
  return m->type && m->type->genus && m->type->genus->name == (lair ? "bandits" : "people");
}

int Game::town_heads(int s)
{
  History &h = worldmap->history;
  bool lair = h.factions[h.settlements[s].faction].type == FACTION_BANDITS;
  int n = 0;
  for (std::list<Entity*>::iterator it = entities.instances.begin(); it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (!e->dead && one_of_theirs(e, lair) && !crew_ship.count(e->uid) && settlement_at(e->pos) == s) n++;
  }
  std::vector<Point> tiles = worldmap->settlement_tiles(s);           // and those who haven't turned up yet
  for (int i = 0; i < tiles.size(); i++) {
    std::vector<Monster_spawn>* sp = worldmap->get_spawns(tiles[i].x, tiles[i].y);
    for (int k = 0; sp && k < sp->size(); k++) {
      if ((*sp)[k].genus && (*sp)[k].genus->name == (lair ? "bandits" : "people")) n += (*sp)[k].population;
    }
  }
  return n;
}

// Each islander about stands for some of the people: they go with them
void Game::townsman_died(Entity* ent)
{
  if (!worldmap || crew_ship.count(ent->uid)) return;
  int s = settlement_at(ent->pos);
  History &h = worldmap->history;
  if (s < 0 || h.settlements[s].state != SETTLEMENT_ALIVE ||
      !one_of_theirs(ent, h.factions[h.settlements[s].faction].type == FACTION_BANDITS)) return;
  Hist_settlement &set = h.settlements[s];
  set.population = std::max(1, set.population - set.population / (town_heads(s) + 1));
  town_deaths[s]++;
}

// A couple of survivors don't keep a harbor: no shops, no work, nobody to take a delivery
void Game::check_dead_towns()
{
  if (!worldmap || !map || time.get_turn() % 20) return;
  History &h = worldmap->history;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE || set.pos.x < map->posx || set.pos.y < map->posy ||
        set.pos.x >= map->posx + MAP_SIZE || set.pos.y >= map->posy + MAP_SIZE) continue;
    int died = town_deaths.count(s) ? town_deaths[s] : 0;
    if (!died && worldmap->people_total(s) < 10) continue;            // a camp was never more than a few
    int heads = town_heads(s);
    if (heads >= 3 && died < heads * 6) continue;
    int dead = 0;
    for (std::list<Entity*>::iterator it = entities.instances.begin(); it != entities.instances.end(); it++) {
      Monster* m = (*it)->is_monster() && !(*it)->dead ? static_cast<Monster*>(*it) : NULL;
      if (m && m->type && m->type->genus && m->type->genus->name == "zombies" && m->pos.z >= 0 &&
          settlement_at(m->pos) == s) dead++;
    }
    std::string name = set.name;
    h.fall(s, dead ? SETTLEMENT_OVERRUN : SETTLEMENT_ABANDONED,
           dead ? "The dead take " + name + "." : name + " is left with nobody to keep it.");
    town_deaths.erase(s);
    add_msg(heads ? "<c=ltred>There's hardly a soul left in %s. It's finished.<c=/>" :
                    "<c=ltred>There's nobody left alive in %s.<c=/>", name.c_str());
    world_changed(std::vector<int>(1, s), true);
  }
}
