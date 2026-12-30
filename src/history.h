#ifndef _HISTORY_H_
#define _HISTORY_H_

/* Snakeskin world history (Dwarf Fortress-style, layer 2).
 *
 * After the physical world is generated, History::simulate() runs the decades
 * since the Fall year by year: survivor flotillas flee the mainland and found
 * settlements on islands, settlements grow, starve, wall themselves in, found
 * colonies and get overrun; factions form, split, ally, go to war and raid
 * each other; bandits prey on everyone; leaders rise and die.  Every event is
 * logged.  The end state decides who holds which island, which islands are
 * ruins, and feeds back into the world's danger map.
 */

#include "geometry.h"
#include "glyph.h"
#include <string>
#include <vector>
#include <map>
#include <set>
#include <istream>
#include <ostream>

class Worldmap;

enum Faction_type
{
  FACTION_SETTLERS = 0, // fishing families, co-ops: grow well, fight badly
  FACTION_MILITARY,     // remnants of the coast guard / army: strong, proud
  FACTION_FAITH,        // congregations and cults: cohesive, zealous
  FACTION_TRADERS,      // yacht clubs, shipping firms, salvagers: rich
  FACTION_BANDITS,      // raiders with stolen rifles: live off everyone else
  FACTION_NOMADS,       // sea folk on rafts and hulks: never stay anywhere long
  FACTION_MEDICS,       // clinics and hospital ships: patch anyone up, for a price
  FACTION_MACHINISTS,   // shipwrights' fitters and mill hands: engines nobody else can build
  FACTION_MAX
};

std::string faction_type_name(Faction_type type);

enum Settlement_state
{
  SETTLEMENT_ALIVE = 0,
  SETTLEMENT_OVERRUN,   // the dead took it
  SETTLEMENT_RAZED,     // burned by raiders
  SETTLEMENT_ABANDONED  // everyone left or starved
};

enum Island_state
{
  ISLAND_WILD = 0,      // never settled
  ISLAND_SETTLED,       // a living settlement
  ISLAND_LAIR,          // a living bandit lair
  ISLAND_RUINS,         // settled once; its settlement is gone
  ISLAND_MAINLAND
};

struct Hist_figure
{
  int id;
  std::string name;
  std::string title;   // "Commander", "Mother", ...
  int faction;
  int born;            // year
  int died;            // year, or -1 if alive
  std::string fate;    // how they died, if they did

  std::string full_name() const { return title + " " + name; }
};

struct Hist_faction
{
  int id;
  std::string name;
  Faction_type type;
  nc_color color;      // text colour (the terminal's 16)
  unsigned int rgb;    // Snakeskin: map colour, 0xRRGGBB, distinct per faction
  int founded;
  int ended;           // year, or -1 if it still exists
  int leader;          // figure id, -1 if none
  int parent;          // faction it split from, -1 if none
  int wealth;
  std::vector<int> relations;  // -100 .. 100, indexed by faction id
  std::vector<int> war_since;  // year war began, or -1; indexed by faction id
  std::vector<bool> allied;
};

struct Hist_settlement
{
  int id;
  std::string name;
  int island;
  Point pos;           // world tile
  int faction;
  int founded;
  int population;
  int defense;         // 0 .. 70, walls and watchtowers (percent)
  Settlement_state state;
  int ended;           // year it fell / was abandoned, or -1
  bool starving;
};

struct Hist_island
{
  int id;
  std::string name;
  int size;
  Point center;
  int danger;          // average danger, 0..100
  int capacity;        // how many people it can feed
  int settlement;      // current living settlement, or -1
  int second;          // a big island's second living settlement, or -1
  int last_settlement; // most recent settlement ever, or -1
};

struct Hist_event
{
  int year;
  std::string text;
};

class History
{
public:
  History();

  void clear();
  void simulate(Worldmap* world);
  void advance(Worldmap* world, int years);  // continue for more years

// Results
  int fall_year;       // calendar year of the Fall
  int present_year;    // the year the game starts
  std::string mainland_city;

  std::vector<Hist_figure>     figures;
  std::vector<Hist_faction>    factions;
  std::vector<Hist_settlement> settlements;
  std::vector<Hist_island>     islands;   // indexed by Worldmap island id
  std::vector<Hist_event>      events;

  Island_state island_state(int island_id);
// Snakeskin: big islands can hold two settlements
  int  settlement_near(int island_id, Point p);   // nearest living one, or -1
  bool resettled(int s);       // a living settlement now stands on this ruin
  int  reach_of(int s);        // leagues of sea round a harbor its people hold
  int  waters_of(Point p);     // the faction whose waters these are, or -1
  void link_islands();         // rebuild `second` from the settlement list
  Hist_island* get_island(int island_id);
// Snakeskin: how bad the dead are outside a settlement's walls - 0 quiet,
// 1 troubled, 2 half overrun.  Fixed per island (from its danger and name).
  int island_threat(int island_id);
// Overlay for the world map: true (and sets sym) if a settlement marker is here
  bool marker_at(int x, int y, glyph &sym);

  std::string chronicle();   // the full history as readable text
  std::string random_person_name(bool male);   // for the player, at the start
  std::string bandit_name(bool male);          // one of a gang (bandit_names.cpp)
  std::string bandit_surname();
  std::string random_first_name(bool male);
// Changes during play (story finales).  Each logs its event in the present.
  int  colonize(int faction, int island, int population, std::string text);
  void fall(int s, Settlement_state how, std::string text);
  void change_hands(int s, int faction, std::string text);
  std::set<int> cleansed;    // islands swept clean of the dead (threat 0)
  int threat_relief;         // taken off every island's threat
  void clear_story_marks() { cleansed.clear(); threat_relief = 0; }
// Snakeskin: history goes on during play, one season at a time (game.cpp,
// Game::world_turn).  Each settlement, faction, rivalry and person gets its
// year's turn with a 1 in 4 chance, so a year of seasons is about a year of
// worldgen.  `keep` (your home settlement) never falls, moves or changes
// hands.  Fills `changed` with every settlement founded, fallen or taken.
  void live_season(int year_now, int keep, std::vector<int> &changed);
// Also spared during play: your story's target settlements and islands
// (they stay as the chapter needs them until the finale)
  std::set<int> keep_set, keep_isl;
  std::vector<int> living_settlements(int faction) { return faction_settlements(faction); }

// Save/load (see savegame.cpp for the string encoding)
  void save_data(std::ostream& out);
  bool load_data(std::istream& in, Worldmap* w);
  void rebuild_markers();

private:
  Worldmap* world;
  int year;                  // years since the Fall during simulate()
  bool live;                 // a season of play (live_season), not worldgen
  int keep;                  // live: the settlement that never falls
  bool kept(int s) { return s == keep || (live && keep_set.count(s)); }
  std::set<int> touched;     // live: settlements founded, fallen or taken
  bool skip_live();          // live: this one sits the season out (3 in 4)
  std::map<int, int> marker; // world tile index -> settlement id

  void run_year();
  void age_figures();             // everyone grows old and dies sooner or later
  void settle_ages();             // loaded worlds: nobody older than a century
  void setup_islands();
  void the_fall();
  void arrivals();
  void tend_settlements();
  void faction_affairs();
  void diplomacy();
  void raid(int attacker, int defender);
  void bury_dead_factions();
  bool bandits_alive();
  int  bandit_gangs();                // living bandit factions
  int  bandit_lairs();                // living bandit settlements
  void spawn_bandits();
  Faction_type civil_type(bool first = false);   // one of this world's peoples; first: one that
                                                 // hasn't set sail yet, if there is one
  void finish();

  int  new_faction(Faction_type type, int parent, std::string place);
  void pick_colors(int faction);   // map colour (rgb) and text colour
  int  new_figure(int faction, int age);
  int  found_settlement(int faction, int island, int population, int founder);
  void settlement_falls(int s, Settlement_state how, std::string text);
  void kill_figure(int f, std::string fate);
  void ensure_leader(int faction);
  int  pick_island(int faction, Point from, int range, bool reclaim);

  int  faction_population(int faction);
  std::vector<int> faction_settlements(int faction);
  int  island_distance(int a, int b);
  std::string island_ref(int island);  // "Tern Island"
  std::string year_str();
  void log(std::string text);
  bool name_taken(std::string name);

  std::string place_name();
  std::string island_name();
  std::string person_name(int faction);
  std::string city_name();
  std::string faction_name(Faction_type type, std::string place);
  std::string title_for(Faction_type type);
};

#endif
