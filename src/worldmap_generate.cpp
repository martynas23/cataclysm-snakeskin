#include "worldmap.h"
#include "biome.h"
#include "rng.h"
#include "globals.h"
#include "window.h"
#include <math.h>
#include <ctime>
#include <cstdlib>
#include <sstream>
#include <queue>
#include <algorithm>
#include <functional>

/* Snakeskin world generation.
 *
 * The world is built the way a physical world would be, in stages:
 *   1. Landforms: one fractal height field.  One edge of the map rises into the
 *      mainland; elsewhere only the high points break the sea, as islands and
 *      island arcs.  A shallow shelf off the mainland makes islands denser there.
 *   2. Islands: connected landmasses get ids (0 = home, 1 = mainland).
 *   3. Climate: the lie of warm and cold country (biomes only: the air is the same all over); rainfall from noise,
 *      distance to the sea and altitude.
 *   4. Hydrology: depressions are filled (priority flood), water flows
 *      downhill to the sea, and tiles with enough upstream rain become river.
 *      Deep depressions become lakes; a few big rivers enter from inland.
 *   5. Biomes from climate, then coasts (beach / mangrove / salt marsh).
 *   6. Old-world towns: one great city on the mainland coast, towns inland and
 *      on the larger islands, roads within each landmass.
 *   7. Danger: rises toward the mainland; it drives monster placement.
 */

Worldgen_progress WORLDGEN_PROGRESS = NULL;

namespace {

const int &W = WORLDMAP_SIZE;     // the side of the world being made

void progress(Worldmap* world, std::string stage)
{
  if (WORLDGEN_PROGRESS) {
    WORLDGEN_PROGRESS(world, stage, 0);
  }
}

struct Value_noise
{
  int period;
  std::vector<float> lattice;

  Value_noise(int P = 256) : period(P), lattice(P * P)
  {
    for (int i = 0; i < lattice.size(); i++) {
      lattice[i] = rng(0, 20000) / 10000.0f - 1.0f;
    }
  }

  float v(int i, int j)
  {
    i = ((i % period) + period) % period;
    j = ((j % period) + period) % period;
    return lattice[i * period + j];
  }

  float at(float x, float y)
  {
    int x0 = (int)floor(x), y0 = (int)floor(y);
    float fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    float a = v(x0, y0)     + (v(x0 + 1, y0)     - v(x0, y0))     * fx;
    float b = v(x0, y0 + 1) + (v(x0 + 1, y0 + 1) - v(x0, y0 + 1)) * fx;
    return a + (b - a) * fy;
  }

// Fractal sum of octaves; result is roughly in [-0.7, 0.7]
  float fbm(float x, float y, float freq, int octaves)
  {
    float sum = 0, amp = 1, norm = 0;
    for (int o = 0; o < octaves; o++) {
      sum  += amp * at(x * freq + o * 17.31f, y * freq + o * 31.77f);
      norm += amp;
      amp  *= 0.5f;
      freq *= 2.0f;
    }
    return sum / norm;
  }
};

bool inbounds(int x, int y)
{
  return (x >= 0 && x < W && y >= 0 && y < W);
}

// Snakeskin: the mainland's coastline, as a depth from its edge, for each
// position along it (generate_landforms fills it; separate_mainland uses it)
std::vector<float> COASTLINE;

const int DX4[4] = { -1, 1,  0, 0 };
const int DY4[4] = {  0, 0, -1, 1 };

// Distance from the mainland edge, and position along it.
void edge_coords(int side, int x, int y, int &depth, int &along)
{
  switch (side) {
    case 0:  depth = y;         along = x; break;
    case 1:  depth = W - 1 - x; along = y; break;
    case 2:  depth = W - 1 - y; along = x; break;
    default: depth = x;         along = y; break;
  }
}

// Multi-source BFS distance (4-connected) from every tile where src is true,
// moving only through tiles where pass is true.  Unreached tiles get 9999.
std::vector<int> bfs_distance(const std::vector<bool> &src,
                              const std::vector<bool> &pass, bool diagonal)
{
  std::vector<int> dist(W * W, 9999);
  std::queue<int> q;
  for (int i = 0; i < W * W; i++) {
    if (src[i]) {
      dist[i] = 0;
      q.push(i);
    }
  }
  while (!q.empty()) {
    int i = q.front();
    q.pop();
    int x = i / W, y = i % W;
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        if ((dx == 0 && dy == 0) || (!diagonal && dx != 0 && dy != 0)) {
          continue;
        }
        int nx = x + dx, ny = y + dy;
        if (!inbounds(nx, ny)) {
          continue;
        }
        int n = nx * W + ny;
        if (pass[n] && dist[n] > dist[i] + 1) {
          dist[n] = dist[i] + 1;
          q.push(n);
        }
      }
    }
  }
  return dist;
}

} // namespace

// Snakeskin: a world's own dice.  The same seed and settings make the same
// world, the same history if it's let run on, and the same places round the
// same start.  Afterwards the game goes back to chance (except under --seed,
// where everything is meant to repeat).
void Worldmap::seed_dice(int salt)
{
  if (params.seed < 0) return;
  srand(salt == 0 ? (unsigned int)params.seed :
                    stir((unsigned int)params.seed + (unsigned int)salt * 1000003u));
}

void Worldmap::free_dice()
{
  static unsigned int calls = 0;
  if (FIXED_SEED < 0) srand((unsigned int)time(NULL) * 31u + ++calls * 7919u);
}

int Worldmap::the_dead(int n)
{
  int pct = params[WP_DEAD];
  if (pct == 100 || n <= 0) return n;
  return n * pct / 100 + (rng(1, 100) <= n * pct % 100 ? 1 : 0);
}

void Worldmap::generate()
{
  static bool fixed_used = false;
  if (params.seed < 0) {
    if (FIXED_SEED >= 0 && !fixed_used) {
      params.seed = FIXED_SEED;
      params.seed_text = FIXED_SEED_TEXT;
      fixed_used = true;
    } else {
      params.roll_seed();
    }
  }
  params.pick_mix();
  seed_dice(0);
// Snakeskin: forget the last world's stamped settlements (a reroll)
  port_original.clear();
  footprint.clear();
  reset_layers();

  history.clear();
  start_island = 0;
  start_settlement = -1;
  std::fill(altitude.begin(), altitude.end(), -100);
  progress(this, "Raising the land from the sea");
// The home island must not be joined to the mainland; reroll if it is.
  const int TRIES = 60;
  for (int attempt = 1; attempt <= TRIES; attempt++) {
    Point home;
    generate_landforms(home);
    separate_mainland(home);
    if (find_islands(home, attempt < TRIES)) {
      break;
    }
  }

  progress(this, "Charting islands and coasts");
  generate_climate();
  progress(this, "Bringing the rains");

  std::vector<bool> river(W * W, false), lake(W * W, false);
  generate_hydrology(river, lake);
  assign_biomes(river, lake);
  progress(this, "Carving rivers, growing forests");
  place_cities();
  progress(this, "Building the old world's cities");

// Add some bonuses / road bonuses
// See worldmap.h for BONUS_SPACING definition
  for (int x = BONUS_SPACING; x < W; x += BONUS_SPACING) {
    for (int y = BONUS_SPACING; y < W; y += BONUS_SPACING) {
      if (!one_in(3)) {
        add_bonus(x, y);
      }
    }
  }

  compute_danger();
  history.simulate(this);
  apply_history();
  place_monsters();
  place_people();
  place_wildlife();
  place_landmarks();
  island_threats();
  compute_roughness();
  if (!history.islands.empty()) {
    start_settlement = history.islands[0].settlement;
  }
  free_dice();
}

std::vector<Point> Worldmap::history_changed(const std::vector<int> &sets)
{
  std::set<int> touched;
  std::set<int> which(sets.begin(), sets.end());
  for (std::map<int, int>::iterator it = footprint.begin(); it != footprint.end(); it++) {
    if (which.count(it->second)) touched.insert(it->first);
  }
  std::map<int, int> before = footprint;
  apply_history(false);
  for (std::map<int, int>::iterator it = footprint.begin(); it != footprint.end(); it++) {
    if (which.count(it->second)) touched.insert(it->first);
    std::map<int, int>::iterator b = before.find(it->first);
    if (b == before.end() || b->second != it->second) {
      touched.insert(it->first);
      which.insert(it->second);
    }
  }
  for (std::map<int, int>::iterator b = before.begin(); b != before.end(); b++) {
    if (!footprint.count(b->first)) touched.insert(b->first);
  }
  for (int k = 0; k < sets.size(); k++) {
    if (sets[k] >= 0 && sets[k] < history.settlements.size()) {
      Point p = history.settlements[sets[k]].pos;
      touched.insert(idx(p.x, p.y));
    }
  }
  Monster_genus *people  = MONSTER_GENERA.lookup_name("people"),
                *bandits = MONSTER_GENERA.lookup_name("bandits"),
                *zombies = MONSTER_GENERA.lookup_name("zombies");
  std::vector<Point> ret;
  for (std::set<int>::iterator it = touched.begin(); it != touched.end(); it++) {
    int x = *it / W, y = *it % W;
    ret.push_back(Point(x, y));
    std::vector<Monster_spawn> &m = tiles[x][y].monsters;
    m.clear();
    int s = -1;
    if (footprint.count(*it)) s = footprint[*it];
    for (int k = 0; k < sets.size(); k++) {
      if (sets[k] >= 0 && history.settlements[sets[k]].pos == Point(x, y)) s = sets[k];
    }
    if (s < 0 || !people || !bandits || !zombies) continue;
    Hist_settlement &set = history.settlements[s];
    Monster_spawn sp;
    sp.population = 0;
    if (set.state == SETTLEMENT_ALIVE) {
      bool lair = (history.factions[set.faction].type == FACTION_BANDITS);
      sp.genus = lair ? bandits : people;
      sp.population = people_target(s, Point(x, y));
    } else if (set.state != SETTLEMENT_ABANDONED) {
      sp.genus = zombies;
      sp.population = the_dead((set.state == SETTLEMENT_OVERRUN) ? rng(3, 7) : rng(0, 2));
    }
    if (sp.population > 0) m.push_back(sp);
  }
  return ret;
}

void Worldmap::clear_island_dead(int island)
{
  std::vector<Point> pts = get_island_points(island);
  for (int i = 0; i < pts.size(); i++) {
    std::vector<Monster_spawn> &m = tiles[pts[i].x][pts[i].y].monsters;
    for (int k = (int)m.size() - 1; k >= 0; k--) {
      if (m[k].genus && m[k].genus->name == "zombies") m.erase(m.begin() + k);
    }
  }
}

void Worldmap::preview_start(int settlement)
{
  if (settlement < 0 || settlement >= history.settlements.size()) return;
  Point p = history.settlements[settlement].pos;
  start_island = get_island_id(p.x, p.y);
  compute_danger();
  compute_roughness();
}

void Worldmap::settle_start(int settlement)
{
  if (settlement < 0 || settlement >= history.settlements.size()) return;
  start_settlement = settlement;
  preview_start(settlement);
  if (!has_wildlife()) place_wildlife();   // a world made before animals were placed
}

void Worldmap::set_start(int settlement)
{
  if (settlement < 0 || settlement >= history.settlements.size()) return;
  seed_dice(100000 + settlement);
  start_settlement = settlement;
  Point p = history.settlements[settlement].pos;
  start_island = get_island_id(p.x, p.y);
// The abandoned places go where the new rings say: put their ground back
  for (int i = 0; i < landmarks.size(); i++) {
    Landmark &L = landmarks[i];
    for (int k = 0; k < L.tiles.size() && k < L.original.size(); k++) {
      if (L.original[k]) tiles[L.tiles[k].x][L.tiles[k].y].terrain = L.original[k];
      tiles[L.tiles[k].x][L.tiles[k].y].monsters.clear();
    }
  }
  landmarks.clear();
  compute_danger();
  apply_history();
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      tiles[x][y].monsters.clear();
    }
  }
  place_monsters();
  place_people();
  place_wildlife();
  place_landmarks();
  island_threats();
  compute_roughness();
  free_dice();
}

void Worldmap::advance_history(int years)
{
  seed_dice(history.present_year);
  history.advance(this, years);
// Danger and monsters depend on who holds what, so rebuild them
  compute_danger();
  apply_history();
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      tiles[x][y].monsters.clear();
    }
  }
  place_monsters();
  place_people();
  place_wildlife();
  island_threats();
  landmark_monsters();
  free_dice();
}

// Islanders in villages and at harbors, bandits in camps, the dead (or not)
// in ruins - depending on how each place met its end.
// Snakeskin: on a settled island, the dead outside the walls depend on how
// the island's doing - quiet islands are swept clean, half-overrun ones crawl
void Worldmap::island_threats()
{
  Monster_genus* zombies = MONSTER_GENERA.lookup_name("zombies");
  if (!zombies) return;
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      int i = idx(x, y);
      if (altitude[i] <= 0 || footprint.count(i)) continue;
      Hist_island* isl = history.get_island(get_island_id(x, y));
      if (!isl || isl->settlement == -1) continue;
      Hist_settlement &set = history.settlements[isl->settlement];
      if (set.pos == Point(x, y)) continue;
      if (isl->second != -1 && history.settlements[isl->second].pos == Point(x, y)) {
        continue;
      }
      int threat = history.island_threat(isl->id);
      std::vector<Monster_spawn> &m = tiles[x][y].monsters;
      if (threat == 0) {
        for (int k = m.size() - 1; k >= 0; k--) {
          if (m[k].genus == zombies) m.erase(m.begin() + k);
        }
      } else if (threat == 2 && rng(1, 100) <= 70) {
        Monster_spawn sp;
        sp.genus = zombies;
        sp.population = the_dead(rng(2, 4));
        if (sp.population > 0) m.push_back(sp);
      }
    }
  }
}

std::vector<Point> Worldmap::settlement_tiles(int s)
{
  std::vector<Point> ret;
  if (s < 0 || s >= history.settlements.size()) return ret;
  ret.push_back(history.settlements[s].pos);
  for (std::map<int, int>::iterator it = footprint.begin(); it != footprint.end(); it++) {
    Point p(it->first / W, it->first % W);
    if (it->second == s && p != ret[0]) ret.push_back(p);
  }
  return ret;
}

int Worldmap::people_total(int s)
{
  if (s < 0 || s >= history.settlements.size()) return 0;
  Hist_settlement &set = history.settlements[s];
  if (set.state != SETTLEMENT_ALIVE) return 0;
  bool lair = (history.factions[set.faction].type == FACTION_BANDITS);
  return lair ? std::max(4, std::min(30, set.population / 15)) :
                std::max(4, std::min(60, set.population / 18));
}

int Worldmap::people_target(int s, Point tile)
{
  std::vector<Point> t = settlement_tiles(s);
  int total = people_total(s);
  for (int i = 0; i < t.size(); i++) {
    if (t[i] == tile) return total / (int)t.size() + (i < total % (int)t.size() ? 1 : 0);
  }
  return 0;
}

void Worldmap::place_people()
{
  Monster_genus *people  = MONSTER_GENERA.lookup_name("people"),
                *bandits = MONSTER_GENERA.lookup_name("bandits"),
                *zombies = MONSTER_GENERA.lookup_name("zombies");
  if (!people || !bandits || !zombies) {
    return;
  }
  std::map<int, int> spots = footprint;
  for (int s = 0; s < history.settlements.size(); s++) {   // harbors too
    Hist_settlement &set = history.settlements[s];
    if (set.state == SETTLEMENT_ALIVE) {
      spots[idx(set.pos.x, set.pos.y)] = s;
    }
  }
  for (std::map<int, int>::iterator it = spots.begin(); it != spots.end();
       it++) {
    Worldmap_tile &t = tiles[it->first / W][it->first % W];
    Hist_settlement &set = history.settlements[it->second];
    Monster_spawn spawn;
    spawn.population = 0;
    if (set.state == SETTLEMENT_ALIVE) {
      t.monsters.clear();      // the living keep their streets clear
      bool lair = (history.factions[set.faction].type == FACTION_BANDITS);
      spawn.genus = lair ? bandits : people;
      spawn.population = people_target(it->second, Point(it->first / W, it->first % W));
    } else if (set.state == SETTLEMENT_OVERRUN) {
      spawn.genus = zombies;
      spawn.population = the_dead(rng(3, 7));
    } else if (set.state == SETTLEMENT_RAZED) {
      spawn.genus = zombies;
      spawn.population = the_dead(rng(0, 2));
    } else {
      t.monsters.clear();      // abandoned: just empty
    }
    if (spawn.population > 0) {
      t.monsters.push_back(spawn);
    }
  }
}

// Settled islands have been cleared of the dead; ruins are crawling with them.
void Worldmap::apply_history(bool adjust_danger)
{
// Harbors: put back whatever was under old ports, then build a port at every
// living settlement (bandit lairs too - they have their own sort of dock).
  World_terrain* port = WORLD_TERRAIN.lookup_name("port");
  for (std::map<int, World_terrain*>::iterator it = port_original.begin();
       it != port_original.end(); it++) {
    tiles[it->first / W][it->first % W].terrain = it->second;
  }
  port_original.clear();
  for (int s = 0; port && s < history.settlements.size(); s++) {
    Hist_settlement &set = history.settlements[s];
    if (set.state != SETTLEMENT_ALIVE) {
      continue;
    }
    int i = idx(set.pos.x, set.pos.y);
    if (port_original.count(i) == 0) {
      port_original[i] = tiles[set.pos.x][set.pos.y].terrain;
    }
    tiles[set.pos.x][set.pos.y].terrain = port;
  }

// Footprints: a village around each living harbor (bigger for more people),
// a camp at each bandit lair, and ruins where a settlement fell and nobody
// has resettled the island since.
  footprint.clear();
  World_terrain *t_village = WORLD_TERRAIN.lookup_name("village"),
                *t_camp    = WORLD_TERRAIN.lookup_name("bandit camp"),
                *t_ruins   = WORLD_TERRAIN.lookup_name("ruins");
  for (int s = 0; t_village && t_camp && t_ruins &&
                  s < history.settlements.size(); s++) {
    Hist_settlement &set = history.settlements[s];
    Hist_island* isl = history.get_island(set.island);
    if (!isl) {
      continue;
    }
    World_terrain* ter;
    int count;
    bool include_pos = false;
    if (set.state == SETTLEMENT_ALIVE) {
      bool lair = (history.factions[set.faction].type == FACTION_BANDITS);
      ter = lair ? t_camp : t_village;
      count = lair ? 2 : std::min(9, 1 + set.population / 150);
    } else {
      if (history.resettled(s)) {
        continue;            // resettled: the new settlement stands here now
      }
      ter = t_ruins;
      count = 3;
      include_pos = true;    // its old harbor is part of the ruin
    }
// Nearest suitable land around the settlement
    for (int r = (include_pos ? 0 : 1); r <= 3 && count > 0; r++) {
      for (int dx = -r; dx <= r && count > 0; dx++) {
        for (int dy = -r; dy <= r && count > 0; dy++) {
          if (std::max(abs(dx), abs(dy)) != r) {
            continue;
          }
          int x = set.pos.x + dx, y = set.pos.y + dy;
          if (x < 0 || y < 0 || x >= W || y >= W) {
            continue;
          }
          int i = idx(x, y);
          if (island_id[i] != set.island || altitude[i] <= 0 ||
              footprint.count(i) ||
              (tiles[x][y].terrain == port && !include_pos) ||
              (tiles[x][y].terrain->has_flag(WTF_WATER) && r > 0)) {
            continue;
          }
          if (port_original.count(i) == 0) {
            port_original[i] = tiles[x][y].terrain;
          }
          tiles[x][y].terrain = ter;
          footprint[i] = s;
          count--;
        }
      }
    }
  }

  for (int i = 0; adjust_danger && i < W * W; i++) {
    int id = island_id[i];
    if (id < 0) {
      continue;
    }
    switch (history.island_state(id)) {
      case ISLAND_SETTLED:
      case ISLAND_LAIR:
        danger[i] = std::max(2, danger[i] * 35 / 100);
        break;
      case ISLAND_RUINS:
        danger[i] = std::min(95, danger[i] + 25);
        break;
      default:
        break;
    }
  }
}

void Worldmap::generate_landforms(Point &home)
{
  Value_noise base, ridge, coast, region;
  mainland_side = rng(0, 3);

  std::vector<float> elev(W * W);
  std::vector<bool> open_sea(W * W, false);  // used to pick the sea level
  const float coast_depth = W * (params[WP_COAST] / 100.0f);
// The kind of world: how big its islands run, and how they lie
  const float freq = params.isle_freq();
  const int shape = params[WP_SHAPE];
  const float WEIGHT[4][3] = {       // the land's own lumps, long ridges, whole regions
    { 0.60f, 0.30f, 0.08f }, { 0.26f, 0.72f, 0.04f }, { 0.52f, 0.14f, 0.04f }, { 0.48f, 0.12f, 0.55f }
  };
  const float *wt = WEIGHT[shape];
  COASTLINE.assign(W, coast_depth);

  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int depth, along;
      edge_coords(mainland_side, x, y, depth, along);
// The mainland coast wanders in and out along the edge
      float cline = coast_depth + 14.0f * coast.fbm(along, 0.5f, 1 / 22.0f, 3);
      COASTLINE[along] = cline;
      float mainland = 1.0f / (1.0f + exp(-(cline - depth) / 2.5f));
      float off = depth - cline;
      float shelf = (off > 0 ? exp(-off / 22.0f) : 1.0f);

      float n = base.fbm(x, y, 1 / 12.0f * freq, 5);
      float g = region.fbm(x, y, shape == 3 ? 1 / 38.0f : 1 / 64.0f, 2);  // archipelagos vs open sea
      float r = 1.0f - fabs(ridge.fbm(x, y, 1 / 52.0f * freq, 3)) * 1.6f;
      if (r < 0) {
        r = 0;
      }
      r = r * r * r;                // sharp ridges: island arcs
      float e = wt[0] * n + wt[1] * r + wt[2] * g +
                0.50f * mainland + 0.12f * shelf;
      if (shape == 2) {             // a ring round the middle of the map
        float d = (sqrt((x - W / 2.0f) * (x - W / 2.0f) + (y - W / 2.0f) * (y - W / 2.0f)) -
                   W * 0.26f) / (W * 0.085f);
        e += 0.33f * exp(-d * d);
      }

// Keep the three other edges of the world open sea
      int de = W;
      for (int s = 0; s < 4; s++) {
        if (s == mainland_side) {
          continue;
        }
        int d2, a2;
        edge_coords(s, x, y, d2, a2);
        if (d2 < de) {
          de = d2;
        }
      }
      if (de < 9) {
        e -= (9 - de) / 9.0f * 0.9f * (1.0f - mainland);
      }

      elev[x * W + y] = e;
      open_sea[x * W + y] = (off > 10 && de >= 9);
    }
  }

// Sea level: about this fraction of the open-sea area becomes island
  std::vector<float> sample;
  for (int i = 0; i < W * W; i++) {
    if (open_sea[i]) {
      sample.push_back(elev[i]);
    }
  }
  std::sort(sample.begin(), sample.end());
  float sea = sample.empty() ? 0.5f : sample[(int)(sample.size() *
                                        ((100 - params[WP_LAND]) / 100.0f))];

// The home island: a guaranteed rise near the middle of the map
  int center = W / 2, shift = W / 15;
  int hx = rng(center - shift, center + shift),
      hy = rng(center - shift, center + shift);
  float bump = sea - elev[hx * W + hy];
  if (bump < 0) {
    bump = 0;
  }
  bump += 0.10f;
  for (int x = hx - 15; x <= hx + 15; x++) {
    for (int y = hy - 15; y <= hy + 15; y++) {
      if (inbounds(x, y)) {
        float d2 = (x - hx) * (x - hx) + (y - hy) * (y - hy);
        elev[x * W + y] += bump * exp(-d2 / (2 * 3.5f * 3.5f));
      }
    }
  }

  for (int i = 0; i < W * W; i++) {
    int a = (int)((elev[i] - sea) * 1000);
    if (a == 0) {
      a = (elev[i] > sea ? 1 : -1);
    }
    altitude[i] = a;
  }
  home = Point(hx, hy);
}

// Snakeskin: no peninsulas.
//
// The mainland ends at its coastline (COASTLINE): land past it is never
// mainland, however it joins on.  Any other land within CHANNEL tiles of the
// mainland sinks, so islands stand off the coast with open water between.
//
// Islands lose thin arms: an opening (erode, then grow back) with a disc 5
// tiles across trims every spit and neck narrower than that.  A rock too
// small to survive the opening at all is kept as it was.
void Worldmap::separate_mainland(Point home)
{
  const int CHANNEL = 4;
  std::vector<char> land(W * W, 0), main(W * W, 0);
  for (int i = 0; i < W * W; i++) land[i] = altitude[i] > 0;
// The mainland: land inside the coastline, reached from the edge
  std::vector<int> stack;
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int depth, along;
      edge_coords(mainland_side, x, y, depth, along);
      if (depth == 0 && land[x * W + y]) {
        main[x * W + y] = 1;
        stack.push_back(x * W + y);
      }
    }
  }
  while (!stack.empty()) {
    int t = stack.back();
    stack.pop_back();
    int x = t / W, y = t % W;
    for (int d = 0; d < 4; d++) {
      int nx = x + DX4[d], ny = y + DY4[d];
      if (!inbounds(nx, ny)) continue;
      int n = nx * W + ny;
      if (!land[n] || main[n]) continue;
      int depth, along;
      edge_coords(mainland_side, nx, ny, depth, along);
      if (depth > COASTLINE[along] + 0.5f) continue;
      main[n] = 1;
      stack.push_back(n);
    }
  }
// Sink everything else near it
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int i = x * W + y;
      if (!land[i] || main[i]) continue;
      bool near_main = false;
      for (int dx = -CHANNEL; dx <= CHANNEL && !near_main; dx++) {
        for (int dy = -CHANNEL; dy <= CHANNEL && !near_main; dy++) {
          if (dx * dx + dy * dy > CHANNEL * CHANNEL + 1) continue;
          int nx = x + dx, ny = y + dy;
          near_main = inbounds(nx, ny) && main[nx * W + ny];
        }
      }
      if (near_main) {
        altitude[i] = -20;
        land[i] = 0;
      }
    }
  }
// Snakeskin: room between islands.  Two islands closer than their channel
// lose the smaller one's near shore (the home island never gives way).  The
// channel widens with the smaller island's size - rocks may sit close, but
// two big islands stand well apart - and a little more beside a big one.
  {
    std::vector<int> comp(W * W, -1), csize;
    for (int i = 0; i < W * W; i++) {
      if (!land[i] || main[i] || comp[i] != -1) continue;
      int c = csize.size(), n = 0;
      std::vector<int> st(1, i);
      comp[i] = c;
      while (!st.empty()) {
        int t = st.back();
        st.pop_back();
        n++;
        int x = t / W, y = t % W;
        for (int d = 0; d < 4; d++) {
          int nx = x + DX4[d], ny = y + DY4[d];
          if (!inbounds(nx, ny)) continue;
          int k = nx * W + ny;
          if (land[k] && !main[k] && comp[k] == -1) {
            comp[k] = c;
            st.push_back(k);
          }
        }
      }
      csize.push_back(n);
    }
    int home_comp = inbounds(home.x, home.y) ? comp[home.x * W + home.y] : -1;
    const int REACH = 7;
    std::vector<int> sink;
    for (int i = 0; i < W * W; i++) {
      int a = comp[i];
      if (a == -1 || a == home_comp) continue;
      int x = i / W, y = i % W;
      bool gone = false;
      for (int dx = -REACH; dx <= REACH && !gone; dx++) {
        for (int dy = -REACH; dy <= REACH && !gone; dy++) {
          int nx = x + dx, ny = y + dy;
          if (!inbounds(nx, ny)) continue;
          int b = comp[nx * W + ny];
          if (b == -1 || b == a) continue;
// The smaller gives way (the home island never does)
          bool yields = (b == home_comp || csize[a] < csize[b] ||
                         (csize[a] == csize[b] && a > b));
          if (!yields) continue;
          int small = std::min(csize[a], csize[b]),
              big = std::max(csize[a], csize[b]);
          int need = small < 20 ? 2 : small < 60 ? 3 : small < 150 ? 4 :
                     small < 300 ? 5 : 6;
          if (big >= 400) need++;
          need = std::min(need, REACH);
          gone = (dx * dx + dy * dy < need * need);
        }
      }
      if (gone) sink.push_back(i);
    }
    for (int k = 0; k < sink.size(); k++) {
      altitude[sink[k]] = -10;
      land[sink[k]] = 0;
    }
  }

// Trim the islands: erode with a disc of radius 2, grow back, and
  const int R = 2, R2 = R * R + 1;
  std::vector<char> core(W * W, 0), opened(W * W, 0);
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int i = x * W + y;
      if (!land[i] || main[i]) continue;
      bool solid = true;
      for (int dx = -R; dx <= R && solid; dx++) {
        for (int dy = -R; dy <= R && solid; dy++) {
          if (dx * dx + dy * dy > R2) continue;
          int nx = x + dx, ny = y + dy;
          solid = inbounds(nx, ny) && land[nx * W + ny] && !main[nx * W + ny];
        }
      }
      core[i] = solid;
    }
  }
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      if (!core[x * W + y]) continue;
      for (int dx = -R; dx <= R; dx++) {
        for (int dy = -R; dy <= R; dy++) {
          if (dx * dx + dy * dy > R2) continue;
          int nx = x + dx, ny = y + dy;
          if (inbounds(nx, ny)) opened[nx * W + ny] = 1;
        }
      }
    }
  }
// ... sink what the opening took off, unless it took the whole islet
  std::vector<char> seen(W * W, 0);
  for (int i = 0; i < W * W; i++) {
    if (!land[i] || main[i] || seen[i]) continue;
    std::vector<int> comp(1, i), st(1, i);
    seen[i] = 1;
    bool survives = false;
    while (!st.empty()) {
      int t = st.back();
      st.pop_back();
      survives = survives || opened[t];
      int x = t / W, y = t % W;
      for (int d = 0; d < 4; d++) {
        int nx = x + DX4[d], ny = y + DY4[d];
        if (!inbounds(nx, ny)) continue;
        int n = nx * W + ny;
        if (land[n] && !main[n] && !seen[n]) {
          seen[n] = 1;
          comp.push_back(n);
          st.push_back(n);
        }
      }
    }
    if (!survives) {
      if (comp.size() > 16) {               // a sliver, not a rock: drop it
        for (int k = 0; k < comp.size(); k++) altitude[comp[k]] = -10;
      }
      continue;
    }
    for (int k = 0; k < comp.size(); k++) {
      if (!opened[comp[k]]) altitude[comp[k]] = -10;
    }
  }
}

// With strict == false (the last attempt) we accept whatever we got.
bool Worldmap::find_islands(Point home_point, bool strict)
{
  int home = home_point.x * W + home_point.y;
  islands.clear();
  mainland_id = -1;
  std::fill(island_id.begin(), island_id.end(), -1);

// Label every 4-connected landmass
  std::vector<int> comp(W * W, -1);
  std::vector< std::vector<int> > members;
  for (int i = 0; i < W * W; i++) {
    if (altitude[i] <= 0 || comp[i] != -1) {
      continue;
    }
    int c = members.size();
    members.push_back(std::vector<int>());
    std::vector<int> stack(1, i);
    comp[i] = c;
    while (!stack.empty()) {
      int t = stack.back();
      stack.pop_back();
      members[c].push_back(t);
      int x = t / W, y = t % W;
      for (int d = 0; d < 4; d++) {
        int nx = x + DX4[d], ny = y + DY4[d];
        if (inbounds(nx, ny)) {
          int n = nx * W + ny;
          if (altitude[n] > 0 && comp[n] == -1) {
            comp[n] = c;
            stack.push_back(n);
          }
        }
      }
    }
  }
  if (comp[home] == -1) {   // can't happen (the bump guarantees land)
    altitude[home] = 1;
    comp[home] = members.size();
    members.push_back(std::vector<int>(1, home));
  }

// The mainland is the biggest landmass touching the mainland edge
  int main_comp = -1;
  for (int c = 0; c < members.size(); c++) {
    bool edge = false;
    for (int k = 0; !edge && k < members[c].size(); k++) {
      int depth, along;
      edge_coords(mainland_side, members[c][k] / W, members[c][k] % W,
                  depth, along);
      edge = (depth == 0);
    }
    if (edge && (main_comp == -1 ||
                 members[c].size() > members[main_comp].size())) {
      main_comp = c;
    }
  }
  if (main_comp == comp[home]) {
    if (strict) {
      return false;
    }
    main_comp = -1;
  }
// The home island should be a real island, not a rock or a continent
  if (strict && (main_comp == -1 || members[comp[home]].size() < 40 ||
                 members[comp[home]].size() > 300)) {
    return false;
  }

// Ids: home 0, mainland 1, then the rest from biggest to smallest
  std::vector<int> order;
  for (int c = 0; c < members.size(); c++) {
    if (c != main_comp && c != comp[home]) {
      order.push_back(c);
    }
  }
  for (int a = 0; a < order.size(); a++) {   // simple selection sort by size
    for (int b = a + 1; b < order.size(); b++) {
      if (members[order[b]].size() > members[order[a]].size()) {
        std::swap(order[a], order[b]);
      }
    }
  }
  if (main_comp != -1) {
    order.insert(order.begin(), main_comp);
  }
  order.insert(order.begin(), comp[home]);
  for (int id = 0; id < order.size(); id++) {
    std::vector<int> &m = members[order[id]];
    for (int k = 0; k < m.size(); k++) {
      island_id[m[k]] = id;
      add_point_to_island(Point(m[k] / W, m[k] % W), id);
    }
  }
  mainland_id = (main_comp != -1 ? 1 : -1);
  return true;
}

void Worldmap::generate_climate()
{
  Value_noise heat, rain;
  std::vector<bool> sea(W * W), land(W * W);
  for (int i = 0; i < W * W; i++) {
    sea[i]  = (altitude[i] <= 0);
    land[i] = !sea[i];
  }
  std::vector<int> coastdist = bfs_distance(sea, land, false);

  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int i = idx(x, y);
      int alt = altitude[i] > 0 ? altitude[i] : 0;
// The climate is the same all over (Worldmap::get_temperature); this layer only
// says which kind of country grows where - pine and moor, woods, swamp and
// sand - in patches some islands wide.  Height leans it towards pine and rock.
      float lie = 15.5f + 24.0f * heat.fbm(x, y, 1 / 38.0f, 2);
      float t = std::max(4.0f, std::min(27.0f, lie)) - alt / 110.0f + params[WP_HEAT];
      temperature[i] = (int)floor(t + 0.5f);

      float r = 52.0f + params[WP_RAIN] + 45.0f * rain.fbm(x, y, 1 / 42.0f, 3);
      int cd = coastdist[i] == 9999 ? 0 : coastdist[i];
      if (cd < 5) {
        r += (5 - cd) * 3;         // sea air
      } else {
        r -= (cd - 5) * 1.1f;      // the mainland interior dries out
      }
      r += alt / 70.0f;            // hills catch rain
      if (r < 0) {
        r = 0;
      } else if (r > 100) {
        r = 100;
      }
      rainfall[i] = (int)r;
    }
  }
}

void Worldmap::generate_hydrology(std::vector<bool> &river,
                                  std::vector<bool> &lake)
{
// Priority flood: water reaches every land tile from the sea along a path
// that never goes uphill (after filling pits).  down[] points downstream.
  std::vector<int> filled(W * W), down(W * W, -1), order;
  std::vector<bool> done(W * W, false);
  typedef std::pair<int, int> Entry;
  std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry> > pq;
  for (int i = 0; i < W * W; i++) {
    if (altitude[i] <= 0) {
      filled[i] = altitude[i];
      done[i] = true;
      pq.push(Entry(filled[i], i));
    }
  }
  while (!pq.empty()) {
    Entry e = pq.top();
    pq.pop();
    int i = e.second, x = i / W, y = i % W;
    for (int d = 0; d < 4; d++) {
      int nx = x + DX4[d], ny = y + DY4[d];
      if (!inbounds(nx, ny)) {
        continue;
      }
      int n = nx * W + ny;
      if (done[n]) {
        continue;
      }
      done[n] = true;
      filled[n] = std::max(altitude[n], filled[i] + 1);
      down[n] = i;
      order.push_back(n);
      pq.push(Entry(filled[n], n));
    }
  }

// Flow accumulation, upstream first
  std::vector<int> acc(W * W, 0);
  for (int i = 0; i < W * W; i++) {
    if (altitude[i] > 0) {
      acc[i] = rainfall[i];
    }
  }
// One or two great rivers flow in from the mainland interior, off the map
  int big_rivers = rng(1, 2);
  for (int b = 0; b < big_rivers; b++) {
    int along = rng(W / 6, W - W / 6), x, y;
    switch (mainland_side) {
      case 0:  x = along; y = 0;     break;
      case 1:  x = W - 1; y = along; break;
      case 2:  x = along; y = W - 1; break;
      default: x = 0;     y = along; break;
    }
    if (altitude[idx(x, y)] > 0) {
      acc[idx(x, y)] += rng(6000, 12000);
    }
  }
  for (int k = order.size() - 1; k >= 0; k--) {
    int n = order[k];
    if (down[n] >= 0 && altitude[down[n]] > 0) {
      acc[down[n]] += acc[n];
    }
  }

  for (int i = 0; i < W * W; i++) {
    if (altitude[i] <= 0) {
      continue;
    }
    if (filled[i] - altitude[i] >= 70) {
      lake[i] = true;
    } else if (acc[i] >= 2600) {
      river[i] = true;
    }
  }
}

void Worldmap::assign_biomes(const std::vector<bool> &river,
                             const std::vector<bool> &lake)
{
  Biome *b_ocean  = BIOMES.lookup_name("ocean"),
        *b_grass  = BIOMES.lookup_name("grassland"),
        *b_forest = BIOMES.lookup_name("forest"),
        *b_swamp  = BIOMES.lookup_name("swamp"),
        *b_fungus = BIOMES.lookup_name("mushroom forest"),
        *b_rocky  = BIOMES.lookup_name("rocky"),
        *b_lake   = BIOMES.lookup_name("lake"),
// Snakeskin biomes
        *b_deep   = BIOMES.lookup_name("deep forest"),
        *b_pine   = BIOMES.lookup_name("pine woods"),
        *b_burnt  = BIOMES.lookup_name("burnt woods"),
        *b_orch   = BIOMES.lookup_name("wild orchard"),
        *b_meadow = BIOMES.lookup_name("meadow"),
        *b_scrub  = BIOMES.lookup_name("scrubland"),
        *b_desert = BIOMES.lookup_name("desert"),
        *b_moor   = BIOMES.lookup_name("moor");
  Value_noise blight, shadow, fire, orchard, flowers;

  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int i = idx(x, y);
      int alt = altitude[i], t = temperature[i], r = rainfall[i];
// Rain shadows: whole regions far drier than the sea air alone would make
// them, so some islands are scrub and sand while their neighbours are woods
      float dry = shadow.fbm(x, y, 1 / 34.0f, 2);
      if (dry > 0.05f) {
        r -= (int)((dry - 0.05f) * 150);
      }
      Biome* b;
      if (alt <= 0) {
        b = b_ocean;
      } else if (lake[i]) {
        b = b_lake;
      } else if (alt > 620 || (alt > 420 && r < 35)) {
        b = b_rocky;
      } else if (t >= 17 && r >= 66 && alt < 140) {
        b = b_swamp;
      } else if (r >= 50 && blight.fbm(x, y, 1 / 14.0f, 2) > 0.47f) {
        b = b_fungus;
      } else if (t >= 14 && r < 26) {
        b = b_desert;
      } else if (t >= 10 && r < 38) {
        b = b_scrub;
      } else if (t < 9 && r < 46) {
        b = b_moor;                          // cold, windswept heath
      } else if (t >= 10 && t <= 21 && r < 62 &&
                 orchard.fbm(x, y, 1 / 7.0f, 2) > 0.40f) {
        b = b_orch;                          // an old orchard gone wild
      } else if (r >= 46 || t < 9) {
// Woods: pine in the cold and high up, old deep forest where it's wettest,
// and here and there a stretch the fires of the Fall burned out
        if (t < 10 || alt > 330) {
          b = b_pine;
        } else if (r >= 66) {
          b = b_deep;
        } else {
          b = b_forest;
        }
        if (fire.fbm(x, y, 1 / 11.0f, 2) > 0.47f) {
          b = b_burnt;
        }
      } else if (flowers.fbm(x, y, 1 / 18.0f, 2) > 0.0f) {
        b = b_meadow;
      } else {
        b = b_grass;
      }
      if (!b) {
        b = b_grass;
      }
      biomes[x][y] = b;
      tiles[x][y].terrain = b->pick_terrain();
      if (river[i]) {
        tiles[x][y].set_terrain("river");
      }
    }
  }

// Coasts
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      int i = idx(x, y);
      if (altitude[i] <= 0 || lake[i] || river[i]) {
        continue;
      }
      bool coastal = false;
      for (int dx = -1; !coastal && dx <= 1; dx++) {
        for (int dy = -1; !coastal && dy <= 1; dy++) {
          coastal = (inbounds(x + dx, y + dy) &&
                     altitude[idx(x + dx, y + dy)] <= 0);
        }
      }
      if (!coastal) {
        continue;
      }
      Biome* b = biomes[x][y];
      if (b == b_rocky) {
        continue;                                  // sea cliffs
      } else if (b == b_swamp) {
        tiles[x][y].set_terrain("salt marsh");
      } else if ((b == b_forest || b == b_deep) && temperature[i] >= 20) {
        tiles[x][y].set_terrain("mangrove");
      } else {
        tiles[x][y].set_terrain("beach");
      }
    }
  }
}

void Worldmap::place_cities()
{
  std::vector< std::vector<City_status> >
    city(W, std::vector<City_status>(W, CITY_NOTCITY));
  std::vector<Point> city_seeds;
  std::vector<int> city_radius;
  Biome* b_city = BIOMES.lookup_name("city");

  std::vector<bool> sea(W * W), land(W * W);
  for (int i = 0; i < W * W; i++) {
    sea[i]  = (altitude[i] <= 0);
    land[i] = !sea[i];
  }
  std::vector<int> coastdist = bfs_distance(sea, land, false);

// The great city of the old world, on the mainland coast
  {
    int target = rng(W / 4, W - W / 4);
    Point best(-1, -1);
    int best_score = 99999;
    for (int x = 0; x < W; x++) {
      for (int y = 0; y < W; y++) {
        int i = idx(x, y);
        if (island_id[i] != mainland_id || coastdist[i] < 4 ||
            coastdist[i] > 9 || tiles[x][y].terrain->has_flag(WTF_WATER)) {
          continue;
        }
        int depth, along;
        edge_coords(mainland_side, x, y, depth, along);
        int score = abs(along - target) * 4 + depth;
        if (score < best_score) {
          best_score = score;
          best = Point(x, y);
        }
      }
    }
    if (best.x != -1) {
      city_seeds.push_back(best);
      city_radius.push_back(rng(12, 15));
    }
  }

// Smaller towns: a few more on the mainland, and on the bigger islands
  std::vector<int> ids = get_island_ids();
  for (int k = 0; k < ids.size(); k++) {
    int id = ids[k];
    std::vector<Point> &pts = islands[id];
    int towns = 0, radius = 0;
    if (id == mainland_id) {
      towns = rng(3, 5);
    } else if (pts.size() >= 70) {
      towns = (rng(1, 10) <= 7 ? 1 : 0);
    } else if (pts.size() >= 30) {
      towns = (rng(1, 10) <= 3 || id == 0 ? 1 : 0);
    }
    for (int t = 0; t < towns; t++) {
      Point best(-1, -1);
      for (int tries = 0; tries < 60 && best.x == -1; tries++) {
        Point p = pts[rng(0, pts.size() - 1)];
        int i = idx(p.x, p.y);
        if (coastdist[i] < 2 || tiles[p.x][p.y].terrain->has_flag(WTF_WATER)) {
          continue;
        }
        bool too_close = false;
        for (int s = 0; s < city_seeds.size(); s++) {
          if (rl_dist(p, city_seeds[s]) < city_radius[s] + 10) {
            too_close = true;
          }
        }
        if (!too_close) {
          best = p;
        }
      }
      if (best.x != -1) {
        city_seeds.push_back(best);
        if (id == mainland_id) {
          city_radius.push_back(rng(4, 7));
        } else if (pts.size() >= 70) {
          city_radius.push_back(rng(3, 5));
        } else {
          city_radius.push_back(rng(2, 3));
        }
      }
    }
  }

// Mark the ground each town will grow over
  for (int s = 0; s < city_seeds.size(); s++) {
    Point c = city_seeds[s];
    int id = island_id[idx(c.x, c.y)], rad = city_radius[s];
    for (int x = c.x - rad; x <= c.x + rad; x++) {
      for (int y = c.y - rad; y <= c.y + rad; y++) {
        if (!inbounds(x, y) || island_id[idx(x, y)] != id ||
            tiles[x][y].terrain->has_flag(WTF_WATER)) {
          continue;
        }
        int dx = x - c.x, dy = y - c.y;
        if (dx * dx + dy * dy <= rad * rad + rng(-rad, rad)) {
          city[x][y] = CITY_RAW;
          biomes[x][y] = b_city;
          tiles[x][y].set_terrain("town square");
        }
      }
    }
    city[c.x][c.y] = CITY_RAW;
  }

// Roads: each town to the nearest other town on the same landmass
  for (int i = 0; i < city_seeds.size(); i++) {
    Point from = city_seeds[i];
    int id = island_id[idx(from.x, from.y)];
    int best = -1, best_dist = 99999;
    for (int j = 0; j < city_seeds.size(); j++) {
      Point to = city_seeds[j];
      if (j != i && island_id[idx(to.x, to.y)] == id &&
          rl_dist(from, to) < best_dist) {
        best = j;
        best_dist = rl_dist(from, to);
      }
    }
    if (best == -1) {
      continue;
    }
    Generic_map gmap = get_generic_map();
    Pathfinder pf(gmap);
    pf.set_allow_diagonal(false);
    pf.set_bounds(20);
    Path path = pf.get_path(PATH_A_STAR, from, city_seeds[best]);
    if (path.get_cost() <= 150000) {
      for (int n = 0; n < path.size(); n++) {
        Tripoint p = path[n];
        if (!tiles[p.x][p.y].terrain->has_flag(WTF_NO_ROAD)) {
          if (tiles[p.x][p.y].terrain->has_flag(WTF_BRIDGE)) {
            tiles[p.x][p.y].set_terrain("bridge");
          } else {
            tiles[p.x][p.y].set_terrain("road");
            if (city[p.x][p.y] != CITY_NOTCITY) {
              city[p.x][p.y] = CITY_ROAD;
            }
          }
        }
      }
    }
  }

// Now fill in cities!
  for (int i = 0; i < city_seeds.size(); i++) {
    std::vector<Point> active;
    active.push_back( city_seeds[i] );
    bool vertical_blocks = one_in(2);
    int block_size = rng(4, 8);

    while (!active.empty()) {
      int index = 0;
      Point p = active[index];
      if (( vertical_blocks && (p.x % 3 != 0 && p.y % block_size != 0)) ||
          (!vertical_blocks && (p.y % 3 != 0 && p.x % block_size != 0))   ) {
        index = rng(0, active.size() - 1);
        p = active[index];
      }
      active.erase(active.begin() + index);

      bool expansions = false;
      int roads = 0;
      City_status stat = city[p.x][p.y];
      for (int n = 0; n < 4; n++) {
        Point expand;
        switch (n) {
          case 0: expand = Point(p.x - 1, p.y    ); break;
          case 1: expand = Point(p.x + 1, p.y    ); break;
          case 2: expand = Point(p.x    , p.y - 1); break;
          case 3: expand = Point(p.x    , p.y + 1); break;
        }
        if (expand.x >= 0 && expand.x < WORLDMAP_SIZE &&
            expand.y >= 0 && expand.y < WORLDMAP_SIZE) {

          if (city[expand.x][expand.y] == CITY_RAW &&
              stat != CITY_BUILDING_CLOSED) {

            if (( vertical_blocks &&
                 (expand.x % 3 == 0 || expand.y % block_size == 0)) ||
                (!vertical_blocks && 
                 (expand.y % 3 == 0 || expand.x % block_size == 0))   ) {
              active.insert(active.begin(), expand);
            } else {
              active.push_back( expand );
            }

            city[expand.x][expand.y] = CITY_BUILDING;
// TODO: Set the distance range based on the city's size?
            if (rl_dist(expand, city_seeds[i]) <= rng(3, 10) ||
                one_in(20)) {
              tiles[expand.x][expand.y].terrain = random_shop();
            } else {
              tiles[expand.x][expand.y].set_terrain("house");
            }
            expansions = true;

          } else if (city[expand.x][expand.y] == CITY_ROAD) {
            if (stat != CITY_BUILDING_CLOSED) {
              active.push_back( expand );
            }
            roads++;

          } else if (city[expand.x][expand.y] == CITY_ROAD_CLOSED) {
            roads++;

          } else if (city[expand.x][expand.y] == CITY_BUILDING && 
                     stat != CITY_BUILDING_CLOSED) {
            city[expand.x][expand.y] = CITY_BUILDING_CLOSED;
          }

        }
       
        if (!expansions) {
          bool block_closer = (( vertical_blocks && p.x % 3 == 0) ||
                               (!vertical_blocks && p.y % 3 == 0)   );
          if (block_closer) {
            if (vertical_blocks && p.y % block_size != 1 &&
                                   p.y % block_size != block_size - 1) {
              block_closer = false;
            } else if (!vertical_blocks && p.x % block_size != 1 &&
                                           p.x % block_size != block_size - 1) {
              block_closer = false;
            }
          }
          if (roads == 2 && block_closer) {
            city[p.x][p.y] = CITY_ROAD_CLOSED;
            tiles[p.x][p.y].set_terrain("road");
          } else if (city[p.x][p.y] == CITY_BUILDING) {
            city[p.x][p.y] = CITY_BUILDING_CLOSED;
          } else if (city[p.x][p.y] == CITY_ROAD) {
            city[p.x][p.y] = CITY_ROAD_CLOSED;
          }
        } else {
          city[p.x][p.y] = CITY_ROAD_CLOSED;
          tiles[p.x][p.y].set_terrain("road");
        }
      }
    }
  }

// Any town ground left unbuilt becomes open field
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      if (city[x][y] == CITY_RAW) {
        biomes[x][y] = BIOMES.lookup_name("grassland");
        bool coastal = false;
        for (int dx = -1; dx <= 1; dx++) {
          for (int dy = -1; dy <= 1; dy++) {
            if (inbounds(x + dx, y + dy) &&
                altitude[idx(x + dx, y + dy)] <= 0) {
              coastal = true;
            }
          }
        }
        tiles[x][y].set_terrain(coastal ? "beach" : "field");
      }
    }
  }
}

void Worldmap::compute_danger()
{
  std::vector<bool> src(W * W), all(W * W, true);
  for (int i = 0; i < W * W; i++) {
    src[i] = (island_id[i] == mainland_id);
  }
  std::vector<int> dist = bfs_distance(src, all, true);
  int home_dist = 9999;
  for (int i = 0; i < W * W; i++) {
    if (island_id[i] == start_island && dist[i] < home_dist) {
      home_dist = dist[i];
    }
  }
  if (home_dist < 1 || home_dist == 9999) {
    home_dist = W / 3;
  }
// Snakeskin: home waters are quiet, and danger climbs the farther out you go
// in any direction - rings round home, their edges roughened by noise, so
// every side of the world has its middle and its far, deadly waters.  Close
// to the mainland it is deadlier still.
  int hx = 0, hy = 0, hn = 0;
  for (int i = 0; i < W * W; i++) {
    if (island_id[i] == start_island) { hx += i / W; hy += i % W; hn++; }
  }
  if (hn) { hx /= hn; hy /= hn; } else { hx = hy = W / 2; }
// The rings lie as wide as the world is (and as the settings ask)
  const float wide = params.scale() * params[WP_CALM] / 100.0f;
// but the calm (to 55 on a normal world) less than the world on a big one;
// the heavy seas (to 100) start sooner there and end where they would have
  const float calm_end = 55 * params.calm_scale() * params[WP_CALM] / 100.0f,
              heavy_end = 100 * wide;
  const bool big = params.scale() > 1;
  Value_noise wobble;
  for (int i = 0; i < W * W; i++) {
    int x = i / W, y = i % W;
    if (island_id[i] == mainland_id) {
      danger[i] = 100;
      continue;
    }
    if (island_id[i] == start_island) {
      danger[i] = 3;
      continue;
    }
    float d = sqrt((float)(x - hx) * (x - hx) + (float)(y - hy) * (y - hy));
    float out = d / wide;
    if (big && d < calm_end) out = 55 * d / calm_end;
    else if (big && d < heavy_end) out = 55 + 45 * (d - calm_end) / (heavy_end - calm_end);
    float ring = (out + 24.0f) / 144.0f + 0.10f * wobble.fbm(x, y, 1 / 26.0f, 3);
    ring = std::max(0.0f, std::min(1.0f, ring));
    float m = 0.0f;
    if (dist[i] <= home_dist) m = 1.0f - (float)dist[i] / home_dist;
    float f = std::max(0.80f * pow(ring, 1.3f), pow(m, 1.5f));
    danger[i] = 8 + (int)(82 * f);
  }
}

void Worldmap::place_monsters()
{
  Monster_genus* zombies = MONSTER_GENERA.lookup_name("zombies");
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      if (biomes[x][y]) {
        Variable_monster_genus var = biomes[x][y]->monsters;
// Decide how many genera to place here.
        int placed = var.pick_number();
        if (placed > 0) {
          std::vector<Monster_genus*> gens = var.pick(placed);
          for (int i = 0; i < gens.size(); i++) {
            Monster_genus* genus = gens[i];
            int population = biomes[x][y]->monster_population.roll() / placed;
            if (genus == zombies && get_island_id(x, y) != get_mainland_id()) {
              population = the_dead(population);
            }
            if (genus && population > 0) {
              Monster_spawn tmpspawn;
              tmpspawn.genus = genus;
              tmpspawn.population = population;
              tiles[x][y].monsters.push_back(tmpspawn);
            }
          }
        }
      }
// Snakeskin: the dead get thicker toward the mainland
      int i = idx(x, y);
      if (zombies && altitude[i] > 0 && danger[i] > 0 &&
          !tiles[x][y].terrain->has_flag(WTF_WATER) &&
          rng(1, 100) <= danger[i]) {
        Monster_spawn tmpspawn;
        tmpspawn.genus = zombies;
        tmpspawn.population = rng(1, 1 + danger[i] / 12);
        if (biomes[x][y] && biomes[x][y]->has_flag(BIOME_FLAG_CITY)) {
          tmpspawn.population += danger[i] / 10;
        }
// The mainland: hordes - every tile crawling, and now and then a mass of them
        if (get_island_id(x, y) == get_mainland_id()) {
          tmpspawn.population = rng(5, 12) + (one_in(7) ? rng(20, 35) : 0);
          if (biomes[x][y] && biomes[x][y]->has_flag(BIOME_FLAG_CITY)) {
            tmpspawn.population += rng(10, 20);
          }
        } else {
          tmpspawn.population = the_dead(tmpspawn.population);
        }
        if (tmpspawn.population > 0) tiles[x][y].monsters.push_back(tmpspawn);
      }
    }
  }
}

// Snakeskin: animals. The biomes listed none (only cities had creatures, and
// those were zombies), so crabs, rabbits, dogs and wolves never appeared and
// crab meat / raw meat could only come from the debug menu. By world terrain:
// crabs on beaches and marshes, rabbits in open country, wild dogs and wolves
// in the woods - never on the home island, where a new character starts out.
int Worldmap::place_wildlife()
{
  Monster_genus *crabs = MONSTER_GENERA.lookup_name("crabs"),
                *rabbits = MONSTER_GENERA.lookup_name("mutant rabbits"),
                *canis = MONSTER_GENERA.lookup_name("canis");
  int placed = 0;
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      int i = idx(x, y);
      World_terrain* t = tiles[x][y].terrain;
      if (!t || altitude[i] <= 0 || footprint.count(i)) continue;
      int isl = get_island_id(x, y);
      if (isl == get_mainland_id()) continue;     // the dead have eaten everything there
      const std::string &n = t->name;
      Monster_spawn sp;
      sp.genus = NULL;
      if (n == "beach" || n == "salt marsh" || n == "mangrove") {
        if (crabs && one_in(3)) { sp.genus = crabs; sp.population = rng(1, 3); }
      } else if (n == "field" || n == "meadow" || n == "scrubland" || n == "wild orchard" ||
                 n == "moor" || n == "farm plot" || n == "burnt woods") {
        if (rabbits && one_in(4)) { sp.genus = rabbits; sp.population = rng(1, 3); }
      } else if (n == "forest" || n == "deep forest" || n == "pine woods") {
        if (canis && isl != start_island && one_in(7)) {
          sp.genus = canis; sp.population = rng(1, 2);
        } else if (rabbits && one_in(6)) {
          sp.genus = rabbits; sp.population = rng(1, 2);
        }
      }
      if (sp.genus) {
        tiles[x][y].monsters.push_back(sp);
        placed++;
      }
    }
  }
  return placed;
}

bool Worldmap::has_wildlife()
{
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      std::vector<Monster_spawn> &m = tiles[x][y].monsters;
      for (int k = 0; k < m.size(); k++) {
        if (!m[k].genus) continue;
        const std::string &g = m[k].genus->name;
        if (g == "crabs" || g == "mutant rabbits" || g == "canis") return true;
      }
    }
  }
  return false;
}

void Worldmap::add_bonus(int x, int y, bool debug)
{
// Check if we can place a road bonus - they're preferred
  std::vector<Point> road_spots;
  for (int rx = x - BONUS_SPACING / 2;
       rx <= x + BONUS_SPACING / 2 && rx < WORLDMAP_SIZE - 1;
       rx++) {
    for (int ry = y - BONUS_SPACING / 2;
         ry <= y + BONUS_SPACING / 2 && ry < WORLDMAP_SIZE - 1;
         ry++) {
      if (has_flag(WTF_ROAD, rx, ry)) {
// It's a road; add all adjacent non-road tiles to the list
        for (int cx = rx - 1; cx <= rx + 1; cx++) {
          for (int cy = ry - 1; cy <= ry + 1; cy++) {
            if (!has_flag(WTF_ROAD, cx, cy)) {
              road_spots.push_back( Point(cx, cy) );
            }
          }
        }
      }
    }
  }
  int bx, by; // The actual spot we'll place our bonus
  bool road = false;
  if (road_spots.empty()) {
    bx = x + rng(0 - BONUS_SPACING / 2, BONUS_SPACING / 2);
    by = y + rng(0 - BONUS_SPACING / 2, BONUS_SPACING / 2);
    if (debug) {
      debugmsg("No road; [%d:%d] => [%d:%d]", x, y, bx, by);
    }
  } else {
    road = true;
    int index = rng(0, road_spots.size() - 1);
    bx = road_spots[index].x;
    by = road_spots[index].y;
    if (debug) {
      debugmsg("%d valid road spots; [%d:%d] => [%d:%d]",
               road_spots.size(), bx, by);
    }
  }
  if (bx < 0) {
    bx = 0;
  } else if (bx >= WORLDMAP_SIZE) {
    bx = WORLDMAP_SIZE - 1;
  }
  if (by < 0) {
    by = 0;
  } else if (by >= WORLDMAP_SIZE) {
    by = WORLDMAP_SIZE - 1;
  }
// Snakeskin: never drop a bonus into the sea, a lake or a river
  if (tiles[bx][by].terrain && tiles[bx][by].terrain->has_flag(WTF_WATER)) {
    return;
  }
// We've got our spot!  But what biome is it in...?
  Biome* bonus_biome = biomes[bx][by];
  World_terrain* bonus_ter = NULL;

  if (bonus_biome) {
    if (road) {
      bonus_ter = bonus_biome->pick_road_bonus();
    } else {
      bonus_ter = bonus_biome->pick_bonus();
    }

    if (bonus_ter) {
      if (debug) {
        debugmsg("Picked '%s'", bonus_ter->get_name().c_str());
      }
// Yay!  We're actually placing a real bonus.  So put it on the chosen tile...
      tiles[bx][by].terrain = bonus_ter;
// ... and if it spreads, maybe some adjacent tiles?
      int spread_points = bonus_ter->spread.roll();
      int surrounding = 0;  // For WTF_NO_SURROUND
      if (bonus_ter->spread_type == SPREAD_NULL) {
// TODO: Warn about this?  Shouldn't ever actually happen.
        spread_points = 0;
      }
      std::vector<Point> included;
      included.push_back( Point(bx, by) );
      while (spread_points > 0) {
        if (debug) {
          debugmsg("Spread points: %d", spread_points);
        }
        std::vector<Point> spread_targets;
        std::vector<Point> spread_preferred;
        switch (bonus_ter->spread_type) {

/* Yes, the below makes it more likely to spread to points adjacent to more than
 * one already-used point.  Not only is this easier to code, but it's also often
 * more desirable behavior, since it leads to centralized blobs rather than
 * stretched-out things.
 */
          case SPREAD_NORMAL:
            for (int i = 0; i < included.size(); i++) {
              for (int x = included[i].x - 1; x <= included[i].x + 1; x++) {
                for (int y = included[i].y - 1; y <= included[i].y + 1; y++) {
// Don't use diagonally-adjacent tiles
                  if (x == included[i].x || y == included[i].y) {
                    Worldmap_tile* target = get_tile(x, y);
                    if (target &&
                        target->terrain->spread_cost <= spread_points &&
                        (surrounding < 3 ||
                         !is_adjacent_no_diag(bx, by, x, y))) {
                      spread_targets.push_back( Point(x, y) );
                    }
                  }
                }
              }
            }
            break;

          case SPREAD_CENTER:
// By stopping as soon as we have targets, we always use the earliest point
            for (int i = 0; spread_targets.empty() && i < included.size(); i++){
              for (int x = included[i].x - 1; x <= included[i].x + 1; x++) {
                for (int y = included[i].y - 1; y <= included[i].y + 1; y++) {
// Don't use diagonally-adjacent tiles
                  if (x == included[i].x || y == included[i].y) {
                    Worldmap_tile* target = get_tile(x, y);
                    if (target &&
                        target->terrain->spread_cost <= spread_points &&
                        (surrounding < 3 ||
                         !is_adjacent_no_diag(bx, by, x, y))) {
                      spread_targets.push_back( Point(x, y) );
                    }
                  }
                }
              }
            }
            break;

          case SPREAD_ARMS:
            for (int i = 0; i < included.size(); i++) {
              for (int x = included[i].x - 1; x <= included[i].x + 1; x++) {
                for (int y = included[i].y - 1; y <= included[i].y + 1; y++) {
// Don't use diagonally-adjacent tiles
                  if (x == included[i].x || y == included[i].y) {
                    Worldmap_tile* target = get_tile(x, y);
                    if (target &&
                        target->terrain->spread_cost <= spread_points &&
                        (surrounding < 3 ||
                         !is_adjacent_no_diag(bx, by, x, y))) {
// Check if we would create an "arm"
                      bool arm = true;
                      for (int ax = x - 1; arm && ax <= x + 1; ax++) {
                        for (int ay = y - 1; arm && ay <= y + 1; ay++) {
                          if (ay == y) {
                            ay++; // Skip our own tile
                          }
                          for (int n = 0; arm && n < included.size(); n++) {
                            if (included[n].x == ax && included[n].y == ay) {
                              arm = false;
                            }
                          }
                        }
                      }
                      if (arm) {  // This is a preferred point!
                        spread_preferred.push_back( Point(x, y) );
                      } else {
                        spread_targets.push_back( Point(x, y) );
                      }
                    }
                  }
                }
              }
            }
            break;
                            
        } // switch (bonus_ter->spread_type)

        if (!spread_preferred.empty()) {
// Replace full target list with only-preferred target list
          spread_targets = spread_preferred;
        }
        if (spread_targets.empty()) { // Nowhere to go, so sad :(
          spread_points = 0;
          if (debug) {
            debugmsg("No valid spread targets.");
          }
        } else {
          Point spread = spread_targets[ rng(0, spread_targets.size() - 1) ];
// For WTF_NO_SURROUND
          if (is_adjacent_no_diag( Point(bx, by), spread )) {
            surrounding++;
          }
          included.push_back(spread);
          Worldmap_tile* target = get_tile(spread);
          spread_points -= target->terrain->spread_cost;
// If bonus_ter has spread options, pick one; otherwise, keep the terrain
          if (bonus_ter->spread_options.empty()) {
            target->terrain = bonus_ter;
            if (debug) {
              debugmsg("No spread options; spreading '%s' to [%d:%d]",
                       bonus_ter->get_name().c_str(), spread.x, spread.y);
            }
          } else {
            Variable_world_terrain options;
            std::istringstream options_ss(bonus_ter->spread_options);
            if (options.load_data(options_ss, bonus_ter->get_name())) {
              World_terrain* new_bonus = options.pick();
              if (new_bonus) {
                target->terrain = new_bonus;
                if (debug) {
                  debugmsg("Spread chose '%s' to [%d:%d]",
                           new_bonus->get_name().c_str(), spread.x, spread.y);
                }
              } else {
                if (debug) {
                  debugmsg("Spread failed! Spreading '%s' to [%d:%d]",
                           bonus_ter->get_name().c_str(), spread.x, spread.y);
                }
                target->terrain = bonus_ter;
              }
            }
          }
        }
      } // while (spread_points > 0)
    } else { // if (bonus_ter)
      if (debug) {
        debugmsg("No bonuses for biome '%s'", bonus_biome->get_name().c_str());
      }
    }
  } else { // if (bonus_biome)
    if (debug) {
      debugmsg("No biome there!");
    }
  }
}

void Worldmap::draw_island(std::vector<std::vector<int> > &altitude,
                           Point center, int height, int edge_dist, int id)
{
  if (center.x < 0 || center.x >= WORLDMAP_SIZE ||
      center.y < 0 || center.y >= WORLDMAP_SIZE   ) {
    return;
  }
  altitude[center.x][center.y] = height;
  add_point_to_island(center, id);

  std::vector<Point> points_active;
  points_active.push_back(center);

  int center_point = WORLDMAP_SIZE /  2;
  int shift        = WORLDMAP_SIZE / 10;

// As long as we have active points...
  while (!points_active.empty()) {

// We're going to empty out points_active and replace it with new_points.
    std::vector<Point> new_points;
    while (!points_active.empty()) {
// Pick a random point...
      int index = rng(0, points_active.size() - 1);
      Point p = points_active[index];
// Cycle through all adjacent points (no diagonals!)
      for (int i = 0; i < 4; i++) {
        int x, y;
        switch (i) {
          case 0: x = p.x - 1; y = p.y;     break;
          case 1: x = p.x + 1; y = p.y;     break;
          case 2: x = p.x;     y = p.y - 1; break;
          case 3: x = p.x;     y = p.y + 1; break;
        }
        if (x > 0 && x < WORLDMAP_SIZE && y > 0 && y < WORLDMAP_SIZE &&
            altitude[x][y] == 0) {
// Figure out how far we are from the edge - either vertically or horizontally
          int dist_from_edge = (x > center_point ? WORLDMAP_SIZE - x : x);
          int y_dist = (y > center_point ? WORLDMAP_SIZE - y : y);
          if (y_dist < dist_from_edge) {
            dist_from_edge = y_dist;
          }
// Add that adjacent point to new_points & copy altitude
          new_points.push_back( Point(x, y) );
          altitude[x][y] = altitude[p.x][p.y];

// Reduce the altitude in one of many ways:
          if (dist_from_edge < rng(0, edge_dist)) {
// Slope down rapidly if we're close to the edge, to avoid straight lines
            altitude[x][y] -= rng(20, 100);
          } else if (one_in(30)) {
// Rarely, slope down rapidly.  This promotes gulfs and fjords.
            altitude[x][y] -= rng(0, 100);
          } else if (!one_in(10)) {
/* Otherwise, 90% of the time slope slowly; 10% don't slope.  The latter
 * promotes peninsulae.
 */
            altitude[x][y] -= rng(0, shift);
          }
// If the altitude winds up greater than 0, add us to the island ID
          if (altitude[x][y] > 0) {
            add_point_to_island( Point(x, y), id );
          }
        } // if (is in bounds & altitude == 0)
      } // for (int i = 0; i < 4; i++)
// Erase the point we were working on
      points_active.erase(points_active.begin() + index);
    } // while (!active_points.empty())
    points_active = new_points;
  } // while (!active_points.empty())

// Set anything < 0 to 0.
  for (int x = 0; x < WORLDMAP_SIZE; x++) {
    for (int y = 0; y < WORLDMAP_SIZE; y++) {
      if (altitude[x][y] < 0) {
        altitude[x][y] = 0;
      }
    }
  }
}

void Worldmap::add_point_to_island(Point p, int id)
{
  if (id < 0) {
    return;
  }

  if (islands.count(id) == 0) {
    std::vector<Point> tmp;
    tmp.push_back(p);
    islands[id] = tmp;
  } else {
    islands[id].push_back(p);
  }
}
