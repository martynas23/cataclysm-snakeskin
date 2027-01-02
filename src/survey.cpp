#include "game.h"
#include "globals.h"
#include "navdraw.h"
#include <algorithm>
#include <map>

/* Snakeskin: the ground you've seen, league by league, as the chart and the minimap draw it close up (navdraw.cpp):
 * a letter a square, 24 x 24 to a league, first what stands there ('.' nothing), then as many again for the ground.
 * Buildings are whole, under their roofs, so neither half-seen walls nor anyone's rooms show.
 *   A B C D  a wooden roof: its edge, lit side, ridge, far side    E F G H  the same in stone
 *   W town wall  x fence  b pier  R r road: edge, middle  p path  g garden
 *   t tree  T pine  y dead tree  o boulder  u bush
 * Ground: d deep water  q shallow  s sand  e earth  k rock  g grass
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
  if (has(n, "pine")) return 'T';
  if (n == "dead tree" || n == "lightning-struck tree") return 'y';
  if (has(n, "tree") || has(n, " oak")) return 't';
  if (n == "boulder") return 'o';
  if (n == "underbrush" || n == "blueberry bush" || n == "cactus" || has(n, "undergrowth")) return 'u';
  return '.';
}

// The ground there, 0 where something hides it
char ground_kind(Terrain* t)
{
  const std::string &n = t->name;
  if (n == "wooden pier") return 0;
  if (t->has_flag(TF_WATER) || n == "reef") return has(n, "deep") ? 'd' : 'q';
  if (has(n, "sand")) return 's';
  if (has(n, "dirt") || has(n, "mud") || has(n, "soil") || has(n, "crop") || n == "ash") return 'e';
  if (n == "rubble" || n == "rock floor") return 'k';
  if (has(n, "grass") || n == "wildflowers" || n == "bluebells" || n == "heather") return 'g';
  return 0;
}

bool grows(char c) { return c == 't' || c == 'T' || c == 'y' || c == 'o' || c == 'u'; }
bool wet(char c) { return c == 'd' || c == 'q'; }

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

// The commonest ground round a tile: single odd ones don't show, a shore keeps its line
char settled_ground(const Plan &ground, int x, int y)
{
  int water = 0, land = 0, n[128] = { 0 };
  for (int a = -2; a <= 2; a++) {
    for (int b = -2; b <= 2; b++) {
      char c = at(ground, x + a, y + b);
      if (!c) continue;
      n[(int)c]++;
      if (abs(a) <= 1 && abs(b) <= 1) (wet(c) ? water : land)++;
    }
  }
  if (water + land == 0) water = n['d'] + n['q'] > n['s'] + n['e'] + n['k'] + n['g'];
  if (water > land) return n['d'] > n['q'] ? 'd' : 'q';
  char best = 'g';
  for (const char* k = "gsek"; *k; k++) if (n[(int)*k] > n[(int)best]) best = *k;
  return best;
}

const char ORDER[] = ".uoyTtgprRxbWHDFBGCEA";          // the last of these in a square is what it shows

int rank_of(char c)
{
  for (int i = 0; ORDER[i]; i++) if (ORDER[i] == c) return i;
  return 0;
}

}

void Game::survey_league(int wx, int wy)
{
  if (wx < 0 || wy < 0 || wx >= WORLDMAP_SIZE || wy >= WORLDMAP_SIZE ||
      (!worldmap->seen(wx, wy) && !sighted.count(wx * WORLDMAP_SIZE + wy))) return;
  static std::map<Terrain*, std::pair<char, char> > kinds;
  Tripoint corner = to_local(Tripoint(wx * S, wy * S, 0));
  Plan p(S * S, '.'), ground(S * S, 0);
  bool any = false;
  unsigned int sum = 2166136261u;
  for (int x = 0; x < S; x++) {
    for (int y = 0; y < S; y++) {
      Tile* t = map->get_tile(corner.x + x, corner.y + y, 0);
      if (!t || !t->terrain) return;             // that level isn't loaded
      std::map<Terrain*, std::pair<char, char> >::iterator k = kinds.find(t->terrain);
      if (k == kinds.end()) {
        k = kinds.insert(std::make_pair(t->terrain, std::make_pair(survey_kind(t->terrain), ground_kind(t->terrain)))).first;
      }
      p[x * S + y] = k->second.first;
      ground[x * S + y] = k->second.second;
      if (k->second.first != '.' || k->second.second != 'd') any = true;
      sum = ((sum ^ (unsigned char)k->second.first) * 16777619u ^ (unsigned char)k->second.second) * 16777619u;
    }
  }
  int key = wx * WORLDMAP_SIZE + wy;
  std::map<int, unsigned int>::iterator was = survey_hash.find(key);
  if (was != survey_hash.end() && was->second == sum) return;
  int now = time.get_turn();
  std::map<int, int>::iterator again = survey_again.find(key);      // changed, out of sight: see again in a minute
  if (again != survey_again.end() && now < again->second && now >= again->second - 10) return;
  if (!any) {                                    // open sea
    survey_hash[key] = sum;
    survey.erase(key);
    return;
  }
  raise_roofs(p);
  for (int pass = 0; pass < 2; pass++) {         // a drain, a patch of rubble: still road
    for (int i = 0; i < S * S; i++) {
      if (p[i] != '.' && !grows(p[i])) continue;
      int x = i / S, y = i % S;
      if ((at(p, x - 1, y) == 'r') + (at(p, x + 1, y) == 'r') + (at(p, x, y - 1) == 'r') + (at(p, x, y + 1) == 'r') >= 3) p[i] = 'r';
    }
  }
  bool street = false;                           // among houses they'd hide too much
  for (int i = 0; i < S * S; i++) if (roofed(p[i]) || p[i] == 'p' || p[i] == 'r') street = true;
  for (int i = 0; i < S * S; i++) {              // of a wood, as many trees as there's room to draw
    if (!grows(p[i])) continue;
    int room = (street ? 6 : 4) + (p[i] == 'o' || p[i] == 'u' ? 1 : 0);
    for (int a = 0; a < room && p[i] != '.'; a++) {
      for (int b = 1 - room; b < room; b++) {
        if ((a > 0 || b < 0) && grows(at(p, i / S - a, i % S + b))) p[i] = '.';
      }
    }
  }
  const int N = SURVEY_SIDE;
  std::string cells(2 * N * N, '.');
  for (int i = 0; i < N * N; i++) cells[N * N + i] = settled_ground(ground, i / N * S / N, i % N * S / N);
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
// What's changed since you were last there shows once it's been in your sight
  std::map<int, std::string>::iterator old = survey.find(key);
  if (old != survey.end() && old->second.size() == cells.size() && old->second != cells) {
    Tripoint me = player->pos;
    int range = std::min(DAY_LIGHT, player->sight_range(get_light_level()));
    bool noticed = false;
    for (int x = 0; x < S && !noticed; x++) {
      for (int y = 0; y < S && !noticed; y++) {
        int i = x * N / S * N + y * N / S;
        if (old->second[i] == cells[i] && old->second[N * N + i] == cells[N * N + i]) continue;
        Tripoint q(corner.x + x, corner.y + y, 0);
        noticed = rl_dist(me.x, me.y, q.x, q.y) <= range && map->in_sight(me.x, me.y, 0, q.x, q.y, 0);
      }
    }
    if (!noticed) {
      survey_again[key] = now + 10;
      return;
    }
  }
  survey_again.erase(key);
  survey_hash[key] = sum;
  survey[key] = cells;
}

// The chart fills in with what's been in your sight: fog, the dark, a wood or a hill of houses hide what's behind them
void Game::look_round()
{
  if (!map || !player || !worldmap || player->pos.z != 0 || chart.empty()) return;
  worldmap->chart_sighted = &sighted;
  Tripoint me = player->pos, a = to_absolute(me);
  int range = std::min(DAY_LIGHT, player->sight_range(get_light_level())), now = time.get_turn();
  if (a == sighted_from && range == sighted_range && now < sighted_turn + 10 && now >= sighted_turn) return;
  sighted_from = a;
  sighted_range = range;
  sighted_turn = now;
  const int N = SURVEY_SIDE;
  Sight_scope scope(map, 0);
  for (int wx = (a.x - range) / S; wx <= (a.x + range) / S; wx++) {
    for (int wy = (a.y - range) / S; wy <= (a.y + range) / S; wy++) {
      if (wx < 0 || wy < 0 || wx >= WORLDMAP_SIZE || wy >= WORLDMAP_SIZE) continue;
      int key = wx * WORLDMAP_SIZE + wy;
      std::map<int, std::string>::iterator it = sighted.find(key);
      if (it == sighted.end() && chart[key] == CHART_SEEN) continue;      // all of it, already
      std::string was = it == sighted.end() ? std::string(N * N, '0') : it->second, now_seen = was;
      for (int x = std::max(wx * S, a.x - range); x < std::min(wx * S + S, a.x + range + 1); x++) {
        for (int y = std::max(wy * S, a.y - range); y < std::min(wy * S + S, a.y + range + 1); y++) {
          char &c = now_seen[(x - wx * S) * N / S * N + (y - wy * S) * N / S];
          if (c == '1' || rl_dist(a.x, a.y, x, y) > range) continue;
          Tripoint p = to_local(Tripoint(x, y, 0));
          if (map->get_tile(p) && map->in_sight(me.x, me.y, 0, p.x, p.y, 0)) c = '1';
        }
      }
      if (now_seen == was) continue;
      survey_league(wx, wy);
      std::map<int, std::string>::iterator plan = survey.find(key);
      std::vector<int> todo;
      for (int i = 0; plan != survey.end() && i < N * N; i++) if (now_seen[i] == '1' && roofed(plan->second[i])) todo.push_back(i);
      while (!todo.empty()) {                                             // a house is a whole house
        int i = todo.back();
        todo.pop_back();
        const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
        for (int d = 0; d < 4; d++) {
          int x = i / N + dx[d], y = i % N + dy[d];
          if (x < 0 || y < 0 || x >= N || y >= N || now_seen[x * N + y] == '1' || !roofed(plan->second[x * N + y])) continue;
          now_seen[x * N + y] = '1';
          todo.push_back(x * N + y);
        }
      }
      std::string full = now_seen;
      int n = 0;
      for (int i = 0; i < N * N; i++) {                                   // the odd square behind a trunk
        int round = 0;
        for (int k = 0; k < 9 && now_seen[i] != '1'; k++) {
          int x = i / N + k / 3 - 1, y = i % N + k % 3 - 1;
          round += x >= 0 && y >= 0 && x < N && y < N && now_seen[x * N + y] == '1';
        }
        if (round >= 6) full[i] = '1';
        n += full[i] == '1';
      }
      if (n >= N * N / 4) chart[key] = CHART_SEEN;
      if (n >= N * N * 97 / 100) sighted.erase(key);
      else sighted[key] = full;
    }
  }
}

// What's round you every turn; all of the loaded map when it moves
void Game::survey_ground()
{
  if (!map || !player || !worldmap || player->pos.z != 0) return;
  worldmap->chart_survey = &survey;
  worldmap->chart_sighted = &sighted;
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
