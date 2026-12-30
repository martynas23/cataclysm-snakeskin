// Snakeskin: wild fruit.  Old orchards, berry thickets and desert cactus bear
// in their season; each plant can be picked once a season, and the tileset
// shows it bare afterwards.

#include <algorithm>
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

// Snakeskin: the trees a note in a bottle goes by (notes.cpp), or -1:
// 0 struck by lightning, 1 a cross cut in it, 2 a rag tied round it
int marked_tree(const std::string &ter)
{
  return ter == "lightning-struck tree" ? 0 : ter == "cross-cut oak" ? 1 : ter == "rag-tied pine" ? 2 : -1;
}

bool is_tree_name(const std::string &ter)
{
  return ter == "tree" || ter == "small tree" || ter == "fungal tree" ||
         ter == "pine tree" || ter == "old oak" || ter == "dead tree" ||
         ter == "apple tree" || ter == "pear tree" || ter == "cherry tree" ||
         ter == "plum tree" || marked_tree(ter) >= 0;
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
  int n = rng(f->lo, f->hi) + player->skills.get_level(SKILL_BOTANY) / 2;   // knows where to look
  player->practice_skill(SKILL_BOTANY, 1);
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

// Snakeskin: wild herbs grow among flowers, heather and brush - spring to
// autumn, once a season per patch.  Botany finds more of them, and finds them
// more often.
bool Game::forage_spot(Tripoint local)
{
  if (!map || time.get_season() == SEASON_WINTER) return false;
  Tile* t = map->get_tile(local);
  if (!t || !t->terrain || t->furniture.is_real()) return false;
  const std::string &n = t->terrain->name;
  if (n != "wildflowers" && n != "bluebells" && n != "heather" && n != "tall grass" &&
      n != "underbrush") return false;
  return !plant_picked(to_absolute(local));
}

bool Game::forage_herbs(Tripoint local)
{
  if (!forage_spot(local)) return false;
  Item_type* type = ITEM_TYPES.lookup_name("wild herbs");
  if (!type) return false;
  int bot = player->skills.get_level(SKILL_BOTANY);
  Tripoint abs = to_absolute(local);
  plants_picked[Point(abs.x, abs.y)] = season_key(time);
  player->use_ap(150);
  player->practice_skill(SKILL_BOTANY, 2);
  if (rng(1, 100) > std::min(90, 25 + 12 * bot)) {
    add_msg("You search the %s but find nothing worth taking.", map->get_name(local).c_str());
    return true;
  }
  std::map<int, std::pair<int, int> > had = carried_snapshot();
  int n = rng(1, 2) + (bot >= 3 ? 1 : 0) + (bot >= 6 ? 1 : 0);
  for (int i = 0; i < n; i++) {
    Item it(type);
    it.prep_for_generation();
    if (!player->add_item(it)) map->add_item(it, player->pos);
  }
  add_msg("You gather %s.", n == 1 ? "a bunch of wild herbs" : (std::to_string(n) + " bunches of wild herbs").c_str());
  theft_check(had, local);
  return true;
}
