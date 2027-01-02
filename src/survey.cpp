#include "game.h"
#include "globals.h"
#include "navdraw.h"
#include <map>

/* Snakeskin: what you've seen of the ground, league by league, small enough for the chart and the minimap:
 * 12 x 12 squares to a league, each some 2 x 2 tiles.  Only leagues with something built are kept; the rest look
 * as their kind of land does.  navdraw.cpp draws it (draw_survey).
 *   D door  W stone wall  w wooden wall  x fence  f floor  b pier  r road  p path  t tree  q water  e earth
 *   s sand  g grass  . not seen
 */

long long memory_key(Tripoint a);          // game.cpp

namespace {

bool has(const std::string &s, const char* what) { return s.find(what) != std::string::npos; }

char survey_kind(Terrain* t)
{
  const std::string &n = t->name;
  if (has(n, "fence") || has(n, "palisade") || n == "hedge" || has(n, "railing") || n == "short stone wall" ||
      n == "short wood wall") return 'x';
  if (has(n, "door") || n == "stairs up") return 'D';
  if (has(n, "wall") || has(n, "column") || has(n, "window") || has(n, " glass")) {
    return n == "wood wall" || has(n, "window") || n == "mudbrick wall" || n == "canvas wall" ? 'w' : 'W';
  }
  if (n == "wooden pier") return 'b';
  if (has(n, "pavement")) return 'r';
  if (n == "stone path") return 'p';
  if (t->has_flag(TF_INDOORS) || has(n, " floor") || n == "floor" || n == "roof") return 'f';
  if (t->has_flag(TF_WATER) || n == "reef") return 'q';
  if (has(n, "tree") || has(n, " oak") || has(n, "pine") || n == "cactus") return 't';
  if (has(n, "sand")) return 's';
  if (has(n, "dirt") || has(n, "mud") || has(n, "soil") || n == "ash" || n == "rubble" || has(n, "grave")) return 'e';
  return 'g';
}

const char ORDER[] = ".gseqtpbrfxwWD";           // the last of these in a square is what it shows

int rank_of(char c)
{
  for (int i = 0; ORDER[i]; i++) if (ORDER[i] == c) return i;
  return 0;
}

}

// One league as you remember it
void Game::survey_league(int wx, int wy)
{
  std::map<long long, std::vector<char> >::iterator seen = tile_memory.find(memory_key(Tripoint(wx * SUBMAP_SIZE, wy * SUBMAP_SIZE, 0)));
  if (seen == tile_memory.end()) return;
  static std::map<Terrain*, char> kinds;
  Tripoint at = to_local(Tripoint(wx * SUBMAP_SIZE, wy * SUBMAP_SIZE, 0));
  std::string cells(SURVEY_SIDE * SURVEY_SIDE, '.');
  bool built = false;
  for (int x = 0; x < SUBMAP_SIZE; x++) {
    for (int y = 0; y < SUBMAP_SIZE; y++) {
      if (!seen->second[x * SUBMAP_SIZE + y]) continue;
      Tile* t = map->get_tile(at.x + x, at.y + y, 0);
      if (!t || !t->terrain) return;             // that level isn't loaded
      std::map<Terrain*, char>::iterator k = kinds.find(t->terrain);
      if (k == kinds.end()) k = kinds.insert(std::make_pair(t->terrain, survey_kind(t->terrain))).first;
      char &c = cells[x * SURVEY_SIDE / SUBMAP_SIZE * SURVEY_SIDE + y * SURVEY_SIDE / SUBMAP_SIZE];
      if (rank_of(k->second) > rank_of(c)) c = k->second;
      if (rank_of(k->second) >= rank_of('p')) built = true;
    }
  }
  int key = wx * WORLDMAP_SIZE + wy;
  if (built) survey[key] = cells;
  else survey.erase(key);
}

// What you see from here every turn; all of the loaded map when it moves
void Game::survey_ground()
{
  if (!map || !player || !worldmap || player->pos.z != 0) return;
  worldmap->chart_survey = &survey;
  Point corner(map->posx, map->posy);
  bool moved = corner.x != survey_at.x || corner.y != survey_at.y;
  survey_at = corner;
  Tripoint a = to_absolute(player->pos);
  int px = a.x / SUBMAP_SIZE - corner.x, py = a.y / SUBMAP_SIZE - corner.y;
  for (int i = 0; i < MAP_SIZE; i++) {
    for (int j = 0; j < MAP_SIZE; j++) {
      if (!moved && (abs(i - px) > 1 || abs(j - py) > 1)) continue;
      survey_league(corner.x + i, corner.y + j);
    }
  }
}
