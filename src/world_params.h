#ifndef _WORLD_PARAMS_H_
#define _WORLD_PARAMS_H_

/* Snakeskin: the settings a world is made with (the sliders before worldgen).
 *
 * Each Worldmap carries its own World_params, saved at the top of its data.
 * Worldmap::make_current() puts them in force: WORLDMAP_SIZE, DAYS_IN_SEASON
 * and WORLD_RULES follow whichever world was made, loaded or picked last.  A
 * save from before there were settings loads with every one at its normal.
 */

#include <string>
#include <istream>

enum World_param {
  WP_SIZE,        // world tiles a side; a multiple of SECTOR_SIZE (15)
  WP_LAND,        // percent of the open sea that is island
  WP_HEAT,        // degrees C added everywhere
  WP_RAIN,        // added to rainfall (0..100)
  WP_YEARS,       // index into the years-since-the-Fall ranges
  WP_FACTIONS,    // index into the flotilla ranges
  WP_BANDITS,     // index into the bandit table
  WP_CALM,        // percent: how wide the danger rings lie
  WP_DEAD,        // percent: the dead off the mainland
  WP_TROUBLE,     // percent: sea encounters
  WP_SEASON,      // days in a season
  WP_LOOT,        // percent: things lying about in buildings and caves
  WP_ISLES,       // 0..4: how big the islands run
  WP_SHAPE,       // 0..3: scattered, in chains, a ring, in clusters
  WP_COAST,       // percent of the map's depth that is mainland
  WP_PEOPLES,     // bits (1 << Faction_type) of the peoples picked; 0: a random handful
  WP_MAX
};

struct World_param_def {
  const char* key;     // in saves and --set
  const char* name;    // on the screen
  int lo, hi, step, normal;
  const char* about;   // at the foot of the screen (no %: it goes through printf)
};
extern const World_param_def WORLD_PARAM_DEFS[WP_MAX];

struct World_params {
  int v[WP_MAX];
  int seed;            // -1: roll one when the world is made
  std::string seed_text;   // as typed or rolled: KRAKEN7 ("" in worlds from before: the number)
  int mix;             // bits of the peoples this world has besides settlers and bandits (saved)
  void pick_mix();     // the ones picked, or a handful the seed chooses
  World_params();
  int  operator[](int i) const { return v[i]; }
  void set(int which, int value);          // snapped to the slider's steps
  bool set(const std::string &key, int value);   // false: no such setting
  void set_seed(const std::string &text);  // letters and numbers, either case; "" to roll one
  void roll_seed();                        // a fresh code
  std::string seed_label() const;          // what to show, and to type in to get it again
  void randomize();                        // every slider anywhere; a fresh seed
  float isle_freq() const;                 // how fast the land's shape changes, against normal
  bool same_settings(const World_params &o) const;   // the seed aside

  int mean_temperature() const;            // the same everywhere; seasons and weather on top
  float scale() const;                     // side length against a normal world's
  float calm_scale() const;                // how far the calm goes with it: less, on a big one
  void years(int &lo, int &hi) const;      // since the Fall
  void flotillas(int &lo, int &hi) const;  // that flee in the year of the Fall
  int  gangs() const;                      // bandit gangs to start (and one more, half the time)
  float bandit_share() const;              // lairs, against a normal world's
  int  calm_leagues() const;               // calm water round your home, roughly
  std::string text(int which) const;       // "255 x 255", "4 to 27 C"

  std::string save_data() const;           // one line
  void load_data(std::istream &in);        // after its WORLD_SETTINGS tag
};

struct World_preset {
  const char* name;
  const char* about;
  World_params p;
};
const int NUM_WORLD_PRESETS = 20;
const int SEED_LETTERS = 16;      // the longest seed
World_preset world_preset(int i);

extern int WORLDMAP_SIZE;         // the current world's side
extern World_params WORLD_RULES;  // the current world's settings
extern World_params NEW_WORLD;    // what the settings screen starts from (--set, last used)
extern int FIXED_SEED;            // --seed: the first world made, and all its dice; -1 none
extern std::string FIXED_SEED_TEXT;   // as it was given

// The peoples a world may have or lack, in the order the settings screen shows them
struct World_people { int type; const char* name; };
extern const World_people WORLD_PEOPLES[];
extern const int NUM_WORLD_PEOPLES;

// Scrambles n: rand() starts out much alike from seeds that are close together
unsigned int stir(unsigned int n);

// How many of one thing to put down where a normal world has one (WP_LOOT)
int loot_copies();

#endif
