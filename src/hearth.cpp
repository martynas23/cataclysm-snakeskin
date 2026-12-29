// Snakeskin: fires you light and keep - a wood stove, a fireplace or a fire
// pit takes a "hearth fire" (a field that doesn't spread and burns for as long
// as its fuel lasts; fields are saved with the map). Near one you warm up and
// dry out (climate.cpp).
#include "game.h"
#include "globals.h"
#include "field.h"
#include "window.h"
#include "rng.h"
#include <algorithm>
#include <sstream>

int quest_item_count(Player* p, const std::string &name);
void quest_take_items(Player* p, const std::string &name, int n);

namespace {

struct Fuel { const char* item; int turns; const char* label; };
const Fuel FUELS[] = {
  { "log",           1800, "a log (three hours)" },
  { "coal",          1200, "coal (two hours)" },
  { "charcoal",       900, "charcoal (an hour and a half)" },
  { "wood plank",     600, "a plank (an hour)" },
  { "chunk of wood",  400, "a chunk of wood (forty minutes)" },
  { "tree branch",    250, "a branch (twenty-five minutes)" },
  { "wood dowel",      60, "a dowel (a few minutes)" },
  { "rag",             60, "a rag (a few minutes)" },
};
const int NFUELS = sizeof(FUELS) / sizeof(FUELS[0]);
const int MAX_BURN = 6000;           // ten hours stacked at most

std::string hours_text(int turns)
{
  int minutes = turns / 10;
  std::stringstream ss;
  if (minutes < 50) ss << "less than an hour";
  else if (minutes < 90) ss << "about an hour";
  else ss << "about " << (minutes + 30) / 60 << " hours";
  return ss.str();
}

} // namespace

bool Game::is_hearth(const std::string &terrain)
{
  return terrain == "wood stove" || terrain == "fireplace" || terrain == "fire pit" ||
         terrain == "forge";
}

// Turns of fire left on a hearth tile, 0 if it's cold
int Game::hearth_burning(Tripoint t)
{
  Field* f = map->field_at(t);
  if (!f || !f->is_valid() || !f->type || f->type->name != "hearth fire") return 0;
  return f->get_full_duration();
}

bool Game::tend_hearth(Tripoint t)
{
  std::string ter = map->get_name(t);
  if (!is_hearth(ter)) {
    return false;
  }
  Field_type* ft = FIELDS.lookup_name("hearth fire");
  if (!ft) {
    return false;
  }
  int left = hearth_burning(t);
  bool lit = left > 0;
  bool lighter = quest_item_count(player, "lighter") > 0;
  bool drill = quest_item_count(player, "fire drill") > 0;
  if (!lit && !lighter && !drill) {
    add_msg("You have nothing to light the %s with.", ter.c_str());
    return true;
  }
  std::vector<int> have;
  for (int i = 0; i < NFUELS; i++) {
    if (have_amount(FUELS[i].item) > 0) have.push_back(i);   // pack or ground beside you
  }
  if (have.empty()) {
    add_msg(lit ? "You have nothing to feed the fire." : "You have nothing to burn.");
    return true;
  }
  std::stringstream menu;
  if (lit) {
    menu << "The fire in the " << ter << " has " << hours_text(left) << " left in it.\n\n";
  } else {
    menu << "The " << ter << " is cold.\n\n";
  }
  for (int k = 0; k < have.size(); k++) {
    menu << "  " << char('a' + k) << ") " << (lit ? "Feed it " : "Light it with ") <<
            FUELS[have[k]].label << "\n";
  }
  long ch = popup_getkey("%s", menu.str().c_str());
  int pick = (ch >= 'a' && ch < 'a' + (int)have.size()) ? have[ch - 'a'] : -1;
  if (pick < 0) {
    return true;
  }
  if (lit && left + FUELS[pick].turns > MAX_BURN + 600) {
    add_msg("The %s is full; the fire has all it can take.", ter.c_str());
    return true;
  }
  use_amount(FUELS[pick].item, 1);
  Field fire(ft, 0, "you");
  fire.set_duration(FUELS[pick].turns);
  map->add_field(fire, t);
  if (lit) {
    add_msg("You feed the fire.");
    player->use_ap(100);
  } else if (lighter) {
    add_msg("You light a fire in the %s.", ter.c_str());
    player->use_ap(300);
  } else {
    add_msg("You work the fire drill until the tinder catches, and the %s takes.",
            ter.c_str());
    player->use_ap(1500);
  }
  return true;
}

// How close a fire warms you: a lit stove or fireplace heats the room it's in,
// an open fire only those sitting by it
bool Game::near_fire()
{
  bool indoors = map->has_flag(TF_INDOORS, player->pos);
  for (int dx = -6; dx <= 6; dx++) {
    for (int dy = -6; dy <= 6; dy++) {
      int d = std::max(std::abs(dx), std::abs(dy));
      Tripoint p = player->pos + Point(dx, dy);
      Tile* t = map->get_tile(p);
      if (!t || !t->field.is_valid() || !t->field.type) continue;
      const std::string &n = t->field.type->name;
      if (n == "fire" && d <= 3) return true;
      if (n == "hearth fire" && (d <= 2 || (indoors && d <= 6 &&
                                            map->has_flag(TF_INDOORS, p)))) {
        return true;
      }
    }
  }
  return false;
}

// ---- A blaze's heat: a house fire scorches anyone standing near it, not only
// whoever steps into the flames.  Fire = level 1 ("fire"), 2 ("raging fire");
// a small fire only warms.  Creatures that feel it back away.
void Game::fire_heat_tick()
{
  if (!map || !player) return;
  bool told = false;
  std::list<Entity*>::iterator it;
  for (it = entities.instances.begin(); it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (!e || e->dead) continue;
    if (!e->is_player() && crew_ship.count(e->uid) && !crew_ashore(e->uid)) continue;
    int heat = 0;
    Tripoint hottest = e->pos;
    for (int dx = -2; dx <= 2; dx++) {
      for (int dy = -2; dy <= 2; dy++) {
        if (dx == 0 && dy == 0) continue;
        Tripoint p = e->pos + Point(dx, dy);
        Tile* t = map->get_tile(p);
        if (!t || !t->field.is_valid() || !t->field.type ||
            t->field.type->name != "fire") continue;
        int d = std::max(std::abs(dx), std::abs(dy));
        int h = (t->field.level >= 2) ? (d == 1 ? 3 : 1) : (t->field.level == 1 && d == 1 ? 1 : 0);
        if (h > heat) {
          heat = h;
          hottest = p;
        }
      }
    }
    if (heat <= 0) continue;
    int dam = (heat == 3) ? rng(3, 6) : (heat == 1 && one_in(2)) ? rng(1, 2) : 0;
    if (dam > 0) {
      const Body_part parts[] = { BODY_PART_TORSO, BODY_PART_LEFT_ARM, BODY_PART_RIGHT_ARM,
                                  BODY_PART_HEAD, BODY_PART_LEFT_HAND, BODY_PART_RIGHT_HAND };
      e->take_damage_no_armor(DAMAGE_FIRE, dam, "the blaze", parts[rng(0, 5)]);
      if (e->is_player() && !told) {
        add_msg(heat == 3 ? "<c=red>The heat of the blaze scorches you!<c=/>" :
                            "<c=ltred>The heat of the fire stings your skin.<c=/>");
        told = true;
      }
    }
// Anyone but you steps back from it
    if (!e->is_player() && e->action_points > 0) {
      Tripoint best = e->pos;
      int best_d = rl_dist(e->pos, hottest);
      for (int dx = -1; dx <= 1; dx++) {
        for (int dy = -1; dy <= 1; dy++) {
          Tripoint p = e->pos + Point(dx, dy);
          int d = rl_dist(p, hottest);
          if (d > best_d && e->can_move_to(map, p)) {
            Tile* t = map->get_tile(p);
            if (t && t->field.is_valid() && t->field.type && t->field.type->name == "fire") continue;
            best_d = d;
            best = p;
          }
        }
      }
      if (!(best == e->pos)) {
        e->move_to(map, best);
      }
    }
  }
}
