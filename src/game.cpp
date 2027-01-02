#include "game.h"
#include "settings.h"
#include "crashlog.h"
bool farm_terrain(const std::string &ter);   // farming.cpp
bool trap_terrain(const std::string &ter);   // traps.cpp
#include <algorithm>
#include <chrono>
#include "starts.h"
#include "worldgen_ui.h"
#include "catacurse.h"
#include "navdraw.h"
#include "worldgen_ui.h"
#include "window.h"
#include "stringfunc.h"
#include "map.h"
#include "rng.h"
#include "pathfind.h"
#include "files.h"      // For CUSS_DIR
#include "help.h"
#include <stdarg.h>
#include <math.h>
#include <sstream>

std::vector<std::string> get_pickup_strings(std::vector<Item> *items,
                                            std::vector<bool> *picking_up);
std::string pickup_string(Item *item, char letter, bool picking_up);

Game::Game()
{
  map       = NULL;
  worldmap  = NULL;
  w_map     = NULL;
  w_hud     = NULL;
  player    = NULL;
  aboard    = false;
  world_season = -1;
  live_events = 0;
  crime_grave = false;
  crime_lock = false;
  crime_pry = false;
  crime_dig = false;
  last_throw_turn = -1;
  crime_colours = false;
  at_helm = false;
  steer_hx = steer_hy = 0;
  next_photo = 1;
  face_dx = 0;
  face_dy = -1;
  throttle = 0;
  boat_way = boat_way_prev = 0;
  boat_progress = 0;
  last_rough = 0;
  heard_shot_turn = -100;
  aiming_gun = false;
  aim_mode = 1;
  sea_reach_from = Point(-1, -1);
  sea_reach_worth = -1;
  quest_mark_uid = -1;
  heard_shot_dir = -1;
  fog_left  = 0;
  weather = WEATHER_CLEAR;
  ship_spawn_wait = 0;
  next_ship_id = 1;
  loot_into_ship = -1;
  crime_by_fire = false;
  hit_armor_divisor = 10;
  on_ship = -1;
  resume_turn = false;
  wait_clear = false;
  paused_left = 0;
  grab_uid = -1;
  swim_breath = 80;
  weather_until = 0;
  weather_next = weather_since = -1;
  body_band = 0;
  for (int i = 0; i < HP_PART_MAX; i++) {
    body_heat[i] = body_wet[i] = body_clock[i] = 0;
  }
  shot_ms = 0;
  lapse.on = lapse.skip = false;
  lapse.done = lapse.total = 0;
  lapse.show_ms = 0;
  msg_serial = aboard_hp = 0;
  view_x0 = view_y0 = view_ox = view_oy = 0;
  last_goal_tile = Point(-1, -1);
  last_sea_spawn = -1;
  next_cargo_serial = 1;
  player_acting = false;
  trap_busy = false;
  trap_alarm = false;
  tile_cursor_on = false;
  cash      = 0;
  last_port = -1;
  autosave_day = autosave_port = -1;
  nav_target = -1;
  mm_on = false;
  mm_x = mm_y = mm_w = mm_h = 0;
  sea_calm = 0;
  storm_left = 0;
  wind_dx = 1;
  wind_dy = 0;
  raider_faction = patrol_faction = -1;
  last_target = -1;
  new_messages = 0;
  next_item_uid = 0;
  next_furniture_uid = 0;
  temp_light_level = 0;
  game_over = false;
}

Game::~Game()
{
  if (map) {
    delete map;
  }
  if (worldmap) {
    delete worldmap;
  }
  if (w_map) {
    delete w_map;
  }
}
  
bool Game::setup_ui()
{
  if (!i_hud.load_from_file(CUSS_DIR + "/i_hud.cuss")) {
    return false;
  }
  int xdim, ydim;
  get_screen_dims(xdim, ydim);
// Snakeskin: the HUD keeps its 55 columns on the right and the map takes
// everything else (FONTDATA can make the terminal bigger than 80x25).
  int hud_w = 55;
  int win_size = xdim - hud_w;
  w_map = new Window(0, 0, win_size, ydim);
  w_hud = new Window(win_size, 0, hud_w, ydim);
  TILES_MODE = tiles_ready() ? TILES_MODE : tiles_init();   // ChestHole tiles if gfx/ is there (loaded once; a later run keeps your tiles toggle)
// Attempt to resize the messages box to be as tall as the window allows
  cuss::element* messages = i_hud.select("text_messages");
  if (!messages) {
    debugmsg("Couldn't find element text_messages in i_hud");
    return false;
  }
  messages->sizey = ydim - messages->posy;

// Populate Worldmap_names with all the Worldmaps in SAVE_DIR/worlds
  worldmap_names = files_in(SAVE_DIR + "/worlds", ".map");
// Strip the ".map" from each Worldmap name
  for (int i = 0; i < worldmap_names.size(); i++) {
    size_t suffix = worldmap_names[i].find(".map");
    if (suffix != std::string::npos) {
      worldmap_names[i] = worldmap_names[i].substr(0, suffix);
    }
  }
  return true;
}

// Snakeskin: the first lines of a new game, written for the start you chose
void Game::opening_lines()
{
  History &h = worldmap->history;
  if (home_settlement >= 0 && home_settlement < h.settlements.size() &&
      home_faction < 0) {                 // a castaway, by a ruin
    Hist_settlement &r = h.settlements[home_settlement];
    std::string isl = (r.island >= 0 && r.island < h.islands.size()) ?
                      h.islands[r.island].name : std::string("an island");
    add_msg("<c=yellow>You wake on the sand of %s. Wreckage is strewn along the tide "
            "line. Inland stand the ruins of %s, empty.<c=/>", isl.c_str(), r.name.c_str());
    int hb = castaway_harbor();
    if (hb >= 0) {
      add_msg("<c=yellow>Before the storm took the boat you saw the lights of %s, away "
              "to the %s.<c=/>", h.settlements[hb].name.c_str(),
              direction_to(r.pos, h.settlements[hb].pos).c_str());
    }
    return;
  }
  if (home_settlement < 0 || home_settlement >= h.settlements.size() ||
      home_faction < 0 || home_faction >= h.factions.size()) {
    add_msg("<c=yellow>You wash up on a strange shore with nothing but the clothes on your back.<c=/>");
    return;
  }
  std::string place = h.settlements[home_settlement].name;
  std::string fac = h.factions[home_faction].name;
  std::string Fac = fac;                      // starting a sentence
  if (!Fac.empty()) Fac[0] = toupper(Fac[0]);
  int nroles = 0;
  const Start_role* roles = start_roles(home_kind(), nroles);
  std::string role = (home_role >= 0 && home_role < nroles) ? roles[home_role].name : "hand";
  for (int i = 0; i < role.size(); i++) role[i] = tolower(role[i]);
  std::string a_role = (std::string("aeiou").find(role[0]) != std::string::npos ? "an " : "a ") + role;
  std::string line;
  switch (home_kind()) {
// Snakeskin: you're new here - which is why you don't know the island or
// anyone on it yet
    case FACTION_SETTLERS:
      line = "Dawn over " + place + ". You came ashore three days ago, taken on as " +
             a_role + " by " + fac + ". You don't know the island, or a soul on it.";
      break;
    case FACTION_MILITARY:
      line = "Reveille at " + place + ". " + Fac + " signed you on as " + a_role +
             " last week; the garrison needs hands more than mouths, and nobody here "
             "knows your name yet.";
      break;
    case FACTION_FAITH:
      line = "Morning bells at " + place + ". " + Fac + " took you in as " + a_role +
             " when you washed up here a month ago; now they send you out among the "
             "islands.";
      break;
    case FACTION_TRADERS:
      line = "The counting-house at " + place + " opens early. You signed on with " +
             fac + " as " + a_role + " two days ago, and there's always cargo that needs "
             "carrying.";
      break;
    case FACTION_MEDICS:
      line = "The clinic at " + place + " is quiet for once. " + Fac + " sent for " +
             a_role + " and you came; you've barely seen past the clinic door.";
      break;
    case FACTION_MACHINISTS:
      line = "The shift bell goes at " + place + " and the hammers start. " + Fac + " gave you a "
             "bunk and a bench as " + a_role + " last week. You still can't tell the foreman "
             "from the fitters under the soot.";
      break;
    case FACTION_NOMADS:
      line = "Your skiff rides at anchor off " + place + ". You fell in with " + fac +
             " last season. They never stay anywhere long, and neither does " + a_role + ".";
      break;
    case FACTION_BANDITS:
      line = "The skiff is fuelled and the rifle loaded. " + Fac + " took you on at " +
             place + " as their newest " + role + ", and they expect you to come back "
             "with something.";
      break;
    default:
      line = "You start out from " + place + ", " + a_role + " of " + fac + ".";
  }
  add_msg("<c=yellow>%s<c=/>", line.c_str());
  if (!boat.exists) {
    add_msg("<c=yellow>Without a boat you're going nowhere. Someone in %s may have work.<c=/>",
            place.c_str());
  }
}

bool Game::setup_new_game(const std::string &world)
{
// Snakeskin: nothing carries over from an earlier game in this session
  chart.clear();
  known_harbors.clear();
  factions_met.clear();
  sea_notes.clear();
  waters_now = -2;
  waters_told = -1;
  waters_told_turn = 0;
  tile_memory.clear();
  survey.clear();
  survey_hash.clear();
  survey_again.clear();
  sighted.clear();
  sighted_range = -1;
  town_ready.clear();
  town_lit.clear();
  town_felled.clear();
  town_built.clear();
  town_sites.clear();
  saplings.clear();
  doors_left.clear();
  lights_known.clear();
  town_light.clear();
  lamps_on.clear();
  light_x = light_made = -99999;
  fished.clear();
  routines.clear();
  places_in_town.clear();
  town_deaths.clear();
  survey_at = Point(-1, -1);
  people_known.clear();
  quests.clear();
  quest_taken_day.clear();
  ports_visited.clear();
  ruins_searched.clear();
  worldmap = new Worldmap;
  World_carry carry;
  bool from_save = !world.empty() && save_exists(world);
  bool from_kept = !from_save && !world.empty() &&
                   std::find(worldmap_names.begin(), worldmap_names.end(), world) !=
                   worldmap_names.end();
  if (from_save || from_kept) {
// Snakeskin: a new character in an old voyage's world takes it as it was left
// (read_world_carry: map, history, sectors, graves, live history...); a kept
// world loads from its file
    if (from_save) {
      if (!read_world_carry(world, worldmap, carry)) {
        popup("The save for %s won't load.", world.c_str());
        delete worldmap;
        worldmap = NULL;
        return false;
      }
      START_CHOICE.season = int(carry.time.get_season());   // the world's own season
    } else {
      std::string world_file = SAVE_DIR + "/worlds/" + world + ".map";
      if (!worldmap->load_from_file(world_file)) {
        popup("Couldn't load the world %s.", world.c_str());
        delete worldmap;
        worldmap = NULL;
        return false;
      }
    }
    if (!start_picker(worldmap, from_save)) {
      delete worldmap;
      worldmap = NULL;
      return false;
    }
// The save gets a name of its own ("Cantoral (Joss Hale)"), so it has its own
// save and sector folder and the earlier game there is safe; the world keeps
// its own name (`title`: shown in play, seeds the caves)
    {
      std::string seed = worldmap->seed_name();
      std::string who = START_CHOICE.name;
      worldmap->set_name(save_name_for(worldmap, who, worldmap_names));
      if (worldmap->title.empty()) worldmap->title = seed;
      SUBMAP_POOL.reset();
      if (from_save && !copy_world_sectors(world, worldmap->get_name())) {
        popup("Couldn't copy the world's map from %s.", world.c_str());
      }
    }
  } else if (!worldgen_screen(worldmap)) {  // the player backed out (or chose no start)
    delete worldmap;
    worldmap = NULL;
    return false;
  } else {
/* Snakeskin: map sectors are cached on disk in SAVE_DIR/<world name>/.  A
 * world made here has no name, so every such world used to share SAVE_DIR
 * itself - and you'd sail through an earlier world's terrain while the
 * minimap showed this one.  Give it a scratch folder and wipe it (and any
 * stale sectors left in SAVE_DIR) before play starts.
 */
// Every new world gets its own name (and so its own sector folder and save):
// the player's (settings screen), or a random one
    std::string wname = worldmap->get_name(), problem;   // set if renamed at worldgen
    if (!wname.empty()) problem = world_name_problem(wname);
    while (wname.empty() || !problem.empty()) {
// None given on the settings screen: a random one, always the same for a seed
// (the caves are laid out from the name)
      if (wname.empty() || !world_name_popup(wname, problem)) {
        worldmap->seed_dice(7);
        for (int tries = 0; tries < 50; tries++) {
          worldmap->randomize_name();
          if (world_name_problem(worldmap->get_name()).empty()) break;
        }
        worldmap->free_dice();
        break;
      }
      while (!wname.empty() && wname[wname.size() - 1] == ' ') wname.erase(wname.size() - 1);
      problem = world_name_problem(wname);
      if (problem.empty()) {
        worldmap->set_name(wname);
        break;
      }
    }
    SUBMAP_POOL.reset();   // nothing from an earlier game in this session
    std::string dirs[2] = { SAVE_DIR, SAVE_DIR + "/" + worldmap->get_name() };
    for (int d = 0; d < 2; d++) {
      std::vector<std::string> files = files_in(dirs[d], "map.");
      for (int i = 0; i < files.size(); i++) {
        if (files[i].compare(0, 4, "map.") == 0) {
          remove_file(dirs[d] + "/" + files[i]);
        }
      }
    }
  }

// Need to set time BEFORE creating a new character - because creating a new
// character uses time to set mission deadlines!
// Snakeskin: the game starts in the world's present day, which moves on if
// the player let history run longer at worldgen.
  int start_year = STARTING_YEAR;
  if (!worldmap->history.events.empty()) {
    start_year = worldmap->history.present_year;
  }
  TIME_BASE_YEAR = start_year;
  time = Time(0, 0, 8, 1, Season(std::max(0, std::min(3, START_CHOICE.season))),
              start_year);
  world_season = -1;
  live_events = worldmap->history.events.size();
  if (carry.ok) {
// The old voyage's world: its clock runs on (the next 8 AM, or the next start
// of the season you picked - the seasons between are caught up as world
// turns), and what the world kept of what was done in it
    TIME_BASE_YEAR = carry.base_year;
    Time t = carry.time;
    int secs = ((8 - t.get_hour() + 24) % 24) * 3600 - t.get_minute() * 60 - t.get_second();
    if (secs < 0) secs += 86400;
    t += secs / SECONDS_IN_TURN;
    int want = std::max(0, std::min(3, START_CHOICE.season));
    if (int(t.get_season()) != want) {
      Time s(0, 0, 8, 1, Season(want), t.get_year());
      if (s <= t) s = Time(0, 0, 8, 1, Season(want), t.get_year() + 1);
      t = s;
    }
    time = t;
    next_item_uid = std::max(next_item_uid, carry.item_uid);
    next_furniture_uid = std::max(next_furniture_uid, carry.furniture_uid);
    worldmap->history.threat_relief = carry.threat_relief;
    worldmap->history.cleansed = carry.cleansed;
    ruins_searched = carry.searched;
    plants_picked = carry.picked;
    grave_names = carry.grave_names;
    grave_buried = carry.grave_buried;
    world_season = carry.world_season;
    if (carry.live_events >= 0) {
      live_events = std::min(carry.live_events, (int)worldmap->history.events.size());
    }
    SUBMAP_POOL.stale = carry.stale;
  }
  map = new Map;
  player = new Player;
  player->prep_new_character();
// Snakeskin: no character screens - your name, and the role you picked in
// your faction, set you up (starts.cpp)
  History &hist = worldmap->history;
  home_settlement = START_CHOICE.settlement;
  if (home_settlement < 0 || home_settlement >= hist.settlements.size()) {
    home_settlement = worldmap->start_settlement;
  }
  bool castaway = (home_settlement >= 0 &&
                   hist.settlements[home_settlement].state != SETTLEMENT_ALIVE);
  home_faction = (home_settlement >= 0 && !castaway) ?
                 hist.settlements[home_settlement].faction : -1;
  home_role = START_CHOICE.role;
  story_chapter = 1;
  story_target = story_target2 = -1;
  player->name = START_CHOICE.name.empty() ? hist.random_person_name(player->male) :
                                             START_CHOICE.name;
  player->male = START_CHOICE.male;
  if (!START_CHOICE.looks.set) START_CHOICE.looks.randomize(player->male);
  player->looks = START_CHOICE.looks;
  {
    int nroles = 0;
    const Start_role* roles = start_roles(home_kind(), nroles);
    if (home_role < 0 || home_role >= nroles) home_role = 0;
    player->apply_role(roles[home_role]);
  }
// entities[0] should always be the player!
  entities.add_entity(player);
// Snakeskin: start at your settlement's harbor
  Point start(-1, -1);
  bool at_port = false;
  if (castaway) {                        // the beach nearest the ruin
    Point r = hist.settlements[home_settlement].pos;
    std::vector<Point> pts = worldmap->get_island_points(worldmap->get_island_id(r.x, r.y));
    int best = 9999;
    for (int i = 0; i < pts.size(); i++) {
      Worldmap_tile* t = worldmap->get_tile(pts[i].x, pts[i].y);
      if (!t || !t->terrain || t->terrain->name != "beach" ||
          worldmap->footprint_settlement(pts[i].x, pts[i].y) != -1) continue;
      int d = rl_dist(pts[i], r);
      if (d < best) { best = d; start = pts[i]; }
    }
    if (start.x == -1) start = r;
  } else if (home_settlement >= 0) {
    start = hist.settlements[home_settlement].pos;
    at_port = true;
  }
  if (start.x == -1) {
// The second argument of 0 means "on the main island"
    start = worldmap->random_tile_with_terrain("beach", 0);
    if (start.x == -1) {  // Home island has no beach?  Use any beach.
      start = worldmap->random_tile_with_terrain("beach");
    }
// Set the starting point to a shipwreck beach!
    worldmap->set_terrain(start.x, start.y, "beach_shipwreck");
  }
// The economy
  boat = Boat();
  cash = TESTING_MODE ? 5000 : 40;   // --test: money for trying the shipyard
  contracts.clear();
  boards.clear();
  markets.clear();
  shops.clear();
  standing.assign(hist.factions.size(), 0);
  grudge.clear();
  last_port = -1;
  nav_target = -1;
  wake.clear();
  storm_left = 0;
  sea_calm = 0;
// Prep our Submap_pool.
/*
  if (TESTING_MODE) {
    debugmsg("Starting at %s.", start.str().c_str());
  }
*/
  SUBMAP_POOL.load_area_centered_on(start.x, start.y);
// And then generate our map, centered on the start tile.
  map->generate(worldmap, start.x - MAP_SIZE / 2, start.y - MAP_SIZE / 2, 0);
  player->pos = Tripoint(SUBMAP_SIZE * (MAP_SIZE / 2) + 12,
                         SUBMAP_SIZE * (MAP_SIZE / 2) + 12, 0);
// Snakeskin: you start ashore with no boat - earn one from the islanders.
  aboard = false;
  boat = Boat();
  boat.exists = false;
  {
    Tripoint best = player->pos;
    int best_d = 9999;
    for (int x = 1; x < MAP_SIZE * SUBMAP_SIZE - 1; x++) {
      for (int y = 1; y < MAP_SIZE * SUBMAP_SIZE - 1; y++) {
        Tripoint p(x, y, 0);
        if (map->has_flag(TF_WATER, p) || map->move_cost(x, y, 0) <= 0 ||
            !map->has_flag(TF_FLOOR, p) || entities.entity_at(p)) continue;
        if (map->furniture_at(p)) continue;
        int d = rl_dist(p, player->pos);
        if (d < best_d) { best_d = d; best = p; }
      }
    }
    player->pos = best;
  }
// Snakeskin: an old voyage's world - its people, guards and dead stay where
// they were (the save keeps every living creature, as load_game restores them)
  for (int i = 0; i < carry.creatures.size(); i++) {
    World_carry::Creature &cr = carry.creatures[i];
    Monster_type* mt = MONSTER_TYPES.lookup_name(cr.type);
    Tripoint loc = to_local(cr.pos);
    if (!mt || entities.entity_at(loc) || rl_dist(loc, player->pos) < 2) continue;
    Monster* mon = new Monster(mt);
    mon->pos = loc;
    mon->current_hp = cr.hp;
    entities.add_entity(mon);
  }
  faction_start();        // money, standing, charts; nomads and bandits get a boat
  if (castaway) castaway_wreck();
  if (TESTING_MODE && (boat.exists || place_boat_near_player())) {   // --test: start aboard
    player->pos = to_local(boat.pos);
    aboard = true;
    at_helm = true;
    deck_uv = Point(0, 0);
  }
  opening_lines();         // where you are and who you are, from your start
/*
  if (TESTING_MODE) {
    debugmsg("Pool covers %s, map covers %s.",
             SUBMAP_POOL.get_range_text().c_str(),
             map->get_range_text().c_str());
  }
*/
  if (!at_port) {
    worldmap->set_terrain(start.x, start.y, "beach");
  }


  last_target = -1;
  new_messages = 0;
  game_over = false;
  return true;
}

bool Game::starting_menu()
{
  cuss::interface i_menu;
  Window w_menu;
  if (!i_menu.load_from_file(CUSS_DIR + "/i_starting_menu.cuss")) {
    return false;
  }

  std::string motd = slurp_file(DATA_DIR + "/motd.txt");

  i_menu.set_data("text_motd", motd);

  static const char* START_ITEMS[] = { "N: New Character", "L: Load Character",
                                       "W: Manage Worlds", "H: Help / Manual", "O: Settings",
                                       "Q: Quit" };
  static const char START_KEYS[] = { 'n', 'l', 'w', 'h', 'o', 'q' };
  int start_sel = 0;

  while (true) {
    {                         // Snakeskin: wipe whatever screen we came back from
      int xd, yd;
      get_screen_dims(xd, yd);
      Window blank(0, 0, xd, yd);
      blank.clear();
      blank.refresh();
    }
    i_menu.draw(&w_menu);
    w_menu.refresh();
    for (int i = 4; i < 6; i++) {   // Snakeskin: one more than the screen's file has, and Quit last
      Window more(2, 12 + i * 2, 18, 1);
      more.clear();
      more.putstr_raw(0, 0, c_cyan, c_black, std::string(1, START_ITEMS[i][0]));
      more.putstr_raw(1, 0, c_ltgray, c_black, START_ITEMS[i] + 1);
      more.refresh();
    }
    {                         // Snakeskin: the highlighted choice (up/down, Enter)
      Window bar(1, 12 + start_sel * 2, 20, 1);
      bar.putstr_raw(0, 0, c_black, c_ltgray, std::string(" ") + START_ITEMS[start_sel] +
                     std::string(19 - strlen(START_ITEMS[start_sel]), ' '));
      bar.refresh();
    }
    long ch = input();
    if (ch == KEY_UP || ch == 'k' || ch == '8') {
      start_sel = (start_sel + 5) % 6;
      continue;
    }
    if (ch == KEY_DOWN || ch == 'j' || ch == '2' || ch == '\t') {
      start_sel = (start_sel + 1) % 6;
      continue;
    }
    if (ch == '\n' || ch == '\r') {
      ch = START_KEYS[start_sel];
    }

    if (ch == 'n' || ch == 'N') {
      if (setup_new_game("")) {             // always a fresh world
        return true;
      }

    } else if (ch == 'l' || ch == 'L' || ch == 'w' || ch == 'W') {
// Snakeskin: load a saved game, or start a new one in a world - one screen
      std::string new_world;
      int r = worlds_menu(new_world, ch == 'l' || ch == 'L');
      if (r == 1 || (r == 2 && setup_new_game(new_world))) {
        return true;
      }

    } else if (ch == 'h' || ch == 'H') {
      help_screen();

    } else if (ch == 'o' || ch == 'O') {
      settings_screen();

    } else if (ch == 'q' || ch == 'Q') {
      return false;
    }

  }
  return false; // Should never be reached
}



// Snakeskin: however many guns go off before you can act again, showing the
// shots holds the game up no longer than this (milliseconds)
const double SHOT_MS_A_TURN = 450;

// Snakeskin: the game saves itself when the player asked it to (settings): on
// putting in at another harbor, or once a day.  Not in the middle of a funeral:
// a save sets the body down.
void Game::autosave()
{
  int mode = SETTINGS.opt[OPT_AUTOSAVE];
  int day = time.get_turn() / DAYS(1), port = port_here();
  if (autosave_day < 0) {                // just begun or loaded
    autosave_day = day;
    autosave_port = port;
  }
  bool due = mode == AUTOSAVE_HARBOR ? port != -1 && port != autosave_port :
             mode == AUTOSAVE_DAY && day != autosave_day;
  if (!due) {
    if (mode != AUTOSAVE_DAY) autosave_day = day;
    if (mode != AUTOSAVE_HARBOR && port != -1) autosave_port = port;
    return;
  }
  if (!burials.empty()) return;
  autosave_day = day;
  if (port != -1) autosave_port = port;
  Window bar(std::max(0, (w_map->sizex() - 11) / 2), w_map->sizey() - 1, 11, 1);
  bar.putstr_n(0, 0, c_yellow, c_black, 11, " Saving... ");
  bar.refresh();
  present_screen();
  bool ok = save_game();
  script_note(std::string("autosave ") + (ok ? "done" : "failed"));
  draw_all();
}

bool Game::main_loop()
{
// Sanity check
  if (!w_map || !w_hud || !player || !worldmap || !map) {
    return false;
  }
  crashlog_beat();
  if (game_over) {
    return false;
  }
  note_state();
// Reset all temp values.
  reset_temp_values();
  boat_part_light();      // Snakeskin: a deck lantern at night
// Process active items; these may set temp values!  (Not again on a turn a load resumes)
  if (!resume_turn) process_active_items();
/* TODO:  It's be nice to move all of this to Player::take_turn().  Then we
 *        won't have to special case it - it'd just be another entity taking
 *        their turn!
 */
// Snakeskin: a save is made mid-turn; loading it carries on with that turn
// rather than starting it again (fresh action points, hunger, healing, timers)
  if (resume_turn) {
    resume_turn = false;
  } else {
// Give the player their action points
    player->gain_action_points();
// Set all values, incur hunger/thirst, etc.
    player->start_turn();
    player->natural_healing();
  }
  if (check_player_death()) {
    return false;
  }
// Snakeskin: the boat makes her way through the turn as time is spent
  boat_turn_start();
  int turn_ap = player->get_speed();
  while (player->action_points > 0) {
    int ap_before = player->action_points;
// Handle the player's activity (e.g. reloading, crafting, etc)
    handle_player_activity();
// Update the map in case we need to right now
    shift_if_needed();
// Print everything (update_hud() and map->draw())
    if (!player->has_activity()) {
      Perf_timer pt(PERF_DRAW);
      draw_all();
    }

// The player doesn't get to give input if they have an active activity.
    if (!player->activity.is_active()) {
      autosave();
      long ch = input();
      shot_ms = SHOT_MS_A_TURN;
// Fetch the action bound to whatever key we pressed...
      Interface_action act = KEYBINDINGS.bound_to_key(ch);
// ... and do that action.
      player_acting = true;
      do_action(act);
      player_acting = false;
      sync_cargo();
    }
    {
      Perf_timer pt(PERF_BOAT);
      int serial = msg_serial;
      boat_advance(ap_before - player->action_points, turn_ap);
      release_held_keys(serial, ALERT_BOAT);
    }
    if (check_player_death()) {
      return false;
    }
  }
  if (check_player_death()) {
    return false;
  }
// Map processes fields after the player
  {
    Perf_timer pt(PERF_FIELDS);
    map->process_fields();
    fire_heat_tick();          // hearth.cpp: a blaze's heat reaches the people near it
  }
// Shift the map - it's likely that the player moved or something
  shift_if_needed();
// Now all other entities get their turn
  {
    Perf_timer pt(PERF_MONSTERS);
    move_entities();
  }
// Maybe a monster killed us
  if (game_over || check_player_death()) {
    return false; // This terminates the game
  }
// Snakeskin: deadlines, harbor arrivals, weather and things at sea
  { Perf_timer pt(PERF_CONTRACTS); check_contracts(); season_tick(); check_dead_towns(); burials_tick(); dig_marks_tick(); farm_tick(); food_tick(); trap_tick(); town_tick(); light_towns(); }
  int serial = msg_serial;
  { Perf_timer pt(PERF_SEA); sea_update(); }
  release_held_keys(serial, ALERT_SEA);
  serial = msg_serial;
  { Perf_timer pt(PERF_SHIPS); ships_tick(); }      // Snakeskin: ships about their business
  release_held_keys(serial, ALERT_SHIP);
  {
    Perf_timer pt(PERF_CLIMATE);
    serial = msg_serial;
    weather_tick();       // Snakeskin: the weather, and the cold or heat on you
    release_held_keys(serial, ALERT_WEATHER);
    serial = msg_serial;
    body_tick();
    swim_tick();
    release_held_keys(serial, ALERT_BODY);
  }
  boat_part_effects();    // Snakeskin: nets, stills
  sync_cargo();
  if (check_player_death()) {
    return false;
  }
// Advance the turn
  time.increment();
  time_lapse();
  return true;    // This keeps the game going
}

// Snakeskin: holding . or a movement key at sea (or swimming) stops repeating
// when something happens - a message since serial, a wound, or an enemy newly
// in sight - so you don't carry on through it.  Which of them do is up to the
// player (settings.cpp); an enemy that stops you is named in the log.
void Game::release_held_keys(int serial, int alert)
{
  int hp = 0;
  for (int i = 0; i < HP_PART_MAX; i++) hp += player->current_hp[i];
  if (!aboard && !swimming()) {
    hostile_seen.clear();
    aboard_hp = hp;
    return;
  }
  const char* why = NULL;
  if (msg_serial != serial && SETTINGS.stops[alert]) why = "a message";
  if (hp < aboard_hp && SETTINGS.stops[ALERT_WOUND]) why = "a wound";
  aboard_hp = hp;
// Those seen before don't count again until they're well away or gone
  std::set<int> now;
  Entity* nearest = NULL;
  int many = 0;
  bool near_ship = false, near_land = false;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e == player || !e->is_monster() || e->dead || rl_dist(e->pos, player->pos) > 60 ||
        !static_cast<Monster*>(e)->is_enemy(player)) continue;
    if (hostile_seen.count(e->uid)) {
      now.insert(e->uid);
    } else if (player->can_sense(e)) {
      now.insert(e->uid);
      bool ship = ship_covering(e->pos) != -1;
      bool land = !ship && !map->has_flag(TF_WATER, e->pos);
      if (!SETTINGS.stops[land ? ALERT_ENEMY_SHORE : ALERT_ENEMY_SEA]) continue;
      why = "an enemy in sight";
      many++;
      if (!nearest || rl_dist(e->pos, player->pos) < rl_dist(nearest->pos, player->pos)) {
        nearest = e;
        near_ship = ship;
        near_land = land;
      }
    }
  }
  hostile_seen.swap(now);
  if (nearest) {
    Direction_full dir = get_general_direction(player->pos, nearest->pos);
    std::string who = static_cast<Monster*>(nearest)->get_name_indefinite();
    std::string where = near_ship ? "aboard a ship" : near_land ? "on the shore" : "in the water";
    if (dir != DIRFULL_NULL) where += " to the " + Direction_name(dir);
    if (many == 1) add_msg("<c=yellow>You spot %s %s.<c=/>", who.c_str(), where.c_str());
    else add_msg("<c=yellow>You spot %d enemies, the nearest %s %s.<c=/>", many, who.c_str(), where.c_str());
  }
  if (why) unhold_keys(why);
}

void script_lapse_frame();     // testmode.cpp

// Snakeskin: anything that takes a while (waiting, sleeping, building, reading)
// is shown as sped-up time - the clock, the light and everyone about you - in
// a few seconds, rather than in a blink.  The turns themselves are the same.
// Any key skips to the end; Esc breaks off.  Called at the end of each turn.
void Game::time_lapse()
{
  typedef std::chrono::steady_clock clk;
  Player_activity &act = player->activity;
  bool busy = act.is_active();
  int ap = (busy ? act.duration : 0) + std::max(0, -player->action_points);
  int left = ap / std::max(1, player->get_speed());
  if (left <= 0) {
    lapse.on = false;
    return;
  }
  clk::time_point now = clk::now();
  if (!lapse.on) {
    if (left < MINUTES(1)) return;
    lapse.on = true;
    lapse.skip = SETTINGS.opt[OPT_LAPSE] == LAPSE_OFF;
    lapse.done = 0;
    lapse.total = left;
    lapse.show_ms = std::min(6000.0, 500 + 1500 * std::log10(left / 10.0));
    if (SETTINGS.opt[OPT_LAPSE] == LAPSE_SLOW) lapse.show_ms *= 2;
    if (SETTINGS.opt[OPT_LAPSE] == LAPSE_QUICK) lapse.show_ms *= 0.35;
    lapse.start = now;
    lapse.drawn = now - std::chrono::seconds(1);
    if (!SCRIPT_MODE) unhold_keys("");     // the key that began it isn't a skip
  }
  lapse.done++;
  if (lapse.skip) return;
  if (SCRIPT_MODE && lapse.done % std::max(1, lapse.total / 6)) return;   // six frames
  bool can_stop = busy && act.type != PLAYER_ACTIVITY_RELOAD && act.type != PLAYER_ACTIVITY_READ;
  while (true) {
    double due = lapse.show_ms * lapse.done / std::max(lapse.total, lapse.done + left);
    now = clk::now();
    double ahead = due - std::chrono::duration<double, std::milli>(now - lapse.start).count();
    double shown = std::chrono::duration<double, std::milli>(now - lapse.drawn).count();
    if (SCRIPT_MODE || shown >= (ahead > 0 ? 33 : 100)) {
      Perf_timer pt(PERF_DRAW);
      draw_all();
      std::string what = !busy ? "Busy" : act.type == PLAYER_ACTIVITY_WORK ? capitalize(work.what) :
                         capitalize(get_activity_participle(act.type));
      std::string clock = time.get_text();
      clock = clock.substr(clock.rfind(',') + 1);
      std::string line = " " + what + " " + clock + "   any key: skip" +
                         (can_stop ? "   Esc: stop " : " ");
      int w = std::min((int)line.size(), w_map->sizex());
      Window bar(std::max(0, (w_map->sizex() - w) / 2), w_map->sizey() - 1, w, 1);
      bar.putstr_n(0, 0, c_yellow, c_black, w, "%s", line.c_str());
      bar.refresh();
      present_screen();
      if (SCRIPT_MODE) {
        script_note("lapse:" + line + std::to_string(lapse.done) + "/" + std::to_string(lapse.total));
        script_lapse_frame();
        return;
      }
      lapse.drawn = now;
    }
    int ch = poll_key();
    if (ch == KEY_ESC && can_stop) {
      add_msg("You stop %s.", act.type == PLAYER_ACTIVITY_WORK ? work.what.c_str() :
                              get_activity_participle(act.type).c_str());
      act = Player_activity();
      lapse.on = false;
      return;
    }
    if (ch != ERR) {
      lapse.skip = true;
      return;
    }
    if (ahead < 12) return;                // turns are quicker than a sleep can be timed
    pause_ms(std::min(15, (int)ahead));
  }
}

double PERF_TOTAL[PERF_MAX] = { 0 }, PERF_WORST[PERF_MAX] = { 0 };
long PERF_COUNT[PERF_MAX] = { 0 };

namespace {
long long perf_now_us()
{
  return std::chrono::duration_cast<std::chrono::microseconds>(
           std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

Perf_timer::Perf_timer(int p) : phase(p), start(perf_now_us()) {}
Perf_timer::~Perf_timer()
{
  double ms = (perf_now_us() - start) / 1000.0;
  PERF_TOTAL[phase] += ms;
  PERF_COUNT[phase]++;
  if (ms > PERF_WORST[phase]) PERF_WORST[phase] = ms;
}

std::string perf_phase_name(int p)
{
  const char* n[PERF_MAX] = { "draw", "fields", "monsters", "sea", "ships", "climate",
                              "contracts", "boat", "  hud", "  tiles", "map shift",
                              "    minimap", "    in sight", "    messages",
                              "  victims", "  paths", "  acts", "shots",
                              "  sectors out", "  sectors in" };
  return (p >= 0 && p < PERF_MAX) ? n[p] : "?";
}

void Game::reset_temp_values()
{
  temp_light_level = 0;
}

void Game::do_action(Interface_action act)
{
  switch (act) {
    case IACTION_MOVE_N:  player_move( 0, -1);  break;
    case IACTION_MOVE_S:  player_move( 0,  1);  break;
    case IACTION_MOVE_W:  player_move(-1,  0);  break;
    case IACTION_MOVE_E:  player_move( 1,  0);  break;
    case IACTION_MOVE_NW: player_move(-1, -1);  break;
    case IACTION_MOVE_NE: player_move( 1, -1);  break;
    case IACTION_MOVE_SW: player_move(-1,  1);  break;
    case IACTION_MOVE_SE: player_move( 1,  1);  break;
    case IACTION_PAUSE:
// Snakeskin: under way, a wait is a quarter turn, so you see her make each tile
      if (aboard && throttle != 0) player->use_ap(25);
      else player->pause();
      break;

    case IACTION_MOVE_UP:
// Snakeskin: only by stairs (Cataclysm II's debug line let you climb into
// thin air, then the fall below the loaded levels never ended)
      if (!map->has_flag(TF_STAIRS_UP, player->pos)) {
        add_msg("You cannot go up here.");
      } else {
// Snakeskin: a hatch over the steps is pushed open from below
        Tile* above = map->get_tile(player->pos.x, player->pos.y, player->pos.z + 1);
        std::string an = above && above->terrain ? above->terrain->name : "";
        if (an == "closed hatch" || an == "barred hatch") {
          Terrain* open = TERRAIN.lookup_name("open hatch");
          if (open) above->set_terrain(open);
          add_msg(an == "barred hatch" ? "You lift the bar and push the hatch open." :
                                         "You push the hatch open.");
        }
        player_move_vertical(1);
      }
      break;

    case IACTION_MOVE_DOWN:
      if (!map->has_flag(TF_STAIRS_DOWN, player->pos)) {
        add_msg("You cannot go down here.");
      } else {
        player_move_vertical(-1);
      }
      break;

    case IACTION_PICK_UP:
// Make sure we're not sealed...
      if (map->has_flag(TF_SEALED, player->pos)) {
        add_msg("<c=dkgray>That %s is sealed; you cannot retrieve items \
there.<c=/>", map->get_name(player->pos).c_str());

      } else if (map->item_count(player->pos) == 0) {
        add_msg("No items here.");

      } else if (map->item_count(player->pos) == 1) {
// Only one item - no need for the interface
        std::vector<Item> *items = map->items_at(player->pos);
        std::map<int, std::pair<int, int> > had = carried_snapshot();
        if (player->add_item( (*items)[0] )) {
          items->clear();
          theft_check(had, player->pos);
        }
      } else {
        int before = map->item_count(player->pos);
        std::map<int, std::pair<int, int> > had = carried_snapshot();
        pickup_items(player->pos);
        if (map->item_count(player->pos) < before) {
          theft_check(had, player->pos);
        }
      }
      break;

    case IACTION_OPEN: {
      Point dir = pick_adjacent("Open where?", 0);
      if (dir.x != -2) {
        Tripoint open = player->pos + dir;
        if (map->apply_signal("open", open, player)) {
          player->use_ap(100);
        }
      }
    } break;

    case IACTION_CLOSE: {
// Snakeskin: on the steps under an open hatch, pull it shut and bar it
      {
        Tile* above = map->has_flag(TF_STAIRS_UP, player->pos) ?
                      map->get_tile(player->pos.x, player->pos.y, player->pos.z + 1) : NULL;
        if (above && above->terrain && above->terrain->name == "open hatch") {
          if (entities.entity_at(Tripoint(player->pos.x, player->pos.y, player->pos.z + 1))) {
            add_msg("Something's standing in the hatchway.");
          } else {
            Terrain* barred = TERRAIN.lookup_name("barred hatch");
            if (barred) above->set_terrain(barred);
            add_msg("You pull the hatch shut and bar it.");
            player->use_ap(100);
          }
          break;
        }
      }
      Point dir = pick_adjacent("Close where?", 1);
      if (dir.x != -2) {
        Tripoint close = player->pos + dir;
        Entity* ent = entities.entity_at(close);
        if (ent == player) {
          add_msg("Maybe you should move out of the doorway first.");
        } else if (ent) {
          add_msg("There's a %s in the way.", ent->get_name().c_str());
        } else if (map->furniture_at(close)) {
          add_msg("There's some furniture in the way.");
        } else if (map->apply_signal("close", close, player)) {
          player->use_ap(100);
        }
      }
    } break;

    case IACTION_SMASH: {
      Point dir = pick_adjacent("Smash where?", 2);
      if (dir.x != -2) {
        Tripoint sm = player->pos + dir;
        if (!map->is_smashable(sm)) {
          add_msg("Nothing to smash there.");
        } else {
          std::string was = map->get_name(sm);
// Snakeskin: your strength counts as well as your weapon (trees, boulders)
          Attack satt = player->std_attack();
          satt.adjust_with_stats(player->stats);
          map->smash(sm, satt.roll_damage());
          if (map->get_name(sm) != was) {
            add_msg("You smash the %s to pieces.", was.c_str());
          } else {
            add_msg("You smash the %s.", was.c_str());
          }
          player->use_ap(100);
// Snakeskin: hacking at a town's colours is an insult, not a broken pot
          crime_colours = (was == "faction banner" || was == "faction pennant" ||
                           was == "great flag" || was == "faction standard");
          property_crime(sm, GRUDGE_DAMAGE);
          crime_colours = false;
        }
      }
    } break;

    case IACTION_EXAMINE:
      look_around(true);
      break;

    case IACTION_INTERACT:
      interact_adjacent();
      break;

    case IACTION_LIST_AROUND:
      list_around();
      break;

    case IACTION_LOOK:
      look_around(false);
      break;

    case IACTION_TALK:
      if (swimming()) {
        hail_for_help();                     // swim.cpp: shout and wave
      } else {
        look_around(false, true);
      }
      break;

    case IACTION_CRAFT:
      crafting_menu();
      break;

    case IACTION_CONSTRUCT:
      construction_menu();
      break;

    case IACTION_BOAT_EDITOR:
      boat_editor(false);
      break;

    case IACTION_SLEEP:
      go_to_sleep();
      break;

    case IACTION_WAIT:
      wait_menu();
      break;

    case IACTION_HELM:
      toggle_helm();
      break;

    case IACTION_ZOOM_IN:
      change_zoom(1);
      break;

    case IACTION_ZOOM_OUT:
      change_zoom(-1);
      break;

    case IACTION_CYCLE_ZOOM:
      change_zoom(0);
      break;

    case IACTION_GRAB: {
      if (player->dragged.empty()) {
        Point dir = pick_adjacent("Grab what?", 4);
        Furniture* ff = (dir.x != -2) ? map->furniture_at(player->pos + dir) : NULL;
        if (ff && (ff->get_name() == "message bottle" || ff->get_name() == "floating crate" ||
                   ff->get_name() == "castaway raft")) {
          check_flotsam(player->pos + dir);      // Snakeskin: take it, don't drag it
          player->use_ap(100);
        } else if (dir.x != -2) {
          Tripoint target = player->pos + dir;
          player->dragged = map->grab_furniture(player->pos, target);
          if (player->dragged.empty()) {
            add_msg("Nothing to grab there.");
          } else {
            add_msg("You grab the %s.", player->get_dragged_name().c_str());
            if (TESTING_MODE) {
              for (int i = 0; i < player->dragged.size(); i++) {
                add_msg("%s", player->dragged[i].pos.str().c_str());
              }
            }
          }
        }
      } else {  // We're already dragging something; so let go!
        add_msg("You let go of the %s.", player->get_dragged_name().c_str());
        player->dragged.clear();
      }
    } break;

    case IACTION_INVENTORY: {
      Item it = player->inventory_single("Your things");
      Item_action act = it.show_info();

      switch (act) {

        case IACT_WIELD:
          add_msg( player->wield_item_message(it) );
          player->wield_item_uid(it.get_uid());
          break;

        case IACT_WEAR:
          add_msg( player->wear_item_message(it) );
          player->wear_item_uid(it.get_uid());
          break;

        case IACT_DROP:
          add_msg( player->drop_item_message(it) );
          player->remove_item_uid(it.get_uid(), 0);   // Snakeskin: the whole stack (it left one less, and dropped them all)
// TODO: Dropping may fail sometimes(?), so don't automatically add the item
          map->add_item(it, player->pos);
          break;

        case IACT_EAT:
          if (it.is_rotten() || (!it.contents.empty() && it.contents[0].is_rotten())) {
            if (!query_yn("It's rotten.  Eat it anyway?")) break;    // Snakeskin
          }
          add_msg( player->eat_item_message(it) );
          player->eat_item_uid(it.get_uid());
          break;

        case IACT_APPLY:
          if (it.get_name().compare(0, 9, "crate of ") == 0) {
            unpack_crate(it);     // Snakeskin: cargo crates (cargo.cpp)
            break;
          }
          if (it.get_name() == "hull patch") {
            use_hull_patch(it);   // Snakeskin: workshop.cpp
            break;
          }
          if (it.get_name().compare(0, 7, "tin of ") == 0) {
            use_paint(it);        // Snakeskin: workshop.cpp
            break;
          }
          if (it.get_type()->name == "diesel can") {
            use_diesel_can(it);   // fuel.cpp
            break;
          }
          add_msg( player->apply_item_message(it) );
          player->apply_item_uid(it.get_uid());
          break;

        case IACT_READ:
          add_msg( player->read_item_message(it) );
          player->read_item_uid(it.get_uid());
          break;

        case IACT_UNLOAD:
// TODO: Put unload code here
          break;

        case IACT_RELOAD:
          player->reload_prep(it.get_uid());
          break;

        case IACT_BUTCHER:
// TODO: Put butcher code here
          break;
      } // switch (act)

    } break;

    case IACTION_DROP: {
      std::vector<Item> dropped = player->drop_items();
      for (int i = 0; i < dropped.size(); i++) {
        yours_on_ground.insert(dropped[i].get_uid());
      }
      if (aboard && boat.exists) {            // Snakeskin: aboard, it goes in her lockers
        std::vector<Item> stowed;
        for (int i = 0; i < dropped.size(); i++) {
          bool crate = dropped[i].get_name().compare(0, 9, "crate of ") == 0;
          if (crate) {
            map->add_item(dropped[i], player->pos);
          } else if (stow_aboard(dropped[i], false)) {
            stowed.push_back(dropped[i]);
          } else {
            player->add_item(dropped[i]);
          }
        }
        if (!stowed.empty()) add_msg("You stow " + list_items(&stowed) + " aboard.");
        break;
      }
      std::stringstream message;
      message << "You drop " << list_items(&dropped);
      for (int i = 0; i < dropped.size(); i++) {
        map->add_item(dropped[i], player->pos);
      }
      add_msg( message.str() );
    } break;

    case IACTION_WIELD: {
      std::vector<Item> picked = player->inventory_ui(true, false, "Wield what?");
      if (!picked.empty()) wield_item(picked[0]);     // Esc: nothing changes
    } break;

    case IACTION_WEAR: {
      Item it = player->inventory_single("Wear what?");
      add_msg( player->wear_item_message(it) );
      player->wear_item_uid(it.get_uid());
    } break;

    case IACTION_TAKE_OFF: {
      Item it = player->inventory_single("Take off what?");
      add_msg( player->take_off_item_message(it) );
      player->take_off_item_uid(it.get_uid());
    } break;

    case IACTION_APPLY: {
      Item it = player->inventory_single("Use what?");
      if (it.is_real() && it.get_name() == "sewing kit") {
        mend_clothing();                     // workshop.cpp
        break;
      }
      if (it.is_real() && it.get_name() == "fishing rod") {
        go_fishing();
        break;
      }
      if (it.is_real() && it.get_name() == "splint") {
        apply_splint();
        break;
      }
      if (it.is_real() && it.get_name() == "permanent marker") {
        name_item();
        break;
      }
      if (it.is_real() && it.get_name() == "camera") {
        use_camera();                        // camera.cpp
        break;
      }
      if (it.is_real() && it.get_type()->name == WEATHER_RADIO) {   // the chart, weather and all
        prepare_chart();
        worldmap->chart_radio = worldmap->chart_sky = true;
        Point at = player_world_tile();
        worldmap->get_point(at.x, at.y);
        break;
      }
      if (it.is_real() && repair_tool_kind(it) >= 0) {   // screwdriver, whetstone, hammer
        repair_gear(repair_tool_kind(it));
        break;
      }
      Item_action act = it.default_action();

      switch (act) {
        case IACT_NULL:
          add_msg("Can't do anything with that item.");
          break;

        case IACT_WIELD:
          add_msg( player->wield_item_message(it) );
          player->wield_item_uid(it.get_uid());
          break;

        case IACT_WEAR:
          add_msg( player->wear_item_message(it) );
          player->wear_item_uid(it.get_uid());
          break;

        case IACT_EAT:
          if (it.is_rotten() || (!it.contents.empty() && it.contents[0].is_rotten())) {
            if (!query_yn("It's rotten.  Eat it anyway?")) break;    // Snakeskin
          }
          add_msg( player->eat_item_message(it) );
          player->eat_item_uid(it.get_uid());
          break;

        case IACT_APPLY:
          if (it.get_name().compare(0, 9, "crate of ") == 0) {
            unpack_crate(it);     // Snakeskin: cargo crates (cargo.cpp)
            break;
          }
          if (it.get_name() == "hull patch") {
            use_hull_patch(it);   // Snakeskin: workshop.cpp
            break;
          }
          if (it.get_name().compare(0, 7, "tin of ") == 0) {
            use_paint(it);        // Snakeskin: workshop.cpp
            break;
          }
          if (it.get_type()->name == "diesel can") {
            use_diesel_can(it);   // fuel.cpp
            break;
          }
// Need to redraw the map
          add_msg( player->apply_item_message(it) );
          player->apply_item_uid(it.get_uid());
          break;

        case IACT_READ:
          add_msg( player->read_item_message(it) );
          player->read_item_uid(it.get_uid());
          break;
      }
    } break;

    case IACTION_READ: {
      Item it = player->inventory_single("Read what?");
      add_msg( player->read_item_message(it) );
      player->read_item_uid(it.get_uid());
    } break;
      

    case IACTION_RELOAD: {
      Item it = player->inventory_single("Reload what?");
      player->reload_prep(it.get_uid());
    } break;

    case IACTION_RELOAD_EQUIPPED:
      player->reload_prep(player->weapon.get_uid());
      break;

    case IACTION_THROW: {
      Item it = player->inventory_single("Throw what?");
      if (!it.is_real()) {
        add_msg("Never mind.");
      } else {
        int x = player->pos.x, y = player->pos.y,
            range = it.get_thrown_attack(player).range;  // Snakeskin: was the wielded gun's range (0 bare-handed)
        Tripoint target = target_selector(x, y, range, true, true);
        if (target.x == -1) { // We canceled
          add_msg("Never mind.");
        } else {
// If we actually targeted an entity, set that to our last target.
          Entity* targeted_entity = entities.entity_at(target);
          if (targeted_entity) {
            last_target = targeted_entity->uid;
          }
          player->remove_item_uid(it.get_uid(), 1);
          Ranged_attack att = player->throw_item(it);
          player->action_points -= att.speed;   // Snakeskin: throwing was free
          last_throw_turn = time.get_turn();     // Snakeskin: a kill now counts for Throwing
          player->practice_skill(SKILL_THROWING, 1);
          launch_projectile(player, it, att, player->pos, target);
        }
      }
    } break;

    case IACTION_FIRE:
// Snakeskin: no gun in hand but one in the pack - draw it (a loaded one first)
      if (player->weapon.get_item_class() != ITEM_CLASS_LAUNCHER) {
        int pick = -1;
        for (int i = 0; i < player->inventory.size(); i++) {
          Item &it = player->inventory[i];
          if (it.get_item_class() != ITEM_CLASS_LAUNCHER) continue;
          bool loaded = it.charges > 0 && it.ammo;
          if (pick == -1 || (loaded && !(player->inventory[pick].charges > 0 &&
                                         player->inventory[pick].ammo))) {
            pick = i;
          }
        }
        if (pick == -1) {
          add_msg("You've no gun to fire.");
          break;
        }
        Item gun = player->inventory[pick];
        if (!msg_query_yn("Draw %s?", gun.get_name_definite().c_str())) break;
        if (wield_item(gun)) player->action_points -= 100;
        break;
      }
      if (player->can_fire_weapon()) {
        int x = player->pos.x, y = player->pos.y,
            range = player->weapon.get_fired_attack().range;
        aiming_gun = true;
        aim_mode = 1;
        Tripoint target = target_selector(x, y, range, true, true);
        aiming_gun = false;
        if (target.x == -1) { // We canceled
          add_msg("Never mind.");
// If we target ourself, confirm that we want to shoot ourselves...
        } else if (target != player->pos ||
                   msg_query_yn("Really target yourself?")) {
// If we actually targeted an entity, set that to our last target.
          Entity* targeted_entity = entities.entity_at(target);
          if (targeted_entity) {
            last_target = targeted_entity->uid;
          }
// And do the actual attack!  Snap shots are quicker and wilder, precise
// ones take twice as long and go much closer
          int base_ap = player->weapon.time_to_fire();
          if (target == player->pos) {
// Snakeskin: the barrel to your own head - no spread, no armour, no missing
            Ranged_attack att = player->fire_weapon();
            Damage_set d = att.roll_damage(RANGED_HIT_HEADSHOT);
            int dmg = std::max(150, d.get_damage(DAMAGE_PIERCE) + d.get_damage(DAMAGE_BASH));
            add_msg("<c=red>You put the muzzle to your head and pull the trigger.<c=/>");
            player->take_damage_no_armor(DAMAGE_PIERCE, dmg, "a gunshot to the head",
                                         BODY_PART_HEAD);
            break;
          }
          Ranged_attack att = player->fire_weapon();
          const float spread[3] = { 1.6f, 1.0f, 0.55f };
          const float time[3] = { 0.6f, 1.0f, 2.0f };
          int m = std::max(0, std::min(2, aim_mode));
          att.variance_mult *= spread[m];
          player->action_points -= (int)(base_ap * (time[m] - 1.0f));
          launch_projectile(player, player->weapon, att, player->pos, target);
        }
      }
      break;

    case IACTION_ADVANCE_FIRE_MODE:
      player->weapon.advance_fire_mode();
      add_msg( player->advance_fire_mode_message() );
      break;

    case IACTION_EAT: {
      Item it = player->inventory_single("Eat or drink what?");
      if (it.is_real() && (it.is_rotten() || (!it.contents.empty() && it.contents[0].is_rotten()))) {
        if (!query_yn("It's rotten.  Eat it anyway?")) break;    // Snakeskin
      }
      add_msg( player->eat_item_message(it) );
      player->eat_item_uid(it.get_uid());
    } break;

    case IACTION_MESSAGES_SCROLL_BACK:
      i_hud.add_data("text_messages", -1);
      break;

    case IACTION_MESSAGES_SCROLL_FORWARD:
      i_hud.add_data("text_messages",  1);
      break;

    case IACTION_PORT: {
      int p = port_here();
      if (p == -1) {
        add_msg("There's no harbor here.");
      } else {
        port_menu(p);
        erase();
      }
    } break;

    case IACTION_CONTRACTS:
      contracts_screen();
      erase();
      break;

    case IACTION_FIRE_BOAT:
      fire_boat_guns();
      break;

    case IACTION_TOGGLE_TILES:
      if (!tiles_ready()) {
        add_msg("No tileset loaded (gfx/ChestHole is missing).");
      } else {
        TILES_MODE = !TILES_MODE;
        erase();
      }
      break;

    case IACTION_NOTES:
      notes_screen();
      break;

    case IACTION_SETTINGS:
      settings_screen();
      break;

    case IACTION_LEGENDS:
      ensure_chart();
      legends_browser(worldmap, true);
      erase();             // wipe the legends screens; the game redraws itself
      break;

    case IACTION_VIEW_WORLDMAP: {
      Point p = map->get_center_point();
      prepare_chart();
      Point got = worldmap->get_point(worldmap->chart_boat.x,
                                      worldmap->chart_boat.y);
      (void)got;   // upstream's testing-mode teleport is gone (it broke the boat)
      (void)p;
      erase();     // wipe the chart; the game redraws itself
    }  break;

    case IACTION_CHAR_STATUS:
      player->status_interface();
      break;

    case IACTION_CHAR_SKILLS:
      player->skills_interface();
      break;

    case IACTION_DEBUG:
      if (!TESTING_MODE) {
        add_msg("<c=red>To access debug commands, run the program with the \
--test flag.");
      } else {
        debug_command();
      }
      break;

    case IACTION_SAVE:
      if (query_yn("Save and quit?")) {
        if (save_game()) {
          popup("Saved. Your world, %s, will be waiting.",
                worldmap->world_title().c_str());
          game_over = true;
          player->action_points = 0;
        }
      }
      break;

    case IACTION_QUIT:
      if (query_yn("Commit suicide?")) {
        game_over = true;
        player->action_points = 0;
      }
      break;
  }
}

void Game::move_entities()
{
  clean_up_dead_entities();
  entities.index_begin(MAP_SIZE * SUBMAP_SIZE, MAP_SIZE * SUBMAP_SIZE);
  //scent_map = map->get_dijkstra_map(player->pos, 15);
// First, give all entities action points
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end();
       it++) {
    if (!(*it)->is_player()) {
      (*it)->gain_action_points();
    }
  }
/* Loop through the entities, giving each one a single turn at a time.
 * Stop when we go through a loop without finding any entities that can
 * take a turn.
 */
  bool all_done = true;
  do {
    all_done = true;
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end();
         it++) {
      Entity* ent = *it;
      if (!ent->is_player() && ent->action_points > 0 && !ent->dead) {
        ent->take_turn();
        all_done = false;
      }
    }
  } while (!all_done);
  entities.index_end();

  clean_up_dead_entities(); // Just in case an entity killed itself

}

// Snakeskin: a kill teaches the weapon that made it - a gun its own skill, a
// blade or club its kind and Melee, bare hands Unarmed and Melee.  Bigger
// foes teach more.
// Snakeskin: set a broken arm or leg in a splint (it comes off when the bone
// has knit: Player::mend_limbs)
void Game::apply_splint()
{
  std::vector<int> broken;
  for (int i = HP_PART_TORSO + 1; i < HP_PART_MAX; i++) {
    if (player->current_hp[i] <= 0 && !player->splinted[i]) broken.push_back(i);
  }
  if (broken.empty()) {
    add_msg("None of your bones needs setting.");
    return;
  }
  int pick = broken[0];
  if (broken.size() > 1) {
    std::stringstream ss;
    ss << "Splint which?\n\n";
    for (int k = 0; k < broken.size(); k++) {
      ss << "  " << char('a' + k) << ") your " << no_caps(HP_part_name(HP_part(broken[k]))) << "\n";
    }
    long ch = popup_getkey("%s", ss.str().c_str());
    if (ch < 'a' || ch >= 'a' + (int)broken.size()) return;
    pick = broken[ch - 'a'];
  }
  use_amount("splint", 1);
  player->splinted[pick] = true;
  player->use_ap(600);
  player->practice_skill(SKILL_FIRST_AID, 6);
  add_msg("You set your %s and bind it in the splint.", no_caps(HP_part_name(HP_part(pick))).c_str());
}

void Game::kill_practice(Monster* mon)
{
  if (!mon || (mon->type && mon->type->name == "merchant lugger")) return;
  int pts = std::max(3, std::min(30, mon->max_hp / 6));
  if (mon->trap_kill) {                     // Snakeskin: caught in one of your traps
    player->practice_skill(SKILL_SURVIVAL, pts / 2);
    return;
  }
  if (last_throw_turn == time.get_turn()) {  // Snakeskin: brought down by something thrown
    player->practice_skill(SKILL_THROWING, pts);
    return;
  }
  Item &w = player->weapon;
  if (!w.is_real() || !w.get_type()) {
    player->practice_skill(SKILL_UNARMED, pts);
    player->practice_skill(SKILL_MELEE, pts / 2);
    return;
  }
  if (w.get_item_class() == ITEM_CLASS_LAUNCHER) {
    Item_type_launcher* l = static_cast<Item_type_launcher*>(w.get_type());
    player->practice_skill(l->skill_used, pts);
    player->practice_skill(SKILL_LAUNCHERS, pts / 3);
    return;
  }
  int bash = w.get_type()->damage[DAMAGE_BASH], cut = w.get_type()->damage[DAMAGE_CUT],
      pierce = w.get_type()->damage[DAMAGE_PIERCE];
  Skill_type sk = (cut >= bash && cut >= pierce) ? SKILL_CUT :
                  (pierce >= bash) ? SKILL_PIERCE : SKILL_BASH;
  player->practice_skill(sk, pts);
  player->practice_skill(SKILL_MELEE, pts / 2);
}

void Game::clean_up_dead_entities()
{
  std::list<Entity*>::iterator it = entities.instances.begin();
  while (it != entities.instances.end()) {
    Entity *ent = (*it);
    if ( ent->dead ) {
// Snakeskin goals: count the kill
      if (ent->killed_by_player && ent->is_monster()) {
        Monster* mon = static_cast<Monster*>(ent);
        std::string n = mon->type ? mon->type->name : "";
        std::string g = (mon->type && mon->type->genus) ?
                        mon->type->genus->name : "";
        if (n == "merchant lugger") merchant_sunk(ent);
        bool bandit_boat = false;
        std::string key = (n == "drowned") ? "drowned" :
                          (g == "zombies") ? "zombie" :
                          (g == "bandits" || n == "raider skiff" || bandit_boat) ? "bandit" :
                          (g == "people") ? "islander:" + std::to_string(faction_of(ent)) :
                          (g == "crabs") ? "crab" : "";
        if (!key.empty()) {
          player->check_mission(MISSION_KILL, key);
          quest_event(QUEST_BOUNTY, key);      // bounties and culls
        }
        kill_practice(mon);
      }
      townsman_died(ent);
      if (SCRIPT_MODE && is_islander(ent)) {
        std::string round;
        for (std::list<Entity*>::iterator o = entities.instances.begin(); o != entities.instances.end(); o++) {
          if (*o != ent && rl_dist((*o)->pos, ent->pos) <= 12) round += ", " + (*o)->get_name() + " " + std::to_string(rl_dist((*o)->pos, ent->pos));
        }
        script_note("died: " + ent->get_name() + " at " + std::to_string(ent->pos.x) + "," + std::to_string(ent->pos.y) + " on " +
                    map->get_name(ent->pos) + ", " + time.get_text() + round);
      }
      if (quest_giver_of(ent) >= 0) {        // Snakeskin: their work passes on
        giver_died(ent, player->can_see(map, ent->pos));
      }
      if (player->can_see(map, ent->pos)) {
        if (ent->killed_by_player) {
          add_msg("You kill %s!", ent->get_name_to_player().c_str());
        } else {
          add_msg("%s dies!", ent->get_name_to_player().c_str());
        }
      }
      ent->die();
      delete ent;
      it = entities.erase(it);
    } else {
      it++;
    }
  }
}

void Game::handle_player_activity()
{
  if (!player->has_activity()) {
    return;
  }
  Player_activity *act = &(player->activity);
// Snakeskin: work stops when something hostile turns up; sleep ends when
// you're rested or something comes for you
  if (act->type == PLAYER_ACTIVITY_WORK && work_interrupted()) {
    player->activity = Player_activity();
    return;
  }
  if (act->type == PLAYER_ACTIVITY_WORK && work.kind == WORK_DIG_GRAVE &&
      property_crime_grave(work.target)) {     // caught at it
    player->activity = Player_activity();
    return;
  }
  if (act->type == PLAYER_ACTIVITY_WORK && work.kind == WORK_BUILD &&
      salvage_work()) {
    Entity* w = property_crime(work.target, GRUDGE_DAMAGE);   // taking their things apart
    if (w) {
      player->activity = Player_activity();
      return;
    }
  }
  if (act->type == PLAYER_ACTIVITY_WORK && work.kind == WORK_BUILD &&
      work.target.z >= 0 && digging_work()) {
    crime_dig = true;                          // Snakeskin: caught digging their ground
    Entity* w = property_crime(work.target, GRUDGE_DAMAGE);
    crime_dig = false;
    if (w) {
      player->activity = Player_activity();
      return;
    }
  }
  if (act->type == PLAYER_ACTIVITY_WORK && work.kind == WORK_PRY) {
    crime_pry = true;                          // Snakeskin: caught at their crate
    Entity* w = property_crime(work.target, GRUDGE_THEFT);
    crime_pry = false;
    if (w) {
      player->activity = Player_activity();
      return;
    }
  }
  if (act->type == PLAYER_ACTIVITY_WORK && work.kind == WORK_LOCKPICK) {
    crime_lock = true;                         // Snakeskin: caught at their lock
    Entity* w = property_crime(work.target, GRUDGE_THEFT);
    crime_lock = false;
    if (w) {
      player->activity = Player_activity();
      return;
    }
  }
  if (act->type == PLAYER_ACTIVITY_WAIT && danger_near(12, "waiting")) {
    player->activity = Player_activity();
    return;
  }
  if (act->type == PLAYER_ACTIVITY_WAIT && wait_clear) {   // Snakeskin
    int wn = weather_now();
    if (wn == WEATHER_CLEAR || wn == WEATHER_CLOUDY) {
      wait_clear = false;
      player->activity = Player_activity();
      add_msg("The weather clears. It's %s.", time.get_text().c_str());
      return;
    }
  }
  if (act->type == PLAYER_ACTIVITY_SLEEP) {
    if (minute_timer(3) && player->fatigue > 0) {
      player->fatigue--;
    }
    if (sleep_interrupted()) {
      player->activity = Player_activity();
      return;
    }
  }
  if (act->duration <= player->action_points) {
    player->action_points -= act->duration;
    if (act->type == PLAYER_ACTIVITY_WORK) paused_left = 0;
    complete_player_activity();
  } else {
    act->duration -= player->action_points;
    player->action_points = 0;
// Snakeskin: remember how far the work has got, so breaking off (a zombie,
// the cold, a key) doesn't throw it away - the same job picks up from here
    if (act->type == PLAYER_ACTIVITY_WORK) {
      paused_work = work;
      paused_at = to_absolute(work.target);
      paused_left = act->duration;
    }
  }
}

void Game::complete_player_activity()
{
  Player_activity *act = &(player->activity);
  switch (act->type) {

    case PLAYER_ACTIVITY_NULL:
    case PLAYER_ACTIVITY_WAIT:
      break; // Nothing happens

    case PLAYER_ACTIVITY_RELOAD: {
      Item *reloaded = player->ref_item_uid(act->primary_item_uid);
      if (!reloaded) {
        debugmsg("Completed reload, but the item wasn't there!");
        return;
      }
      add_msg("You reload your %s.", reloaded->display_name().c_str());
      reloaded->reload(player, act->secondary_item_uid);
    } break;

    case PLAYER_ACTIVITY_WORK:
      finish_work();
      break;

    case PLAYER_ACTIVITY_SLEEP:
      add_msg("<c=ltgreen>You wake up rested. It's %s.<c=/>",
              time.get_text().c_str());
      break;

    case PLAYER_ACTIVITY_READ: {
      Item* read = player->ref_item_uid(act->primary_item_uid);
      if (!read) {
        debugmsg("Completed reading, but the item wasn't there!");
        return;
      }
      add_msg("You finish reading.");
      player->finish_reading(read);
    } break;

    default:
      debugmsg("Our switch doesn't know how to handle action %d, '%s'",
               act->type, act->get_name().c_str());
  }
  player->activity = Player_activity();
}

void Game::process_active_items()
{
  for (int i = 0; i < active_items.size(); i++) {
    active_items[i]->process_active();
  }
}

void Game::shift_if_needed()
{
  Perf_timer pt(PERF_SHIFT);
  int min = SUBMAP_SIZE * (MAP_SIZE / 2), max = min + SUBMAP_SIZE - 1;
  int shiftx = 0, shifty = 0;
  if (player->pos.x < min) {
    shiftx = -1 + (player->pos.x - min) / SUBMAP_SIZE;
  } else if (player->pos.x > max) {
    shiftx =  1 + (player->pos.x - max) / SUBMAP_SIZE;
  }
  if (player->pos.y < min) {
    shifty = -1 + (player->pos.y - min) / SUBMAP_SIZE;
  } else if (player->pos.y > max) {
    shifty =  1 + (player->pos.y - max) / SUBMAP_SIZE;
  }
  int posx = map->posx + shiftx, posy = map->posy + shifty;
  posx += MAP_SIZE / 2;
  posy += MAP_SIZE / 2;
  SUBMAP_POOL.load_area_centered_on(posx, posy);
// Snakeskin: move everyone already here first.  Map::shift spawns the newly
// loaded submaps' monsters straight into the new coordinates; shifting after
// it displaced every fresh spawn by the shift (25 tiles a submap).
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end();
       it++) {
    (*it)->shift(shiftx, shifty);
  }
  map->shift(worldmap, shiftx, shifty);
}

void Game::make_sound(std::string desc, int volume, Tripoint pos)
{
  make_sound(Sound(desc, volume), pos);
}

void Game::make_sound(std::string desc, int volume, Point pos)
{
  make_sound(desc, volume, Tripoint(pos.x, pos.y, 0));
}

void Game::make_sound(std::string desc, int volume, int x, int y)
{
  make_sound(desc, volume, Point(x, y));
}

void Game::make_sound(Sound snd, Tripoint pos)
{
  if (snd.description.empty()) {
    return;
  }
  wake_sleepers(pos, snd.volume);
// TODO: Alert monsters
  Direction_full dir = get_general_direction(player->pos, pos);
  snd.volume -= rl_dist(pos, player->pos);
  snd.volume -= 10 * abs(pos.z - player->pos.z);   // Snakeskin: earth and floors muffle it
  if (snd.volume <= 0) {
    return; // To quiet to hear!
  }
// Snakeskin: busy or asleep, you don't notice muttering and whistling
  if (player->has_activity() && snd.volume < 10) {
    return;
  }
// TODO: Don't hardcode color
// We don't punctuate the messages below - that's for the sound to do!
  if (dir == DIRFULL_NULL) { // On top of the player!
    add_msg("<c=ltblue>You hear %s<c=/>", snd.description.c_str());
  } else {
    add_msg("<c=ltblue>To the <c=ltred>%s<c=ltblue>, you hear %s<c=/>",
            Direction_name(dir).c_str(), snd.description.c_str());
  }
}

void Game::launch_projectile(Ranged_attack attack,
                             Tripoint origin, Tripoint target)
{
  launch_projectile(NULL, attack, origin, target);
}

void Game::launch_projectile(Item it, Ranged_attack attack, Tripoint origin,
                             Tripoint target)
{
  launch_projectile(NULL, it, attack, origin, target);
}

void Game::launch_projectile(Entity* shooter, Ranged_attack attack,
                             Tripoint origin, Tripoint target)
{
  launch_projectile(shooter, Item(), attack, origin, target);
}

void Game::launch_projectile(Entity* shooter, Item it, Ranged_attack attack,
                             Tripoint origin, Tripoint target)
{
// Set up some nouns and verbs for messages (far below)
  std::string shooter_name, verb = "shoot", miss_verb = "miss",
              graze_verb = "graze";
// Snakeskin: a thrown thing (a real item that isn't a gun) hits, and all of its
// damage counts - the old code only ever counted pierce, so a rock did 0
  bool thrown = (shooter && it.is_real() &&
                 it.get_item_class() != ITEM_CLASS_LAUNCHER);
  if (thrown) {
    verb = "hit";
  }
  if (shooter) {
    shooter_name = shooter->get_name_to_player();
    verb = shooter->conjugate(verb);
    miss_verb = shooter->conjugate(miss_verb);
    graze_verb = shooter->conjugate(graze_verb);
  } else {
/* If there's no shooter, that implies that natural forces launched the
 * projectile, e.g. rubble from an explosion.  In that case, we want our hit
 * message to be "A piece of rubble hits you!"
 */
    if (it.is_real()) {
      shooter_name = it.get_name_indefinite();
    }
    verb = "hits";
    miss_verb = "misses";
    graze_verb = "grazes";
  }

// We want to loop through once for each round.  Also, (target) will probably
// change between rounds, so we recalculate range etc.
  int retarget_range = 0;
  if (attack.rounds < 1) {
    attack.rounds = 1;
  } else if (it.is_real() && it.get_item_class() == ITEM_CLASS_LAUNCHER) {
/* If we're firing a multiple-round weapon, and we kill our original target or
 * wind up targeting a space without a monster in it, we can re-target to a
 * nearby monster between rounds.  The range of this retargeting is dependent
 * upon our skills.
 */
    Item_type_launcher* launcher_type =
      static_cast<Item_type_launcher*>(it.get_type());
    Skill_type launcher_skill = launcher_type->skill_used;
    if (shooter) {
      retarget_range = shooter->skills.get_level(launcher_skill) +
                       shooter->skills.get_level(SKILL_LAUNCHERS) / 2;
      retarget_range = sqrt(retarget_range);
    }
  }

/* If we're NOT targeting an entity, then we are probably shooting at scenery
 * and we should not use our retargeting ability!
 */
  bool targeting_entity = entities.entity_at(target);

  for (int round = 0; round < attack.rounds; round++) {
// Figure out the range to the target
    int range = rl_dist(origin, target);

// We calculate angle individually for every pellet...
    int num_pellets = attack.pellets;
    if (num_pellets < 1) {
      num_pellets = 1;
    }
/* We summarize all pellets in a single message to avoid spamming the player
 * with 20 messages for a single round of 00 shot.  We do this with a few
 * vectors; since we may hit more than one enemy and we want messages for all.
 */

    std::vector<Entity*> entities_hit;
    std::vector<int> total_damage;
    std::vector<Ranged_hit_type> best_hit;
/* We track all the tiles_hit by all pellets.  After we finish processing all
 * pellets, we move (target) to the average of all pellets.
 */
    std::vector<Tripoint> tiles_hit;

    for (int pellet = 0; pellet < num_pellets; pellet++) {
      int angle_missed_by = attack.roll_variance();
/*
      if (TESTING_MODE) {
        debugmsg("angle %d (%s)", angle_missed_by, attack.variance.str().c_str());
      }
*/
// Use 1800 since attack.variance is measured in 10ths of a degree
      double distance_missed_by = range * tan(angle_missed_by * PI / 1800);
      int tiles_off = int(distance_missed_by);
      Tripoint curtarget = target;
      if (tiles_off >= 1) {
        curtarget.x += rng(0 - tiles_off, tiles_off);
        curtarget.y += rng(0 - tiles_off, tiles_off);
      }
      tiles_hit.push_back(curtarget);
// fine_distance is used later to see if we hit the target or "barely missed"
      int fine_distance = 100 * (distance_missed_by - tiles_off);

      std::vector<Tripoint> path = map->line_of_sight(origin, curtarget);
      if (path.empty()) { // Lost line of sight at some point
        path = line_to(origin, curtarget);
      }
// Snakeskin: a round doesn't stop at the tile you aimed at - it flies on
// along the same line to the weapon's range (thrown things land there)
      int aim = (int)path.size() - 1;
      if (attack.type != RANGED_ATT_THROW && !path.empty() && curtarget != origin) {
        int reach = std::min(60, std::max(attack.range, rl_dist(origin, curtarget)));
        int dx = curtarget.x - origin.x, dy = curtarget.y - origin.y;
        int span = std::max(1, std::max(abs(dx), abs(dy)));
        int m = (reach - span) / span + 1;
        Tripoint beyond(curtarget.x + dx * m, curtarget.y + dy * m, curtarget.z);
        std::vector<Tripoint> more = line_to(curtarget, beyond);
        int edge = SUBMAP_SIZE * MAP_SIZE;
        for (int k = 0; k < more.size() && (int)path.size() < reach; k++) {
          if (more[k].x < 0 || more[k].y < 0 || more[k].x >= edge || more[k].y >= edge) break;
          path.push_back(more[k]);
        }
      }

// We track i outside of the function, because we need it to know where the
// projectile stopped.
      int i = 0;
      bool stopped = false;
      while (!stopped && i < path.size()) {
// Snakeskin: deep water can't be walked on (move cost 0) but bullets fly
// over it fine - before this, every shot across open water stopped dead
        bool solid = map->move_cost(path[i].x, path[i].y) == 0 &&
                     !map->has_flag(TF_WATER, path[i]);
// Snakeskin: something thin you can see through - a flagpole, a railing, a
// wire fence - stops a round now and then, not every time
        if (solid && !map->has_flag(TF_OPAQUE, path[i])) {
          std::string tn = map->get_name(path[i]);
          if ((tn.find("fence") != std::string::npos || tn.find("railing") != std::string::npos ||
               tn.find("banner") != std::string::npos || tn.find("pennant") != std::string::npos ||
               tn.find("flag") != std::string::npos || tn.find("standard") != std::string::npos) &&
              rng(1, 100) <= 80) {
            solid = false;
          }
        }
        if (solid) {
// It's a solid tile, so let's try to smash through it!
          map->smash(path[i].x, path[i].y, attack.roll_damage(), false);
          if (map->move_cost(path[i].x, path[i].y) == 0) {
            stopped = true; // Couldn't get through the terrain!
            i--; // Stop at the terrain before the solid one
          }
        } else {
// Drop a field in our wake?
          if (attack.wake_field.exists()) {
            attack.wake_field.drop(Tripoint(path[i].x, path[i].y, path[i].z),
                                   shooter_name);
          }
// Did we hit an entity?
          Entity* entity_hit = entities.entity_at(path[i].x, path[i].y);
// Snakeskin: never yourself - boat guns fire from their own deck tile, and a
// burst at something beside you used to go straight through your head
          if (entity_hit && entity_hit == shooter) {
            entity_hit = NULL;
          }
// Snakeskin: islanders and bandits shoot around their own people instead of
// through them (guards were killing settlers who stood in the line of fire)
          if (entity_hit && shooter && shooter != player &&
              entity_hit != player && i != aim &&
              shooter->is_monster() &&
              !static_cast<Monster*>(shooter)->is_enemy(entity_hit)) {
            entity_hit = NULL;
          }
          if (entity_hit) {
            bool hit;
            Ranged_hit_type hit_type;
            if (i == aim) {
              hit = rng(0, 100) >= fine_distance;
              if (fine_distance <= 10) {
                hit_type = RANGED_HIT_HEADSHOT;
              } else if (fine_distance <= 35) {
                hit_type = RANGED_HIT_CRITICAL;
              } else if (fine_distance <= 75) {
                hit_type = RANGED_HIT_NORMAL;
              } else {
                hit_type = RANGED_HIT_GRAZE;
              }
            } else {
              hit = one_in(3);// TODO: Incorporate the size of the monster
              if (hit) {
                int hit_roll = rng(1, 100);
                if (hit_roll <= 10) {
                  hit_type = RANGED_HIT_HEADSHOT;
                } else if (hit_roll <= 35) {
                  hit_type = RANGED_HIT_CRITICAL;
                } else if (hit_roll <= 75) {
                  hit_type = RANGED_HIT_NORMAL;
                } else {
                  hit_type = RANGED_HIT_GRAZE;
                }
              }
            }

            if (hit) {
// Check if we've already hit this entity once before.
              bool found_entity = false;
              int entity_index;
// Snakeskin: stop on the match - the loop's ++ used to step one past it, so a
// second pellet into the same target wrote past the end of both lists (heap
// corruption, crashes; that pellet's damage lost)
              for (entity_index = 0; entity_index < entities_hit.size(); entity_index++) {
                if (entities_hit[entity_index] == entity_hit) {
                  found_entity = true;
                  break;
                }
              }
              if (!found_entity) {
                entities_hit.push_back( entity_hit );
                total_damage.push_back(0);
                best_hit.push_back(RANGED_HIT_NULL);
                entity_index = entities_hit.size() - 1;
              }

              Damage_set dam = attack.roll_damage(hit_type);

              total_damage[entity_index] += dam.get_damage(DAMAGE_PIERCE);
              if (thrown) {
                total_damage[entity_index] += dam.get_damage(DAMAGE_BASH) +
                                              dam.get_damage(DAMAGE_CUT);
              }
              if (hit_type > best_hit[entity_index]) {
                best_hit[entity_index] = hit_type;
              }
// Outstanding bug!  Sometimes ranged attacks inexplicably do 0 damage.  I'm
// leaving this in to help track it down, maybe.
              if (dam.get_damage(DAMAGE_PIERCE) == 0 && TESTING_MODE && !thrown &&
                  hit_type != RANGED_HIT_GRAZE) {   // grazes can do 0
                debugmsg("0 ranged damage!");
                debugmsg("Attack damage: %d %d %d",
                         attack.damage[DAMAGE_BASH],
                         attack.damage[DAMAGE_CUT],
                         attack.damage[DAMAGE_PIERCE]);
              }
              stopped = true;
            } else if (i == aim && shooter == player) {
              add_msg("<c=dkgray>%s barely %s %s.<c=/>",
                      shooter_name.c_str(), miss_verb.c_str(),
                      entity_hit->get_name_to_player().c_str());
            }
          } // if (entity hit)
// Snakeskin: from the aimed tile on, the first ship's hull a round of yours
// meets takes it in her planking
          if (!stopped && shooter == player && i >= aim &&
              ship_covering(Tripoint(path[i].x, path[i].y, player->pos.z)) != -1) {
            ship_hull_hit(Tripoint(path[i].x, path[i].y, player->pos.z),
                          attack.damage[DAMAGE_PIERCE] + attack.damage[DAMAGE_BASH]);
            stopped = true;
            i--;                                // the round ends in her side
          }
        } // End of <Didn't hit solid terrain>
        i++;  // Increment which tile in the trajectory we're examining
      } // while (!stopped && i < path.size())

      Tripoint end_point;                 // Snakeskin: on the shooter's own level (was z 0:
      if (i == path.size()) {             // underground, acid and thrown things landed on the
        end_point = Tripoint(path.back().x, path.back().y, origin.z);   // surface, or crashed)
      } else {
        end_point = Tripoint(path[i].x, path[i].y, origin.z);
      }
// Scripted runs: where your rounds went (tests read log.txt)
      if (SCRIPT_MODE && shooter == player && !path.empty()) {
        std::stringstream sn;
        Tripoint e = path[std::min((int)path.size() - 1, i)];
        sn << "shot: aimed " << curtarget.x << "," << curtarget.y << " (tile " << aim <<
              "), path " << path.size() << " tiles, ended " << e.x << "," << e.y <<
              (stopped ? " stopped" : " flew out");
        script_note(sn.str());
      }
// Snakeskin: show the shot flying (one pellet per round is enough)
      if (pellet == 0) {
        bool big = (attack.damage[DAMAGE_BASH] >= 20);
        animate_projectile(path, std::min((int)path.size() - 1, i), origin, big);
      }
// Drop the projectile we threw, if it's "real" and we're throwing it
      if (it.is_real() && attack.type == RANGED_ATT_THROW) {
        map->add_item(it, end_point);
      }
// Create the target_field from our attack, if it's "real"
      if (attack.target_field.exists()) {
        attack.target_field.drop(end_point, shooter_name);
      }
// Snakeskin: a fight out of sight is only heard
      bool shot_seen = !shooter || shooter == player || player_sees(origin);
      if (!shot_seen && pellet == 0) {
        bool gun = attack.type == RANGED_ATT_FIRE ||
                   attack.verb_third.find("fire") != std::string::npos ||
                   attack.verb_third.find("shoot") != std::string::npos;
        bool seen_hit = false;
        for (int k = 0; k < entities_hit.size(); k++) {
          if (entities_hit[k]->is_player() || player_sees(entities_hit[k]->pos)) seen_hit = true;
        }
        if (gun && !seen_hit) hear_gunfire(origin);
      }
// Now, display messages for all entities hit.
// Sanity check for vector sizes!
      if (entities_hit.size() != total_damage.size() ||
          entities_hit.size() != best_hit.size()) {
        debugmsg("entities_hit %d, total_damage %d, best_hit %d",
                 entities_hit.size(), total_damage.size(), best_hit.size());
      } else {
        for (int i = 0; i < entities_hit.size(); i++) {
          Entity* entity_hit = entities_hit[i];
          Ranged_hit_type hit_type = best_hit[i];
          int dam = total_damage[i];
// Figure out the part hit, in case it's the player or NPC
          Body_part part_hit;
          if (hit_type == RANGED_HIT_HEADSHOT) {
            part_hit = random_head_part();
          } else if (hit_type == RANGED_HIT_CRITICAL) {
            part_hit = BODY_PART_TORSO;
          } else if (hit_type == RANGED_HIT_GRAZE || one_in(3)) {
            part_hit = random_extremity();
          } else {
            part_hit = BODY_PART_TORSO;
          }
// Snakeskin: armour (and the round's penetration) first, so the message says
// what got through
          if (entity_hit->is_player()) {
            hit_armor_divisor = (thrown ? 10 :   // a thrown thing: plain armour
                                 std::max(1, attack.armor_divisor[DAMAGE_PIERCE]));
            entity_hit->absorb_damage(thrown ? DAMAGE_BASH : DAMAGE_PIERCE, dam, part_hit);
            hit_armor_divisor = 10;
          }
// Snakeskin: incendiary rounds burn as well (armour doesn't help)
          int burn = 0;
          if (attack.damage[DAMAGE_FIRE] > 0) {
            burn = rng(attack.damage[DAMAGE_FIRE] / 2, attack.damage[DAMAGE_FIRE]);
            dam += burn;
          }
          bool tell = shooter == player || entity_hit->is_player() || player_sees(entity_hit->pos);
          if (!tell) {
            ;                                   // out of sight: nothing to say
          } else if (hit_type == RANGED_HIT_HEADSHOT) {
            shooter_name = capitalize(shooter_name);
            add_msg("<c=ltred>Headshot!  %s %s %s for %d damage!<c=/>",
                    shooter_name.c_str(), verb.c_str(),
                    entity_hit->get_name_to_player().c_str(),
                    dam);
          } else if (hit_type == RANGED_HIT_CRITICAL) {
            shooter_name = capitalize(shooter_name);
            add_msg("<c=ltred>Critical!  %s %s %s for %d damage!<c=/>",
                    shooter_name.c_str(), verb.c_str(),
                    entity_hit->get_name_to_player().c_str(),
                    dam);
          } else if (hit_type == RANGED_HIT_GRAZE) {
            add_msg("<c=ltred>%s %s %s for %d damage!<c=/>",
                    shooter_name.c_str(), graze_verb.c_str(),
                    entity_hit->get_name_to_player().c_str(),
                    dam);
          } else {
            add_msg("<c=ltred>%s %s %s for %d damage!<c=/>",
                    shooter_name.c_str(), verb.c_str(),
                    entity_hit->get_name_to_player().c_str(),
                    dam);
          }
          if (entity_hit->is_player()) {
            entity_hit->take_damage_no_armor(DAMAGE_PIERCE, dam - burn, shooter_name, part_hit);
          } else {
// Snakeskin: the round's penetration counts against their armour too
            hit_armor_divisor = (thrown ? 10 :   // a thrown thing: plain armour
                                 std::max(1, attack.armor_divisor[DAMAGE_PIERCE]));
            entity_hit->take_damage(thrown ? DAMAGE_BASH : DAMAGE_PIERCE, dam - burn,
                                    shooter_name, part_hit);
            hit_armor_divisor = 10;
          }
          if (burn > 0 && !entity_hit->dead) {
            entity_hit->take_damage_no_armor(DAMAGE_FIRE, burn, shooter_name, part_hit);
          }
        } //for (int i = 0; i < entities_hit.size(); i++)
      } // Sanity check passed
    } // for (int pellet = 0; pellet < attack.pellets; pellet++)
// Now we have to move target to the average of all the tiles hit by pellets
    int new_x = 0, new_y = 0;
    for (int i = 0; i < tiles_hit.size(); i++) {
      new_x += tiles_hit[i].x;
      new_y += tiles_hit[i].y;
    }
// We want to round randomly - not always round down.
    int remainder_x = new_x % tiles_hit.size(),
        remainder_y = new_y % tiles_hit.size();
    new_x /= tiles_hit.size();
    new_y /= tiles_hit.size();
    if (rng(1, tiles_hit.size()) <= remainder_x) {
      new_x--;
    }
    if (rng(1, tiles_hit.size()) <= remainder_y) {
      new_y--;
    }
/* Finally, if we were originally targeting an entity, and we are no longer
 * pointed at an entity, we may have a chance to retarget.
 */
    if (targeting_entity && retarget_range > 0 &&
        entities.entity_at(new_x, new_y, target.z)) {
      std::vector<Tripoint> new_targets;
      for (int ntx = new_x - retarget_range; ntx <= new_x + retarget_range;
           ntx++) {
        for (int nty = new_y - retarget_range; nty <= new_y + retarget_range;
             nty++) {
          Entity* new_target = entities.entity_at(ntx, nty, target.z);
// TODO: Ensure that the new target isn't friendly!
          if (new_target) {
            new_targets.push_back( Tripoint(ntx, nty, target.z) );
          }
        }
      }
      if (!new_targets.empty()) {
        int nt_index = rng(0, new_targets.size() - 1);
        new_x = new_targets[nt_index].x;
        new_y = new_targets[nt_index].y;
      }
    }
    target.x = new_x;
    target.y = new_y;
        
  } // for (int round = 0; round < attack.rounds; round++)
}

void Game::player_move(int xdif, int ydif)
{
// TODO: Remove this?
  if (xdif < -1 || xdif > 1 || ydif < -1 || ydif > 1) {
    debugmsg("Game::player_move called with [%d, %d]", xdif, ydif);
    return;
  }

  if (xdif || ydif) {                 // Snakeskin: the camera looks this way
    face_dx = xdif;
    face_dy = ydif;
  }
  int newx = player->pos.x + xdif, newy = player->pos.y + ydif;
  Entity* ent = entities.entity_at(newx, newy, player->pos.z);
  std::string tername = map->get_name(newx, newy, player->pos.z);
  Tripoint target(newx, newy, player->pos.z);
  if (!ent && !break_grab()) {                     // Snakeskin: in a zombie's grip
    return;
  }
  if (!aboard && beyond_world_edge(target)) {       // Snakeskin: the fog wall
    add_msg("Fog and breakers - there's nothing out there.");
    return;
  }
// Snakeskin: swimming up to a friendly ship - her crew haul you out
  if (rescue_aboard(target)) {
    return;
  }
// Snakeskin: standing on a ship's deck without knowing it (she came up under
// you, or you were set down on her) - you're on her
  if (!aboard && on_ship < 0) {
    int sid = ship_covering(player->pos);
    if (sid >= 0 && ships.count(sid)) on_ship = sid;
  }
// Snakeskin: walking into a friendly islander - talk, or decide to attack
  if (ent && is_islander(ent) && !people_hostile_at(ent->pos) &&
      meet_islander(ent)) {
    return;
  }

// Snakeskin: sailing.  Aboard, you can move over any water; stepping onto
// land means going ashore and leaving the boat moored.
  if (aboard && !ent) {
// Snakeskin: at the helm the keys drive; otherwise you walk the deck
    if (at_helm) drive_input(xdif, ydif);
    else walk_deck(xdif, ydif);
    return;
  }
// Snakeskin: on another ship's deck - walk it, or step off her
  if (on_ship >= 0 && !ent) {
    if (!ships.count(on_ship)) {
      on_ship = -1;
    } else if (ship_covering(target) == on_ship) {
      player->pos = target;
      player->use_ap(100);
      return;
    } else if (boat_occupies(gangway(target, xdif, ydif))) {
      on_ship = -1;
      board_boat(gangway(target, xdif, ydif));
      return;
    } else if ((!map->has_flag(TF_WATER, target) || wadeable(target)) &&
               player->can_move_to(map, newx, newy)) {
      on_ship = -1;
      player->pos = target;
      player->use_ap(100);
      add_msg(wadeable(target) ? "You climb down off her into the shallows." :
                                 "You step off her onto dry ground.");
      return;
    } else if (step_onto_ship(gangway(target, xdif, ydif))) {
      return;
    } else {
      add_msg("That's open water - you'd go over the side.");
      return;
    }
  }
  if (!aboard && !ent && step_onto_ship(target)) {
    return;
  }
  if (false) {
    if (map->has_flag(TF_WATER, newx, newy, player->pos.z)) {
      wake.push_back(boat.pos);
      if (wake.size() > 6) {
        wake.erase(wake.begin());
      }
      player->pos = target;
      boat.pos = to_absolute(target);
      boat.headx = xdif;
      boat.heady = ydif;
// Seamanship (the old driving skill) trims the time per tile
      player->use_ap(boat.move_cost *
                     (100 - 3 * std::min(10, player->skills.get_level(SKILL_DRIVING))) /
                     100);
      if (tername == "reef") {
        damage_hull(rng(2, 5), "The hull grinds over a reef!");
      }
      rough_water_tick(player_world_tile());   // Snakeskin: heavy seas
      check_flotsam(target);
      sea_tick();   // Snakeskin: storms, the drowned, raiders...
    } else if (player->can_move_to(map, newx, newy)) {
      if (!SETTINGS.opt[OPT_ASHORE] || msg_query_yn("Go ashore?")) {
        aboard = false;
        player->move_to(map, newx, newy);
        add_msg("You step ashore.  The %s bobs at anchor behind you.",
                boat.name.c_str());
      }
    } else {
      add_msg("You can't sail there.");
    }
    return;
  }
  if (!aboard && !ent && boat_occupies(target)) {
    board_boat(target);
    return;
  }
  if (!aboard && on_ship < 0 && !ent && on_climbable()) {   // Snakeskin
    climb_down(Point(xdif, ydif));
    return;
  }
  if (!aboard && on_ship < 0 && !ent && swim_move(target)) {
    return;
  }
  if (false) {
    player->use_ap(100);
    add_msg("You climb aboard the %s.", boat.name.c_str());
    return;
  }

// If we bump an entity, attack it.
// TODO: If that entity is a friendly NPC, talk instead!
  if (ent) {
    player->attack(ent);

// Check that we can drag our furniture (if any)
  } else if (!player->can_drag_furniture_to(map, newx, newy)) {
    add_msg("The %s you're dragging prevents you from moving there.",
            player->get_dragged_name().c_str());
    add_msg("Press (<c=yellow>%s<c=/>) to drop it.",
            KEYBINDINGS.describe_bindings_for(IACTION_GRAB).c_str());
    return;

// If it's open space, we'll fall!
  } else if (map->has_flag(TF_OPEN_SPACE, newx, newy)) {
    int levels_to_fall = 0;
    int fall_z = player->pos.z;
    while (map->has_flag(TF_OPEN_SPACE, newx, newy, fall_z) &&
           fall_z > map->posz - VERTICAL_MAP_SIZE) {   // never past the loaded levels
      levels_to_fall++;
      fall_z--;
    }
    if (levels_to_fall <= 0) {               // nothing loaded below: don't step
      return;
    }
    if (!msg_query_yn("Step out into open space and fall %d floors?",
                      levels_to_fall)) {
      return;
    }
    if (TESTING_MODE) {
      debugmsg("Fall");
    }
    player->move_to(map, newx, newy);
    player_move_vertical(0 - levels_to_fall);
    player->fall(levels_to_fall); // This handles damage, etc.

// When we fall hit land hard; getting ready for our next turn takes time
    int move_penalty = (120 - 2 * player->stats.dexterity);
// Low dexterity means we're really bad at recovering from a fall
    if (player->stats.dexterity < 10) {
      move_penalty += 5 * (10 - player->stats.dexterity);
    }
    move_penalty -= 3 * player->skills.get_level(SKILL_DODGE);
    player->use_ap(100 + levels_to_fall * move_penalty);
    
// If we can move there... move there!
  } else if (player->can_move_to(map, newx, newy)) {
    player->move_to(map, newx, newy);

// Otherwise, try to open it?
  } else if (map->apply_signal("open", newx, newy, player->pos.z, player)) {
    player->use_ap(100);
    return; // Don't list items
  }
// List items here, unless it's sealed.
  if (map->has_flag(TF_SEALED, player->pos)) {
    add_msg("<c=dkgray>This %s is sealed; there may be items inside, but you \
cannot see or access them.<c=/>", map->get_name(player->pos).c_str());
  } else {
    std::vector<Item> *items = map->items_at(player->pos);
// TODO: Ensure the player has the sense of sight
    if (!items->empty()) {
      std::string item_message = "You see here " + list_items(items);
      add_msg( item_message );
    }
  }
}

void Game::player_move_vertical(int zdif)
{
// FRODO: Move entities into a stairs-following queue
//        (except not, since we're on a 3D map nowadays)
  map->shift(worldmap, 0, 0, zdif);
  player->pos.z += zdif;
}

// Snakeskin: take something in hand; what you held goes in the pack, or down if
// there's no room.  No item ("-"): just put away what you hold.
bool Game::wield_item(Item it)
{
  Item old = player->weapon;
  if (!it.is_real() && !old.is_real()) return false;
  if (it.is_real() && (player->is_wielding_item_uid(it.get_uid()) ||
                       player->is_wearing_item_uid(it.get_uid()) ||
                       !player->ref_item_uid(it.get_uid()))) {
    add_msg( player->wield_item_message(it) );        // already in hand, or worn
    return false;
  }
  bool drop = false;
  if (old.is_real()) {
    Item one = it;
    if (one.is_real()) one.count = 1;
    int left = player->current_volume() - (one.is_real() ? one.get_volume() : 0);
    if (left + old.get_volume() > player->maximum_volume()) {
      if (!msg_query_yn("No room in your pack for your %s. Drop it?", old.get_name().c_str())) {
        return false;
      }
      drop = true;
    } else {
      add_msg( player->sheath_weapon_message() );
    }
  }
  if (it.is_real()) add_msg( player->wield_item_message(it) );
  if (drop) player->weapon = Item();
  else player->sheath_weapon();
  if (it.is_real()) player->wield_item_uid(it.get_uid());
  if (drop && !(aboard && stow_aboard(old, false))) map->add_item(old, player->pos);
  return true;
}

void Game::add_msg(std::string msg, ...)
{
  if (msg.empty()) {
    return;
  }
  char buff[2048];
// Set up variadic stuff
  va_list ap;
  va_start(ap, msg);
// sprintf the full message into buff
  vsprintf(buff, msg.c_str(), ap);
  va_end(ap);
// Make buff back into a string, and capitalize it
  std::string text(buff);
  text = capitalize(text);
// Check if it's a duplicate of the last message - if so, just increase count
  if (!messages.empty() && messages.back().text == text &&
      time.get_turn() - messages.back().turn <= MESSAGE_GAP) {
    messages.back().count++;
    messages.back().turn = time.get_turn();
    return;
  }
  messages.push_back( Game_message(text, time.get_turn()) );
  msg_serial++;
  crashlog_message(text.c_str());
}

// Snakeskin: the game as it stands, kept for a crash log
void Game::note_state()
{
  if (!player || !worldmap) return;
  std::stringstream ss;
  Point wt = player_world_tile();
  ss << "  world " << worldmap->get_name() << ", seed " << worldmap->params.seed_label() << ", size " <<
        WORLDMAP_SIZE << "\n  " << time.get_text(true) << ", turn " << time.get_turn() << ", " <<
        weather_name(weather_now()) << "\n  " << player->name << " at " << player->pos.x << "," <<
        player->pos.y << "," << player->pos.z << ", world tile " << wt.x << "," << wt.y <<
        (aboard ? ", aboard" : "") << (at_helm ? " at the helm" : "") << "\n  hp";
  for (int i = 1; i < HP_PART_MAX; i++) ss << " " << player->current_hp[i];
  ss << ", holding " << (player->weapon.is_real() ? player->weapon.get_name() : "nothing") <<
        "\n  " << entities.instances.size() << " creatures loaded, " << ships.size() << " ships";
  crashlog_state(ss.str());
}

bool Game::msg_query_yn(std::string msg, ...)
{
// This duplicates all the code of add_msg(), but there's no other option!
  if (msg.empty()) {
    return true;
  }
  char buff[2048];
  va_list ap;
  va_start(ap, msg);
  vsprintf(buff, msg.c_str(), ap);
  va_end(ap);
  std::string text(buff);
  text = capitalize(text);
// Add the color highlighting that lets the player know it's a prompt
  std::stringstream colorized;
  colorized << "<c=ltgreen>" << text << " (y/N)<c=/>";
  text = colorized.str();
  if (!messages.empty() && messages.back().text == text &&
      time.get_turn() - messages.back().turn <= MESSAGE_GAP) {
    messages.back().count++;
    messages.back().turn = time.get_turn();
  } else {
    messages.push_back( Game_message(text, time.get_turn()) );
    new_messages++;
  }
  draw_all();
// Snakeskin: a Yes / No box over the map (y/Y yes; arrows + Enter pick; any
// other key no - a safe default, and a held direction key won't get stuck).
  flushinp();
  return yn_select(std::string(buff), false);
}

void Game::add_active_item(Item* it)
{
  if (!it) {
    return;
  }
  active_items.push_back(it);
}

void Game::remove_active_item(Item* it)
{
  if (!it) {
    return;
  }
  for (int i = 0; i < active_items.size(); i++) {
    if (active_items[i] == it) {
      active_items.erase( active_items.begin() + i );
      return;
    }
  }
}

void Game::remove_active_item_uid(int uid)
{
  for (int i = 0; i < active_items.size(); i++) {
    if (active_items[i]->get_uid() == uid) {
      active_items.erase( active_items.begin() + i );
      return;
    }
  }
}

// Bit of a duplication of code from find_item(), but what can ya do
bool Game::destroy_item(Item* it, int uid)
{
// Sanity check
  if (it == NULL && (uid < 0 || uid >= next_item_uid)) {
    return false;
  }
// Check entities first - almost certainly faster than the map
  for (std::list<Entity*>::iterator iter = entities.instances.begin();
       iter != entities.instances.end();
       iter++) {
    Item check = (*iter)->remove_item(it, uid);
    if (check.is_real()) {
      return true;
    }
  }
  return map->remove_item(it, uid);
}

bool Game::destroy_item_uid(int uid)
{
  return destroy_item(NULL, uid);
}

void Game::set_temp_light_level(int level)
{
  if (level > temp_light_level) {
    temp_light_level = level;
  }
}

// Snakeskin: entity_at() through the positions grid while a frame is drawn
Entity_index_scope::Entity_index_scope()
{
  GAME.entities.index_begin(MAP_SIZE * SUBMAP_SIZE, MAP_SIZE * SUBMAP_SIZE);
}

Entity_index_scope::~Entity_index_scope()
{
  GAME.entities.index_end();
}

void Game::draw_all()
{
  Entity_index_scope index_scope;
  {
    Perf_timer pt(PERF_HUD);
    update_hud();
  }
  if (TILES_MODE && tiles_ready()) {
// Snakeskin: tiles - blank the text map, gather overlays, draw sprites
    tile_overlays.clear();
    tile_path.clear();
    tile_cursor_on = false;
    w_map->clear();
    w_map->refresh();
    draw_sea_overlay();      // records the wake
    Perf_timer pt(PERF_TILES);
    draw_tiles_view();       // draws the boat too
    return;
  }
  int range = player->sight_range( get_light_level() );
  map->draw(w_map, &entities, player->pos, range);
// Snakeskin: what you saw before, in dark grey
  for (int x = 0; x < w_map->sizex(); x++) {
    for (int y = 0; y < w_map->sizey(); y++) {
      Tripoint loc(player->pos.x + x - w_map->sizex() / 2,
                   player->pos.y + y - w_map->sizey() / 2, player->pos.z);
      if (map->senses(player->pos, loc, range, SENSE_SIGHT)) {
        Tile* t = map->get_tile(loc);
        remember(to_absolute(loc), t && t->furniture.is_real());
      } else if (remembers(to_absolute(loc))) {
        Tile* t = map->get_tile(loc);
        if (t && t->terrain) {
          bool furn = t->furniture.is_real() && memory_at(to_absolute(loc)) == 2;
          glyph g = furn ? t->furniture.get_glyph() : t->terrain->sym;
          w_map->putglyph(x, y, glyph(g.symbol, c_dkgray, c_black));
        }
      }
    }
  }
  draw_sea_overlay();
  draw_boat();
  w_map->refresh();
}
  
void Game::update_hud()
{
//debugmsg("update_hud(); mes %d, new %d", messages.size(), new_messages);
  {
    Perf_timer pt(PERF_MSGS);
    print_messages();
  }
// Update date
  i_hud.set_data("text_date", time.get_text());
// Update location description
  Submap* sm = map->get_center_submap();
// TODO: This prints the DATA name of the World_ter; we want the DISPLAY name
  if (player->pos.z < 0) {       // Snakeskin: the submap below has no place name
    std::string under = map->get_name(player->pos);
    i_hud.set_data("text_location",
                   under == "cave floor" || under == "rocky slope" || under == "rubble" ?
                   "A cave" : "Underground");
  } else if (sm) {
    int port = port_here();
    if (port != -1) {
      i_hud.set_data("text_location", worldmap->history.settlements[port].name +
                     " harbor");
    } else {
      std::string place = sm->get_world_ter_name();
      if (aboard && waters_now >= 0 && waters_now < worldmap->history.factions.size()) {
        Hist_faction &wf = worldmap->history.factions[waters_now];     // whose waters
        std::string who = wf.name.compare(0, 4, "the ") == 0 ? wf.name.substr(4) : wf.name;
        if (who.size() <= 26) who += " waters";
        place = "<c=" + color_tag(wf.color) + ">" + who + "<c=/>";
      }
      i_hud.set_data("text_location", place);
    }
  }
// Update speed
  i_hud.set_data("num_speed", player->get_speed());
// Colorize speed
  i_hud.set_data("num_speed", player->get_speed_color());
// Snakeskin: the status panel, one thing per line
  std::stringstream st;
  if (storm_left > 0) {
    st << "<c=ltblue>STORM<c=/>  ";
  }
  if (aboard) {
    st << "<c=ltblue>Aboard the " << boat.name << "<c=/>";
    if (at_helm) st << " <c=yellow>at the helm<c=/>";
    st << "\n";
    st << (throttle != 0 ? "<c=ltgreen>" : "<c=ltgray>") << throttle_text() <<
          "<c=/>";
    if (!at_helm && throttle != 0) st << " <c=yellow>(nobody steering)<c=/>";
    st << "\n";
    if (boat.fuel_max > 0) {
      st << (boat.fuel * 10LL <= boat.fuel_max ? "<c=ltred>" :
             boat.fuel * 4LL <= boat.fuel_max ? "<c=yellow>" : "<c=ltgray>");
      if (boat.fuel <= 0) st << "Out of diesel<c=/>\n";
      else st << "Diesel " << (boat.fuel + 999) / 1000 << "/" << boat.fuel_max / 1000 << " L<c=/>\n";
    }
  } else if (boat.exists) {
    if (on_ship != -1 && ships.count(on_ship)) st << "<c=ltblue>Aboard " << ship_label(ships[on_ship]) << "<c=/>\n";
    else st << "<c=ltgray>Ashore<c=/>\n";
  } else {
    st << "<c=yellow>Ashore, no boat<c=/>\n";
  }
  nc_color hull_col = (boat.hull * 3 < boat.hull_max) ? c_ltred :
                      (boat.hull * 3 < boat.hull_max * 2) ? c_yellow : c_ltgreen;
  if (boat.exists) {
    st << "Hull <c=" << color_tag(hull_col) << ">" << boat.hull << "/" <<
          boat.hull_max << "<c=/>  Hold " << hold_used() << "/" << boat.hold_max <<
          "  <c=yellow>$" << cash << "<c=/>\n";
  } else {
    st << "<c=yellow>$" << cash << "<c=/>\n";
  }
  if (boat.exists && boat.mounts_used() > 0) {
    if (boat.guns_mg) st << "MG " << boat.mg_ammo << " rounds  ";
    if (boat.guns_cannon) {
      st << "Cannon " << boat.shells << " shells";
      if (time.get_turn() < boat.cannon_ready) st << " (loading)";
    }
    st << "\n";
  }
  if (nav_target >= 0 && aboard) {
    st << "<c=ltcyan>" << nav_heading() << "<c=/>\n";
  }
  if (aboard && worldmap) {
    Point wt = player_world_tile();
    int r = worldmap->roughness(wt.x, wt.y);
    if (r > 0) {
      int need = (r == 2) ? 4 : 2;
      st << (r == 1 ? "<c=cyan>Heavy seas" : "<c=white>Storm belt") <<
            "<c=/> (seaworthy " << seaworthiness() << "/" << need << ")\n";
    }
  }
  st << climate_hud() << "\n";
  std::string ail = player->get_all_status_text();
  if (!ail.empty()) {
    st << ail;
  }
  std::string status = st.str();
  i_hud.set_data("text_status", status);
// In sight: the nearest creatures, with where they are and how they feel
  {
    Perf_timer pt(PERF_NEARBY);
    struct Seen { int d; Entity* e; };
    std::vector<Seen> seen;
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      Entity* e = *it;
      if (e == player || e->pos.z != player->pos.z || !player->can_sense(e)) {
        continue;
      }
      Seen sn = { rl_dist(player->pos, e->pos), e };
      int k = 0;
      while (k < seen.size() && seen[k].d <= sn.d) k++;
      seen.insert(seen.begin() + k, sn);
    }
    std::stringstream ns;
    if (seen.empty()) {
      ns << "<c=dkgray>Nothing.<c=/>";
    }
    for (int i = 0; i < seen.size() && i < 5; i++) {
      Entity* e = seen[i].e;
      int dx = e->pos.x - player->pos.x, dy = e->pos.y - player->pos.y;
      std::string dir = std::string(dy < 0 ? "N" : dy > 0 ? "S" : "") +
                        (dx > 0 ? "E" : dx < 0 ? "W" : "");
      bool hostile = e->is_monster() &&
                     static_cast<Monster*>(e)->is_enemy(player);
      std::string col = hostile ? "ltred" : is_islander(e) ? "ltgreen" : "ltgray";
      ns << "<c=" << col << ">" << e->get_name() << "<c=/> " << seen[i].d <<
            " " << dir;
      std::string pname = known_name(e);       // Snakeskin: people you know
      if (!pname.empty()) {
        ns << (e->uid == quest_mark_uid ? " <c=magenta>" :
               quest_giver_of(e) >= 0 ? " <c=ltcyan>" : " <c=white>") << pname << "<c=/>";
      }
      if (e->is_monster()) {
        Monster* m = static_cast<Monster*>(e);
        if (m->max_hp > 0 && m->current_hp * 100 / m->max_hp < 50) {
          ns << " <c=yellow>(hurt)<c=/>";
        }
        if (m->asleep) ns << " <c=dkgray>asleep<c=/>";
        else if (!routine_text(e).empty()) ns << " <c=dkgray>" << routine_text(e) << "<c=/>";
      }
      ns << "\n";
    }
    if (seen.size() > 5) {
      ns << "<c=dkgray>...and " << seen.size() - 5 << " more<c=/>";
    }
    i_hud.set_data("text_nearby", ns.str());
  }
// Quests
  {
    std::vector<std::string> ql = quest_lines();
    std::stringstream qs;
    if (ql.empty()) {
      qs << "<c=dkgray>None - talk to islanders (c) and ask for work.<c=/>";
    }
    for (int i = 0; i < ql.size() && i < 3; i++) {
      qs << ql[i] << "\n";
    }
    i_hud.set_data("text_quests", qs.str());
  }
// Draw minimap
  cuss::element* minimap = i_hud.find_by_name("draw_minimap");
  if (minimap) {
    Perf_timer pt(PERF_MINIMAP);
    update_minimap(minimap);   // Snakeskin: centered on you
  }
  if (player->weapon.is_real()) {
    std::stringstream weapon_ss;
    weapon_ss << "<c=white>" << player->weapon.get_name_full() << "<c=/>";
    i_hud.set_data("text_weapon", weapon_ss.str());
  } else {
    i_hud.set_data("text_weapon", "<c=dkgray>nothing<c=/>");
  }
  i_hud.set_data("hp_head",  player->hp_text(HP_PART_HEAD     ) );
  i_hud.set_data("hp_torso", player->hp_text(HP_PART_TORSO    ) );
  i_hud.set_data("hp_l_arm", player->hp_text(HP_PART_LEFT_ARM ) );
  i_hud.set_data("hp_r_arm", player->hp_text(HP_PART_RIGHT_ARM) );
  i_hud.set_data("hp_l_leg", player->hp_text(HP_PART_LEFT_LEG ) );
  i_hud.set_data("hp_r_leg", player->hp_text(HP_PART_RIGHT_LEG) );
  
//debugmsg("Offset %d\n%s", i_hud.get_int("text_messages"), i_hud.get_str("text_messages").c_str());
  i_hud.draw(w_hud);
  w_hud->refresh();
  draw_pixel_minimap();     // Snakeskin: over the blanked minimap element
}

void Game::print_messages()
{
  i_hud.clear_data("text_messages");
  int sizey;
  cuss::element *message_box = i_hud.find_by_name("text_messages");
  if (!message_box) {
    debugmsg("Couldn't find text_messages in i_hud!");
    return;
  }
  sizey = message_box->sizey;
  int start = messages.size() - sizey;
  if (start < 0) {
    start = 0;
  }
  for (int i = start; i < messages.size(); i++) {
    std::stringstream text;
    //int index = messages.size() - new_messages + i;
    int index = i;
    text << messages[index].text;
    if (messages[index].count > 1) {
      text << " x" << messages[index].count;
    }
    text << '\n';
    i_hud.add_data("text_messages", text.str());
  }
// Scroll to bottom.
  //i_hud.set_data("text_messages", -3);
  //debugmsg( i_hud.get_str("text_messages").c_str() );
/*
  std::vector<std::string> str_list = i_hud.get_str_list("text_messages");
  if (str_list.size() >= 2) {
    int sln = str_list.size();
    std::string last = messages[messages.size() - 1].text;
    std::string penu = messages[messages.size() - 2].text;
    debugmsg("%d messages\n<<%s>>\n<<%s>>\n---\n<<%s>>\n<<%s>>", str_list.size(), str_list[sln - 2].c_str(), str_list[sln - 1].c_str(), penu.c_str(), last.c_str());
  }
*/
}

void Game::debug_command()
{
  add_msg("<c=yellow>Press debug key.<c=/>");
  draw_all();
  long ch = input();
  Debug_action act = KEYBINDINGS.bound_to_debug_key(ch);

  switch (act) {
    case DEBUG_ACTION_NULL:
      add_msg("<c=dkgray>Never mind.<c=/>");
      break;

    case DEBUG_ACTION_CREATE_ITEM: {
      std::string name = string_input_popup("Item name (partial names OK):");
      Item_type* type = ITEM_TYPES.lookup_partial_name(name);
      if (!type) {
        add_msg("<c=dkgray>'%s' did not match any items.<c=/>", name.c_str());
      } else {
        Item spawned(type);
        spawned.prep_for_generation();
        if (!aboard || !player->add_item(spawned)) {   // aboard: into your pack
          map->add_item(spawned, player->pos);
        }
        add_msg("Spawned %s (UID %d, next UID %d).",
                spawned.get_name_indefinite().c_str(), spawned.get_uid(),
                next_item_uid);
      }
    } break;

    case DEBUG_ACTION_BUILD_MAP: {
      std::string name = string_input_popup("Map layout name:");
      Mapgen_spec* spec = MAPGEN_SPECS.lookup_name(name);
      if (spec) {
        Submap* sm = map->get_testing_submap();
        if (sm) {
          spec->prepare();
          sm->clear_items();
          sm->generate(spec);
        } else {
          add_msg("Map::get_testing_submap() return NULL???");
        }
      } else {
        add_msg("<c=dkgray>Layout '%s' does not exist.", name.c_str());
      }
    } break;

    case DEBUG_ACTION_MAP_INFO:
      add_msg(map->get_center_submap()->get_spec_name().c_str());
      break;

    case DEBUG_ACTION_PLACE_FIELD: {
      std::string name = string_input_popup("Field type (partial name OK):");
      Field_type* type = FIELDS.lookup_partial_name(name);
      if (!type) {
        add_msg("<c=dkgray>'%s' did not match any fields.<c=/>", name.c_str());
      } else {
        Tripoint pos = target_selector();
        map->add_field(type, pos, "Magic");
      }
    } break;

    case DEBUG_ACTION_CLEAR_ITEMS:
      map->clear_items();
      add_msg("Items cleared.  Note; this may cause a crash if there were \
active items!");
      break;

    case DEBUG_ACTION_SPAWN_MONSTER: {
      std::string name = string_input_popup("Monster name (partial names OK):");
      Monster_type* type = MONSTER_TYPES.lookup_partial_name(name);
      if (!type) {
        add_msg("<c=dkgray>'%s' did not match any monsters.<c=/>",
                name.c_str());
      } else {
        Monster* mon = new Monster(type);
        mon->pos = target_selector();
        entities.add_entity(mon);
      }
    } break;

    case DEBUG_ACTION_MONSTER_PATH:
      if (!entities.empty()) {
        Entity* ent = *(entities.instances.begin());
        Monster* mon = static_cast<Monster*>(ent);
        mon->make_plans();
        std::stringstream path_info;
        path_info << "Monster: " << mon->pos.str() << std::endl;
        path_info << "You: " << player->pos.str() << std::endl;
        std::vector<Tripoint> path = mon->plan.path.get_points();
        path_info << "Path: (" << mon->plan.path.get_points().size() << ") " <<
                     std::endl;
        for (int i = 0; i < path.size(); i++) {
          path_info << path[i].str() << " => ";
        }
        popup(path_info.str().c_str());
      }
      break;

    case DEBUG_ACTION_MEMORY_INFO:
      popup("Submaps: %s\nSizeof(Submap): %d\nEntities: %d",
            SUBMAP_POOL.all_size().c_str(), sizeof(Submap),
            entities.instances.size());
      break;

    case DEBUG_ACTION_PLACE_BONUS: {
      Point p = map->get_center_point();
      p = worldmap->get_point(p.x, p.y);
      worldmap->add_bonus(p.x, p.y, true);  // true == debug on
    } break;

    case DEBUG_ACTION_GAIN_XP:
      player->gain_experience(100);
      break;

    case DEBUG_ACTION_REVEAL_CHART:            // test mode: chart everything
      ensure_chart();
      chart.assign(WORLDMAP_SIZE * WORLDMAP_SIZE, 1);
      for (int s = 0; s < worldmap->history.settlements.size(); s++) {
        know_harbor(s);
      }
      add_msg("The whole sea is charted.");
      break;

    case DEBUG_ACTION_WEATHER: {             // test mode: set the weather
      int wn = int_input_popup("Weather 0-7 (clear cloudy fog drizzle rain thunder snow blizzard):");
      if (wn >= 0 && wn < WEATHER_MAX) {
        weather = (wn == WEATHER_SNOW) ? WEATHER_RAIN : (wn == WEATHER_BLIZZARD) ?
                  WEATHER_THUNDER : wn;      // snow is rain in the cold
        weather_until = time.get_turn() + HOURS(6);
        add_msg("(debug) %s, %d C.", weather_name(weather_now()).c_str(),
                (int)air_temperature());
      }
    } break;

    case DEBUG_ACTION_TIME_SKIP: {           // test mode: move the clock on
      int hours = int_input_popup("Hours to skip (480 = a season):");
      if (hours > 0) {
        time += HOURS(hours);
        weather_until = 0;                   // fresh weather for the new day
        add_msg("(debug) It is now %s.", time.get_text().c_str());
      }
    } break;

    case DEBUG_ACTION_TELEPORT: {            // test mode: skip a long sail
      std::string where = string_input_popup("Go where? (story, home, storm, a harbor, x,y):");
      Point wt = debug_place(where);
      if (wt.x < 0) {
        add_msg("Nowhere called '%s'.", where.c_str());
      } else {
        debug_teleport(wt);
      }
    } break;

    case DEBUG_ACTION_STORY_STEP: {          // test mode: finish this chapter
      bool found = false;
      for (int i = 0; i < quests.size(); i++) {
        if (quests[i].story) {
          Quest q = quests[i];
          quests.erase(quests.begin() + i);
          pay_quest(q, "(debug)");
          found = true;
          break;
        }
      }
      if (!found && story_chapter >= 1 && story_chapter <= 5) {
        Quest q;
        std::string title;
        if (story_chapter == 1 && story_target == -1) story_pick_targets();
        if (make_story_quest(story_chapter, q, title)) {
          pay_quest(q, "(debug)");
        } else {
          story_chapter++;
        }
      }
    } break;

    case DEBUG_ACTION_SPAWN_MERCHANT: {      // test mode: a lugger close by
      int kind = int_input_popup("Ship 0-4 (fishing trader patrol nomad bandit), 7 empty, 8 crate, 9 lugger, 6 gunboat:");
      if (kind == 8) {                       // a floating crate off the side
        Tripoint p = find_sea_spot(2, 3);
        Furniture_type* ft = FURNITURE_TYPES.lookup_name("floating crate");
        if (p.x != -1 && ft) {
          Furniture f;
          f.set_type(ft);
          f.set_uid(get_furniture_uid());
          map->add_furniture(f, p);
          add_msg("(debug) A crate bobs alongside.");
        }
        break;
      }
      if (kind == 6) kind = SHIP_KIND_MAX;     // debug_spawn_ship: the gunboat
      if (kind >= 0 && kind <= SHIP_KIND_MAX) {
        add_msg(debug_spawn_ship(kind) ? "(debug) A ship appears." : "(debug) No room.");
        break;
      }
      if (kind == 7) {                       // an empty fishing boat
        if (debug_spawn_ship(SHIP_FISHER)) {
          int id = next_ship_id - 1;
          std::vector<int> crew = ships[id].crew;
          for (int c = 0; c < crew.size(); c++) {
            Entity* e = entities.lookup_uid(crew[c]);
            if (e) e->dead = true;
          }
          add_msg("(debug) An empty boat appears.");
        }
        break;
      }
      int owner = merchant_owner(player_world_tile());
      if (owner != -1 && spawn_merchant(owner, true)) {
        add_msg("(debug) A merchant lugger appears.");
      }
    } break;

    default:
      add_msg("Nothing coded for %s yet.", debug_action_name(act).c_str());
  }
}

void Game::pickup_items(Tripoint pos)
{
// TODO: don't ignore z?
  pickup_items(pos.x, pos.y);
}

void Game::pickup_items(Point pos)
{
  pickup_items(pos.x, pos.y);
}

void Game::pickup_items(int posx, int posy)
{
  if (map->has_flag(TF_SEALED, posx, posy)) {
    add_msg("<c=ltred>That %s is sealed; you cannot retrieve items there.<c=/>",
            map->get_name(posx, posy).c_str());
    return;
  }
  if (!w_hud) {
    debugmsg("pickup_items() - w_hud is NULL!");
    return;
  }

  cuss::interface i_pickup;
  if (!i_pickup.load_from_file(CUSS_DIR + "/i_pickup.cuss")) {
    return;
  }

  std::vector<Item> *available = map->items_at(posx, posy);
  if (!available || available->empty()) {
    return;
  }
// Snakeskin: identical things in a pile make one line ("2x log").  A letter
// takes the lot (or puts it back); a number before it ("1a") takes that many.
  std::vector<std::vector<int> > groups;
  std::vector<std::string> gname;
  for (int i = 0; i < available->size(); i++) {
    Item &it = (*available)[i];
    std::string n = it.get_name_full();
    int g = -1;
    if (it.contents.empty()) {
      for (int k = 0; k < groups.size() && g < 0; k++) {
        Item &o = (*available)[groups[k][0]];
        if (gname[k] == n && o.get_name() == it.get_name() && o.contents.empty()) g = k;
      }
    }
    if (g < 0) {
      groups.push_back(std::vector<int>());
      gname.push_back(n);
      g = groups.size() - 1;
    }
    groups[g].push_back(i);
  }
  std::vector<int> picked(groups.size(), 0);
  const std::string LETTERS = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";

  int offset = 0;
  cuss::element *ele_list_items = i_pickup.find_by_name("list_items");
  if (!ele_list_items) {
    debugmsg("No element 'list_items' in i_pickup.cuss");
    return;
  }
  int offset_size = ele_list_items->sizey;
  std::string qty;
  auto group_weight = [&](int g, int n) {
    int w = 0;
    for (int k = 0; k < n && k < groups[g].size(); k++) w += (*available)[groups[g][k]].get_weight();
    return w;
  };
  auto group_volume = [&](int g, int n) {
    int v = 0;
    for (int k = 0; k < n && k < groups[g].size(); k++) v += (*available)[groups[g][k]].get_volume();
    return v;
  };
  i_pickup.set_data("weight_current", player->current_weight());
  i_pickup.set_data("weight_maximum", player->maximum_weight());
  i_pickup.set_data("volume_current", player->current_volume());
  i_pickup.set_data("volume_maximum", player->maximum_volume());

  bool done = false;
  while (!done) {
    int weight_after = player->current_weight(), volume_after = player->current_volume();
    for (int g = 0; g < groups.size(); g++) {
      weight_after += group_weight(g, picked[g]);
      volume_after += group_volume(g, picked[g]);
    }
    i_pickup.clear_data("list_items" );
    i_pickup.clear_data("list_weight");
    i_pickup.clear_data("list_volume");
    for (int g = offset * offset_size;
         g < (offset + 1) * offset_size && g < groups.size(); g++) {
      int n = groups[g].size();
      bool some = picked[g] > 0;
      std::stringstream ss;
      ss << "<c=" << (some ? "green" : "ltgray") << ">" <<
            (g < LETTERS.size() ? LETTERS[g] : ' ') <<
            (picked[g] == 0 ? " - " : picked[g] == n ? " + " : " # ");
      if (n > 1) ss << n << "x ";
      ss << gname[g];
      if (some && picked[g] < n) ss << " (" << picked[g] << ")";
      ss << "<c=/>";
      i_pickup.add_data("list_items", ss.str());
      int shown = some ? picked[g] : n;
      i_pickup.add_data("list_weight", std::string(some ? "<c=green>" : "<c=ltgray>") +
                        itos(group_weight(g, shown)) + "<c=/>");
      i_pickup.add_data("list_volume", std::string(some ? "<c=green>" : "<c=ltgray>") +
                        itos(group_volume(g, shown)) + "<c=/>");
    }
    i_pickup.set_data("weight_after",   weight_after);
    i_pickup.set_data("volume_after",   volume_after);
    i_pickup.draw(w_hud);
    if (!qty.empty()) {
      w_hud->putstr_raw(1, 0, c_yellow, c_black, "Take " + qty + " of: ");
      w_hud->refresh();
    }
    long ch = getch();
    if (ch == ERR) continue;
    size_t li = (ch >= 0 && ch < 256) ? LETTERS.find((char)ch) : std::string::npos;
    if (ch >= '0' && ch <= '9' && qty.size() < 4) {
      qty += (char)ch;
    } else if (li != std::string::npos && li < groups.size()) {
      int n = groups[li].size();
      if (!qty.empty()) {
        picked[li] = std::max(0, std::min(n, atoi(qty.c_str())));
      } else {
        picked[li] = picked[li] > 0 ? 0 : n;
      }
      qty = "";
    } else if (ch == ',') {                       // everything / nothing
      bool all = true;
      for (int g = 0; g < groups.size(); g++) all = all && picked[g] == groups[g].size();
      for (int g = 0; g < groups.size(); g++) picked[g] = all ? 0 : groups[g].size();
    } else if (ch == '<' && offset > 0) {
      offset--;
    } else if (ch == '>' && groups.size() > (offset + 1) * offset_size) {
      offset++;
    } else if (ch == KEY_ESC) {
      if (!qty.empty()) { qty = ""; continue; }
      return;
    } else if (ch == '\n' || ch == '\r') {
      done = true;
    } else if (ch == KEY_BACKSPACE || ch == 8) {
      if (!qty.empty()) qty.erase(qty.size() - 1);
    }
  }
  std::vector<bool> pick_up(available->size(), false);
  for (int g = 0; g < groups.size(); g++) {
    for (int k = 0; k < picked[g]; k++) pick_up[groups[g][k]] = true;
  }
// TODO: Code for multi-turn pickup
  std::vector<Item> items_gotten;
  std::vector<bool> actually_got_it;
  for (int i = 0; i < available->size(); i++) {
    if (pick_up[i]) {
      items_gotten.push_back( (*available)[i] );
      if (player->add_item( (*available)[i] )) {
        actually_got_it.push_back(true);
      } else {
        actually_got_it.push_back(false);
      }
    } else {
      actually_got_it.push_back(false);
    }
  }

  for (int i = 0; i < actually_got_it.size(); i++) {
    if (actually_got_it[i]) {
      available->erase(available->begin() + i);
      actually_got_it.erase(actually_got_it.begin() + i);
      i--;
    }
  }
  if (items_gotten.empty()) {
    return;
  }

// (Player::add_item says "You pick up ..." for each thing)
  
}

extern Tripoint SCRIPT_VIEW;         // tiles.cpp: absolute view centre, or x < 0

// Snakeskin: while looking, the view follows the cursor; put it back after
struct Look_view_guard
{
  Tripoint old;
  Look_view_guard() : old(SCRIPT_VIEW) { }
  ~Look_view_guard() { SCRIPT_VIEW = old; }
};

Tripoint Game::target_selector(int startx, int starty, int range,
                               bool target_entities, bool show_path)
{
  std::vector<Tripoint> path = path_selector(startx, starty, range,
                                             target_entities, show_path);
  if (path.empty()) {
    return Tripoint(-1, -1, -1);
  }
  return path.back();
}

std::vector<Tripoint> Game::path_selector(int startx, int starty, int range,
                                          bool target_entities, bool show_path)
{
  std::vector<Tripoint> ret;
  if (!player) {
    return ret;
  }
  if (startx == -1 || starty == -1) {
    startx = player->pos.x;
    starty = player->pos.y;
  }

  Look_view_guard view_guard;
// Snakeskin: aiming at something past the edge of the view pans the view to
// it (tiles only), and back when you're done
  auto pan_to = [&](Tripoint t) {
    if (!(TILES_MODE && tiles_ready())) return;
    int cols, rows;
    view_cells(cols, rows);
    Tripoint vc = player->pos;
    int mx = std::min(2, cols / 4), my = std::min(2, rows / 4);
    if (t.x < vc.x - cols / 2 + mx) vc.x = t.x + cols / 2 - mx;
    if (t.x > vc.x + (cols - 1) / 2 - mx) vc.x = t.x - (cols - 1) / 2 + mx;
    if (t.y < vc.y - rows / 2 + my) vc.y = t.y + rows / 2 - my;
    if (t.y > vc.y + (rows - 1) / 2 - my) vc.y = t.y - (rows - 1) / 2 + my;
    SCRIPT_VIEW = (vc == player->pos) ? view_guard.old : to_absolute(vc);
  };
  int minx, miny, maxx, maxy;
  if (range == -1) {  // Range defaults to -1, "no limit"
    range = 9999;
  }
  range = std::min(range, under_roof(player->pos) ? light_no_weather() : get_light_level());
  minx = startx - range;
  miny = starty - range;
  maxx = startx + range;
  maxy = starty + range;

  Tripoint target(startx, starty, player->pos.z);
  std::vector<Tripoint> target_list;
  std::vector<int> target_range;
  int target_index = 0;
  if (target_entities) {
// Set up list of targets.
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end();
         it++) {
      Entity* ent_target = (*it);
      int ent_range = rl_dist(player->pos, ent_target->pos);
      if (ent_target != player && ent_range <= range &&
          player->is_enemy(ent_target) && player->can_sense(ent_target) &&
          !(ent_target->is_monster() &&            // Snakeskin: not peaceful townsfolk
            !static_cast<Monster*>(ent_target)->is_enemy(player))) {
// They should be included; figure out where to place them in the list
        bool found = false;
        for (int i = 0; !found && i < target_range.size(); i++) {
          if (target_range[i] > ent_range) {
            found = true;
            target_range.insert(target_range.begin() + i, ent_range);
            target_list.insert(target_list.begin() + i, ent_target->pos);
          }
        }
        if (!found) { // Stick them on the end
          target_range.push_back(ent_range);
          target_list.push_back(ent_target->pos);
        }
      }
    }
    if (last_target == -1) {  // No previous target to snap to, pick the closest
      Entity* new_target = target_list.empty() ? NULL :   // Snakeskin: the nearest enemy, never a bystander
                          entities.entity_at(target_list[0]);
      if (new_target) { // It'll be NULL if no one is in range
        target = new_target->pos;
        bool found = false;
        for (int i = 0; !found && i < target_list.size(); i++) {
          if (target == target_list[i]) {
            found = true;
            target_index = i;
          }
        }
      }
    } else {
      Entity* old_target = entities.lookup_uid(last_target);
// It'll be NULL if the old target's dead, etc.
      if (old_target && player->can_sense(old_target)) {
        target = old_target->pos;
        bool found = false;
        for (int i = 0; !found && i < target_list.size(); i++) {
          if (target == target_list[i]) {
            found = true;
            target_index = i;
          }
        }
      } else {
// Reset last_target
        last_target = -1;
        Entity* new_target = target_list.empty() ? NULL :   // Snakeskin: the nearest enemy, never a bystander
                          entities.entity_at(target_list[0]);
        if (new_target) { // It'll be NULL if no one is in range
          target = new_target->pos;
          bool found = false;
          for (int i = 0; !found && i < target_list.size(); i++) {
            if (target == target_list[i]) {
              found = true;
              target_index = i;
            }
          }
        }
      }
    }
  }

// First draw; we need to draw the path since we might auto-target
  ret = map->line_of_sight(player->pos, target);
  pan_to(target);
  draw_selector(ret, target, show_path, minx, miny, maxx, maxy);
  if (aiming_gun) draw_aim_info(target);

  while (true) {
    long ch = input();
    bool redraw = false;
    if (ch == KEY_ESC || ch == 'q' || ch == 'Q') {
      return std::vector<Tripoint>();
    } else if (aiming_gun && (ch == 's' || ch == 'f' || ch == 'p')) {
      aim_mode = (ch == 's') ? 0 : (ch == 'p') ? 2 : 1;   // Snakeskin: how you fire
      if (ret.empty()) ret.push_back(target);
      return ret;

    } else if ((ch == '<' || ch == '-') && !target_list.empty()) {
      target_index--;
      if (target_index < 0) {
        target_index = target_list.size() - 1;
      }
      target = target_list[target_index];
      redraw = true;

    } else if ((ch == '>' || ch == '+' || ch == '=') && !target_list.empty()) {
      target_index++;
      if (target_index >= target_list.size()) {
        target_index = 0;
      }
      target = target_list[target_index];
      redraw = true;

    } else if (ch == '\n') {
      return ret;

    } else {
      Point p = input_direction(ch);
      if (p.x == 0 && p.y == 0) {
        return ret; // Return our path on hitting "pause"
      } else if (p.x != -2 && p.y != -2) {
        target += p;
// Ensure we're still in-range
        if (target.x < minx) {
          target.x = minx;
        }
        if (target.y < miny) {
          target.y = miny;
        }
        if (target.x > maxx) {
          target.x = maxx;
        }
        if (target.y > maxy) {
          target.y = maxy;
        }
        redraw = true;
      }
    }

    if (redraw) {
      ret = map->line_of_sight(player->pos, target);
      pan_to(target);
      draw_selector(ret, target, show_path, minx, miny, maxx, maxy);
      if (aiming_gun) draw_aim_info(target);
    }
  }
}

// Snakeskin: the chance a shot lands on the tile you aim at, by trying the
// shot's spread a few hundred times (shot: any pellet)
int Game::hit_chance(int range, int mode)
{
  Ranged_attack att = player->preview_fire();
  if (att.range <= 0) return 0;
  const float spread[3] = { 1.6f, 1.0f, 0.55f };
  att.variance_mult *= spread[std::max(0, std::min(2, mode))];
  if (range < 1) range = 1;
  const int N = 400;
  double total = 0;
  for (int i = 0; i < N; i++) {
    double missed = range * tan(att.roll_variance() * PI / 1800);
    int off = int(missed);
    if (off >= 1) continue;
    double fine = 100 * (missed - off);
    double p = std::max(0.0, std::min(1.0, (101.0 - fine) / 101.0));
    if (att.pellets > 1) p = 1.0 - pow(1.0 - p, att.pellets);
    total += p;
  }
  int pct = (int)(total * 100 / N + 0.5);
  return std::max(0, std::min(99, (pct + 2) / 5 * 5));
}

// The aiming panel over the map: the gun, its condition and damage, the
// target, and what each way of firing costs and how likely it is to hit
void Game::draw_aim_info(Tripoint target)
{
  Ranged_attack att = player->preview_fire();
  int d = rl_dist(player->pos, target);
  Entity* ent = entities.entity_at(target);
  std::stringstream l1, l2;
  l1 << player->weapon.get_name() << " (" << player->weapon.condition_word() << ") " <<
        att.damage[DAMAGE_PIERCE] << "dmg";
  if (att.pellets > 1) l1 << "x" << att.pellets;
  l1 << " r" << att.range << " - ";
  if (ent && ent != player && player->can_sense(ent)) {
    l1 << ent->get_name() << ", ";
  }
  l1 << d;
  if (d > att.range) l1 << " (out of range)";
  int ap = player->weapon.time_to_fire();
  const float time[3] = { 0.6f, 1.0f, 2.0f };
  const char* key[3] = { "s snap", "f aimed", "p precise" };
  for (int m = 0; m < 3; m++) {
    l2 << key[m] << " " << (int)(ap * time[m]) << "ap " << hit_chance(d, m) << "%";
    if (m < 2) l2 << "  ";
  }
  std::string a = l1.str(), b = l2.str();
  if (TILES_MODE && tiles_ready() && pixel_screen_ok()) {
    int fw, fh;
    get_font_size(fw, fh);
    int wdt = (int)(std::max(a.size(), b.size()) + 2) * fw;
    tiles_fill(0, 0, wdt, 2 * fh + 6, 0x000000);
    tiles_text(fw, 2, a.c_str(), 0xE0E0E0, false);
    tiles_text(fw, fh + 4, b.c_str(), 0xA0FFA0, false);
    present_screen();
  } else {
    w_map->putstr_n(0, 0, c_white, c_black, w_map->sizex(), "%s", a.c_str());
    w_map->putstr_n(0, 1, c_ltgreen, c_black, w_map->sizex(), "%s", b.c_str());
    w_map->refresh();
  }
}

// Snakeskin: what x does to a tile next to you - pick up, use the job board,
// or say what's there.
void Game::examine_tile(Tripoint examine)
{
// Can't pick up items if we're sealed
  if (map->has_flag(TF_SEALED, examine)) {
    add_msg("<c=dkgray>That %s is sealed; you cannot retrieve items \
there.<c=/>", map->get_name(examine).c_str());

  } else if (map->item_count(examine) > 0) {
    pickup_items(examine);
  }

  Furniture* furn = map->furniture_at(examine);
  if (furn && furn->get_name() == "job board" && port_here() != -1) {
    port_menu(port_here());
    erase();
    return;
  }
  std::stringstream description;
  description << "That is " << map->get_name_indefinite(examine) << ".";
  if (map->furniture_at(examine)) {
    description << "  You can drag it using the <c=yellow>grab<c=/> " <<
                   "command (<c=yellow>" <<
                   KEYBINDINGS.describe_bindings_for(IACTION_GRAB) <<
                   "<c=/>).";
  }
  add_msg(description.str());
}

namespace {
std::string health_word(Monster* mon)
{
  if (mon->max_hp <= 0) return "";
  int pct = mon->current_hp * 100 / mon->max_hp;
  if (pct >= 100) return "unhurt";
  if (pct > 66)   return "scratched";
  if (pct > 33)   return "hurt";
  if (pct > 10)   return "badly hurt";
  return "almost dead";
}

std::string compass(int dx, int dy)
{
  if (dx == 0 && dy == 0) return "here";
  std::string d;
  if (dy < 0) d += "N";
  if (dy > 0) d += "S";
  if (dx > 0) d += "E";
  if (dx < 0) d += "W";
  int dist = std::max(abs(dx), abs(dy));
  std::stringstream ss;
  ss << dist << " " << d;
  return ss.str();
}
}

// Is a map position inside the map view (tiles or text)?
bool Game::in_view(Tripoint pos)
{
  int cols, rows;
  view_cells(cols, rows);
  int minx = player->pos.x - cols / 2, miny = player->pos.y - rows / 2;
  return pos.x >= minx && pos.y >= miny && pos.x < minx + cols &&
         pos.y < miny + rows;
}

// Lines describing a map tile, for the look cursor
std::vector<std::string> Game::describe_tile(Tripoint pos, int range)
{
  std::vector<std::string> ret;
  std::string where = "<c=dkgray>[" + compass(pos.x - player->pos.x,
                                              pos.y - player->pos.y) + "]<c=/> ";
  if (!map->senses(player->pos, pos, sight_to(pos), SENSE_SIGHT)) {
    ret.push_back(where + "<c=dkgray>You can't see there.<c=/>");
    return ret;
  }
  std::string what = "<c=white>" + map->get_name(pos) + "<c=/>";
  Furniture* furn = map->furniture_at(pos);
  if (furn) {
    what += ", <c=yellow>" + furn->get_name() + "<c=/>";
  }
  Tile* t = map->get_tile(pos);
  if (t && t->field.is_valid()) {
    what += ", <c=ltred>" + t->field.get_name() + "<c=/>";
  }
// Your boat
  Tripoint deck = to_local(boat.pos);
  if (boat.exists && deck.z == pos.z) {
    int half = boat.length / 2;
    for (int i = -half; i <= half; i++) {
      if (pos.x == deck.x + boat.headx * i && pos.y == deck.y + boat.heady * i) {
        what += ", <c=ltblue>your " + std::string(BOAT_CLASSES[boat.cls].name) +
                " " + boat.name + (i == half ? " (bow)" :
                                   i == -half ? " (stern)" : "") + "<c=/>";
        break;
      }
    }
  }
// Snakeskin: how hard the going is (and what it does to a fight there)
  {
    int mc = map->move_cost(pos);
    std::string go;
    if (mc <= 0) go = "<c=dkgray>impassable<c=/>";
    else {
      int pct = mc;
      nc_color c = mc <= 100 ? c_ltgreen : mc < 200 ? c_yellow : mc < 300 ? c_ltred : c_red;
      go = "<c=dkgray>movement cost<c=/> <c=" + color_tag(c) + ">" + std::to_string(pct) + "%<c=/>";
      int foot = mc <= 120 ? 0 : mc < 200 ? 1 : mc < 300 ? 2 : 3;
      if (foot > 0) {
        go += "<c=dkgray>, poor footing (-" + std::to_string(foot) + " to fight)<c=/>";
      }
    }
    ret.push_back(where + what);
    ret.push_back(go);
  }
  Entity* ent = entities.entity_at(pos);
  if (ent && ent->is_player()) {
    ret.push_back("That's you.");
  } else if (ent) {
    std::string line = "<c=ltgreen>" + ent->get_name() + "<c=/>";
    if (ent->is_monster()) {
      Monster* mon = static_cast<Monster*>(ent);
      std::string doing = mon->asleep ? "asleep" : routine_text(mon);
      line += " (" + health_word(mon) + (doing.empty() ? "" : ", " + doing) + ")";
    }
    bool hostile = ent->is_monster() ?
                   static_cast<Monster*>(ent)->is_enemy(player) :
                   player->is_enemy(ent);
    if (hostile) {
      line += " - <c=ltred>hostile<c=/>";
    } else if (is_islander(ent)) {
      line += " - <c=ltgreen>friendly<c=/>";
    }
    ret.push_back(line);
  }
  if (t && !t->items.empty()) {
    std::stringstream ss;
    if (t->items.size() == 1) {
      ss << "On the ground: " << t->items[0].get_name_full();
    } else {
      ss << t->items.size() << " items: ";
      for (int i = 0; i < t->items.size() && i < 4; i++) {
        if (i) ss << ", ";
        ss << t->items[i].get_name();
      }
      if (t->items.size() > 4) ss << "...";
    }
    ret.push_back(ss.str());
  }
  return ret;
}

// x / X / ;: move a cursor over anything in view and see what it is.  With
// x, Enter on a tile next to you does what examining always did.

void Game::look_around(bool examine, bool talk)
{
  if (!player || !map || !w_map) {
    return;
  }
  Look_view_guard view_guard;
// Snakeskin: the cursor goes as far as the view would show zoomed all the
// way out, and the view pans to follow it
  int far_cols, far_rows;
  view_cells(far_cols, far_rows);
  if (TILES_MODE && tiles_ready()) {
    int fw, fh;
    get_font_size(fw, fh);
    far_cols = std::max(far_cols, w_map->sizex() * fw / 12);
    far_rows = std::max(far_rows, w_map->sizey() * fh / 12);
  }
  Tripoint vc = player->pos;           // the view's centre
  bool panned = false;
  Tripoint cur = player->pos;
  int range = player->sight_range(get_light_level());
  int target_index = -1;
  if (talk) {         // start on the nearest islander you can see
    int best = 999;
    Entity* nearest = NULL;
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      Entity* e = *it;
      if (is_islander(e) && e->pos.z == player->pos.z &&
          player->can_sense(e) && rl_dist(player->pos, e->pos) < best) {
        best = rl_dist(player->pos, e->pos);
        cur = e->pos;
        nearest = e;
      }
    }
    if (!nearest) {
      if (stranded()) {
        hail_for_help();                     // no boat, nobody about: shout and wave
      } else {
        add_msg("There's nobody in sight to talk to.");
      }
      return;
    }
// Snakeskin: someone you can see but who's past the edge of the view -
// call out to them rather than leaving the cursor nowhere near
    if (!in_view(nearest->pos)) {
      if (static_cast<Monster*>(nearest)->angry || people_hostile_at(nearest->pos)) {
        add_msg("%s isn't in a talking mood.",
                capitalize(nearest->get_name_to_player()).c_str());
      } else {
        talk_to_islander(nearest);
        player->use_ap(100);
      }
      return;
    }
  }
  while (true) {
    int cols, rows;
    view_cells(cols, rows);
    int minx = player->pos.x - far_cols / 2, miny = player->pos.y - far_rows / 2;
    if (cur.x < minx) cur.x = minx;
    if (cur.y < miny) cur.y = miny;
    if (cur.x >= minx + far_cols) cur.x = minx + far_cols - 1;
    if (cur.y >= miny + far_rows) cur.y = miny + far_rows - 1;
// Pan just enough to keep the cursor a couple of cells inside the view
// (tiles only: the text map works out what you see from its centre)
    int mx = std::min(2, cols / 4), my = std::min(2, rows / 4);
    if (!(TILES_MODE && tiles_ready())) mx = my = -10000;
    if (cur.x < vc.x - cols / 2 + mx) vc.x = cur.x + cols / 2 - mx;
    if (cur.x > vc.x + (cols - 1) / 2 - mx) vc.x = cur.x - (cols - 1) / 2 + mx;
    if (cur.y < vc.y - rows / 2 + my) vc.y = cur.y + rows / 2 - my;
    if (cur.y > vc.y + (rows - 1) / 2 - my) vc.y = cur.y - (rows - 1) / 2 + my;
    panned = panned || !(vc == player->pos);
    if (panned) {
      SCRIPT_VIEW = to_absolute(vc);
    }

    bool tiles = (TILES_MODE && tiles_ready());
    if (tiles) {
      tile_overlays.clear();
      tile_path.clear();
      w_map->clear();
      w_map->refresh();
      tile_cursor_on = true;
      tile_cursor = cur;
      draw_tiles_view();
    } else {
      map->draw(w_map, &entities, player->pos, range);
      draw_boat();
      map->draw_tile(w_map, &entities, cur.x, cur.y, player->pos.x,
                     player->pos.y, true);
    }
// Text panel at the top or bottom, away from the cursor
    std::vector<std::string> lines = describe_tile(cur, range);
    std::string keys = "<c=dkgray>move: cursor  Tab: next creature  ";
    Entity* under = entities.entity_at(cur);
    bool can_talk = (under && is_islander(under) &&
                     map->senses(player->pos, cur, sight_to(cur), SENSE_SIGHT));
    if (can_talk) {
      keys += "<c=yellow>t<c=dkgray>: talk  ";
    }
    if (talk && can_talk) {
      keys += "<c=yellow>Enter<c=dkgray>: talk";
    } else if (examine && rl_dist(cur, player->pos) <= 1) {
      keys += "<c=yellow>x/Enter<c=dkgray>: examine";
    } else {
      keys += "Enter: details";
    }
    keys += "  Esc: done<c=/>";
    lines.push_back(keys);
    int h = lines.size() + 1;
    int top = (cur.y >= vc.y) ? 0 : w_map->sizey() - h;
    w_map->clear_area(0, top, w_map->sizex() - 1, top + h - 1);
    for (int i = 0; i < lines.size(); i++) {
      w_map->putstr_n(1, top + i + (top == 0 ? 0 : 1), c_ltgray, c_black,
                      w_map->sizex() - 2, "%s", lines[i].c_str());
    }
    w_map->refresh();

    long ch = input();
    if (ch == KEY_ESC || ch == 'q' || ch == 'Q' || ch == ' ') {
      break;
    }
    if (ch == '\t') {        // next creature you can see, nearest first
      std::vector<Entity*> seen;
      for (std::list<Entity*>::iterator it = entities.instances.begin();
           it != entities.instances.end(); it++) {
        Entity* e = *it;
        if (e != player && e->pos.z == player->pos.z && player->can_sense(e) &&
            abs(e->pos.x - player->pos.x) <= far_cols / 2 &&
            abs(e->pos.y - player->pos.y) <= far_rows / 2) {
          int d = rl_dist(player->pos, e->pos);
          int k = 0;
          while (k < seen.size() && rl_dist(player->pos, seen[k]->pos) <= d) k++;
          seen.insert(seen.begin() + k, e);
        }
      }
      if (!seen.empty()) {
        target_index = (target_index + 1) % seen.size();
        cur = seen[target_index]->pos;
      }
      continue;
    }
    Point p = input_direction(ch);
    bool confirm = (ch == '\n' || ch == '\r' || (examine && ch == 'x') ||
                    (p.x == 0 && p.y == 0));
// Talk to whoever's under the cursor, if they're close enough to hear
    if (can_talk && (ch == 't' || ch == 'c' || (talk && confirm))) {
      tile_cursor_on = false;
      int d = rl_dist(player->pos, cur);
      if (d > 15) {
        add_msg("%s is too far off to hear you.",
                under->get_name_to_player().c_str());
      } else if (static_cast<Monster*>(under)->is_enemy(player)) {
        add_msg("<c=ltred>%s isn't in a talking mood.<c=/>",
                under->get_name_to_player().c_str());
      } else {
        if (d > 3) {
          add_msg("You call out to %s.", under->get_name_to_player().c_str());
        }
        talk_to_islander(under);
        player->use_ap(100);
      }
      return;
    }
    if (confirm) {
      if (examine && rl_dist(cur, player->pos) <= 1) {
        tile_cursor_on = false;
        examine_tile(cur);
        return;
      }
      std::vector<std::string> d = describe_tile(cur, range);
      for (int i = 0; i < d.size(); i++) {
        add_msg("%s", d[i].c_str());
      }
      break;
    }
    if (p.x != -2 && p.y != -2) {
      cur += p;
    }
  }
  tile_cursor_on = false;
}

// Draw the targeting selector: the path, and the target under a cursor
void Game::draw_selector(std::vector<Tripoint> &path, Tripoint target,
                         bool show_path, int minx, int miny, int maxx, int maxy)
{
  if (TILES_MODE && tiles_ready()) {
    tile_path.clear();
    if (show_path) {
      for (int i = 0; i < path.size(); i++) {
        tile_path.insert(path[i].x * 100000 + path[i].y);
      }
    }
    tile_cursor_on = true;
    tile_cursor = target;
    draw_tiles_view();
    return;
  }
  map->draw_area(w_map, &entities, player->pos, minx, miny, maxx, maxy);
  if (show_path) {
    for (int i = 0; i < path.size(); i++) {
      map->draw_tile(w_map, &entities, path[i].x, path[i].y,
                     player->pos.x, player->pos.y, true); // true==inverted
    }
  } else if (!path.empty()) {
    map->draw_tile(w_map, &entities, path.back().x, path.back().y,
                   player->pos.x, player->pos.y, true);
  }
  Entity* ent_targeted = entities.entity_at(target);
  if (ent_targeted) {
    w_map->putglyph(w_map->sizex() / 2 - player->pos.x + target.x,
                    w_map->sizey() / 2 - player->pos.y + target.y,
                    ent_targeted->get_glyph().invert());
  } else {
    w_map->putglyph(w_map->sizex() / 2 - player->pos.x + target.x,
                    w_map->sizey() / 2 - player->pos.y + target.y,
                    glyph('*', c_red, c_black));
  }
  w_map->refresh();
}

int Game::get_item_uid()
{
  return next_item_uid++;
}

int Game::get_furniture_uid()
{
  return next_furniture_uid++;
}

bool Game::minute_timer(int minutes)
{
  if (minutes <= 0) {
    return true;
  }
  int turns = (minutes * 60) / SECONDS_IN_TURN;
  return turn_timer(turns);
}

bool Game::turn_timer(int turns)
{
  if (turns <= 0) {
    return true;
  }
  return (time.get_turn() % turns == 0);
}

// Snakeskin: daylight, or none at all below the ground (you feel your way
// one step at a time without a lamp or a fire)
int Game::ambient_light()
{
  if (player && player->pos.z < 0) {
    return 1;
  }
  return time.get_light_level();
}

int Game::light_no_weather()
{
  return std::max(ambient_light(), temp_light_level);
}

// Walls, doors and windows: what shuts a room in
static bool room_edge(const std::string &n)
{
  if (n.find("short") != std::string::npos || n.find("half") != std::string::npos) return false;
  return n.find("wall") != std::string::npos || n.find("door") != std::string::npos ||
         n.find("window") != std::string::npos;
}

// Snakeskin: is this square out of the weather?  Most floors say so themselves
// (indoors).  Concrete and dirt lie outside as well as in, so those count when
// walls close them in; walls, doors, counters and stairs go with the floor
// beside them.  known: 0 not worked out, 1 open, 2 roofed (whole local map).
bool Game::under_roof(Tripoint p, std::vector<char> &known)
{
  const int N = MAP_SIZE * SUBMAP_SIZE;
  if (p.z < 0) return true;
  if (!map || p.x < 0 || p.y < 0 || p.x >= N || p.y >= N) return false;
  if (known.size() != (size_t)(N * N)) known.assign(N * N, 0);
  char &mine = known[p.x * N + p.y];
  if (mine) return mine == 2;
  Tile* t = map->get_tile(p);
  if (!t || !t->terrain) return false;
  if (t->terrain->has_flag(TF_INDOORS)) { mine = 2; return true; }
  if (t->terrain->has_flag(TF_WATER) || t->terrain->has_flag(TF_OPEN_SPACE)) {
    mine = 1;
    return false;
  }
  if (room_edge(t->terrain->name) || !t->terrain->has_flag(TF_FLOOR)) {
    mine = 1;                                    // (stops two of these asking each other)
    bool roof = false;
    for (int dx = -1; dx <= 1 && !roof; dx++) {
      for (int dy = -1; dy <= 1 && !roof; dy++) {
        Tile* n = map->get_tile(p.x + dx, p.y + dy, p.z);
        if ((!dx && !dy) || !n || !n->terrain || room_edge(n->terrain->name) ||
            (!n->terrain->has_flag(TF_FLOOR) && !room_edge(t->terrain->name))) continue;
        roof = under_roof(Tripoint(p.x + dx, p.y + dy, p.z), known);
      }
    }
    known[p.x * N + p.y] = roof ? 2 : 1;
    return roof;
  }
// A bare floor: spread out to the walls; grass, water or too much room is outside
  const int ROOM_MAX = 150;
  std::vector<Point> room(1, Point(p.x, p.y));
  std::set<int> in;
  in.insert(p.x * N + p.y);
  bool open = false;
  for (size_t i = 0; i < room.size() && !open; i++) {
    const int ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
    for (int d = 0; d < 4 && !open; d++) {
      int x = room[i].x + ddx[d], y = room[i].y + ddy[d];
      Tile* n = map->get_tile(x, y, p.z);
      if (x < 0 || y < 0 || x >= N || y >= N || !n || !n->terrain) { open = true; break; }
      const std::string &nn = n->terrain->name;
      if (n->terrain->has_flag(TF_INDOORS) || room_edge(nn) || in.count(x * N + y)) continue;
      if (n->terrain->has_flag(TF_WATER) || n->terrain->has_flag(TF_OPEN_SPACE) ||
          nn.find("grass") != std::string::npos || room.size() >= ROOM_MAX ||
          (n->terrain->has_flag(TF_FLOOR) && known[x * N + y] == 1)) {
        open = true;
        break;
      }
      in.insert(x * N + y);
      room.push_back(Point(x, y));
    }
  }
  for (size_t i = 0; i < room.size(); i++) {
    char &k = known[room[i].x * N + room[i].y];
    if (k == 0) k = open ? 1 : 2;
  }
  return !open;
}

bool Game::under_roof(Tripoint p)
{
  Tile* t = (map && p.z >= 0) ? map->get_tile(p) : NULL;
  if (p.z < 0 || (t && t->terrain && t->terrain->has_flag(TF_INDOORS))) return true;
  if (!t || !t->terrain || t->terrain->has_flag(TF_WATER)) return false;
  std::vector<char> known;
  return under_roof(p, known);
}

// Fog, rain and snow close the view in outdoors, not across a room
int Game::sight_to(Tripoint target)
{
  int near_ = player->sight_range(get_light_level());
  if (rl_dist(player->pos, target) <= near_) return near_;
  if (light_at(target) >= 40) return std::max(near_, lit_range());      // a lamp, a lit window
  int clear_ = player->sight_range(light_no_weather());
  if (clear_ <= near_ || rl_dist(player->pos, target) > clear_ ||
      !under_roof(player->pos) || !under_roof(target)) return near_;
  return clear_;
}

int Game::get_light_level()
{
  int ret = light_no_weather();
  if (player && player->pos.z < 0) {
    return ret;                 // no weather down here
  }
  if (fog_left > 0 && aboard && ret > 4) {
    ret = 4;                    // Snakeskin: fog at sea
  }
  int cap = weather_light_cap();  // fog, rain and snow close the view in
  if (ret > cap) {
    ret = cap;
  }
  return ret;
}

bool Game::is_empty(int x, int y, int z)
{
  return is_empty( Tripoint(x, y, z) );
}

bool Game::is_empty(Tripoint pos)
{
  return (!(entities.entity_at(pos)) && map->move_cost(pos) > 0);
}

// UID defaults to -1
Tripoint Game::find_item(Item* it, int uid)
{
// Sanity check
  if (it == NULL && (uid < 0 || uid >= next_item_uid)) {
    return Tripoint(-1, -1, -1);
  }
// Check entities first - almost certainly faster than the map
  for (std::list<Entity*>::iterator iter = entities.instances.begin();
       iter != entities.instances.end();
       iter++) {
    if ( (*iter)->has_item(it, uid)) {
      return (*iter)->pos;
    }
  }
  Tripoint ret = map->find_item(it, uid);
  return ret;
}

Tripoint Game::find_item_uid(int uid)
{
  return find_item(NULL, uid);
}

std::vector<std::string>
get_pickup_strings(std::vector<Item> *items, std::vector<bool> *picking_up)
{
  std::vector<std::string> ret;
  if (items->size() != picking_up->size()) {
    debugmsg("get_pickup_strings() - vectors aren't same size!");
    return ret;
  }

  for (int i = 0; i < items->size(); i++) {
    bool pickup = (*picking_up)[i];
    ret.push_back( pickup_string( &( (*items)[i] ), char('a' + i), pickup ) );
  }
  return ret;
}

std::string pickup_string(Item *item, char letter, bool picking_up)
{
  if (!item) {
    return "<c=red>NO ITEM<c=/>";
  }
  std::stringstream ss;
  ss << "<c=" << (picking_up ? "green" : "ltgray") << ">" << letter <<
        (picking_up ? " +" : " -") << " " << item->get_name_full();
  return ss.str();
}

/**** Snakeskin: boat helpers ****/

Tripoint Game::to_absolute(Tripoint local)
{
  return Tripoint(local.x + map->posx * SUBMAP_SIZE,
                  local.y + map->posy * SUBMAP_SIZE, local.z);
}

Tripoint Game::to_local(Tripoint absolute)
{
  return Tripoint(absolute.x - map->posx * SUBMAP_SIZE,
                  absolute.y - map->posy * SUBMAP_SIZE, absolute.z);
}

bool Game::boat_is_at(Tripoint local)
{
  return boat.exists && to_local(boat.pos) == local;
}

// Moor the boat on the nearest deep water to the player (falling back to any
// water).  Returns false if there's no water within range.
bool Game::place_boat_near_player()
{
// Snakeskin: somewhere the whole hull fits (boat_shape.cpp)
  boat.exists = true;
  if (boat.headx == 0 && boat.heady == 0) boat.headx = 1;
// A berth with a short way out to the open sea first (not a marsh pool)
  std::vector<short> near_sea = sea_steps();
  if (berth_near(player->pos, SUBMAP_SIZE * 4, &near_sea)) {
    return true;
  }
  if (berth_near(player->pos, SUBMAP_SIZE * 4)) {
    return true;
  }
  Tripoint best_shallow(-1, -1, -1);
  for (int rad = 1; rad <= SUBMAP_SIZE * 4; rad++) {
    for (int dx = -rad; dx <= rad; dx++) {
      for (int dy = -rad; dy <= rad; dy++) {
        if (dx != -rad && dx != rad && dy != -rad && dy != rad) {
          continue; // Only the ring at this radius
        }
        int x = player->pos.x + dx, y = player->pos.y + dy;
        if (!map->has_flag(TF_WATER, x, y, player->pos.z)) {
          continue;
        }
        if (map->move_cost(x, y, player->pos.z) == 0) {
          boat.exists = true;
          boat.pos = to_absolute(Tripoint(x, y, player->pos.z));
          return true;
        }
        if (best_shallow.x == -1) {
          best_shallow = Tripoint(x, y, player->pos.z);
        }
      }
    }
  }
  if (best_shallow.x != -1) {
    boat.exists = true;
    boat.pos = to_absolute(best_shallow);
    return true;
  }
  return false;
}

void Game::draw_boat()
{
  if (!boat.exists || !w_map) {
    return;
  }
  Tripoint b = to_local(boat.pos);
  if (b.z != player->pos.z) {
    return;
  }
  if (!aboard) {
    int range = player->sight_range( get_light_level() );
    if (!map->senses(player->pos, b, range, SENSE_SIGHT)) {
      return;
    }
  }
  draw_boat_hull(b);   // Snakeskin: bow, stern and hull, by boat length
  glyph deck;
  Entity* ent = entities.entity_at(b.x, b.y, b.z);
  if (aboard) {
    deck = glyph('@', c_white, c_brown);
  } else if (ent) {   // Something's standing on the deck!
    deck = ent->get_glyph();
    deck.bg = c_brown;
  } else {
    deck = glyph('=', c_white, c_brown);
  }
  put_map_glyph(b, deck);
}

// Draws a glyph at a local map position, if it's within the map window.
void Game::put_map_glyph(Tripoint local, glyph g)
{
  if (TILES_MODE && tiles_ready()) {
    record_overlay(local, g);
    return;
  }
  int winx = w_map->sizex(), winy = w_map->sizey();
  int wx = winx / 2 + local.x - player->pos.x;
  int wy = winy / 2 + local.y - player->pos.y;
  if (wx >= 0 && wx < winx && wy >= 0 && wy < winy) {
    w_map->putglyph(wx, wy, g);
  }
}

// Snakeskin: draw a shot travelling along its path if you can see any of it.
// Tiles get a tracer (or a cannon ball); text gets a '*'.  The map is drawn
// once and the shot moved over it by the clock, so it takes the same moment
// at any range and zoom; in a firefight each shot gets less, then none
// (SHOT_MS_A_TURN).
void Game::animate_projectile(const std::vector<Tripoint> &path, int end,
                              Tripoint origin, bool big)
{
  if (path.empty() || end < 0 || !player || !map || !w_map ||
      SETTINGS.opt[OPT_SHOTS] == SHOTS_OFF) {
    return;
  }
  double show = std::min(big ? 260.0 : 60.0 + 4.0 * end, shot_ms / (big ? 1 : 2));
  if (SETTINGS.opt[OPT_SHOTS] == SHOTS_QUICK) show /= 2;
  if (show < 25 && !SCRIPT_MODE) {
    return;
  }
  Perf_timer pt(PERF_SHOTS);
  int range = player->sight_range(get_light_level());
  bool visible = false;
  for (int k = 0; k <= end && !visible; k++) {
    visible = map->senses(player->pos, path[k], range, SENSE_SIGHT);
  }
  if (!visible) {
    return;
  }
  typedef std::chrono::steady_clock clk;
  clk::time_point began = clk::now();
  int dx = path[end].x - origin.x, dy = path[end].y - origin.y;
  bullet_dx = (dx > 0) - (dx < 0);
  bullet_dy = (dy > 0) - (dy < 0);
  if (std::abs(dx) > 2 * std::abs(dy)) bullet_dy = 0;
  if (std::abs(dy) > 2 * std::abs(dx)) bullet_dx = 0;
  bullet_big = big;
  bool tiles = (TILES_MODE && tiles_ready());
  int sw = 0, sh = 0, vh = 0;
  unsigned int* px = tiles_buffer(sw, sh);
  std::vector<unsigned int> clean;            // the view without the shot
  if (tiles) {
    draw_tiles_view();
    int fw, fh;
    get_font_size(fw, fh);
    vh = std::min(sh, w_map->sizey() * fh);
    clean.assign(px, px + (size_t)sw * vh);
  }
  clk::time_point start = clk::now();
  for (int k = 0, frame = 0; ; frame++) {
    if (tiles) {
      if (frame) std::copy(clean.begin(), clean.end(), px);
      draw_bullet(path[k]);
    } else {
      map->draw(w_map, &entities, player->pos, range);
      w_map->putglyph(w_map->sizex() / 2 - player->pos.x + path[k].x,
                      w_map->sizey() / 2 - player->pos.y + path[k].y,
                      glyph(big ? '0' : '*', big ? c_ltgray : c_yellow, c_black));
      w_map->refresh();
    }
    present_screen();
    if (k >= end) break;
    pause_ms(8);
    double gone = std::chrono::duration<double, std::milli>(clk::now() - start).count();
    int due = SCRIPT_MODE ? (frame + 1) * end / 4 : (int)(end * gone / show);
    k = std::min(end, std::max(k, due));
    if (SCRIPT_MODE && frame >= 4) k = end;
  }
  pause_ms(8);
  if (tiles) {
    std::copy(clean.begin(), clean.end(), px);
  } else {
    map->draw(w_map, &entities, player->pos, range);
    w_map->refresh();
  }
  present_screen();
  shot_ms -= std::chrono::duration<double, std::milli>(clk::now() - began).count();
}

// Snakeskin: the local map you've seen, per submap
bool Game::remembers(Tripoint a)
{
  return memory_at(a) != 0;
}

bool Game::player_sees(Tripoint p)
{
  return player && map && player->can_see(map, p);
}

// Snakeskin: a gunfight you can't see is only a sound - at most once in
// 10 turns from one direction
void Game::hear_gunfire(Tripoint p)
{
  if (!player) {
    return;
  }
  int d = rl_dist(p, player->pos);
  if (d > 60) {
    return;
  }
  wake_sleepers(p, 50);
  int dir = (int)get_general_direction(player->pos, p);
  int now = time.get_turn();
  if (dir == heard_shot_dir && now - heard_shot_turn < 10) {
    return;
  }
  heard_shot_dir = dir;
  heard_shot_turn = now;
  const char* what = d > 35 ? "distant gunfire" : "gunfire";
  if (dir == DIRFULL_NULL) {
    add_msg("<c=ltblue>You hear %s.<c=/>", what);
  } else {
    add_msg("<c=ltblue>To the <c=ltred>%s<c=ltblue>, you hear %s.<c=/>",
            Direction_name(Direction_full(dir)).c_str(), what);
  }
}

// Snakeskin: one memory block per submap and level; z 0 keeps the old key
// (so older saves still load), other levels add z * 1e9
long long memory_key(Tripoint a)
{
  return (long long)(a.x / SUBMAP_SIZE) * 100000 + a.y / SUBMAP_SIZE +
         (long long)a.z * 1000000000LL;
}

int Game::memory_at(Tripoint a)
{
  if (a.z < UNDERGROUND_MIN || a.z > SUBMAP_Z_TOP || a.x < 0 || a.y < 0) {
    return 0;
  }
  long long key = memory_key(a);
  std::map<long long, std::vector<char> >::iterator it = tile_memory.find(key);
  if (it == tile_memory.end()) {
    return false;
  }
  return it->second[(a.x % SUBMAP_SIZE) * SUBMAP_SIZE + a.y % SUBMAP_SIZE];
}

int Game::known_below(Tripoint p)
{
  for (int z = p.z - 1; z >= 0; z--) {
    Tile* t = map->get_tile(p.x, p.y, z);
    if (t && t->terrain && !t->terrain->has_flag(TF_OPEN_SPACE) &&
        memory_at(to_absolute(Tripoint(p.x, p.y, z)))) return z;
  }
  return p.z;
}

void Game::remember(Tripoint a, bool furniture)
{
  if (a.z < UNDERGROUND_MIN || a.z > SUBMAP_Z_TOP || a.x < 0 || a.y < 0) {
    return;
  }
  long long key = memory_key(a);
  std::vector<char> &v = tile_memory[key];
  if (v.empty()) {
    v.assign(SUBMAP_SIZE * SUBMAP_SIZE, 0);
  }
  v[(a.x % SUBMAP_SIZE) * SUBMAP_SIZE + a.y % SUBMAP_SIZE] = furniture ? 2 : 1;
}

// Snakeskin: a prompt over the top of the map view - not in the message log,
// which is for what happens in the game
Point Game::ask_direction(const std::string &what)
{
  draw_all();
  std::string s = what + "  (direction, . here, Esc: never mind)";
  if (TILES_MODE && tiles_ready() && pixel_screen_ok()) {
    int fw, fh;
    get_font_size(fw, fh);
    tiles_fill(0, 0, (s.size() + 2) * fw, fh + 4, 0x000000);
    tiles_text(fw, 2, s.c_str(), 0xA0FFA0, false);
    present_screen();
  } else {
    w_map->putstr_n(0, 0, c_ltgreen, c_black, w_map->sizex(), "%s", s.c_str());
    w_map->refresh();
  }
  return input_direction(input());
}

// e: the tile next to you - talk to whoever's there, open a door, look in a
// crate or locker and take what you want, or see what it is
// Snakeskin: fences, railings and low walls can be climbed (e) - not a
// town's log palisade or a full wall.  You get up on top of it, then climb
// down whichever side you choose (any open square around it).
static bool climbable_terrain(const std::string &n)
{
  if (n == "log palisade") return false;
  return n.find("fence") != std::string::npos || n == "wood railing" ||
         n == "short stone wall" || n == "short wood wall";
}

bool Game::climb_target(Tripoint t, Point dir)
{
  Tile* tile = map->get_tile(t);
  if (aboard || swimming() || !tile || !tile->terrain ||
      !climbable_terrain(tile->terrain->name)) {
    return false;
  }
  if (entities.entity_at(t)) return false;
// Somewhere to get down again, besides where you came from
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tripoint d(t.x + dx, t.y + dy, t.z);
      if ((!dx && !dy) || d == player->pos) continue;
      if (map->move_cost(d) > 0 && !entities.entity_at(d)) return true;
    }
  }
  return false;
}

bool Game::on_climbable()
{
  Tile* tile = map ? map->get_tile(player->pos) : NULL;
  return !aboard && on_ship < 0 && tile && tile->terrain &&
         climbable_terrain(tile->terrain->name);
}

bool Game::climb_down(Point dir)
{
  Tile* tile = map->get_tile(player->pos);
  std::string what = (tile && tile->terrain) ? tile->terrain->name : "fence";
  Tripoint to = player->pos + dir;
  Tile* tt = map->get_tile(to);
  if (!tt || !tt->terrain || map->move_cost(to) <= 0 || entities.entity_at(to) ||
      (map->has_flag(TF_WATER, to) && !wadeable(to))) {
    add_msg("You can't climb down there.");
    return false;
  }
  int h = tile ? tile->get_height() : 0;
  player->pos = to;
  player->use_ap(50 + h * 3 / 2);
  add_msg("You climb down off the %s.", what.c_str());
  return true;
}

bool Game::climb_over(Tripoint t, Point dir)
{
  Tile* tile = map->get_tile(t);
  if (!tile || !tile->terrain || !climbable_terrain(tile->terrain->name)) {
    return false;
  }
  if (aboard || swimming()) {
    return false;
  }
  std::string what = tile->terrain->name;
  if (!climb_target(t, dir)) {
    add_msg(entities.entity_at(t) ? "Someone's in the way." :
            "There's nowhere to climb down from the %s.", what.c_str());
    return true;
  }
  int h = tile->get_height();
  int ap = 100 + h * 3;                // a picket fence 280, chain-link 340
// Tall fences can beat you; a nimble climber rarely slips
  int slip = h >= 60 ? std::max(0, 40 - player->stats.dexterity * 3) : 0;
  if (rng(1, 100) <= slip) {
    add_msg("You get a hand on the top of the %s but slip back down.", what.c_str());
    player->use_ap(ap / 2);
    return true;
  }
  player->pos = t;
  player->use_ap(ap / 2);
  add_msg("You climb up onto the %s.", what.c_str());
  while (true) {
    Point d = ask_direction("Climb down which way?");
    if (d.x == -2 || (d.x == 0 && d.y == 0)) break;      // stay up there
    if (climb_down(d)) break;
  }
  return true;
}

void Game::interact_adjacent()
{
// Snakeskin, aboard: hook a floating crate within reach of the hull, or
// strip an abandoned ship alongside
  if (aboard) {
    std::vector<Tripoint> hull = boat_tiles();
    for (int i = 0; i < hull.size(); i++) {
      for (int dx = -2; dx <= 2; dx++) {
        for (int dy = -2; dy <= 2; dy++) {
          Tripoint p = hull[i] + Point(dx, dy);
          Furniture* f = map->furniture_at(p);
          if (!f) continue;
          std::string fn = f->get_name();
          if (fn == "floating crate") {
            add_msg("You hook the crate with the boathook and pull it alongside.");
          } else if (fn == "message bottle") {
            add_msg("You fish the bottle out with the boathook.");     // Snakeskin
          } else if (fn == "castaway raft") {
            add_msg("You throw a line to the raft and pull it alongside.");
          } else {
            continue;
          }
          check_flotsam(p);
          player->use_ap(100);
          return;
        }
      }
    }
    if (ship_interact()) {
      return;
    }
    boat_lockers();                         // Snakeskin: what's stowed aboard
    return;
  } else {
// Snakeskin: in the water or on the shore - a bottle, crate or raft beside you
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        Tripoint p = player->pos + Point(dx, dy);
        Furniture* f = map->furniture_at(p);
        if (!f) continue;
        std::string fn = f->get_name();
        if (fn != "floating crate" && fn != "message bottle" && fn != "castaway raft") continue;
        if (fn == "message bottle") add_msg("You pick the bottle out of the water.");
        check_flotsam(p);
        player->use_ap(100);
        return;
      }
    }
  }
  if (ship_interact()) {
    return;
  }
  Point dir = pick_adjacent("Interact with what?", 3);
  if (dir.x == -2) {
    return;
  }
  Tripoint t = player->pos + dir;
  bool here = (dir.x == 0 && dir.y == 0);
  Entity* e = here ? NULL : entities.entity_at(t);
  if (e && e != player) {
    if (is_islander(e) && e->is_monster() && !static_cast<Monster*>(e)->angry &&
        !people_hostile_at(e->pos)) {
      talk_to_islander(e);
      player->use_ap(100);
    } else {
      add_msg("That's %s.", e->get_name_to_player().c_str());
    }
    return;
  }
  if (!here && boat.exists && boat_occupies(t)) {      // Snakeskin: her lockers
    boat_lockers();
    return;
  }
  if (!here && map->get_tile(t) && map->get_tile(t)->terrain &&
      map->get_tile(t)->terrain->name == "locked door" &&
      !map->has_flag(TF_INDOORS, player->pos) && pick_lock(t)) {   // Snakeskin
    return;
  }
  if (!here && crate_interact(t)) {          // Snakeskin: a crate's lid, what's in it
    return;
  }
  if (!here && map->apply_signal("open", t, player)) {
    player->use_ap(100);
    return;
  }
  if (!here && climb_over(t, dir)) {        // Snakeskin: over a fence
    return;
  }
// Fruit in season; then a tree: chop it down for a log and branches (the
// construction job)
  if (here && dig_for_cache(t)) return;    // Snakeskin: so many paces from a tree (notes.cpp)
  if (rack_interact(t)) return;            // Snakeskin: drying / smoking racks
  if (trap_interact(t)) return;            // Snakeskin: your traps (traps.cpp)
  if (farm_interact(t)) {                   // Snakeskin: soil, crops, a rain barrel
    return;
  }
  if (!here && harvest_plant(t)) {
    return;
  }
  if (here && forage_herbs(t)) {             // Snakeskin: herbs underfoot
    return;
  }
  std::string ter = map->get_name(t);
  if (!here && is_tree_name(ter)) {
    chop_tree(t);
    return;
  }
  Tripoint line;
  if (!here && has_rod() && !map->furniture_at(t) && map->item_count(t) == 0 && map->has_flag(TF_WATER, t) &&
      cast_lands(player->pos, dir, line)) {
    go_fishing(dir);
    return;
  }
  if (tend_hearth(t)) {
    return;
  }
  if (!here && grave_interact(t)) {   // Snakeskin: read the headstone, or dig
    return;
  }
  int before = map->item_count(t);
  std::map<int, std::pair<int, int> > had = carried_snapshot();
  examine_tile(t);
  if (map->item_count(t) < before) {
    theft_check(had, t);
  }
}

// The faction whose village this tile is part of (a living settlement), or -1
int Game::property_owner(Tripoint local)
{
  if (!worldmap) {
    return -1;
  }
  Tripoint a = to_absolute(local);
  int s = worldmap->footprint_settlement(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
  History &h = worldmap->history;
// Snakeskin: the harbor itself (office, warehouses, crates) is theirs too;
// it isn't part of the village footprint
  for (int i = 0; s < 0 && i < h.settlements.size(); i++) {
    if (h.settlements[i].state == SETTLEMENT_ALIVE &&
        h.settlements[i].pos == Point(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE)) {
      s = i;
    }
  }
  if (s < 0 || s >= h.settlements.size() ||
      h.settlements[s].state != SETTLEMENT_ALIVE) {
    return -1;
  }
  return h.settlements[s].faction;
}

// You took (GRUDGE_THEFT) or broke (GRUDGE_DAMAGE) something of a
// settlement's.  If one of its people saw it, they hold it against you; do it
// often enough and their guards come for you.  Unseen, nobody knows.
// Snakeskin: arson.  Every tile of a settlement's (or a harbor's) that a fire
// you set burns away costs you with its owners, and they hold a grudge;
// anyone of theirs who sees the flames near you turns on you.
void Game::arson_burned(Tripoint local)
{
  Tripoint a = to_absolute(local);
  if (built_by_you.count(Point(a.x, a.y))) {
    return;
  }
  int fac = property_owner(local);
  if (fac < 0 || !worldmap) {
    return;
  }
  History &h = worldmap->history;
  int s = worldmap->footprint_settlement(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
  for (int i = 0; s < 0 && i < h.settlements.size(); i++) {
    if (h.settlements[i].state == SETTLEMENT_ALIVE &&
        h.settlements[i].pos == Point(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE)) s = i;
  }
  int today = time.get_turn() / DAYS(1);
  if (s >= 0 && (!arson_day.count(s) || arson_day[s] != today)) {
    arson_day[s] = today;
    add_msg("<c=ltred>Smoke and flame pour from the buildings of %s.<c=/>",
            h.settlements[s].name.c_str());
    add_grudge(fac, GRUDGE_DAMAGE);
    change_standing(fac, -10, false);
  }
  if (++arson_tiles[fac] % 3 == 0) {
    change_standing(fac, -4, false);
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (is_islander(e) && e->is_monster() && faction_at(e->pos) == fac &&
        rl_dist(e->pos, player->pos) <= 12 && e->can_sense(map, player->pos.x, player->pos.y)) {
      provoke_islanders(e->pos);
      break;
    }
  }
}

int Game::rain_on_fire(Tripoint local)
{
  if (under_roof(local)) return 0;
  switch (weather_now()) {
    case WEATHER_DRIZZLE:  return 2;
    case WEATHER_RAIN:     return 6;
    case WEATHER_THUNDER:  return 12;
    case WEATHER_SNOW:     return 2;
    case WEATHER_BLIZZARD: return 6;
  }
  return 0;
}

Entity* Game::property_crime(Tripoint where, int kind)
{
  Tripoint abs_where = to_absolute(where);
  if (built_by_you.count(Point(abs_where.x, abs_where.y))) {
    return NULL;                             // your own work
  }
  int fac = property_owner(where);
  if (fac < 0) {
    return NULL;
  }
  Entity* witness = NULL;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end() && !witness; it++) {
    Entity* e = *it;
    int see = (time.daylight() < 0.3f && light_at(player->pos) < 60) ? 6 : 15;   // at night: a lantern's reach
    if (!is_islander(e) || !e->is_monster() || static_cast<Monster*>(e)->angry ||
        static_cast<Monster*>(e)->asleep ||
        e->pos.z != player->pos.z || rl_dist(e->pos, player->pos) > see ||
        faction_at(e->pos) != fac) {
      continue;
    }
    if (map->senses(e->pos, player->pos, see, SENSE_SIGHT)) {
      witness = e;
    }
  }
  if (!witness) {
    return NULL;
  }
  int before = get_standing(fac);
  add_grudge(fac, kind);
  change_standing(fac, kind == GRUDGE_THEFT ? -12 : crime_by_fire ? -25 : -15, true);
  std::string who = capitalize(witness->get_name_to_player());
  if (crime_grave) {
// Robbing the dead: shunned on the spot
    standing[fac] = std::min(standing[fac], -60);
    add_msg("<c=ltred>%s sees you digging up the dead. \"Grave robber!\"<c=/>", who.c_str());
    add_msg("<c=red>%s shun you.<c=/>", capitalize(worldmap->history.factions[fac].name).c_str());
    return witness;
  }
  if (crime_colours) {
// Their flag: the whole town takes it personally
    standing[fac] = std::min(standing[fac] - 25, -40);
    add_msg("<c=ltred>%s sees you at the colours of %s. \"Get that one!\"<c=/>", who.c_str(),
            worldmap->history.factions[fac].name.c_str());
    provoke_islanders(witness->pos);
    return witness;
  }
  if (crime_dig) {
// Digging up their streets: they want to know why, and won't wait to hear it
    change_standing(fac, -8, true);
    add_msg("<c=ltred>%s catches you digging. \"What are you digging there? Get away from that!\"<c=/>",
            who.c_str());
    provoke_islanders(witness->pos);
    return witness;
  }
  if (crime_pry) {
    change_standing(fac, -6, true);
    add_msg("<c=ltred>%s catches you at the crate. \"Get your hands off that! Thief!\"<c=/>",
            who.c_str());
    provoke_islanders(witness->pos);
    return witness;
  }
  if (crime_lock) {
// Breaking in: worse than lifting something off a table
    change_standing(fac, -8, true);
    add_msg("<c=ltred>%s catches you at the lock. \"Thief! Guards!\"<c=/>", who.c_str());
    provoke_islanders(witness->pos);
    return witness;
  }
  if (crime_by_fire) {
    add_msg("<c=ltred>%s sees you set the fire. \"Fire! Get water - and get that one!\"<c=/>",
            who.c_str());
    provoke_islanders(witness->pos);
  } else if (kind == GRUDGE_THEFT) {
    add_msg("<c=ltred>%s sees you take it. \"Thief! That's ours!\"<c=/>",
            who.c_str());
  } else {
    add_msg("<c=ltred>%s sees you smash it. \"Hey! That belongs to us!\"<c=/>",
            who.c_str());
  }
  if (before > -40 && get_standing(fac) <= -40) {
    add_msg("<c=red>%s have had enough of you!<c=/>",
            worldmap->history.factions[fac].name.c_str());
  }
  return witness;
}

// Snakeskin: everything you carry, by uid -> (count, charges)
std::map<int, std::pair<int, int> > Game::carried_snapshot()
{
  ground_before.clear();
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tripoint t = player->pos + Point(dx, dy);
      std::vector<Item>* its = map->items_at(t);
      if (!its) continue;
      std::vector<int> &v = ground_before[(long long)t.x * 100000 + t.y];
      for (int i = 0; i < its->size(); i++) v.push_back((*its)[i].get_uid());
    }
  }
  std::map<int, std::pair<int, int> > ret;
  for (int i = 0; i < player->inventory.size(); i++) {
    Item &it = player->inventory[i];
    ret[it.get_uid()] = std::make_pair(it.count, it.charges);
  }
  if (player->weapon.is_real()) {
    ret[player->weapon.get_uid()] = std::make_pair(player->weapon.count,
                                                   player->weapon.charges);
  }
  return ret;
}

// You took something and were seen: report it, and hand it back
void Game::theft_check(const std::map<int, std::pair<int, int> > &before, Tripoint where)
{
// What left the ground here?  If it was all yours, there's no theft.
  std::map<long long, std::vector<int> >::iterator gb =
    ground_before.find((long long)where.x * 100000 + where.y);
  if (gb != ground_before.end()) {
    std::set<int> still;
    std::vector<Item>* its = map->items_at(where);
    for (int i = 0; its && i < its->size(); i++) still.insert((*its)[i].get_uid());
    bool any_theirs = false, any_gone = false;
    for (int i = 0; i < gb->second.size(); i++) {
      int uid = gb->second[i];
      if (still.count(uid)) continue;
      any_gone = true;
      if (yours_on_ground.count(uid)) yours_on_ground.erase(uid);
      else any_theirs = true;
    }
    if (any_gone && !any_theirs) {
      return;
    }
  }
  Entity* witness = property_crime(where, GRUDGE_THEFT);
  if (witness) {
    confiscate(before, where, witness);
  }
}

// The witness takes back whatever you gained since `before` and puts it
// where it was
void Game::confiscate(const std::map<int, std::pair<int, int> > &before, Tripoint where,
                      Entity* witness)
{
  if (map->move_cost(where) == 0) {
    where = player->pos;
  }
  int taken = 0;
  for (int i = 0; i < player->inventory.size(); i++) {
    Item &it = player->inventory[i];
    std::map<int, std::pair<int, int> >::const_iterator had = before.find(it.get_uid());
    if (had == before.end()) {
      Item back = it;
      player->inventory.erase(player->inventory.begin() + i);
      i--;
      map->add_item(back, where);
      taken++;
    } else if (it.count > had->second.first) {
      Item back = it;
      back.count = it.count - had->second.first;
      it.count = had->second.first;
      map->add_item(back, where);
      taken++;
    } else if (it.charges > had->second.second) {
      Item back = it;
      back.charges = it.charges - had->second.second;
      it.charges = had->second.second;
      map->add_item(back, where);
      taken++;
    }
  }
  if (player->weapon.is_real() &&
      before.find(player->weapon.get_uid()) == before.end()) {
    Item back = player->weapon;
    player->weapon = Item();
    map->add_item(back, where);
    taken++;
  }
  if (taken > 0) {
    add_msg("%s takes it back from you.",
            capitalize(witness->get_name_to_player()).c_str());
  }
}

// V: everything you can see - creatures on the left, items on the right,
// nearest first, with how far and which way (CDDA's list)
void Game::list_around()
{
  extern int TERM_COLS, TERM_ROWS;
  int range = player->sight_range(get_light_level());
  struct Seen { int d; std::string text; nc_color col; };
  std::vector<Seen> mons, things;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e == player || e->pos.z != player->pos.z || !player->can_sense(e)) continue;
    Seen s;
    s.d = rl_dist(player->pos, e->pos);
    bool hostile = e->is_monster() && static_cast<Monster*>(e)->is_enemy(player);
    s.col = hostile ? c_ltred : is_islander(e) ? c_ltgreen : c_ltgray;
    s.text = e->get_name() + "  " + itos(s.d) + " " +
             direction_to(Point(player->pos.x, player->pos.y), Point(e->pos.x, e->pos.y));
    if (e->is_monster() && static_cast<Monster*>(e)->asleep) s.text += "  asleep";
    else if (!routine_text(e).empty()) s.text += "  " + routine_text(e);
    mons.push_back(s);
  }
  for (int dx = -range; dx <= range; dx++) {
    for (int dy = -range; dy <= range; dy++) {
      Tripoint t(player->pos.x + dx, player->pos.y + dy, player->pos.z);
      if (map->item_count(t) == 0) continue;
      if (!map->senses(player->pos, t, sight_to(t), SENSE_SIGHT)) continue;
      std::vector<Item>* its = map->items_at(t);
      for (int i = 0; its && i < its->size(); i++) {
        Seen s;
        s.d = rl_dist(player->pos, t);
        s.col = (*its)[i].get_name() == "corpse" ? c_dkgray : c_ltgray;
        std::string dir = (dx == 0 && dy == 0) ? "here" :
          itos(s.d) + " " + direction_to(Point(player->pos.x, player->pos.y),
                                         Point(t.x, t.y));
        s.text = (*its)[i].get_name_full() + "  " + dir;
        things.push_back(s);
      }
    }
  }
  for (int a = 0; a < mons.size(); a++)
    for (int b = a + 1; b < mons.size(); b++)
      if (mons[b].d < mons[a].d) std::swap(mons[a], mons[b]);
  for (int a = 0; a < things.size(); a++)
    for (int b = a + 1; b < things.size(); b++)
      if (things[b].d < things[a].d) std::swap(things[a], things[b]);
  int W = TERM_COLS, H = TERM_ROWS, half = W / 2, rows = H - 4, page = 0;
  int pages = std::max(1, ((int)std::max(mons.size(), things.size()) + rows - 1) / rows);
  while (true) {
    Window w(0, 0, W, H);
    w.clear();
    w.putstr_n(1, 0, c_yellow, c_black, W - 2, "AROUND YOU  (as far as you can see: %d)",
               range);
    w.putstr_n(1, 2, c_white, c_black, half - 2, "CREATURES (%d)", (int)mons.size());
    w.putstr_n(half + 1, 2, c_white, c_black, half - 2, "ITEMS (%d)", (int)things.size());
    for (int y = 2; y < H - 1; y++) w.putch(half - 1, y, c_dkgray, c_black, LINE_XOXO);
    for (int k = 0; k < rows; k++) {
      int i = page * rows + k;
      if (i < mons.size()) {
        w.putstr_n(2, 3 + k, mons[i].col, c_black, half - 4, "%s", mons[i].text.c_str());
      }
      if (i < things.size()) {
        w.putstr_n(half + 2, 3 + k, things[i].col, c_black, half - 4, "%s", things[i].text.c_str());
      }
    }
    if (mons.empty()) w.putstr_n(2, 3, c_dkgray, c_black, half - 4, "nothing");
    if (things.empty()) w.putstr_n(half + 2, 3, c_dkgray, c_black, half - 4, "nothing");
    std::string keys = "Esc: close";
    if (pages > 1) keys += "   < >: page " + itos(page + 1) + "/" + itos(pages);
    w.putstr_n(1, H - 1, c_dkgray, c_black, W - 2, "%s", keys.c_str());
    w.refresh();
    long ch = input();
    if (ch == '<') { if (page > 0) page--; continue; }
    if (ch == '>') { if (page < pages - 1) page++; continue; }
    break;
  }
  erase();
}

bool Game::adjacent_fits(Tripoint t, int kind)
{
  Tile* tile = map->get_tile(t);
  if (!tile) return false;
  Entity* e = entities.entity_at(t);
  switch (kind) {
    case 0: return tile->signal_applies("open");
    case 1: return tile->signal_applies("close") && !e && map->item_count(t) == 0;
    case 2: return map->is_smashable(t);
    case 3: {
      if (e && e != player && is_islander(e)) return true;
      if (tile->signal_applies("open")) return true;
      std::string ter = map->get_name(t);
      if (is_tree_name(ter) || fruit_season(ter) >= 0 || is_hearth(ter)) return true;
      if (ter == "grave" || ter == "fresh grave") return true;
      if (farm_terrain(ter)) return true;
      if (trap_terrain(ter)) return true;
      if (t == player->pos && forage_spot(t)) return true;     // herbs underfoot
      if (t == player->pos && cache_ground(t)) return true;    // where a note says to dig
      if (t != player->pos && climb_target(t, Point(t.x - player->pos.x, t.y - player->pos.y))) return true;
      if (map->item_count(t) > 0 || map->has_flag(TF_SEALED, t)) return true;
      return map->furniture_at(t) != NULL;
    }
    case 4: return map->furniture_at(t) != NULL;
  }
  return false;
}

Point Game::pick_adjacent(const std::string &what, int kind)
{
  std::vector<Point> fits;
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      if (dx == 0 && dy == 0 && kind != 3) continue;
      if (adjacent_fits(player->pos + Point(dx, dy), kind)) fits.push_back(Point(dx, dy));
    }
  }
  if (kind == 3 && fits.empty() && has_rod()) {     // nothing else: the water, where you face if you can
    Tripoint line;
    Point best(0, 0);
    int worth = 0;
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        if ((!dx && !dy) || !map->has_flag(TF_WATER, player->pos + Point(dx, dy))) continue;
        int w = cast_lands(player->pos, Point(dx, dy), line);
        if (w > 0 && dx == face_dx && dy == face_dy) w += 100;
        if (w > worth) {
          worth = w;
          best = Point(dx, dy);
        }
      }
    }
    if (worth > 0) return best;
  }
// Interacting with your own square only counts if nothing else is about
// (but for ground a note may be about: then you're asked)
  if (kind == 3 && fits.size() > 1 &&
      !(cache_ground(player->pos) && best_quality("digging") >= 1)) {
    for (int i = 0; i < fits.size(); i++) {
      if (fits[i].x == 0 && fits[i].y == 0) { fits.erase(fits.begin() + i); break; }
    }
  }
  if (fits.size() == 1) {
    return fits[0];
  }
  if (fits.empty()) {
    const char* none[] = { "There's nothing to open here.", "There's nothing to close here.",
                           "There's nothing to smash here.", "There's nothing here to use.",
                           "There's nothing here to grab." };
    add_msg("%s", none[std::max(0, std::min(4, kind))]);
    return Point(-2, -2);
  }
  return ask_direction(what);
}

// Snakeskin: set the sea chart's overlays (your boat, fleet, heading, marked
// harbor, cargo destinations) before opening it
// With you, or in the lockers of the boat you're on
bool Game::has_weather_radio()
{
  if (player->weapon.is_real() && player->weapon.get_type()->name == WEATHER_RADIO) return true;
  for (int i = 0; i < player->inventory.size(); i++) {
    Item &it = player->inventory[i];
    if (it.is_real() && it.get_type()->name == WEATHER_RADIO) return true;
  }
  for (int i = 0; aboard && boat.exists && i < boat.lockers.size(); i++) {
    Item &it = boat.lockers[i];
    if (it.is_real() && it.get_type()->name == WEATHER_RADIO) return true;
  }
  return false;
}

void Game::prepare_chart()
{
  ensure_chart();
  worldmap->chart_radio = has_weather_radio();
  worldmap->chart_boat = player_world_tile();
  worldmap->chart_fleet.clear();
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    if (it->second.owned) {
      worldmap->chart_fleet.push_back(Point(it->second.pos.x / SUBMAP_SIZE,
                                            it->second.pos.y / SUBMAP_SIZE));
    }
  }
  worldmap->chart_heading = (aboard && boat.exists) ?
                            Point(boat.headx, boat.heady) : Point(0, 0);
  worldmap->chart_target = nav_target;
  worldmap->chart_cargo.clear();
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].to >= 0 && contracts[i].crates > 0) {
      worldmap->chart_cargo.push_back(contracts[i].to);
    }
  }
}

// Snakeskin: a zombie that hit you may have hold of you.  Stepping away means
// tearing free: strength against its grip.  Fighting it needs no break.
bool Game::break_grab()
{
  if (grab_uid < 0) return true;
  Entity* z = entities.lookup_uid(grab_uid);
  if (!z || z->dead || rl_dist(z->pos, player->pos) > 1 || z->pos.z != player->pos.z) {
    grab_uid = -1;
    return true;
  }
  int chance = 35 + (player->stats.strength - 8) * 8 + player->skills.get_level(SKILL_UNARMED) * 4;
  chance = std::max(15, std::min(90, chance));
  if (rng(1, 100) <= chance) {
    add_msg("You tear free of %s.", z->get_name_to_player().c_str());
    grab_uid = -1;
    player->use_ap(30);
    return true;
  }
  add_msg("<c=yellow>%s holds on to you.<c=/>", capitalize(z->get_name_to_player()).c_str());
  player->use_ap(100);
  return false;
}
