#include "game.h"
#include "history.h"
#include "monster.h"
#include "window.h"
#include "rng.h"
#include "globals.h"
#include <algorithm>
#include <sstream>

/* Bandit play, and what anyone can do at sea that bandits live by.
 *
 * - Gangs: bandits are friendly to a bandit player whose standing with their
 *   gang is above -20 (your own gang, and gangs you're not at war with).
 * - Merchant luggers ply between harbors.  Anyone can hail one alongside to
 *   trade, or rob her; bandits make a living of it, and the luggers run from
 *   a bandit's boat.  Sinking one spills her cargo.  Either way her owners
 *   hear of it.
 * - Tribute: at a harbor that's shut to you, a bandit can demand money for
 *   leaving it alone.  Guns on the deck make the point.
 */

namespace {

std::string mon_name(Entity* ent)
{
  if (!ent || !ent->is_monster()) return "";
  Monster* m = static_cast<Monster*>(ent);
  return m->type ? m->type->name : "";
}

std::string num_str(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

} // namespace

bool Game::gang_friendly_at(Tripoint local)
{
  if (home_kind() != FACTION_BANDITS || !worldmap) return false;
  int fac = faction_at(local);
  History &h = worldmap->history;
  if (fac < 0 || fac >= h.factions.size() || h.factions[fac].type != FACTION_BANDITS) {
    fac = home_faction;       // bandits away from a lair: assume they're yours
  }
  return get_standing(fac) > -20;
}

// The faction a merchant out here sails for: the nearest harbor that isn't a
// lair, within 40 leagues.  -1 if there's none.
int Game::merchant_owner(Point here)
{
  History &h = worldmap->history;
  int best = -1, best_d = 41;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &st = h.settlements[s];
    if (st.state != SETTLEMENT_ALIVE || h.factions[st.faction].type == FACTION_BANDITS) {
      continue;
    }
    int d = rl_dist(here, st.pos);
    if (d < best_d) { best_d = d; best = st.faction; }
  }
  return best;
}

// A merchant lugger: a real ship out of the nearest harbor of theirs, sailing
// in from over the horizon (or, for the debug key, a few tiles off)
bool Game::spawn_merchant(int faction, bool close)
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  int best = -1, best_d = 9999;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &st = h.settlements[s];
    if (st.state != SETTLEMENT_ALIVE || st.faction != faction) continue;
    int d = rl_dist(here, st.pos);
    if (d < best_d) { best_d = d; best = s; }
  }
  return best != -1 && spawn_ship(SHIP_TRADER, best, close, true);
}

// Every turn, for each merchant in the water: run from bandits, wander
// otherwise, and when she's alongside, hail her.
void Game::merchant_tick(Entity* ent, int d, bool &gone)
{
  History &h = worldmap->history;
  int mf = merchant_faction.count(ent->uid) ? merchant_faction[ent->uid] : -1;
  bool flee = (home_kind() == FACTION_BANDITS) ||
              (ent->is_monster() && static_cast<Monster*>(ent)->angry);
  if (d > 50 && one_in(30)) {
    gone = true;               // hull down over the horizon
    return;
  }
// Move: away from you if she's afraid, else idly along
  if (!one_in(3)) {
    Tripoint best = ent->pos;
    int best_score = -9999;
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        Tripoint p(ent->pos.x + dx, ent->pos.y + dy, ent->pos.z);
        if ((dx || dy) && (!map->has_flag(TF_WATER, p) || entities.entity_at(p) ||
                           boat_occupies(p) || map->get_name(p) == "reef")) {
          continue;
        }
        bool hail = !flee && aboard && !merchant_met.count(ent->uid) && d <= 40;   // she comes to you
        int score = flee && d <= 14 ? rl_dist(p, player->pos) * 10 :
                    hail ? -hull_distance(p) * 10 : rng(0, 10);
        if (score > best_score) { best_score = score; best = p; }
      }
    }
    ent->pos = best;
  }
  if (!aboard || d > 1 || merchant_met.count(ent->uid)) return;
  merchant_met[ent->uid] = 1;
  std::string owner = (mf >= 0) ? h.factions[mf].name : std::string("nobody you know");
  draw_all();
  long ch = popup_getkey("A merchant lugger out of %s is alongside, her crew "
                         "watching you.\n\n"
                         "  a) 3 bottles of water   $14\n"
                         "  b) 2 bandages           $18\n"
                         "  c) patch 10 hull        $45\n"
                         "  r) rob her\n\n"
                         "  You have $%d.   Any other key: let her go",
                         owner.c_str(), cash);
  if (ch == 'r' || ch == 'R') {
    rob_merchant(ent, mf);
    gone = true;
    return;
  }
  int cost = (ch == 'a') ? 14 : (ch == 'b') ? 18 : (ch == 'c') ? 45 : 0;
  if (cost == 0) {
    add_msg("The lugger stands off.");
    return;
  }
  if (cash < cost) {
    add_msg("\"Come back when you've the money.\"");
    return;
  }
  cash -= cost;
  if (ch == 'c') {
    boat.hull = std::min(boat.hull_max, boat.hull + 10);
  } else {
    Item_type* t = ITEM_TYPES.lookup_name(ch == 'a' ? "water" : "bandages");
    for (int i = 0; t && i < (ch == 'a' ? 3 : 2); i++) {
      Item it(t);
      it.prep_for_generation();
      if (!player->add_item(it)) map->add_item(it, player->pos);
    }
  }
  add_msg("You pay $%d. \"Fair winds.\"", cost);
}

void Game::rob_merchant(Entity* ent, int mf)
{
  History &h = worldmap->history;
  bool armed = boat.guns_mg > 0 || boat.guns_cannon > 0 ||
               (player->weapon.is_real() &&
                player->weapon.get_item_class() == ITEM_CLASS_LAUNCHER);
  if (!armed && one_in(2)) {
    player->take_damage(DAMAGE_BASH, rng(6, 14), "a boathook", BODY_PART_TORSO);
    add_msg("<c=ltred>Her crew beat you back with boathooks and crowd on sail.<c=/>");
    if (mf >= 0) change_standing(mf, -8, false);
    return;
  }
  int space = boat.hold_max - hold_used();
  int take = std::min(space, (int)rng(2, 4));
  if (take > 0) {
    for (int i = 0; i < take; i++) add_own_crate(rng(0, 9));
    add_msg("<c=yellow>Her crew put up their hands. You take %d crate%s and "
            "send her on her way.<c=/>", take, take == 1 ? "" : "s");
  } else {
    int money = rng(30, 90);
    cash += money;
    add_msg("<c=yellow>Your hold's full; you take the strongbox instead: "
            "$%d.<c=/>", money);
  }
  if (mf >= 0) {
    change_standing(mf, -15, false);
    add_grudge(mf, GRUDGE_THEFT);
  }
  quest_event(QUEST_RAID, "");
  (void)h;
}

// A merchant you sank: her cargo floats free, and her owners hear of it
void Game::merchant_sunk(Entity* ent)
{
  int mf = merchant_faction.count(ent->uid) ? merchant_faction[ent->uid] : -1;
  Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
  int made = 0;
  for (int i = 0; crate && i < 20 && made < 3; i++) {
    Tripoint p(ent->pos.x + rng(-2, 2), ent->pos.y + rng(-2, 2), ent->pos.z);
    if (!map->has_flag(TF_WATER, p) || map->furniture_at(p) || boat_occupies(p)) continue;
    Furniture f;
    f.set_type(crate);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, p);
    made++;
  }
  if (player_sees(ent->pos)) {
    add_msg("<c=yellow>The lugger goes down by the head. Crates bob up where "
            "she sank.<c=/>");
  }
  if (mf >= 0) {
    change_standing(mf, -20, false);
    add_grudge(mf, GRUDGE_BLOOD);
  }
  quest_event(QUEST_RAID, "");
}

// Tribute from a harbor that's shut to you.  Returns what to show.
std::string Game::demand_tribute(int s)
{
  History &h = worldmap->history;
  Hist_settlement &st = h.settlements[s];
  int day = time.get_turn() / DAYS(1);
  if (tribute_day.count(s) && day - tribute_day[s] < 5) {
    return "\"You've had your money this week. Go.\"";
  }
  int fire = boat.guns_mg * 2 + boat.guns_cannon * 3 + boat_rank(boat.cls);
  if (player->weapon.is_real() && player->weapon.get_item_class() == ITEM_CLASS_LAUNCHER) {
    fire += 2;
  }
  int resist = st.defense / 10 + st.population / 100 +
               (h.factions[st.faction].type == FACTION_MILITARY ? 3 : 0);
  int chance = std::max(10, std::min(90, 50 + (fire - resist) * 10));
  if (rng(1, 100) > chance) {
    change_standing(st.faction, -5, false);
    tribute_day[s] = day;
    return "\"Come and take it.\" The guards cock their rifles.";
  }
  int pay = 20 + st.population / 5 + fire * 5;
  cash += pay;
  player->practice_skill(SKILL_SPEECH, 4);
  tribute_day[s] = day;
  change_standing(st.faction, -8, false);
  add_grudge(st.faction, GRUDGE_THEFT);
  quest_event(QUEST_EXTORT, "", s);
  return "They pay $" + num_str(pay) + " to see the back of you.";
}
