#include "emblem.h"
#include "drawn.h"
#include "history.h"
#include "navdraw.h"
#include "catacurse.h"
#include <cmath>
#include <vector>
#include <algorithm>

/* Snakeskin: faction emblems.  Everything is drawn on a 31 x 31 grid and
 * scaled up a whole number of times, so it stays pixel art at any size:
 *
 *   rim     a bevelled silver ring, lit from the top left
 *   field   a few glossy bands of the scheme's field colour, maybe with a
 *           ring, a circle of studs, a darker half or a border band
 *   motif   one of the 17 x 17 pictures below in the scheme's ink, with an
 *           accent colour for discs, eyes and gems, and a drop shadow
 *
 * Every motif has two or three colour schemes; a faction gets the one whose
 * field is nearest its map colour.  The choices come from a hash of the
 * faction's name, so a faction keeps its emblem for good without anything
 * being saved.
 */

namespace {

const int G = 31;              // the grid
const float C = 15.0f;         // its centre
const int MS = 17;             // a motif's size
const int MO = 7;              // the motif's corner on the grid

struct Pal_colour
{
  int r, g, b;
  const char* word;
};

struct Motif
{
  const char* name;
  bool mirror_ok;              // may be drawn facing the other way
  int nschemes;
  unsigned char schemes[3][3]; // field, ink, accent (PALETTE indices)
  const char* rows[MS];        // 'X' ink, 'o' accent; NULL ends a short picture
};

enum { P_RED, P_CRIMSON, P_ORANGE, P_OCHRE, P_GOLD, P_CREAM, P_WHITE, P_BLACK, P_BROWN, P_GREEN, P_OLIVE, P_TEAL, P_SKY, P_BLUE, P_NAVY, P_PURPLE, P_PINK, P_GREY, P_SILVER, P_JADE, P_TAN };
const Pal_colour PALETTE[] = {
  { 176,  40,  32, "red" },
  { 124,  22,  30, "crimson" },
  { 206, 104,  36, "orange" },
  { 204, 158,  48, "ochre" },
  { 236, 192,  70, "gold" },
  { 232, 216, 170, "cream" },
  { 244, 242, 232, "white" },
  {  22,  20,  24, "black" },
  { 120,  70,  34, "brown" },
  {  44, 110,  56, "green" },
  { 100, 112,  46, "olive" },
  {  28, 118, 124, "teal" },
  {  70, 140, 200, "sky" },
  {  36,  70, 156, "blue" },
  {  26,  36,  92, "navy" },
  { 110,  40, 130, "purple" },
  { 196,  92, 150, "pink" },
  { 128, 128, 126, "grey" },
  { 200, 200, 206, "silver" },
  {  64, 170, 120, "jade" },
  { 214, 190, 150, "tan" },
};

// Generated from scratch drawings (17 x 17; X ink, o accent).  Order matters only for
// the M_ enum below; a world's emblems come from the hash, not from saved data.
const Motif MOTIFS[] = {
  { "anchor", true, 3, { { P_BLUE, P_GOLD, P_WHITE }, { P_TEAL, P_WHITE, P_GOLD }, { P_CRIMSON, P_CREAM, P_GOLD } }, {
    ".......XXX.......",
    ".......X.X.......",
    ".......XXX.......",
    "........X........",
    "....XXXXXXXXX....",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    ".X......X......X.",
    "XXX.....X.....XXX",
    ".X......X......X.",
    "..X.....X.....X..",
    "...XX...X...XX...",
    ".....XXXXXXX.....", NULL } },
  { "chevron", true, 3, { { P_CRIMSON, P_SILVER, P_WHITE }, { P_BLACK, P_ORANGE, P_WHITE }, { P_NAVY, P_GOLD, P_WHITE } }, {
    "........X........",
    ".......XXX.......",
    ".......XXX.......",
    "......XXXXX......",
    "......XX.XX......",
    ".....XXX.XXX.....",
    ".....XX...XX.....",
    "....XXX...XXX....",
    "....XX.....XX....",
    "...XXX.....XXX...",
    "...XX.......XX...",
    "..XXX.......XXX..",
    "..XX.........XX..",
    ".XXX.........XXX.",
    ".XX...........XX.",
    "XXX...........XXX", NULL } },
  { "crested helm", true, 3, { { P_SILVER, P_BLACK, P_WHITE }, { P_BLACK, P_SILVER, P_WHITE }, { P_CRIMSON, P_SILVER, P_WHITE } }, {
    ".....XXXXXXX.....",
    "...XXXXXXXXXXX...",
    "..XXXXXXXXXXXXX..",
    ".XXXXXXXXXXXXXXX.",
    ".XXXXXXXXXXXXXXX.",
    "XXXXXXXXXXXXXXXXX",
    "XXX...........XXX",
    "XXX...........XXX",
    "XXXXXXX...XXXXXXX",
    "XXXXXXX...XXXXXXX",
    "XXXXXXX...XXXXXXX",
    "XXXXXXX...XXXXXXX",
    ".XXXXXX...XXXXXX.",
    "..XXXXX...XXXXX..",
    "...XXXX...XXXX...", NULL } },
  { "double axe", true, 3, { { P_CRIMSON, P_WHITE, P_GOLD }, { P_BLACK, P_SILVER, P_RED }, { P_BROWN, P_CREAM, P_GOLD } }, {
    "........X........",
    ".X......X......X.",
    ".XX.....X.....XX.",
    "XXXX....X....XXXX",
    "XXXXX..XXX..XXXXX",
    "XXXXXXXXXXXXXXXXX",
    "XXXXXXXXXXXXXXXXX",
    "XXXXXXXXXXXXXXXXX",
    "XXXXX..XXX..XXXXX",
    "XXXX....X....XXXX",
    ".XX.....X.....XX.",
    ".X......X......X.",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    ".......XXX......." } },
  { "eagle", true, 3, { { P_PURPLE, P_WHITE, P_GOLD }, { P_CRIMSON, P_GOLD, P_WHITE }, { P_SKY, P_WHITE, P_GOLD } }, {
    ".........XXX.....",
    "........X..oX....",
    "........X...XX...",
    "XX......X..X...XX",
    "X.XX....XXX..XX.X",
    ".X..XX..XXX.X..X.",
    ".X....XXXXXX..X..",
    "..XX...XXXXX.X...",
    "....XX..XXX.X....",
    "......X.XXX......",
    "........XXX......",
    ".......X.X.X.....",
    "......X.X.X.X....",
    ".......X...X.....",
    "......XX...XX....", NULL } },
  { "two-headed eagle", true, 3, { { P_SKY, P_WHITE, P_GOLD }, { P_CRIMSON, P_GOLD, P_WHITE }, { P_BLACK, P_SILVER, P_GOLD } }, {
    "...XX.......XX...",
    "..XoX.......XoX..",
    ".XX.X.......X.XX.",
    "....XX.....XX....",
    "XXXX.XXXXXXX.XXXX",
    "......XXXXX......",
    ".XXXX.XXXXX.XXXX.",
    "......XXXXX......",
    "..XXX.XXXXX.XXX..",
    "......XXXXX......",
    "......XXXXX......",
    ".....X.XXX.X.....",
    "....XX.XXX.XX....",
    "....X.......X....",
    "...X.X.....X.X...", NULL } },
  { "wolf", true, 3, { { P_BLUE, P_WHITE, P_RED }, { P_GREY, P_BLACK, P_RED }, { P_NAVY, P_SILVER, P_RED } }, {
    "..........X..X...",
    ".........XX.XX...",
    ".........XXXXX...",
    "........XXXXXXX..",
    ".......XXXXXXXXX.",
    ".....XXXoXXXXXXX.",
    "...XXXXXXoXXXXXXX",
    ".XXXXXXXXXXXXXXXX",
    "XXXXXXXXXXXXXXXXX",
    "..X...X..XXXXXXXX",
    ".........XXXXXXX.",
    "...X...XXXXXXXXX.",
    "..XXXXXXXXXXXXX..",
    ".......XXXXXXXXX.",
    "........X.XX.X.XX", NULL } },
  { "laurel wreath", true, 3, { { P_CRIMSON, P_GOLD, P_WHITE }, { P_GREEN, P_GOLD, P_RED }, { P_BLACK, P_GOLD, P_RED } }, {
    "....X.......X....",
    "...XX.......XX...",
    "..X.X.......X.X..",
    ".XXX.........XXX.",
    ".X.X.........X.X.",
    "XXX...........XXX",
    "X.X...........X.X",
    "XXX...........XXX",
    "X.X...........X.X",
    "XXX...........XXX",
    ".X.X.........X.X.",
    ".XXX.........XXX.",
    "..X.X.......X.X..",
    "...XXX.....XXX...",
    ".....XXX.XXX.....",
    "......o.o.o......", NULL } },
  { "cross", true, 3, { { P_BLACK, P_WHITE, P_RED }, { P_CRIMSON, P_WHITE, P_GOLD }, { P_NAVY, P_WHITE, P_GOLD } }, {
    ".....XXXXXXX.....",
    ".....XXXXXXX.....",
    ".....XXXXXXX.....",
    "......XXXXX......",
    "......XXXXX......",
    "XXX....XXX....XXX",
    "XXXXX..XXX..XXXXX",
    "XXXXXXXXXXXXXXXXX",
    "XXXXXXXXXXXXXXXXX",
    "XXXXXXXXXXXXXXXXX",
    "XXXXX..XXX..XXXXX",
    "XXX....XXX....XXX",
    "......XXXXX......",
    "......XXXXX......",
    ".....XXXXXXX.....",
    ".....XXXXXXX.....",
    ".....XXXXXXX....." } },
  { "dagger", true, 3, { { P_GREEN, P_WHITE, P_GOLD }, { P_BLACK, P_SILVER, P_GOLD }, { P_NAVY, P_SILVER, P_GOLD } }, {
    "........X........",
    ".......X.X.......",
    ".X.....X.X.....X.",
    "X.X....X.X....X.X",
    "...X...X.X...X...",
    "..X....X.X....X..",
    ".X.X...X.X...X.X.",
    "X...X..X.X..X...X",
    "....X..X.X..X....",
    "...X..XXXXX..X...",
    "..X......X....X..",
    "........XXX......",
    "........XXX......",
    "........XXX......",
    ".........o.......", NULL } },
  { "lion", true, 3, { { P_BROWN, P_GOLD, P_WHITE }, { P_CRIMSON, P_GOLD, P_WHITE }, { P_OCHRE, P_BROWN, P_WHITE } }, {
    "..X.X.X..........",
    ".XXXXXXX......XX.",
    "XXXXXXXXX....X...",
    "X.XXXXXXX....X...",
    "XXXXXXXXXXXXXX...",
    ".XXXXXXXXXXXXX...",
    "X.XXXXXXXXXXXX...",
    "...XXXXXXXXXXX...",
    "...XX.XX..XX.XX..",
    "...XX..X..XX..X..",
    "..XX..XX.XX..XX..", NULL } },
  { "bow", true, 3, { { P_GREY, P_BLACK, P_WHITE }, { P_OLIVE, P_CREAM, P_WHITE }, { P_CRIMSON, P_GOLD, P_WHITE } }, {
    "....X.XX.........",
    ".....XX..........",
    ".....XX..........",
    "....XXX..........",
    "....X..X.........",
    "....X..XX.....X..",
    "....X...XX.....X.",
    "....X....XXXXXXXX",
    "....X...XX.....X.",
    "....X..XX.....X..",
    "....X..X.........",
    "....XXX..........",
    ".....XX..........",
    ".....XX..........",
    "....X.XX.........", NULL } },
  { "star", true, 3, { { P_NAVY, P_WHITE, P_GOLD }, { P_TEAL, P_WHITE, P_GOLD }, { P_CRIMSON, P_GOLD, P_WHITE } }, {
    "........X........",
    "........X........",
    "..X....X.X....X..",
    "...XX..X.X..XX...",
    "...X.XXX.XXX.X...",
    "....X.XX.XX.X....",
    "....XX.....XX....",
    "..XXXX.ooo.XXXX..",
    "XX.....ooo.....XX",
    "..XXXX.ooo.XXXX..",
    "....XX.....XX....",
    "....X.XX.XX.X....",
    "...X.XXX.XXX.X...",
    "...XX..X.X..XX...",
    "..X....X.X....X..",
    "........X........",
    "........X........" } },
  { "ankh", true, 3, { { P_OCHRE, P_BLACK, P_WHITE }, { P_TEAL, P_GOLD, P_WHITE }, { P_CRIMSON, P_GOLD, P_WHITE } }, {
    "......XXXXX......",
    ".....X.....X.....",
    "....X.......X....",
    "....X.......X....",
    "....X.......X....",
    ".....X.....X.....",
    "......X...X......",
    "..XXXXXXXXXXXXX..",
    "..XXXXXXXXXXXXX..",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    "......XXXXX......",
    ".....XXXXXXX.....", NULL } },
  { "eye", true, 3, { { P_GREY, P_BLACK, P_WHITE }, { P_SKY, P_NAVY, P_WHITE }, { P_OCHRE, P_BLACK, P_WHITE } }, {
    "...XXXXXXXXXXX...",
    ".................",
    ".....XXXXXXX.....",
    "...XX..XXX..XX...",
    ".XX...XXXXX...XXX",
    "XXXXXX.XXX.XXXXX.",
    "......X....X.....",
    "......X.....X....",
    "......X......X...",
    "......X...X..X...",
    ".....XX....XX....", NULL } },
  { "disc between horns", true, 3, { { P_PURPLE, P_GOLD, P_JADE }, { P_NAVY, P_GOLD, P_RED }, { P_CRIMSON, P_GOLD, P_SKY } }, {
    ".X.............X.",
    "X...............X",
    "X...XXXXXXXXX...X",
    "X..X.ooooooo.X..X",
    "X.X.ooooooooo.X.X",
    ".XX.ooooooooo.XX.",
    ".XX.ooooooooo.XX.",
    "..XX.ooooooo.XX..",
    "...XXXXXXXXXXX...",
    ".....XXXXXXX.....",
    "......XXXXX......",
    "....XXXXXXXXX....",
    "....X.......X....",
    "....XXXXXXXXX....", NULL } },
  { "sunburst", true, 3, { { P_NAVY, P_GOLD, P_ORANGE }, { P_CRIMSON, P_GOLD, P_ORANGE }, { P_PURPLE, P_GOLD, P_ORANGE } }, {
    "........X........",
    "........X........",
    "..X...X.X.X...X..",
    "...X..X.X.X..X...",
    "....X.X.X.X.X....",
    ".....X.X.X.X.....",
    "..XXX..ooo..XXX..",
    ".....XoooooX.....",
    "XXXXX.ooooo.XXXXX",
    ".....XoooooX.....",
    "..XXX..ooo..XXX..",
    ".....X.X.X.X.....",
    "....X.X.X.X.X....",
    "...X..X.X.X..X...",
    "..X...X.X.X...X..",
    "........X........",
    "........X........" } },
  { "figure with raised arms", true, 3, { { P_TAN, P_CRIMSON, P_BLACK }, { P_SKY, P_CRIMSON, P_WHITE }, { P_BLACK, P_GOLD, P_RED } }, {
    ".......XXX.......",
    "......X...X......",
    "......X...X......",
    ".......XXX.......",
    "........X........",
    "X.......X.......X",
    "XXXXXXXXXXXXXXXXX",
    ".......XXX.......",
    "......X...X......",
    "......X...X......",
    ".....X.....X.....",
    ".....X.....X.....",
    "....X.......X....",
    "....X.......X....",
    "...XXXXXXXXXXX...", NULL } },
  { "crescent", true, 3, { { P_WHITE, P_NAVY, P_BLUE }, { P_NAVY, P_WHITE, P_SILVER }, { P_BLACK, P_SILVER, P_WHITE } }, {
    "X...............X",
    "XX.............XX",
    "XXX...........XXX",
    ".XXX.........XXX.",
    ".XXXX.......XXXX.",
    "..XXXXX...XXXXX..",
    "...XXXXXXXXXXX...",
    ".....XXXXXXX.....", NULL } },
  { "winged staff", true, 3, { { P_SKY, P_CRIMSON, P_WHITE }, { P_BLACK, P_GOLD, P_RED }, { P_TEAL, P_WHITE, P_GOLD } }, {
    "........o........",
    ".......oXo.......",
    "........X........",
    ".XX.....X.....XX.",
    "X..XX...X...XX..X",
    ".XX..XX.X.XX..XX.",
    "...XX..XXX..XX...",
    ".....XX.X.XX.....",
    "...XX..XXX..XX...",
    ".....XX.X.XX.....",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    ".......XXX.......", NULL } },
  { "diamond", true, 3, { { P_OCHRE, P_BLACK, P_RED }, { P_CRIMSON, P_GOLD, P_BLACK }, { P_TEAL, P_WHITE, P_RED } }, {
    "........X........",
    ".......X.X.......",
    "......X...X......",
    ".....X..X..X.....",
    "....X..X.X..X....",
    "...X..X.o.X..X...",
    "..X..X.ooo.X..X..",
    ".X..X.ooooo.X..X.",
    "X..X.ooooooo.X..X",
    ".X..X.ooooo.X..X.",
    "..X..X.ooo.X..X..",
    "...X..X.o.X..X...",
    "....X..X.X..X....",
    ".....X..X..X.....",
    "......X...X......",
    ".......X.X.......",
    "........X........" } },
  { "owl", true, 3, { { P_BLUE, P_GOLD, P_WHITE }, { P_OCHRE, P_BLACK, P_WHITE }, { P_SKY, P_WHITE, P_GOLD } }, {
    "..X...........X..",
    "..XX.........XX..",
    "..X.XXXXXXXXX.X..",
    ".X.............X.",
    ".X..ooo...ooo..X.",
    ".X.o.X.oXo.X.o.X.",
    ".X..ooo.X.ooo..X.",
    ".X.............X.",
    "..X.X...X...X.X..",
    "..X..X.X.X.X..X..",
    "..X.X...X...X.X..",
    "...X.X.X.X.X.X...",
    "....X.......X....",
    "....X.X.X.X.X....",
    "XXXXXXXXXXXXXXXXX", NULL } },
  { "crown", true, 3, { { P_PURPLE, P_BLACK, P_GOLD }, { P_CRIMSON, P_GOLD, P_WHITE }, { P_NAVY, P_GOLD, P_RED } }, {
    "o...o...o...o...o",
    "X...X...X...X...X",
    "XX.XXX.XXX.XXX.XX",
    "XXXXXXXXXXXXXXXXX",
    "XXXXXXXXXXXXXXXXX",
    "XXoXXXoXXXoXXXoXX",
    "XXXXXXXXXXXXXXXXX",
    ".................",
    "XXXXXXXXXXXXXXXXX", NULL } },
  { "peacock", true, 3, { { P_GREEN, P_GOLD, P_TEAL }, { P_NAVY, P_GOLD, P_JADE }, { P_PURPLE, P_GOLD, P_TEAL } }, {
    "....o...o...o....",
    ".o..X...X...X..o.",
    "..X.X...X...X.X..",
    "o..X.X..X..X.X..o",
    ".X.X.X..X..X.X.X.",
    "..XX..X.X.X..XX..",
    "...XX.X.X.X.XX...",
    "....XX.XXX.XX....",
    ".....XXXXXXX.....",
    "......XXXXX......",
    ".....XXXXXXX.....",
    ".....XXXXXXX.....",
    "......XXXXX......",
    ".......XXX.......",
    "......X.X.X......", NULL } },
  { "octopus", true, 3, { { P_OCHRE, P_NAVY, P_WHITE }, { P_SKY, P_NAVY, P_WHITE }, { P_CRIMSON, P_GOLD, P_WHITE } }, {
    ".....XXXXXXX.....",
    "....X.......X....",
    "...X.........X...",
    "...X.o.....o.X...",
    "...X.........X...",
    "....X.......X....",
    "..XX.X.X.X.X.XX..",
    ".X..X.X.X.X.X..X.",
    "X..X..X.X.X..X..X",
    "X.X..X..X..X..X.X",
    ".X..X...X...X..X.", NULL } },
  { "palm", true, 3, { { P_OCHRE, P_GREEN, P_BROWN }, { P_TEAL, P_WHITE, P_GOLD }, { P_BROWN, P_CREAM, P_GOLD } }, {
    "....XXX...XXX....",
    "..XX...XXX...XX..",
    ".X..XXX.X.XXX..X.",
    "X..X...XXX...X..X",
    "X.X.....X.....X.X",
    ".X......X......X.",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    ".......XXX.......",
    ".....XXXXXXX.....", NULL } },
  { "wheel", true, 3, { { P_BROWN, P_BLACK, P_GOLD }, { P_OCHRE, P_BLACK, P_RED }, { P_GREEN, P_GOLD, P_WHITE } }, {
    ".......XXX.......",
    "....XXXXXXXXX....",
    "...XXX..X..XXX...",
    "..XX....X....XX..",
    ".XX.X...X...X.XX.",
    ".XX..X..X..X..XX.",
    ".X....X.X.X....X.",
    "XX.....XoX.....XX",
    "XXXXXXXoooXXXXXXX",
    "XX.....XoX.....XX",
    ".X....X.X.X....X.",
    ".XX..X..X..X..XX.",
    ".XX.X...X...X.XX.",
    "..XX....X....XX..",
    "...XXX..X..XXX...",
    "....XXXXXXXXX....",
    ".......XXX......." } },
  { "serpent", false, 3, { { P_TEAL, P_BLACK, P_WHITE }, { P_SKY, P_NAVY, P_WHITE }, { P_GREEN, P_GOLD, P_RED } }, {
    ".....XXXXXXX.....",
    "....XX.....XXX...",
    "...XX......XoXX..",
    "...XX.......XXX..",
    "...XX............",
    "....XX...........",
    ".....XXXX........",
    ".......XXXXX.....",
    "...........XX....",
    "............XX...",
    "............XX...",
    "............XX...",
    "..X........XX....",
    "..XX......XX.....",
    "...XXXXXXXX......",
    ".....XXXX........", NULL } },
  { "trident", true, 3, { { P_TEAL, P_WHITE, P_GOLD }, { P_NAVY, P_GOLD, P_WHITE }, { P_BLACK, P_SILVER, P_GOLD } }, {
    "X.......X.......X",
    "XX.....XXX.....XX",
    "X.......X.......X",
    "X.......X.......X",
    "X.......X.......X",
    ".X......X......X.",
    "..XXXXXXXXXXXXX..",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    "........X........",
    ".......XXX.......", NULL } },
  { "thunderbolt", true, 3, { { P_WHITE, P_RED, P_GOLD }, { P_NAVY, P_GOLD, P_WHITE }, { P_BLACK, P_GOLD, P_RED } }, {
    "..........XXXX...",
    ".........XXXX....",
    "........XXXX.....",
    ".......XXXX......",
    "......XXXX.......",
    ".....XXXXXXXXX...",
    "..........XXX....",
    ".........XXX.....",
    "........XXX......",
    ".......XXX.......",
    "......XX.........",
    ".....X...........", NULL } },
  { "boar", true, 3, { { P_GREEN, P_CRIMSON, P_WHITE }, { P_OCHRE, P_BLACK, P_WHITE }, { P_BROWN, P_CREAM, P_WHITE } }, {
    ".......X.X.......",
    "......XXXXX......",
    "..XXXXXXXXXX.....",
    ".XXXXXXXXXXXXX...",
    "XXXXXXXXXXXXXXX..",
    "XXXXXXXXXXXX.XXX.",
    "XXXXXXXXXXXXXXXXX",
    ".XXXXXXXXXXXXXXXX",
    "..XXXXXXXXXX.oX..",
    "..XX.XX...XX.o...",
    "..XX.XX...XX.....",
    "..X...X...X.X....", NULL } },
  { "stag", true, 3, { { P_BLUE, P_WHITE, P_GOLD }, { P_ORANGE, P_BLACK, P_WHITE }, { P_GREEN, P_CREAM, P_GOLD } }, {
    "........X...X....",
    "........X.X.X.X..",
    ".........XXXX.X..",
    "..........XX.X...",
    "..........XXX....",
    "..........X.XXX..",
    ".........X..XX...",
    "..XXXXXXX...X....",
    ".X.........X.....",
    ".X.........X.....",
    "..XXXXXXXXX......",
    "..X.X....X.X.....",
    "..X.X....X.X.....",
    "..X.X....X.X.....",
    ".X..X...X..X.....", NULL } },
  { "stag's head", true, 3, { { P_ORANGE, P_WHITE, P_BLACK }, { P_NAVY, P_GOLD, P_WHITE }, { P_GREEN, P_CREAM, P_GOLD } }, {
    "X..X.........X..X",
    "X..X..X...X..X..X",
    ".X.X.X.....X.X.X.",
    "..XXX.......XXX..",
    "...X.........X...",
    "...X.X.....X.X...",
    ".XXX.XXXXXXX.XXX.",
    "..XX.X.....X.XX..",
    ".....Xo...oX.....",
    "......X...X......",
    "......X...X......",
    ".......X.X.......",
    ".......XXX.......", NULL } },
  { "running horse", true, 3, { { P_BROWN, P_CREAM, P_BLACK }, { P_CRIMSON, P_GOLD, P_BLACK }, { P_OLIVE, P_CREAM, P_BLACK } }, {
    "...........X.X...",
    "..........XXXX...",
    ".........XXXXXX..",
    ".........XXX.XXX.",
    "........XXX...XXX",
    "........XXX......",
    "XX.....XXXX......",
    ".XXXXXXXXXX......",
    "..XXXXXXXXXX.....",
    "..XXXXXXXXXXX....",
    "..XX.....X..XX...",
    ".XX.....X....XX..",
    "XX.....X.....X...", NULL } },
  { "horse's head", true, 3, { { P_GREEN, P_WHITE, P_BLACK }, { P_PINK, P_WHITE, P_BLACK }, { P_BROWN, P_CREAM, P_BLACK } }, {
    ".......X.X.......",
    "......XXXXX......",
    ".....XXXXXXX.....",
    "....XXoXXXXXX....",
    "...XXXXXXXXXXX...",
    "..XXXXXXXXXXX.X..",
    ".XXXXXXXXXXXXX...",
    "X.XXX..XXXXXXX.X.",
    ".XXX....XXXXXX...",
    "........XXXXXX.X.",
    ".......XXXXXXX...",
    "......XXXXXXX.X..",
    "......XXXXXXX....",
    ".....XXXXXXXXX...", NULL } },
  { "hound", true, 3, { { P_OCHRE, P_WHITE, P_BLACK }, { P_ORANGE, P_WHITE, P_BLACK }, { P_SKY, P_WHITE, P_NAVY } }, {
    ".............X...",
    "............XXX..",
    "...........XXXXXX",
    "..........XXX....",
    "X........XXX.....",
    ".X..XXXXXXXX.....",
    "..XXXXXXXXXXX....",
    "...XXXX...XXXX...",
    "..XX.......XX.X..",
    ".XX.........X..X.",
    "XX...........X..X", NULL } },
  { "thunderbird", true, 3, { { P_PINK, P_WHITE, P_GOLD }, { P_TEAL, P_WHITE, P_GOLD }, { P_BLACK, P_GOLD, P_RED } }, {
    ".......XXX.......",
    "......XoXoX......",
    ".......XXX.......",
    "XXXXX..XXX..XXXXX",
    ".XXXXXXXXXXXXXXX.",
    "..XXXXXXXXXXXXX..",
    ".X.X.X.XXX.X.X.X.",
    "......XXXXX......",
    ".....XXXXXXX.....",
    "....X.X.X.X.X....", NULL } },
  { "swallow", true, 3, { { P_BLUE, P_WHITE, P_RED }, { P_NAVY, P_WHITE, P_RED }, { P_SKY, P_NAVY, P_RED } }, {
    "........X........",
    ".......XXX.......",
    ".......XXX.......",
    "......XXXXX......",
    "....XXXXXXXXX....",
    "..XXX.XXXXX.XXX..",
    ".XX...XXXXX...XX.",
    "X......XXX......X",
    ".......XXX.......",
    "......XX.XX......",
    ".....XX...XX.....",
    ".....X.....X.....",
    "....XX.....XX....", NULL } },
  { "ram", true, 3, { { P_TAN, P_BLACK, P_WHITE }, { P_OCHRE, P_BROWN, P_WHITE }, { P_CRIMSON, P_GOLD, P_WHITE } }, {
    "..........XXX....",
    ".........X...X...",
    ".........X.X..X..",
    "..........X..XXX.",
    "..X.X.X.X..XXXXXX",
    ".XXXXXXXXXXXXX.XX",
    "XXXXXXXXXXXXXX...",
    "XXXXXXXXXXXXX....",
    ".XXXXXXXXXXXX....",
    "..XX.X....XX.X...",
    "..X..X....X..X...",
    "..X..X....X..X...", NULL } },
  { "serpent staff", true, 3, { { P_CRIMSON, P_WHITE, P_GOLD }, { P_TEAL, P_WHITE, P_GOLD }, { P_NAVY, P_GOLD, P_WHITE } }, {
    "........X........",
    "........X.XX.....",
    "........XXoX.....",
    ".......XXX.......",
    ".....XX.X........",
    "....X...X........",
    ".....XX.X........",
    ".......XXX.......",
    "........X.XX.....",
    "........X...X....",
    "........X.XX.....",
    ".......XXX.......",
    ".....XX.X........",
    "......X.X........",
    "........X........",
    ".......XXX.......", NULL } },
  { "cog", false, 3, { { P_ORANGE, P_BLACK, P_GOLD }, { P_GREY, P_BLACK, P_ORANGE }, { P_TEAL, P_SILVER, P_GOLD } }, {
    ".......XXX.......",
    ".......XXX.......",
    "...XX..XXX..XX...",
    "..XXXXXXXXXXXXX..",
    "..XXXXXXXXXXXXX..",
    "...XXXXXXXXXXX...",
    "...XXX.....XXX...",
    "XXXXXX.ooo.XXXXXX",
    "XXXXXX.ooo.XXXXXX",
    "XXXXXX.ooo.XXXXXX",
    "...XXX.....XXX...",
    "...XXXXXXXXXXX...",
    "..XXXXXXXXXXXXX..",
    "..XXXXXXXXXXXXX..",
    "...XX..XXX..XX...",
    ".......XXX.......",
    ".......XXX......." } },
  { "propeller", false, 3, { { P_NAVY, P_SILVER, P_ORANGE }, { P_CRIMSON, P_SILVER, P_GOLD }, { P_JADE, P_WHITE, P_BLACK } }, {
    ".......XX........",
    "......XXXX.......",
    "......XXXX.......",
    ".....XXXXX.......",
    "......XXXX.......",
    "......XXXX.......",
    "......XXX........",
    ".......ooo.......",
    ".......oooXXXXX..",
    "...XXXXoooXXXXXX.",
    "..XXXXXX..XXXXXX.",
    ".XXXXXXX...XXXXXX",
    ".XXXXXX.....XXXX.",
    ".XXXXX...........",
    ".................",
    ".................",
    "................." } },
  { "pair of spanners", false, 3, { { P_BLACK, P_SILVER, P_ORANGE }, { P_BLUE, P_SILVER, P_GOLD }, { P_OCHRE, P_BLACK, P_RED } }, {
    "..XXX.......XXX..",
    "...XXX.....XXX...",
    "X...XXX...XXX...X",
    "XX..XXX...XXX..XX",
    "XXXXXXX...XXXXXXX",
    ".XXXXXX...XXXXXX.",
    "..XXXXXX.XXXXXX..",
    "......XXXXX......",
    ".......XXX.......",
    "......XXXXX......",
    ".....XXX.XXX.....",
    "...XXXX...XXXX...",
    ".XXXXX.....XXXXX.",
    ".XXXXX.....XXXXX.",
    ".XXXX.......XXXX.",
    "..XXX.......XXX..",
    "................." } },
  { "anvil", true, 3, { { P_BROWN, P_SILVER, P_GOLD }, { P_BLACK, P_SILVER, P_ORANGE }, { P_OLIVE, P_CREAM, P_GOLD } }, {
    "........o........",
    "...o....o....o...",
    "....o...o...o....",
    ".................",
    "XXXXXXXXXXXXXXXX.",
    ".XXXXXXXXXXXXXXXX",
    "...XXXXXXXXXXXXX.",
    "......XXXXXXX....",
    ".......XXXXX.....",
    ".......XXXXX.....",
    "......XXXXXXX....",
    "....XXXXXXXXXXX..",
    "....XXXXXXXXXXX..", NULL } },
};
enum { M_ANCHOR, M_CHEVRON, M_HELM, M_DOUBLE_AXE, M_EAGLE, M_DOUBLE_EAGLE, M_WOLF, M_LAUREL, M_CROSS, M_DAGGER, M_LION, M_BOW, M_STAR, M_ANKH, M_EYE, M_HORNED_DISC, M_SUNBURST, M_FIGURE, M_CRESCENT, M_WINGED_STAFF, M_DIAMOND, M_OWL, M_CROWN, M_PEACOCK, M_OCTOPUS, M_PALM, M_WHEEL, M_SERPENT, M_TRIDENT, M_THUNDERBOLT, M_BOAR, M_STAG, M_STAG_HEAD, M_RUNNING_HORSE, M_HORSE_HEAD, M_HOUND, M_THUNDERBIRD, M_SWALLOW, M_RAM, M_ROD, M_COG, M_PROPELLER, M_SPANNERS, M_ANVIL };
const int MOTIF_COUNT = sizeof(MOTIFS) / sizeof(MOTIFS[0]);

// The motifs that suit each kind of faction, best first
std::vector<int> pool_for(int type)
{
  static const int SETTLERS[] = { M_BOAR, M_STAG, M_PALM, M_PEACOCK, M_OWL, M_SWALLOW,
                                  M_RUNNING_HORSE, M_SUNBURST, M_WHEEL, M_RAM, M_ANCHOR,
                                  M_HOUND, -1 };
  static const int MILITARY[] = { M_CHEVRON, M_HELM, M_DOUBLE_AXE, M_EAGLE, M_WOLF, M_LAUREL,
                                  M_CROSS, M_DAGGER, M_LION, M_DOUBLE_EAGLE, M_BOW, M_STAR, -1 };
  static const int FAITH[]    = { M_ANKH, M_EYE, M_HORNED_DISC, M_SUNBURST, M_FIGURE, M_CRESCENT,
                                  M_WINGED_STAFF, M_STAR, M_DIAMOND, M_OWL, -1 };
  static const int TRADERS[]  = { M_CROWN, M_ANCHOR, M_PEACOCK, M_DOUBLE_EAGLE, M_STAR, M_OCTOPUS,
                                  M_PALM, M_WINGED_STAFF, M_WHEEL, M_DIAMOND, M_LAUREL, -1 };
  static const int BANDITS[]  = { M_WOLF, M_SERPENT, M_DOUBLE_AXE, M_TRIDENT, M_THUNDERBOLT,
                                  M_OCTOPUS, M_DAGGER, M_BOW, M_BOAR, M_CRESCENT, -1 };
  static const int NOMADS[]   = { M_RUNNING_HORSE, M_HORSE_HEAD, M_THUNDERBIRD, M_SWALLOW,
                                  M_CRESCENT, M_STAG_HEAD, M_HOUND, M_STAG, M_BOW, M_TRIDENT, -1 };
  static const int MEDICS[]   = { M_ROD, M_OWL, M_SWALLOW, M_SUNBURST, M_EYE, M_PALM, M_FIGURE,
                                  M_WHEEL, M_HORNED_DISC, -1 };
  static const int MACHINISTS[] = { M_COG, M_PROPELLER, M_SPANNERS, M_ANVIL, M_WHEEL, M_THUNDERBOLT,
                                    M_ANCHOR, M_OCTOPUS, -1 };
  const int* p = SETTLERS;
  switch (type) {
    case FACTION_MILITARY: p = MILITARY; break;
    case FACTION_FAITH:    p = FAITH;    break;
    case FACTION_TRADERS:  p = TRADERS;  break;
    case FACTION_BANDITS:  p = BANDITS;  break;
    case FACTION_NOMADS:   p = NOMADS;   break;
    case FACTION_MEDICS:   p = MEDICS;   break;
    case FACTION_MACHINISTS: p = MACHINISTS; break;
    default: break;
  }
  std::vector<int> v;
  for (; *p >= 0; p++) v.push_back(*p);
  return v;
}

unsigned int name_hash(const std::string &s, int salt)
{
  unsigned int h = 2166136261u ^ (unsigned int)(salt * 7919);
  for (int i = 0; i < s.size(); i++) {
    h ^= (unsigned char)s[i];
    h *= 16777619u;
  }
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  h ^= h >> 15;
  return h;
}

struct Rgb { int r, g, b; };

Rgb rgb(int r, int g, int b)
{
  Rgb c;
  c.r = std::max(0, std::min(255, r));
  c.g = std::max(0, std::min(255, g));
  c.b = std::max(0, std::min(255, b));
  return c;
}

Rgb pal(int i)
{
  return rgb(PALETTE[i].r, PALETTE[i].g, PALETTE[i].b);
}

Rgb scale(Rgb c, float f)
{
  return rgb((int)(c.r * f), (int)(c.g * f), (int)(c.b * f));
}

unsigned int pack(Rgb c)
{
  return (c.r << 16) | (c.g << 8) | c.b;
}

int lum(Rgb c)
{
  return (c.r * 30 + c.g * 59 + c.b * 11) / 100;
}

// Roughly the faction's map colour, to match a scheme against
Rgb map_colour(nc_color c)
{
  switch (c) {
    case c_red:     return rgb(150,  28,  30);
    case c_ltred:   return rgb(196,  60,  48);
    case c_green:   return rgb( 40, 104,  48);
    case c_ltgreen: return rgb( 84, 150,  64);
    case c_blue:    return rgb( 36,  64, 150);
    case c_ltblue:  return rgb( 66, 112, 196);
    case c_cyan:    return rgb( 30, 120, 130);
    case c_ltcyan:  return rgb( 80, 176, 190);
    case c_magenta: return rgb(128,  36, 132);
    case c_pink:    return rgb(186,  76, 156);
    case c_brown:   return rgb(124,  80,  36);
    case c_yellow:  return rgb(206, 166,  52);
    case c_ltgray:  return rgb(156, 156, 150);
    case c_dkgray:  return rgb( 40,  40,  46);
    case c_white:   return rgb(222, 218, 204);
    default:        return rgb(110, 110, 110);
  }
}

const Drawn_picture* own_logo(int motif)
{
  return drawn_picture("x_logo_" + std::to_string(motif));
}

// What a hand-drawn logo is like all in all
Rgb mean_colour(const Drawn_picture &p)
{
  int r = 0, g = 0, b = 0, n = 0;
  for (size_t i = 0; i < p.px.size(); i++) {
    unsigned int c = p.px[i];
    if ((c >> 24) < 128) continue;
    r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; n++;
  }
  return n ? rgb(r / n, g / n, b / n) : rgb(128, 128, 128);
}

// The motif's scheme whose field is nearest the faction's colour.  A hand-drawn logo
// keeps its own colours, so a field it would be lost on comes last
int nearest_scheme(int m, nc_color colour)
{
  Rgb want = map_colour(colour);
  const Drawn_picture* own = own_logo(m);
  Rgb ink = own ? mean_colour(*own) : want;
  int best = 0, best_d = 1 << 30;
  for (int s = 0; s < MOTIFS[m].nschemes; s++) {
    Rgb f = pal(MOTIFS[m].schemes[s][0]);
    int dr = f.r - want.r, dg = f.g - want.g, db = f.b - want.b;
    int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
    if (own && abs(f.r - ink.r) + abs(f.g - ink.g) + abs(f.b - ink.b) < 110) d += 1 << 24;
    if (d < best_d) {
      best_d = d;
      best = s;
    }
  }
  return best;
}

struct Design
{
  int motif;
  int scheme;
  int pattern;        // 0 plain, 1 ring, 2 studs, 3 darker half, 4 border band
  bool mirror;
};

// Every faction's design at once, so motifs aren't shared while any are left
Design design_for(History &h, int id)
{
  std::vector<bool> used(MOTIF_COUNT, false);
  Design d;
  d.motif = 0; d.scheme = 0; d.pattern = 0; d.mirror = false;
  for (int f = 0; f <= id && f < h.factions.size(); f++) {
    Hist_faction &fac = h.factions[f];
    unsigned int hs = name_hash(fac.name, fac.id);
    std::vector<int> pool = pool_for(fac.type);
// Mostly one of the kind's first few, sometimes anything in its pool
    int start = (hs % 100 < 70) ? (hs >> 8) % std::min(3, (int)pool.size()) :
                                  (hs >> 8) % pool.size();
    int m = -1;
    for (int k = 0; k < pool.size() && m < 0; k++) {
      int c = pool[(start + k) % pool.size()];
      if (!used[c]) m = c;
    }
    for (int k = 0; k < MOTIF_COUNT && m < 0; k++) {     // the kind's all taken
      int c = (hs + k) % MOTIF_COUNT;
      if (!used[c]) m = c;
    }
    if (m < 0) m = pool[start];
    used[m] = true;
    if (f == id) {
      d.motif = m;
      d.scheme = nearest_scheme(m, fac.color);
      unsigned int p = (hs >> 16) % 100;
      d.pattern = p < 50 ? 0 : p < 64 ? 1 : p < 76 ? 2 : p < 88 ? 3 : 4;
      d.mirror = ((hs >> 5) & 1) && MOTIFS[m].mirror_ok;
    }
  }
  return d;
}

// The motif as a 17 x 17 grid: 0 nothing, 1 ink, 2 accent
void motif_mask(int m, bool mirror, unsigned char mask[MS][MS])
{
  const Motif &mo = MOTIFS[m];
  int rows = 0, cols = 0;
  for (int r = 0; r < MS && mo.rows[r]; r++) {
    rows = r + 1;
    cols = std::max(cols, (int)std::string(mo.rows[r]).size());
  }
  int oy = (MS - rows) / 2, ox = (MS - cols) / 2;
  for (int y = 0; y < MS; y++) for (int x = 0; x < MS; x++) mask[y][x] = 0;
  for (int r = 0; r < rows; r++) {
    std::string row = mo.rows[r];
    for (int c = 0; c < row.size(); c++) {
      if (row[c] != 'X' && row[c] != 'o') continue;
      int x = ox + (mirror ? cols - 1 - c : c), y = oy + r;
      if (x >= 0 && x < MS && y >= 0 && y < MS) mask[y][x] = (row[c] == 'X') ? 1 : 2;
    }
  }
}

// The same in colours: the one drawn by hand as it is, else the built-in one in its scheme
void motif_colours(const Design &d, unsigned int motif[MS][MS])
{
  const Drawn_picture* own = own_logo(d.motif);
  const unsigned char* sc = MOTIFS[d.motif].schemes[d.scheme];
  unsigned char mask[MS][MS];
  motif_mask(d.motif, d.mirror, mask);
  for (int y = 0; y < MS; y++) {
    for (int x = 0; x < MS; x++) {
      if (own) motif[y][x] = (own->at(x, y) >> 24) < 128 ? 0 : MOTIF_INK | (own->at(x, y) & 0xFFFFFF);
      else if (!mask[y][x]) motif[y][x] = 0;
      else motif[y][x] = mask[y][x] == 2 ? MOTIF_ACCENT | pack(pal(sc[2])) : MOTIF_INK | pack(pal(sc[1]));
    }
  }
}

void draw_design(const Design &d, int px, int py, int k)
{
  const unsigned char* sc = MOTIFS[d.motif].schemes[d.scheme];
  Rgb base = pal(sc[0]), ink = pal(sc[1]);
  const Drawn_picture* own_motif = own_logo(d.motif);
  bool dark_ink = lum(own_motif ? mean_colour(*own_motif) : ink) < lum(base);
  const Drawn_picture* own_rim = drawn_picture("x_badge");
  unsigned int motif[MS][MS];
  motif_colours(d, motif);
  unsigned int px_out[G][G];
  bool solid[G][G];
  for (int y = 0; y < G; y++) {
    for (int x = 0; x < G; x++) {
      float dx = x - C, dy = y - C, r = sqrtf(dx * dx + dy * dy);
      unsigned int rim = own_rim ? own_rim->at(x, y) : 0;
      solid[y][x] = own_rim ? r <= 12.6f || (rim >> 24) > 127 : r <= 15.4f;
      if (!solid[y][x]) continue;
      if ((rim >> 24) > 127) {
        px_out[y][x] = rim & 0xFFFFFF;
        continue;
      }
      Rgb c;
      if (r > 14.6f) {
        c = rgb(40, 40, 46);                         // the outer edge
      } else if (r > 12.6f) {
// Silver rim, lit from the top left: three steps
        float light = r > 0 ? (-dx - dy) / (r * 1.414f) : 0;
        int v = light > 0.35f ? 226 : light > -0.35f ? 176 : 118;
        if (r < 13.3f) v -= 50;                      // the bevel's inner lip
        c = rgb(v, v, v + 6);
      } else {
// The field: glossy bands, lighter towards the top left
        float hx = x - 10.5f, hy = y - 9.5f;
        float t = sqrtf(hx * hx + hy * hy) / 19.0f;
        float f = t < 0.28f ? 1.22f : t < 0.55f ? 1.06f : t < 0.8f ? 0.92f : 0.78f;
        Rgb b = base;
        if (d.pattern == 3 && x > C) b = scale(base, 0.72f);
        c = scale(b, f);
        if (d.pattern == 1 && r > 11.2f && r <= 12.0f) c = scale(ink, 0.85f);
        if (d.pattern == 4 && r > 11.0f) c = scale(base, 0.6f);
        if (d.pattern == 2 && r > 10.6f && r <= 12.4f) {
          float a = atan2f(dy, dx);
          float step = 3.14159265f / 6;              // twelve studs
          float near_a = floorf(a / step + 0.5f) * step;
          float sx = C + 11.5f * cosf(near_a), sy = C + 11.5f * sinf(near_a);
          if ((x - sx) * (x - sx) + (y - sy) * (y - sy) <= 0.8f) c = scale(ink, 0.9f);
        }
      }
      px_out[y][x] = pack(c);
    }
  }
// The motif and its shadow, down and to the right
  for (int y = 0; y < MS; y++) {
    for (int x = 0; x < MS; x++) {
      if (!motif[y][x]) continue;
      int sx = MO + x + 1, sy = MO + y + 1;
      bool covered = (x + 1 < MS && y + 1 < MS && motif[y + 1][x + 1]);
      if (!covered && sx < G && sy < G && solid[sy][sx]) {
        px_out[sy][sx] = pack(scale(base, dark_ink ? 1.3f : 0.45f));
      }
    }
  }
  for (int y = 0; y < MS; y++) {
    for (int x = 0; x < MS; x++) {
      if (!motif[y][x]) continue;
// A touch of shading on the ink itself: lighter at the top
      unsigned int c = motif[y][x] & 0xFFFFFF;
      float light = own_motif || y < 6 ? 1.0f : y < 12 ? 0.94f : 0.88f;
      px_out[MO + y][MO + x] = pack(scale(rgb((c >> 16) & 255, (c >> 8) & 255, c & 255), light));
    }
  }
  tiles_sync();
  Pix P(px, py, px + G * k, py + G * k);
  for (int y = 0; y < G; y++) {
    for (int x = 0; x < G; x++) {
      if (solid[y][x]) P.rect(px + x * k, py + y * k, k, k, px_out[y][x]);
    }
  }
}

} // namespace

void draw_faction_emblem(History &h, int id, int px, int py, int size)
{
  drawn_update();
  if (id < 0 || id >= h.factions.size() || !pixel_screen_ok()) return;
  draw_design(design_for(h, id), px, py, std::max(1, size / G));
}

void faction_banner_design(History &h, int id, unsigned int &field, unsigned int motif[17][17])
{
  Design d = design_for(h, id);
  field = pack(pal(MOTIFS[d.motif].schemes[d.scheme][0]));
  motif_colours(d, motif);
}

// Test runs only ({emblems:k,copies}): every motif in each of its schemes;
// copies > 1 runs through the field patterns as well
void draw_emblem_gallery(int px, int py, int k, int copies)
{
  if (!pixel_screen_ok()) return;
  int cell = G * k + 2 * k;
  int bw = 0, bh = 0;
  tiles_buffer(bw, bh);
  int cols = std::max(1, (bw - px) / cell);
  int i = 0;
  for (int m = 0; m < MOTIF_COUNT; m++) {
    for (int s = 0; s < MOTIFS[m].nschemes; s++, i++) {
      Design d;
      d.motif = m;
      d.scheme = s;
      d.pattern = copies > 1 ? i % 5 : 0;
      d.mirror = false;
      draw_design(d, px + (i % cols) * cell, py + (i / cols) * cell, k);
    }
  }
}

std::string emblem_description(History &h, int id)
{
  if (id < 0 || id >= h.factions.size()) return "";
  Design d = design_for(h, id);
  const unsigned char* sc = MOTIFS[d.motif].schemes[d.scheme];
  std::string ink = PALETTE[sc[1]].word;
  std::string a = (std::string("aeiou").find(ink[0]) != std::string::npos) ? "an " : "a ";
  return a + ink + " " + MOTIFS[d.motif].name + " on " + PALETTE[sc[0]].word;
}
