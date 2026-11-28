// Snakeskin: wild fruit.  Old orchards, berry thickets and desert cactus bear
// in their season; each plant can be picked once a season, and the tileset
// shows it bare afterwards.

#include "game.h"
#include "globals.h"
#include "rng.h"
#include "time.h"

namespace {

struct Fruit_plant {
  const char* terrain;
  Season season;
  const char* item;
  int lo, hi;
};

const Fruit_plant FRUIT[] = {
  { "apple tree",     SEASON_AUTUMN, "apple",        3, 6 },
  { "pear tree",      SEASON_AUTUMN, "pear",         2, 5 },
  { "cherry tree",    SEASON_SUMMER, "cherries",     2, 4 },
  { "plum tree",      SEASON_SUMMER, "plums",        2, 4 },
  { "blueberry bush", SEASON_SUMMER, "blueberries",  1, 3 },
  { "cactus",         SEASON_SUMMER, "prickly pear", 1, 2 },
};

const Fruit_plant* fruit_plant(const std::string &ter)
{
  for (int i = 0; i < sizeof(FRUIT) / sizeof(FRUIT[0]); i++) {
    if (ter == FRUIT[i].terrain) return &FRUIT[i];
  }
  return NULL;
}

int season_key(Time &t)
{
  return t.get_year() * 4 + int(t.get_season());
}

} // namespace

int fruit_season(const std::string &ter)
{
  const Fruit_plant* f = fruit_plant(ter);
  return f ? int(f->season) : -1;
}

bool is_tree_name(const std::string &ter)
{
  return ter == "tree" || ter == "small tree" || ter == "fungal tree" ||
         ter == "pine tree" || ter == "old oak" || ter == "dead tree" ||
         ter == "apple tree" || ter == "pear tree" || ter == "cherry tree" ||
         ter == "plum tree";
}

bool Game::plant_picked(Tripoint abs)
{
  std::map<Point, int, Pointcomp>::iterator it =
    plants_picked.find(Point(abs.x, abs.y));
  return it != plants_picked.end() && it->second == season_key(time);
}

// e on a fruit tree or bush: pick what's ripe.  False if it isn't one, or
// it's a tree with nothing on it (it can still be felled).
bool Game::harvest_plant(Tripoint local)
{
  const Fruit_plant* f = fruit_plant(map->get_name(local));
  if (!f) {
    return false;
  }
  Tripoint abs = to_absolute(local);
// Nothing to pick: say so; a tree then goes on to the felling question
  if (time.get_season() != f->season) {
    add_msg("Nothing's ripe on the %s.", f->terrain);
    return !is_tree_name(f->terrain);
  }
  if (plant_picked(abs)) {
    add_msg("The %s has been picked clean.", f->terrain);
    return !is_tree_name(f->terrain);
  }
  Item_type* type = ITEM_TYPES.lookup_name(f->item);
  if (!type) {
    return true;
  }
  std::map<int, std::pair<int, int> > had = carried_snapshot();
  int n = rng(f->lo, f->hi);
  for (int i = 0; i < n; i++) {
    Item it(type);
    it.prep_for_generation();
    if (!player->add_item(it)) {
      map->add_item(it, player->pos);
    }
  }
  plants_picked[Point(abs.x, abs.y)] = season_key(time);
  player->use_ap(150);
  theft_check(had, local);
  return true;
}
