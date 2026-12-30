#ifndef _SETTINGS_H_
#define _SETTINGS_H_

/* Snakeskin: the player's own settings, the same in every world.  Kept in
 * SAVE_DIR/settings.cfg (scripted runs: in their --out folder).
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

struct Settings
{
  bool stops[ALERT_MAX];
  Settings();
  void load();
  void save();
};
extern Settings SETTINGS;

void settings_screen();

#endif
