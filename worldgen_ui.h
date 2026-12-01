#ifndef _WORLDGEN_UI_H_
#define _WORLDGEN_UI_H_

/* Snakeskin worldgen screen and legends browser (DF-style, layer 3).
 *
 * worldgen_screen() generates `world` while drawing it: the land rising, then
 * the history simulation playing out year by year with a live event log.
 * Afterwards the player can accept the world, reroll it, or browse its legends.
 * Returns true if the player accepted, false if they backed out.
 *
 * legends_browser() lets the player read the chronicle and look up factions,
 * settlements, islands and people, and view a political map.
 */

#include "window.h"
#include <vector>
#include <string>

class Worldmap;

// pick_start false (Manage worlds: c): Enter keeps the world, no start picker
bool worldgen_screen(Worldmap* world, bool pick_start = true);
// The start menu's "Manage worlds": the worlds kept in SAVE_DIR/worlds
// (names, kept sorted), shown on a chart; Enter picks the one New Game uses
// (-1: a new world each game), c makes one, d deletes one.  Returns the new
// choice; Esc keeps `current`.
int world_manager(std::vector<std::string> &names, int current);
// Choose the settlement and role you start with (sets world->set_start and
// START_CHOICE, starts.h).  False if the player backs out.
bool start_picker(Worldmap* world);
void legends_browser(Worldmap* world);

// Draw the whole world shrunk into cols x rows characters of w at (ox, oy).
// political = colour islands by who holds them instead of by terrain.
void draw_world_overview(Window &w, Worldmap* world, int ox, int oy,
                         int cols, int rows, bool political);

#endif
