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

// Choose the settlement and role you start with (sets world->set_start and
// START_CHOICE, starts.h).  False if the player backs out.
bool start_picker(Worldmap* world, bool settled = false);   // settled: a world already lived in
// in_play: the political map shows only what's on your chart and whom you've met
void legends_browser(Worldmap* world, bool in_play = false);

// Draw the whole world shrunk into cols x rows characters of w at (ox, oy).
// political = colour islands by who holds them instead of by terrain.
void draw_world_overview(Window &w, Worldmap* world, int ox, int oy,
                         int cols, int rows, bool political);

#endif
