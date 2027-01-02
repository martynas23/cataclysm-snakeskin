#include "game.h"
#include "crashlog.h"
#include "crashlog.h"
#include "emblem.h"
#include "globals.h"
#include "worldmap.h"
#include "catacurse.h"
#include "catacurse_plat.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <cctype>
#include "map.h"
#include "monster.h"
#include "item_type.h"
#include "skill.h"

int town_trade(Monster* m);                      // routines.cpp

bool cave_mouth_at(int wx, int wy, int &mx, int &my);   // map.cpp
bool deep_place_at(int kind, int wx, int wy);           // map.cpp
bool SCRIPT_QUICK_WORK = false;   // {quickwork:1}
std::string SCRIPT_LAPSE_SHOT;    // {lapseshot:name}: save each frame of the next time lapse
int SCRIPT_LAPSE_N = 0;
void script_lapse_frame()
{
  if (!SCRIPT_LAPSE_SHOT.empty()) script_shot(SCRIPT_LAPSE_SHOT + std::to_string(SCRIPT_LAPSE_N++));
}

/* Scripted test runs (main.cpp: --keys, --script, --load, --new, --seed).
 * When the key queue runs dry the run ends and this writes <out>/log.txt: the
 * state of the game and the whole message log, so a run can be checked
 * without looking at a screenshot.
 */

namespace {
std::string strip_tags(std::string s)
{
  size_t a;
  while ((a = s.find("<c=")) != std::string::npos) {
    size_t b = s.find('>', a);
    if (b == std::string::npos) break;
    s.erase(a, b - a + 1);
  }
  return s;
}
}

extern bool SCRIPT_SEE_ALL;
std::string letters_drawn();      // tiles.cpp
std::string letters_possible();
bool tile_stands_on_ground(const std::string &ter);
extern Tripoint SCRIPT_VIEW;
extern int TILE_ZOOM;

void Game::script_report()
{
  std::ofstream out((SCRIPT_OUT + "/log.txt").c_str());
  if (!out.is_open()) {
    return;
  }
  if (!player || !worldmap) {
    out << "no game in progress\n";
    return;
  }
  Point wt = player_world_tile();
  out << "world " << worldmap->get_name() << "  " << time.get_text(true) <<
         "  turn " << time.get_turn() << "\n";
  out << "player " << player->name << " at " << player->pos.x << "," <<
         player->pos.y << "," << player->pos.z << " (local), world tile " << wt.x << "," << wt.y << "\n";
  out << "hp";
  for (int i = 1; i < HP_PART_MAX; i++) {
    out << " " << HP_part_name(HP_part(i)) << "=" << player->current_hp[i];
  }
  out << "\ncash $" << cash << "  xp " << player->experience << "\n";
  out << "skills:";                          // level (practice/next) for any in use
  for (int i = 1; i < SKILL_MAX; i++) {
    Skill_type sk = Skill_type(i);
    if (player->skills.get_level(sk) || player->skills.practice[i]) {
      out << " " << skill_type_name(sk) << " " << player->skills.get_level(sk) << " (" <<
             player->skills.practice[i] << "/" << player->skills.improve_cost(sk) << ")";
    }
  }
  out << "\n";
  History &h = worldmap->history;
  if (home_settlement >= 0 && home_settlement < h.settlements.size() && home_faction < 0) {
    out << "home castaway at the ruins of " << h.settlements[home_settlement].name << "\n";
  } else if (home_settlement >= 0 && home_settlement < h.settlements.size()) {
    out << "home " << h.settlements[home_settlement].name << " of " <<
           h.factions[home_faction].name << " (" <<
           faction_type_name(h.factions[home_faction].type) << "), story chapter " <<
           story_chapter << "\n";
  }
  {
    int alive_n = 0;
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state == SETTLEMENT_ALIVE) alive_n++;
    }
    out << "history: season " << world_season << ", " << alive_n <<
           " settlements alive, " << SUBMAP_POOL.stale.size() << " stale tiles, " <<
           (int)h.events.size() - live_events << " events in play:\n";
    for (int i = std::max(0, live_events); i < h.events.size(); i++) {
      out << "  " << h.events[i].year << " " << h.events[i].text << "\n";
    }
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &st = h.settlements[s];
      if (st.state != SETTLEMENT_ALIVE) continue;
      out << "  settlement " << st.name << " founded " << st.founded << " pop " <<
             st.population << " " << faction_type_name(h.factions[st.faction].type) <<
             " at " << st.pos.x << "," << st.pos.y << "\n";
    }
    for (int i = 0; i < worldmap->landmarks.size(); i++) {
      Point p = worldmap->landmarks[i].pos;
      out << "  landmark " << worldmap->landmark_name(i) << " at " << p.x << "," << p.y << "\n";
    }
// Harbors with no open sea beside them (a lagoon or a lake)
    int lagoon = 0;
    for (int s = 0; s < h.settlements.size(); s++) {
      Hist_settlement &st = h.settlements[s];
      if (st.state != SETTLEMENT_ALIVE) continue;
      bool open = false;
      const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
      for (int d = 0; d < 4; d++) {
        int x = st.pos.x + dx[d], y = st.pos.y + dy[d];
        open = open || worldmap->navigable(x, y);      // the open sea, or a river up from it
      }
      if (!open) {
        lagoon++;
        out << "  lagoon harbor: " << st.name << " at " << st.pos.x << "," << st.pos.y << "\n";
      }
    }
    out << "lagoon harbors: " << lagoon << "\n";
  }
  {
    std::map<std::string, int> doing;            // what townspeople are at
    for (std::list<Entity*>::iterator it = entities.instances.begin(); it != entities.instances.end(); it++) {
      if (!routines.count((*it)->uid)) continue;
      std::string what = routine_text(*it);
      doing[static_cast<Monster*>(*it)->asleep ? "asleep" : what.empty() ? "on the way" : what]++;
    }
    out << "routines:";
    for (std::map<std::string, int>::iterator it = doing.begin(); it != doing.end(); it++) out << " " << it->first << " " << it->second << ",";
    out << "\n";
  }
  out << town_report();
  out << "burials: " << burials.size();
  for (std::map<int, Burial>::iterator it = burials.begin(); it != burials.end(); it++) {
    Tripoint l = to_local(it->second.plot);
    out << "  [uid " << it->first << " stage " << it->second.stage << " plot " << l.x <<
           "," << l.y << " stuck " << it->second.stuck << "]";
  }
  out << "\n";
  if (boat.exists) {
    out << "boat " << boat.name << " hull " << boat.hull << "/" << boat.hull_max <<
           " pos " << boat.pos.x << "," << boat.pos.y << " heading " <<
           boat.headx << "," << boat.heady << (aboard ? " aboard" : " ashore") <<
           (at_helm ? " at helm" : "") << " throttle " << throttle <<
           " fuel " << boat.fuel << "/" << boat.fuel_max << "\n";
  } else {
    out << "no boat\n";
  }
  if (nav_target >= 0) {
    out << "nav " << nav_heading() << "\n";
  }
  {
    int hostile = 0, other = 0, near_d = 9999;
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      Entity* e = *it;
      if (e == player) continue;
      bool on_map = e->pos.x >= 0 && e->pos.y >= 0 &&
                    e->pos.x < MAP_SIZE * SUBMAP_SIZE && e->pos.y < MAP_SIZE * SUBMAP_SIZE;
      if (!on_map) continue;
      if (e->is_enemy(player)) {
        hostile++;
        near_d = std::min(near_d, rl_dist(e->pos, player->pos));
      } else {
        other++;
      }
    }
    Point wt2 = player_world_tile();
    std::vector<Monster_spawn>* sp = worldmap->get_spawns(wt2.x, wt2.y);
    int pending = 0;
    for (int i = 0; sp && i < sp->size(); i++) pending += (*sp)[i].population;
    int zt = 0, zpop = 0, znear = 0;
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        std::vector<Monster_spawn>* s2 = worldmap->get_spawns(x, y);
        for (int i = 0; s2 && i < s2->size(); i++) {
          if (!(*s2)[i].genus || (*s2)[i].genus->name != "zombies") continue;
          zt++;
          zpop += (*s2)[i].population;
          if (rl_dist(Point(x, y), wt2) <= 6) znear += (*s2)[i].population;
        }
      }
    }
    {
      std::map<std::string, int> an, at;     // animals waiting in the world, by genus
      for (int x = 0; x < WORLDMAP_SIZE; x++) {
        for (int y = 0; y < WORLDMAP_SIZE; y++) {
          std::vector<Monster_spawn>* s3 = worldmap->get_spawns(x, y);
          for (int i = 0; s3 && i < s3->size(); i++) {
            if (!(*s3)[i].genus) continue;
            const std::string &g = (*s3)[i].genus->name;
            if (g != "crabs" && g != "mutant rabbits" && g != "canis") continue;
            an[g] += (*s3)[i].population;
            at[g]++;
          }
        }
      }
      out << "world animal spawns:";
      for (std::map<std::string, int>::iterator it = an.begin(); it != an.end(); it++) {
        out << " " << it->first << " " << it->second << " on " << at[it->first] << " tiles;";
      }
      out << "\n";
    }
    out << "world zombie spawns: " << zpop << " on " << zt << " tiles, " << znear <<
           " within 6 lg\n";
    out << "creatures on map: " << hostile << " hostile (nearest " <<
           (hostile ? near_d : -1) << "), " << other << " others; unspawned here " <<
           pending << "; " << entities.instances.size() << " entities loaded\n";
// The weather and how warm and wet you are, per part (head torso arms legs)
    out << "letters drawn:" << letters_drawn() << "\n";
    out << "climate: " << weather_name(weather_now()) << " air " << air_temperature() <<
           " base " << base_air_temperature() << " local mean " <<
           worldmap->get_temperature(player_world_tile().x, player_world_tile().y) <<
           " heat";
    for (int p = 1; p < HP_PART_MAX; p++) out << " " << body_heat[p];
    out << " wet";
    for (int p = 1; p < HP_PART_MAX; p++) out << " " << body_wet[p];
    out << "\n";
    for (int i = 0; i < player->items_worn.size(); i++) {
      out << "  worn: " << player->items_worn[i].get_name() << "\n";
    }
// Where the time went (per call, milliseconds)
    {
      std::stringstream pf;
      pf << "perf:";
      for (int p = 0; p < PERF_MAX; p++) {
        if (!PERF_COUNT[p]) continue;
        char buf[96];
        if (p >= PERF_VICTIM) {      // many calls a turn: the total per monster phase
          snprintf(buf, sizeof(buf), " %s %.2f/turn (%ld calls)", perf_phase_name(p).c_str(),
                   PERF_TOTAL[p] / std::max(1L, PERF_COUNT[PERF_MONSTERS]), PERF_COUNT[p]);
        } else {
          snprintf(buf, sizeof(buf), " %s %.2f avg %.1f worst", perf_phase_name(p).c_str(),
                   PERF_TOTAL[p] / PERF_COUNT[p], PERF_WORST[p]);
        }
        pf << buf << " |";
      }
      out << pf.str() << "\n";
    }
// Ships about their business
    out << "ships: " << ships.size() << "\n";
    const char* kinds[SHIP_KIND_MAX] = { "fishing boat", "trading ship", "patrol boat",
                                         "nomad boat", "bandit boat" };
    for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
      const Ship_info &si = it->second;
      Tripoint lp = ship_local(si);
      out << "  ship " << it->first << ": " << kinds[si.kind] << " of " <<
             (si.faction >= 0 && si.faction < (int)worldmap->history.factions.size() ?
              worldmap->history.factions[si.faction].name : std::string(si.owned ? "yours" : "nobody")) <<
             " lockers " << si.stored.lockers.size() << " at " << lp.x << "," << lp.y <<
             " d" << rl_dist(lp, player->pos) << " heading " << si.hx << "," << si.hy <<
             " hull " << si.hull << "/" << si.hull_max << " crew " << si.crew.size() <<
             " hold " << si.hold.size() << (ship_hostile(si) ? " hostile" : "") <<
             (si.derelict ? " derelict" : "") << "\n";
    }
// Who is close by: name, where (local), asleep/posted
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      Entity* e = *it;
      if (e == player || !e->is_monster() || rl_dist(e->pos, player->pos) > 30) continue;
      Monster* m = static_cast<Monster*>(e);
      out << "  near: " << e->get_name() << " at " << e->pos.x << "," << e->pos.y <<
             " d" << rl_dist(e->pos, player->pos) << (m->asleep ? " asleep" : "") <<
             (m->has_post ? " posted" : "") << (m->angry ? " angry" : "") <<
             (e->is_enemy(player) ? " hostile" : "") << "\n";
    }
  }
  for (int i = 0; i < contracts.size(); i++) {
    out << "contract " << contracts[i].crates << " crates to settlement " <<
           contracts[i].to << " lost " << contracts[i].lost << " pay " <<
           contracts[i].pay << " value " << contracts[i].value <<
           (contracts[i].thief ? " thief" : contracts[i].overdue ? " late" : "") <<
           " faction " << contracts[i].faction << " standing " <<
           (contracts[i].faction >= 0 ? get_standing(contracts[i].faction) : 0) << "\n";
  }
  for (int i = 0; i < quests.size(); i++) {
    out << "quest " << quest_text(quests[i]) << (quests[i].done ? " (done)" : "") <<
           "\n";
  }
  out << "\n== messages ==\n";
  for (int i = 0; i < messages.size(); i++) {
    out << strip_tags(messages[i].text);
    if (messages[i].count > 1) out << " x" << messages[i].count;
    out << "\n";
  }
  out << "\n== notes ==\n";
}

// {map:name}: the whole loaded local map as text (terrain or furniture glyph,
// @ you, B your hull), sight ignored, to <out>/name.txt
void Game::script_command(const std::string &cmd, const std::string &arg)
{
  if (cmd == "crash") crashlog_test(arg);  // {crash:null|abort|throw|overflow|freeze}
  if (!player || !map || !worldmap) return;   // the rest need a game (dead: the start menu)
  if (cmd == "map" && map && player) {
    std::ofstream out((SCRIPT_OUT + "/" + arg + ".txt").c_str());
    int n = MAP_SIZE * SUBMAP_SIZE;
    for (int y = 0; y < n; y++) {
      std::string row;
      for (int x = 0; x < n; x++) {
        Tripoint p(x, y, player->pos.z);
        char ch;
        Entity* e = entities.entity_at(p);
        if (player->pos.x == x && player->pos.y == y) ch = '@';
        else if (e && e != player) ch = e->is_enemy(player) ? 'Z' : 'p';
        else if (boat.exists && boat_occupies(p)) ch = 'B';
        else {
          Tile* t = map->get_tile(x, y, player->pos.z);
          long sym = t ? t->top_glyph().symbol : ' ';
          ch = (sym >= 32 && sym < 127) ? (char)sym : '#';
        }
        row += ch;
      }
      out << row << "\n";
    }
  }
// {toship}: into the water just west of an empty ship's hull (then l climbs)
  if (cmd == "toship" && map && player) {
    for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
      if (!it->second.derelict && arg != "any") continue;
      std::vector<Tripoint> hull = ship_tiles(ship_local(it->second), it->second,
                                              it->second.hx, it->second.hy);
      for (int i = 0; i < hull.size(); i++) {
        Tripoint w(hull[i].x - 1, hull[i].y, hull[i].z);
        if (ship_covering(w) == -1 && map->has_flag(TF_WATER, w) && !entities.entity_at(w) &&
            !boat_occupies(w)) {
          aboard = false;
          at_helm = false;
          player->pos = w;
          return;
        }
      }
    }
  }
// {raids:x}: how thick bandits are by distance from the nearest lair
  if (cmd == "raids" && worldmap) {
    History &h = worldmap->history;
    long sum[9] = { 0 }, n[9] = { 0 };
    for (int x = 0; x < WORLDMAP_SIZE; x += 2) {
      for (int y = 0; y < WORLDMAP_SIZE; y += 2) {
        if (worldmap->get_altitude(x, y) > 0) continue;
        int d = 9999;
        for (int s = 0; s < h.settlements.size(); s++) {
          if (h.settlements[s].state == SETTLEMENT_ALIVE &&
              h.factions[h.settlements[s].faction].type == FACTION_BANDITS) {
            d = std::min(d, (int)rl_dist(Point(x, y), h.settlements[s].pos));
          }
        }
        int k = std::min(8, d / 8);
        sum[k] += raid_weight(Point(x, y));
        n[k]++;
      }
    }
    std::stringstream ss;
    ss << "raid weight by leagues from a lair:";
    for (int k = 0; k < 9; k++) ss << " " << k * 8 << "+:" << (n[k] ? sum[k] / n[k] : -1) << "(" << n[k] << ")";
    script_note(ss.str());
  }
// {abandon:x}: the newest ship's crew, gone
  if (cmd == "abandon" && !ships.empty()) {
    std::vector<int> crew = ships.rbegin()->second.crew;
    for (int i = 0; i < crew.size(); i++) {
      Entity* e = entities.lookup_uid(crew[i]);
      if (e) e->dead = true;
    }
  }
// {alongside:n}: your boat beside the newest ship, n tiles of water between
  if (cmd == "alongside" && player && !ships.empty()) {
    Ship_info &si = ships.rbegin()->second;
    Tripoint c = ship_local(si);
    int gap = atoi(arg.c_str());
    for (int off = 1; off < 9; off++) {
      Tripoint at(c.x + si.hy * off, c.y + si.hx * off, c.z);     // off her beam
      std::vector<Tripoint> hull = ship_tiles(at, si, si.hx, si.hy);
      bool clear = true;
      for (int g = 0; g <= gap && clear; g++) {
        clear = ship_covering(Tripoint(at.x - si.hy * g, at.y - si.hx * g, c.z)) == -1;
      }
      if (!clear) continue;
      boat.headx = si.hx;
      boat.heady = si.hy;
      boat.pos = to_absolute(at);
      throttle = 0;
      deck_uv = Point(0, 0);
      player->pos = at;
      at_helm = false;
      std::stringstream ss;
      ss << "alongside: she lies " << -si.hy << "," << -si.hx << " of you";
      script_note(ss.str());
      return;
    }
  }
// {economy:x}: every harbor's board, yard and shelves, a line each
  if (cmd == "economy" && worldmap) {
    History &h = worldmap->history;
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
      std::stringstream es;
      es << "yard " << yard_level(s) << " pop " << h.settlements[s].population << " type " <<
            (int)h.factions[h.settlements[s].faction].type << " stock";
      const char* some[] = { "water", "rope", "wood plank", "nails", "first aid kit", "crowbar",
                             "Glock 19", "camera", "sea boots", "puffy coat" };
      for (int i = 0; i < 10; i++) es << " " << outfitter_left(s, some[i]);
      script_note(es.str());
      generate_board(s);
      for (int i = 0; i < boards[s].offers.size(); i++) {
        Contract &c = boards[s].offers[i];
        std::stringstream js;
        js << "job " << rl_dist(h.settlements[s].pos, h.settlements[c.to].pos) << " " << c.crates <<
              " " << c.value << " " << c.pay;
        script_note(js.str());
      }
      boards.erase(s);
    }
  }
// {bottle:0-2}: read a note (words, chest, ruins).  {cache:go} sails you off the
// last note's island, {cache:tree} puts you beside the marked tree, {cache:dig}
// on the spot, {cache:x} tells how things stand
  if (cmd == "bottle") read_bottle(atoi(arg.c_str()));
  if (cmd == "cache" && !sea_notes.empty()) {
    Sea_note &n = sea_notes.back();
    if (arg == "go") debug_teleport(n.tile);
    if ((arg == "tree" || arg == "dig") && n.placed) {
      Tripoint t = to_local(arg == "tree" ? Tripoint(n.tree.x, n.tree.y + 2, 0) : n.cache);
      aboard = at_helm = false;
      player->pos = t;
    }
    std::stringstream cs;
    Tripoint lt = to_local(n.tree), lc = to_local(n.cache);
    cs << "cache kind " << n.kind << " placed " << n.placed << " spotted " << n.spotted << " found " <<
          n.found << " tile " << n.tile.x << "," << n.tile.y << " off " << n.dx << "," << n.dy <<
          " size " << (n.island >= 0 ? worldmap->history.islands[n.island].size : 0);
    if (n.placed) cs << " tree is " << map->get_name(lt) << " chest under " << map->get_name(lc);
    script_note(cs.str());
  }
// {perfreset:x}: start the timing over (skip a teleport's first turns)
  if (cmd == "perfreset") {
    for (int p = 0; p < PERF_MAX; p++) {
      PERF_TOTAL[p] = PERF_WORST[p] = 0;
      PERF_COUNT[p] = 0;
    }
  }
// {fall:name}: the dead overrun the living settlement whose name starts so
// ({season:x}: run a world turn now)
  if (cmd == "fall" && worldmap) {
    History &h = worldmap->history;
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state != SETTLEMENT_ALIVE ||
          h.settlements[s].name.compare(0, arg.size(), arg) != 0) continue;
      h.fall(s, SETTLEMENT_OVERRUN, "(test) " + h.settlements[s].name + " is overrun.");
      std::vector<int> ch(1, s);
      world_changed(ch);
      break;
    }
  }
// {pop:name=n}: set a living settlement's population (its village grows or
// shrinks: one world tile per 150 people)
  if (cmd == "pop" && worldmap && arg.find('=') != std::string::npos) {
    History &h = worldmap->history;
    std::string nm = arg.substr(0, arg.find('='));
    int n = atoi(arg.substr(arg.find('=') + 1).c_str());
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state != SETTLEMENT_ALIVE ||
          h.settlements[s].name.compare(0, nm.size(), nm) != 0) continue;
      h.settlements[s].population = n;
      world_changed(std::vector<int>(1, s));
      break;
    }
  }
// {digdown:r}: (phase 1 of z-levels, till digging is a real job) steps dug
// down where you stand and a room of radius r hollowed out round the foot
// of them, then you go down.  `{digdown:r}` again from there goes deeper.
  if (cmd == "digdown" && player && map) {
    int r = atoi(arg.c_str());
// on the steps you came down by: dig the next ones a step east of them
    if (map->has_flag(TF_STAIRS_UP, player->pos) &&
        map->move_cost(player->pos.x + 1, player->pos.y, player->pos.z) > 0) {
      player->pos.x++;
    }
    Tripoint here = player->pos;
    if (here.z - 1 < UNDERGROUND_MIN) {
      script_note("digdown: already at the bottom (z " + std::to_string(here.z) + ")");
    } else {
      Terrain* down = TERRAIN.lookup_name("dug steps down");
      Terrain* up   = TERRAIN.lookup_name("dug steps up");
      Terrain* floor = TERRAIN.lookup_name(here.z - 1 >= -1 ? "earth floor" : "rock floor");
      Tile* top = map->get_tile(here);
      if (down && up && floor && top) {
        top->set_terrain(down);
        for (int dx = -r; dx <= r; dx++) {
          for (int dy = -r; dy <= r; dy++) {
            Tile* t = map->get_tile(here.x + dx, here.y + dy, here.z - 1);
            if (t) t->set_terrain(floor);
          }
        }
        Tile* foot = map->get_tile(here.x, here.y, here.z - 1);
        if (foot) foot->set_terrain(up);
        player_move_vertical(-1);
        script_note("digdown: now at z " + std::to_string(player->pos.z) +
                   ", standing on " + map->get_name(player->pos) +
                   ", light " + std::to_string(get_light_level()) +
                   ", sight " + std::to_string(player->sight_range(get_light_level())));
        draw_all();
      }
    }
  }
// {goto:x,y}: step ashore onto that local tile ({goto:grave}: beside the
// nearest grave, west of it)
  if (cmd == "goto" && player) {
    Tripoint to(-1, -1, player->pos.z);
    if (arg == "grave" || arg == "fresh") {
      int best = 9999;
      for (int dx = -40; dx <= 40; dx++) {
        for (int dy = -40; dy <= 40; dy++) {
          Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
          if (map->get_name(p) != (arg == "fresh" ? "fresh grave" : "grave") ||
              rl_dist(p, player->pos) >= best) continue;
          for (int k = 0; k < 8; k++) {
            const int ox[8] = { 0, 0, -1, 1, -1, 1, -1, 1 }, oy[8] = { -1, 1, 0, 0, -1, -1, 1, 1 };
            Tripoint s(p.x + ox[k], p.y + oy[k], p.z);
            if (!player->can_move_to(map, s.x, s.y, s.z) || entities.entity_at(s)) continue;
            best = rl_dist(p, player->pos);
            to = s;
            break;
          }
        }
      }
    } else if (arg == "shore") {            // dry ground beside deep water
      int best = 9999;
      for (int dx = -60; dx <= 60; dx++) {
        for (int dy = -60; dy <= 60; dy++) {
          Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
          if (rl_dist(p, player->pos) >= best || map->has_flag(TF_WATER, p) ||
              !player->can_move_to(map, p.x, p.y, p.z) || entities.entity_at(p)) continue;
          bool deep = false;
          for (int k = 0; k < 8 && !deep; k++) {
            const int ox[8] = { 0, 0, -1, 1, -1, 1, -1, 1 }, oy[8] = { -1, 1, 0, 0, -1, -1, 1, 1 };
            Tripoint w(p.x + ox[k], p.y + oy[k], p.z);
            deep = map->has_flag(TF_WATER, w) && map->move_cost(w) == 0;
          }
          if (deep) { best = rl_dist(p, player->pos); to = p; }
        }
      }
    } else if (arg == "stairs" || arg == "stairsdown") {   // the nearest stairs up (or down) on the map
      int best = 99999, edge = SUBMAP_SIZE * MAP_SIZE;
      for (int x = 0; x < edge; x++) {
        for (int y = 0; y < edge; y++) {
          Tripoint p(x, y, player->pos.z);
          if (map->has_flag(arg == "stairs" ? TF_STAIRS_UP : TF_STAIRS_DOWN, p) && rl_dist(p, player->pos) < best) {
            best = rl_dist(p, player->pos);
            to = p;
          }
        }
      }
    } else if (arg.find(',') != std::string::npos) {
      to.x = atoi(arg.c_str());
      to.y = atoi(arg.substr(arg.find(',') + 1).c_str());
    }
    if (to.x >= 0 && player->can_move_to(map, to.x, to.y, to.z)) {
      aboard = at_helm = false;
      player->pos = to;
      add_msg("(test) You're at %d,%d.", to.x, to.y);
    }
  }
// {give:item=n}: n of an item on the ground at your feet, counted as yours
// (crafting and construction read the ground beside you)
// {sightcheck:n}: Map::in_sight against the full line_of_sight, n random pairs
  if (cmd == "sightcheck" && map && player) {
    int bad = 0, open = 0, n = atoi(arg.c_str());
    for (int i = 0; i < n; i++) {
      Tripoint a(player->pos.x + rng(-40, 40), player->pos.y + rng(-40, 40), player->pos.z);
      int r = i % 3 == 0 ? 60 : i % 3 == 1 ? 15 : 3;
      Tripoint b(a.x + rng(-r, r), a.y + rng(-r, r), a.z + (i % 10 == 0 ? rng(-1, 1) : 0));
      bool was = !map->line_of_sight(a.x, a.y, a.z, b.x, b.y, b.z).empty(), now;
      if (i % 2) {
        Sight_scope scope(map, a.z);
        now = map->in_sight(a.x, a.y, a.z, b.x, b.y, b.z);
      } else {
        now = map->in_sight(a.x, a.y, a.z, b.x, b.y, b.z);
      }
      open += was;
      if (was != now) bad++;
    }
    script_note("sightcheck: " + std::to_string(n) + " pairs, " + std::to_string(open) +
                " in sight, " + std::to_string(bad) + " differ");
    return;
  }
  if (cmd == "fuel") {                     // {fuel:n} sets your boat's diesel, in millilitres
    boat.fuel = std::max(0, std::min(boat.fuel_max, atoi(arg.c_str())));
    return;
  }
  if (cmd == "cash") {                     // {cash:n} sets your money
    cash = atoi(arg.c_str());
    return;
  }
  if (cmd == "give" && player) {
    size_t eq = arg.find('=');
    std::string nm = arg.substr(0, eq);
    int n = eq == std::string::npos ? 1 : atoi(arg.substr(eq + 1).c_str());
    Item_type* t = ITEM_TYPES.lookup_name(nm);
    for (int k = 0; t && k < n; k++) {
      Item it(t);
      yours_on_ground.insert(it.get_uid());
      map->add_item(it, player->pos);
    }
    add_msg("(test) %d %s at your feet.", t ? n : 0, nm.c_str());
  }
// {quickwork:1}: timed work finishes on the next turn (so a raid or the cold
// can't break off a long job under test); {quickwork:0} back to normal
// {live:hours}: the town, the weather and the clock go on without you, undrawn
  if (cmd == "live") {
    player_acting = false;
    for (int i = atof(arg.c_str()) * HOURS(1); i > 0 && !game_over; i--) {
      { Perf_timer pt(PERF_FIELDS); map->process_fields(); }
      { Perf_timer pt(PERF_MONSTERS); move_entities(); }
      { Perf_timer pt(PERF_CONTRACTS); burials_tick(); farm_tick(); food_tick(); town_tick(); }
      { Perf_timer pt(PERF_CLIMATE); light_towns(); weather_tick(); }
      time.increment();
      if (i % 200 == 0) crashlog_beat();
    }
    script_note("live: " + time.get_text() + "\n" + town_report());
  }
  if (cmd == "quickwork") {
    SCRIPT_QUICK_WORK = atoi(arg.c_str()) != 0;
  }
  if (cmd == "lapseshot") {
    SCRIPT_LAPSE_SHOT = arg;
  }
// {census:1}: how many of each terrain on your level of the loaded map
// {lootcount:1}: things lying about on the loaded map (counted boxes are one)
  if (cmd == "lootcount" && player && map) {
    int n = 0, edge = SUBMAP_SIZE * MAP_SIZE;
    for (int x = 0; x < edge; x++) {
      for (int y = 0; y < edge; y++) {
        Tile* t = map->get_tile(x, y, player->pos.z);
        if (t) n += t->items.size();
      }
    }
    script_note("lootcount: " + std::to_string(n));
  }
// {seachance:1}: chance of a sea encounter per league where you are
  if (cmd == "seachance" && worldmap) {
    script_note("seachance: " + std::to_string(sea_trouble_chance(player_world_tile())) + " in 10000");
  }
// {storycheck:1}: could every living settlement's storyline find its target?
  if (cmd == "storycheck" && worldmap) {
    History &h = worldmap->history;
    int hs = home_settlement, hf = home_faction, isl = worldmap->start_island,
        t1 = story_target, t2 = story_target2;
    std::map<std::string, Point> count;                  // found / asked, by kind
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
      home_settlement = s;
      home_faction = h.settlements[s].faction;
      worldmap->start_island = worldmap->get_island_id(h.settlements[s].pos.x,
                                                       h.settlements[s].pos.y);
      story_pick_targets();
      Point &c = count[faction_type_name(h.factions[home_faction].type)];
      c.y++;
      if (story_target != -1) c.x++;
    }
    home_settlement = hs; home_faction = hf; worldmap->start_island = isl;
    story_target = t1; story_target2 = t2;
    std::stringstream ss;
    ss << "storycheck:";
    for (std::map<std::string, Point>::iterator i = count.begin(); i != count.end(); i++) {
      ss << " " << i->first << " " << i->second.x << "/" << i->second.y;
    }
    script_note(ss.str());
  }
  if (cmd == "census" && player && map) {
    std::map<std::string, int> count;
    int edge = SUBMAP_SIZE * MAP_SIZE;
    for (int x = 0; x < edge; x++) {
      for (int y = 0; y < edge; y++) {
        Tile* t = map->get_tile(x, y, player->pos.z);
        count[t && t->terrain ? t->terrain->name : "(none)"]++;
      }
    }
    std::stringstream ss;
    ss << "census z " << player->pos.z << ":";
    for (std::map<std::string, int>::iterator it = count.begin(); it != count.end(); it++) {
      ss << " " << it->first << "=" << it->second;
    }
    script_note(ss.str());
    std::map<std::string, int> who;
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      if ((*it)->pos.z == player->pos.z && !(*it)->is_player()) who[(*it)->get_name()]++;
    }
    std::stringstream ws;
    ws << "census creatures z " << player->pos.z << ":";
    for (std::map<std::string, int>::iterator it = who.begin(); it != who.end(); it++) {
      ws << " " << it->first << "=" << it->second;
    }
    script_note(ws.str());
  }
// {who:name}: where every creature of that name is (x,y,z), and what's underfoot
  if (cmd == "who" && player && map) {
    std::stringstream ss;
    ss << "who " << arg << ":";
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      if ((*it)->get_name() != arg) continue;
      Tile* t = map->get_tile((*it)->pos);
      ss << " " << (*it)->pos.x << "," << (*it)->pos.y << "," << (*it)->pos.z << "(" <<
            (t && t->terrain ? t->terrain->name : "unloaded") << ")";
      if ((*it)->is_monster()) {
        ss << " hp " << static_cast<Monster*>(*it)->current_hp << (static_cast<Monster*>(*it)->asleep ? " asleep" : "") << " " << routine_text(*it);
      }
    }
    script_note(ss.str());
  }
// {cave:1}: onto the nearest cave mouth on the loaded map (z 0)
  if (cmd == "deep" && player && worldmap) {   // {deep:mine|camp|alive}
    int kind = arg == "mine" ? 1 : arg == "camp" ? 2 : 3;
    Point me = player_world_tile(), got(-1, -1);
    int bd = 999999, n = 0;
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        if (!deep_place_at(kind, x, y)) continue;
        n++;
        int d = rl_dist(me, Point(x, y));
        if (d < bd) { bd = d; got = Point(x, y); }
      }
    }
    if (got.x >= 0) {
      debug_teleport_quiet(got);
      Tripoint l = to_local(Tripoint(got.x * SUBMAP_SIZE + 12, got.y * SUBMAP_SIZE + 10, 0));
      for (int r = 0; kind > 1 && r <= 4; r++) {                 // over the camp's middle
        bool done = false;
        for (int dx = -r; dx <= r && !done; dx++) {
          for (int dy = -r; dy <= r && !done; dy++) {
            Tripoint q(l.x + dx, l.y + dy, 0);
            if (std::max(abs(dx), abs(dy)) == r && map->move_cost(q) > 0 && !entities.entity_at(q)) {
              player->pos = q;
              done = true;
            }
          }
        }
        if (done) break;
      }
    }
    script_note("deep: " + std::to_string(n) + " " + arg + " in the world, nearest " +
                std::to_string(bd) + " lg at " + std::to_string(got.x) + "," + std::to_string(got.y));
  }
// {farm:x}: log crops and rain barrels; {grow:days}: run every crop on that many days
  if (cmd == "farm" && player && map) script_note(farm_report());
  if (cmd == "traps" && player && map) script_note(trap_report());   // {traps:x}
// {clearmon:r}: every creature within r of you is taken off the map (a quiet test bench)
  if (cmd == "clearmon" && player && map) {
    int r = atoi(arg.c_str());
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); ) {
      Entity* e = *it;
      if (e != player && e->is_monster() && rl_dist(e->pos, player->pos) <= r &&
          !crew_ship.count(e->uid)) {
        it = entities.erase(it);
        delete e;
      } else {
        it++;
      }
    }
  }
  if (cmd == "grow" && player && map) {
    int days = atoi(arg.c_str());
    for (std::map<Tripoint, Crop, Tripointcomp>::iterator it = crops.begin(); it != crops.end(); it++) {
      it->second.grown += days * 24 * 60;
    }
    farm_tick_now();
  }
  if (cmd == "farmtime" && player && map) {    // {farmtime:hours}: farm ticks only, weather as it is
    for (int i = atoi(arg.c_str()) * 6; i > 0; i--) farm_tick_now();
  }
// Snakeskin curing: {curing:x} logs racks and carried food; {spoil:hours} winds
// every perishable thing's clock back that far and lets it catch up (the way an
// area does when it loads); {racktime:hours} runs the racks; {rot:name=pct} sets
// carried food's age; {temp:x} logs the air here
  if (cmd == "curing" && player && map) script_note("curing: " + curing_report());
  if (cmd == "spoil" && player && map) {
    int back = HOURS(atoi(arg.c_str()));
    int now = time.get_turn();
    struct W {
      static void wind(Item &it, int back, int now) {
        for (int i = 0; i < it.contents.size(); i++) wind(it.contents[i], back, now);
        if (it.perishable()) it.rot_turn = (it.rot_turn < 0 ? now : it.rot_turn) - back;
      }
    };
    for (int i = 0; i < player->inventory.size(); i++) W::wind(player->inventory[i], back, now);
    for (int dx = -12; dx <= 12; dx++) {
      for (int dy = -12; dy <= 12; dy++) {
        for (int dz = -2; dz <= 2; dz++) {
          Tile* t = map->get_tile(player->pos.x + dx, player->pos.y + dy, player->pos.z + dz);
          if (!t) continue;
          for (int i = 0; i < t->items.size(); i++) W::wind(t->items[i], back, now);
        }
      }
    }
    unsigned int t0 = plat_ticks();
    age_all_food(now);
    script_note("spoil: aged everything in " + std::to_string(plat_ticks() - t0) + " ms");
  }
  if (cmd == "racktime" && player && map) {
    for (int i = atoi(arg.c_str()) * 6; i > 0; i--) rack_tick_now();
  }
  if (cmd == "rot" && player) {
    size_t eq = arg.find('=');
    std::string nm = arg.substr(0, eq);
    float f = eq == std::string::npos ? 1.0f : atoi(arg.substr(eq + 1).c_str()) / 100.0f;
    for (int i = 0; i < player->inventory.size(); i++) {
      if (player->inventory[i].get_name() == nm) {
        player->inventory[i].set_rot_fraction(f);
        player->inventory[i].rot_turn = time.get_turn();
      }
    }
  }
  if (cmd == "temp" && player && worldmap) {
    Point w = player_world_tile();
    script_note("temp: air " + std::to_string(air_temperature()) + " here(no weather) " +
                std::to_string(air_at(w.x, w.y, player->pos.z, time.get_turn())) +
                " cellar " + std::to_string(air_at(w.x, w.y, -1, time.get_turn())) +
                " status " + (player->has_status_effect(STATUS_FOOD_POISON) ? "POISONED" : "well") +
                " stomach " + std::to_string(player->stomach_food) + " thirst " +
                std::to_string(player->thirst));
  }
  if (cmd == "rainfill" && player && map) {
    for (std::map<Tripoint, int, Tripointcomp>::iterator it = rain_water.begin(); it != rain_water.end(); it++) {
      it->second = atoi(arg.c_str());
    }
  }
// {wild:genus}: go to the nearest world tile (not your own) where that genus waits to spawn
  if (cmd == "wild" && player && map && worldmap) {
    Point me = player_world_tile(), got(-1, -1);
    int bd = 999999;
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        int d = rl_dist(me, Point(x, y));
        if (d == 0 || d >= bd) continue;
        std::vector<Monster_spawn>* sp = worldmap->get_spawns(x, y);
        for (int i = 0; sp && i < sp->size(); i++) {
          if ((*sp)[i].genus && (*sp)[i].genus->name == arg) { bd = d; got = Point(x, y); }
        }
      }
    }
    if (got.x >= 0) debug_teleport_quiet(got);
    script_note("wild: " + arg + " " + std::to_string(bd) + " lg away");
  }
  if (cmd == "cave" && player && map) {
// {cave:far}: first go to the world tile with the nearest cave mouth
    if (arg == "far" && worldmap) {
      Point me = player_world_tile(), got(-1, -1);
      int bd = 999999, mx, my;
      for (int x = 0; x < WORLDMAP_SIZE; x++) {
        for (int y = 0; y < WORLDMAP_SIZE; y++) {
          int d = rl_dist(me, Point(x, y));
          if (d < bd && cave_mouth_at(x, y, mx, my)) { bd = d; got = Point(x, y); }
        }
      }
      if (got.x >= 0) {
        debug_teleport_quiet(got);
        script_note("cave: world tile " + std::to_string(got.x) + "," +
                    std::to_string(got.y) + ", " + std::to_string(bd) + " lg away");
      }
    }
    int best = 999999, edge = SUBMAP_SIZE * MAP_SIZE, n = 0;
    Tripoint to(-1, -1, 0);
    for (int x = 0; x < edge; x++) {
      for (int y = 0; y < edge; y++) {
        if (map->get_name(x, y, 0) != "cave mouth") continue;
        n++;
        int d = rl_dist(player->pos, Tripoint(x, y, 0));
        if (d < best) { best = d; to = Tripoint(x, y, 0); }
      }
    }
    if (to.x >= 0) {
      aboard = at_helm = false;
      player->pos = to;
    }
    script_note("cave: " + std::to_string(n) + " mouths on the map, nearest " +
                std::to_string(best) + " tiles");
    draw_all();
  }
// {pack:item=n}: into your pack instead (what doesn't fit goes at your feet)
  if (cmd == "pack" && player) {
    size_t eq = arg.find('=');
    std::string nm = arg.substr(0, eq);
    int n = eq == std::string::npos ? 1 : atoi(arg.substr(eq + 1).c_str());
    Item_type* t = ITEM_TYPES.lookup_name(nm);
    for (int k = 0; t && k < n; k++) {
      Item it(t);
      it.prep_for_generation();
      if (!player->add_item(it)) {
        yours_on_ground.insert(it.get_uid());
        map->add_item(it, player->pos);
      }
    }
    script_note("pack: " + std::to_string(t ? n : 0) + " " + nm);
  }
// {fire:label}: turns of fire left on each tile beside you
  if (cmd == "fire" && player) {
    std::stringstream ss;
    ss << "(test) fire " << arg << ":";
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        Tile* t = map->get_tile(player->pos.x + dx, player->pos.y + dy, player->pos.z);
        if (t && t->field.is_valid() && t->field.type) {
          ss << " " << (t->terrain ? t->terrain->name : "?") << "=" <<
                t->field.get_full_duration() << "(" << t->field.type->name << ")";
        }
      }
    }
    add_msg("%s", ss.str().c_str());
  }
// {hunger:n} / {thirst:n}: set them (60 hungry ... 960 starving; thirst 360 dehydrated)
  if (cmd == "eat" && player) {            // {eat:item=n}: out of thin air, n in a row
    size_t eq = arg.find('=');
    std::string what = arg.substr(0, eq);
    Item_type* t = ITEM_TYPES.lookup_name(what);
    for (int i = eq == std::string::npos ? 1 : atoi(arg.c_str() + eq + 1); t && i > 0; i--) {
      Item it(t);
      it.charges = 1;
      int uid = it.get_uid();
      player->inventory.push_back(it);
      player->eat_item_uid(uid);
      script_note("ate " + what + ": hunger " + std::to_string(player->hunger) + " stomach " + std::to_string(player->stomach_food) +
                  " thirst " + std::to_string(player->thirst) + " water " + std::to_string(player->stomach_water));
    }
  }
  if (cmd == "fed" && player) {
    script_note("fed: hunger " + std::to_string(player->hunger) + " stomach " + std::to_string(player->stomach_food) +
                " thirst " + std::to_string(player->thirst) + " water " + std::to_string(player->stomach_water) + " " + player->get_hunger_text());
  }
  if ((cmd == "hunger" || cmd == "thirst") && player) {
    (cmd == "hunger" ? player->hunger : player->thirst) = atoi(arg.c_str());
  }
// {hp:left leg=0}: set a body part's hit points (0 on a limb = broken)
  if (cmd == "banditnames" && worldmap) {   // {banditnames:n}: n men, n women
    for (int i = 0; i < 2 * atoi(arg.c_str()); i++) {
      add_msg("(name) %s", worldmap->history.bandit_name(i % 2 == 0).c_str());
    }
  }
  if (cmd == "names" && worldmap) {         // {names:x}: who people here would be
    int n = 0;
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end() && n < 12; it++) {
      if (*it == player || rl_dist((*it)->pos, player->pos) > 40) continue;
      Monster* m = (*it)->is_monster() ? static_cast<Monster*>(*it) : NULL;
      if (!m || !m->type || !m->type->genus ||
          (m->type->genus->name != "people" && m->type->genus->name != "bandits")) continue;
      int fac = faction_of(*it);
      std::string who_for = fac < 0 ? "nobody's" : worldmap->history.factions[fac].name;
      add_msg("(test) %s: %s, %s", (*it)->get_name().c_str(), person(*it).name.c_str(),
              who_for.c_str());
      n++;
    }
    int nb = 0;
    for (int i = 0; i < worldmap->history.settlements.size() && nb < 4; i++) {
      Hist_settlement &hs = worldmap->history.settlements[i];
      if (hs.faction < 0 || worldmap->history.factions[hs.faction].type != FACTION_BANDITS) continue;
      Quest q;
      if (make_quest(i, q)) { add_msg("(test) job at %s from %s", hs.name.c_str(), q.giver_name.c_str()); nb++; }
    }
  }
  if (cmd == "hp" && player && arg == "all") {
    for (int i = 0; i < HP_PART_MAX; i++) player->current_hp[i] = player->max_hp[i];
  } else if (cmd == "hp" && player) {
    size_t eq = arg.find('=');
    std::string part = arg.substr(0, eq);
    for (int i = 0; i < HP_PART_MAX; i++) {
      if (HP_part_name(HP_part(i)) == part) {
        player->current_hp[i] = atoi(arg.substr(eq + 1).c_str());
        if (player->current_hp[i] <= 0) player->mend[i] = 0;
      }
    }
  }
// {skill:name=n}: set a skill (data name, as in recipes.dat) to n
  if (cmd == "skill" && player) {
    size_t eq = arg.find('=');
    Skill_type sk = lookup_skill_type(arg.substr(0, eq));
    int n = eq == std::string::npos ? 1 : atoi(arg.substr(eq + 1).c_str());
    if (sk != SKILL_NULL) {
      player->skills.set_level(sk, n);
      if (player->skills.get_max_level(sk) < n) player->skills.set_max_level(sk, n);
    }
  }
// {dig:fresh|grave}: start digging up the adjacent grave of that kind
  if (cmd == "dig") {
    std::string want = (arg == "fresh") ? "fresh grave" : "grave";
    for (int k = 0; k < 8; k++) {
      const int ox[8] = { 0, 0, -1, 1, -1, 1, -1, 1 }, oy[8] = { -1, 1, 0, 0, -1, -1, 1, 1 };
      Tripoint g(player->pos.x + ox[k], player->pos.y + oy[k], player->pos.z);
      if (map->get_name(g) != want) continue;
      start_work(WORK_DIG_GRAVE, want == "fresh grave" ? 1 : 0, g, -1, "",
                 want == "fresh grave" ? 25 : 60, "digging up the grave");
      if (property_crime_grave(g)) player->activity = Player_activity();
      break;
    }
  }
// {seeall:1|0}: the tiles view ignores sight; {view:x,y} centres it on that
// local tile ({view:off}: back on you); {zoom:px} sets the tile size
  if (cmd == "seeall") SCRIPT_SEE_ALL = (arg != "0");
  if (cmd == "view") {
    int v[4] = { 0, 0, 0, 0 }, nv = 0;
    std::stringstream vs(arg);
    std::string part;
    while (nv < 4 && std::getline(vs, part, ',')) v[nv++] = atoi(part.c_str());
    if (arg.find(',') == std::string::npos) {
      Point at = arg.empty() || arg == "off" ? Point(-1, -1) : debug_place(arg);
      SCRIPT_VIEW = at.x < 0 ? Tripoint(-1, -1, -1) :        // {view:faith2}: that village
                    Tripoint(at.x * SUBMAP_SIZE + SUBMAP_SIZE / 2, at.y * SUBMAP_SIZE + SUBMAP_SIZE / 2, 0);
    } else if (nv == 4) {      // {view:wx,wy,dx,dy}: a world tile's middle, plus tiles
      SCRIPT_VIEW = Tripoint(v[0] * SUBMAP_SIZE + SUBMAP_SIZE / 2 + v[2],
                             v[1] * SUBMAP_SIZE + SUBMAP_SIZE / 2 + v[3], 0);
    } else {
      SCRIPT_VIEW = to_absolute(Tripoint(atoi(arg.c_str()),
                                         atoi(arg.substr(arg.find(',') + 1).c_str()), 0));
    }
  }
  if (cmd == "zoom") TILE_ZOOM = std::max(8, atoi(arg.c_str()));
  if (cmd == "seeall" || cmd == "view" || cmd == "zoom") draw_all();
// {age:days}: every fresh grave was buried that many days ago
  if (cmd == "age") {
    int days = atoi(arg.c_str());
    for (std::map<Point, int, Pointcomp>::iterator it = grave_buried.begin();
         it != grave_buried.end(); it++) {
      it->second = time.get_turn() - DAYS(days);
    }
  }
// {kill:x}: the nearest of the people dies (not by you) and leaves a body
// {belong:name=n}: that settlement is your home, its people think n of you
  if (cmd == "belong" && worldmap) {
    History &h = worldmap->history;
    std::string nm = arg.substr(0, arg.find('='));
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].name != nm) continue;
      home_settlement = s;
      home_faction = h.settlements[s].faction;
      standing[home_faction] = arg.find('=') == std::string::npos ? 50 : atoi(arg.substr(arg.find('=') + 1).c_str());
    }
  }
// {job:n}: a job of that kind (Quest_type) from the nearest settlement.  {cleardead:1}: every zombie of the island
// you're on goes, not by you
  if (cmd == "job" && player && worldmap) {
    History &h = worldmap->history;
    int best = -1;
    Point here = player_world_tile();
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state == SETTLEMENT_ALIVE &&
          (best < 0 || rl_dist(here, h.settlements[s].pos) < rl_dist(here, h.settlements[best].pos))) best = s;
    }
    Quest q;
    for (int i = 0; best >= 0 && i < 300; i++) {
      make_quest(best, q, 0);
      if (q.type == atoi(arg.c_str()) || q.target == arg) break;
    }
    q.taken = time.get_turn();
    script_note("job: " + quest_text(q) + (q.type == atoi(arg.c_str()) || q.target == arg ? "" : " (none of that kind)"));
    quests.push_back(q);
  }
  if (cmd == "cleardead" && player && worldmap) {
    Point here = player_world_tile();
    int isl = worldmap->get_island_id(here.x, here.y), n = 0;
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        if (worldmap->get_island_id(x, y) != isl) continue;
        std::vector<Monster_spawn>* sp = worldmap->get_spawns(x, y);
        for (int k = 0; sp && k < (int)sp->size(); k++) {
          if ((*sp)[k].genus && (*sp)[k].genus->name == "zombies") { n += (*sp)[k].population; (*sp)[k].population = 0; }
        }
      }
    }
    for (std::list<Entity*>::iterator it = entities.instances.begin(); it != entities.instances.end(); it++) {
      Monster* m = (*it)->is_monster() ? static_cast<Monster*>(*it) : NULL;
      if (m && m->type && m->type->genus && m->type->genus->name == "zombies") { m->dead = true; n++; }
    }
    script_note("cleardead: " + std::to_string(n));
  }
  if (cmd == "kill" && player) {
    Entity* best = NULL;
    int best_d = 9999;
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      Entity* e = *it;
      if (!e->is_monster() || e->dead || (crew_ship.count(e->uid) && arg != "any")) continue;
      Monster* m = static_cast<Monster*>(e);
      bool named = !arg.empty() && arg != "any" && arg != "giver" && arg != "builder";
      if (arg == "builder" && (m->type->name != "settler" || town_trade(m) != ROUTINE_BUILD)) continue;   // {kill:builder}
      if (!m->type || !m->type->genus || (!named && m->type->genus->name != "people")) continue;
      if (map->has_flag(TF_WATER, e->pos.x, e->pos.y, e->pos.z)) continue;
      if (arg == "giver" && quest_giver_of(e) < 0) continue;   // {kill:giver}
      if (named && m->type->name != arg) continue;   // {kill:veteran guard}
      int d = rl_dist(e->pos, player->pos);
      if (d < best_d) { best_d = d; best = e; }
    }
    if (best) {
      add_msg("(test) %s dies at %d,%d.", best->get_name().c_str(), best->pos.x, best->pos.y);
      Tripoint at = best->pos;
      best->dead = true;
      clean_up_dead_entities();
      std::vector<Item>* its = map->items_at(at);          // what they dropped
      std::string list;
      for (int i = 0; its && i < its->size(); i++) list += (i ? ", " : "") + (*its)[i].get_name_full();
      script_note("dropped: " + list);
    }
  }
  if (cmd == "rivers" && worldmap) {       // {rivers}: islands with a river up from the sea
    std::map<int, int> per;
    int total = 0;
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        if (!worldmap->sea_river(x, y)) continue;
        total++;
        int id = worldmap->get_island_id(x, y);
        if (id >= 0 && id != worldmap->get_mainland_id()) per[id]++;
      }
    }
    std::stringstream ss;
    ss << "rivers: " << total << " sea-linked river tiles, " << per.size() << " islands:";
    for (std::map<int, int>::iterator it = per.begin(); it != per.end(); it++) {
      ss << " " << it->first << "=" << it->second;
    }
    History &h = worldmap->history;
    int river_ports = 0;
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
      Point p = h.settlements[s].pos;
      bool sea = false, riv = false;
      const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
      for (int d = 0; d < 4; d++) {
        int x = p.x + dx[d], y = p.y + dy[d];
        sea = sea || (worldmap->get_altitude(x, y) <= 0 && worldmap->open_sea(x, y));
        riv = riv || worldmap->sea_river(x, y);
      }
      if (riv && !sea) {
        river_ports++;
        ss << " | river harbor " << h.settlements[s].name << " at " << p.x << "," << p.y;
      }
    }
    ss << " | river harbors: " << river_ports;
    if (arg.compare(0, 7, "island=") == 0) {   // {rivers:island=N}: that island's river tiles
      int want = atoi(arg.c_str() + 7);
      ss << " | island " << want << ":";
      for (int x = 0; x < WORLDMAP_SIZE; x++) {
        for (int y = 0; y < WORLDMAP_SIZE; y++) {
          if (worldmap->get_island_id(x, y) == want && worldmap->river_depth(x, y) > 0) {
            ss << " " << x << "," << y << "=" << worldmap->river_depth(x, y);
          }
        }
      }
    }
    if (arg == "near" && player) {          // {rivers:near}: the river tiles round you, with depth
      Point here = player_world_tile();
      ss << " | near:";
      for (int x = here.x - 8; x <= here.x + 8; x++) {
        for (int y = here.y - 8; y <= here.y + 8; y++) {
          int dp = worldmap->river_depth(x, y);
          if (dp > 0) ss << " " << x << "," << y << "=" << dp;
          Worldmap_tile* wt = worldmap->get_tile(x, y);
          if (!dp && wt && wt->terrain && wt->terrain->has_flag(WTF_WATER) &&
              abs(x - here.x) <= 3 && abs(y - here.y) <= 3) {
            ss << " [" << x << "," << y << " " << wt->terrain->get_data_name() << "]";
          }
        }
      }
    }
    add_msg("%s", ss.str().c_str());
  }
// {sailout:n}: can a hull n tiles wide (1 or 3) get from your boat to the open
// sea on the loaded map?  Walks water tiles with clearance; logs the steps.
  if (cmd == "sailout" && worldmap && map && boat.exists) {
    const int E = SUBMAP_SIZE * MAP_SIZE;
    int clear = (atoi(arg.c_str()) >= 3) ? 1 : 0;
    Tripoint st = to_local(boat.pos);
    std::vector<int> dist(E * E, -1);
    std::vector<int> q;
    auto ok = [&](int x, int y) {
      for (int dx = -clear; dx <= clear; dx++) {
        for (int dy = -clear; dy <= clear; dy++) {
          int nx = x + dx, ny = y + dy;
          if (nx < 0 || ny < 0 || nx >= E || ny >= E) return false;
          Tripoint t(nx, ny, st.z);
          if (!map->has_flag(TF_WATER, t) || map->get_name(t) == "reef" ||
              map->get_name(t) == "wooden pier") return false;
        }
      }
      return true;
    };
    std::stringstream ss;
    ss << "sailout " << arg << ": from " << st.x << "," << st.y;
    int found = -1;
    if (st.x >= 0 && st.y >= 0 && st.x < E && st.y < E) {
      dist[st.x * E + st.y] = 0;
      q.push_back(st.x * E + st.y);
    }
    for (int i = 0; i < q.size() && found < 0; i++) {
      int x = q[i] / E, y = q[i] % E;
      Tripoint a = to_absolute(Tripoint(x, y, st.z));
      int wx = a.x / SUBMAP_SIZE, wy = a.y / SUBMAP_SIZE;
      if (worldmap->get_altitude(wx, wy) <= 0 && worldmap->open_sea(wx, wy) &&
          !worldmap->sea_river(wx, wy)) {
        found = q[i];
        break;
      }
      for (int k = 0; k < 4; k++) {
        int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
        if (nx < 0 || ny < 0 || nx >= E || ny >= E || dist[nx * E + ny] >= 0) continue;
        if (!ok(nx, ny)) continue;
        dist[nx * E + ny] = dist[q[i]] + 1;
        q.push_back(nx * E + ny);
      }
    }
    if (found >= 0) {
      Tripoint a = to_absolute(Tripoint(found / E, found % E, st.z));
      ss << " reaches the open sea at world " << a.x / SUBMAP_SIZE << "," << a.y / SUBMAP_SIZE <<
            " in " << dist[found] << " tiles";
    } else {
      ss << " does NOT reach the open sea (searched " << q.size() << " tiles)";
    }
    script_note(ss.str());
  }
  if (cmd == "season") {
    world_turn(time.get_year());
  }
// {placeboat}: put a new skiff where a quest reward would go; logs where
  if (cmd == "placeboat" && player) {
    boat = Boat();
    aboard = at_helm = false;
    bool ok = place_boat_near_player();
    std::vector<short> ns = sea_steps();
    Tripoint b = to_local(boat.pos);
    int E = SUBMAP_SIZE * MAP_SIZE;
    std::stringstream ss;
    ss << "placeboat: " << (ok ? "placed" : "failed") << " at " << b.x << "," << b.y <<
          " (" << rl_dist(b, player->pos) << " from you), " <<
          ((b.x >= 0 && b.y >= 0 && b.x < E && b.y < E) ? ns[b.x * E + b.y] : -1) <<
          " water steps from open ocean";
    script_note(ss.str());
  }
// {dress:class,plating,paint,hx,hy,part,part...}: your boat becomes that one, where she lies
  if (cmd == "dress" && boat.exists) {
    std::vector<std::string> a;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    if (a.size() >= 5) {
      boat.cls = atoi(a[0].c_str());
      boat.plating = atoi(a[1].c_str());
      boat.paint = atoi(a[2].c_str());
      boat.headx = atoi(a[3].c_str());
      boat.heady = atoi(a[4].c_str());
      boat.deck.assign(a.begin() + 5, a.end());
      boat.recompute();
    }
  }
// {sow:kind,days,wet,dx,dy}: a crop that far along; {hang:item,n,done,kind,dx,dy}: a rack with that on it
  if ((cmd == "sow" || cmd == "hang") && player && map) {
    std::vector<std::string> a;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    if (a.size() == (cmd == "sow" ? 5 : 6)) {
      Tripoint p(player->pos.x + atoi(a[a.size() - 2].c_str()), player->pos.y + atoi(a[a.size() - 1].c_str()), player->pos.z);
      Tile* tl = map->get_tile(p);
      bool smoke = cmd == "hang" && a[3] == "1";
      Terrain* tt = TERRAIN.lookup_name(cmd == "sow" ? "planted soil" : smoke ? "smoking rack" : "drying rack");
      if (tl && tt) {
        tl->set_terrain(tt);
        if (cmd == "sow") {
          Crop c = { atoi(a[0].c_str()), atoi(a[1].c_str()) * 24 * 60, atoi(a[2].c_str()), 0 };
          crops[to_absolute(p)] = c;
          farm_tick_now();
        } else {
          Rack r;
          r.kind = smoke;
          Item_type* it = ITEM_TYPES.lookup_name(a[0]);
          for (int i = 0; it && i < atoi(a[1].c_str()); i++) {
            Rack_item ri;
            ri.it = Item(it);
            ri.done = i < atoi(a[2].c_str()) ? 1000 : 0;
            r.items.push_back(ri);
          }
          racks[to_absolute(p)] = r;
        }
      }
    }
  }
// {furn:name,dx,dy}: put furniture there; {itemsat:dx,dy}: log what lies there
  if (cmd == "furn" && player) {
    std::vector<std::string> a;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    Furniture_type* ft = a.size() == 3 ? FURNITURE_TYPES.lookup_name(a[0]) : NULL;
    if (ft) {
      Furniture f;
      f.set_type(ft);
      f.set_uid(get_furniture_uid());
      map->add_furniture(f, Tripoint(player->pos.x + atoi(a[1].c_str()),
                                     player->pos.y + atoi(a[2].c_str()), player->pos.z));
    }
  }
  if (cmd == "mon" && player && map) {     // {mon:zombie,2,0}: a creature there
    std::vector<std::string> a;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    Monster_type* type = a.size() == 3 ? MONSTER_TYPES.lookup_name(a[0]) : NULL;
    if (!type && !a.empty()) type = MONSTER_TYPES.lookup_partial_name(a[0]);
    if (type && a.size() == 3) {
      Monster* mon = new Monster(type);
      mon->pos = Tripoint(player->pos.x + atoi(a[1].c_str()),
                          player->pos.y + atoi(a[2].c_str()), player->pos.z);
      entities.add_entity(mon);
      script_note("mon: " + type->name);
    } else {
      script_note("mon: no such creature " + arg);
    }
  }
  if (cmd == "tintall") {                  // {tintall:0}: backdrop on the sky only
    extern int PHOTO_TINT_ALL;
    PHOTO_TINT_ALL = atoi(arg.c_str());
  }
  if (cmd == "raydbg") {
    extern int PHOTO_DEBUG_COL;
    PHOTO_DEBUG_COL = atoi(arg.c_str());
  }
  if (cmd == "names" && player && map) {   // {names:r}: terrain names within r, one line each
    int r = atoi(arg.c_str());
    for (int dy = -r; dy <= r; dy++) {
      for (int dx = -r; dx <= r; dx++) {
        Tile* t = map->get_tile(player->pos.x + dx, player->pos.y + dy, player->pos.z);
        if (!t || !t->terrain) continue;
        std::string f = t->furniture.is_real() ? " + furniture" : "";
        script_note("tile " + std::to_string(dx) + "," + std::to_string(dy) + " " +
                    t->terrain->name + f);
      }
    }
  }
  if (cmd == "aim") {                      // {aim:30,-9}: scripted photos turned 30 deg, tilted down 9 rows
    extern float PHOTO_AIM_YAW;
    extern int PHOTO_AIM_PITCH;
    float y = 0;
    int p = 0;
    sscanf(arg.c_str(), "%f,%d", &y, &p);
    PHOTO_AIM_YAW = y;
    PHOTO_AIM_PITCH = p;
  }
  if (cmd == "face") {                     // {face:-1,0}: the way the camera looks
    int x = 0, y = 0;
    if (sscanf(arg.c_str(), "%d,%d", &x, &y) == 2 && (x || y)) { face_dx = x; face_dy = y; }
  }
  if (cmd == "weather") {                  // {weather:4}: rain for the next while
    weather = atoi(arg.c_str());
    weather_until = time.get_turn() + 6000;
  }
  if (cmd == "clock") {                    // {clock:23}: on to that hour
    int h = atoi(arg.c_str()) % 24;
    for (int i = 0; i < 14400 && time.get_hour() != h; i++) time += 1;
  }
  if (cmd == "photo" && player) {          // {photo:name}: take one, screenshot it
    if (take_photo(false)) {
      draw_photo(photos.back(), "");
      script_shot(arg);
      script_note("photo: #" + std::to_string(photos.back().number) + " " + photos.back().name);
    }
  }
  if (cmd == "raid" && player) {           // {raid}: the nearest gang sends a boat
    script_note(send_raiders(-1) ? "raid: sent" : "raid: none");
  }
  if (cmd == "factionemblems" && worldmap) {   // {factionemblems:first}: 12 big emblems
    erase();
    refresh();
    History &hh = worldmap->history;
    int first = atoi(arg.c_str());
    for (int k = 0; k < 12 && first + k < hh.factions.size(); k++) {
      int id = first + k;
      draw_faction_emblem(hh, id, 10 + (k % 4) * 236, 10 + (k / 4) * 210, 200);
      script_note("emblem " + std::to_string(k) + ": " + hh.factions[id].name + " (" +
                  emblem_description(hh, id) + ")");
    }
    present_screen();
    script_shot("factionemblems" + arg);
  }
  if (cmd == "emblems") {               // every motif, then a screenshot
    erase();
    refresh();
    int gk = atoi(arg.c_str()), gc = 1;          // {emblems:3,2}: size 3, two of each
    size_t comma = arg.find(',');
    if (comma != std::string::npos) gc = atoi(arg.substr(comma + 1).c_str());
    draw_emblem_gallery(4, 4, gk > 0 ? gk : 3, gc);
    script_shot("emblems");
  }
  if (cmd == "dodgetest" && player) {    // {dodgetest:n}: n plain blows (to-hit 0) at you
    int n = std::max(1, atoi(arg.c_str())), miss = 0, graze = 0;
    for (int i = 0; i < n; i++) {
      int hs = rng(1, 10) - player->dodge_roll();
      if (hs < 0) miss++;
      else if (hs < player->dodge_roll()) graze++;
    }
    script_note("dodgetest: dodge " + std::to_string(player->skills.get_level(SKILL_DODGE)) +
                " dex " + std::to_string(player->stats.dexterity) + ": missed " +
                std::to_string(miss * 100 / n) + "%, grazed " + std::to_string(graze * 100 / n) + "%");
  }
  if (cmd == "digmark" && player) {      // {digmark:dx,dy}: a hole there counts as yours, unfound
    int a1 = 0, a2 = 0;
    sscanf(arg.c_str(), "%d,%d", &a1, &a2);
    Tripoint q(player->pos.x + a1, player->pos.y + a2, player->pos.z);
    mark_dug(q);
    script_note("digmark: " + std::to_string(dig_marks.size()) + " marks");
  }
  if (cmd == "tile" && player) {         // {tile:dx,dy,dz}: what's there
    int a1 = 0, a2 = 0, a3 = 0;
    sscanf(arg.c_str(), "%d,%d,%d", &a1, &a2, &a3);
    Tripoint q(player->pos.x + a1, player->pos.y + a2, player->pos.z + a3);
    Tile* t = map->get_tile(q);
    script_note("tile " + arg + ": " + (t && t->terrain ? t->terrain->name : std::string("NULL")) +
                (t && t->furniture.is_real() ? " + " + t->furniture.get_name() : ""));
  }
  if (cmd == "craft" && player) script_note(test_craft(arg));
  if (cmd == "build" && player) {        // {build:dig steps up,1,0}: as the menu would
    std::vector<std::string> a;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    if (a.size() == 3) {
      script_note(test_build(a[0], Tripoint(player->pos.x + atoi(a[1].c_str()),
                                            player->pos.y + atoi(a[2].c_str()), player->pos.z)));
    }
  }
  if (cmd == "aimgun" && player) aim_boat_gun(18, "machine gun");      // the boat gun's aiming marks
  if (cmd == "letters") script_note("letters: " + letters_possible());
// {things:terrain|bare|furniture|item|corpse|field,<ground>,<page>}: all of a kind laid
// out round you on one ground, 9 x 7 a page (bare: terrain that shows what it stands on)
  if (cmd == "things" && player) {
    std::vector<std::string> a, names;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    Terrain* base = a.size() == 3 ? TERRAIN.lookup_name(a[1]) : NULL;
    if (base) {
      if (a[0] == "terrain" || a[0] == "bare") {
        for (std::list<Terrain*>::iterator it = TERRAIN.instances.begin(); it != TERRAIN.instances.end(); it++) {
          if (a[0] == "terrain" || tile_stands_on_ground((*it)->name)) names.push_back((*it)->name);
        }
      } else if (a[0] == "furniture") {
        for (std::list<Furniture_type*>::iterator it = FURNITURE_TYPES.instances.begin(); it != FURNITURE_TYPES.instances.end(); it++) names.push_back((*it)->name);
      } else if (a[0] == "item") {
        for (std::list<Item_type*>::iterator it = ITEM_TYPES.instances.begin(); it != ITEM_TYPES.instances.end(); it++) names.push_back((*it)->name);
      } else if (a[0] == "field") {
        for (std::list<Field_type*>::iterator it = FIELDS.instances.begin(); it != FIELDS.instances.end(); it++) names.push_back((*it)->name);
      } else if (a[0] == "corpse") {
        for (std::list<Monster_type*>::iterator it = MONSTER_TYPES.instances.begin(); it != MONSTER_TYPES.instances.end(); it++) names.push_back((*it)->name);
      }
      int k = atoi(a[2].c_str()) * 9 * 7;
      std::stringstream ss;
      ss << "things " << arg << " of " << names.size() << ":";
      for (int dy = -8; dy <= 8; dy++) {
        for (int dx = -14; dx <= 14; dx++) {
          Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
          Tile* t = map->get_tile(p);
          if (!t) continue;
          t->set_terrain(base);
          t->items.clear();
          t->furniture = Furniture();
          t->field = Field();
          if (std::abs(dx) > 8 || std::abs(dy) > 6 || dx % 2 || dy % 2 || k >= (int)names.size()) continue;
          const std::string &n = names[k++];
          ss << " " << n << ",";
          if (a[0] == "terrain" || a[0] == "bare") {
            if (dx || dy) t->set_terrain(TERRAIN.lookup_name(n));
          } else if (a[0] == "furniture") {
            Furniture f;
            f.set_type(FURNITURE_TYPES.lookup_name(n));
            f.set_uid(get_furniture_uid());
            map->add_furniture(f, p);
          } else if (a[0] == "field") {
            map->add_field(FIELDS.lookup_name(n), p);
          } else {
            Item it(ITEM_TYPES.lookup_name(a[0] == "item" ? n : "corpse"));
            if (a[0] == "corpse") {
              it.set_corpse(MONSTER_TYPES.lookup_name(n));
              it.set_body(it.get_uid(), faction_at(p));
            }
            map->add_item(it, p);
          }
        }
      }
      script_note(ss.str());
      draw_all();
    }
  }
  if (cmd == "body" && player) {                       // {body:guard,1,0}: one lying there
    std::vector<std::string> a;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    Monster_type* mt = a.size() == 3 ? MONSTER_TYPES.lookup_name(a[0]) : NULL;
    if (mt) {
      Item b(ITEM_TYPES.lookup_name("corpse"));
      Tripoint at(player->pos.x + atoi(a[1].c_str()), player->pos.y + atoi(a[2].c_str()), player->pos.z);
      b.set_corpse(mt);
      b.set_body(b.get_uid(), faction_at(at));
      map->add_item(b, at);
    }
  }
  if (cmd == "ter" && player) {          // {ter:chain-link fence,1,0}
    std::vector<std::string> a;
    std::stringstream as(arg);
    std::string w;
    while (std::getline(as, w, ',')) a.push_back(w);
    Terrain* tt = a.size() == 3 ? TERRAIN.lookup_name(a[0]) : NULL;
    Tile* tl = tt ? map->get_tile(Tripoint(player->pos.x + atoi(a[1].c_str()),
                                           player->pos.y + atoi(a[2].c_str()),
                                           player->pos.z)) : NULL;
    if (tl) {
      tl->set_terrain(tt);
    }
  }
  if (cmd == "itemsat" && player && arg.find(',') != std::string::npos) {
    Tripoint p(player->pos.x + atoi(arg.c_str()),
               player->pos.y + atoi(arg.substr(arg.find(',') + 1).c_str()), player->pos.z);
    std::stringstream ss;
    ss << "itemsat " << arg << ":";
    Tile* t = map->get_tile(p);
    if (t && t->furniture.is_real()) ss << " [" << t->furniture.get_name() << "]";
    if (t && t->field.is_valid()) ss << " {" << t->field.get_name() << "}";
    for (int i = 0; t && i < t->items.size(); i++) ss << " " << t->items[i].get_name() << "x" << t->items[i].count;
    script_note(ss.str());
  }
// {tocrate}: stand just south of the nearest stocked crate (it's north of you)
  if (cmd == "tocrate" && player) {
    int best = 99999;
    Tripoint to(-1, -1, -1);
    for (int dx = -60; dx <= 60; dx++) {
      for (int dy = -60; dy <= 60; dy++) {
        Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
        Tile* t = map->get_tile(p);
        if (!t || !t->furniture.is_real() || t->items.empty()) continue;
        std::string fn = t->furniture.get_name();
        if (fn != "crate" && fn != "tall crate") continue;
        Tripoint s(p.x, p.y + 1, p.z);
        if (!player->can_move_to(map, s.x, s.y, s.z) || entities.entity_at(s)) continue;
        int d = abs(dx) + abs(dy);
        if (d < best) { best = d; to = s; }
      }
    }
    if (to.x >= 0) {
      if (aboard) { aboard = false; at_helm = false; }
      player->pos = to;
    }
    script_note(to.x >= 0 ? "tocrate: beside a stocked crate" : "tocrate: none");
  }
// {survey:r}: crates (and what's in them) and locked doors within r tiles;
// steps you ashore beside the nearest locked door
  if (cmd == "survey" && player) {
    int r = std::max(5, atoi(arg.c_str()));
    int crates = 0, full = 0, locked = 0, best = 99999;
    Tripoint to(-1, -1, player->pos.z), door(-1, -1, player->pos.z);
    std::stringstream eg;
    for (int dx = -r; dx <= r; dx++) {
      for (int dy = -r; dy <= r; dy++) {
        Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
        Tile* t = map->get_tile(p);
        if (!t) continue;
        if (t->furniture.is_real() && t->furniture.get_name().find("crate") != std::string::npos &&
            t->furniture.get_name() != "floating crate") {
          crates++;
          if (!t->items.empty()) {
            full++;
            if (full <= 3) {
              eg << " [";
              for (int i = 0; i < t->items.size(); i++) eg << (i ? ", " : "") << t->items[i].get_name();
              eg << "]";
            }
          }
        }
        if (t->terrain && t->terrain->name == "locked door") {
          locked++;
          for (int k = 0; k < 4; k++) {
            Tripoint s(p.x + (k == 0) - (k == 1), p.y + (k == 2) - (k == 3), p.z);
            if (!player->can_move_to(map, s.x, s.y, s.z) || rl_dist(s, player->pos) >= best ||
                map->has_flag(TF_INDOORS, s)) continue;           // stand outside it
            best = rl_dist(s, player->pos);
            to = s;
            door = p;
          }
        }
      }
    }
    std::stringstream ss;
    ss << "survey: " << crates << " crates, " << full << " with goods," << eg.str() << "; " <<
          locked << " locked doors";
    script_note(ss.str());
    if (to.x >= 0) {
      aboard = at_helm = false;
      player->pos = to;
      add_msg("(test) You're at %d,%d.", to.x, to.y);
      const char* keys[3][3] = { { "y", "h", "b" }, { "k", ".", "j" }, { "u", "l", "n" } };
      script_note(std::string("survey: the door is ") + keys[door.x - to.x + 1][door.y - to.y + 1]);
    }
  }
// {raidplan:r}: the nearest crate with goods inside a room behind a locked
// door; stands you on the nearest clear ground outside (not by water) where
// steps down could be dug, within 9 of it, and logs the crate's offset
  if (cmd == "raidplan" && player) {
    int r = std::max(5, atoi(arg.c_str()));
    Tripoint me = player->pos, crate(-1, -1, 0), stand(-1, -1, 0);
    std::vector<Tripoint> crates_found;
    for (int dx = -r; dx <= r; dx++) {
      for (int dy = -r; dy <= r; dy++) {
        Tripoint d(me.x + dx, me.y + dy, me.z);
        Tile* t = map->get_tile(d);
        if (!t || !t->terrain || t->terrain->name != "locked door") continue;
// the room behind it
        std::set<std::pair<int,int> > seen;
        std::vector<Tripoint> todo;
        for (int k = 0; k < 4; k++) {
          Tripoint s2(d.x + (k == 0) - (k == 1), d.y + (k == 2) - (k == 3), d.z);
          if (map->has_flag(TF_INDOORS, s2)) todo.push_back(s2);
        }
        while (!todo.empty() && seen.size() < 200) {
          Tripoint q = todo.back();
          todo.pop_back();
          if (seen.count(std::make_pair(q.x, q.y))) continue;
          seen.insert(std::make_pair(q.x, q.y));
          Tile* qt = map->get_tile(q);
          if (!qt || !qt->terrain) continue;
          std::string n = qt->terrain->name;
          if (n.find("wall") != std::string::npos || n.find("door") != std::string::npos ||
              n.find("window") != std::string::npos) continue;
          if (qt->furniture.is_real() && qt->furniture.get_name().find("crate") != std::string::npos &&
              !qt->items.empty()) {
            crates_found.push_back(q);
          }
          for (int k = 0; k < 4; k++) {
            todo.push_back(Tripoint(q.x + (k == 0) - (k == 1), q.y + (k == 2) - (k == 3), q.z));
          }
        }
      }
    }
    for (int ci = 0; ci < crates_found.size() && stand.x < 0; ci++) {
      crate = crates_found[ci];
      for (int dx = -9; dx <= 9; dx++) {
        for (int dy = -9; dy <= 9; dy++) {
          Tripoint q(crate.x + dx, crate.y + dy, crate.z);
          Tile* qt = map->get_tile(q);
          if (dx != 0 || dy != -2) continue;     // straight north of the crate, 2 off
          if (!qt || !qt->terrain || qt->furniture.is_real() || !qt->items.empty()) continue;
          if (map->has_flag(TF_INDOORS, q) || !map->has_flag(TF_FLOOR, q) ||
              map->move_cost(q) == 0 || map->has_flag(TF_WATER, q) ||
              map->has_flag(TF_STAIRS_UP, q) || map->has_flag(TF_STAIRS_DOWN, q)) continue;
          bool wet = false;
          for (int a2 = -1; a2 <= 1; a2++) {
            for (int b2 = -1; b2 <= 1; b2++) {
              if (map->has_flag(TF_WATER, q.x + a2, q.y + b2, q.z)) wet = true;
            }
          }
          Tripoint q2(q.x, q.y - 1, q.z);         // and the square north of that to dig down
          Tile* q2t = map->get_tile(q2);
          if (!q2t || q2t->furniture.is_real() || !q2t->items.empty() ||
              map->has_flag(TF_INDOORS, q2) || !map->has_flag(TF_FLOOR, q2) ||
              map->move_cost(q2) == 0) continue;
          for (int a2 = -1; a2 <= 1; a2++) {
            for (int b2 = -2; b2 <= 1; b2++) {
              if (map->has_flag(TF_WATER, q.x + a2, q.y + b2, q.z)) wet = true;
            }
          }
          for (int k = -1; k <= 1; k++) {        // plain earth along the tunnel
            if (map->get_name(q.x, q.y + k, q.z - 1) != "packed earth") wet = true;
          }
          if (wet || dig_floods(Tripoint(q.x, q.y, q.z - 1)) ||
              dig_floods(Tripoint(q2.x, q2.y, q.z - 1))) continue;
          stand = q;
        }
      }
    }
    if (crates_found.empty() || stand.x < 0) {
      script_note("raidplan: " + std::to_string(crates_found.size()) +
                  " stocked crates behind locked doors, none 2 south of dry ground");
    } else {
      std::stringstream ss;
      Tile* ct = map->get_tile(crate);
      ss << "raidplan: crate (" << ct->furniture.get_name() << ") with";
      for (int i = 0; i < ct->items.size(); i++) ss << " [" << ct->items[i].get_name() << "]";
      ss << ", owner faction " << property_owner(crate);
      if (stand.x >= 0) {
        aboard = at_helm = false;
        player->pos = stand;
        ss << "; you stand at offset " << (stand.x - crate.x) << "," << (stand.y - crate.y) <<
              " from it (crate at dx " << (crate.x - stand.x) << " dy " << (crate.y - stand.y) << ")";
      } else {
        ss << "; no dry ground to dig from within 9";
      }
      script_note(ss.str());
      draw_all();
    }
  }
// {reach:from=to}: can your boat get from harbor `from` to harbor `to` (name prefixes)?
  if (cmd == "reach" && worldmap && arg.find('=') != std::string::npos) {
    History &h = worldmap->history;
    int a = -1, b = -1;
    std::string fa = arg.substr(0, arg.find('=')), fb = arg.substr(arg.find('=') + 1);
    for (int i = 0; i < h.settlements.size(); i++) {
      if (a < 0 && h.settlements[i].name.compare(0, fa.size(), fa) == 0) a = i;
      if (b < 0 && h.settlements[i].name.compare(0, fb.size(), fb) == 0) b = i;
    }
    std::stringstream ss;
    ss << "reach: worth " << seaworthiness();
    if (a >= 0 && b >= 0) {
      Point pa = h.settlements[a].pos, pb = h.settlements[b].pos;
      ss << " " << h.settlements[a].name << " " << pa.x << "," << pa.y << " -> " <<
            h.settlements[b].name << " " << pb.x << "," << pb.y << ": r1 " <<
            sea_reachable(pa, pb, 1) << " r2 " << sea_reachable(pa, pb, 2) <<
            " rough at dest " << worldmap->roughness(pb.x, pb.y) << " at from " <<
            worldmap->roughness(pa.x, pa.y);
      int reach = 0;
      for (int i = 0; i < sea_reach.size(); i++) reach += sea_reach[i];
      ss << " reachable tiles " << reach;
    }
    script_note(ss.str());
  }
// {wear:n}: your wielded item's condition (-1 ++ .. 4 ..)
  if (cmd == "wear" && player && player->weapon.is_real()) {
    player->weapon.wear = std::max(-1, std::min(4, atoi(arg.c_str())));
  }
// {holdings:x}: every living settlement (type faction pop defense x y), wars and
// alliances between civil factions
  if (cmd == "holdings") {
    History &h = worldmap->history;
    std::stringstream ss;
    ss << "holdings:";
    for (int i = 0; i < h.settlements.size(); i++) {
      Hist_settlement &st = h.settlements[i];
      if (st.state != SETTLEMENT_ALIVE) continue;
      ss << " " << (int)h.factions[st.faction].type << "," << st.faction << "," << st.population <<
            "," << st.defense << "," << st.pos.x << "," << st.pos.y;
    }
    int wars = 0, pacts = 0;
    for (int a = 0; a < h.factions.size(); a++) {
      for (int b = a + 1; b < h.factions.size(); b++) {
        if (h.factions[a].ended != -1 || h.factions[b].ended != -1 ||
            h.factions[a].type == FACTION_BANDITS || h.factions[b].type == FACTION_BANDITS) continue;
        if (h.factions[a].war_since[b] != -1) wars++;
        if (h.factions[a].allied[b]) pacts++;
      }
    }
    ss << " | wars " << wars << " pacts " << pacts << " settled ever " << h.settlements.size();
    script_note(ss.str());
  }
// {drift:0-3}: a crate, raft, bottle or wreck ahead of the bow, off the view
  if (cmd == "drift" && player) {
    bool ok = drift_in(std::max(0, std::min(3, atoi(arg.c_str()))));
    std::stringstream ds;
    ds << "drift: " << ok;
    if (ok) {
      Tripoint dp = to_local(drifters.back().pos);
      ds << " at " << dp.x - player->pos.x << "," << dp.y - player->pos.y;
    }
    script_note(ds.str());
  }
// {head:dx,dy}: your boat's heading, for pictures
  if (cmd == "head") {
    int x = 0, y = 0;
    if (sscanf(arg.c_str(), "%d,%d", &x, &y) == 2 && (x || y)) { boat.headx = x; boat.heady = y; }
  }
// {wetroof:r}: squares within r by terrain, with a roof or without
  if (cmd == "wetroof" && player) {
    int r = atoi(arg.c_str());
    std::map<std::string, int> n;
    std::vector<char> known;
    for (int x = -r; x <= r; x++) {
      for (int y = -r; y <= r; y++) {
        Tripoint q(player->pos.x + x, player->pos.y + y, player->pos.z);
        Tile* t = map->get_tile(q);
        if (t && t->terrain) n[t->terrain->name + (under_roof(q, known) ? " +roof" : " open")]++;
      }
    }
    std::stringstream rs;
    rs << "roofs:";
    for (std::map<std::string, int>::iterator i = n.begin(); i != n.end(); i++) {
      rs << " " << i->first << " " << i->second << ";";
    }
    script_note(rs.str());
  }
// {crate:dx,dy}: a floating crate that far from you
  if (cmd == "crate" && player && arg.find(',') != std::string::npos) {
    Tripoint p(player->pos.x + atoi(arg.c_str()),
               player->pos.y + atoi(arg.substr(arg.find(',') + 1).c_str()), player->pos.z);
    Furniture_type* ft = FURNITURE_TYPES.lookup_name("floating crate");
    if (ft) {
      Furniture f;
      f.set_type(ft);
      f.set_uid(get_furniture_uid());
      map->add_furniture(f, p);
    }
  }
// {losecrate:n}: n crates go over the side (as in a storm); logs where they float
  if (cmd == "losecrate" && player) {
    int n = lose_cargo(std::max(1, atoi(arg.c_str())));
    std::stringstream ss;
    ss << "lost " << n << " crates; adrift " << adrift.size() << ":";
    for (std::map<Point, Adrift_crate, Pointcomp>::iterator it = adrift.begin();
         it != adrift.end(); it++) {
      Tripoint l = to_local(Tripoint(it->first.x, it->first.y, 0));
      ss << " " << it->second.cargo << " at " << l.x - player->pos.x << "," <<
            l.y - player->pos.y << " hull " << hull_distance(l);
    }
    script_note(ss.str());
  }
// {late:hours}: every hired load's deadline was that many hours ago
  if (cmd == "late") {
    for (int i = 0; i < contracts.size(); i++) {
      if (contracts[i].faction >= 0) {
        contracts[i].deadline = time.get_turn() - HOURS(atoi(arg.c_str()));
      }
    }
  }
// {chart:label}: how many leagues are charted, sight and hull, to the log
  if (cmd == "chart" && player) {
    int n = 0;
    int told = 0;
    for (int i = 0; i < chart.size(); i++) {
      n += chart[i] ? 1 : 0;
      told += chart[i] == CHART_OUTLINE ? 1 : 0;
    }
    std::stringstream ss;
    ss << arg << ": charted " << n << " outlined " << told << " sight " <<
          player->sight_range(get_light_level()) << " hull " << boat.hull <<
          " throttle " << throttle << " cash " << cash << " fuel " << boat.fuel <<
          " at " << boat.pos.x << "," << boat.pos.y << " in part " << sighted.size();
    for (std::map<int, std::string>::iterator it = sighted.begin(); it != sighted.end(); it++) {
      ss << " (" << it->first / WORLDMAP_SIZE << "," << it->first % WORLDMAP_SIZE << " " << std::count(it->second.begin(), it->second.end(), '1') << ")";
    }
    script_note(ss.str());
  }
// {sinkship:x}: the farthest ship (x = near: the nearest) goes down, by you
  if (cmd == "sinkship" && player) {
    int best = -1, bd = arg == "near" ? 99999 : -1;
    for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
      int d = rl_dist(to_local(it->second.pos), player->pos);
      if (arg == "near" ? d < bd : d > bd) { bd = d; best = it->first; }
    }
    if (best >= 0) ship_sink(best, true);
  }
// {hull:n}: knock the boat's hull down to n (0 sinks her)
  if (cmd == "hull" && boat.exists) {
    int to = atoi(arg.c_str());
    if (boat.hull > to) damage_hull(boat.hull - to, "(test)");
    else boat.hull = to;                       // raise it (past hull_max too)
  }
// {wxstats:hours}: run the weather forward hour by hour (clock restored
// after) and log how often each kind came up, by season
  if (cmd == "wxstats" && player) {
    int hours = atoi(arg.c_str());
    Time saved = time;
    int w0 = weather, u0 = weather_until, s0 = storm_left, f0 = fog_left;
    storm_left = fog_left = 0;
    int count[4][WEATHER_MAX] = { { 0 } }, total[4] = { 0 };
    for (int h = 0; h < hours; h++) {
      time += HOURS(1);
      weather_until = 0;
      weather_tick();
      int s = int(time.get_season());
      count[s][weather_now()]++;
      total[s]++;
    }
    for (int s = 0; s < 4; s++) {
      std::stringstream ss;
      ss << "weather " << season_name(Season(s)) << " (" << total[s] << " h):";
      for (int w = 0; w < WEATHER_MAX; w++) {
        if (count[s][w]) ss << " " << weather_name(w) << " " << count[s][w] * 100 / std::max(1, total[s]) << "%";
      }
      script_note(ss.str());
    }
    time = saved;
    weather = w0; weather_until = u0; storm_left = s0; fog_left = f0;
  }
// {turn:label}: the turn, your position and the ground under you, to the log
  if (cmd == "turn" && player) {
    std::stringstream ss;
    ss << arg << ": turn " << time.get_turn() << " ap " << player->action_points <<
          " at " << player->pos.x << "," << player->pos.y << " on " <<
          map->get_name(player->pos) << " weather " << weather_name(weather_now()) <<
          " " << (int)air_temperature() << "C " << time.get_text();
    script_note(ss.str());
  }
}

void game_script_command(const std::string &cmd, const std::string &arg)
{
  GAME.script_command(cmd, arg);
}

void game_script_report()
{
  GAME.script_report();
}


// ---------------------------------------------------------------------------
// Test mode only (debug key D g): skip a long sail.  Not a player feature.

int quest_landmark(const Quest &q);   // quests.cpp

Point Game::debug_place(std::string where)
{
  History &h = worldmap->history;
  for (int i = 0; i < where.size(); i++) where[i] = tolower(where[i]);
  if (where == "home" && home_settlement >= 0) return h.settlements[home_settlement].pos;
  if (where == "story") {
    for (int i = 0; i < quests.size(); i++) {
      Quest &q = quests[i];
      if (!q.story) continue;
      if (quest_landmark(q) >= 0) return worldmap->landmarks[quest_landmark(q)].pos;
      if (q.type == QUEST_REACH && q.target_place >= 0) {
        Hist_island* isl = h.get_island(q.target_place);
        if (isl) return isl->center;
      }
      if (q.type == QUEST_REACH && q.target_place == -3) where = "storm";
      else if (q.target_place >= 0 && q.target_place < h.settlements.size())
        return h.settlements[q.target_place].pos;
      else if (q.type == QUEST_HIT && story_target >= 0) return h.settlements[story_target].pos;
    }
    if (where == "story") return Point(-1, -1);
  }
// a kind of faction: its biggest harbor; with a 2 after it, the village behind it
  static const char* KINDS[FACTION_MAX] = { "settlers", "military", "faith", "traders", "bandits",
                                            "nomads", "medics", "machinists" };
  for (int k = 0; k < FACTION_MAX; k++) {
    bool village = where == std::string(KINDS[k]) + "2";
    if (where != KINDS[k] && !village) continue;
    int best = -1;
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state != SETTLEMENT_ALIVE || h.factions[h.settlements[s].faction].type != k) continue;
      if (best < 0 || h.settlements[s].population > h.settlements[best].population) best = s;
    }
    if (best < 0) return Point(-1, -1);
    Point at = h.settlements[best].pos;
    for (int dx = -2; dx <= 2 && village; dx++) {
      for (int dy = -2; dy <= 2; dy++) {
        Point p(at.x + dx, at.y + dy);
        std::string wt = worldmap->get_name(p.x, p.y);
        if (worldmap->footprint_settlement(p.x, p.y) == best && p != at && wt.find("harbor") == std::string::npos) return p;
      }
    }
    return at;
  }
  if (where == "sea") {         // calm open water, no land within 3 leagues
    Point here = player_world_tile();
    Point best(-1, -1);
    int bd = 9999;
    for (int x = 3; x < WORLDMAP_SIZE - 3; x++) {
      for (int y = 3; y < WORLDMAP_SIZE - 3; y++) {
        int d = rl_dist(here, Point(x, y));
        if (d < 4 || d >= bd || worldmap->roughness(x, y) > 0) continue;
        bool open = true;
        for (int dx = -3; dx <= 3 && open; dx++) {
          for (int dy = -3; dy <= 3 && open; dy++) {
            open = worldmap->get_altitude(x + dx, y + dy) <= 0;
          }
        }
        if (open) { bd = d; best = Point(x, y); }
      }
    }
    return best;
  }
  if (where == "mainland") {    // the nearest mainland tile 3 leagues in from the coast
    Point here = player_world_tile();
    Point best(-1, -1);
    int bd = 9999, ml = worldmap->get_mainland_id();
    for (int x = 3; x < WORLDMAP_SIZE - 3; x++) {
      for (int y = 3; y < WORLDMAP_SIZE - 3; y++) {
        if (worldmap->get_island_id(x, y) != ml) continue;
        bool inland = true;
        for (int dx = -3; dx <= 3 && inland; dx++) {
          for (int dy = -3; dy <= 3 && inland; dy++) {
            inland = worldmap->get_altitude(x + dx, y + dy) > 0;
          }
        }
        int d = rl_dist(here, Point(x, y));
        if (inland && d < bd) { bd = d; best = Point(x, y); }
      }
    }
    return best;
  }
  if (where == "storm") {
    Point here = player_world_tile();
    Point best(-1, -1);
    int bd = 9999;
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        if (worldmap->get_altitude(x, y) > 0 || worldmap->roughness(x, y) < 2) continue;
        int d = rl_dist(here, Point(x, y));
        if (d < bd) { bd = d; best = Point(x, y); }
      }
    }
    return best;
  }
  int x, y;
  if (sscanf(where.c_str(), "%d,%d", &x, &y) == 2) return Point(x, y);
  for (int s = 0; s < h.settlements.size(); s++) {
    std::string n = h.settlements[s].name;
    for (int i = 0; i < n.size(); i++) n[i] = tolower(n[i]);
    if (!where.empty() && n.compare(0, where.size(), where) == 0) return h.settlements[s].pos;
  }
  return Point(-1, -1);
}

void Game::debug_teleport(Point wt)
{
  debug_teleport_quiet(wt);
  add_msg("(debug) You're at %d,%d.", player_world_tile().x, player_world_tile().y);
}

void Game::debug_teleport_quiet(Point wt)
{
// Move the map the way sailing does (shift_if_needed), so everyone keeps
// their place in the world and is there when you come back
  int sx = (wt.x - MAP_SIZE / 2) - map->posx, sy = (wt.y - MAP_SIZE / 2) - map->posy;
  SUBMAP_POOL.load_area_centered_on(wt.x, wt.y);
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    (*it)->shift(sx, sy);
  }
  map->shift(worldmap, sx, sy);
  Tripoint centre = to_local(Tripoint(wt.x * SUBMAP_SIZE + SUBMAP_SIZE / 2,
                                      wt.y * SUBMAP_SIZE + SUBMAP_SIZE / 2, 0));
  if (aboard && boat.exists) {
    throttle = 0;
    at_helm = true;
    bool placed = false;          // open water: right where asked
    const int hs[8][2] = { {1,0}, {0,1}, {-1,0}, {0,-1}, {1,1}, {-1,1}, {-1,-1}, {1,-1} };
    for (int k = 0; k < 8 && !placed; k++) {
      if (footprint_ok(centre, hs[k][0], hs[k][1], true, NULL)) {
        boat.pos = to_absolute(centre);
        boat.headx = hs[k][0];
        boat.heady = hs[k][1];
        placed = true;
      }
    }
    if (!placed && !berth_near(centre, SUBMAP_SIZE * 3)) {
      add_msg("No room for the boat there.");
    }
    player->pos = to_local(boat.pos);
    deck_uv = Point(0, 0);
  } else {
    Tripoint best = centre;
    int bd = 9999;
    for (int x = 1; x < MAP_SIZE * SUBMAP_SIZE - 1; x++) {
      for (int y = 1; y < MAP_SIZE * SUBMAP_SIZE - 1; y++) {
        Tripoint p(x, y, 0);
        if (map->has_flag(TF_WATER, p) || map->move_cost(x, y, 0) <= 0 ||
            entities.entity_at(p)) continue;
        int d = rl_dist(p, centre);
        if (d < bd) { bd = d; best = p; }
      }
    }
    player->pos = best;
  }
  last_sea_tile = player_world_tile();
  reveal_chart(player_world_tile(), 2, true);
}
