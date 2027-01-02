#include "game.h"
#include "globals.h"
#include "navdraw.h"
#include <algorithm>
#include <map>

/* Snakeskin: what's built on the ground you've seen, league by league, as the chart and the minimap draw it
 * (draw_survey in navdraw.cpp): a letter a square, 24 x 24 to a league, '.' where nothing is.  Buildings are whole,
 * under their roofs, so neither half-seen walls nor anyone's rooms show.
 *   A B C D  a wooden roof: its edge, lit side, ridge, far side    E F G H  the same in stone
 *   W town wall  x fence  b pier  R r road: edge, middle  p path  g garden  t tree
 */

namespace {

bool has(const std::string &s, const char* what) { return s.find(what) != std::string::npos; }

// 'w' 'W' a wall, 'D' an opening in one, 'i' indoors, else as above
char survey_kind(Terrain* t)
{
  const std::string &n = t->name;
  if (has(n, "fence") || n == "hedge") return 'x';
  if (has(n, "palisade")) return 'w';
  if (has(n, "door") || has(n, "window") || has(n, "glass wall") || has(n, "bulletproof")) return 'D';
  if (has(n, "wall") && !has(n, "short")) return n == "wood wall" || n == "mudbrick wall" || n == "canvas wall" ? 'w' : 'W';
  if (n == "wooden pier") return 'b';
  if (has(n, "pavement")) return 'r';
  if (n == "stone path") return 'p';
  if (t->has_flag(TF_INDOORS)) return 'i';
  if (has(n, "soil") || has(n, "crop") || n == "dirt mound") return 'g';
  if (has(n, "tree") || has(n, " oak") || has(n, "pine")) return 't';
  return '.';
}

const int S = SUBMAP_SIZE;
typedef std::vector<char> Plan;             // S x S

char at(const Plan &p, int x, int y) { return x < 0 || y < 0 || x >= S || y >= S ? 0 : p[x * S + y]; }
bool roofed(char c) { return c >= 'A' && c <= 'H' && c != 0; }

// Everything that walls shut in, and the walls round it, goes under a roof
void raise_roofs(Plan &p)
{
  Plan open(S * S, 0);
  std::vector<int> todo;
  for (int i = 0; i < S * S; i++) {
    int x = i / S, y = i % S;
    char c = p[i];
    if ((x == 0 || y == 0 || x == S - 1 || y == S - 1) && c != 'w' && c != 'W' && c != 'D' && c != 'i') {
      open[i] = 1;
      todo.push_back(i);
    }
  }
  const int dx[8] = { 0, 1, 0, -1, 1, 1, -1, -1 }, dy[8] = { -1, 0, 1, 0, 1, -1, 1, -1 };
  while (!todo.empty()) {
    int i = todo.back();
    todo.pop_back();
    for (int d = 0; d < 4; d++) {
      int x = i / S + dx[d], y = i % S + dy[d];
      char c = at(p, x, y);
      if (!c || c == 'w' || c == 'W' || c == 'D' || c == 'i' || open[x * S + y]) continue;
      open[x * S + y] = 1;
      todo.push_back(x * S + y);
    }
  }
  Plan in(S * S, 0);
  for (int i = 0; i < S * S; i++) {
    char c = p[i];
    bool wall = c == 'w' || c == 'W' || c == 'D';
    if (wall || open[i]) continue;
    in[i] = 1;
    for (int d = 0; d < 8; d++) {
      char n = at(p, i / S + dx[d], i % S + dy[d]);
      if (n == 'w' || n == 'W' || n == 'D') in[(i / S + dx[d]) * S + i % S + dy[d]] = 1;
    }
  }
  Plan done(S * S, 0), out = p;
  for (int i = 0; i < S * S; i++) {
    if (!in[i] && p[i] == 'i') out[i] = '.';
    if (!in[i] && p[i] == 'D') out[i] = '.';
    if (!in[i] && p[i] == 'w') out[i] = 'W';
    if (!in[i] || done[i]) continue;
    std::vector<int> house(1, i);
    done[i] = 1;
    int x0 = S, x1 = 0, y0 = S, y1 = 0, wood = 0, stone = 0;
    for (int k = 0; k < (int)house.size(); k++) {
      int x = house[k] / S, y = house[k] % S;
      x0 = std::min(x0, x); x1 = std::max(x1, x);
      y0 = std::min(y0, y); y1 = std::max(y1, y);
      wood += p[house[k]] == 'w';
      stone += p[house[k]] == 'W';
      for (int d = 0; d < 4; d++) {
        int a = x + dx[d], b = y + dy[d];
        if (!at(p, a, b) || !in[a * S + b] || done[a * S + b]) continue;
        done[a * S + b] = 1;
        house.push_back(a * S + b);
      }
    }
    char first = stone > wood ? 'E' : 'A';
    bool wide = x1 - x0 >= y1 - y0;                       // the ridge runs the long way
    for (int k = 0; k < (int)house.size(); k++) {
      int x = house[k] / S, y = house[k] % S, off = wide ? 2 * y - y0 - y1 : 2 * x - x0 - x1;
      bool edge = false;
      for (int d = 0; d < 4; d++) {
        int a = x + dx[d], b = y + dy[d];
        if (at(p, a, b) && !in[a * S + b]) edge = true;
      }
      int side = edge ? 0 : off == 0 || off == -1 ? 2 : off < 0 ? 1 : 3;
      out[house[k]] = first + side;
    }
  }
  p = out;
}

const char ORDER[] = ".tgprRxbWHDFBGCEA";          // the last of these in a square is what it shows

int rank_of(char c)
{
  for (int i = 0; ORDER[i]; i++) if (ORDER[i] == c) return i;
  return 0;
}

}

void Game::survey_league(int wx, int wy)
{
  if (wx < 0 || wy < 0 || wx >= WORLDMAP_SIZE || wy >= WORLDMAP_SIZE || !worldmap->seen(wx, wy)) return;
  static std::map<Terrain*, char> kinds;
  Tripoint corner = to_local(Tripoint(wx * S, wy * S, 0));
  Plan p(S * S, '.');
  bool any = false;
  for (int x = 0; x < S; x++) {
    for (int y = 0; y < S; y++) {
      Tile* t = map->get_tile(corner.x + x, corner.y + y, 0);
      if (!t || !t->terrain) return;             // that level isn't loaded
      std::map<Terrain*, char>::iterator k = kinds.find(t->terrain);
      if (k == kinds.end()) k = kinds.insert(std::make_pair(t->terrain, survey_kind(t->terrain))).first;
      p[x * S + y] = k->second;
      if (k->second != '.' && k->second != 't') any = true;
    }
  }
  int key = wx * WORLDMAP_SIZE + wy;
  if (!any) {
    survey.erase(key);
    return;
  }
  raise_roofs(p);
  for (int pass = 0; pass < 2; pass++) {         // a drain, a patch of rubble: still road
    for (int i = 0; i < S * S; i++) {
      if (p[i] != '.' && p[i] != 't') continue;
      int x = i / S, y = i % S;
      if ((at(p, x - 1, y) == 'r') + (at(p, x + 1, y) == 'r') + (at(p, x, y - 1) == 'r') + (at(p, x, y + 1) == 'r') >= 3) p[i] = 'r';
    }
  }
  std::string cells(SURVEY_SIDE * SURVEY_SIDE, '.');
  for (int i = 0; i < S * S; i++) {
    char k = p[i];
    if (k == 'r') {                              // the edge of a road, where the verge begins
      const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
      for (int d = 0; d < 4; d++) {
        char n = at(p, i / S + dx[d], i % S + dy[d]);
        if (n && n != 'r' && !roofed(n)) k = 'R';
      }
    }
    char &c = cells[i / S * SURVEY_SIDE / S * SURVEY_SIDE + i % S * SURVEY_SIDE / S];
    if (rank_of(k) > rank_of(c)) c = k;
  }
  survey[key] = cells;
}

// What's round you every turn; all of the loaded map when it moves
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
      if (!moved && (abs(i - px) > 2 || abs(j - py) > 2)) continue;
      survey_league(corner.x + i, corner.y + j);
    }
  }
}
