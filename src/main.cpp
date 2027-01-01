#include "globals.h"
#include "window.h"
#include "rng.h"
#include "game.h"
#include "settings.h"
#include "files.h"
#include "worldmap.h"
#include "starts.h"
#include "crashlog.h"
#include <ctime>
#include <stdio.h>  // Output errors on bad command line options
#include <getopt.h>
#include <unistd.h> // Required for getopt??
#include <string>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <new>      // placement new: a fresh Game after a run ends

//#include "stringfunc.h"

const char* VERSION = "Snakeskin 0.1";

bool parse_options(int argc, char* argv[]);
void print_cli_help(std::string program_name);
void print_version();

bool prep_folders();
static int DUMP_WORLD = 0;
static void dump_world();
static std::string LOAD_SAVE;
static int QUICK_NEW = 0;
void game_script_report();   // testmode.cpp
void game_script_command(const std::string &cmd, const std::string &arg);

int main(int argc, char* argv[])
{
  TESTING_MODE = 0;
  if (!parse_options(argc, argv)) {
    return 1;
  }

  crashlog_start(VERSION, SCRIPT_MODE ? SCRIPT_OUT : "crashlogs");
  srand(FIXED_SEED >= 0 ? FIXED_SEED : time(NULL));
  if (SCRIPT_MODE) {
    SCRIPT_END_HOOK = game_script_report;
    SCRIPT_CMD_HOOK = game_script_command;
  }
  init_display();     // See window.cpp

  //split_string("Strength affects the amount of weight you can carry or drag",
               //" \n", true);

  set_default_dirs(); // See files.cpp
  SETTINGS.load();    // after the line above: they're in SAVE_DIR

  if (!prep_directories()) { // See globals.cpp - creates save dir & subdirs
    printf("Errors creating save directory structure.");
    return 1;
  }

  load_global_data(); // See globals.cpp

  if (DUMP_WORLD) {   // Dev tool: write a generated worldmap to worlddump.txt
    dump_world();
    endwin();
    return 0;
  }

// See game.cpp for setup() and starting_menu()
  if (!GAME.setup_ui()) {
    endwin();
    return 1;
  }
  if (!LOAD_SAVE.empty()) {
    if (!GAME.load_game(LOAD_SAVE)) {
      script_note("could not load save " + LOAD_SAVE);
      script_finish();
      return 1;
    }
  } else if (!GAME.starting_menu()) {
    endwin();
    return 1;
  }

// Snakeskin: death, suicide or save-and-quit go back to the start menu.  The
// Game is rebuilt from scratch so nothing of the last run carries over.
  while (true) {
    do {} while (GAME.main_loop()); // See game.cpp
    script_note("back to the start menu");
    GAME.~Game();
    new (&GAME) Game();
    {
      int xd, yd;                     // wipe the last game off the screen
      get_screen_dims(xd, yd);
      Window blank(0, 0, xd, yd);
      blank.clear();
      blank.refresh();
    }
    if (!GAME.setup_ui() || !GAME.starting_menu()) {
      break;
    }
  }

  if (SCRIPT_MODE) {
    script_finish();
  }
  endwin();           // See window.cpp
  return 0;
}

bool parse_options(int argc, char* argv[])
{
// extern variables used by getopt
  extern char* optarg;
  std::string argument;
  int c;
// TODO: Move these long options (and this function?) to a different file (?)
  static option long_options[] =
  {
// These options set a flag
    { "test",     no_argument,        &TESTING_MODE, 1},
    { "debug",    no_argument,        &TESTING_MODE, 1},
    { "dump-world", no_argument,      &DUMP_WORLD, 1},
    { "show",     no_argument,        &SCRIPT_SHOW, 1},
    { "new",      no_argument,        &QUICK_NEW, 1},
    { "keys",     required_argument,  0, 'k' },
    { "script",   required_argument,  0, 'f' },
    { "out",      required_argument,  0, 'o' },
    { "seed",     required_argument,  0, 'r' },
    { "set",      required_argument,  0, 'p' },
    { "load",     required_argument,  0, 'l' },
// These options do not set a flag.
    { "data-dir", required_argument,  0, 'd' },
    { "cuss-dir", required_argument,  0, 'c' },
    { "save-dir", required_argument,  0, 's' },
    { "help",     no_argument,        0, 'h' },
    { "version",  no_argument,        0, 'v' },
    { 0, 0, 0, 0 }
  };
  int opt_index;
  std::string script_keys;

  while ( (c = getopt_long(argc, argv, "", long_options, &opt_index)) != -1) {

    switch (c) {

      case 0:
// If the option set a flag, don't do anything else.
        break;

      case 'd': // --data-dir <directory>
        if (!set_dir(DATA_DIR, optarg)) {
          printf("'%s' is not a valid data directory.\n", optarg);
          return false;
        }
        break;

      case 'c': // --cuss-dir <directory>
        if (!set_dir(CUSS_DIR, optarg)) {
          printf("'%s' is not a valid cuss directory.\n", optarg);
          return false;
        }
        break;

      case 's': // --save-dir <directory>
        if (!set_dir(SAVE_DIR, optarg)) {
          printf("'%s' is not a valid save directory.\n", optarg);
          return false;
        }
        break;

      case 'k': // --keys "<keys>"  (syntax: catacurse.cpp, script_add_keys)
        script_keys += optarg;
        SCRIPT_MODE = 1;
        break;

      case 'f': { // --script <file>: the same key syntax, read from a file
        std::ifstream fin(optarg);
        if (!fin.is_open()) {
          printf("Can't read script '%s'.\n", optarg);
          return false;
        }
        std::string line;
        while (std::getline(fin, line)) {
          if (!line.empty() && line[0] == '#') continue;
          script_keys += line;
        }
        SCRIPT_MODE = 1;
      } break;

      case 'o': // --out <dir>: where screenshots, screen text and log.txt go
        SCRIPT_OUT = optarg;
        break;

      case 'r': // --seed <n>: the same world (and dice) every run
        {
          World_params p;
          p.set_seed(optarg);
          FIXED_SEED = p.seed;
          FIXED_SEED_TEXT = p.seed_text;
        }
        break;

      case 'p': { // --set size=450,land=30: world settings (world_params.cpp)
        std::stringstream list(optarg);
        std::string one;
        while (std::getline(list, one, ',')) {
          size_t eq = one.find('=');
          if (eq == std::string::npos ||
              !NEW_WORLD.set(one.substr(0, eq), atoi(one.c_str() + eq + 1))) {
            printf("No world setting '%s'.\n", one.c_str());
            return false;
          }
        }
      } break;

      case 'l': // --load <world>: straight into a saved game
        LOAD_SAVE = optarg;
        SCRIPT_MODE = 1;
        break;

      case 'h':
        print_cli_help(argv[0]);
        return false; // Because we don't want to run the game.

      case 'v':
        print_version();
        return false; // Because we don't want to run the game.

      case '?':
// getopt_long handles printing these error messages.
        return false;

    }

  }

  if (QUICK_NEW) {
// New game from the title screen: accept the world, default character "Test"
    script_keys = "n~~~~" + script_keys;   // settings, world, start, role
    START_CHOICE.name = "Test";
    START_CHOICE.male = true;
    SCRIPT_MODE = 1;
  }
  if (SCRIPT_MODE) {
    script_add_keys(script_keys);
  }
  return true;
}

/* I was going to make this load from a file, but I think that hardcoding it is
 * better practice.  We want it to work independently of the DATA_DIR setting,
 * or of the presence of any files.
 */
void print_cli_help(std::string program_name)
{
  print_version();
  printf("\n\
Usage: %s [options]\n\
\n\
Options:\n\
  --test                    Enable test mode (cheat commands, increased info)\n\
  --debug                   Enable debug mode (for now, identical to --test)\n\
  --data-dir <directory>    Use <directory> as a source for game data\n\
  --cuss-dir <directory>    Use <directory> as a source for interface data\n\
  --seed <seed>             Fixed random seed, letters or numbers (same world every run)\n\
  --set <name=n,...>        World settings: size, land, heat, rain, years,\n\
                            factions, bandits, calm, dead, trouble, season, loot\n\
  --keys <keys>             Scripted run: feed these keys, hidden window\n\
  --script <file>           Scripted run: keys from a file (# comments)\n\
  --load <world>            Scripted run: start in that saved game\n\
  --new                     Scripted run: new game, default character\n\
  --out <directory>         Where scripted runs write shots and log.txt\n\
  --show                    Show the window during a scripted run\n\
  --help                    Print this help message and exit.\n\
  --version                 Print the version and exit.\n",
  program_name.c_str() );
}

void print_version()
{
  printf("%s\n", VERSION);
}


static void dump_world()
{
  Worldmap* world = new Worldmap;
  world->params = NEW_WORLD;
  world->generate();
  FILE* f = fopen("worlddump.txt", "w");
  if (!f) {
    return;
  }
  const char* side_names[4] = { "north", "east", "south", "west" };
  fprintf(f, "mainland side: %s\n", side_names[world->get_mainland_side()]);
  fprintf(f, "landmarks: %d\n", (int)world->landmarks.size());
  for (int i = 0; i < world->landmarks.size(); i++) {
    fprintf(f, "  %s (difficulty %d) at %d,%d, %d tiles\n",
            world->landmark_name(i).c_str(), world->landmarks[i].difficulty,
            world->landmarks[i].pos.x, world->landmarks[i].pos.y,
            (int)world->landmarks[i].tiles.size());
  }
// Island ground by world terrain (not the mainland), most common first
  {
    std::map<std::string, int> census;
    int total = 0;
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      for (int y = 0; y < WORLDMAP_SIZE; y++) {
        if (world->get_altitude(x, y) <= 0) continue;
        if (world->get_island_id(x, y) == world->get_mainland_id()) continue;
        World_terrain* t = world->get_tile(x, y)->terrain;
        census[t ? t->name : "?"]++;
        total++;
      }
    }
    std::vector<std::pair<int, std::string> > order;
    for (std::map<std::string, int>::iterator it = census.begin(); it != census.end(); it++) {
      order.push_back(std::make_pair(-it->second, it->first));
    }
    std::sort(order.begin(), order.end());
    fprintf(f, "island terrain (%d tiles):", total);
    for (int i = 0; i < order.size(); i++) {
      fprintf(f, " %s %d%%", order[i].second.c_str(), -order[i].first * 100 / std::max(1, total));
    }
    fprintf(f, "\n");
  }
  int land = 0, mainland = 0, islands = 0, rivers = 0, lakes = 0, home = 0;
  std::vector<int> ids = world->get_island_ids();
  for (int i = 0; i < ids.size(); i++) {
    int n = world->get_island_points(ids[i]).size();
    if (ids[i] == 0) home = n;
    else if (ids[i] == world->get_mainland_id()) mainland = n;
    else islands++;
  }
// Layer 1: terrain glyphs
  fprintf(f, "\n== terrain ==\n");
  for (int y = 0; y < WORLDMAP_SIZE; y++) {
    for (int x = 0; x < WORLDMAP_SIZE; x++) {
      Worldmap_tile* t = world->get_tile(x, y);
      std::string name = t->terrain ? t->terrain->name : "";
      if (world->get_altitude(x, y) > 0) land++;
      if (name == "river") rivers++;
      if (name == "fresh water") lakes++;
      fputc((char)t->top_glyph().symbol, f);
    }
    fputc('\n', f);
  }
// Numeric layers as single characters
  const char* titles[4] = { "altitude (0-9, ~ sea)", "temperature (C/3)",
                            "rainfall (0-9)", "danger (0-9)" };
  for (int l = 0; l < 4; l++) {
    fprintf(f, "\n== %s ==\n", titles[l]);
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      for (int x = 0; x < WORLDMAP_SIZE; x++) {
        int v;
        char c;
        switch (l) {
          case 0: v = world->get_altitude(x, y);
                  c = (v <= 0 ? '~' : '0' + std::min(9, v / 80)); break;
          case 1: v = world->get_temperature(x, y);
                  c = '0' + std::max(0, std::min(9, v / 3)); break;
          case 2: v = world->get_rainfall(x, y);
                  c = '0' + std::min(9, v / 10); break;
          default: v = world->get_danger(x, y);
                  c = '0' + std::min(9, v / 10); break;
        }
        fputc(c, f);
      }
      fputc('\n', f);
    }
  }
  fprintf(f, "\nland tiles: %d of %d (%d%%)\n", land,
          WORLDMAP_SIZE * WORLDMAP_SIZE,
          land * 100 / (WORLDMAP_SIZE * WORLDMAP_SIZE));
  fprintf(f, "home island: %d tiles, mainland: %d tiles, other islands: %d\n",
          home, mainland, islands);
  fprintf(f, "river tiles: %d, lake tiles: %d\n", rivers, lakes);
// Harbors: each should have open sea (an "ocean" tile) on at least one side
  {
    History &hist = world->history;
    for (int s = 0; s < hist.settlements.size(); s++) {
      if (hist.settlements[s].state != SETTLEMENT_ALIVE) continue;
      Point p = hist.settlements[s].pos;
      int sides = 0;
      std::string around;
      const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
      for (int d = 0; d < 4; d++) {
        Worldmap_tile* t = world->get_tile(p.x + dx[d], p.y + dy[d]);
        std::string n = t->terrain ? t->terrain->name : "?";
        if (n == "ocean" || (n == "river" && world->sea_river(p.x + dx[d], p.y + dy[d]))) sides++;
        around += n + (d < 3 ? ", " : "");
      }
      fprintf(f, "harbor %s at %d,%d: terrain %s, sea sides %d (%s)\n",
              hist.settlements[s].name.c_str(), p.x, p.y,
              world->get_tile(p.x, p.y)->terrain->name.c_str(), sides,
              around.c_str());
    }
  }
  fclose(f);

// Political map: who holds each island
  FILE* pm = fopen("worlddump_political.txt", "w");
  if (pm) {
    History &hist = world->history;
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      for (int x = 0; x < WORLDMAP_SIZE; x++) {
        int id = world->get_island_id(x, y);
        char c = '~';
        if (id >= 0) {
          switch (hist.island_state(id)) {
            case ISLAND_MAINLAND: c = 'M'; break;
            case ISLAND_RUINS:    c = 'x'; break;
            case ISLAND_WILD:     c = ','; break;
            default: {
              Hist_island* isl = hist.get_island(id);
              c = 'A' + hist.settlements[isl->settlement].faction;
            }
          }
        }
        fputc(c, pm);
      }
      fputc('\n', pm);
    }
    for (int f = 0; f < hist.factions.size(); f++) {
      if (hist.factions[f].ended == -1) {
        fprintf(pm, "legend %c %d %s\n", 'A' + f, (int)hist.factions[f].color,
                hist.factions[f].name.c_str());
      }
    }
    fclose(pm);
  }

  FILE* h = fopen("worldhistory.txt", "w");
  if (h) {
    fputs(world->history.chronicle().c_str(), h);
    fclose(h);
  }

// Colour data for rendering a picture: symbol fg per tile
  FILE* c = fopen("worlddump_color.txt", "w");
  if (c) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      for (int x = 0; x < WORLDMAP_SIZE; x++) {
        glyph g = world->get_glyph(x, y);
        fprintf(c, "%ld,%d,%d ", g.symbol, (int)g.fg, (int)g.bg);
      }
      fputc('\n', c);
    }
    fclose(c);
  }
}
