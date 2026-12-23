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
  World_params();
  int  operator[](int i) const { return v[i]; }
  void set(int which, int value);          // snapped to the slider's steps
  bool set(const std::string &key, int value);   // false: no such setting
  void randomize();                        // every slider anywhere; a fresh seed
  bool same_settings(const World_params &o) const;   // the seed aside

  float scale() const;                     // side length against a normal world's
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
const int NUM_WORLD_PRESETS = 5;
World_preset world_preset(int i);

extern int WORLDMAP_SIZE;         // the current world's side
extern World_params WORLD_RULES;  // the current world's settings
extern World_params NEW_WORLD;    // what the settings screen starts from (--set, last used)
extern int FIXED_SEED;            // --seed: the first world made, and all its dice; -1 none

// Scrambles n: rand() starts out much alike from seeds that are close together
unsigned int stir(unsigned int n);

// How many of one thing to put down where a normal world has one (WP_LOOT)
int loot_copies();

#endif
