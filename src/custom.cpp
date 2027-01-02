#include "custom.h"
#include "globals.h"
#include "biome.h"
#include "files.h"
#include "stringfunc.h"
#include "window.h"
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

/* data/custom/ (all written by tools/world_data.py, never by hand):
 *   world_terrain.dat, monster_genera.dat, monsters.dat, layouts.map   the game's own formats; a block with
 *     the name of one of ours takes its place (globals.cpp, load_over), the others come after them
 *   places.dat      like data/places.dat, below
 *   tiles_map.txt   like data/tiles_map.txt
 *   world.json      what the editor pushed, all of it: what the files above were made from
 *
 * places.dat:
 *   nature: beach                       a world terrain
 *     animals: 1 in 3, 1-3 crabs        a family; "(not home)" at the end
 *     bonuses: w:60 cabin / w:30 pond   for the biome of that terrain: replaces what biomes.dat says
 *     road_bonuses: none
 *   done
 *   town: traders
 *     houses: 4-7
 *     building: 4 store
 *   done
 *   ruin: fishing hamlet
 *     difficulty: 1
 *     tiles: house / house / campsite
 *   done
 */

namespace {

std::map<std::string, std::vector<Animal_rule> > ANIMALS;
std::map<std::string, Town_rule> TOWNS;
std::vector<Ruin_rule> RUINS;

bool starts(const std::string &s, const char* with)
{
  return no_caps(s.substr(0, std::string(with).size())) == with;
}

std::string after_colon(const std::string &line)
{
  return trim(line.substr(line.find(':') + 1));
}

// The biome that's mostly this terrain: "field" is the grassland's
Biome* biome_of(const std::string &terrain)
{
  Biome* b = BIOMES.lookup_name(terrain);
  if (b || terrain != "field") return b;
  return BIOMES.lookup_name("grassland");
}

void set_bonuses(Variable_world_terrain &v, const std::string &line, const std::string &name)
{
  v = Variable_world_terrain();
  if (line == "none") return;
  std::istringstream in(line);
  v.load_data(in, name);
}

void nature_line(const std::string &name, const std::string &line)
{
  if (starts(line, "animals:")) {
    std::string s = after_colon(line);
    Animal_rule r;
    r.not_home = false;
    size_t home = s.find(" (not home)");
    if (home != std::string::npos) { r.not_home = true; s.erase(home); }
    int at = 0;
    if (sscanf(s.c_str(), "1 in %d, %d-%d %n", &r.one_in, &r.lo, &r.hi, &at) < 3 || at == 0 ||
        r.one_in < 1 || r.lo < 1 || r.hi < r.lo) {
      debugmsg("Bad animals '%s' (%s)", line.c_str(), name.c_str());
      return;
    }
    r.family = trim(s.substr(at));
    ANIMALS[name].push_back(r);
    return;
  }
  Biome* b = biome_of(name);
  bool road = starts(line, "road_bonuses:");
  if (!b || !(road || starts(line, "bonuses:"))) {
    debugmsg("Bad nature '%s' (%s)", line.c_str(), name.c_str());
    return;
  }
  set_bonuses(road ? b->road_bonuses : b->bonuses, after_colon(line), name);
}

void town_line(const std::string &name, const std::string &line)
{
  Town_rule &t = TOWNS[name];
  std::string s = after_colon(line);
  if (starts(line, "houses:") && sscanf(s.c_str(), "%d-%d", &t.houses_lo, &t.houses_hi) == 2) return;
  int weight = 0, at = 0;
  if (starts(line, "building:") && sscanf(s.c_str(), "%d %n", &weight, &at) >= 1 && at > 0) {
    t.buildings.push_back(std::make_pair(trim(s.substr(at)), weight));
    return;
  }
  debugmsg("Bad town '%s' (%s)", line.c_str(), name.c_str());
}

void ruin_line(Ruin_rule &r, const std::string &line)
{
  if (starts(line, "difficulty:")) r.difficulty = atoi(after_colon(line).c_str());
  else if (starts(line, "retired")) r.retired = true;
  else if (starts(line, "tiles:")) {
    std::string s = after_colon(line);
    for (size_t at = 0; at <= s.size(); ) {
      size_t end = s.find(" / ", at);
      if (end == std::string::npos) end = s.size();
      std::string t = trim(s.substr(at, end - at));
      if (WORLD_TERRAIN.lookup_name(t)) r.tiles.push_back(t);
      else debugmsg("Unknown world terrain '%s' (%s)", t.c_str(), r.name.c_str());
      at = end + 3;
    }
  } else debugmsg("Bad ruin '%s' (%s)", line.c_str(), r.name.c_str());
}

// Each block replaces the one of the same kind and name that was there
void load_places_from(const std::string &filename)
{
  std::ifstream in(filename.c_str());
  std::string line, kind, name;
  Ruin_rule ruin;
  while (std::getline(in, line)) {
    line = trim(line);
    if (starts(line, "# id ")) { ruin.id = CUSTOM_ID + atoi(line.substr(5).c_str()); continue; }
    if (line.empty() || line[0] == '#') continue;
    if (kind.empty()) {
      kind = no_caps(line.substr(0, line.find(':')));
      name = after_colon(line);
      if (kind == "nature") ANIMALS.erase(name);
      else if (kind == "town") TOWNS[name] = Town_rule();
      else if (kind == "ruin") {
        ruin = Ruin_rule();
        ruin.id = -1;
        ruin.name = name;
        ruin.difficulty = 1;
        ruin.retired = false;
      } else debugmsg("Unknown kind of place '%s'", kind.c_str());
    } else if (no_caps(line) == "done") {
      if (kind == "ruin") {
        int old = -1;
        for (int i = 0; i < (int)RUINS.size(); i++) {
          if (RUINS[i].name == name) old = i;
        }
        if (old >= 0) { ruin.id = RUINS[old].id; RUINS[old] = ruin; }
        else {
          if (ruin.id < 0) ruin.id = RUINS.size();
          RUINS.push_back(ruin);
        }
      }
      kind = "";
    } else if (kind == "nature") nature_line(name, line);
    else if (kind == "town") town_line(name, line);
    else if (kind == "ruin") ruin_line(ruin, line);
  }
}

} // namespace

std::vector<Data_block> data_blocks(const std::string &filename)
{
  std::vector<Data_block> ret;
  std::ifstream in(filename.c_str());
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
    if (starts(line, "name:")) {
      Data_block b;
      b.name = no_caps(after_colon(line));
      b.id = -1;
      ret.push_back(b);
    }
    if (ret.empty()) continue;             // what comes before the first is comments
    if (starts(line, "# id ")) ret.back().id = atoi(line.substr(5).c_str());
    ret.back().text += line + "\n";
  }
  return ret;
}

void load_places()
{
  load_places_from(DATA_DIR + "/places.dat");
  load_places_from(DATA_DIR + "/custom/places.dat");
}

const std::vector<Animal_rule>* animals_of(const std::string &world_terrain)
{
  std::map<std::string, std::vector<Animal_rule> >::iterator it = ANIMALS.find(world_terrain);
  return it == ANIMALS.end() ? NULL : &it->second;
}

const Town_rule* town_rule(const std::string &faction_kind)
{
  std::map<std::string, Town_rule>::iterator it = TOWNS.find(faction_kind);
  return it == TOWNS.end() ? NULL : &it->second;
}

const std::vector<Ruin_rule>& ruin_rules()
{
  return RUINS;
}

const Ruin_rule* ruin_rule(int id)
{
  for (int i = 0; i < (int)RUINS.size(); i++) {
    if (RUINS[i].id == id) return &RUINS[i];
  }
  return NULL;
}
