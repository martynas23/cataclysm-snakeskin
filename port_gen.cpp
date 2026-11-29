#include "map.h"
#include "game.h"
#include "rng.h"
#include "terrain.h"
#include "globals.h"
#include "world_terrain.h"
#include "worldmap.h"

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
          *window, *pier, *counter, *path, *bed;
  Furniture_type *board, *crate, *tall_crate, *chair, *table;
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
      if (t && t->terrain && t->terrain->get_data_name() == "ocean") sides++;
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
  for (int d = 1; d <= 4; d++) {
    if (terrain[d] && terrain[d]->get_data_name() == "ocean") sea_sides++;
  }
  for (int d = 1; d <= 4 && SUBMAP_GEN_MAP; d++) {
    if (!terrain[d] || terrain[d]->get_data_name() != "ocean") continue;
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
    if (sid >= 0 && h.factions[h.settlements[sid].faction].type == FACTION_BANDITS) sid = -1;
    if (sid >= 0) {
      churchyard(c, office_door, h.present_year - h.settlements[sid].founded, false);
    }
  }
// 4. More buildings: warehouse, house, shed
  int more = rng(1, 3);
  for (int b = 0; b < more; b++) {
    int kind = rng(0, 2);
    int w = kind == 0 ? rng(7, 9) : kind == 1 ? rng(5, 7) : rng(4, 5);
    int h = kind == 0 ? rng(5, 7) : kind == 1 ? rng(4, 6) : rng(4, 5);
    int x, y;
    if (!place_building(c, w, h, rng(0, S - 1), rng(0, S - 1), x, y)) continue;
    Point door = building(c, x, y, w, h, root.x, root.y, kind != 0);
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
  }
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
  if (!fence) {
    return;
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
    }
// Posts just inside the gate, one each side
    int in = 2;
    int ax = (dir == 2) ? S - 1 - in : (dir == 4) ? in : S / 2 - 2;
    int ay = (dir == 1) ? in : (dir == 3) ? S - 1 - in : S / 2 - 2;
    int bx = (dir == 2 || dir == 4) ? ax : S / 2 + 2;
    int by = (dir == 1 || dir == 3) ? ay : S / 2 + 2;
    guard_posts.push_back(Point(ax, ay));
    guard_posts.push_back(Point(bx, by));
  }
}
