#ifndef _DRAWN_H_
#define _DRAWN_H_

#include <string>
#include <vector>

/* Snakeskin: the hand-drawn tiles.  They're made in the editor on 629fm.com/admin/tiles; the game
 * asks the site for the pushed ones when it starts and once a minute, and uses each in place of its
 * own picture.  What it got is kept in tiles.cache for playing offline.  See drawn.cpp.
 */

struct Drawn_picture
{
  int w, h;
  std::vector<unsigned int> px;      // 0xAARRGGBB
  unsigned int at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0 : px[y * w + x]; }
};

// Once the tileset is loaded
void drawn_start();

// Puts in what has come since.  Only between frames: pictures handed out before are gone
void drawn_update();

// A drawing that isn't a cell of the tileset ("x_logo_6", "x_hull_skiff"...), NULL: there's none
const Drawn_picture* drawn_picture(const std::string &key);

// tiles.cpp: the cell of the tileset a name stands for ("id", or "id.bg" for the picture behind it),
// -1: none; and what to forget when cells have changed
int tile_cell(const std::string &key);
void tiles_changed();

// drawn_net.cpp: the HTTP status, 0 when nothing came.  etag: the one we have, then the one we got
int web_get(const std::string &url, std::string &etag, std::string &body);

#endif
