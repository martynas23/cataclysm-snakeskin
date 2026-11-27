#include "game.h"
#include <queue>
#include <functional>
#include "history.h"
#include "window.h"
#include "rng.h"
#include "monster.h"
#include <sstream>
#include <algorithm>

/* Deadwater: dangers at sea - all of them happen on the map.
 *
 * Each time the boat sails into a new world tile there's a chance something
 * finds you (more in dangerous water near the mainland):
 *   storm        weather: the wind shoves the boat, waves batter the hull,
 *                crates go over the side, you can't see far
 *   drowned      the drowned dead swim out of the dark to drag you down
 *                (real monsters - fight them from the deck, or outrun them)
 *   raiders      a bandit skiff comes about and runs you down, shooting; if
 *                it gets alongside, they board and take your cargo
 *   patrol       a cutter from a faction that calls you a thief; it shoots,
 *                and if it catches you, you pay a fine or keep running
 *   flotsam      a sealed crate (furniture) floating in the water: sail onto
 *                it to haul it in - yours to sell
 * Reefs are terrain (see Submap::add_reefs): sailing over one tears the hull.
 * Lost crates still belong to the contract - miss the deadline and you're a
 * thief anyway, unless you pay the issuer for them (see port.cpp).
 * At hull 0 the boat sinks and you drown.
 */

namespace {

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

std::string type_name(Entity* ent)
{
  if (!ent || !ent->is_monster()) {
    return "";
  }
  Monster* mon = static_cast<Monster*>(ent);
  return mon->type ? mon->type->name : "";
}

bool is_sea_thing(const std::string &name)
{
  return name == "drowned" || name == "raider skiff" ||
         name == "patrol cutter";
}

} // namespace

// ---------------------------------------------------------------------------
// Encounters

void Game::sea_tick()
{
  if (!aboard || !worldmap) {
    return;
  }
  Point here = player_world_tile();
  if (here == last_sea_tile) {
    return;
  }
  last_sea_tile = here;
  sea_calm++;
  if (port_here() != -1 || worldmap->get_altitude(here.x, here.y) > 0 ||
      sea_calm < 3) {
    return;   // no trouble in harbor, over shallows, or right after trouble
  }
  int danger = worldmap->get_danger(here.x, here.y);
  int chance = 900 + danger * 10;     // per 10000: roughly one in 8 leagues
  if (TESTING_MODE) {
    chance *= 15;                     // --test: trouble finds you fast
  }
  if (rng(1, 10000) > chance) {
    return;
  }
  sea_calm = 0;
  sea_encounter();
}

// A water tile (local coords) between min_d and max_d from the boat
Tripoint Game::find_sea_spot(int min_d, int max_d)
{
  for (int tries = 0; tries < 200; tries++) {
    int d = rng(min_d, max_d);
    int dx = rng(-d, d), dy = rng(-d, d);
    if (std::max(abs(dx), abs(dy)) < min_d) {
      continue;
    }
    Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
    if (map->has_flag(TF_WATER, p) && !entities.entity_at(p) &&
        map->get_name(p) != "reef" && !boat_occupies(p)) {
      return p;
    }
  }
  return Tripoint(-1, -1, -1);
}

bool Game::spawn_sea_monster(std::string name, int min_d, int max_d)
{
  Monster_type* type = MONSTER_TYPES.lookup_name(name);
  if (!type) {
    return false;
  }
  Tripoint p = find_sea_spot(min_d, max_d);
  if (p.x == -1) {
    return false;
  }
  Monster* mon = new Monster(type);
  mon->pos = p;
  entities.add_entity(mon);
  last_sea_spawn = mon->uid;
  return true;
}

void Game::sea_encounter()
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  int danger = worldmap->get_danger(here.x, here.y);

// Nearest bandit lair, and any harbor of a faction that wants you hanged
  int bandit_dist = 999, bandit_fac = -1;
  patrol_faction = -1;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE) {
      continue;
    }
    int d = rl_dist(here, set.pos);
    if (h.factions[set.faction].type == FACTION_BANDITS) {
      if (d < bandit_dist) {
        bandit_dist = d;
        bandit_fac = set.faction;
      }
    } else if (d <= 25 && get_standing(set.faction) <= -40) {
      patrol_faction = set.faction;
    }
  }

  int w_storm = (storm_left > 0 ? 0 : 22), w_dead = 12 + danger / 2;
  int w_raid = (bandit_fac == -1) ? 0 : std::max(3, 45 - bandit_dist);
  int w_patrol = (patrol_faction == -1) ? 0 : 35;
  int w_flot = 16;
// Deadwater: the quieter things that happen at sea
  int w_castaway = 8, w_bottle = 7, w_derelict = 8, w_shoal = 8,
      w_fog = (fog_left > 0 ? 0 : 8), w_beast = 5, w_trader = 7;
  w_storm = (storm_left > 0 ? 0 : 14);
  int roll = rng(1, w_storm + w_dead + w_raid + w_patrol + w_flot + w_castaway +
                    w_bottle + w_derelict + w_shoal + w_fog + w_beast +
                    w_trader);

  if ((roll -= w_castaway) <= 0) {
    Tripoint p = find_sea_spot(5, 9);
    Furniture_type* raft = FURNITURE_TYPES.lookup_name("castaway raft");
    if (p.x != -1 && raft) {
      Furniture f;
      f.set_type(raft);
      f.set_uid(get_furniture_uid());
      map->add_furniture(f, p);
      add_msg("<c=ltcyan>Someone's waving from a raft lashed out of doors and "
              "barrels. A castaway! Sail alongside to pick them up.<c=/>");
    }
    return;
  }
  if ((roll -= w_bottle) <= 0) {
    Tripoint p = find_sea_spot(3, 7);
    Furniture_type* bottle = FURNITURE_TYPES.lookup_name("message bottle");
    if (p.x != -1 && bottle) {
      Furniture f;
      f.set_type(bottle);
      f.set_uid(get_furniture_uid());
      map->add_furniture(f, p);
      add_msg("Something glints on the swell - a corked bottle with paper "
              "inside.");
    }
    return;
  }
  if ((roll -= w_derelict) <= 0) {
    Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
    Tripoint c = find_sea_spot(6, 9);
    if (c.x == -1 || !crate) return;
    int made = 0;
    for (int i = 0; i < rng(2, 4) * 3 && made < 4; i++) {
      Tripoint p(c.x + rng(-2, 2), c.y + rng(-2, 2), c.z);
      if (!map->has_flag(TF_WATER, p) || map->furniture_at(p) ||
          entities.entity_at(p) || boat_occupies(p)) continue;
      Furniture f;
      f.set_type(crate);
      f.set_uid(get_furniture_uid());
      map->add_furniture(f, p);
      made++;
    }
    bool dead = one_in(2);
    if (dead) {
      for (int i = 0; i < rng(1, 2); i++) spawn_sea_monster("drowned", 6, 9);
    }
    add_msg("<c=yellow>A fishing boat wallows on her side, half sunk, her "
            "cargo spilled across the water.%s<c=/>",
            dead ? " Her crew are still aboard - and still moving." : "");
    return;
  }
  if ((roll -= w_shoal) <= 0) {
    int nets = boat_part_count("net");
    if (nets > 0) {
      Item_type* fish = ITEM_TYPES.lookup_name("raw fish");
      int got = 0;
      for (int i = 0; fish && i < 2 + nets; i++) {
        Item it(fish);
        if (player->add_item(it)) got++;
      }
      add_msg("<c=ltcyan>Gulls dive on a shoal boiling at the surface. You "
              "run the net through it and haul in %d fish.<c=/>", got);
    } else {
      add_msg("Gulls dive screaming on a shoal boiling at the surface. With "
              "a fishing net you'd eat well tonight.");
    }
    return;
  }
  if ((roll -= w_fog) <= 0) {
    fog_left = rng(HOURS(1) / 2, HOURS(1));
    add_msg("<c=ltgray>A fog bank rolls over the water. You can barely see "
            "your own bow.<c=/>");
    return;
  }
  if ((roll -= w_beast) <= 0) {
    if (one_in(3)) {
      damage_hull(rng(1, 3), "Something huge rises under the keel and the "
                  "whole boat lurches!");
    } else {
      add_msg("<c=ltblue>A long grey back breaks the surface beside you, "
              "blows, and slides under again. Whatever it was, it was bigger "
              "than the %s.<c=/>", boat.name.c_str());
    }
    return;
  }
  if ((roll -= w_trader) <= 0) {
    draw_all();
    long ch = popup_getkey("A trader's lugger comes alongside, her master "
                           "grinning.\n\"Short of anything, friend?\"\n\n"
                           "  a) 3 bottles of water   $14\n"
                           "  b) 2 bandages           $18\n"
                           "  c) patch 10 hull        $45\n"
                           "  d) 50 machine gun rounds $55\n\n"
                           "  You have $%d.   Any other key: wave them off",
                           cash);
    int cost = 0;
    if (ch == 'a') cost = 14;
    else if (ch == 'b') cost = 18;
    else if (ch == 'c') cost = 45;
    else if (ch == 'd' && boat.guns_mg) cost = 55;
    if (cost == 0) {
      add_msg("The lugger sheers off.");
      return;
    }
    if (cash < cost) {
      add_msg("\"Come back when you've the money.\" The lugger sheers off.");
      return;
    }
    cash -= cost;
    if (ch == 'a' || ch == 'b') {
      Item_type* t = ITEM_TYPES.lookup_name(ch == 'a' ? "water" : "bandages");
      for (int i = 0; t && i < (ch == 'a' ? 3 : 2); i++) {
        Item it(t);
        it.prep_for_generation();
        if (!player->add_item(it)) map->add_item(it, player->pos);
      }
    } else if (ch == 'c') {
      boat.hull = std::min(boat.hull_max, boat.hull + 10);
    } else {
      boat.mg_ammo += 50;
    }
    add_msg("You pay the trader $%d. \"Fair winds.\"", cost);
    return;
  }

  if ((roll -= w_storm) <= 0) {
    storm_left = rng(HOURS(1) / 2, HOURS(1) + HOURS(1) / 2);
    const int dirs[8][2] = { {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1},
                             {0,-1}, {1,-1} };
    int d = rng(0, 7);
    wind_dx = dirs[d][0];
    wind_dy = dirs[d][1];
    add_msg("<c=ltblue>The sky goes the colour of a bruise. A storm is "
            "coming in hard from the %s!<c=/>",
            direction_to(Point(wind_dx, wind_dy), Point(0, 0)).c_str());
    return;
  }

  if ((roll -= w_dead) <= 0) {
    int n = rng(2, 3) + danger / 30, made = 0;
    for (int i = 0; i < n; i++) {
      made += spawn_sea_monster("drowned", 4, 7) ? 1 : 0;
    }
    if (made > 0) {
      add_msg("<c=ltred>Grey shapes break the surface around you. The "
              "drowned dead are swimming for the %s.<c=/>", boat.name.c_str());
    }
    return;
  }

  if ((roll -= w_raid) <= 0) {
    if (spawn_sea_monster("raider skiff", 8, 11)) {
      raider_faction = bandit_fac;
      add_msg("<c=ltred>A low skiff full of armed men comes about and races "
              "for you - %s. Outrun them, or fight them off before they get "
              "alongside.<c=/>", h.factions[bandit_fac].name.c_str());
    }
    return;
  }

  if ((roll -= w_patrol) <= 0) {
    if (spawn_sea_monster("patrol cutter", 8, 11)) {
      cutter_faction[last_sea_spawn] = patrol_faction;   // whose cutter it is
      add_msg("<c=yellow>A cutter flying the colours of %s comes up on your "
              "quarter. \"Heave to, %s!\"<c=/>",
              h.factions[patrol_faction].name.c_str(),
              grudge_text(patrol_faction, 0).c_str());
    }
    return;
  }

  Tripoint p = find_sea_spot(4, 8);
  Furniture_type* crate = FURNITURE_TYPES.lookup_name("floating crate");
  if (p.x != -1 && crate) {
    Furniture f;
    f.set_type(crate);
    f.set_uid(get_furniture_uid());
    map->add_furniture(f, p);
    add_msg("Wreckage drifts past - and something square bobs among it. A "
            "sealed crate! (<c=yellow>=<c=/> - sail onto it to haul it in)");
  }
}

// ---------------------------------------------------------------------------
// Every turn

void Game::sea_update()
{
  if (!worldmap || !player || game_over) {
    return;
  }
  if (fog_left > 0 && --fog_left == 0) {
    add_msg("The fog thins and lifts.");
  }
  History &h = worldmap->history;

// Storms
  if (storm_left > 0) {
    storm_left--;
    if (storm_left == 0) {
      add_msg("<c=ltblue>The storm blows itself out.<c=/>");
    } else if (aboard) {
      set_temp_light_level(6);
      if (one_in(4)) {   // the wind shoves the boat
        int nx = player->pos.x + wind_dx, ny = player->pos.y + wind_dy;
        Tripoint t(nx, ny, player->pos.z);
        if (footprint_ok(t, boat.headx, boat.heady, true, NULL)) {
          player->pos = t;
          boat.pos = to_absolute(t);
          if (map->get_name(t) == "reef") {
            damage_hull(rng(2, 6), "The wind drives you onto a reef!");
          }
        }
      }
      if (rng(1, 1000) <= 10) {
        damage_hull(rng(1, 3), "A wave slams into the hull.");
      }
      if (rng(1, 1000) <= 2 && hold_used() > 0) {
        int lost = lose_cargo(1);
        add_msg("<c=ltred>A crate breaks loose and goes over the side!%s<c=/>",
                cargo_loss_text(lost).c_str());
      }
    }
  }

// Things at sea
  std::list<Entity*>::iterator it = entities.instances.begin();
  while (it != entities.instances.end()) {
    Entity* ent = *it;
    std::string name = type_name(ent);
    if (!is_sea_thing(name) || ent->dead) {
      it++;
      continue;
    }
    int d = aboard ? hull_distance(ent->pos) : rl_dist(ent->pos, player->pos);
    bool gone = false;
    if (d > 45) {
      gone = true;            // left behind
    } else if (name == "drowned" && aboard && d <= 1 && one_in(8)) {
      damage_hull(1, "A drowned thing claws at the planks.");
    } else if (name == "raider skiff") {
      if (d > 4 && one_in(60)) {   // a long chase isn't worth their fuel
        add_msg("The raider skiff sheers off and gives up the chase.");
        gone = true;
      } else if (aboard && d <= 12 && d > 1 && rng(1, 100) <= 6) {
        damage_hull(rng(1, 3), "Rifle rounds splinter the gunwale.");
      }
      if (aboard && d <= 1 && one_in(2)) {   // alongside: they board
        std::string gang = (raider_faction >= 0 ?
                            h.factions[raider_faction].name :
                            std::string("The raiders"));
        if (hold_used() > 0) {
          int taken = seize_cargo(std::max(1, (int)(hold_used() *
                                                    rng(50, 100) / 100)));
          add_msg("<c=ltred>%s swarm over the side and take %d %s, then "
                  "cast off laughing.%s<c=/>", gang.c_str(), taken,
                  taken == 1 ? "crate" : "crates",
                  cargo_loss_text(taken).c_str());
        } else {
          int taken = cash / 2;
          cash -= taken;
          add_msg("<c=ltred>%s board you, find an empty hold, and take $%d "
                  "instead.<c=/>", gang.c_str(), taken);
        }
        gone = true;
      }
    } else if (name == "patrol cutter") {
      if (d > 4 && one_in(80)) {
        add_msg("The cutter turns back for its harbor.");
        gone = true;
      } else if (aboard && d <= 14 && d > 1 && rng(1, 100) <= 5) {
        damage_hull(rng(2, 5), "The cutter's deck gun hammers your hull.");
      }
// Each cutter remembers whose it is, and asks once in a while, not every turn
      int pf = cutter_faction.count(ent->uid) ? cutter_faction[ent->uid] :
                                                patrol_faction;
      bool may_ask = !cutter_asked.count(ent->uid) ||
                     time.get_turn() >= cutter_asked[ent->uid];
      if (aboard && d <= 1 && pf >= 0 && may_ask) {
        int fine = 40 + std::max(0, -get_standing(pf)) * 2;
        std::string fac = h.factions[pf].name;
        draw_all();
        if (cash >= fine &&
            query_yn("The cutter comes alongside. %s demand $%d for %s. "
                     "Pay?", fac.c_str(), fine, grudge_text(pf, 2).c_str())) {
          cash -= fine;
          change_standing(pf, 25, false);
          add_msg("You pay %s $%d. They let you go - for now.", fac.c_str(),
                  fine);
          gone = true;
        } else {
          cutter_asked[ent->uid] = time.get_turn() + 60;
          add_msg("<c=yellow>\"Then we'll take it out of your hide.\"<c=/>");
        }
      }
    }
    if (gone && !game_over) {
      it = entities.erase(it);   // keeps the pool's bookkeeping right
      delete ent;
    } else {
      it++;
    }
  }
}

void Game::haul_flotsam()
{
  if (hold_used() >= boat.hold_max) {
    add_msg("Your hold is full; the crate bumps along the hull and drifts "
            "away.");
    return;
  }
  if (one_in(7)) {
    add_msg("It isn't a crate. It's the swollen body of whoever was on the "
            "raft. You push it away with the boathook.");
    return;
  }
  const char* goods[] = { "salvage", "food", "fuel", "medical supplies",
                          "liquor" };
  int values[] = { 60, 40, 80, 120, 90 };
  int k = rng(0, 4);
  Contract c;
  c.cargo = goods[k];
  c.crates = 1;
  c.lost = 0;
  c.value = values[k];
  c.from = c.to = -1;
  c.faction = -1;
  c.pay = 0;
  c.deadline = 2000000000;
  c.overdue = false;
  contracts.push_back(c);
  player->check_mission(MISSION_SALVAGE, "flotsam");
  quest_event(QUEST_SALVAGE, "");
  add_msg("<c=ltgreen>You haul in a crate of %s. Finders keepers - it's "
          "yours to sell.<c=/>", goods[k]);
}

void Game::check_flotsam(Tripoint local)
{
  Furniture* f = map->furniture_at(local);
  if (f && f->get_name() == "floating crate") {
    map->clear_furniture(local);
    haul_flotsam();
  } else if (f && f->get_name() == "castaway raft") {
    map->clear_furniture(local);
    rescue_castaway();
  } else if (f && f->get_name() == "message bottle") {
    map->clear_furniture(local);
    read_bottle();
  }
}

// A castaway: grateful, and they know these waters
void Game::rescue_castaway()
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  const char* kit[] = { "water", "rope", "9mm", "bandages", "lighter",
                        "hunting knife" };
  Item_type* t = ITEM_TYPES.lookup_name(kit[rng(0, 5)]);
  std::string gift;
  if (t) {
    Item it(t);
    it.prep_for_generation();
    gift = it.get_name();
    if (!player->add_item(it)) map->add_item(it, player->pos);
  }
// They point you at the nearest harbor you don't know yet
  int best = -1, best_d = 9999;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE || known_harbors.count(s)) continue;
    int d = rl_dist(here, set.pos);
    if (d < best_d) { best_d = d; best = s; }
  }
  add_msg("<c=ltgreen>You haul a half-drowned fisherman over the side. He "
          "presses his %s on you - all he has.<c=/>", gift.c_str());
  if (best != -1) {
    know_harbor(best);
    reveal_chart(h.settlements[best].pos, 3);
    add_msg("\"I'm from %s, %d leagues %s. If you're ever there, they'll "
            "remember you.\" (It's on your chart now.)",
            h.settlements[best].name.c_str(), best_d,
            direction_to(here, h.settlements[best].pos).c_str());
    change_standing(h.settlements[best].faction, 8, false);
  }
  player->gain_experience(30);
}

// A message in a bottle: someone's last word, and where they left something
void Game::read_bottle()
{
  History &h = worldmap->history;
  Point here = player_world_tile();
  std::vector<int> ruins;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &set = h.settlements[s];
    if (set.state != SETTLEMENT_ALIVE && rl_dist(here, set.pos) <= 60 &&
        !ruins_searched.count(s)) {
      ruins.push_back(s);
    }
  }
  if (ruins.empty()) {
    add_msg("You fish out the bottle. The note inside has bled into a blue "
            "smear.");
    return;
  }
  Hist_settlement &r = h.settlements[ruins[rng(0, ruins.size() - 1)]];
  reveal_chart(r.pos, 3);
  add_msg("<c=ltcyan>The note is water-stained but legible: \"We held %s "
          "as long as we could. The stores are under the floor of the big "
          "house. Whoever finds this - take them.\"<c=/>", r.name.c_str());
  add_msg("(%s is %d leagues %s. It's on your chart now.)", r.name.c_str(),
          rl_dist(here, r.pos), direction_to(here, r.pos).c_str());
}

// Water ripples: vary the sea's glyphs by world position (drifting slowly
// with time) so you can see yourself moving; and a wake behind the boat.
void Game::draw_sea_overlay()
{
  if (!w_map || !player) {
    return;
  }
  int winx = w_map->sizex(), winy = w_map->sizey();
  int turn = time.get_turn();
  bool tiles = (TILES_MODE && tiles_ready());   // tiles draw their own water
  for (int x = 0; !tiles && x < winx; x++) {
    for (int y = 0; y < winy; y++) {
      if (w_map->glyphat(x, y).symbol != '~') {
        continue;   // not showing water here (unseen, or something on it)
      }
      Tripoint loc(player->pos.x + x - winx / 2, player->pos.y + y - winy / 2,
                   player->pos.z);
// Only open sea gets ripples; take the colour from the terrain itself
// (glyphat's colours don't map back to nc_color reliably).
      std::string ter = map->get_name(loc);
      if (ter != "deep salt water" && ter != "shallow salt water" &&
          ter != "deep water" && ter != "shallow water") {
        continue;
      }
      Terrain* t = TERRAIN.lookup_name(ter);
      if (!t) {
        continue;
      }
      glyph g = t->sym;
      Tripoint a = to_absolute(loc);
      unsigned int hsh = (unsigned int)(a.x * 73856093) ^
                         (unsigned int)(a.y * 19349663);
      int v = (int)((hsh % 1000) + turn / 5) % 9;
      if (v == 0) {
        w_map->putglyph(x, y, glyph('~', c_ltcyan, g.bg));
      } else if (v == 4) {
        w_map->putglyph(x, y, glyph('-', g.fg, g.bg));
      } else if (v == 7) {
        w_map->putglyph(x, y, glyph(' ', g.fg, g.bg));
      }
    }
  }
  if (!aboard || tiles) {    // tiles draw the wake as foam
    return;
  }
  for (int i = 0; i < wake.size(); i++) {
    Tripoint loc = to_local(wake[i]);
    if (loc.z != player->pos.z || !map->has_flag(TF_WATER, loc) ||
        entities.entity_at(loc) || map->furniture_at(loc)) {
      continue;
    }
    bool fresh = (i >= (int)wake.size() - 3);
    put_map_glyph(loc, glyph(fresh ? '~' : '-', fresh ? c_white : c_ltgray,
                             c_black));
  }
}

// The HUD minimap, centered on you, with harbors, your route and target
void Game::update_minimap(cuss::element* minimap)
{
  ensure_chart();
  History &h = worldmap->history;
  Point here = player_world_tile();
  int sx = minimap->sizex, sy = minimap->sizey;
  int cx = here.x - sx / 2, cy = here.y - sy / 2;
  Point target(-9, -9);
  if (nav_target >= 0) {
    target = h.settlements[nav_target].pos;
  }
  for (int x = 0; x < sx; x++) {
    for (int y = 0; y < sy; y++) {
      int tx = cx + x, ty = cy + y;
      glyph g = worldmap->chart_glyph(tx, ty);
      Point p(tx, ty);
      if (g.symbol == '~') {
        for (int i = 0; i < nav_route.size(); i++) {
          if (nav_route[i] == p) {
            g = glyph('.', c_ltgreen, c_black);
            break;
          }
        }
      }
      for (int i = 0; i < contracts.size(); i++) {
        if (contracts[i].to >= 0 && contracts[i].crates > 0 &&
            h.settlements[contracts[i].to].pos == p) {
          g = glyph('!', c_yellow, c_black);
        }
      }
      if (p == target) {
        g = glyph('X', c_pink, c_black);
      }
      if (tx == here.x && ty == here.y) {
        g = glyph('@', c_white, aboard ? c_blue : c_black);
      }
      minimap->set_data(g, x, y);
    }
  }
}

// ---------------------------------------------------------------------------
// Cargo and hull

int Game::lose_cargo(int crates)
{
  int lost = 0;
  while (crates > 0 && hold_used() > 0) {
    std::vector<int> stacks;
    for (int i = 0; i < contracts.size(); i++) {
      if (contracts[i].crates > 0) stacks.push_back(i);
    }
    Contract &c = contracts[stacks[rng(0, stacks.size() - 1)]];
    c.crates--;
    c.lost++;
    crates--;
    lost++;
  }
// Your own goods simply vanish; contract cargo stays owed
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].crates == 0) {
      contracts.erase(contracts.begin() + i);
      i--;
    }
  }
  return lost;
}

// Take the most valuable crates first (raiders know what they want)
int Game::seize_cargo(int crates)
{
  int taken = 0;
  while (crates > 0 && hold_used() > 0) {
    int best = -1;
    for (int i = 0; i < contracts.size(); i++) {
      if (contracts[i].crates > 0 &&
          (best == -1 || contracts[i].value > contracts[best].value)) {
        best = i;
      }
    }
    contracts[best].crates--;
    contracts[best].lost++;
    crates--;
    taken++;
  }
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction < 0 && contracts[i].crates == 0) {
      contracts.erase(contracts.begin() + i);
      i--;
    }
  }
  return taken;
}

std::string Game::cargo_loss_text(int lost)
{
  bool owed = false;
  for (int i = 0; i < contracts.size(); i++) {
    owed = owed || (contracts[i].lost > 0 && contracts[i].faction >= 0);
  }
  if (lost <= 0 || !owed) {
    return "";
  }
  return std::string(" Whoever hired you will still expect ") +
         (lost == 1 ? "it." : "them.");
}

void Game::damage_hull(int amount, std::string why)
{
  if (game_over) {
    return;
  }
  boat.hull -= amount;
  add_msg("<c=ltred>%s The %s takes %d damage (hull %d/%d).<c=/>", why.c_str(),
          boat.name.c_str(), amount, std::max(0, boat.hull), boat.hull_max);
  if (boat.hull <= 0) {
    boat.hull = 0;
    draw_all();
    popup("Water pours through the broken hull faster than you can bail. The "
          "%s rolls over and sinks, taking everything in her hold with her. "
          "The shore is too far. The cold takes you before the dead do.",
          boat.name.c_str());
    add_msg("<c=red>The %s goes down. You drown.<c=/>", boat.name.c_str());
    game_over = true;
    player->action_points = 0;
  }
}

// ---------------------------------------------------------------------------
// Navigation: mark a harbor on the chart.  The sea route is shown on the
// world map (M) and the heading on the HUD; you do the sailing.

// The fastest sea route from start to the harbor, in world tiles.  Every
// move (straight or diagonal) costs the same at sea, so this is a shortest
// path in moves; among equally short ones it prefers fewer diagonals and
// keeping off the coast (reefs), so the line you're shown is the one you'd
// sail.
void Game::compute_nav_route(Point start)
{
  nav_route.clear();
  if (nav_target < 0) {
    return;
  }
  const int W = WORLDMAP_SIZE;
  Point goal = worldmap->history.settlements[nav_target].pos;
  std::vector<int> cost(W * W, 2000000000), from(W * W, -2);
  std::priority_queue<std::pair<int, int>, std::vector<std::pair<int, int> >,
                      std::greater<std::pair<int, int> > > open;
  int s0 = start.x * W + start.y;
  cost[s0] = 0;
  from[s0] = -1;
  open.push(std::make_pair(0, s0));
  int found = -1;
  while (!open.empty()) {
    std::pair<int, int> top = open.top();
    open.pop();
    int cur = top.second;
    if (top.first != cost[cur]) continue;
    int cx = cur / W, cy = cur % W;
    if (cur != s0 && rl_dist(Point(cx, cy), goal) <= 1) {
      found = cur;
      break;
    }
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        int nx = cx + dx, ny = cy + dy;
        if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= W || ny >= W) {
          continue;
        }
        if (worldmap->get_altitude(nx, ny) > 0) {
          continue;
        }
        int step = 1000;                       // one move
        if (dx != 0 && dy != 0) step += 1;     // tie-break: straighter
        bool coast = false;
        for (int ex = -1; ex <= 1 && !coast; ex++) {
          for (int ey = -1; ey <= 1 && !coast; ey++) {
            int qx = nx + ex, qy = ny + ey;
            coast = (qx >= 0 && qy >= 0 && qx < W && qy < W &&
                     worldmap->get_altitude(qx, qy) > 0);
          }
        }
        if (coast && rl_dist(Point(nx, ny), goal) > 2) step += 3;
        int n = nx * W + ny;
        if (cost[cur] + step < cost[n]) {
          cost[n] = cost[cur] + step;
          from[n] = cur;
          open.push(std::make_pair(cost[n], n));
        }
      }
    }
  }
  for (int n = found; n != -1 && from[n] != -1; n = from[n]) {
    nav_route.insert(nav_route.begin(), Point(n / W, n % W));
  }
  nav_route_from = start;
}

bool Game::set_nav_target(int s)
{
  nav_route.clear();
  nav_target = -1;
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size()) {
    return false;
  }
  Point start = player_world_tile(), goal = h.settlements[s].pos;
  nav_target = s;
  compute_nav_route(start);
  add_msg("<c=ltblue>You mark %s on your chart: %d leagues %s. The world map "
          "(M) shows a route.<c=/>", h.settlements[s].name.c_str(),
          rl_dist(start, goal), direction_to(start, goal).c_str());
  return true;
}

std::string Game::nav_heading()
{
  if (nav_target < 0 || !worldmap) {
    return "";
  }
  History &h = worldmap->history;
  Point here = player_world_tile();
  if (port_here() == nav_target) {         // made it: course done
    nav_target = -1;
    nav_route.clear();
    return "";
  }
// Point at the next part of the route that's a few leagues ahead, so the
// heading steers you around islands; the last stretch points at the harbor.
  Point aim = h.settlements[nav_target].pos;
// Off the line (blown off course, a detour)?  Plot again from here, so the
// heading is always the fastest way from where you are.
  bool on_route = (here == nav_route_from);
  for (int i = 0; i < nav_route.size() && !on_route; i++) {
    on_route = (nav_route[i] == here);
  }
  if (!on_route) {
    compute_nav_route(here);
  }
  int closest = -1, closest_d = 9999;
  for (int i = 0; i < nav_route.size(); i++) {
    int d = rl_dist(here, nav_route[i]);
    if (d <= closest_d) {     // <= : prefer the furthest-along of equals
      closest_d = d;
      closest = i;
    }
  }
  if (closest != -1) {
    if (closest_d > 3) {
      aim = nav_route[closest];             // get back on the route
    } else {
      aim = nav_route[std::min((int)nav_route.size() - 1, closest + 2)];
    }
  }
  return h.settlements[nav_target].name + " " +
         num(rl_dist(here, h.settlements[nav_target].pos)) + "lg, steer " +
         direction_to(here, aim) + " (/ holds course)";
}

// Deadwater: hold the course (/).  Each press moves the boat one tile along
// a path over water toward the next stretch of the marked route - you still
// sail every step, and everything at sea still happens, but you don't run
// aground guessing at a compass heading.
void Game::follow_course()
{
  if (!aboard || !boat.exists) {
    add_msg("You need to be at the helm.");
    return;
  }
  if (nav_target < 0) {
    add_msg("No course set. Mark a harbor on the chart (J, or M).");
    return;
  }
  History &h = worldmap->history;
  Point here = player_world_tile();
  Point dest = h.settlements[nav_target].pos;
  if (port_here() == nav_target) {
    add_msg("You've arrived at %s.", h.settlements[nav_target].name.c_str());
    nav_target = -1;
    nav_route.clear();
    return;
  }
  nav_heading();                       // re-plots if we're off the line
  Point aim = dest;
  int closest = -1, closest_d = 9999;
  for (int i = 0; i < nav_route.size(); i++) {
    int d = rl_dist(here, nav_route[i]);
    if (d <= closest_d) { closest_d = d; closest = i; }
  }
  if (closest != -1) {
    aim = (closest_d > 2) ? nav_route[closest] :
          nav_route[std::min((int)nav_route.size() - 1, closest + 2)];
    if (closest >= (int)nav_route.size() - 2) aim = dest;
  }
// Water tiles of the aimed-at world tile, as local positions
  const int N = MAP_SIZE * SUBMAP_SIZE;
  std::vector<int> cost(N * N, 999999), from(N * N, -1);
  std::vector<char> goal(N * N, 0);
  bool any_goal = false;
  for (int x = 0; x < SUBMAP_SIZE; x++) {
    for (int y = 0; y < SUBMAP_SIZE; y++) {
      Tripoint l = to_local(Tripoint(aim.x * SUBMAP_SIZE + x,
                                     aim.y * SUBMAP_SIZE + y, 0));
      if (l.x < 0 || l.y < 0 || l.x >= N || l.y >= N) continue;
      if (map->has_flag(TF_WATER, l) && map->get_name(l) != "reef") {
        goal[l.x * N + l.y] = 1;
        any_goal = true;
      }
    }
  }
  if (!any_goal) {
    add_msg("You can't make out a way through from here - steer by hand.");
    return;
  }
// Dijkstra over water from the boat (reefs cost a lot; not impassable)
  std::priority_queue<std::pair<int, int>, std::vector<std::pair<int, int> >,
                      std::greater<std::pair<int, int> > > open;
  int start = player->pos.x * N + player->pos.y;
  cost[start] = 0;
  open.push(std::make_pair(0, start));
  int found = -1, expanded = 0;
  while (!open.empty() && expanded < 60000) {
    std::pair<int, int> top = open.top();
    open.pop();
    int cur = top.second;
    if (top.first != cost[cur]) continue;
    expanded++;
    if (goal[cur]) { found = cur; break; }
    int cx = cur / N, cy = cur % N;
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        if (dx == 0 && dy == 0) continue;
        int nx = cx + dx, ny = cy + dy;
        if (nx < 0 || ny < 0 || nx >= N || ny >= N) continue;
        Tripoint p(nx, ny, player->pos.z);
// The whole hull must fit: turned to face the step, or sliding with her
// current heading (sail_step tries both, in that order)
        if (!footprint_ok(p, dx, dy, false, NULL) &&
            !footprint_ok(p, boat.headx, boat.heady, false, NULL)) continue;
        int step = 10 + ((dx && dy) ? 1 : 0);
        step += 150 * footprint_reefs(p, dx, dy);    // keep the hull off reefs
        Entity* e = entities.entity_at(p);
        if (e && e != player) step += 50;
        int n = nx * N + ny;
        if (cost[cur] + step < cost[n]) {
          cost[n] = cost[cur] + step;
          from[n] = cur;
          open.push(std::make_pair(cost[n], n));
        }
      }
    }
  }
  if (found == -1) {
    add_msg("You can't make out a way through from here - steer by hand.");
    return;
  }
  int step = found;
  while (from[step] != start && from[step] != -1) step = from[step];
  int sx = step / N - player->pos.x, sy = step % N - player->pos.y;
  if (sx == 0 && sy == 0) return;
  player_move(sx, sy);
}

// ---------------------------------------------------------------------------
// Rough water.  Seaworthiness is the boat's class (skiff 0 .. coaster 3) plus
// its plating; heavy seas need 2, the storm belt 4.  A boat that isn't up to
// it takes a beating every few tiles.

int Game::seaworthiness()
{
  return boat.cls + boat.plating;
}

void Game::rough_water_tick(Point wt)
{
  if (!aboard || !worldmap) return;
  int r = worldmap->roughness(wt.x, wt.y);
  int need = (r == 2) ? 4 : (r == 1) ? 2 : 0;
  int have = seaworthiness();
  if (r != last_rough) {
    if (r > last_rough) {
      add_msg(r == 1 ?
        "<c=cyan>The swell builds into long grey rollers - heavy seas.%s<c=/>" :
        "<c=white>Walls of white water march out of the murk. The storm belt.%s<c=/>",
        have >= need ? "" : " Your boat isn't built for this.");
    } else {
      add_msg("The sea eases.");
    }
    last_rough = r;
  }
  if (r == 0 || have >= need) return;
  int short_by = need - have;
  if (rng(1, 100) <= 10 + 10 * short_by) {
    damage_hull(rng(1, 2 + short_by + r),
                r == 1 ? "A big sea breaks over the bow!" :
                         "The boat falls off a wave and slams down hard!");
  }
}
