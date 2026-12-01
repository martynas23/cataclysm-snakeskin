#ifndef _GAME_H_
#define _GAME_H_

#include "map.h"
#include "skill.h"
#include <set>
#include "cuss.h"
#include "worldmap.h"
#include "monster.h"
#include "player.h"
#include "keybind.h"
#include "pathfind.h"
#include "time.h"
#include "sound.h"

// Identical messages within MESSAGE_GAP turns of each other are combined
#define MESSAGE_GAP 3

struct Game_message
{
  std::string text;
  int turn;
  int count;
  Game_message() { turn = 0; count = 1; text = ""; }
  Game_message(std::string T, int TN) : text (T), turn (TN) { count = 1; }
};

// Snakeskin: boat classes (see shipyard.cpp)
struct Boat_class
{
  const char* name;
  int hull, hold, mounts, length, move_cost, price;
  const char* desc;
};
extern const Boat_class BOAT_CLASSES[];
extern const int NUM_BOAT_CLASSES;

// Snakeskin: the player's boat.  pos is in world-absolute tile coordinates
// (worldmap tile * SUBMAP_SIZE + offset) so it survives map shifts.  Its
// stats come from its class plus upgrade levels; call recompute() after
// changing either.
struct Boat
{
  bool exists;
  Tripoint pos;
  std::string name;
  int cls;                      // index into BOAT_CLASSES
  int plating, engine, hold_level;   // upgrade levels
  int invested;                 // spent on upgrades (counts toward trade-in)
  int guns_mg, guns_cannon;     // guns on the mounts
  int paint;                    // Snakeskin: hull colour, 0 = by plating
  int mg_ammo, shells;
  int cannon_ready;             // turn the cannon can fire again
// Derived by recompute()
  int hull, hull_max;
  int move_cost;   // Action points spent per tile while sailing
  int hold_max;    // Cargo crates the hold can take
  int length;      // tiles, for drawing
  std::vector<std::string> deck;   // Snakeskin: part per deck square
                                   // (workshop.cpp); 2 squares per tile
  int mounts;      // gun mounts
  int headx, heady; // Direction of travel, for drawing the bow

  Boat() : exists(false), name("Gull"), cls(0), plating(0), engine(0),
           paint(0),
           hold_level(0), invested(0), guns_mg(0), guns_cannon(0),
           mg_ammo(0), shells(0), cannon_ready(0), hull(1), hull_max(1),
           headx(1), heady(0)
  {
    recompute();
    hull = hull_max;
  }
  void recompute();
  int mounts_used() { return guns_mg + guns_cannon; }
  std::string class_name();
  int speed_rating();   // 100 = the starting skiff
};

// Snakeskin: a cargo contract from a harbor's job board (see port.cpp).
struct Contract
{
  std::string cargo;   // "medical supplies"
  int crates;          // still in the hold
  int lost;            // lost at sea or taken - still owed to the issuer
  int value;           // what one crate is worth to a buyer
  int from, to;        // settlement ids (History::settlements)
  int faction;         // who hired you; -1 for your own goods (salvage)
  int pay;             // paid on delivery
  int deadline;        // turn by which it must arrive
  bool overdue;        // deadline passed: the cargo now counts as stolen
  int serial;          // ties crate items to this contract (cargo.cpp)
  Contract() : crates(0), lost(0), value(0), from(-1), to(-1), faction(-1),
               pay(0), deadline(0), overdue(false), serial(0) { }
};

// Snakeskin: a harbor market's day (see market.cpp)
struct Market_state
{
  int day;
  std::vector<int> stock, bought, sold;   // per commodity
  Market_state() : day(-1) { }
};
int commodity_index(const std::string &name);   // -1 if not a market good
int commodity_value(int c);                      // base price of a good

// Snakeskin: crafting and construction jobs (workshop.cpp)
struct Job
{
  std::string name, category;
  std::string result;
  int result_count, minutes;
  std::vector<std::pair<Skill_type, int> > skills;       // all of them
  std::vector<std::pair<std::string, int> > qualities;   // tool quality, level
  std::vector<std::vector<std::string> > nears;          // stand by one of each
  std::vector<std::vector<std::string> > tools;          // groups: any one
  std::vector<std::vector<std::pair<std::string, int> > > comps;
  std::string needs, terrain, furniture;                 // constructions
  std::vector<std::pair<std::string, int> > yields;      // left behind
  std::vector<Skill_type> trains;                        // practice: (else by category)
  Job() : result_count(1), minutes(10) { }
};
struct Part_def
{
  const char* id;
  const char* name;
  const char* item;      // the item you fit
  int minutes, mechanics;
  bool stern_only;
  const char* effect;
  char sym;
  nc_color col;
  int price;             // at a shipyard
};
enum Work_kind { WORK_NONE = 0, WORK_CRAFT, WORK_BUILD, WORK_INSTALL,
                 WORK_REMOVE, WORK_MEND, WORK_DIG_GRAVE, WORK_REPAIR, WORK_LOCKPICK };
struct Work
{
  int kind, index, cell;
  Tripoint target;
  std::string part, what;
  Work() : kind(WORK_NONE), index(-1), cell(-1) { }
};

// Snakeskin: a job from an islander (quests.cpp)
enum Quest_type { QUEST_BOUNTY = 0, QUEST_CULL, QUEST_COURIER, QUEST_FETCH,
                  QUEST_SCOUT, QUEST_SALVAGE, QUEST_RETRIEVE,
                  QUEST_RAID, QUEST_EXTORT, QUEST_HIT,
                  QUEST_REACH };   // append only (saved)
// Snakeskin: an islander seeing a body to its grave (burial.cpp)
struct Burial
{
  int stage;          // 0 going for the body, 1 carrying it, 2 digging
  Tripoint body;      // absolute: where the body lies (stage 0)
  int body_uid;
  Tripoint plot;      // absolute: the grave
  Item corpse;        // carried (stages 1-2)
  int work, stuck;
  Tripoint last;      // absolute: where the bearer was last
  Path path;          // local, made with the map at path_x, path_y
  int path_x, path_y;
};

struct Quest
{
  int type;
  int giver, faction;        // settlement and its faction
  std::string giver_name;
  std::string target;        // "bandit", "zombie", "drowned", an item name
  int target_place;          // settlement: courier destination, ruins, lair
  int need, have;
  int cash, xp, standing;    // reward
  int deadline;              // turn; 0 = no deadline
  bool done;                 // objective met: go back and report
  int faction_target;        // QUEST_HIT: whose people
  int story;                 // storyline chapter (story.cpp), 0 = an ordinary job
  std::string pitch;         // what they said (not saved)
  int giver_uid;             // Snakeskin: the islander who gave it (-1: none known)
  Quest() : type(0), giver(-1), faction(-1), target_place(-1), need(1),
            have(0), cash(0), xp(0), standing(0), deadline(0), done(false),
            faction_target(-1), story(0), giver_uid(-1) { }
};

// Snakeskin: an islander you've talked to (islanders.cpp, ask_about_self)
struct Person
{
  std::string name;
  int age;
  bool known;                // they've told you their name
  int asked_day, asked;      // questions today
  int last_topic;            // not the same thing twice running
  bool male;                 // sprite and name agree (Game::islander_male)
  Person() : age(30), known(false), asked_day(-1), asked(0), last_topic(-1), male(true) { }
};

struct Port_board
{
  int turn_made;
  std::vector<Contract> offers;
};

bool is_islander(Entity* ent);   // Snakeskin: settlers and guards
int fruit_season(const std::string &ter);  // plants.cpp: season it bears, or -1
bool is_tree_name(const std::string &ter);  // plants.cpp: can be felled for a log
int boat_beam(int cls);          // boat_shape.cpp: tiles across
std::vector<Point> boat_offsets(int length, int beam, int hx, int hy);
std::vector<Point> deck_slots(int cls);     // helm.cpp: hull tiles, stern first
int deck_slot_index(int cls, Point uv);
int helm_slot(int cls);
Point slot_offset(int cls, Point uv, int hx, int hy);
Point slot_of_offset(int cls, Point off, int hx, int hy);
const int GRUDGE_THEFT = 1, GRUDGE_BLOOD = 2, GRUDGE_DAMAGE = 4;

// ships.cpp: vessels about their business at sea (kinds are saved)
enum Ship_kind { SHIP_FISHER = 0, SHIP_TRADER, SHIP_PATROL, SHIP_NOMAD, SHIP_BANDIT,
                 SHIP_KIND_MAX };
struct Ship_info
{
  int faction, home, kind, cls;   // whose, from which settlement, what, hull class
  Tripoint pos;                   // absolute tile at the middle of her hull
  int hx, hy;                     // heading (always cardinal)
  Point dest;                     // absolute tile she's steering for now
  Point goal;                     // where she's really bound, once past you (-1: none)
  int next_move;                  // turn of her next tile
  bool sated;                     // a raider who's had what she came for
  bool angry;                     // you've fired on her
  bool derelict;                  // nobody left aboard
  int stuck, best_d;              // moves without getting closer; closest yet
  int hull, hull_max;
  std::vector<int> crew;          // crew monster uids, standing on her deck
  std::vector<Item> hold;         // her stores, and what her dead had on them
  std::set<int> ashore;           // crew who've jumped ashore after you
  bool owned;                     // a boat of yours you left (saved; take her helm to sail her)
  bool fetch;                     // coming to pick you up (you shouted and waved)
  int fetch_stuck;                // turns she's been unable to get closer
  Boat stored;                    // ...and everything about her
  bool recall;                    // the landing party is heading back aboard
  int shore_quiet;                // turns the landing party hasn't seen you
};

// Snakeskin: where the time goes in a turn (test reports read it)
enum Perf_phase { PERF_DRAW = 0, PERF_FIELDS, PERF_MONSTERS, PERF_SEA, PERF_SHIPS,
                  PERF_CLIMATE, PERF_CONTRACTS, PERF_BOAT, PERF_HUD, PERF_TILES,
                  PERF_SHIFT, PERF_MINIMAP, PERF_NEARBY, PERF_MSGS, PERF_VICTIM,
                  PERF_PATH, PERF_ACT, PERF_MAX };
extern double PERF_TOTAL[PERF_MAX], PERF_WORST[PERF_MAX];
extern long PERF_COUNT[PERF_MAX];
struct Perf_timer
{
  int phase;
  long long start;
  Perf_timer(int p);
  ~Perf_timer();
};
std::string perf_phase_name(int p);

// climate.cpp: the weather (values are saved)
enum Weather_kind { WEATHER_CLEAR = 0, WEATHER_CLOUDY, WEATHER_FOG, WEATHER_DRIZZLE,
                    WEATHER_RAIN, WEATHER_THUNDER, WEATHER_SNOW, WEATHER_BLIZZARD,
                    WEATHER_MAX };
std::string weather_name(int w);
// Snakeskin: tiles (tiles.cpp)
extern bool TILES_MODE;
extern int TILE_ZOOM;      // drawn tile size in pixels
bool tiles_init();
bool tiles_ready();

class Game
{
public:
  Game();
  ~Game();

/**** Setup - Called only once ****/
  bool setup_ui();
  bool starting_menu(); // Choose from create character, load character, etc.
/* setup_new_game() creates the Worldmap, Map, and Player objects.
 * If a world_index is passed to it, it'll attempt to load that Worldmap - the
 * index refers to an element in worldmap_names.  Otherwise, it'll create a new
 * Worldmap.
 */
  bool setup_new_game(int world_index = -1);
  void opening_lines();      // Snakeskin: the first messages, from your start

/**** Engine - Main loop functions ****/
  bool main_loop();
  void reset_temp_values();
  void do_action(Interface_action act);
  void move_entities();
  void clean_up_dead_entities();
  void handle_player_activity();
  void complete_player_activity();
  void process_active_items();

/**** Engine - Called-as-needed ****/
  void shift_if_needed();  // Shift the map, if the player's not in the center
  void make_sound(std::string desc, int volume, Tripoint pos);
  void make_sound(std::string desc, int volume, Point pos);
  void make_sound(std::string desc, int volume, int x, int y);
  void make_sound(Sound snd, Tripoint pos);

// Pass NULL as shooter and Item() as it
  void launch_projectile(Ranged_attack attack,
                         Tripoint origin, Tripoint target);
// Pass NULL as shooter
  void launch_projectile(Item it, Ranged_attack attack,
                         Tripoint origin, Tripoint target);
// Pass Item() as it
  void launch_projectile(Entity* shooter, Ranged_attack attack,
                         Tripoint origin, Tripoint target);
// This one is the *real* one
  void launch_projectile(Entity* shooter, Item it, Ranged_attack attack,
                         Tripoint origin, Tripoint target);

  void player_move(int xdif, int ydif); // Handles all aspects of moving player
  void player_move_vertical(int zdif);

  void add_msg(std::string msg, ...);
// msg_query_yn adds a message, refreshes the HUD, and accepts Y/N input
  bool msg_query_yn(std::string msg, ...);

  void add_active_item(Item* it);
  void remove_active_item(Item* it);
  void remove_active_item_uid(int uid);
  bool destroy_item(Item* it, int uid = -1);
  bool destroy_item_uid(int uid); // destroy_item(NULL, uid)
// Temp value mutators
  void set_temp_light_level(int level);

/**** UI - Output functions ****/
  void draw_all();
  void update_hud();
  void print_messages();

/**** UI - Special screens and inputs ****/
  void debug_command();
  void pickup_items(Tripoint pos);
  void pickup_items(Point    pos);
  void pickup_items(int posx, int posy);
// TODO: Both are limited in that they can not return a point that the player
//       cannot currently see (they return Tripoint() instead).
  Tripoint target_selector(int startx = -1, int starty = -1,
                           int range  = -1, bool target_entites = false,
                           bool show_path = false);
  std::vector<Tripoint> path_selector(int startx = -1, int starty = -1,
                                      int range  = -1,
                                      bool target_entities = false,
                                      bool show_path = true);

/**** Data - Universal access functions ****/
  int get_item_uid();     // Get the next available UID (and increment)
  int get_furniture_uid();// Get the next available UID (and increment)
  bool minute_timer(int minutes); // Returns true once every $minutes minutes
  bool turn_timer(int turns);     // Returns true once every $turns turns
  int get_light_level();          // Current light distance, based on the time

/* is_empty() returns true if and only if the specified tile has a move_cost > 0
 * and there are no entities there.
 * TODO: Other requirements?
 */
  bool is_empty(int x, int y, int z);
  bool is_empty(Tripoint pos);

/* find_item() returns the location of the item.  If it == NULL, use the uid;
 * otherwise, use it.  If it == NULL and uid == -1, just fail immediately.
 * Returns [-1, -1, -1] on fail.
 */
  Tripoint find_item(Item* it, int uid = -1);
  Tripoint find_item_uid(int uid);  // find_item(NULL, uid)

/**** Boat ****/
  Tripoint to_absolute(Tripoint local);
  Tripoint to_local(Tripoint absolute);
  bool boat_is_at(Tripoint local);
  bool place_boat_near_player();
  void draw_boat();
  void put_map_glyph(Tripoint local, glyph g);

/**** Ports and cargo (port.cpp) ****/
  Point player_world_tile();     // world tile of the boat if aboard, else player
  int  port_here();              // settlement whose harbor we're at, or -1
  void port_menu(int settlement);
  void contracts_screen();
  void quest_details(int i);                 // port.cpp: who gave it, where they are
  void harbors_list();                       // port.cpp: J then h
  Entity* quest_giver(const Quest &q);       // the giver, if about on this map
  int quest_giver_of(Entity* ent);           // index of the quest they gave, or -1
  void giver_died(Entity* ent, bool seen);   // their quests pass to their settlement
  void find_lost_givers();                   // a missing giver is back home when you are
  void unstick_people();                     // nobody left standing in deep water
  bool on_loaded_map(Tripoint local);
  int quest_mark_uid;                        // giver marked on the map (-1: none)
// Snakeskin: aiming a gun (path_selector shows the shot; s/f/p pick how)
  bool aiming_gun;
  int aim_mode;                              // 0 snap, 1 aimed, 2 precise
  int hit_chance(int range, int mode);       // percent, for the shot you'd fire
  void draw_aim_info(Tripoint target);
  std::map<int, Person> people_known;        // islander uid -> name, age (islanders.cpp)
  Person& person(Entity* ent);
  bool islander_male(int uid, const std::string &role);   // tiles.cpp
  std::string known_name(Entity* ent);       // "" until they've told you
  void ask_about_self(Entity* ent);
  void check_contracts();        // deadlines and arrival messages, every turn
  void script_report();          // testmode.cpp: state + messages for test runs
  void script_command(const std::string &cmd, const std::string &arg);
  int  get_standing(int faction);
  void change_standing(int faction, int amount, bool spread);
  std::string standing_text(int value);
  nc_color standing_color(int value);
  int  hold_used();
  std::string direction_to(Point from, Point to);
  std::string turns_text(int turns);
  void generate_board(int settlement);
/**** Boats, shipyards and boat guns (shipyard.cpp) ****/
  void shipyard_menu(int settlement, bool black_market, int price_pct);
  void fire_boat_guns();
  Tripoint aim_boat_gun(int range, std::string gun);
  void draw_boat_hull(Tripoint deck);
/**** Trading (market.cpp) ****/
  int  price_factor(int settlement, int commodity);   // x100
  Market_state& market_for(int settlement);
  int  buy_price(int settlement, int commodity);
  int  sell_price(int settlement, int commodity);
  int  own_crates(int commodity);
  void add_own_crate(int commodity);
  bool remove_own_crate(int commodity);
  void market_menu(int settlement);
  void outfitter_menu(int settlement);
  int  item_value(Item &it);
  std::string price_rumour(Point here);

/**** Tiles (tiles.cpp) ****/
  void record_overlay(Tripoint local, glyph g);
  void draw_tiles_view();
  void refresh_map_view();
  std::map<int, glyph> tile_overlays;   // put_map_glyph() in tiles mode
  bool check_player_death();            // death screen; true if dead
  bool player_acting;                   // inside the player's action
  void sync_cargo();                    // hold <-> crate items (cargo.cpp)
  void reset_cargo_items();             // after loading
  std::map<int, int> cargo_synced;      // contract serial -> crates mirrored
  int next_cargo_serial;
  void unpack_crate(Item it);           // break open a crate (cargo.cpp)
  void provoke_islanders(Tripoint where);   // you hurt an islander
  std::set<int> tile_path;              // selector path, highlighted
  bool tile_bullet_on;                  // a projectile in flight (tiles)
  Tripoint tile_bullet;
  int bullet_dx, bullet_dy;
  bool bullet_big;                      // cannon shell, not a bullet
  void animate_projectile(const std::vector<Tripoint> &path, int end,
                          Tripoint origin, bool big);
  bool tile_cursor_on;                  // selector / look cursor
  Tripoint tile_cursor;
  void view_cells(int &cols, int &rows);   // map cells the view shows
  bool in_view(Tripoint pos);
  void change_zoom(int dir);               // -1 out, +1 in, 0 cycle
  void look_around(bool examine, bool talk = false);  // x / X / c
  void examine_tile(Tripoint pos);         // what x did next to you
// Snakeskin: e - interact with the tile next to you (CDDA's examine)
  void interact_adjacent();
  bool climb_target(Tripoint t, Point dir);   // a fence you can climb, with room beyond
  bool climb_over(Tripoint t, Point dir);
  bool on_climbable();                        // up on a fence or low wall
  bool climb_down(Point dir);                 // off the top of it, that way
  void list_around();                     // V: everything you can see
  void chop_tree(Tripoint where);         // workshop.cpp
  Point ask_direction(const std::string &what);  // prompt over the map
// Snakeskin: the square next to you to act on.  If only one square around
// you fits (kind: 0 open, 1 close, 2 smash, 3 interact, 4 grab), that's it -
// no question; none, and you're told; several, and you're asked.
  Point pick_adjacent(const std::string &what, int kind);
  bool adjacent_fits(Tripoint t, int kind);
// Taking or breaking what belongs to a settlement, seen by its people
  int property_owner(Tripoint local);     // faction, or -1
  Entity* property_crime(Tripoint where, int kind);   // the witness, or NULL
// What you carry, by uid -> (count, charges), to give back what was stolen
  std::map<int, std::pair<int, int> > carried_snapshot();
// Things you dropped (item uids): picking them up again is not theft.
// carried_snapshot() also notes what lay on the ground around you, so a
// pickup can tell whose things left the ground.
  std::set<int> yours_on_ground;
  std::map<long long, std::vector<int> > ground_before;
  void confiscate(const std::map<int, std::pair<int, int> > &before, Tripoint where,
                  Entity* witness);
  void theft_check(const std::map<int, std::pair<int, int> > &before, Tripoint where);
// climate.cpp: weather, air temperature, and how warm or wet you are
  int weather, weather_until;
  int body_heat[HP_PART_MAX];          // -100 freezing .. 0 fine .. +100 scorching
  int body_wet[HP_PART_MAX];           // 0 dry .. 100 soaked
  int body_clock[HP_PART_MAX];         // builds up to a point of cold or heat damage
  int body_band;                       // the worst band last told
  int weather_now();
  float base_air_temperature();
  float air_temperature();
  int weather_light_cap();
  void weather_tick();
  void body_tick();
  std::string climate_hud();
// ships.cpp
  std::map<int, Ship_info> ships;        // ship id -> the vessel
  std::map<int, int> crew_ship;          // crew monster uid -> her ship's id
  int next_ship_id;
  int ship_spawn_wait;                   // turn before which nobody new sails in
  int loot_into_ship;                    // a dying crewman's things go in her hold
  void ships_tick();                     // spawn out of sight, sail, fight, despawn
  Tripoint ship_local(const Ship_info &si);
  std::vector<Tripoint> ship_tiles(Tripoint centre, const Ship_info &si, int hx, int hy);
  bool ship_at(Tripoint local, int ignore_id = -1);
  int  ship_covering(Tripoint local);    // the ship over this tile, or -1
  bool ship_hostile(const Ship_info &si);
  bool crew_enemy(Entity* crewman, Entity* other);
  int  faction_of(Entity* ent);          // crew: their ship's; others: the island's
  bool attacks_on_sight(int faction);    // their people go for you when they see you
  void ship_provoked(int id);
  void ship_talk(Entity* crewman);       // c on one of her crew
  bool ship_interact();                  // e alongside: strip a derelict
  void ship_hull_hit(Tripoint local, int damage);
  void ship_sink(int id, bool by_you);
  void remove_ship(int id);
  int  ship_paint(int faction);
  int  ship_alongside(int max_d);        // ship id, or -1
  bool debug_spawn_ship(int kind);
  int on_ship;                           // the ship whose deck you're standing on, or -1
  bool stow_item(Item it);               // into your pack if it fits; no questions
  void ship_hold_menu(int id, int mode);  // 0 search, 1 she sinks after, 2 you take her
  bool step_onto_ship(Tripoint target);  // from your boat, a pier or the shore
// swim.cpp
  int swim_breath;                       // turns of hard swimming left in you
  bool swimming();                       // in deep water, nothing under you
  bool clinging();                       // holding on to floating wreckage
  bool swim_move(Tripoint target);       // a stroke into deep water
  void swim_tick();
  void boat_sunk();                      // into the water you go
  bool rescue_aboard(Tripoint target);   // a friendly crew haul you out
  void rescue_by(int id);                // ...and carry you to their harbor
  void hail_for_help();                  // shout and wave at any ship in sight
  bool stranded();                       // in the water, or ashore with no boat
  bool claim_ship(int id);               // an abandoned ship becomes yours
  std::string ship_label(const Ship_info &si);   // "the Gull" / "the abandoned trawler"
  std::string boat_save_line(const Boat &b);
  Boat boat_load_line(std::istream &in);
  void debug_teleport_quiet(Point wt);
// arson (game.cpp)
  std::map<int, int> arson_day;          // settlement -> day its buildings last burned by you
  std::map<int, int> arson_tiles;        // faction -> tiles of theirs you've burned (this session)
  void arson_burned(Tripoint local);     // a fire you set took one of their tiles
  bool crime_by_fire;                    // property_crime: you set it alight
  int hit_armor_divisor;                 // x10: a bullet's penetration (15 = armour counts 2/3)
  int rain_on_fire(Tripoint local);      // extra burn-down for an open fire in the rain
// mending clothes (workshop.cpp): a sewing kit and rags
  void mend_clothing();
// Snakeskin: repairing gear (workshop.cpp) and paying a smith (port.cpp)
  int repair_tool_kind(Item &tool);         // 0 guns, 1 blades, 2 the rest; -1 none
  void repair_gear(int kind);
  void name_item();                          // a with a permanent marker
  bool pick_lock(Tripoint door);             // e on a locked door
  void finish_pick_lock();
  bool crime_lock;                           // property_crime: you're at their lock
  bool crime_colours;                        // property_crime: you're at their flag
  void finish_repair();
  void smith_menu(int s);
  int smith_price(Item &it, int s, bool reinforce);
  bool smith_reinforces(Item &it, int s);
  void finish_mend();
// hearth.cpp
  bool is_hearth(const std::string &terrain);  // wood stove, fireplace, fire pit
  int hearth_burning(Tripoint t);        // turns of fire left there
  bool tend_hearth(Tripoint t);          // light it or feed it
  bool near_fire();                      // warmed by a fire (climate)
  void fire_heat_tick();                 // a blaze scorches whoever's near it
  bool crew_ashore(int uid);             // one of a landing party
  bool ships_at_war(const Ship_info &a, const Ship_info &b);  // bandits and everyone else
  bool crew_return(Monster* m);          // a recalled crewman's turn: back aboard
  void land_crew(int id);                // put her fighters ashore near you
  bool shore_tile(Tripoint p);           // dry, open ground a man can stand on
  bool spawn_ship(int kind, int settlement, bool close);
  std::vector<std::string> describe_tile(Tripoint pos, int range);
  void draw_selector(std::vector<Tripoint> &path, Tripoint target,
                     bool show_path, int minx, int miny, int maxx, int maxy);

/**** Save / load (savegame.cpp) ****/
  bool save_game();
  bool load_game(std::string world_name);
  bool worlds_menu(int &current_world, bool start_on_save);  // Load + Manage worlds

/**** Island people (islanders.cpp) ****/
  int  faction_at(Tripoint local);        // faction holding that island, or -1
  Monster_type* guard_for(Tripoint local);  // militiaman / guard / veteran guard by town size
  bool people_hostile_at(Tripoint local);
  bool meet_islander(Entity* ent);        // talk / attack prompt
  void talk_to_islander(Entity* ent);   // the talk menu (quests.cpp)
  void islander_rumour(Entity* ent, int ship_home = -1);     // "what's the news?" (islanders.cpp)
// Crafting, construction, the boat editor (workshop.cpp)
  Work work;
  int sleep_hp;                        // hit points when you lay down
  int have_amount(const std::string &name);
  int best_quality(const std::string &quality, std::string *which = NULL);
  bool near_station(const std::string &what);
  bool fire_lasts(const Job &job);
  void kill_practice(Monster* mon);
  void apply_splint();
  void use_amount(const std::string &name, int n);
  bool job_ready(const Job &job, std::vector<std::string> *lines);
  void use_job_components(const Job &job);
  bool site_ok(const Job &job, Tripoint p, std::string &why);
  int job_menu(const std::string &title, std::vector<Job> &jobs);
  void start_work(int kind, int index, Tripoint target, int cell,
                  std::string part, int minutes, const std::string &what);
  void crafting_menu();
  void go_to_sleep();                  // $ (workshop.cpp)
  void wait_menu();                    // | (workshop.cpp)
  bool danger_near(int range, const char* doing);
  bool sleep_interrupted();
  void construction_menu();
  void finish_work();
  bool work_interrupted();
  int boat_part_count(const std::string &id);
  bool near_boat();
  void finish_part_work(bool install);
  void boat_editor(bool yard, int price_pct = 100);
  bool use_paint(Item it);             // workshop.cpp
  void boat_part_effects();
  void boat_part_light();
  bool use_hull_patch(Item it);
  int fit_deck(const std::vector<std::string> &old_deck);
// Quests (quests.cpp)
  std::vector<Quest> quests;
  std::map<int, int> quest_taken_day;   // settlement -> day you took its job
  int settlement_at(Tripoint local);
  std::string quest_text(const Quest &q);
  bool make_gang_quest(int s, Quest &q);
  bool make_quest(int s, Quest &q, int pref = 0);
  bool make_first_boat_quest(int s, Quest &q);
  int  island_zombies(int island);   // Snakeskin: the dead on it, loaded or not
  bool island_wooded(int island);    // woods or mangroves: branches, logs
  void offer_quest(int s, Entity* ent);
  void finish_quest(int i);
  void pay_quest(const Quest &q, const std::string &line);
  void quest_event(int type, const std::string &target, int place = -1);
  void check_quests();
  std::vector<std::string> quest_lines();
/**** Sea dangers and navigation (sea.cpp) ****/
  void sea_tick();                 // after each move at sea: encounter rolls
  void sea_encounter();
  void sea_update();               // every turn: storms, raiders, flotsam
  Tripoint find_sea_spot(int min_d, int max_d);
  bool spawn_sea_monster(std::string name, int min_d, int max_d);
  Tripoint find_sea_spot_offscreen();   // Snakeskin: past the view's edge, out of sight
  bool spawn_sea_monster_offscreen(std::string name);   // things that sail in
  bool send_raiders(int bandit_fac);    // a gang's boat from over the horizon
  void haul_flotsam();
  void check_flotsam(Tripoint local);  // haul a floating crate if one's here
  void draw_sea_overlay();             // water ripples and the boat's wake
  void update_minimap(cuss::element* minimap);
// Snakeskin: navigation in pixels (navgame.cpp)
  bool mm_on;                        // the minimap is drawn in pixels
  int mm_x, mm_y, mm_w, mm_h;        // its place in the HUD, in characters
  void draw_pixel_minimap();
  int  lose_cargo(int crates);     // random crates overboard; returns count
  int  seize_cargo(int crates);    // most valuable first; returns count
  void damage_hull(int amount, std::string why);
  std::string cargo_loss_text(int lost);
  bool set_nav_target(int settlement, bool quiet = false);  // mark a harbor
  std::string nav_heading();       // "Bellstead 21 lg S" (straight line)

/**** Contained data ****/
  Boat boat;
  bool aboard;
  Map*        map;
  Worldmap*   worldmap;
// Note that player should always == &(entities[0])
  Player*     player;
  Entity_pool entities;

  Time time;

// Snakeskin economy
  int cash;
  std::vector<Contract> contracts;   // cargo in the hold
  std::vector<int> standing;         // per faction, -100 .. 100
// Where you started and who you belong to (starts.cpp)
  int home_settlement, home_faction, home_role;
  int home_kind();                   // Faction_type of home_faction, or -1
  void faction_start();              // money, standing, boat, charts by kind
// live_world.cpp: history goes on, a season at a time
  int world_season;                  // year*4+season of the last world turn, -1 unset
  int live_events;                   // history events from here on happened in play
  void season_tick();
// burial.cpp: the islanders bury their dead
  std::map<int, Burial> burials;     // bearer uid -> (not saved)
  std::map<int, int> burial_retry;  // body uid -> turn to try again (no way there)
  void burials_tick();
  bool burial_turn(Monster* m);
  bool burial_step(Monster* m, Burial &b, Tripoint target);
  Tripoint burial_plot(Tripoint spot);
  void drop_burial_bodies();
  std::map<Point, std::string, Pointcomp> grave_names;   // abs tile -> inscription (saved)
  std::map<Point, int, Pointcomp> grave_buried;          // abs tile -> turn buried (saved)
  std::string grave_text(Tripoint local, bool fresh);
  bool grave_interact(Tripoint t);
  bool property_crime_grave(Tripoint t);
  void finish_dig_grave();
  bool crime_grave;                  // property_crime: you're robbing a grave
  void world_turn(int year);
  void world_changed(const std::vector<int> &settlements);
  void settle_people(const std::vector<int> &settlements);
// story.cpp: your faction's storyline
  int story_chapter;                 // next/current chapter 1..5, 6 = done
  int story_target, story_target2;   // island / settlement / landmark per kind
  std::string story_title();
  std::string leader_name();
  void story_pick_targets();
  std::string island_ref(int id);
  std::string harbor_ref(int s);
  int  story_harbor(int lo, int hi);
  bool make_story_quest(int chapter, Quest &q, std::string &title);
  bool story_available(int s);
  void story_offer(int s);
  void track_story();
  void story_chapter_done(const Quest &q);
  void story_finale();
  void wake_sleepers(Tripoint pos, int volume);   // islanders.cpp
  void debug_teleport(Point wt);   // testmode.cpp: test mode only
  Point debug_place(std::string where);
// Snakeskin: why a faction hates you, so they say the right thing
  std::vector<int> grudge;           // per faction: GRUDGE_THEFT | GRUDGE_BLOOD
  void add_grudge(int faction, int kind);
  std::string grudge_text(int faction, int form);  // see islanders.cpp
  std::map<int, Port_board> boards;  // job boards by settlement
  std::map<int, Market_state> markets; // harbor markets by settlement
  std::set<int> ports_visited;         // Snakeskin goals (track_goals)
// The chart (world tiles you know) and the harbors you've heard of
  std::vector<char> chart;
  std::set<int> known_harbors;
  void ensure_chart();
  void reveal_chart(Point center, int radius, bool whole_islands = false);
  void reveal_island(int id, int margin);   // navgame.cpp
  void buy_island_chart(int s, int pct);    // port.cpp
  void clinic(int s);                       // port.cpp: medics heal you
  void know_harbor(int s);
  void buy_charts(int s);              // port.cpp
// What you've seen of the local map: per submap, a flag per tile (1 seen,
// 2 seen with furniture on it - what turns up later stays unknown till seen)
  std::map<long long, std::vector<char> > tile_memory;
  bool remembers(Tripoint abs);
  int  memory_at(Tripoint abs);              // 0, 1, 2
  void remember(Tripoint abs, bool furniture);
  bool player_sees(Tripoint local);          // in sight now (light, fog)
  bool wadeable(Tripoint local);             // shallow water you can stand in
  void hear_gunfire(Tripoint local);         // out of sight: only the sound
  int heard_shot_turn, heard_shot_dir;
  std::set<int> ruins_searched;
  Point last_goal_tile;
  void track_goals();
  int last_port;                     // for "you come alongside" messages
  int nav_target;                    // settlement marked on the chart, or -1
  int last_sea_spawn;                // uid of the last spawn_sea_monster()
  std::map<int, int> cutter_faction; // patrol cutter uid -> its faction
  std::map<int, int> cutter_asked;   // cutter uid -> turn it may ask again
// bandits.cpp: gangs, merchant luggers, tribute
  std::map<int, int> merchant_faction;  // lugger uid -> who she sails for
  std::map<int, int> merchant_met;      // lugger uid -> already hailed
  std::map<int, int> tribute_day;       // settlement -> day it last paid you
// plants.cpp: fruit trees and bushes, picked once a season
  std::map<Point, int, Pointcomp> plants_picked;  // abs tile -> year*4+season
  std::set<Point, Pointcomp> built_by_you;        // abs tiles you built: yours to wreck
  bool plant_picked(Tripoint abs);
  bool harvest_plant(Tripoint local);
  std::vector<std::pair<int, int> > story_marks;   // load: quest index -> chapter
  bool gang_friendly_at(Tripoint local);
  int  merchant_owner(Point here);
  bool spawn_merchant(int faction);
  void merchant_tick(Entity* ent, int d, bool &gone);
  void rob_merchant(Entity* ent, int faction);
  void merchant_sunk(Entity* ent);
  std::string demand_tribute(int s);
  int seaworthiness();               // class + plating (sea.cpp)
// The boat's footprint (boat_shape.cpp)
  std::vector<Tripoint> boat_footprint(Tripoint deck, int hx, int hy);
  std::vector<Tripoint> boat_tiles();
  bool boat_occupies(Tripoint local);
  int hull_distance(Tripoint local);
  bool footprint_ok(Tripoint deck, int hx, int hy, bool entities_block,
                    std::string *why);
  bool berth_near(Tripoint centre, int max_rad, const std::vector<short>* near_sea = NULL);
  std::vector<short> sea_steps();            // water steps from open ocean, per local tile
// Snakeskin: where your boat can go without taking a beating (sea.cpp)
  bool sea_reachable(Point from, Point target, int radius = 1);
  std::vector<char> sea_reach;               // world tiles, from sea_reach_from
  Point sea_reach_from;
  int sea_reach_worth;
  bool relocate_boat();
  bool sail_step(int dx, int dy);
// The helm and driving (helm.cpp)
  bool at_helm;
  int throttle;                      // -1 astern, 0 stopped, 1.. ahead
  int steer_hx, steer_hy;            // where the wheel points her (0,0 unset)
  bool clear_islanders_ahead(int dx, int dy, int hx, int hy);
  bool berth_roomy(Tripoint deck, int hx, int hy);
  Point deck_uv;                     // the player's deck slot
  int max_throttle();
  std::string throttle_text();
  void carry_player();
  bool boat_try_move(int dx, int dy, int hx, int hy, bool events,
                     std::string *why);
  void drive_input(int dx, int dy);
  void walk_deck(int dx, int dy);
  void board_boat(Tripoint target);
  void toggle_helm();
  Tripoint gun_tile(const std::string &id);
  void boat_tick();
  int footprint_reefs(Tripoint deck, int hx, int hy);
  void rough_water_tick(Point wt);
  int last_rough;
  Point last_sea_tile;               // for encounter rolls
  int sea_calm;                      // world tiles since the last encounter
  int storm_left, wind_dx, wind_dy;  // storm turns remaining; wind push
  int fog_left;                      // Snakeskin: fog bank turns remaining
  void rescue_castaway();
  void read_bottle();
  std::vector<Tripoint> wake;        // recent boat positions (absolute)
  int raider_faction, patrol_faction;

// Not used; TODO: Remove this?
  Generic_map scent_map;

private:
  Window *w_map;
  Window *w_hud;
  cuss::interface i_hud;
  std::vector<Game_message> messages;
  std::vector<Item*> active_items;
  std::vector<std::string> worldmap_names;
  int last_target;
  int new_messages;
  int next_item_uid;
  int next_furniture_uid;
  bool game_over;

// Temp values; all reset in reset_temp_values()
  int temp_light_level;

// Just adds the message, after it's been formatted and everything.
// Used by add_msg(), msg_query_yn(), and any other similar functions.
  void add_msg_static(std::string message);
};

#endif
