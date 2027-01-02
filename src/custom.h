#ifndef _CUSTOM_H_
#define _CUSTOM_H_

#include <string>
#include <utility>
#include <vector>

/* Snakeskin: mobs, buildings and places made in the editor on 629fm.com/admin/world.  GitHub puts the
 * pushed ones in data/custom (tools/get_world.py, .github/workflows/tiles.yml) and makes a build; the
 * game itself never goes online.  See custom.cpp.
 *
 * Saves keep places, families and abandoned places by number, so what's made there has a number of its own,
 * out of the way of the game's: whatever either side adds, old saves still mean the same things.
 */
const int CUSTOM_ID = 10000;

// "name: ..." up to the next one, as it stands in the file.  id: the "# id 12" in it, -1 without
struct Data_block
{
  std::string name, text;
  int id;
};
std::vector<Data_block> data_blocks(const std::string &filename);      // none if there's no such file

// What turns up where: data/places.dat, and data/custom/places.dat over it
struct Animal_rule                // the first of a place's that comes up is the one that lives there
{
  std::string family;
  int one_in, lo, hi;
  bool not_home;                  // never on the island you start on
};
struct Town_rule
{
  int houses_lo, houses_hi;
  std::vector<std::pair<std::string, int> > buildings;   // how often: port_gen.cpp's kinds, or a town house's name
};
struct Ruin_rule
{
  int id;
  std::string name;
  int difficulty;                 // 1 quiet, 2 dangerous, 3 deadly
  bool retired;                   // in old worlds only
  std::vector<std::string> tiles; // world terrain names, first is the main building
};

void load_places();
const std::vector<Animal_rule>* animals_of(const std::string &world_terrain);      // NULL: none
const Town_rule* town_rule(const std::string &faction_kind);
const std::vector<Ruin_rule>& ruin_rules();
const Ruin_rule* ruin_rule(int id);

// tiles_map.txt lines for what's in data/custom, and pictures drawn for just one mob ("own: crab = m_12")
const char* const CUSTOM_TILES = "custom/tiles_map.txt";

#endif
