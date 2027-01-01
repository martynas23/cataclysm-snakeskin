#include "settings.h"
#include "game.h"
#include "rng.h"
#include <algorithm>
#include <cmath>

/* Snakeskin: the boat's footprint.
 *
 * A boat covers a rectangle of tiles: its length along the heading and its
 * beam across it (skiff and cutter 1, trawler 2, coaster 3), at any of the 8
 * headings.  A tile is covered if its centre lies inside the rectangle (in
 * tile units, with the heading and its perpendicular as axes; a beam of 2 is
 * centred half a tile to one side, so the deck tile is always covered).
 *
 * Everything that cares where the boat is uses this one shape:
 *   - sailing: a move happens only if every covered tile is water with
 *     nobody in it (footprint_ok); otherwise the boat tries to slide without
 *     turning, and otherwise doesn't move;
 *   - going ashore: from any edge of the hull; boarding: by walking into any
 *     covered tile;
 *   - monsters can't move onto covered tiles (Entity::can_move_to);
 *   - things at sea measure distance to the hull (hull_distance);
 *   - holding a course plans with the full footprint;
 *   - after a class change, or loading, a boat that doesn't fit where she
 *     lies is moved to the nearest berth where she does (relocate_boat).
 */

int boat_beam(int cls)
{
  if (cls == BOAT_RAFT) return 1;
  return cls >= 3 ? 3 : cls >= 2 ? 2 : 1;
}

// Offsets (from the deck tile) of every covered tile
std::vector<Point> boat_offsets(int length, int beam, int hx, int hy)
{
  std::vector<Point> ret;
  if (hx == 0 && hy == 0) hx = 1;
  float ux = hx, uy = hy;
  float len = std::sqrt(ux * ux + uy * uy);
  ux /= len;
  uy /= len;
  float px = -uy, py = ux;                       // across the deck
  bool diag = (hx != 0 && hy != 0);
  int half = length / 2;
  float half_len = (half + 0.5f) * (diag ? 1.41421f : 1.0f) - 0.02f;
  float half_beam = beam * 0.5f + 0.02f;
  float off = (beam == 2) ? 0.5f : 0.0f;
  int R = half + beam + 2;
  for (int dx = -R; dx <= R; dx++) {
    for (int dy = -R; dy <= R; dy++) {
      float u = dx * ux + dy * uy, v = dx * px + dy * py;
      if (std::fabs(u) <= half_len && std::fabs(v - off) <= half_beam) {
        ret.push_back(Point(dx, dy));
      }
    }
  }
  bool has_deck = false;
  for (int i = 0; i < ret.size(); i++) has_deck = has_deck || (ret[i].x == 0 && ret[i].y == 0);
  if (!has_deck) ret.push_back(Point(0, 0));
  return ret;
}

// Local tiles the boat would cover with its deck at `deck`, heading (hx, hy)
std::vector<Tripoint> Game::boat_footprint(Tripoint deck, int hx, int hy)
{
  std::vector<Point> off = boat_offsets(boat.length, boat_beam(boat.cls), hx, hy);
  std::vector<Tripoint> ret;
  for (int i = 0; i < off.size(); i++) {
    ret.push_back(Tripoint(deck.x + off[i].x, deck.y + off[i].y, deck.z));
  }
  return ret;
}

// Where the boat is now (local)
std::vector<Tripoint> Game::boat_tiles()
{
  if (!boat.exists) return std::vector<Tripoint>();
  return boat_footprint(to_local(boat.pos), boat.headx, boat.heady);
}

bool Game::boat_occupies(Tripoint local)
{
  if (!boat.exists) return false;
  Tripoint deck = to_local(boat.pos);
  if (local.z != deck.z) return false;
  int dx = local.x - deck.x, dy = local.y - deck.y;
  int reach = boat.length / 2 + 4;
  if (abs(dx) > reach || abs(dy) > reach) return false;
  std::vector<Point> off = boat_offsets(boat.length, boat_beam(boat.cls),
                                        boat.headx, boat.heady);
  for (int i = 0; i < off.size(); i++) {
    if (off[i].x == dx && off[i].y == dy) return true;
  }
  return false;
}

int Game::hull_distance(Tripoint local)
{
  std::vector<Tripoint> t = boat_tiles();
  int best = 9999;
  for (int i = 0; i < t.size(); i++) {
    best = std::min(best, rl_dist(local, t[i]));
  }
  if (t.empty()) best = rl_dist(local, player->pos);
  return best;
}

// Could the boat lie here?  entities: whether other creatures count.
bool Game::footprint_ok(Tripoint deck, int hx, int hy, bool entities_block,
                        std::string *why)
{
  const int N = MAP_SIZE * SUBMAP_SIZE;
  std::vector<Tripoint> t = boat_footprint(deck, hx, hy);
  for (int i = 0; i < t.size(); i++) {
    Tripoint p = t[i];
    if (p.x < 1 || p.y < 1 || p.x >= N - 1 || p.y >= N - 1) {
      if (why) *why = "edge";
      return false;
    }
    if (beyond_world_edge(p)) {         // Snakeskin: the fog wall
      if (why) *why = "world edge";
      return false;
    }
    if (!map->has_flag(TF_WATER, p)) {
      if (why) *why = "land";
      return false;
    }
    if (ship_at(p)) {               // another vessel's hull
      if (why) *why = "a ship";
      return false;
    }
    if (entities_block) {
      Entity* e = entities.entity_at(p);
      if (e && e != player) {
        if (why) *why = e->get_name_to_player();
        return false;
      }
    }
  }
  return true;
}

// Moor the boat somewhere she fits, near `centre` (any heading, current
// heading first).  Moves the player with her if aboard.
// Snakeskin: how many water steps each tile of the local map is from a tile
// of open ocean (world terrain "ocean", or a river up from it); 9999 = no
// water way out within 60
std::vector<short> Game::sea_steps()
{
  const int E = SUBMAP_SIZE * MAP_SIZE;
  std::vector<short> d(E * E, 9999);
  std::vector<int> q;
  for (int x = 0; x < E; x++) {
    for (int y = 0; y < E; y++) {
      Tripoint p(x, y, player->pos.z);
      if (!map->has_flag(TF_WATER, p)) continue;
      Tripoint a = to_absolute(p);
      Worldmap_tile* wt = worldmap ? worldmap->get_tile(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE) : NULL;
      if (wt && wt->terrain && (wt->terrain->get_data_name() == "ocean" ||
                                (wt->terrain->get_data_name() == "river" &&
                                 worldmap->sea_river(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE)))) {
        d[x * E + y] = 0;
        q.push_back(x * E + y);
      }
    }
  }
  for (int i = 0; i < q.size(); i++) {
    int x = q[i] / E, y = q[i] % E, nd = d[q[i]] + 1;
    if (nd > 60) continue;
    for (int k = 0; k < 4; k++) {
      int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
      if (nx < 0 || ny < 0 || nx >= E || ny >= E || d[nx * E + ny] <= nd) continue;
      if (!map->has_flag(TF_WATER, Tripoint(nx, ny, player->pos.z))) continue;
      d[nx * E + ny] = nd;
      q.push_back(nx * E + ny);
    }
  }
  return d;
}

bool Game::berth_near(Tripoint centre, int max_rad, const std::vector<short>* near_sea)
{
  const int E = SUBMAP_SIZE * MAP_SIZE;
  const int hs[8][2] = { {1,0}, {0,1}, {-1,0}, {0,-1}, {1,1}, {-1,1},
                         {-1,-1}, {1,-1} };
// First look for a berth she can leave (berth_roomy); failing that, any
  for (int pass = 0; pass < 2; pass++)
  for (int rad = 0; rad <= max_rad; rad++) {
    for (int dx = -rad; dx <= rad; dx++) {
      for (int dy = -rad; dy <= rad; dy++) {
        if (rad > 0 && abs(dx) != rad && abs(dy) != rad) continue;
        Tripoint p(centre.x + dx, centre.y + dy, centre.z);
        if (near_sea && (p.x < 0 || p.y < 0 || p.x >= E || p.y >= E ||
                         (*near_sea)[p.x * E + p.y] > 3)) {
          continue;                        // no short way out to the open sea
        }
        for (int k = -1; k < 8; k++) {
          int hx = (k < 0) ? boat.headx : hs[k][0];
          int hy = (k < 0) ? boat.heady : hs[k][1];
          if (hx == 0 && hy == 0) continue;
          if (!footprint_ok(p, hx, hy, true, NULL)) continue;
          if (pass == 0 && !berth_roomy(p, hx, hy)) continue;
          boat.pos = to_absolute(p);
          boat.headx = hx;
          boat.heady = hy;
          if (aboard) {
            player->pos = p;
            deck_uv = Point(0, 0);
          }
          return true;
        }
      }
    }
  }
  return false;
}

// A berth she can leave: alongside something you can step aboard from, with
// room to make three tiles ahead or astern and then turn either way
bool Game::berth_roomy(Tripoint p, int hx, int hy)
{
  const int hs[8][2] = { {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1},
                         {0,-1}, {1,-1} };
  std::vector<Tripoint> t = boat_footprint(p, hx, hy);
  bool touches = false;
  for (int i = 0; i < t.size() && !touches; i++) {
    for (int d = 0; d < 4 && !touches; d++) {
      Tripoint n(t[i].x + (d == 0) - (d == 1), t[i].y + (d == 2) - (d == 3), t[i].z);
      touches = !map->has_flag(TF_WATER, n) && player->can_move_to(map, n.x, n.y);
    }
  }
  if (!touches) return false;
  int cur = 0;
  for (int i = 0; i < 8; i++) if (hs[i][0] == hx && hs[i][1] == hy) cur = i;
  for (int sgn = -1; sgn <= 1; sgn += 2) {
    bool clear = true;
    for (int k = 1; k <= 3 && clear; k++) {
      clear = footprint_ok(Tripoint(p.x + hx * k * sgn, p.y + hy * k * sgn, p.z),
                           hx, hy, false, NULL);
    }
    if (!clear) continue;
    Tripoint q(p.x + hx * 3 * sgn, p.y + hy * 3 * sgn, p.z);
    for (int d = -1; d <= 1; d += 2) {
      const int* n = hs[(cur + d + 8) % 8];
      if (footprint_ok(Tripoint(q.x + n[0] * sgn, q.y + n[1] * sgn, q.z), n[0], n[1],
                       false, NULL)) {
        return true;
      }
    }
  }
  return false;
}

// After a class change or a load: if she doesn't fit where she lies, find a
// berth nearby.  Returns false if there's nowhere she fits.
bool Game::relocate_boat()
{
  if (!boat.exists) return true;
  Tripoint deck = to_local(boat.pos);
  if (footprint_ok(deck, boat.headx, boat.heady, true, NULL)) return true;
  if (berth_near(deck, SUBMAP_SIZE * 2)) {
    add_msg("The %s is warped round to where she has room.", boat.name.c_str());
    return true;
  }
  return false;
}

// Sailing one tile.  Returns true if the boat moved (or the player went
// ashore); false if blocked.
bool Game::sail_step(int dx, int dy)
{
  Tripoint deck = to_local(boat.pos);
  Tripoint next(deck.x + dx, deck.y + dy, deck.z);
  std::string why;
  int hx = dx, hy = dy;
  bool ok = footprint_ok(next, hx, hy, true, &why);
  if (!ok && (boat.headx != dx || boat.heady != dy)) {
    std::string why2;                         // slide, keeping the heading
    if (footprint_ok(next, boat.headx, boat.heady, true, &why2)) {
      ok = true;
      hx = boat.headx;
      hy = boat.heady;
    }
  }
  if (ok) {
    std::vector<Tripoint> before = boat_tiles();
    wake.push_back(boat.pos);
    if (wake.size() > 6) wake.erase(wake.begin());
    boat.pos = to_absolute(next);
    boat.headx = hx;
    boat.heady = hy;
    player->pos = next;
    player->use_ap(boat.move_cost *
                   (100 - 3 * std::min(10, player->skills.get_level(SKILL_DRIVING))) /
                   100);
    std::vector<Tripoint> t = boat_tiles();
    bool reef = false;
    for (int i = 0; i < t.size(); i++) {
// Only a reef the hull has just come onto does damage.  `before` and `t`
// are in the same local frame (the map hasn't shifted since).
      if (map->get_name(t[i]) == "reef") {
        bool was = false;
        for (int k = 0; k < before.size() && !was; k++) {
          was = (before[k] == t[i]);
        }
        reef = reef || !was;
      }
      check_flotsam(t[i]);                    // haul in what's under the hull
    }
    if (reef) damage_hull(rng(2, 5), "The hull grinds over a reef!");
    rough_water_tick(player_world_tile());
    sea_tick();
    return true;
  }
// Blocked.  Land beyond the hull in that direction?  Go ashore there.
  for (int k = 1; k <= boat.length; k++) {
    Tripoint p(player->pos.x + dx * k, player->pos.y + dy * k, player->pos.z);
    if (boat_occupies(p)) continue;
    if (!map->has_flag(TF_WATER, p) && player->can_move_to(map, p.x, p.y) &&
        !entities.entity_at(p)) {
      if (!SETTINGS.opt[OPT_ASHORE] || msg_query_yn("Go ashore?")) {
        aboard = false;
        player->pos = p;
        player->use_ap(100);
        add_msg("You step ashore.  The %s rides at anchor behind you.",
                boat.name.c_str());
      }
      return true;
    }
    break;
  }
  if (why == "land" || why == "edge") {
    add_msg("There's no room for the %s that way.", boat.name.c_str());
  } else if (!why.empty()) {
    add_msg("%s is in the way.", capitalize(why).c_str());
  } else {
    add_msg("You can't sail there.");
  }
  return false;
}

// How many reef tiles the hull would lie over (for planning a course)
int Game::footprint_reefs(Tripoint deck, int hx, int hy)
{
  std::vector<Tripoint> t = boat_footprint(deck, hx, hy);
  int n = 0;
  for (int i = 0; i < t.size(); i++) {
    if (map->get_name(t[i]) == "reef") n++;
  }
  return n;
}

// Snakeskin: the world ends in a wall of fog and breakers WORLD_EDGE leagues
// in from the chart's edge.  Nothing gets past it: not a boat, not a swimmer.
bool Game::beyond_world_edge(Tripoint local)
{
  if (!map) return false;
  Tripoint a = to_absolute(local);
  const int lo = WORLD_EDGE * SUBMAP_SIZE, hi = (WORLDMAP_SIZE - WORLD_EDGE) * SUBMAP_SIZE;
  return a.x < lo || a.y < lo || a.x >= hi || a.y >= hi;
}
