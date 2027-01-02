#ifndef _DRAWN_H_
#define _DRAWN_H_

#include <string>
#include <vector>

/* Snakeskin: the hand-drawn tiles, each in place of the game's own picture.  They're made in the
 * editor on 629fm.com/admin/tiles; GitHub puts the pushed ones in gfx/drawn.tiles and makes a build
 * (.github/workflows/tiles.yml).  The game itself never goes online.  See drawn.cpp.
 */

struct Drawn_picture
{
  int w, h;
  std::vector<unsigned int> px;      // 0xAARRGGBB
  unsigned int at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0 : px[y * w + x]; }
};

// Once the tileset is loaded
void drawn_load();

// A drawing that isn't a cell of the tileset ("x_logo_6", "x_hull_skiff"...), NULL: there's none
const Drawn_picture* drawn_picture(const std::string &key);

// tiles.cpp: the cell of the tileset a name stands for ("id", or "id.bg" for the picture behind it), -1: none
int tile_cell(const std::string &key);

// tiles.cpp: a picture drawn for one mob of data/custom ("m_12"): a tile of its own
void tile_own(const std::string &id, const std::vector<unsigned int> &px);

// tiles.cpp: a tile's picture at its own size, 24 x 24, for the chart's ground.  False without a tileset
const int TILE_ART = 24;
bool tile_art(const std::string &id, std::vector<unsigned int> &out);

#endif
