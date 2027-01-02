#ifndef _SETTINGS_H_
#define _SETTINGS_H_

#include <string>

/* Snakeskin: the player's own settings, the same in every world.  Kept in
 * SAVE_DIR/settings.cfg (scripted runs: in their --save-dir if they have one,
 * else in their --out folder).  Load them only once SAVE_DIR is set.
 */

// What can stop a held key while you sail, wait aboard or swim
enum Alert_type
{
  ALERT_ENEMY_SHORE = 0,   // an enemy comes into sight on land
  ALERT_ENEMY_SEA,         // ...in the water or aboard a ship
  ALERT_WOUND,             // you're hurt
  ALERT_BOAT,              // a knock, a grounding, damage to your boat
  ALERT_SEA,               // storms, fog, things adrift, new waters
  ALERT_SHIP,              // ships hailing, chasing, shooting
  ALERT_WEATHER,           // rain, clearing skies
  ALERT_BODY,              // cold, wet, hungry, tired
  ALERT_MAX
};

// Everything else: each holds the number of the choice picked (settings.cpp)
enum Option_type
{
  OPT_LAPSE = 0,           // LAPSE_*
  OPT_SHOTS,               // SHOTS_*
  OPT_ASHORE,              // ask before stepping ashore
  OPT_AUTOSAVE,            // AUTOSAVE_*
  OPT_VIEW,                // how close the view is: an index into VIEW_SIZES
  OPT_CLOCK,               // 1: 24 hours
  OPT_TEMP,                // 1: Fahrenheit
  OPT_FALL,                // rain and snow: FALL_*
  OPT_FLASH,               // lightning lights up the screen
  OPT_MINIMAP,             // ashore: 0 close, 1 normal, 2 as wide as at sea
  OPT_CHART_ZOOM,          // an index into CHART_ZOOMS
  OPT_CHART_NAMES,
  OPT_CHART_WATERS,        // mark out the waters under the cursor
  OPT_MAX
};
enum { LAPSE_NORMAL = 0, LAPSE_SLOW, LAPSE_QUICK, LAPSE_OFF };
enum { SHOTS_NORMAL = 0, SHOTS_QUICK, SHOTS_OFF };
enum { AUTOSAVE_OFF = 0, AUTOSAVE_HARBOR, AUTOSAVE_DAY };
enum { FALL_FULL = 0, FALL_LIGHT, FALL_OFF };
const int VIEW_SIZE_N = 5, CHART_ZOOM_N = 4;
extern const int VIEW_SIZES[VIEW_SIZE_N];     // pixels a tile
extern const int CHART_ZOOMS[CHART_ZOOM_N];   // pixels a league

struct Settings
{
  bool stops[ALERT_MAX];
  int opt[OPT_MAX];
  Settings();
  void reset();
  void load();
  void save();
  void apply();            // what has to be told (the view's size)
};
extern Settings SETTINGS;

void settings_screen();
std::string temperature_text(float celsius);    // "14 C", or "57 F"

#endif
