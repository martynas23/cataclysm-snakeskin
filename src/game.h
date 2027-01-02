#ifndef _GAME_H_
#define _GAME_H_

#include "map.h"
#include "skill.h"
#include <set>
#include <chrono>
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
#define WORLD_EDGE 3       // Snakeskin: leagues of fog wall round the world's rim

struct Boat_class
{
  const char* name;
  int hull, hold, mounts, length, move_cost, price;
  int tank, burn;               // litres of diesel; millilitres a tile (fuel.cpp)
  const char* desc;
};
extern const Boat_class BOAT_CLASSES[];
extern const int NUM_BOAT_CLASSES;      // the classes a shipyard builds (0-3)
#define BOAT_RAFT 4                     // lashed logs: you build her; no yard sells one
inline int boat_rank(int cls) { return cls == BOAT_RAFT ? 0 : cls; }   // size, for sums
int boat_price(int cls);                // what a yard asks (a used skiff too)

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
  int fuel = 0, fuel_max = 0;      // diesel, in millilitres (fuel.cpp); fuel_max 0: no engine
  int burn_rate(int throttle);     // millilitres a tile
  int tuning = 0;                  // the machinists' work on her engine, 0-3: burns less (saved in XTRA)
  std::vector<Item> lockers;       // Snakeskin: what you've stowed aboard
  int locker_room() { return 120 + 40 * hold_max; }   // volume (lockers, hold upgrades)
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
    fuel = fuel_max;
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
  bool overdue;        // deadline passed: late, interest is running
  bool thief;          // never settled: the cargo now counts as stolen
  int serial;          // ties crate items to this contract (cargo.cpp)
  Contract() : crates(0), lost(0), value(0), from(-1), to(-1), faction(-1),
               pay(0), deadline(0), overdue(false), thief(false), serial(0) { }
};

// Snakeskin: a crate of yours that went over the side and still floats
struct Adrift_crate
{
  std::string cargo;
  int value, from, to, faction;    // the contract it came out of
};

// Snakeskin: a harbor market's day (see market.cpp)
struct Market_state
{
  int day;
  std::vector<int> stock, bought, sold;   // per commodity
  Market_state() : day(-1) { }
};
// Snakeskin: what you've bought from and sold to an outfitter's shelves since
// she last restocked (what she'd have otherwise follows from the place and day)
struct Sea_note                  // a message out of a bottle (notes.cpp); saved
{
  int turn, kind, island;        // when; 0 words, 1 a buried chest, 2 at a ruin; history island
  Point tile, chart;             // world tile it's buried in; where the chart opens
  int dx, dy, mark;              // the chest from the tree; which marked tree (your own: 1 if it's on the chart)
  bool placed, spotted, found;
  Tripoint tree, cache;          // absolute, once placed
  Point tried;                   // where you were when it last failed to place (not saved)
  std::string title, text;
  Sea_note() : turn(0), kind(0), island(-1), dx(0), dy(0), mark(0), placed(false), spotted(false),
               found(false), tried(-1, -1) { }
};
void write_note(Sea_note &n);      // a page to write on (notes.cpp)
struct Shop_state
{
  int period;
  std::map<std::string, int> delta;
  Shop_state() : period(-1) { }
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
                 WORK_REMOVE, WORK_MEND, WORK_DIG_GRAVE, WORK_REPAIR, WORK_LOCKPICK,
                 WORK_PRY, WORK_STRIP,       // stripping a derelict: index is her ship id
                 WORK_DIG_CACHE,             // digging for what a note in a bottle tells of
                 WORK_FISH };                // a line in the water (fishing.cpp)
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
struct Walk
{
  int stuck = 0;
  Path path;          // local, made with the map at path_x, path_y
  int path_x = -99999, path_y = -99999;
};

// What a townsperson's doing (routines.cpp)
enum Routine_kind { ROUTINE_NONE = 0, ROUTINE_FISH, ROUTINE_GARDEN, ROUTINE_CRAFT, ROUTINE_STORES, ROUTINE_GRAVE,
                    ROUTINE_COMPANY, ROUTINE_PATROL, ROUTINE_WOOD, ROUTINE_COOK, ROUTINE_BUILD, ROUTINE_MAX };
// A step of a job (townwork.cpp): stand at `at`, work `turns` on `thing`, and it's done
enum Step_kind { STEP_FELL, STEP_PLANT, STEP_TAKE, STEP_PUT, STEP_TEND, STEP_SAW, STEP_COOK, STEP_EAT, STEP_FIRE, STEP_MEND, STEP_BUILD };
struct Job_step { int kind; Tripoint at, thing; int turns; std::string what; int n; };
struct Site_tile { Tripoint at; std::string what; };    // absolute; a terrain, or "+" and a piece of furniture
struct Left_door { std::string was, open; int turn; };
struct Town_room { std::vector<Tripoint> tiles, windows, lamps; };
const int LAMP_TOWN = 150;         // people enough for lamps in the lanes and a light in every window
struct Routine : Walk
{
  int kind = ROUTINE_NONE;
  Tripoint at, thing;            // absolute: where they stand for it, what's there (a fisher: where the line went in)
  int until = 0, rest = 0, last = 0;
  bool there = false;
  std::vector<Job_step> job;     // what's left of it, the one in hand first
  std::vector<Item> load;        // in their arms
  int worked = 0, ate = -1;      // turns at this step; the last meal they had
  int away = 0;                  // turns on the way there, out of your sight
  Tripoint where;                // absolute: where they are
  int town = -1;                 // the settlement they were last in
  bool has_bed = false;
  Tripoint bed;                  // absolute: where they sleep
  Walk to_bed;
  int beds_tried = 0;            // tonight, with no way there
  std::set<Tripoint, Tripointcomp> no_bed;
};
struct Town_places
{
  int posx = -99999, posy = -99999, made = 0;
  std::vector<Tripoint> of[ROUTINE_MAX];
  std::vector<Tripoint> piles, trees, stumps, windows, lamps;      // where the wood's kept; trees in reach
  std::vector<Site_tile> broken;                                   // and what it was
  std::vector<Town_room> rooms;
  std::set<Tripoint, Tripointcomp> no_way;                         // tried twice, and there's no getting to it
  std::map<Tripoint, int, Tripointcomp> no_way_tries;
  int no_way_since = 0;
  std::map<int, std::vector<int> > covers;                         // uid: the trades they do too, nobody having them
  int covers_made = -1;
};

struct Burial : Walk
{
  int stage;          // 0 going for the body, 1 carrying it, 2 digging
  Tripoint body;      // absolute: where the body lies (stage 0)
  int body_uid;
  Tripoint plot;      // absolute: the grave
  Item corpse;        // carried (stages 1-2)
  int work;
  Tripoint last;      // absolute: where the bearer was last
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
  int taken;                 // the turn you took it on
  Quest() : type(0), giver(-1), faction(-1), target_place(-1), need(1),
            have(0), cash(0), xp(0), standing(0), deadline(0), done(false),
            faction_target(-1), story(0), giver_uid(-1), taken(0) { }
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
int marked_tree(const std::string &ter);    // plants.cpp: one a note goes by (0-2), or -1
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
enum Drift_kind { DRIFT_CRATE = 0, DRIFT_RAFT, DRIFT_BOTTLE, DRIFT_WRECK };   // sea.cpp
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
  bool lugger = false;            // a merchant lugger: comes to hail you (runs from bandits)
  bool hailed = false;            // ...and has, or has been caught
  bool sighted = false;           // you've seen her
  bool stripped = false;          // stripped bare: she sinks once her hold is empty (saved)
  bool cannon = false;            // a bandit gunboat (saved for derelicts)
  bool trained = false;           // ...her gun is on you
  int cannon_ready = 0;           // turn she can fire next
  int fuel = -1;                  // millilitres in her tank; -1: nobody's looked (saved for derelicts)
};

bool ship_swamped(const Ship_info &si);   // ships.cpp: a wreck, half under water

// Snakeskin: where the time goes in a turn (test reports read it)
enum Perf_phase { PERF_DRAW = 0, PERF_FIELDS, PERF_MONSTERS, PERF_SEA, PERF_SHIPS,
                  PERF_CLIMATE, PERF_CONTRACTS, PERF_BOAT, PERF_HUD, PERF_TILES,
                  PERF_SHIFT, PERF_MINIMAP, PERF_NEARBY, PERF_MSGS, PERF_VICTIM,
                  PERF_PATH, PERF_ACT, PERF_SHOTS,
       PERF_SECTOR_OUT, PERF_SECTOR_IN, PERF_MAX };
extern double PERF_TOTAL[PERF_MAX], PERF_WORST[PERF_MAX];
extern long PERF_COUNT[PERF_MAX];
// entity_at() by position without a search, while one of these lives
struct Entity_index_scope
{
  Entity_index_scope();
  ~Entity_index_scope();
};

struct Perf_timer
{
  int phase;
  long long start;
  Perf_timer(int p);
  ~Perf_timer();
};
std::string perf_phase_name(int p);

// camera.cpp: a photo is a first-person ASCII projection, kept on the camera
#define PHOTO_W 96
#define PHOTO_H 30
#define PHOTO_MAX 60
struct Photo
{
  int number;
  std::string name;
  std::string when;
  int w, h;
  bool flash;
  std::vector<unsigned char> ch;     // printable ASCII, or 1-6: drawn patterns
  std::vector<unsigned int> rgb;     // 0xRRGGBB per cell
  std::vector<unsigned int> bg;      // background per cell (the sky's tint)
  int wx, wy;                        // world tile it was taken on (-1: before that was kept)
  Photo() : number(0), w(0), h(0), flash(false), wx(-1), wy(-1) {}
};
std::string photo_save_line(const Photo &ph);
bool photo_load_line(std::istream &in, Photo &ph);

// climate.cpp: the weather (values are saved)
enum Weather_kind { WEATHER_CLEAR = 0, WEATHER_CLOUDY, WEATHER_FOG, WEATHER_DRIZZLE,
                    WEATHER_RAIN, WEATHER_THUNDER, WEATHER_SNOW, WEATHER_BLIZZARD,
                    WEATHER_MAX };
std::string weather_name(int w);
#define WEATHER_RADIO "weather radio"    // the item that puts the weather on the chart

// What the chart has of a league: nothing, what you were told or bought (water,
// and land as an outline), or what you've seen
enum Chart_mark { CHART_NONE = 0, CHART_SEEN = 1, CHART_OUTLINE = 2 };

// The sky over the whole world at one turn: fronts of cloud with rain in
// them, thunder at the heart, drifting on the wind.  Worked out from the
// world's seed and the clock alone, so nothing of it is saved.
struct World_params;
struct Sky
{
  Sky(const World_params &p, int turn);
  int at(float wx, float wy) const;        // a Weather_kind there (world tiles)
  float wind_x, wind_y;                    // which way it all drifts (length 1)
private:
  unsigned int seed;
  float along, across, hours;              // how far it has drifted
  float cloudy, drizzle, rain, thunder, fog;   // ranks from which each begins
  bool freezing;
};
// Snakeskin: tiles (tiles.cpp)
extern bool TILES_MODE;
extern int TILE_ZOOM;      // drawn tile size in pixels
bool tiles_init();
bool tiles_ready();

struct Pix;   // navdraw.h

// Snakeskin: what a new character takes over from an old voyage's world
// (savegame.cpp read_world_carry): the clock and everything the world kept of
// what was done in it.  The map, history, overrides and sector files come too;
// the old character's own things (pack, boat, cash, chart, people known,
// quests, photos, standing) don't.
struct World_carry
{
  bool ok = false;
  Time time;
  int base_year = STARTING_YEAR;
  int item_uid = 0, furniture_uid = 0;
  int threat_relief = 0;
  std::set<int> cleansed, searched, stale;
  int world_season = -1, live_events = -1;
  std::map<Point, int, Pointcomp> picked, grave_buried;
  std::map<Point, std::string, Pointcomp> grave_names;
  struct Creature { std::string type; Tripoint pos; int hp; };
  std::vector<Creature> creatures;   // everyone alive in the world, where they were
};
bool read_world_carry(const std::string &save, Worldmap* wm, World_carry &c);
bool copy_world_sectors(const std::string &from_save, const std::string &to);
bool save_exists(const std::string &name);
// Why a new world can't be called this ("" = it can)
std::string world_name_problem(const std::string &name);
std::string save_name_for(Worldmap* wm, const std::string &who,
                          const std::vector<std::string> &kept);

class Game
{
public:
  Game();
  ~Game();

/**** Setup - Called only once ****/
  bool setup_ui();
  bool starting_menu(); // Choose from create character, load character, etc.
/* setup_new_game() creates the Worldmap, Map, and Player objects.
 * Snakeskin: `world` names where the game starts - a saved voyage (the new
 * character takes over its world as it was left: World_carry), a kept world
 * (save/worlds/<name>.map), or "" for a fresh world.
 */
  bool setup_new_game(const std::string &world = "");
  void opening_lines();      // Snakeskin: the first messages, from your start
  void castaway_wreck();     // what the sea left on the beach with you
  int castaway_harbor();     // the living harbor a castaway makes for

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
  int light_no_weather();         // ...without fog, rain or snow closing it in
  bool under_roof(Tripoint local);   // indoors, or a floor/doorway/counter of a closed room
  bool under_roof(Tripoint local, std::vector<char> &known);   // known: one map's answers so far
  int sight_to(Tripoint target);  // how far you see toward it (no fog inside a room)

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
  void buy_boat_menu(int settlement, int price_pct);
  void launch_raft(Tripoint where);
  void fire_boat_guns();
  Tripoint aim_boat_gun(int range, std::string gun);
  void draw_boat_hull(Tripoint deck);
/**** Trading (market.cpp) ****/
  int  price_factor(int settlement, int commodity);   // x100
  Market_state& market_for(int settlement);
  int  buy_price(int settlement, int commodity);
  int  sell_price(int settlement, int commodity);
  int  sale_price(int settlement, int commodity, int crates);   // several at once
  int  own_crates(int commodity);
  void add_own_crate(int commodity);
  bool remove_own_crate(int commodity);
  void market_menu(int settlement);
  void outfitter_menu(int settlement, bool lugger = false);   // a lugger's own small stock
  int  outfitter_left(int s, const std::string &item, bool lugger = false);  // on the shelves
  int  yard_level(int s);              // 0 small boats, 1 trawlers and guns, 2 the big yards
  std::map<int, Shop_state> shops;     // by settlement (+ SHOP_LUGGER for her luggers); saved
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
  int view_x0, view_y0, view_ox, view_oy;   // draw_tiles_view: the corner tile, its pixel
  std::vector<char> view_seen;              // and which tiles it showed
  void draw_bullet(Tripoint at);        // a projectile in flight (tiles)
  void time_lapse();                    // long jobs and waits play out sped up
  struct Lapse {
    bool on, skip;                      // skip: a key was pressed, straight to the end
    int done, total;                    // turns
    double show_ms;                     // how long it takes on screen
    std::chrono::steady_clock::time_point start, drawn;
  } lapse;
  int msg_serial;                       // counts new messages
  int aboard_hp;                        // for release_held_keys
  std::set<int> hostile_seen;
  void release_held_keys(int serial, int alert);   // an Alert_type (settings.h)
  double shot_ms;                       // time left to show shots before you act again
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
  int surface_kind(Tripoint above, std::string &why);   // workshop.cpp: dig up
  void break_through_above(Tripoint p);
  std::string test_craft(std::string name);
  std::string test_build(std::string name, Tripoint p);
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
  int weather_next, weather_since;       // a change of weather that has to last to count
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
  bool wait_clear;                       // Snakeskin: waiting for the weather to clear
  int grab_uid;                          // a zombie that has hold of you, or -1
  bool break_grab();                     // false: it holds you this turn
  Work paused_work;                      // Snakeskin: work broken off, to pick up again
  Tripoint paused_at;                    // its target, absolute
  int paused_left;                       // action points it still needed
  int fill_bottles(bool fill, int most); // market.cpp: water into the bottles you carry
  bool beyond_world_edge(Tripoint local); // the fog wall round the world
  bool stow_item(Item it);               // into your pack if it fits; no questions
  void ship_hold_menu(int id, int mode);  // 0 search, 2 you take her
  void finish_strip_ship(int id);         // the hour's work done: it all lies in her hold
  bool boat_beside_ship(int id);          // your boat's lockers and hold in reach of her
  bool step_onto_ship(Tripoint target);  // from your boat, a pier or the shore
  Tripoint gangway(Tripoint target, int dx, int dy);   // a deck within a stride that way (helm.cpp)
  void ship_cannon(int id, int d);       // a gunboat's gun
  int  gunboat_odds(int lair);           // one bandit ship in this many has one
  bool want_gunboat = false;             // the next bandit ship spawned is one (test)
  int  raid_weight(Point here);          // how thick bandits are here (sea.cpp)
// swim.cpp
  int swim_breath;                       // turns of hard swimming left in you
  bool resume_turn;                      // loaded mid-turn: don't start the turn again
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
// camera.cpp
  std::vector<Photo> photos;                 // on your camera (saved: PHOTOS)
  std::set<std::pair<int, int> > photos_sold; // (settlement, place) prints bought (SOLDPHOTOS)
  int photo_price(int s, const Photo &ph, std::string &why);   // camera.cpp: 0 = won't buy
  void sell_photos(int s);                    // harbor menu p
  bool role_is(const char* name);             // starts.cpp: your starting role
  int next_photo;                            // number the next one gets
  int face_dx, face_dy;                      // the way you last moved: the camera looks there
  Photo render_photo(float yaw = 0, int pitch = 0);   // yaw degrees clockwise, pitch rows (+ up)
  void draw_photo(const Photo &ph, const std::string &footer);
  bool take_photo(bool ask);
  void photo_album(int start);
  void use_camera();                         // a with a camera
  std::string photo_place_name();
  bool pick_lock(Tripoint door);             // e on a locked door
  void finish_pick_lock();
  bool crime_pry;                            // property_crime: you're at their crate
  bool crime_lock;                           // property_crime: you're at their lock
  bool crime_dig;
  int last_throw_turn;                       // Snakeskin: a kill this turn was thrown                            // property_crime: you're digging their ground
  std::map<Point, int, Pointcomp> dig_marks; // Snakeskin: holes you left in their ground (abs) -> faction
  bool digging_work();                       // workshop.cpp: the work is digging at the surface
  void mark_dug(Tripoint local);             // a hole of yours on their ground, to be found
  void dig_marks_tick();                     // someone comes across one
// Snakeskin: farming and rain barrels (farming.cpp)
  struct Crop { int kind; int grown; int wet; int dry; };  // growing minutes so far; minutes of
                                             // moisture left; minutes it has gone dry
  std::map<Tripoint, Crop, Tripointcomp> crops;        // abs tile -> what's sown there
  std::map<Tripoint, int, Tripointcomp> rain_water;    // abs tile of a rain barrel -> drinks
  void farm_tick();
  void farm_tick_now();
  bool farm_interact(Tripoint local);
  void rain_barrel_built(Tripoint local);
  std::string crop_name(Tripoint abs);
  void farm_save(std::ostream &out);
  void farm_load(std::istream &in, const std::string &tag);
  std::string farm_report();
// Snakeskin: traps you build (traps.cpp)
  struct Trap { int kind; int uses; int burn; std::string under; };  // catches left; turns
                                             // left burning; ground it was set on
  std::map<Tripoint, Trap, Tripointcomp> traps;          // abs tile -> your trap
  bool trap_busy;                            // a trap is going off (no traps inside traps)
  bool trap_alarm;                           // a tripwire rattled within earshot
  Trap* trap_at(Tripoint local, int *kind = NULL, bool *second = NULL);
  void trap_built(Tripoint local, const std::string &under);
  void trap_spent(Tripoint local, int kind);
  void trap_provokes(Monster* m);
  bool trap_step(Entity* who, Tripoint from);
  void trap_light(Tripoint local);
  void trap_tick();
  bool trap_interact(Tripoint local);
  void trap_save(std::ostream &out);
  void trap_load(std::istream &in);
  std::string trap_report();
// Snakeskin: spoiling food and curing it (curing.cpp)
  struct Rack_item { Item it; int done; };             // done: 0..1000 cured
  struct Rack { int kind; std::vector<Rack_item> items; };   // kind 0 drying, 1 smoking
  std::map<Tripoint, Rack, Tripointcomp> racks;        // abs tile -> what hangs there
  float air_at(int wx, int wy, int z, int turn);       // climate.cpp: no weather
  void age_food(Item &it, int wx, int wy, int z, int now);
  void age_all_food(int now);                          // everything loaded, carried, stowed
  void food_tick();                                    // hourly ageing, racks every 10 min
  void rack_tick_now();
  bool rack_interact(Tripoint local);
  void rack_built(Tripoint local, int kind);
  void food_poison_heave();
  void curing_save(std::ostream &out);
  void curing_load(std::istream &in);
  std::string curing_report();
  bool near_sea_water();                               // near_station("sea water")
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
  bool spawn_ship(int kind, int settlement, bool close, bool lugger = false);
  void lugger_hail(int id);
  std::vector<std::string> describe_tile(Tripoint pos, int range);
  void draw_selector(std::vector<Tripoint> &path, Tripoint target,
                     bool show_path, int minx, int miny, int maxx, int maxy);

/**** Save / load (savegame.cpp) ****/
  bool save_game();
  bool load_game(std::string world_name);
  int worlds_menu(std::string &new_world, bool start_on_save);  // 1 loaded, 2 new game in new_world  // Load + Manage worlds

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
  bool crate_interact(Tripoint t);   // harbor crates: pry the lid, take what's in
  void finish_pry_crate();
  bool deconstruct_need(Tripoint p, int &minutes, std::string &tool);   // Snakeskin
  void take_apart(Tripoint p);
  bool salvage_work();
  void boat_lockers();                   // helm.cpp: stow things aboard / take them
  bool wield_item(Item it);              // into your hand; what you held goes away
  void note_state();                     // for a crash log
  bool stow_aboard(Item it, bool quiet); // into the boat's lockers if there's room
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
  void boat_editor(bool yard, int price_pct = 100, int level = 2, bool works = false);
  int  engine_pct(int s);              // what a machinists' harbor asks for engine work, of the usual;
                                       // 0: no machinists here (shipyard.cpp)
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
  int  sea_trouble_chance(Point here);
  void sea_tick();                 // after each move at sea: encounter rolls
  void sea_encounter();
  void sea_update();               // every turn: storms, raiders, flotsam
  Tripoint find_sea_spot(int min_d, int max_d);
  bool spawn_sea_monster(std::string name, int min_d, int max_d);
  Tripoint find_sea_spot_offscreen();   // Snakeskin: past the view's edge, out of sight
  bool spawn_sea_monster_offscreen(std::string name);   // things that sail in
  Tripoint find_drift_spot(int clear, bool offshore = false);   // off the edge of the view, ahead of the bow
  bool drift_in(int kind);              // Drift_kind: something floating, ahead of you
  void drift_sighted();                 // ...and what you say when it comes into view
  bool send_raiders(int bandit_fac);    // a gang's boat from over the horizon
  void haul_flotsam();
  void check_flotsam(Tripoint local);  // haul a floating crate if one's here
  void draw_sea_overlay();             // water ripples and the boat's wake
  void update_minimap(cuss::element* minimap);
// Snakeskin: navigation in pixels (navgame.cpp)
  bool mm_on;                        // the minimap is drawn in pixels
  int mm_x, mm_y, mm_w, mm_h;        // its place in the HUD, in characters
  void draw_pixel_minimap();
  void draw_level_minimap(Pix &P, int X0, int Y0, int W, int H);  // z != 0
  int  lose_cargo(int crates);     // random crates overboard; returns count
  bool float_crate(const Contract &c);        // a lost crate bobs up by the hull
  void recover_crate(const Adrift_crate &a);  // ...and is hauled back aboard
  int  late_percent(const Contract &c);       // interest on a late load, % of value
  bool holds_stolen(int faction);             // an unsettled load of theirs gone to theft
  int  late_fee(const Contract &c, int crates);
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
  bool burial_step(Monster* m, Walk &b, Tripoint target, bool keys = false);     // keys: to the locked doors in town
  bool walk_route(Tripoint from, Tripoint to, Path &path, bool keys = false);
// The town's work (townwork.cpp)
  std::set<int> town_ready;                                        // places you've been to, as they were set up then
  std::map<int, std::pair<int, int> > town_felled, town_built;     // day and trees; houses, and the turn they may start another
  std::map<int, std::vector<Site_tile> > town_sites;               // what's still to do on the house going up
  std::map<Tripoint, int, Tripointcomp> saplings;                  // turn planted
  std::map<Tripoint, Left_door, Tripointcomp> doors_left;
  bool stand_beside(Monster* m, Tripoint thing, Tripoint &at, bool on_it);
  int  town_stock(int s, const std::string &what);
  bool town_find(int s, const std::string &what, Tripoint &where);
  bool town_store(int s, const std::string &what, Tripoint from, Tripoint &where);
  void pick_piles(int s, Town_places &t);
  bool job_taken(Monster* m, Tripoint thing);
  bool add_step(Monster* m, Routine &r, int kind, Tripoint thing, int turns, const std::string &what, int n);
  bool find_job(Monster* m, Routine &r, int s, int trade);
  std::vector<int> trades_covered(Monster* m, int s);
  bool plan_house(int s);
  void drop_job(Monster* m, Routine &r, bool no_way);
  bool job_turn(Monster* m, Routine &r);
  void find_broken(int s, Town_places &t, Tripoint p);
  void settle_town(int s, Town_places &t);
  void town_tick();
  void town_put_down();
  std::string job_text(Routine &r);
  std::string job_tool(Routine &r);
  std::string town_report();
  void town_save(std::ostream &out);
  bool town_load(std::istream &in, const std::string &tag);
  void town_sow(Tripoint abs, int percent);                        // farming.cpp
  void town_tend(Tripoint abs, std::vector<Item> &load);
// The town's lights (townlight.cpp)
  struct Light_reach { int radius = 0, made = 0; std::vector<std::pair<Point, int> > lit; };
  std::map<Tripoint, Light_reach, Tripointcomp> lights_known;
  std::vector<unsigned char> town_light;                           // the loaded map, 0..255; empty by day
  std::set<Tripoint, Tripointcomp> lamps_on;
  int light_x = -99999, light_y = -99999, light_made = -99999;
  void find_rooms(int s, Town_places &t);
  std::set<int> town_lit;                                          // places whose houses have been given lamps (saved)
  void hang_lamps(int s, Town_places &t);
  const Light_reach &light_reach(Tripoint abs, int radius);
  void light_towns();
  int  light_at(Tripoint local);
  int  lit_range();
  std::map<int, Routine> routines;         // uid -> (not saved)
  std::map<int, Town_places> places_in_town;
  int routine_routes = 0, routine_route = -1;   // routes worked out this turn, and which turn
  Town_places &town_places(int s);
  bool find_routine(Monster* m, Routine &r, int s, int kind, int reach);
  void pick_routine(Monster* m, Routine &r);
  bool bed_down(Monster* m);                       // one turn of going to bed.  False: nowhere to go
  bool find_bed(Monster* m, Routine &r);
  bool routine_turn(Monster* m);
  void ask_about_work(Entity* ent);
  std::string routine_text(Entity* e);
  std::string routine_tool(int uid);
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
  void world_changed(const std::vector<int> &changed, bool witnessed = false);   // witnessed: you were there
  void settle_people(const std::vector<int> &settlements);
// story.cpp: your faction's storyline
  int story_chapter;                 // next/current chapter 1..5, 6 = done
  int story_target, story_target2;   // island / settlement / landmark per kind
  std::string story_title();
  std::string leader_name();
  void story_pick_targets();
  void story_look_for_targets(bool anywhere);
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
// Snakeskin: whose waters you're in (port.cpp)
  std::set<int> factions_met;          // peoples you've come across (saved)
  int waters_now;                      // faction whose waters you're in, -1 open sea
  int waters_told, waters_told_turn;   // last buoy you were told of
  void enter_waters(Point wt);
  void ensure_chart();
  void prepare_chart();
  bool has_weather_radio();                // the chart shows the weather only with one
  bool preview_job(int to, const std::string &what);
  void reveal_chart(Point center, int radius, bool whole_islands = false);
  void reveal_island(int id, int margin);   // navgame.cpp
  void mark_place(int s);      // a job takes you to settlement s: that spot, not its island
  void mark_spot(Point p);     // one league of the chart, as if seen
  void buy_island_chart(int s, int pct);    // port.cpp
  void clinic(int s);                       // port.cpp: medics heal you
  void know_harbor(int s);
  void buy_charts(int s);              // port.cpp
// What you've seen of the local map: per submap, a flag per tile (1 seen,
// 2 seen with furniture on it - what turns up later stays unknown till seen)
  std::map<long long, std::vector<char> > tile_memory;
  std::map<int, std::string> survey;       // Snakeskin: what's built where, for the maps (survey.cpp; saved)
  Point survey_at;                         // the map's corner when all of it was last looked over
  void survey_league(int wx, int wy);
  void survey_ground();
  std::map<int, std::string> sighted;      // leagues you've seen part of: '1' for each square that's been in sight (saved)
  Tripoint sighted_from;                   // where you last looked from, how far, and when
  int sighted_range = -1, sighted_turn = 0;
  void look_round();
  std::map<int, unsigned int> survey_hash; // what each league was made from, to leave alone what hasn't changed
  std::map<int, int> survey_again;                     // leagues that changed out of sight: when to look at them next
  std::map<int, int> town_deaths;          // settlement -> its people killed this season (saved)
  std::map<int, std::pair<int, int> > fished;   // league -> a day, and the fish you took there that day (saved)
  bool has_rod();                          // fishing.cpp
  int  cast_lands(Tripoint from, Point dir, Tripoint &where);
  void go_fishing(Point dir = Point(0, 0));
  void finish_fishing();
  int  town_heads(int s);                  // how many of them are left
  void townsman_died(Entity* ent);
  void check_dead_towns();                 // a place that's lost nearly everyone has fallen
  void check_culls();                      // the dead someone else put down
  bool quest_accepted(int s, const Quest &q);
  bool swap_quest(int s, Entity* ent, int qi);
  bool remembers(Tripoint abs);
  int  memory_at(Tripoint abs);              // 0, 1, 2 (any level)
  int  known_below(Tripoint local);          // the nearest level under it you remember something solid on, or its own
  int  ambient_light();     // daylight, 1 underground
  bool dig_floods(Tripoint local);   // workshop.cpp: water would seep in
  void remember(Tripoint abs, bool furniture);
  bool player_sees(Tripoint local);          // in sight now (light, fog)
  bool wadeable(Tripoint local);             // shallow water you can stand in
  void hear_gunfire(Tripoint local);         // out of sight: only the sound
  int heard_shot_turn, heard_shot_dir;
  std::set<int> ruins_searched;
  Point last_goal_tile;
  void track_goals();
  int last_port;                     // for "you come alongside" messages
  void autosave();
  int autosave_day, autosave_port;   // when and where it last was (-1: just begun)
  int nav_target;                    // settlement marked on the chart, or -1
  struct Drifter { Tripoint pos; int kind, ship; };   // abs tile, Drift_kind, ship id
  std::vector<Drifter> drifters;     // floating things you haven't seen yet (not saved)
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
  std::map<Point, Adrift_crate, Pointcomp> adrift;   // abs tile -> your lost crate (saved)
  bool plant_picked(Tripoint abs);
  bool harvest_plant(Tripoint local);
  bool forage_spot(Tripoint local);          // plants.cpp: herbs to be had underfoot
  bool forage_herbs(Tripoint local);         // e standing on wildflowers, heather, brush...
  std::vector<std::pair<int, int> > story_marks;   // load: quest index -> chapter
  bool gang_friendly_at(Tripoint local);
  int  merchant_owner(Point here);
  bool spawn_merchant(int faction, bool close = false);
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
  int boat_way;                      // tiles she has made this turn
  int boat_way_prev;                 // tiles she made last turn (0 = lying still)
  int boat_progress;                 // hundredths of a tile toward her next one
  int steer_hx, steer_hy;            // where the wheel points her (0,0 unset)
  bool clear_islanders_ahead(int dx, int dy, int hx, int hy);
  bool berth_roomy(Tripoint deck, int hx, int hy);
  Point deck_uv;                     // the player's deck slot
  int max_throttle();
// Diesel (fuel.cpp)
  void burn_fuel();
  int fill_cans(int litres, bool pour);
  void use_diesel_can(Item it);
  void unpack_fuel();
  int diesel_price(int s);           // cents a litre
  std::string fuel_dock(int s, bool &good);
  int& ship_fuel(int id);
  int siphon_ship(int id, int most = 1000000, bool pour = true);
  std::string throttle_text();
  void carry_player();
  bool boat_try_move(int dx, int dy, int hx, int hy, bool events,
                     std::string *why);
  void drive_input(int dx, int dy);
  void walk_deck(int dx, int dy);
  void board_boat(Tripoint target);
  void toggle_helm();
  Tripoint gun_tile(const std::string &id);
  void boat_turn_start();
  void boat_advance(int spent, int turn_ap);
  bool boat_step();
  int footprint_reefs(Tripoint deck, int hx, int hy);
  void rough_water_tick(Point wt);
  int last_rough;
  Point last_sea_tile;               // for encounter rolls
  int sea_calm;                      // world tiles since the last encounter
  int storm_left, wind_dx, wind_dy;  // storm turns remaining; wind push
  int fog_left;                      // Snakeskin: fog bank turns remaining
  void rescue_castaway();
  void read_bottle(int want = -1);
// notes.cpp: messages in bottles and the chests they tell of
  std::vector<Sea_note> sea_notes;
  int  note_landmark(Point at, int not_this);
  bool make_cache_note(Sea_note &n, bool ruins);
  bool make_words_note(Sea_note &n);
  bool place_cache(Sea_note &n);
  void notes_tick();
  bool cache_ground(Tripoint t);
  bool dig_for_cache(Tripoint t);
  bool cache_dug(Tripoint t);
  void finish_dig_cache();
  void notes_screen();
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
