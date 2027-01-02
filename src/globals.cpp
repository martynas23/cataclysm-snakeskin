#include "field.h"
#include "globals.h"
#include "datapool.h"
#include "files.h"
#include "custom.h"
#include <sstream>
#include "game.h"
#include "map.h"

int TESTING_MODE;

Game                        GAME;
Data_pool<Terrain>          TERRAIN;
Data_pool<World_terrain>    WORLD_TERRAIN;
Data_pool<Item_type>        ITEM_TYPES;
Data_pool<Item_group>       ITEM_GROUPS;
Data_pool<Monster_genus>    MONSTER_GENERA;
Data_pool<Monster_type>     MONSTER_TYPES;
Data_pool<Biome>            BIOMES;
Data_pool<Field_type>       FIELDS;
Data_pool<Furniture_type>   FURNITURE_TYPES;
Data_pool<Profession>       PROFESSIONS;
Submap_pool                 SUBMAP_POOL;
Mapgen_spec_pool            MAPGEN_SPECS;
Keybinding_pool             KEYBINDINGS;
Data_pool<Mission_template> MISSIONS;

// Snakeskin: a file of ours with data/custom's laid over it: a block there takes the place of ours of the
// same name, the others come after, each under its own number
template <class T>
static void load_over(Data_pool<T> &pool, const std::string &file)
{
  std::vector<Data_block> ours = data_blocks(DATA_DIR + "/" + file),
                          made = data_blocks(DATA_DIR + "/custom/" + file);
  if (ours.empty()) debugmsg("Nothing in '%s'", file.c_str());
  for (int i = 0; i < ours.size(); i++) {
    const Data_block* b = &ours[i];
    for (int k = 0; k < made.size(); k++) {
      if (made[k].name == ours[i].name) b = &made[k];
    }
    std::istringstream in(b->text);
    pool.load_element(in, file);
  }
  for (int k = 0; k < made.size(); k++) {
    if (pool.lookup_name(made[k].name)) continue;
    std::istringstream in(made[k].text);
    pool.number_next(CUSTOM_ID + made[k].id);
    pool.load_element(in, "custom/" + file);
  }
}

void load_global_data()
{
  TERRAIN.load_from         (DATA_DIR + "/terrain.dat"        );
  load_over(WORLD_TERRAIN,  "world_terrain.dat");
  FIELDS.load_from          (DATA_DIR + "/fields.dat"         );
  ITEM_TYPES.load_from      (DATA_DIR + "/items.dat"          );
  ITEM_GROUPS.load_from     (DATA_DIR + "/item_groups.dat"    );
  FURNITURE_TYPES.load_from (DATA_DIR + "/furniture.dat"      );
  load_over(MONSTER_GENERA, "monster_genera.dat");
  load_over(MONSTER_TYPES,  "monsters.dat");
  BIOMES.load_from          (DATA_DIR + "/biomes.dat"         );
  PROFESSIONS.load_from     (DATA_DIR + "/professions.dat"    );
  KEYBINDINGS.load_from     (DATA_DIR + "/keybindings.txt"    );
  //MISSIONS.load_from        (DATA_DIR + "/missions.dat"       );

  init_missions();

  load_mapgen_specs();
  load_places();             // Snakeskin: what lives where, what towns are built of (custom.cpp)
}

// Snakeskin: personal goals that fit sailing and trading (they're how you
// earn experience).  The old Cataclysm II ones - eat this, read that - are gone.
void add_goal(Mission_type type, std::string target, int c_min, int c_max,
              int xp_min, int xp_max, int xp_bonus)
{
  Mission_template* temp = new Mission_template;
  temp->type = type;
  temp->target_name = target;
  temp->count_min = c_min;
  temp->count_max = c_max;
  temp->xp_min = xp_min;
  temp->xp_max = xp_max;
  temp->count_xp_bonus = xp_bonus;
  temp->time_min = 24;
  temp->time_max = 72;
  MISSIONS.add_element(temp);
}

void init_missions()
{
  add_goal(MISSION_DELIVER, "contract", 1,  2, 50, 70, 40);
  add_goal(MISSION_TRADE,   "crate",    2,  5, 25, 35, 10);
  add_goal(MISSION_KILL,    "drowned",  2,  5, 20, 30, 10);
  add_goal(MISSION_KILL,    "zombie",   3,  8, 20, 30,  8);
  add_goal(MISSION_KILL,    "bandit",   1,  3, 40, 60, 30);
  add_goal(MISSION_KILL,    "crab",     1,  3, 15, 25, 10);
  add_goal(MISSION_VISIT,   "harbor",   1,  2, 40, 60, 30);
  add_goal(MISSION_SAIL,    "league",  10, 30, 20, 20,  2);
  add_goal(MISSION_SALVAGE, "flotsam",  1,  2, 25, 35, 20);
  add_goal(MISSION_EXPLORE, "ruins",    1,  1, 60, 80,  0);
  add_goal(MISSION_OUTFIT,  "boat",     1,  1, 40, 60,  0);
  add_goal(MISSION_TALK,    "islander", 2,  4, 15, 20,  5);
}

void load_mapgen_specs()
{
// Snakeskin: layouts made in the editor go over ours of the same name, or after them all
  std::vector<Data_block> made = data_blocks(DATA_DIR + "/custom/layouts.map");
  std::vector<std::string> mapgen_files = files_in("data/mapgen", "map");
  for (int i = 0; i < mapgen_files.size(); i++) {
    std::string filename = "data/mapgen/" + mapgen_files[i];
    if (!filename.empty() && filename.find("/.") == std::string::npos) {
      std::vector<Data_block> ours = data_blocks(filename);
      for (int b = 0; b < ours.size(); b++) {
        bool over = false;
        for (int k = 0; !over && k < made.size(); k++) over = made[k].name == ours[b].name;
        if (over) continue;
        std::istringstream in(ours[b].text);
        MAPGEN_SPECS.load_element(in);
      }
    }
  }
  for (int k = 0; k < made.size(); k++) {
    std::istringstream in(made[k].text);
    MAPGEN_SPECS.load_element(in);
  }

// Now confirm we have a mapgen_spec for every WORLD_TERRAIN
  for (std::list<World_terrain*>::iterator it = WORLD_TERRAIN.instances.begin();
       it != WORLD_TERRAIN.instances.end();
       it++) {
    if (MAPGEN_SPECS.lookup_terrain_ptr( (*it) ).empty()) {
      debugmsg("No mapgen specs for %s!", (*it)->name.c_str());
    }
  }
}

bool prep_directories()
{
  std::vector<std::string> requirements;
// Add any required directories here.
  requirements.push_back( SAVE_DIR );
  requirements.push_back( SAVE_DIR + "/worlds" );

  for (int i = 0; i < requirements.size(); i++) {
    if (!directory_exists( requirements[i] )) {
      if (!create_directory( requirements[i] )) {
        debugmsg("Couldn't create %s.", requirements[i].c_str());
        return false;
      }
    }
  }
  return true;
}
