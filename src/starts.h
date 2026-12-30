#ifndef _STARTS_H_
#define _STARTS_H_

#include "looks.h"
#include "color.h"
#include "skill.h"
#include <string>

class Worldmap;

/* Choosing where you start (starts.cpp).  Any living settlement will do; its
 * faction kind sets your kit, money, skills and who likes you, and the
 * settlement's surroundings add to how hard the start is.
 */

// Difficulty score of starting at settlement s: the faction kind's base plus
// what's around it.  why gets a short list of the reasons ("bandit lairs
// near, close to the mainland").
int start_difficulty(Worldmap* world, int s, std::string* why = NULL);
std::string difficulty_word(int score);   // Easy .. Brutal
nc_color difficulty_color(int score);
std::string start_blurb(int faction_type); // one line about that kind of start
                                           // (-1: a castaway)
// A ruin you can be cast away at: on a wooded island with a beach and nobody
// living on it, not the mainland, the one ruin chosen per island, and a living
// harbor within 45 leagues to make for
bool castaway_site(Worldmap* world, int s);

// What you did for your faction.  Sets your stats, skills and kit in place of
// the old stats / traits / profession screens.
struct Start_role
{
  const char* name;
  const char* line;           // one line, shown on the role screen
  int str, dex, per, intl;
  Skill_type skill[4];        // SKILL_NULL ends the list
  int level[4];
  const char* items[6];       // NULL ends the list; "3 bandages" = three
  int cash;                   // added to the faction's starting money
};
const Start_role* start_roles(int faction_type, int &count);   // -1: castaways

// The choice made on the start screens (worldgen_ui.cpp, start_picker)
struct Start_choice
{
  int settlement;
  int role;
  std::string name;
  bool male;
  Looks looks;                // hair, beard, eyes, skin (looks.cpp)
  int season;                 // Season you start in: summer easiest, winter hardest
  Start_choice() : settlement(-1), role(0), male(true), season(0) { }
};
extern Start_choice START_CHOICE;

#endif
