#include "map.h"
#include "game.h"
#include "rng.h"
#include "terrain.h"
#include "globals.h"
#include "world_terrain.h"

/* Deadwater: every harbor laid out differently.
 *
 * The port mapgen specs (data/mapgen/port.map) give the coastline, turned to
 * face the sea.  randomize_port() keeps that shore and lays out the rest:
 * 1-3 piers of random length (some with a T-head), a harbor office with the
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

} // namespace

void Submap::randomize_port()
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
// 2. Piers: from the shore straight out to sea
  std::vector<Point> roots;
  int want = rng(1, 3);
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
