#include "globals.h"
#include "window.h"
#include "rng.h"
#include "game.h"
#include "files.h"
#include "worldmap.h"
#include <ctime>
#include <stdio.h>  // Output errors on bad command line options
#include <getopt.h>
#include <unistd.h> // Required for getopt??
#include <string>
#include <algorithm>

//#include "stringfunc.h"

const char* VERSION = "Cataclysm v2.0.0 alpha";

bool parse_options(int argc, char* argv[]);
void print_cli_help(std::string program_name);
void print_version();

bool prep_folders();
static int DUMP_WORLD = 0;
static void dump_world();

int main(int argc, char* argv[])
{
  TESTING_MODE = 0;
  if (!parse_options(argc, argv)) {
    return 1;
  }

  srand(time(NULL));  // Seed the RNG - TODO: Wrap this up
  init_display();     // See window.cpp

  //split_string("Strength affects the amount of weight you can carry or drag",
               //" \n", true);

  set_default_dirs(); // See files.cpp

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
  if (!GAME.setup_ui() || !GAME.starting_menu()) {
    endwin();
    return 1;
  }

  do {} while (GAME.main_loop()); // See game.cpp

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
// These options do not set a flag.
    { "data-dir", required_argument,  0, 'd' },
    { "cuss-dir", required_argument,  0, 'c' },
    { "save-dir", required_argument,  0, 's' },
    { "help",     no_argument,        0, 'h' },
    { "version",  no_argument,        0, 'v' },
    { 0, 0, 0, 0 }
  };
  int opt_index;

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
        if (n == "ocean") sides++;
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
