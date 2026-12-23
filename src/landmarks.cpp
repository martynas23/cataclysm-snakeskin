#include "worldmap.h"
#include "history.h"
#include "monster_type.h"
#include "globals.h"
#include "rng.h"
#include <algorithm>

/* Snakeskin: abandoned places worth exploring.
 *
 * A landmark is a little cluster of old-world buildings (the game's own
 * building layouts: cabins, a ranger station, a gun store, a museum...) on a
 * wild or ruined island.  How bad it is follows the danger rings (see
 * compute_danger): quiet places close to home, dangerous ones in the middle
 * waters, deadly ones far out - and the dead lie thicker in the worse ones,
 * as does the loot (the buildings bring their own item groups: a gun street
 * has guns).  They show on the chart once that water's charted, islanders
 * talk about them, and retrieval quests send you into them.
 */

namespace {

struct Landmark_kind
{
  const char* name;
  int difficulty;            // 1 quiet, 2 dangerous, 3 deadly
  int ntiles;
  const char* tiles[8];      // world terrain names, first is the main building
};

const Landmark_kind KINDS[] = {
  { "fishing hamlet",   1, 4, { "house", "house", "house", "campsite" } },
  { "hunting cabins",   1, 3, { "cabin", "cabin", "campsite" } },
  { "lonely farm",      1, 4, { "house", "barn", "farm plot", "farm plot" } },
  { "ranger outpost",   2, 4, { "ranger station", "cabin", "cabin", "campsite" } },
  { "graveyard chapel", 2, 3, { "graveyard", "graveyard", "house" } },
  { "roadside stop",    2, 4, { "gas station", "restaurant", "liquor store", "house" } },
  { "dead town",        3, 8, { "town square", "pharmacy", "grocery store",
                                "hardware store", "bank", "bar", "house", "house" } },
  { "gun street",       3, 5, { "gun store", "pawn shop", "bar", "liquor store",
                                "house" } },
  { "drowned museum",   3, 4, { "museum", "library", "house", "house" } },
};
const int NUM_KINDS = sizeof(KINDS) / sizeof(KINDS[0]);

} // namespace

std::string Worldmap::landmark_name(int i)
{
  if (i < 0 || i >= landmarks.size()) return "";
  int k = landmarks[i].kind;
  return (k >= 0 && k < NUM_KINDS) ? KINDS[k].name : "abandoned place";
}

std::string landmark_danger_word(int difficulty)
{
  return difficulty <= 1 ? "quiet" : difficulty == 2 ? "dangerous" : "deadly";
}

int Worldmap::landmark_at(int x, int y)
{
  for (int i = 0; i < landmarks.size(); i++) {
    for (int k = 0; k < landmarks[i].tiles.size(); k++) {
      if (landmarks[i].tiles[k] == Point(x, y)) return i;
    }
  }
  return -1;
}

void Worldmap::place_landmarks()
{
  landmarks.clear();
  if (history.islands.empty()) return;
// Wild or ruined islands; in home waters small ones will do, so there's
// always somewhere quiet to start exploring.  Up to 3 quiet places go first.
  std::vector<int> pool, quiet;
  for (int i = 0; i < history.islands.size(); i++) {
    Hist_island &isl = history.islands[i];
    if (isl.id == start_island || isl.id == mainland_id) continue;
    Island_state st = history.island_state(isl.id);
    if (st != ISLAND_WILD && st != ISLAND_RUINS) continue;
    bool calm = get_danger(isl.center.x, isl.center.y) < 30;
    if (isl.size < (calm ? 8 : 15)) continue;
    (calm ? quiet : pool).push_back(i);
  }
  for (int i = pool.size() - 1; i > 0; i--) {
    std::swap(pool[i], pool[rng(0, i)]);
  }
  for (int i = quiet.size() - 1; i > 0; i--) {
    std::swap(quiet[i], quiet[rng(0, i)]);
  }
// 10 to 20 in a normal world, more or fewer with the sea's area
  float area = params.scale() * params.scale();
  int want = std::max((int)(10 * area), std::min((int)(20 * area),
                      (int)(pool.size() + quiet.size()) / 4));
  for (int i = std::min(3, (int)quiet.size()) - 1; i >= 0; i--) {
    pool.insert(pool.begin(), quiet[i]);
  }
  for (int p = 0; p < pool.size() && landmarks.size() < want; p++) {
    Hist_island &isl = history.islands[pool[p]];
    int d = get_danger(isl.center.x, isl.center.y);
    int diff = d < 30 ? 1 : d < 60 ? 2 : 3;
    std::vector<int> fit;
    for (int k = 0; k < NUM_KINDS; k++) {
      if (KINDS[k].difficulty == diff) fit.push_back(k);
    }
    if (fit.empty()) continue;
    const Landmark_kind &kind = KINDS[fit[rng(0, fit.size() - 1)]];
// Grow the cluster out from the land nearest the middle of the island
    std::vector<Point> pts = get_island_points(isl.id);
    std::vector<Point> ok;
    for (int i = 0; i < pts.size(); i++) {
      int x = pts[i].x, y = pts[i].y;
      Worldmap_tile* t = get_tile(x, y);
      if (footprint.count(idx(x, y)) || !t || !t->terrain ||
          t->terrain->has_flag(WTF_WATER) || t->terrain->name == "beach" ||
          t->terrain->name == "salt marsh" || t->terrain->name == "mangrove") {
        continue;
      }
      ok.push_back(pts[i]);
    }
    if (ok.size() < kind.ntiles) continue;
    Point best = ok[0];
    for (int i = 1; i < ok.size(); i++) {
      if (rl_dist(ok[i], isl.center) < rl_dist(best, isl.center)) best = ok[i];
    }
    std::vector<Point> chosen(1, best);
    while (chosen.size() < kind.ntiles) {
      Point next(-1, -1);
      int nd = 9999;
      for (int i = 0; i < ok.size(); i++) {
        if (std::find(chosen.begin(), chosen.end(), ok[i]) != chosen.end()) continue;
        int dd = 9999;
        for (int c = 0; c < chosen.size(); c++) dd = std::min(dd, rl_dist(ok[i], chosen[c]));
        int score = dd * 100 + rl_dist(ok[i], best);
        if (dd <= 1 && score < nd) { nd = score; next = ok[i]; }
      }
      if (next.x < 0) break;
      chosen.push_back(next);
    }
    if (chosen.size() < kind.ntiles) continue;
    Landmark L;
    L.kind = &kind - KINDS;
    L.difficulty = diff;
    L.island = isl.id;
    L.pos = best;
    L.tiles = chosen;
    for (int i = 0; i < chosen.size(); i++) {
      Worldmap_tile* t = get_tile(chosen[i].x, chosen[i].y);
      L.original.push_back(t ? t->terrain : NULL);
      set_terrain(chosen[i].x, chosen[i].y, kind.tiles[i]);
    }
    landmarks.push_back(L);
  }
  landmark_monsters();
}

// The dead keep these places: more of them, the worse the place
void Worldmap::landmark_monsters()
{
  Monster_genus* zombies = MONSTER_GENERA.lookup_name("zombies");
  if (!zombies) return;
  for (int i = 0; i < landmarks.size(); i++) {
    Landmark &L = landmarks[i];
    for (int k = 0; k < L.tiles.size(); k++) {
      Point p = L.tiles[k];
      std::vector<Monster_spawn> &m = tiles[p.x][p.y].monsters;
      m.clear();
      Monster_spawn sp;
      sp.genus = zombies;
      sp.population = L.difficulty == 1 ? rng(1, 3) :
                      L.difficulty == 2 ? rng(4, 8) : rng(9, 15);
      sp.population = the_dead(sp.population);
      if (sp.population > 0) m.push_back(sp);
    }
  }
}
