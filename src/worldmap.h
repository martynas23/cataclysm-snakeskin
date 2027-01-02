#ifndef _WORLDMAP_H_
#include <set>
#define _WORLDMAP_H_

#include "world_terrain.h"
#include "window.h"
#include "globals.h"
#include "worldmap.h"
#include "cuss.h"
#include "pathfind.h"
#include "monster_spawn.h"
#include "history.h"
#include "world_params.h"
#include <string>
#include <istream>

// WORLDMAP_SIZE, the side of the current world, is a variable: world_params.h
#define BONUS_SPACING   8

struct Worldmap_tile
{
  Worldmap_tile() : terrain(NULL) { }
  World_terrain *terrain;
  std::vector<Monster_spawn> monsters;

  glyph top_glyph();
  std::string get_name();
  bool has_flag(World_terrain_flag flag);

  void set_terrain(std::string name);

  std::string save_data();
  void load_data(std::istream& data);
};

class Worldmap;
/* Snakeskin: if set, generate() and the history simulation call this as they
 * go, so a UI can draw progress.  stage is a short description; year is the
 * calendar year during the history simulation, or 0 before it starts.
 */
typedef void (*Worldgen_progress)(Worldmap* world, std::string stage, int year);
extern Worldgen_progress WORLDGEN_PROGRESS;

std::string landmark_danger_word(int difficulty);  // quiet / dangerous / deadly

// Snakeskin: a square of T, read as g[x][y]
template <class T> struct World_grid
{
  std::vector<T> cells;
  int side;
  World_grid() : side(0) { }
  void reset(int n, const T &empty) { side = n; cells.assign(n * n, empty); }
  T* operator[](int x) { return &cells[x * side]; }
};

class Worldmap
{
public:
  Worldmap();
  ~Worldmap();

// Snakeskin: the settings this world was made with (world_params.h).
// make_current puts them in force everywhere - the map's side, the length of
// a season, loot, trouble at sea; making or loading a world does it for you,
// so it's only needed when two are held at once (the worlds screen).
  World_params params;
  void make_current();
  void seed_dice(int salt);    // the world's own dice: the same seed, the same world
  void free_dice();            // ... and back to chance

  std::string get_name();
  void set_name(std::string N);
  void randomize_name();

  void generate();
  void place_monsters();
  int place_wildlife();          // crabs, rabbits, dogs and wolves (returns tiles stocked)
  bool has_wildlife();           // any animal spawns pending (old worlds had none)
  void add_bonus(int x, int y, bool debug = false);
  void set_terrain(int x, int y, std::string terrain_name);

  void init_shop_picker();
  World_terrain* random_shop();

  Point get_point(int posx, int posy);
  std::vector<Point> find_terrain(std::string name,
                                  Point origin = Point(-1, -1), int range = -1);
  void draw_minimap(cuss::element *drawing, int cornerx, int cornery);
  Worldmap_tile* get_tile(int x, int y, bool warn = false);
  Worldmap_tile* get_tile(Point p, bool warn = false);
  glyph get_glyph(int x, int y);
  std::string get_name(int x, int y);
  std::vector<Monster_spawn>* get_spawns(int x, int y);
  bool has_flag(World_terrain_flag flag, int x, int y);

  Generic_map get_generic_map();  // For road drawing and long-travel

// Snakeskin: physical-world layers filled in by generate().
  int  get_altitude   (int x, int y); // relative to sea level; <= 0 is sea
// Snakeskin: sea joined to the world's edge - not a pocket of sea water shut
// inside an island (a harbor there would be a lake)
  bool open_sea       (int x, int y);
// Snakeskin: a river tile you can sail up from the open sea (joined to it
// through river tiles); navigable = open sea or such a river
  bool sea_river      (int x, int y);
  int  river_depth    (int x, int y);  // river tiles up from the mouth (1 = the mouth), 0 none
  bool navigable      (int x, int y);
  int  get_temperature(int x, int y); // mean temperature, degrees C: the same everywhere
  int  chart_turn;                    // the chart shows the weather at this turn (-1: no weather)
  bool chart_radio, chart_sky;        // you have a weather radio; the weather is switched on (w)
  int  get_rainfall   (int x, int y); // 0 (desert) .. 100 (rainforest)
  int  get_danger     (int x, int y); // 0 (home waters) .. 100 (mainland)
  int  get_island_id  (int x, int y); // -1 for sea
  int  get_mainland_id();
  int  get_mainland_side(); // 0 = north, 1 = east, 2 = south, 3 = west
  std::vector<int> get_island_ids();
  std::vector<Point> get_island_points(int id);

  History history;   // Snakeskin: the simulated decades since the Fall
// Snakeskin: sea chart overlays, set by the game before get_point()
  Point chart_boat;               // world tile of the player's boat
  std::vector<Point> chart_fleet; // Snakeskin: boats of yours left moored somewhere
  std::vector<short> chart_waters; // whose waters each tile is, while the chart's open
  Point chart_heading;            // her heading (0,0 ashore)
  int chart_target;               // settlement marked as the destination
  std::vector<int> chart_cargo;   // settlements cargo is bound for
// Snakeskin: a job board preview - the job's harbor is marked and Enter
// takes the job (chart_accepted) instead of marking a harbor
  std::string chart_job;          // "" = not a preview; else what's offered
  bool chart_accepted;
// Snakeskin: what the player has charted (NULL = everything), a Chart_mark per
// tile.  Uncharted
// tiles draw blank; known harbors show even in uncharted water.
  std::vector<char>* chart_known;
  std::set<int>* chart_harbors;
  std::set<int>* chart_factions;       // the peoples you've come across
  bool faction_known(int f);           // one of them, or you know a harbor of theirs
  bool charted(int x, int y);          // seen, or known by its outline
  bool is_shore(int x, int y);
  bool seen(int x, int y);             // seen with your own eyes (CHART_SEEN)
  std::map<int, std::string>* chart_survey;      // what's built there (survey.cpp), or NULL
  const std::string* surveyed(int x, int y);     // that league's, or NULL
  std::map<int, std::string>* chart_sighted;     // leagues seen only in part (Game::sighted), or NULL
  const std::string* sighted(int x, int y);      // that league's squares, or NULL: all of it, or none
  int footprint_settlement(int x, int y);  // settlement whose village it is, or -1
// Snakeskin: how many islanders a living settlement shows - about one for
// every 18 of its people (a lair: 15), 4 at least, 60 (30) at most - and
// the share of them on one of its world tiles (its harbor and village tiles)
  std::vector<Point> settlement_tiles(int s);
  int  people_total(int s);
  int  people_target(int s, Point tile);
// Snakeskin: abandoned places worth exploring (landmarks.cpp)
  struct Landmark {
    int kind, difficulty, island;      // difficulty 1 quiet .. 3 deadly
    Point pos;                         // the main building's world tile
    std::vector<Point> tiles;
    std::vector<World_terrain*> original;   // ground under it (not saved)
  };
  std::vector<Landmark> landmarks;
  int landmark_at(int x, int y);           // index, or -1
  std::string landmark_name(int i);        // "ranger outpost"
  void place_landmarks();
  void landmark_monsters();
  glyph chart_glyph(int x, int y);
  void advance_history(int years);  // run history on, then redo danger/monsters
// Where the player starts: the danger rings (calm home waters out to the storm
// belt) centre on this island.  set_start rebuilds everything that follows
// from danger; preview_start only redoes danger and rough water (for the
// start picker's map).
  int start_island, start_settlement;
  void set_start(int settlement);
  void preview_start(int settlement);
// Snakeskin: a new character in a world someone has already lived in (an old
// voyage's): only the rings move to the new start - nothing is re-placed
  void settle_start(int settlement);
// The world's own name, apart from the save's ("Cantoral (Joss Hale)" is a
// save in Cantoral).  Saved (overrides, WORLD); empty for a world's first
// game, whose save is named after the world.  Caves are seeded from it.
  std::string title;
  std::string world_title();   // for the player: title, or the name, less a " 2"
  std::string seed_name();     // title, or the name

  Point random_tile_with_terrain(std::string name,       int island = -1);
  Point random_tile_with_terrain(World_terrain* terrain, int island = -1);

  bool save_to_name();
  std::string save_data();
  bool load_from_file(std::string filename);
  bool load_data(std::istream& data);

private:
  void draw_island(std::vector<std::vector<int> > &altitude,
                   Point center, int height, int edge_dist, int id);
// Snakeskin generation stages, see worldmap_generate.cpp
  void generate_landforms(Point &home);
  bool find_islands(Point home, bool strict);
  void generate_climate();
  void generate_hydrology(std::vector<bool> &river, std::vector<bool> &lake);
  void assign_biomes(const std::vector<bool> &river,
                     const std::vector<bool> &lake);
  void place_cities();
  void compute_danger();
public:
  void apply_history(bool adjust_danger = true);
// After a change to history during play: restamp harbors, villages, camps
// and ruins (danger untouched) and respawn people where things changed.
// Returns the world tiles whose local maps should be rebuilt.
  std::vector<Point> history_changed(const std::vector<int> &settlements);
  void clear_island_dead(int island);   // a cleansed island: no zombies spawn
private:
  std::map<int, World_terrain*> port_original; // tile idx -> terrain under a port
  std::vector<char> open_sea_mask;              // open_sea(), worked out when first asked
  std::vector<char> sea_river_mask;             // sea_river(), likewise
  std::map<int, int> footprint;  // tile idx -> settlement whose village/camp/ruins it is
  void place_people();           // islanders, bandits and the dead in footprints
  void island_threats();         // settled islands: quiet to half overrun
  void separate_mainland(Point home);  // a channel between islands and the mainland,
                                       // and between islands (wider for big ones)
public:
// Snakeskin: how rough the sea is here - 0 calm, 1 heavy seas, 2 the storm
// belt.  Bigger and better-armoured boats can take more (seaworthiness).
  int roughness(int x, int y);
  std::vector<char> rough;
  void compute_roughness();
private:
public:
// Snakeskin save/load of what apply_history() did to the map
  void save_overrides(std::ostream& out);
  bool load_overrides(std::istream& in);
private:
  int  idx(int x, int y) { return x * WORLDMAP_SIZE + y; }
  void add_point_to_island(Point p, int id);

  void reset_layers();         // empty layers of params' size, and make_current
  int  the_dead(int n);        // n zombies off the mainland, by WP_DEAD

  World_grid<Worldmap_tile> tiles;
  World_grid<Biome*>        biomes;

  Worldmap_tile tile_oob;

  std::map< int, std::vector<Point> > islands;

// Snakeskin layers; vectors (heap) because Worldmap sometimes lives on the
// stack.  Indexed with idx(x, y).
  std::vector<int> altitude, temperature, rainfall, danger, island_id;
  int mainland_id, mainland_side;
// shops and shop_count are ONLY used in generation
  std::vector<World_terrain*> shops;
  std::map<World_terrain*,int> shop_count;

  std::string name;
};

#endif
