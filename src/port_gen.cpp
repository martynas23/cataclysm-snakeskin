#include "map.h"
#include "custom.h"
#include "game.h"
#include "rng.h"
#include "terrain.h"
#include "globals.h"
#include "world_terrain.h"
#include "worldmap.h"
#include <algorithm>
#include <cmath>

/* Snakeskin: every harbor laid out differently.
 *
 * The port mapgen specs (data/mapgen/port.map) give the coastline, turned to
 * face the sea.  randomize_port() keeps that shore and lays out the rest:
 * 1-2 piers per sea side that run out past the harbor's own submap into the
 * sea beyond (extend_piers; some wide, some with a T-head), a harbor office with the
 * job board, 1-3 more buildings (warehouse, house, shed), crate stacks on the
 * shore and a stone path from the office down to the water.
 */

namespace {

const int S = SUBMAP_SIZE;

struct Port_ctx
{
  Submap* sm;
  bool water[S][S];
  bool used[S][S];     // built on, or kept clear
  Terrain *dirt, *grass, *sand, *deep, *shallow, *wall, *floor, *door,
          *window, *pier, *counter, *path, *bed, *deep_fresh, *shallow_fresh;
  Furniture_type *board, *crate, *tall_crate, *chair, *table;
  Terrain* stairs = NULL;   // Snakeskin: some buildings get a floor above
  int upper_pct = 0;        // ...this often, by the size of the town
};

bool inb(int x, int y)
{
  return x >= 0 && y >= 0 && x < S && y < S;
}

void set_ter(Port_ctx &c, int x, int y, Terrain* t)
{
  if (inb(x, y) && t) c.sm->tiles[x][y].set_terrain(t);
}

void put_furn(Port_ctx &c, int x, int y, Furniture_type* f)
{
  if (inb(x, y) && f) c.sm->tiles[x][y].add_furniture(f, GAME.get_furniture_uid());
}

// Is this rectangle (plus a one-tile margin) all free land?
bool rect_free(Port_ctx &c, int x0, int y0, int w, int h)
{
  for (int x = x0 - 1; x <= x0 + w; x++) {
    for (int y = y0 - 1; y <= y0 + h; y++) {
      if (!inb(x, y)) return false;
      if (c.water[x][y] || c.used[x][y]) return false;
    }
  }
  return true;
}

// A building: walls, floor, a door on the side facing (fx, fy), windows
// Returns the door position.
Point building(Port_ctx &c, int x0, int y0, int w, int h, int fx, int fy,
               bool windows)
{
  for (int x = x0; x < x0 + w; x++) {
    for (int y = y0; y < y0 + h; y++) {
      bool edge = (x == x0 || y == y0 || x == x0 + w - 1 || y == y0 + h - 1);
      set_ter(c, x, y, edge ? c.wall : c.floor);
      c.used[x][y] = true;
    }
  }
// Door: on the wall nearest the point it should face, not in a corner
  int cx = x0 + w / 2, cy = y0 + h / 2;
  int dx = fx - cx, dy = fy - cy;
  Point door;
  if (abs(dx) * h > abs(dy) * w) {
    door = Point(dx > 0 ? x0 + w - 1 : x0, rng(y0 + 1, y0 + h - 2));
  } else {
    door = Point(rng(x0 + 1, x0 + w - 2), dy > 0 ? y0 + h - 1 : y0);
  }
  set_ter(c, door.x, door.y, c.door);
// Keep the step outside the door clear
  int ox = door.x + (door.x == x0 ? -1 : door.x == x0 + w - 1 ? 1 : 0);
  int oy = door.y + (door.y == y0 ? -1 : door.y == y0 + h - 1 ? 1 : 0);
  if (inb(ox, oy)) c.used[ox][oy] = true;
  if (windows) {
    for (int k = 0; k < (w + h) / 3; k++) {
      int x, y;
      if (one_in(2)) {
        x = rng(x0 + 1, x0 + w - 2);
        y = one_in(2) ? y0 : y0 + h - 1;
      } else {
        x = one_in(2) ? x0 : x0 + w - 1;
        y = rng(y0 + 1, y0 + h - 2);
      }
      if (Point(x, y) != door) set_ter(c, x, y, c.window);
    }
  }
  return door;
}

// Snakeskin: how often a building has an upper floor - none in a hamlet,
// most of them in a big town
int upper_chance(int pop)
{
  if (pop < 120) return 0;
  return std::min(65, 8 + (pop - 120) / 7);
}

// Snakeskin: stairs in an inside corner (clear floor, away from the door);
// Submap::generate_upper_floors builds the room above from them
void maybe_upstairs(Port_ctx &c, int x0, int y0, int w, int h, Point door)
{
  if (!c.stairs || w < 4 || h < 4 || rng(1, 100) > c.upper_pct) return;
  Point corner[4] = { Point(x0 + 1, y0 + 1), Point(x0 + w - 2, y0 + 1),
                      Point(x0 + 1, y0 + h - 2), Point(x0 + w - 2, y0 + h - 2) };
  int start = rng(0, 3);
  for (int k = 0; k < 4; k++) {
    Point p = corner[(start + k) % 4];
    if (!inb(p.x, p.y) || abs(p.x - door.x) + abs(p.y - door.y) <= 1) continue;
    Tile &t = c.sm->tiles[p.x][p.y];
    if (t.terrain != c.floor || t.furniture.is_real()) continue;
    t.items.clear();
    set_ter(c, p.x, p.y, c.stairs);
    return;
  }
}

// Try to place a w x h building somewhere free, near (nx, ny) if possible
bool place_building(Port_ctx &c, int w, int h, int nx, int ny, int &bx, int &by)
{
  int best = 9999;
  for (int tries = 0; tries < 300; tries++) {
    int x = rng(1, S - w - 1), y = rng(1, S - h - 1);
    if (!rect_free(c, x, y, w, h)) continue;
    int d = abs(x + w / 2 - nx) + abs(y + h / 2 - ny);
    if (d < best) {
      best = d;
      bx = x;
      by = y;
    }
  }
  return best < 9999;
}

// A straight stone path between two points, over land only
void lay_path(Port_ctx &c, Point a, Point b)
{
  int x = a.x, y = a.y;
  while (x != b.x || y != b.y) {
    if (abs(b.x - x) > abs(b.y - y)) x += (b.x > x) ? 1 : -1;
    else y += (b.y > y) ? 1 : -1;
    if (!inb(x, y) || c.water[x][y] || c.used[x][y]) continue;
    set_ter(c, x, y, c.path);
  }
}

// Piers are planned per harbor side from the harbor's world position, so the
// harbor submap and the open-sea submap beyond it build the same pier: the
// harbor from the shore to its edge, the sea submap on out from there.
struct Pier_lane
{
  int along;       // column (north/south sides) or row (east/west sides)
  int ext;         // tiles it runs on into the next submap
  bool wide, tee;
  int arm;
};

unsigned pier_hash(int wx, int wy, int dir, int k)
{
  unsigned h = 2166136261u;
  int v[4] = { wx, wy, dir, k };
  for (int i = 0; i < 4; i++) {
    h ^= (unsigned)v[i] * 2654435761u;
    h = (h << 13) | (h >> 19);
    h *= 16777619u;
  }
  return h ^ (h >> 15);
}

std::vector<Pier_lane> pier_plan(int wx, int wy, int dir, int sea_sides)
{
  std::vector<Pier_lane> ret;
  int count = (sea_sides == 1) ? 1 + pier_hash(wx, wy, dir, 0) % 2 : 1;
  for (int k = 0; k < count; k++) {
    unsigned h = pier_hash(wx, wy, dir, k + 1);
    Pier_lane l;
    if (count == 1) l.along = 7 + h % 11;           // 7..17
    else l.along = (k == 0) ? 4 + h % 5 : 15 + h % 6;   // 4..8, 15..20
    l.ext = 2 + (h >> 4) % 3;                        // 2..4
    l.wide = (h >> 8) % 3 == 0;
    l.tee = (h >> 10) % 2 == 0;
    l.arm = 2 + (h >> 12) % 2;
    ret.push_back(l);
  }
  return ret;
}

int opposite_dir(int d)
{
  return d == 1 ? 3 : d == 2 ? 4 : d == 3 ? 1 : 2;
}

// Tile 'depth' in from this submap's edge on side d (1 N, 2 E, 3 S, 4 W),
// at 'along' across that edge.
Point edge_tile(int d, int along, int depth)
{
  switch (d) {
    case 1:  return Point(along, depth);
    case 2:  return Point(S - 1 - depth, along);
    case 3:  return Point(along, S - 1 - depth);
    default: return Point(depth, along);
  }
}

bool is_water(Submap* sm, Point p)
{
  if (!inb(p.x, p.y)) return false;
  Terrain* t = sm->tiles[p.x][p.y].terrain;
  return t && t->has_flag(TF_WATER) && t->name != "wooden pier";
}

} // namespace

extern Worldmap* SUBMAP_GEN_MAP;
extern Point SUBMAP_GEN_POS;

// Snakeskin: water a harbor works from - the open sea, or a river you can sail
// up from it (world tile wx, wy)
static bool harbor_water(World_terrain* t, int wx, int wy)
{
  if (!t) return false;
  std::string n = t->get_data_name();
  if (n == "ocean") return true;
  return n == "river" && SUBMAP_GEN_MAP && SUBMAP_GEN_MAP->sea_river(wx, wy);
}

// Snakeskin: a river tile - a winding channel, not a league-wide lake.  It
// runs from the middle to the middle of every side that has water next door
// (river, sea, lake, pond, a bridge) or the harbor it serves; ~9 tiles of deep
// water with shallows and mud at the banks, flaring into an estuary at the
// sea and a basin at a harbor.  Every channel meets its side at the middle
// with the same width, so neighbouring river tiles join up.
void Submap::randomize_river(World_terrain* terrain[5])
{
  Terrain *deep = TERRAIN.lookup_name("deep water"),
          *shallow = TERRAIN.lookup_name("shallow water"),
          *mud = TERRAIN.lookup_name("mud"),
          *grass = TERRAIN.lookup_name("grass"),
          *tall = TERRAIN.lookup_name("tall grass"),
          *brush = TERRAIN.lookup_name("underbrush"),
          *tree = TERRAIN.lookup_name("tree"),
          *small = TERRAIN.lookup_name("small tree"),
          *sand = TERRAIN.lookup_name("beach sand"),
          *dry = TERRAIN.lookup_name("dry grass"),
          *pine = TERRAIN.lookup_name("pine tree");
  if (!deep || !shallow || !grass) return;
  int wx = SUBMAP_GEN_POS.x, wy = SUBMAP_GEN_POS.y;
// The banks take after the country round about
  bool sandy = false, piney = false;
  for (int d = 1; d <= 4; d++) {
    std::string n = terrain[d] ? terrain[d]->get_data_name() : "";
    if (n == "desert" || n == "beach" || n == "scrubland") sandy = true;
    if (n == "pine woods") piney = true;
  }
// Which sides the water runs to, and how it meets them
  const Point edge_mid[5] = { Point(12, 12), Point(12, 0), Point(24, 12), Point(12, 24),
                              Point(0, 12) };
  int kind[5] = { 0, 0, 0, 0, 0 };   // 1 river/lake/bridge, 2 the sea, 3 a harbor
  int nconn = 0;
  for (int d = 1; d <= 4; d++) {
    std::string n = terrain[d] ? terrain[d]->get_data_name() : "";
    if (n == "river" || n == "fresh water" || n == "pond" || n == "bridge") kind[d] = 1;
    else if (n == "ocean") kind[d] = 2;
    else if (n == "port") kind[d] = 3;
    if (kind[d]) nconn++;
  }
  Point mid(12 + (int)(pier_hash(wx, wy, 7, 1) % 3) - 1, 12 + (int)(pier_hash(wx, wy, 7, 2) % 3) - 1);
  std::vector<float> best(S * S, 999.0f);     // distance to the channel, less its half-width
  for (int d = 1; d <= 4; d++) {
    if (!kind[d]) continue;
    float wig = (float)((int)(pier_hash(wx, wy, d, 3) % 7) - 3);     // meander
    float wid = (float)(pier_hash(wx, wy, d, 4) % 3) * 0.5f;          // wider mid-run
    float ax = mid.x + 0.5f, ay = mid.y + 0.5f;
    float bx = edge_mid[d].x + 0.5f, by = edge_mid[d].y + 0.5f;
    float px = -(by - ay), py = bx - ax;                               // across the run
    float pl = std::sqrt(px * px + py * py);
    if (pl > 0) { px /= pl; py /= pl; }
    for (int k = 0; k <= 48; k++) {
      float t = k / 48.0f;
      float bend = wig * std::sin(t * 3.14159f);
      float cx = ax + (bx - ax) * t + px * bend, cy = ay + (by - ay) * t + py * bend;
      float hw = 4.5f + wid * std::sin(t * 3.14159f);
      if (kind[d] == 2) hw += 7.0f * t * t;          // an estuary
      if (kind[d] == 3) hw += 5.0f * t * t;          // the harbor's basin
      for (int x = 0; x < S; x++) {
        for (int y = 0; y < S; y++) {
          float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
          float v = std::sqrt(dx * dx + dy * dy) - hw;
          if (v < best[x * S + y]) best[x * S + y] = v;
        }
      }
    }
  }
// A spring or a dead end: a pool in the middle; no water next door: a pond
  if (nconn <= 1) {
    for (int x = 0; x < S; x++) {
      for (int y = 0; y < S; y++) {
        float dx = x + 0.5f - (mid.x + 0.5f), dy = y + 0.5f - (mid.y + 0.5f);
        float v = std::sqrt(dx * dx + dy * dy) - 5.5f;
        if (v < best[x * S + y]) best[x * S + y] = v;
      }
    }
  }
  for (int x = 0; x < S; x++) {
    for (int y = 0; y < S; y++) {
      Tile &t = tiles[x][y];
      t.furniture = Furniture();
      t.items.clear();
      unsigned h = pier_hash(wx * 31 + x, wy * 17 + y, 9, 5);
      float v = best[x * S + y] + ((int)(h % 5) - 2) * 0.18f;     // ragged banks
      Terrain* ter;
      if (v <= 0.0f) {
        ter = deep;
      } else if (v <= 1.4f) {
        ter = shallow;
      } else if (v <= 2.4f && mud && h % 3 == 0) {
        ter = mud;
      } else if (sandy) {
        ter = (h % 4 == 0 && dry) ? dry : sand ? sand : grass;
      } else {
        int r = h % 100;
        ter = (r < 52) ? grass : (r < 72 && tall) ? tall : (r < 80 && brush) ? brush :
              (r < 88 && small) ? small : (piney && pine) ? pine : tree ? tree : grass;
      }
      t.set_terrain(ter);
    }
  }
}

// An open-sea submap next to a harbor: carry the harbor's piers on out.
void Submap::extend_piers(World_terrain* terrain[5])
{
  Worldmap* map = SUBMAP_GEN_MAP;
  Terrain* pier = TERRAIN.lookup_name("wooden pier");
  if (!map || !pier) return;
  const int dx[5] = { 0, 0, 1, 0, -1 }, dy[5] = { 0, -1, 0, 1, 0 };
  for (int d = 1; d <= 4; d++) {
    if (!terrain[d] || terrain[d]->get_data_name() != "port") continue;
    int px = SUBMAP_GEN_POS.x + dx[d], py = SUBMAP_GEN_POS.y + dy[d];
    int sides = 0;
    for (int k = 1; k <= 4; k++) {
      Worldmap_tile* t = map->get_tile(px + dx[k], py + dy[k]);
      if (t && harbor_water(t->terrain, px + dx[k], py + dy[k])) sides++;
    }
    int side = opposite_dir(d);          // the harbor's side that faces us
    std::vector<Pier_lane> plan = pier_plan(px, py, side, sides);
    for (int i = 0; i < plan.size(); i++) {
      Pier_lane &l = plan[i];
      int last = -1;
      for (int e = 0; e < l.ext; e++) {
        Point p = edge_tile(d, l.along, e);
        if (!is_water(this, p)) break;
        tiles[p.x][p.y].set_terrain(pier);
        if (l.wide) {
          Point q = edge_tile(d, l.along + 1, e);
          if (is_water(this, q)) tiles[q.x][q.y].set_terrain(pier);
        }
        last = e;
      }
      if (l.tee && last >= 1) {
        for (int k = -l.arm; k <= l.arm + (l.wide ? 1 : 0); k++) {
          Point q = edge_tile(d, l.along + k, last);
          if (is_water(this, q)) tiles[q.x][q.y].set_terrain(pier);
        }
      }
    }
  }
}

namespace {

// Snakeskin: a churchyard - a fenced plot with rows of graves (one row in
// two; the rows between are for walking), as full as the years the place
// stood; the islanders bury their dead in the empty plots (burial.cpp).
// face: where the gate should look.  ruined: the fence broken in places.
bool churchyard(Port_ctx &c, Point face, int years, bool ruined)
{
  Terrain *fence = TERRAIN.lookup_name("churchyard fence"),
          *plot = TERRAIN.lookup_name("grave plot"),
          *grave = TERRAIN.lookup_name("grave");
  if (!fence || !plot || !grave || !c.path) return false;
// Biggest that fits: three rows of plots, then two, then one
  const int sizes[6][2] = { {9, 8}, {8, 8}, {9, 6}, {7, 6}, {6, 6}, {6, 5} };
  int gw = 0, gh = 0, gx = -1, gy = -1;
  bool placed = false;
  for (int k = 0; k < 6 && !placed; k++) {
    gw = sizes[k][0];
    gh = sizes[k][1];
    placed = place_building(c, gw, gh, S - 1 - face.x, S - 1 - face.y, gx, gy);
  }
  if (!placed) return false;
// The gate: the middle of the side facing `face`
  int cx = gx + gw / 2, cy = gy + gh / 2;
  int dx = face.x - cx, dy = face.y - cy;
  Point gate = (abs(dx) * gh > abs(dy) * gw) ?
               Point(dx > 0 ? gx + gw - 1 : gx, cy) :
               Point(cx, dy > 0 ? gy + gh - 1 : gy);
  std::vector<Point> plots;
  for (int x = gx; x < gx + gw; x++) {
    for (int y = gy; y < gy + gh; y++) {
      c.used[x][y] = true;
      bool edge = (x == gx || y == gy || x == gx + gw - 1 || y == gy + gh - 1);
      c.sm->tiles[x][y].furniture = Furniture();
      c.sm->tiles[x][y].items.clear();
      if (edge) {
        bool broken = ruined && one_in(4);
        set_ter(c, x, y, Point(x, y) == gate ? (ruined ? c.grass : c.path) :
                         broken ? (one_in(2) ? c.grass : c.dirt) : fence);
      } else if ((y - gy) % 2 == 1 && y < gy + gh - 2) {
        set_ter(c, x, y, plot);
        plots.push_back(Point(x, y));
      } else {
        set_ter(c, x, y, one_in(4) ? c.dirt : c.grass);
      }
    }
  }
  if (gate.x == gx || gate.x == gx + gw - 1) {
// A side gate opens on the rows' ends: keep a walk down that side clear
    int wx = (gate.x == gx) ? gx + 1 : gx + gw - 2;
    for (int y = gy + 1; y < gy + gh - 1; y++) {
      set_ter(c, wx, y, c.grass);
    }
    for (int i = (int)plots.size() - 1; i >= 0; i--) {
      if (plots[i].x == wx) plots.erase(plots.begin() + i);
    }
  }
// The dead of the years gone by, filling the rows from the far end
  int full = (int)plots.size() * std::min(85, 15 + years) / 100;
  std::vector<Point> order = plots;
  for (int i = 1; i < order.size(); i++) {   // farthest row from the gate first
    for (int j = i; j > 0 && rl_dist(order[j], gate) > rl_dist(order[j - 1], gate); j--) {
      std::swap(order[j], order[j - 1]);
    }
  }
  for (int i = 0; i < full && i < order.size(); i++) {
    set_ter(c, order[i].x, order[i].y, grave);
  }
  if (!ruined) lay_path(c, gate, face);
  return true;
}

void stock_crates(Port_ctx &c);            // Snakeskin: below
void lock_door(Port_ctx &c, Point door);

// Snakeskin: a big harbor shows its colours - an avenue of banners before
// the office door (a pair from 250 people, two pairs from 500) and, from 500,
// a great flag on a tall pole beside it, its 2 x 2 cloth flying up and to the
// right of the pole over open ground
// Snakeskin: the settlement (standing or fallen) this submap belongs to, or -1
int gen_settlement()
{
  if (!SUBMAP_GEN_MAP) return -1;
  History &h = SUBMAP_GEN_MAP->history;
  int s = SUBMAP_GEN_MAP->footprint_settlement(SUBMAP_GEN_POS.x, SUBMAP_GEN_POS.y);
  for (int i = 0; s < 0 && i < h.settlements.size(); i++) {
    if (h.settlements[i].pos == SUBMAP_GEN_POS) s = i;
  }
  return s < (int)h.settlements.size() ? s : -1;
}

// What each kind of people build with: walls and floors.  Settlers keep to
// wood, congregations to stone
void faction_materials(Port_ctx &c, int type)
{
  const char* walls[FACTION_MAX]  = { NULL, "concrete wall", "stone wall", "brick wall",
                                      "mudbrick wall", "canvas wall", "plaster wall", "sheet metal wall" };
  const char* floors[FACTION_MAX] = { NULL, "concrete floor", "flagstone floor", NULL,
                                      "clay floor", "clay floor", "tiled floor", "concrete floor" };
  if (type < 0 || type >= FACTION_MAX) return;
  Terrain* w = walls[type] ? TERRAIN.lookup_name(walls[type]) : NULL;
  Terrain* f = floors[type] ? TERRAIN.lookup_name(floors[type]) : NULL;
  if (w) c.wall = w;
  if (f) c.floor = f;
}

// A rug on a bandit's or a nomad's floor, in the middle of the room
void lay_rug(Port_ctx &c, int bx, int by, int w, int h)
{
  Terrain* rug = TERRAIN.lookup_name("woven rug");
  if (!rug || w < 5 || h < 5) return;
  int rw = std::min(w - 4, 4), rh = std::min(h - 4, 3);
  int x0 = bx + (w - rw) / 2, y0 = by + (h - rh) / 2;
  for (int x = x0; x < x0 + rw; x++) {
    for (int y = y0; y < y0 + rh; y++) {
      if (c.sm->tiles[x][y].terrain == c.floor) set_ter(c, x, y, rug);
    }
  }
}

void harbor_banners(Port_ctx &c, Point door, int bx, int by, int ow, int oh, int pop)
{
  Terrain* banner = TERRAIN.lookup_name("faction banner");
  Terrain* great = TERRAIN.lookup_name("great flag");
  Terrain* standard = TERRAIN.lookup_name("faction standard");
  if (pop >= 500 && standard) banner = standard;    // steel poles at a big harbor
  if (!banner || pop < 250) return;
  auto is_path = [&](int x, int y) {
    return inb(x, y) && c.sm->tiles[x][y].terrain == c.path;
  };
  auto free_land = [&](int x, int y) {
    return inb(x, y) && !c.water[x][y] && !c.used[x][y] && !is_path(x, y) &&
           !c.sm->tiles[x][y].furniture.is_real();
  };
// Which way the door looks, and across it
  int ox = (door.x == bx) ? -1 : (door.x == bx + ow - 1) ? 1 : 0;
  int oy = (ox != 0) ? 0 : (door.y == by) ? -1 : 1;
  int qx = oy, qy = ox;                     // across
  std::vector<Point> put;
  int rows = pop >= 500 ? 2 : 1;
  for (int k = 0; k < rows; k++) {
    for (int side = -1; side <= 1; side += 2) {
      int x = door.x + ox * (1 + 2 * k) + qx * side * 2;
      int y = door.y + oy * (1 + 2 * k) + qy * side * 2;
      if (!free_land(x, y)) continue;
      put.push_back(Point(x, y));
      set_ter(c, x, y, banner);
      c.used[x][y] = true;
    }
  }
// The great flag: free land 2-6 from the door, nothing standing where its
// cloth flies, no banner under it
  if (pop < 500 || !great) return;
  int best = -999, fx = -1, fy = -1;
  for (int x = 1; x < S - 3; x++) {
    for (int y = 3; y < S - 1; y++) {
      int d = std::max(abs(x - door.x), abs(y - door.y));
      if (d < 2 || d > 6 || !free_land(x, y)) continue;
      bool clash = false;
      for (int i = 0; i < put.size(); i++) {
        int dx = put[i].x - x, dy = put[i].y - y;
        if (dx >= -1 && dx <= 3 && dy >= -3 && dy <= 1) clash = true;
      }
      if (clash) continue;
// Where the cloth flies: open ground or water, no building, nothing standing
      bool blocked = false;
      for (int ax = 1; ax <= 2; ax++) {
        for (int ay = 1; ay <= 2; ay++) {
          Tile &t = c.sm->tiles[x + ax][y - ay];
          if (t.terrain == c.wall || t.terrain == c.door || t.terrain == c.window ||
              t.terrain == banner || t.furniture.is_real() ||
              (t.terrain && t.terrain->movecost == 0 && !c.water[x + ax][y - ay])) {
            blocked = true;
          }
        }
      }
      if (blocked) continue;
      int score = 0;
      for (int ax = 1; ax <= 2; ax++) {
        for (int ay = 1; ay <= 2; ay++) {
          if (!c.used[x + ax][y - ay]) score += 2;
          if (c.water[x + ax][y - ay]) score += 1;       // over the water's fine
        }
      }
      score -= d;
      if (score > best) { best = score; fx = x; fy = y; }
    }
  }
  if (fx >= 0) {
    set_ter(c, fx, fy, great);
    c.used[fx][fy] = true;
  }
}
} // namespace

void Submap::randomize_port(World_terrain* terrain[5])
{
  Port_ctx c;
  c.sm = this;
  c.dirt = TERRAIN.lookup_name("dirt");
  c.grass = TERRAIN.lookup_name("grass");
  c.sand = TERRAIN.lookup_name("beach sand");
  c.deep = TERRAIN.lookup_name("deep salt water");
  c.shallow = TERRAIN.lookup_name("shallow salt water");
  c.deep_fresh = TERRAIN.lookup_name("deep water");
  c.shallow_fresh = TERRAIN.lookup_name("shallow water");
  c.wall = TERRAIN.lookup_name("wood wall");
  c.floor = TERRAIN.lookup_name("wood floor");
  c.door = TERRAIN.lookup_name("closed door");
  c.window = TERRAIN.lookup_name("window");
  c.pier = TERRAIN.lookup_name("wooden pier");
  c.counter = TERRAIN.lookup_name("counter");
  c.path = TERRAIN.lookup_name("stone path");
  c.bed = TERRAIN.lookup_name("bed");
  c.board = FURNITURE_TYPES.lookup_name("job board");
  c.crate = FURNITURE_TYPES.lookup_name("crate");
  c.tall_crate = FURNITURE_TYPES.lookup_name("tall crate");
  c.chair = FURNITURE_TYPES.lookup_name("wood chair");
  c.table = FURNITURE_TYPES.lookup_name("table");
  if (!c.dirt || !c.deep || !c.wall || !c.floor || !c.door || !c.pier ||
      !c.board) {
    return;
  }
  int home = gen_settlement();                // Snakeskin: built as its people build
  int home_type = home < 0 ? -1 : SUBMAP_GEN_MAP->history.factions[
                  SUBMAP_GEN_MAP->history.settlements[home].faction].type;
  faction_materials(c, home_type);
// 0. Snakeskin: a river side - a basin where the river's channel comes in
// (randomize_river widens to meet it), deep at the edge and shelving in
  {
    const int bdx[5] = { 0, 0, 1, 0, -1 }, bdy[5] = { 0, -1, 0, 1, 0 };
    for (int d = 1; d <= 4; d++) {
      if (!terrain[d] || terrain[d]->get_data_name() != "river") continue;
      if (!harbor_water(terrain[d], SUBMAP_GEN_POS.x + bdx[d], SUBMAP_GEN_POS.y + bdy[d])) continue;
      for (int along = 2; along <= S - 3; along++) {
        int off = abs(along - S / 2);
        int depth = (off <= 6) ? 4 : (off <= 8) ? 3 : (off <= 9) ? 2 : 1;
        for (int k = 0; k < depth; k++) {
          Point p = edge_tile(d, along, k);
          Terrain* w = (k < depth - 1 || depth == 1) ? c.deep_fresh : c.shallow_fresh;
          if (w) set_ter(c, p.x, p.y, w);
        }
      }
    }
  }
// 1. Strip what the template built; keep the land and the sea
  for (int x = 0; x < S; x++) {
    for (int y = 0; y < S; y++) {
      Tile &t = tiles[x][y];
      std::string n = t.terrain ? t.terrain->name : "";
      t.furniture = Furniture();
      if (n == "wooden pier") {
        set_ter(c, x, y, c.deep);
      } else if (n == "wood wall" || n == "wood floor" || n == "closed door" ||
                 n == "window" || n == "counter" || n == "stockade fence" ||
                 n == "stone path") {
        set_ter(c, x, y, one_in(3) ? c.grass : c.dirt);
      }
      c.water[x][y] = t.terrain && t.terrain->has_flag(TF_WATER);
      c.used[x][y] = false;
    }
  }
// 2. Piers: planned ones on each sea side, from the shore out past the edge
// of the submap (extend_piers builds the rest in the sea next door)
  std::vector<Point> roots;
  int sea_sides = 0;
  const int sdx[5] = { 0, 0, 1, 0, -1 }, sdy[5] = { 0, -1, 0, 1, 0 };
  bool wside[5] = { false, false, false, false, false };
  for (int d = 1; d <= 4; d++) {
    wside[d] = harbor_water(terrain[d], SUBMAP_GEN_POS.x + sdx[d], SUBMAP_GEN_POS.y + sdy[d]);
    if (wside[d]) sea_sides++;
  }
  for (int d = 1; d <= 4 && SUBMAP_GEN_MAP; d++) {
    if (!wside[d]) continue;
    std::vector<Pier_lane> plan = pier_plan(SUBMAP_GEN_POS.x, SUBMAP_GEN_POS.y,
                                            d, sea_sides);
    for (int i = 0; i < plan.size(); i++) {
      Pier_lane &l = plan[i];
      if (!c.water[edge_tile(d, l.along, 0).x][edge_tile(d, l.along, 0).y]) continue;
      int shore = 0;
      while (shore < S && c.water[edge_tile(d, l.along, shore).x]
                                 [edge_tile(d, l.along, shore).y]) {
        shore++;
      }
      if (shore >= S) continue;              // no land along this lane
      for (int t = 0; t < shore; t++) {
        Point p = edge_tile(d, l.along, t);
        set_ter(c, p.x, p.y, c.pier);
        c.used[p.x][p.y] = true;
        if (l.wide) {
          Point q = edge_tile(d, l.along + 1, t);
          if (inb(q.x, q.y) && c.water[q.x][q.y]) {
            set_ter(c, q.x, q.y, c.pier);
            c.used[q.x][q.y] = true;
          }
        }
      }
      Point root = edge_tile(d, l.along, shore);
      c.used[root.x][root.y] = true;
      roots.push_back(root);
    }
  }
// No sea side (or no plan fitted): short piers wherever there's water
  int want = roots.empty() ? rng(1, 3) : 0;
  for (int tries = 0; tries < 400 && roots.size() < want; tries++) {
    int x = rng(1, S - 2), y = rng(1, S - 2);
    if (c.water[x][y]) continue;
    const int ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
    int d = rng(0, 3);
    int run = 0;
    while (run < 12 && inb(x + ddx[d] * (run + 1), y + ddy[d] * (run + 1)) &&
           c.water[x + ddx[d] * (run + 1)][y + ddy[d] * (run + 1)]) {
      run++;
    }
    if (run < 5) continue;
    bool close_by = false;
    for (int r = 0; r < roots.size(); r++) {
      close_by = close_by || rl_dist(roots[r], Point(x, y)) < 5;
    }
    if (close_by) continue;
    roots.push_back(Point(x, y));
    int len = std::min(run - 1, (int)rng(4, 9));
    bool wide = one_in(3);
    for (int k = 1; k <= len; k++) {
      int px = x + ddx[d] * k, py = y + ddy[d] * k;
      set_ter(c, px, py, c.pier);
      c.used[px][py] = true;
      if (wide) {
        int qx = px + ddy[d], qy = py + ddx[d];     // the tile beside it
        if (inb(qx, qy) && c.water[qx][qy]) {
          set_ter(c, qx, qy, c.pier);
          c.used[qx][qy] = true;
        }
      }
    }
    if (one_in(2)) {                     // a T at the end
      int ex = x + ddx[d] * len, ey = y + ddy[d] * len;
      int arm = rng(2, 3);
      for (int k = -arm; k <= arm; k++) {
        int qx = ex + ddy[d] * k, qy = ey + ddx[d] * k;
        if (inb(qx, qy) && c.water[qx][qy]) {
          set_ter(c, qx, qy, c.pier);
          c.used[qx][qy] = true;
        }
      }
    }
    c.used[x][y] = true;                 // keep the pier's foot clear
  }
  Point root = roots.empty() ? Point(S / 2, S / 2) : roots[0];
// 2b. Snakeskin: keep the ground inside each gate wall_settlement will make
// clear of buildings (they were built across it), and note the population
  bool gate_side[5] = { false, false, false, false, false };
  for (int d = 1; d <= 4; d++) {
    if (!terrain[d] || terrain[d]->has_flag(WTF_WATER)) continue;
    std::string nn = terrain[d]->get_data_name();
    if (nn == "port" || nn == "village" || nn == "ocean") continue;
    gate_side[d] = true;
  }
  auto gate_keep = [&](bool on) {
    for (int d = 1; d <= 4; d++) {
      if (!gate_side[d]) continue;
      for (int along = S / 2 - 2; along <= S / 2 + 2; along++) {
        for (int k = 0; k <= 3; k++) {
          Point g = edge_tile(d, along, k);
          if (inb(g.x, g.y) && !c.water[g.x][g.y]) c.used[g.x][g.y] = on;
        }
      }
    }
  };
  gate_keep(true);
  int pop = 0;
  if (SUBMAP_GEN_MAP) {
    History &hh = SUBMAP_GEN_MAP->history;
    for (int s2 = 0; s2 < hh.settlements.size(); s2++) {
      if (hh.settlements[s2].state == SETTLEMENT_ALIVE && hh.settlements[s2].pos == SUBMAP_GEN_POS) {
        pop = hh.settlements[s2].population;
      }
    }
  }
  c.stairs = TERRAIN.lookup_name("stairs up");
  c.upper_pct = upper_chance(pop);
// 3. The harbor office, near the first pier, with the job board inside
  int bx = -1, by = -1;
  int ow = rng(7, 10), oh = rng(5, 7);
  bool office = place_building(c, ow, oh, root.x, root.y, bx, by);
  if (!office) {
    ow = 6; oh = 5;
    office = place_building(c, ow, oh, root.x, root.y, bx, by);
  }
  Point office_door = root;
  if (office) {
    office_door = building(c, bx, by, ow, oh, root.x, root.y, true);
// A counter across the room, the board on the back wall, a chair or two
    int cy = by + oh / 2;
    for (int x = bx + 2; x < bx + ow - 2 && c.counter; x++) {
      if (one_in(4)) continue;
      set_ter(c, x, cy, c.counter);
    }
    int jx = bx + rng(1, ow - 2), jy = (office_door.y > cy) ? by + 1 : by + oh - 2;
    if (Point(jx, jy) != office_door) {
      set_ter(c, jx, jy, c.floor);
      put_furn(c, jx, jy, c.board);
    }
    if (c.chair) put_furn(c, bx + 1, (jy == by + 1) ? by + oh - 2 : by + 1, c.chair);
    lay_path(c, office_door, root);
    if (pop >= 250) {                     // the harbormaster lives above
      int keep = c.upper_pct;
      c.upper_pct = 100;
      maybe_upstairs(c, bx, by, ow, oh, office_door);
      c.upper_pct = keep;
    }
  } else {
    put_furn(c, root.x, root.y, c.board);    // no room: a board by the pier
  }
// 3b. Snakeskin: the churchyard, before the other buildings take the room
// (bandit lairs keep none)
  if (SUBMAP_GEN_MAP) {
    History &h = SUBMAP_GEN_MAP->history;
    int sid = -1;
    for (int s = 0; s < h.settlements.size(); s++) {
      if (h.settlements[s].state == SETTLEMENT_ALIVE &&
          h.settlements[s].pos == SUBMAP_GEN_POS) sid = s;
    }
    if (sid >= 0 && office) {
      harbor_banners(c, office_door, bx, by, ow, oh, h.settlements[sid].population);
    }
    if (sid >= 0 && h.factions[h.settlements[sid].faction].type == FACTION_BANDITS) sid = -1;
    if (sid >= 0) {
      churchyard(c, office_door, h.present_year - h.settlements[sid].founded, false);
    }
  }
// 4. More buildings: warehouse, house, shed.  Snakeskin: always a storeroom
// (first, while there's room), then homes for the
// people who live here - a harbor with no village round it was two huts for
// ninety people
  int homes = std::min(5, pop / 30);
  int more = rng(1, 3) + homes;
  for (int b = 0; b < more; b++) {
    int kind = (b == 0) ? 0 : (b <= homes) ? 1 : rng(0, 2);   // a storeroom first
    int w = kind == 0 ? rng(7, 9) : kind == 1 ? rng(5, 7) : rng(4, 5);
    int h = kind == 0 ? rng(5, 7) : kind == 1 ? rng(4, 6) : rng(4, 5);
    int x, y;
    if (!place_building(c, w, h, rng(0, S - 1), rng(0, S - 1), x, y)) continue;
    Point door = building(c, x, y, w, h, root.x, root.y, kind != 0);
    bool storeroom = (kind == 0);                   // a warehouse: locked
    for (int k = 0; k < w * h / 6; k++) {
      int ix = rng(x + 1, x + w - 2), iy = rng(y + 1, y + h - 2);
      if (Point(ix, iy) == door) continue;
      if (abs(ix - door.x) + abs(iy - door.y) <= 1) continue;
      if (kind == 1) {
        if (k == 0 && c.bed) set_ter(c, ix, iy, c.bed);
        else if (k == 1 && c.table) put_furn(c, ix, iy, c.table);
      } else {
        put_furn(c, ix, iy, one_in(3) ? c.tall_crate : c.crate);
      }
    }
    lay_path(c, door, office_door);
    if (storeroom) lock_door(c, door);
    if (kind != 2) maybe_upstairs(c, x, y, w, h, door);   // not sheds
  }
// A path from each gate to the office
  gate_keep(false);
  for (int d = 1; d <= 4; d++) {
    if (gate_side[d]) lay_path(c, edge_tile(d, S / 2, 0), office_door);
  }
  gate_keep(true);
// 5. Crates stacked on the shore by the piers
  for (int r = 0; r < roots.size(); r++) {
    int n = rng(1, 4);
    for (int k = 0; k < 20 && n > 0; k++) {
      int x = roots[r].x + rng(-2, 2), y = roots[r].y + rng(-2, 2);
      if (!inb(x, y) || c.water[x][y] || c.used[x][y]) continue;
      if (tiles[x][y].furniture.is_real()) continue;
      put_furn(c, x, y, one_in(3) ? c.tall_crate : c.crate);
      c.used[x][y] = true;
      n--;
    }
  }
  stock_crates(c);
}

// Snakeskin: the ruins where a harbor stood keep its churchyard - the graves
// of the years it lasted, the fence gone in places, the empty plots empty.
void Submap::ruin_churchyard()
{
  if (!SUBMAP_GEN_MAP) return;
  History &h = SUBMAP_GEN_MAP->history;
  int sid = -1;
  for (int s = 0; s < h.settlements.size(); s++) {
    if (h.settlements[s].state != SETTLEMENT_ALIVE && h.settlements[s].pos == SUBMAP_GEN_POS &&
        !h.resettled(s) && h.factions[h.settlements[s].faction].type != FACTION_BANDITS) {
      sid = s;
    }
  }
  if (sid < 0) return;
  Port_ctx c;
  c.sm = this;
  c.dirt = TERRAIN.lookup_name("dirt");
  c.grass = TERRAIN.lookup_name("grass");
  c.path = TERRAIN.lookup_name("stone path");
  if (!c.dirt || !c.grass) return;
  for (int x = 0; x < S; x++) {
    for (int y = 0; y < S; y++) {
      Tile &t = tiles[x][y];
      std::string n = t.terrain ? t.terrain->name : "";
      c.water[x][y] = t.terrain && t.terrain->has_flag(TF_WATER);
// Anything open will do (rubble and weeds get cleared); not standing walls
      c.used[x][y] = !t.terrain || t.terrain->movecost == 0 || t.furniture.is_real();
    }
  }
  int years = std::max(0, h.settlements[sid].ended - h.settlements[sid].founded);
  churchyard(c, Point(S / 2, S / 2), years, true);
}
// Harbors and villages get a stockade along every side that faces open land
// (not the sea, not more of the settlement), with a gate in the middle and a
// guard post either side of it.
void Submap::wall_settlement(World_terrain* terrain[5])
{
  Terrain* fence = TERRAIN.lookup_name("stockade fence");
  Terrain* path = TERRAIN.lookup_name("stone path");
  Terrain* banner = TERRAIN.lookup_name("faction banner");
  Terrain* pennant = TERRAIN.lookup_name("faction pennant");
  Terrain* standard = TERRAIN.lookup_name("faction standard");
  if (!fence) {
    return;
  }
// Snakeskin: the wall is as strong as the place: a stockade for a small one,
// a log palisade once it has walls worth the name (defense 15+) or 200
// people, stone (and a second pair of guards at each gate) at defense 40+
// or 500 people
  bool towers = false;
  int pop = 1000;                        // unknown: guard it fully
  if (SUBMAP_GEN_MAP) {
    History &h = SUBMAP_GEN_MAP->history;
    int s = SUBMAP_GEN_MAP->footprint_settlement(SUBMAP_GEN_POS.x, SUBMAP_GEN_POS.y);
    for (int i = 0; s < 0 && i < h.settlements.size(); i++) {
      if (h.settlements[i].state == SETTLEMENT_ALIVE && h.settlements[i].pos == SUBMAP_GEN_POS) s = i;
    }
    if (s >= 0 && s < h.settlements.size()) {
      Hist_settlement &set = h.settlements[s];
      pop = set.population;
      Terrain* palisade = TERRAIN.lookup_name("log palisade");
      Terrain* stone = TERRAIN.lookup_name("stone wall");
      if ((set.defense >= 40 || set.population >= 500) && stone) {
        fence = stone;
        towers = true;
      } else if ((set.defense >= 15 || set.population >= 200) && palisade) {
        fence = palisade;
        int ft = h.factions[set.faction].type;         // Snakeskin: or what they build with
        const char* own = ft == FACTION_BANDITS ? "mudbrick wall" : ft == FACTION_MILITARY ? "concrete wall" :
                          ft == FACTION_TRADERS ? "brick wall" :
                          ft == FACTION_MACHINISTS ? "sheet metal wall" : NULL;
        Terrain* o = own ? TERRAIN.lookup_name(own) : NULL;
        if (o) fence = o;
      }
    }
  }
  for (int dir = 1; dir <= 4; dir++) {
    World_terrain* n = terrain[dir];
    if (!n || n->has_flag(WTF_WATER)) continue;
    std::string nn = n->get_data_name();
    if (nn == "port" || nn == "village" || nn == "ocean") continue;
    for (int k = 0; k < S; k++) {
      int x = (dir == 2) ? S - 1 : (dir == 4) ? 0 : k;
      int y = (dir == 1) ? 0 : (dir == 3) ? S - 1 : k;
      Tile &t = tiles[x][y];
      if (!t.terrain || t.terrain->has_flag(TF_WATER)) continue;
      bool gate = (k >= S / 2 - 1 && k <= S / 2 + 1);
      if (gate) {
        if (path) t.set_terrain(path);
        t.furniture = Furniture();
        continue;
      }
      t.set_terrain(fence);
      t.furniture = Furniture();
// Snakeskin: the faction's banners stand in the wall either side of the gate;
// a small place puts up one pennant at some of its gates
      if (k == S / 2 - 2 || k == S / 2 + 2) {
        unsigned gh = pier_hash(SUBMAP_GEN_POS.x, SUBMAP_GEN_POS.y, dir, 11);
        if (pop >= 150) {
          Terrain* b = (towers && standard) ? standard : banner;   // steel by stone walls
          if (b) t.set_terrain(b);
        } else if (pennant && gh % (pop < 40 ? 3 : 2) == 0 &&
                   (k == S / 2 - 2) == ((gh >> 4) & 1)) {
          t.set_terrain(pennant);
        }
      }
    }
// Posts just inside the gate, one each side.  Snakeskin: a hamlet can't
// spare that many - under 150 people one guard a gate, under 40 only every
// other gate has one
    if (pop < 40 && (dir + SUBMAP_GEN_POS.x + SUBMAP_GEN_POS.y) % 2 == 1) continue;
    int in = 2;
    int ax = (dir == 2) ? S - 1 - in : (dir == 4) ? in : S / 2 - 2;
    int ay = (dir == 1) ? in : (dir == 3) ? S - 1 - in : S / 2 - 2;
    int bx = (dir == 2 || dir == 4) ? ax : S / 2 + 2;
    int by = (dir == 1 || dir == 3) ? ay : S / 2 + 2;
    guard_posts.push_back(Point(ax, ay));
    if (pop >= 150) guard_posts.push_back(Point(bx, by));
    if (towers) {                          // a second pair, further in
      int ix = (dir == 2) ? -2 : (dir == 4) ? 2 : 0, iy = (dir == 1) ? 2 : (dir == 3) ? -2 : 0;
      guard_posts.push_back(Point(ax + ix, ay + iy));
      guard_posts.push_back(Point(bx + ix, by + iy));
    }
  }
}

// ---------------------------------------------------------------------------
// Snakeskin: village blocks laid out by hand, each one different (the two
// village.map templates stamped the same block over and over), in the style
// of the faction that holds the place.  The template's ground stays; on it go
// lanes that run to the middle of every side with land beyond (so they meet
// the next block, or the gate wall_settlement makes), a square where they
// meet, then houses of the kinds the faction builds, paths from their doors to
// the lane, gardens, and trees in the gaps.
//   settlers  cottages and gardens everywhere, winding lanes
//   military  straight lanes, stone barracks and stores, bare ground
//   faith     a chapel with pews, cottages, gardens, a fountain
//   traders   stores and warehouses, wide lanes, crates
//   bandits   mudbrick houses with rugs, walled yards, dirt lanes, a well
//   nomads    small canvas huts scattered round fire pits, no lanes to speak of
//   medics    a clinic full of beds, cottages, herb gardens
//   machinists  sheet iron machine shops and stores on paved yards, hardly a tree
namespace {

enum House_kind { H_COTTAGE = 0, H_LONGHOUSE, H_STORE, H_WORKSHOP, H_SHED,
                  H_CHAPEL, H_CLINIC, H_HUT, H_WAREHOUSE, H_KINDS };
const char* const HOUSE_NAMES[H_KINDS] = { "cottage", "longhouse", "store", "workshop", "shed",
                                           "chapel", "clinic", "hut", "warehouse" };

struct Village_style
{
  bool straight;        // lanes run true
  int wide;             // 1 in N lanes is two tiles wide (0: never)
  bool stone;           // stone walls, flagstone floors
  int houses_lo, houses_hi;
  int weight[H_KINDS];
  std::vector<std::pair<std::string, int> > made;   // town houses from the editor (custom.h), and how often
  int garden;           // 1 in N homes has a garden (0: none)
  int trees_lo, trees_hi;
  int square;           // 0 fountain, 1 tree, 2 bench, 3 fire pit, -1 any
  bool lanes;           // nomads hardly bother
// Snakeskin: the faction's own way of building, from a seed of its id and the
// world (village_style): every town of one faction alike, two factions of the
// same kind not
  int bend;             // 0 lanes run straight, 1 one bend, 2 two bends
  int lane_kind;        // 0 stone path, 1 pavement, 2 beaten dirt
  int floor_kind;       // 0 wood, 1 flagstone, 2 concrete, 3 dirt
  int fence_kind;       // gardens: 0 picket, 1 field fence, 2 stockade, 3 low stone wall
  int grow;             // added to every house's width and depth (-1..1)
};

Village_style village_style(int type, unsigned seed)
{
  Village_style v;
  v.straight = false; v.wide = 3; v.stone = false;
  v.houses_lo = 4; v.houses_hi = 7;
  for (int i = 0; i < H_KINDS; i++) v.weight[i] = 0;
  v.garden = 2; v.trees_lo = 4; v.trees_hi = 12; v.square = -1; v.lanes = true;
  switch (type) {
    case FACTION_MILITARY:
      v.straight = true; v.wide = 1; v.stone = true;
      v.garden = 0; v.trees_lo = 0; v.trees_hi = 3; v.square = 2;
      break;
    case FACTION_FAITH:
      v.garden = 2; v.square = 0;
      break;
    case FACTION_TRADERS:
      v.wide = 1;
      v.garden = 4; v.trees_lo = 2; v.trees_hi = 6; v.square = 2;
      break;
    case FACTION_BANDITS:                 // mudbrick round walled yards, dirt lanes
      v.garden = 2; v.trees_lo = 1; v.trees_hi = 5; v.square = 0; v.wide = 2;
      break;
    case FACTION_NOMADS:
      v.wide = 0; v.lanes = false;
      v.garden = 0; v.trees_lo = 6; v.trees_hi = 14; v.square = 3;
      break;
    case FACTION_MEDICS:
      v.garden = 1; v.square = 0;
      break;
    case FACTION_MACHINISTS:
      v.straight = true; v.wide = 1;
      v.garden = 0; v.trees_lo = 0; v.trees_hi = 3;
      break;
    default:            // settlers, and anyone else
      v.garden = 1; v.wide = 4;
      break;
  }
// What they build, and how many to a block: data/places.dat
  const Town_rule* rule = town_rule(faction_type_name(Faction_type(type >= 0 && type < FACTION_MAX ? type : 0)));
  if (rule) {
    v.houses_lo = rule->houses_lo;
    v.houses_hi = rule->houses_hi;
    for (int i = 0; i < rule->buildings.size(); i++) {
      int kind = 0;
      while (kind < H_KINDS && rule->buildings[i].first != HOUSE_NAMES[kind]) kind++;
      if (kind < H_KINDS) v.weight[kind] = rule->buildings[i].second;
      else v.made.push_back(rule->buildings[i]);
    }
  }
// The faction's own touches, the same every time for the same seed
  unsigned r = seed * 2654435761u + 12345u;
  auto roll = [&](int n) { r = r * 1103515245u + 12345u; return (int)((r >> 16) % (unsigned)n); };
  v.bend = v.straight ? 0 : roll(3);
  v.lane_kind = (type == FACTION_NOMADS || type == FACTION_BANDITS) ? 2 : (roll(4) == 0 ? 1 : (roll(5) == 0 ? 2 : 0));
  v.floor_kind = (type == FACTION_NOMADS) ? 3 : v.stone ? (roll(2) ? 1 : 2) : (roll(4) == 0 ? 1 : 0);
  if (!v.stone && type != FACTION_NOMADS && roll(4) == 0) v.stone = true;   // a stone-building lot
  if (type == FACTION_MACHINISTS) { v.stone = false; v.lane_kind = 1; v.floor_kind = 2; }
  v.fence_kind = roll(4);
  v.grow = roll(3) - 1;
  v.houses_lo = std::max(2, v.houses_lo - v.grow);
  v.houses_hi = std::max(v.houses_lo, v.houses_hi - v.grow);
  int trees = roll(3);                      // a bare, a leafy or an orchard town
  v.trees_lo = v.trees_lo * (trees + 1) / 2;
  v.trees_hi = v.trees_hi * (trees + 1) / 2;
  if (v.garden > 0) v.garden = std::max(1, v.garden + roll(3) - 1);
  int fav = roll(H_KINDS);                  // a kind of building they're fond of
  if (v.weight[fav] > 0) v.weight[fav] += 3;
  if (type != FACTION_NOMADS && type != FACTION_MILITARY && type != FACTION_BANDITS) v.square = roll(3);
  if (type == FACTION_MACHINISTS) v.square = 2;
  return v;
}

int pick_kind(const Village_style &v)
{
  int total = 0;
  for (int i = 0; i < H_KINDS; i++) total += v.weight[i];
  for (int i = 0; i < v.made.size(); i++) total += v.made[i].second;
  int r = rng(1, std::max(1, total));
  for (int i = 0; i < H_KINDS; i++) {
    r -= v.weight[i];
    if (r <= 0) return i;
  }
  for (int i = 0; i < v.made.size(); i++) {      // H_KINDS and up
    r -= v.made[i].second;
    if (r <= 0) return H_KINDS + i;
  }
  return H_COTTAGE;
}

void scatter_items(Port_ctx &c, int x, int y, const char* group, int chance)
{
  if (rng(1, 100) > chance) return;
  Item_group* g = ITEM_GROUPS.lookup_name(group);
  if (!g) return;
  Item_type* t = g->pick_type();
  if (t) c.sm->tiles[x][y].items.push_back(Item(t));
}

// Snakeskin: the faction kind of the living settlement this submap belongs
// to (harbor or village block), or -1
int gen_faction_type()
{
  if (!SUBMAP_GEN_MAP) return -1;
  History &h = SUBMAP_GEN_MAP->history;
  int s = SUBMAP_GEN_MAP->footprint_settlement(SUBMAP_GEN_POS.x, SUBMAP_GEN_POS.y);
  for (int i = 0; s < 0 && i < h.settlements.size(); i++) {
    if (h.settlements[i].state == SETTLEMENT_ALIVE && h.settlements[i].pos == SUBMAP_GEN_POS) s = i;
  }
  if (s < 0 || s >= h.settlements.size() || h.settlements[s].state != SETTLEMENT_ALIVE) return -1;
  return h.factions[h.settlements[s].faction].type;
}

// Snakeskin: a settlement's crates hold its goods - what that kind of people
// keep (crate_<kind> item groups); most have something in them
void stock_crates(Port_ctx &c)
{
  static const char* groups[FACTION_MAX] = { "crate_settlers", "crate_military",
    "crate_faith", "crate_traders", "crate_bandits", "crate_nomads", "crate_medics",
    "crate_machinists" };
  int ft = gen_faction_type();
  if (ft < 0 || ft >= FACTION_MAX) return;
  Item_group* g = ITEM_GROUPS.lookup_name(groups[ft]);
  if (!g) return;
  for (int x = 0; x < S; x++) {
    for (int y = 0; y < S; y++) {
      Tile &t = c.sm->tiles[x][y];
      if (!t.furniture.is_real()) continue;
      std::string fn = t.furniture.get_name();
      if (fn != "crate" && fn != "tall crate") continue;
      if (rng(1, 100) > 70) continue;
      int n = rng(1, fn == "tall crate" ? 4 : 3);
      for (int k = 0; k < n; k++) {
        Item_type* it = g->pick_type();
        if (!it) continue;
        Item item(it);
        item.prep_for_generation();
        t.items.push_back(item);
      }
    }
  }
}

// Snakeskin: a storeroom's door is kept locked
void lock_door(Port_ctx &c, Point door)
{
  Terrain* locked = TERRAIN.lookup_name("locked door");
  if (locked && inb(door.x, door.y)) set_ter(c, door.x, door.y, locked);
}

// Snakeskin: a house drawn in the editor.  It's drawn on a 25x25 sheet with its front to the south; what was
// left empty isn't part of it.  Here it goes where there's room near the lane, turned to face it
bool place_made_house(Port_ctx &c, const std::string &name, Point near_lane, const std::vector<Point> &lane, Point sq)
{
  Mapgen_spec* spec = MAPGEN_SPECS.random_for_terrain(name);
  if (!spec) return false;
  const Direction TURN[4] = { DIR_SOUTH, DIR_EAST, DIR_NORTH, DIR_WEST };   // drawn with the front at the top, like what faces a road
  const Point FRONT[4] = { Point(0, 1), Point(1, 0), Point(0, -1), Point(-1, 0) };
  for (int tries = 0, side = rng(0, 3); tries < 8; tries++, side = (side + 1) % 4) {
    spec->prepare(NULL, false);
    spec->turn(TURN[side]);
    int x0 = S, y0 = S, x1 = -1, y1 = -1;
    for (int x = 0; x < S; x++) {
      for (int y = 0; y < S; y++) {
        if (!spec->painted(x, y)) continue;
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        y0 = std::min(y0, y); y1 = std::max(y1, y);
      }
    }
    int w = x1 - x0 + 1, h = y1 - y0 + 1, bx, by;
    if (x1 < 0 || w > S - 3 || h > S - 3) return false;
    if (!place_building(c, w, h, near_lane.x, near_lane.y, bx, by)) continue;
    Point mid(bx + w / 2, by + h / 2), face = sq;
    int best = 9999;
    for (int i = 0; i < lane.size(); i++) {
      int d = rl_dist(lane[i], mid);
      if (d < best) { best = d; face = lane[i]; }
    }
    int dx = face.x - mid.x, dy = face.y - mid.y;
    bool right = abs(dx) * h > abs(dy) * w ? (FRONT[side].x != 0 && (dx > 0) == (FRONT[side].x > 0))
                                           : (FRONT[side].y != 0 && (dy > 0) == (FRONT[side].y > 0));
    if (!right && tries < 7) continue;       // its back to the lane: another side, or another spot
    Point door(-1, -1);
    int front = -9999;
    for (int x = x0; x <= x1; x++) {
      for (int y = y0; y <= y1; y++) {
        if (!spec->painted(x, y)) continue;
        int tx = x - x0 + bx, ty = y - y0 + by;
        Terrain* t = spec->pick_terrain(x, y);
        c.sm->tiles[tx][ty].items.clear();
        c.sm->tiles[tx][ty].furniture = Furniture();
        set_ter(c, tx, ty, t);
        c.used[tx][ty] = true;
        int out = tx * FRONT[side].x + ty * FRONT[side].y;
        if (t && t->name.find("door") != std::string::npos && out > front) {
          front = out;
          door = Point(tx, ty);
        }
      }
    }
    c.sm->place_things(spec, bx - x0, by - y0);
    if (door.x >= 0) {
      Point step(door.x + FRONT[side].x, door.y + FRONT[side].y);
      if (inb(step.x, step.y)) c.used[step.x][step.y] = true;
      if (!lane.empty()) lay_path(c, door, face);
    }
    return true;
  }
  return false;
}

} // namespace

void Submap::randomize_village(World_terrain* terrain[5])
{
  Port_ctx c;
  c.sm = this;
  c.dirt = TERRAIN.lookup_name("dirt");
  c.grass = TERRAIN.lookup_name("grass");
  c.wall = TERRAIN.lookup_name("wood wall");
  c.floor = TERRAIN.lookup_name("wood floor");
  c.door = TERRAIN.lookup_name("closed door");
  c.window = TERRAIN.lookup_name("window");
  c.counter = TERRAIN.lookup_name("counter");
  c.path = TERRAIN.lookup_name("stone path");
  c.bed = TERRAIN.lookup_name("bed");
  c.crate = FURNITURE_TYPES.lookup_name("crate");
  c.tall_crate = FURNITURE_TYPES.lookup_name("tall crate");
  c.chair = FURNITURE_TYPES.lookup_name("wood chair");
  c.table = FURNITURE_TYPES.lookup_name("table");
  Terrain *rack = TERRAIN.lookup_name("display rack"),
          *shelves = TERRAIN.lookup_name("shelves"),
          *mound = TERRAIN.lookup_name("dirt mound"),
          *fence = TERRAIN.lookup_name("picket fence"),
          *fountain = TERRAIN.lookup_name("fountain"),
          *fire_pit = TERRAIN.lookup_name("fire pit"),
          *tree = TERRAIN.lookup_name("tree"),
          *small_tree = TERRAIN.lookup_name("small tree"),
          *stone_wall = TERRAIN.lookup_name("stone wall"),
          *flagstone = TERRAIN.lookup_name("flagstone floor");
  Furniture_type* bench = FURNITURE_TYPES.lookup_name("bench");
  c.stairs = TERRAIN.lookup_name("stairs up");
  if (!c.dirt || !c.grass || !c.wall || !c.floor || !c.door || !c.path) return;
// Whose village is this?
  int type = FACTION_SETTLERS;
  unsigned seed = 1;
  if (SUBMAP_GEN_MAP) {
    int s = SUBMAP_GEN_MAP->footprint_settlement(SUBMAP_GEN_POS.x, SUBMAP_GEN_POS.y);
    History &h = SUBMAP_GEN_MAP->history;
    if (s >= 0 && s < h.settlements.size()) {
      int f = h.settlements[s].faction;
      type = h.factions[f].type;
      c.upper_pct = upper_chance(h.settlements[s].population);
      seed = (unsigned)f * 7919u + (unsigned)h.fall_year * 104729u + 17u;
      for (int i = 0; i < h.factions[f].name.size(); i++) seed = seed * 31u + h.factions[f].name[i];
    }
  }
  Village_style v = village_style(type, seed);
  Terrain *concrete = TERRAIN.lookup_name("concrete floor"),
          *pavement = TERRAIN.lookup_name("pavement");
  if (v.stone && stone_wall) c.wall = stone_wall;
  if (v.floor_kind == 1 && flagstone) c.floor = flagstone;
  if (v.floor_kind == 2 && concrete) c.floor = concrete;
  if (v.floor_kind == 3) c.floor = c.dirt;
  faction_materials(c, type);
  Terrain* lane_ter = (v.lane_kind == 1 && pavement) ? pavement :
                      (v.lane_kind == 2) ? c.dirt : c.path;
  if (v.lane_kind != 0 && v.lane_kind != 2 && !pavement) lane_ter = c.path;
  {
    const char* fences[4] = { "picket fence", "field fence", "stockade fence", "short stone wall" };
    Terrain* f = TERRAIN.lookup_name(fences[v.fence_kind]);
    if (f) fence = f;
  }
  if (type == FACTION_BANDITS) fence = c.wall;       // a walled yard, not a garden
// 1. Strip the template back to its ground
  for (int x = 0; x < S; x++) {
    for (int y = 0; y < S; y++) {
      Tile &t = tiles[x][y];
      std::string n = t.terrain ? t.terrain->name : "";
      c.water[x][y] = t.terrain && t.terrain->has_flag(TF_WATER);
      c.used[x][y] = c.water[x][y];
      if (c.water[x][y]) continue;
      t.furniture = Furniture();
      t.items.clear();
      if (n != "grass" && n != "dirt" && n != "tall grass") {
        set_ter(c, x, y, one_in(5) ? c.dirt : c.grass);
      }
      if (v.stone && one_in(2)) set_ter(c, x, y, c.dirt);   // trodden bare
    }
  }
// 2. Lanes: from a square near the middle to the middle of each side with
// land beyond it
  Point sq(S / 2 + rng(-3, 3), S / 2 + rng(-3, 3));
  if (v.straight) sq = Point(S / 2, S / 2);
  std::vector<Point> lane;
  const int sdx[5] = { 0, 0, 1, 0, -1 }, sdy[5] = { 0, -1, 0, 1, 0 };
  int lanes = 0;
  for (int d = 1; d <= 4; d++) {
    if (!terrain[d] || terrain[d]->has_flag(WTF_WATER)) continue;
    Point end(sdx[d] == 0 ? S / 2 : (sdx[d] > 0 ? S - 1 : 0),
              sdy[d] == 0 ? S / 2 : (sdy[d] > 0 ? S - 1 : 0));
    bool wide = (terrain[d]->get_data_name() == "port") ||
                (v.wide > 0 && one_in(v.wide));
    if (!v.lanes) wide = false;
// Waypoints: the square, 0-2 bends off the straight line, a point lined up
// with the side's middle a few tiles in, the edge
    std::vector<Point> way;
    way.push_back(sq);
    Point in(end.x - sdx[d] * 4, end.y - sdy[d] * 4);
    int bends = v.lanes ? v.bend : 2;
    for (int k = 1; k <= bends; k++) {
      Point m(sq.x + (in.x - sq.x) * k / (bends + 1), sq.y + (in.y - sq.y) * k / (bends + 1));
      if (sdx[d] == 0) m.x += rng(-4, 4); else m.y += rng(-4, 4);
      m.x = std::max(2, std::min(S - 3, m.x));
      m.y = std::max(2, std::min(S - 3, m.y));
      way.push_back(m);
    }
    way.push_back(in);
    way.push_back(end);
    int x = sq.x, y = sq.y;
    for (int wp = 1; wp < way.size(); wp++) {
// Each leg: along one axis, then the other (which first, by chance)
      bool xfirst = one_in(2);
      for (int steps = 0; steps < 60 && (x != way[wp].x || y != way[wp].y); steps++) {
        bool movex = (x != way[wp].x) && (xfirst || y == way[wp].y);
        if (movex) x += (way[wp].x > x) ? 1 : -1;
        else y += (way[wp].y > y) ? 1 : -1;
        if (!inb(x, y) || c.water[x][y]) continue;
        lane.push_back(Point(x, y));
        if (wide) {
          int wx = x + (movex ? 0 : 1), wy = y + (movex ? 1 : 0);
          if (inb(wx, wy) && !c.water[wx][wy]) lane.push_back(Point(wx, wy));
        }
      }
    }
    lanes++;
  }
  for (int i = 0; i < lane.size(); i++) {
// Nomads: a beaten dirt track, not paving
    set_ter(c, lane[i].x, lane[i].y, v.lanes ? lane_ter : c.dirt);
    c.used[lane[i].x][lane[i].y] = true;
  }
// The square
  if (lanes >= 2 || one_in(2)) {
    int r = v.lanes ? 1 : 2;
    for (int x = sq.x - r; x <= sq.x + r; x++) {
      for (int y = sq.y - r; y <= sq.y + r; y++) {
        if (!inb(x, y) || c.water[x][y]) continue;
        set_ter(c, x, y, v.lanes ? lane_ter : c.dirt);
        c.used[x][y] = true;
      }
    }
    int k = (v.square >= 0) ? v.square : rng(0, 2);
    if (k == 0 && fountain) set_ter(c, sq.x, sq.y, fountain);
    else if (k == 1 && tree) set_ter(c, sq.x, sq.y, tree);
    else if (k == 2 && bench) put_furn(c, sq.x, sq.y, bench);
    else if (k == 3 && fire_pit) set_ter(c, sq.x, sq.y, fire_pit);
  }
// 3. Houses
  int want = rng(v.houses_lo, v.houses_hi);
  int chapels = 0, clinics = 0;
  for (int b = 0, tries = 0; b < want && tries < 24; tries++) {
    int kind = pick_kind(v);
    if ((kind == H_CHAPEL && chapels) || (kind == H_CLINIC && clinics)) kind = H_COTTAGE;
    if (kind >= H_KINDS) {
      Point near_lane = lane.empty() ? sq : lane[rng(0, lane.size() - 1)];
      if (place_made_house(c, v.made[kind - H_KINDS].first, near_lane, v.lanes ? lane : std::vector<Point>(), sq)) b++;
      continue;
    }
    int w, h;
    switch (kind) {
      case H_COTTAGE:   w = rng(5, 7);  h = rng(4, 6); break;
      case H_LONGHOUSE: w = rng(8, 11); h = rng(4, 5); break;
      case H_STORE:     w = rng(6, 8);  h = rng(5, 6); break;
      case H_WORKSHOP:  w = rng(6, 8);  h = rng(5, 7); break;
      case H_CHAPEL:    w = rng(7, 9);  h = rng(9, 11); break;
      case H_CLINIC:    w = rng(9, 11); h = rng(6, 7); break;
      case H_WAREHOUSE: w = rng(8, 10); h = rng(6, 8); break;
      case H_HUT:       w = rng(3, 4);  h = rng(3, 4); break;
      default:          w = rng(3, 4);  h = rng(3, 4); break;
    }
    if (kind != H_HUT && kind != H_SHED) { w = std::max(4, w + v.grow); h = std::max(4, h + v.grow); }
    if (kind != H_CHAPEL && one_in(2)) std::swap(w, h);
    int bx, by;
    Point near_lane = lane.empty() ? sq : lane[rng(0, lane.size() - 1)];
    if (!v.lanes) near_lane = Point(sq.x + rng(-8, 8), sq.y + rng(-8, 8));
    if (!place_building(c, w, h, near_lane.x, near_lane.y, bx, by)) continue;
    b++;
    if (kind == H_CHAPEL) chapels++;
    if (kind == H_CLINIC) clinics++;
// The door faces the nearest bit of lane (or the fire)
    Point face = sq;
    int best = 9999;
    for (int i = 0; v.lanes && i < lane.size(); i++) {
      int d = rl_dist(lane[i], Point(bx + w / 2, by + h / 2));
      if (d < best) { best = d; face = lane[i]; }
    }
    bool windows = (kind != H_SHED && kind != H_HUT && kind != H_WAREHOUSE);
    Point door = building(c, bx, by, w, h, face.x, face.y, windows);
    if (kind == H_WAREHOUSE) lock_door(c, door);   // Snakeskin: storerooms are locked
    if (kind == H_HUT) {               // a hut: a dirt floor, a bedroll's worth
      for (int x = bx + 1; x < bx + w - 1; x++) {
        for (int y = by + 1; y < by + h - 1; y++) set_ter(c, x, y, c.dirt);
      }
    }
    if (type == FACTION_BANDITS && (kind == H_COTTAGE || kind == H_LONGHOUSE)) lay_rug(c, bx, by, w, h);
    std::vector<Point> inside;
    for (int x = bx + 1; x < bx + w - 1; x++) {
      for (int y = by + 1; y < by + h - 1; y++) {
        if (abs(x - door.x) + abs(y - door.y) > 1) inside.push_back(Point(x, y));
      }
    }
    if (kind == H_CHAPEL) {
// Pews in rows facing the far wall, an aisle down the middle, an altar
      int ax = bx + w / 2;
      bool door_low = (door.y == by + h - 1);
      for (int y = by + 1; y < by + h - 1; y++) {
        bool altar_row = door_low ? (y == by + 1) : (y == by + h - 2);
        for (int x = bx + 1; x < bx + w - 1; x++) {
          if (altar_row) {
            if (x == ax && c.table) put_furn(c, x, y, c.table);
          } else if (x != ax && (y - by) % 2 == 0 && bench &&
                     abs(x - door.x) + abs(y - door.y) > 1) {
            put_furn(c, x, y, bench);
          }
        }
      }
      inside.clear();
    }
    for (int i = (int)inside.size() - 1; i > 0; i--) {   // shuffle
      int j = rng(0, i);
      std::swap(inside[i], inside[j]);
    }
    int n = 0;
    for (int i = 0; i < inside.size(); i++) {
      Point p = inside[i];
      switch (kind) {
        case H_COTTAGE: case H_LONGHOUSE: {
          int beds = (kind == H_COTTAGE) ? rng(1, 2) : rng(3, 5);
          if (n < beds && c.bed) set_ter(c, p.x, p.y, c.bed);
          else if (n == beds && c.table) put_furn(c, p.x, p.y, c.table);
          else if (n == beds + 1 && c.chair) put_furn(c, p.x, p.y, c.chair);
          else scatter_items(c, p.x, p.y, "items_misc_housewares", 12);
        } break;
        case H_CLINIC:
          if (n < 5 && c.bed) set_ter(c, p.x, p.y, c.bed);
          else if (n < 7 && c.counter) set_ter(c, p.x, p.y, c.counter);
          else if (n < 8 && shelves) set_ter(c, p.x, p.y, shelves);
          if (n >= 5 && n < 8) scatter_items(c, p.x, p.y, "items_soft_drugs", 40);
          break;
        case H_STORE:
          if (n < 3 && c.counter) set_ter(c, p.x, p.y, c.counter);
          else if (n < 6 && rack) set_ter(c, p.x, p.y, rack);
          if (n < 3) scatter_items(c, p.x, p.y, "items_canned_food", 40);
          else if (n < 6) scatter_items(c, p.x, p.y, "items_dry_food", 50);
          break;
        case H_WAREHOUSE:
          if (n < (int)inside.size() / 2 && c.crate) {
            put_furn(c, p.x, p.y, one_in(2) ? c.tall_crate : c.crate);
            scatter_items(c, p.x, p.y, "items_misc_goods", 15);
          }
          break;
        case H_WORKSHOP:
          if (type == FACTION_MACHINISTS) {     // a machine shop: benches, lathes, an anvil or a forge
            static const char* GEAR[] = { "workbench", "machinery", "anvil", "workbench", "machinery" };
            const char* g = n < 5 && n < (int)inside.size() / 3 ? GEAR[n] : NULL;
            if (n == 2 && one_in(2)) g = "forge";
            Terrain* gear = g ? TERRAIN.lookup_name(g) : NULL;
            if (gear) set_ter(c, p.x, p.y, gear);
            else if (n < 7 && c.crate) put_furn(c, p.x, p.y, one_in(3) ? c.tall_crate : c.crate);
            else scatter_items(c, p.x, p.y, "crate_machinists", 14);
            break;
          }
          if (n == 0 && c.table) put_furn(c, p.x, p.y, c.table);
          else if (n < 4 && c.crate) put_furn(c, p.x, p.y, one_in(3) ? c.tall_crate : c.crate);
          scatter_items(c, p.x, p.y, "items_small_tools", 15);
          break;
        case H_HUT:
          if (n == 0) scatter_items(c, p.x, p.y, "items_misc_housewares", 40);
          break;
        default:                                // a shed: crates
          if (n < 2 && c.crate) put_furn(c, p.x, p.y, one_in(2) ? c.tall_crate : c.crate);
          scatter_items(c, p.x, p.y, "items_garden_tools", 20);
          break;
      }
      n++;
    }
    if (v.lanes) lay_path(c, door, face);
    if (kind != H_HUT && kind != H_SHED && kind != H_CHAPEL) {
      maybe_upstairs(c, bx, by, w, h, door);
    }
// A fire outside some huts
    if (kind == H_HUT && fire_pit && one_in(3)) {
      int fx = door.x + (door.x == bx ? -2 : door.x == bx + w - 1 ? 2 : 0);
      int fy = door.y + (door.y == by ? -2 : door.y == by + h - 1 ? 2 : 0);
      if (inb(fx, fy) && !c.water[fx][fy] && !c.used[fx][fy]) {
        set_ter(c, fx, fy, fire_pit);
        c.used[fx][fy] = true;
      }
    }
// A garden beside some homes: rows of dug beds behind a fence
    bool home = (kind == H_COTTAGE || kind == H_LONGHOUSE || kind == H_CLINIC);
    if (home && v.garden > 0 && one_in(v.garden) && mound && fence) {
      int gw = rng(5, 7), gh = rng(4, 5), gx, gy;
      if (place_building(c, gw, gh, bx + w / 2, by + h / 2, gx, gy) &&
          rl_dist(Point(gx + gw / 2, gy + gh / 2), Point(bx + w / 2, by + h / 2)) <= 9) {
        Point gate(gx + rng(1, gw - 2), one_in(2) ? gy : gy + gh - 1);
        for (int x = gx; x < gx + gw; x++) {
          for (int y = gy; y < gy + gh; y++) {
            c.used[x][y] = true;
            bool edge = (x == gx || y == gy || x == gx + gw - 1 || y == gy + gh - 1);
            if (edge) {
              set_ter(c, x, y, Point(x, y) == gate ? c.dirt : fence);
            } else if (type == FACTION_BANDITS) {      // a yard: a tree, a fire, goods
              set_ter(c, x, y, c.dirt);
              bool mid = (x == gx + gw / 2 && y == gy + gh / 2);
              if (mid) set_ter(c, x, y, one_in(3) && fire_pit ? fire_pit : small_tree ? small_tree : c.dirt);
              else if (c.crate && one_in(6) && abs(x - gate.x) + abs(y - gate.y) > 1) {
                put_furn(c, x, y, one_in(3) ? c.tall_crate : c.crate);
              }
            } else if ((y - gy) % 2 == 1) {
              set_ter(c, x, y, mound);
              scatter_items(c, x, y, "items_garden_supplies", 10);
            } else {
              set_ter(c, x, y, c.dirt);
            }
          }
        }
      }
    }
  }
// 4. Trees and bushes in the gaps, more toward the edges
  for (int k = rng(v.trees_lo, v.trees_hi); k > 0; k--) {
    int x = rng(0, S - 1), y = rng(0, S - 1);
    if (c.water[x][y] || c.used[x][y]) continue;
    bool edge = (x < 3 || y < 3 || x > S - 4 || y > S - 4);
    if (!edge && !one_in(3)) continue;
    set_ter(c, x, y, (one_in(3) && small_tree) ? small_tree : tree ? tree : c.grass);
    c.used[x][y] = true;
  }
  stock_crates(c);
}
