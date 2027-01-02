/* Snakeskin: fishing with a rod, from the shore, a pier or a boat lying still.  A cast is timed work (WORK_FISH);
 * what takes the line is fought for, a popup a round.  A stretch of water fished all day runs low.
 */
#include <algorithm>
#include <cstdlib>
#include "game.h"
#include "globals.h"
#include "map.h"
#include "player.h"
#include "rng.h"
#include "skill.h"
#include "window.h"

extern const char* const FISHING_ROD = "fishing rod";
const int CAST = 6;

namespace {

bool water(Map* map, Tripoint p)
{
  Tile* t = map->get_tile(p);
  if (!t || !t->terrain) return false;
  const std::string &n = t->terrain->name;
  return n == "shallow water" || n == "deep water" || n == "shallow salt water" || n == "deep salt water" || n == "reef";
}

bool deep(Map* map, Tripoint p) { return map->get_tile(p)->terrain->name.compare(0, 4, "deep") == 0; }

bool salt(Map* map, Tripoint p)
{
  const std::string &n = map->get_tile(p)->terrain->name;
  return n == "reef" || n.find("salt") != std::string::npos;
}

// A puddle has nothing in it
bool room_for_fish(Map* map, Tripoint p)
{
  int n = 0;
  for (int dx = -3; dx <= 3; dx++) {
    for (int dy = -3; dy <= 3; dy++) n += water(map, p + Point(dx, dy));
  }
  return n >= 12;
}

}

bool Game::has_rod()
{
  if (player->weapon.is_real() && player->weapon.get_name() == FISHING_ROD) return true;
  for (int i = 0; i < player->inventory.size(); i++) {
    if (player->inventory[i].get_name() == FISHING_ROD) return true;
  }
  return false;
}

// Where a cast that way lands: the deepest water in reach.  How good it is, 0 for none
int Game::cast_lands(Tripoint from, Point dir, Tripoint &where)
{
  int best = 0;
  bool out = false;
  for (int d = 1; d <= CAST && (dir.x || dir.y); d++) {
    Tripoint p = from + Point(dir.x * d, dir.y * d);
    if (boat.exists && boat_occupies(p)) continue;
    if (!water(map, p)) {
      if (out || map->move_cost(p) == 0) break;
      continue;
    }
    out = true;
    if (entities.entity_at(p) || ship_at(p)) break;
    int worth = (deep(map, p) ? 10 : 1) + std::min(d, 4);
    if (worth > best && room_for_fish(map, p)) {
      best = worth;
      where = p;
    }
  }
  return best;
}

// Cast that way; no way given: where you're facing, else the best water round you
void Game::go_fishing(Point dir)
{
  Tripoint at;
  if (aboard && throttle != 0) {
    add_msg("She's making too much way to fish from.");
    return;
  }
  int got = cast_lands(player->pos, dir, at);
  if (!got && !dir.x && !dir.y) {
    got = cast_lands(player->pos, Point(face_dx, face_dy), at);
    for (int dx = -1; dx <= 1 && !got; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        Tripoint p;
        int worth = cast_lands(player->pos, Point(dx, dy), p);
        if (worth > got) {
          got = worth;
          at = p;
        }
      }
    }
  }
  if (!got) {
    add_msg("There's no water here to fish.");
    return;
  }
  if (player->weapon.get_name() != FISHING_ROD) {
    for (int i = 0; i < player->inventory.size(); i++) {
      if (player->inventory[i].get_name() != FISHING_ROD) continue;
      wield_item(player->inventory[i]);
      break;
    }
    if (player->weapon.get_name() != FISHING_ROD) return;
  }
  int minutes = std::max(6, (int)rng(10, 25) - player->skills.get_level(SKILL_SURVIVAL));
  start_work(WORK_FISH, -1, at, -1, "", minutes, "fishing");
}

void Game::finish_fishing()
{
  Tripoint at = work.target;
  if (player->weapon.get_name() != FISHING_ROD || !water(map, at)) return;
  bool is_deep = deep(map, at), is_salt = salt(map, at);
  int skill = player->skills.get_level(SKILL_SURVIVAL);
  Tripoint a = to_absolute(at);
  int key = (a.x / SUBMAP_SIZE) * WORLDMAP_SIZE + a.y / SUBMAP_SIZE, day = time.get_turn() / DAYS(1);
  std::pair<int, int> &taken = fished[key];             // the day, and how many that day
  if (taken.first != day) taken = std::make_pair(day, 0);
  float light = time.daylight();
  int w = weather_now();
  int chance = 50 + std::min(25, 5 * skill) + (is_deep ? 15 : 0) + (light > 0.05f && light < 0.95f ? 15 : 0) +
               (w == WEATHER_DRIZZLE || w == WEATHER_RAIN ? 10 : 0) -
               (time.get_season() == SEASON_WINTER ? 15 : 0) - 12 * taken.second;
  if (rng(1, 100) > std::max(3, std::min(92, chance))) {
    add_msg(one_in(6) ? "You pull in a fistful of weed." : "Nothing takes the line.");
    player->practice_skill(SKILL_SURVIVAL, 1);
    return;
  }
  int roll = rng(1, 100) + (is_deep ? 10 : -10);
  int size = roll > 92 ? 3 : roll > 62 ? 2 : 1;
  const char* SEA[] = { "herring", "mackerel", "mullet", "bass", "pollock", "cod" };
  const char* LAKE[] = { "perch", "roach", "trout", "bream", "pike", "carp" };
  std::string fish = (is_salt ? SEA : LAKE)[(size - 1) * 2 + rng(0, 1)];
  const char* PULL[] = { "", "Something small takes the line.", "Something takes the line and bends the rod.",
                         "Something heavy takes the line and nearly has the rod out of your hands." };
  const char* DOES[3][3] = {
    { "It comes in toward you.", "The line goes slack. It's tiring.", "It turns on its side near the top." },
    { "It leaps and shakes its head.", "It thrashes at the top of the water.", "It jerks at the hook, this way and that." },
    { "It runs for open water.", "It dives, and the line screams out.", "It pulls away hard." } };
  std::string said = PULL[size];
  int in = 0, slips = 0, rounds = 0;
  while (in < size) {
    int does = size == 1 ? 0 : rng(0, 2);
    draw_all();
    long ch = popup_getkey("%s\n%s\n\n  r) Reel in\n  h) Hold\n  g) Give line", said.c_str(), DOES[does][rng(0, 2)]);
    int did = (ch == 'r' || ch == 'R') ? 0 : (ch == 'g' || ch == 'G') ? 2 : 1;
    rounds++;
    if (did == does) {
      in++;
      said = "It's closer.";
      continue;
    }
    said = does == 0 ? "You gain nothing on it." : "The rod creaks.";
    if (does == 0 && ++slips < 3) continue;
    if (rng(1, 100) <= 60 - 5 * std::min(8, skill) || slips >= 3) {
      add_msg(does == 2 && did == 0 ? "<c=yellow>The line snaps. It was a big one.<c=/>" : "<c=yellow>It slips the hook and is gone.<c=/>");
      player->use_ap(100 * rounds);
      player->practice_skill(SKILL_SURVIVAL, 2);
      return;
    }
  }
  player->use_ap(100 * rounds);
  taken.second++;
  int n = size == 3 ? 4 : size;
  Item_type* type = ITEM_TYPES.lookup_name("raw fish");
  for (int i = 0; type && i < n; i++) {
    Item it(type);
    it.prep_for_generation();
    if (!player->add_item(it)) map->add_item(it, player->pos);
  }
  std::string what = size == 3 ? "a great " + fish : size == 2 ? "a good-sized " + fish : "a small " + fish;
  add_msg("<c=ltcyan>You land %s.<c=/>", what.c_str());
  player->practice_skill(SKILL_SURVIVAL, 2 + size * 2);
}
