/* Snakeskin: a town at night.  Lamp posts come on one after another at dusk, and windows light up until the people
 * behind them go to bed.  light_at() is how lit a square is (0..255): a lit square shows from as far as you'd see it by
 * day (sight_to), and the tiles view warms it (town_light in tiles.cpp).  Worked out again every 10 turns from what
 * each lamp and window reaches, which is kept.
 */
#include <algorithm>
#include <cmath>
#include "game.h"
#include "globals.h"
#include "map.h"
#include "player.h"

namespace {

const int E = SUBMAP_SIZE * MAP_SIZE;
unsigned int mix(unsigned int a) { a = (a ^ (a >> 15)) * 2246822519u; a = (a ^ (a >> 13)) * 3266489917u; return a ^ (a >> 16); }
bool has(const std::string &s, const char* what) { return s.find(what) != std::string::npos; }
bool lamp_at(Map* map, Tripoint p)
{
  Tile* t = map->get_tile(p);
  return t && t->furniture.is_real() && t->furniture.get_name() == "oil lamp";
}

}

// The rooms of the town and the windows that look out of them
void Game::find_rooms(int s, Town_places &t)
{
  t.rooms.clear();
  std::vector<char> known, done(E * E, 0);
  std::vector<Point> tiles = worldmap->settlement_tiles(s);
  const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
  for (int i = 0; i < t.windows.size(); i++) {
    Tripoint w = to_local(t.windows[i]);
    for (int d = 0; d < 4; d++) {
      Tripoint p(w.x + dx[d], w.y + dy[d], 0);
      if (p.x < 1 || p.y < 1 || p.x >= E - 1 || p.y >= E - 1 || map->move_cost(p) == 0 || !under_roof(p, known)) continue;
      if (done[p.x * E + p.y]) {                         // another window of a room we have
        for (int k = 0; k < t.rooms.size(); k++) {
          if (std::find(t.rooms[k].tiles.begin(), t.rooms[k].tiles.end(), to_absolute(p)) != t.rooms[k].tiles.end()) t.rooms[k].windows.push_back(t.windows[i]);
        }
        continue;
      }
      Town_room room;
      std::vector<Tripoint> todo(1, p);
      done[p.x * E + p.y] = 1;
      while (!todo.empty() && room.tiles.size() < 400) {
        Tripoint q = todo.back();
        todo.pop_back();
        room.tiles.push_back(to_absolute(q));
        for (int k = 0; k < 4; k++) {
          Tripoint n(q.x + dx[k], q.y + dy[k], 0);
          if (n.x < 1 || n.y < 1 || n.x >= E - 1 || n.y >= E - 1 || done[n.x * E + n.y]) continue;
          Tile* tile = map->get_tile(n);
          if (!tile || !tile->terrain || has(tile->terrain->name, "wall") || has(tile->terrain->name, "door") ||
              has(tile->terrain->name, "window") || !under_roof(n, known)) continue;
          done[n.x * E + n.y] = 1;
          todo.push_back(n);
        }
      }
      room.windows.push_back(t.windows[i]);
      for (int k = 0; k < room.tiles.size(); k++) if (lamp_at(map, to_local(room.tiles[k]))) room.lamps.push_back(room.tiles[k]);
      t.rooms.push_back(room);
    }
  }
}

// Once for each place: an oil lamp in every room with a window, two or three in a big one, by the wall and out of the way
void Game::hang_lamps(int s, Town_places &t)
{
  Furniture_type* lamp = FURNITURE_TYPES.lookup_name("oil lamp");
  if (!lamp || !town_lit.insert(s).second) return;
  for (int i = 0; i < t.rooms.size(); i++) {
    Town_room &room = t.rooms[i];
    int want = std::min(3, 1 + (int)room.tiles.size() / 30);
    while (room.lamps.size() < want) {
      int best = -1, most = 0;
      for (int k = 0; k < room.tiles.size(); k++) {
        Tripoint a = room.tiles[k], p = to_local(a);
        Tile* tile = map->get_tile(p);
        if (p.x < 1 || p.y < 1 || p.x >= E - 1 || p.y >= E - 1 || !tile || !tile->terrain || !has(tile->terrain->name, "floor") ||
            tile->furniture.is_real() || !tile->items.empty() || entities.entity_at(p) || built_by_you.count(Point(a.x, a.y))) continue;
        int walls = 0, apart = 9;
        bool way = false;
        for (int d = 0; d < 9; d++) {
          int dx = d / 3 - 1, dy = d % 3 - 1;
          Tile* q = map->get_tile(p.x + dx, p.y + dy, 0);
          if (!q || !q->terrain || d == 4) continue;
          if (has(q->terrain->name, "door") || has(q->terrain->name, "stairs")) way = true;
          if (!dx != !dy) walls += has(q->terrain->name, "wall");
        }
        for (int l = 0; l < room.lamps.size(); l++) apart = std::min(apart, rl_dist(room.lamps[l], a));
        if (way || !walls || apart < 4) continue;
        int score = apart * 100 + walls * 10 + (int)(mix(a.x * 53 + a.y * 11) % 10) + 1;
        if (score > most) { most = score; best = k; }
      }
      if (best < 0) break;
      map->get_tile(to_local(room.tiles[best]))->add_furniture(lamp, get_furniture_uid());
      room.lamps.push_back(room.tiles[best]);
    }
  }
}

// Every square a light reaches, and how brightly; kept a while
const Game::Light_reach &Game::light_reach(Tripoint abs, int radius)
{
  Light_reach &l = lights_known[abs];
  int now = time.get_turn();
  if (l.radius == radius && now >= l.made && now < l.made + 600 + (int)(mix(abs.x * 31 + abs.y) % 300)) return l;
  l.radius = radius;
  l.made = now;
  l.lit.clear();
  Tripoint c = to_local(abs);
  for (int dx = -radius; dx <= radius; dx++) {
    for (int dy = -radius; dy <= radius; dy++) {
      float d = std::sqrt((float)(dx * dx + dy * dy)) / (radius + 0.5f);
      if (d >= 1 || !map->in_sight(c.x, c.y, 0, c.x + dx, c.y + dy, 0)) continue;
      l.lit.push_back(std::make_pair(Point(dx, dy), (int)(235 * (1 - d) * (1 - d * 0.35f))));
    }
  }
  return l;
}

void Game::light_towns()
{
  int now = time.get_turn();
  bool moved = light_x != map->posx || light_y != map->posy;
  if (!moved && now >= light_made && now < light_made + 10) return;
  light_x = map->posx;
  light_y = map->posy;
  light_made = now;
  town_light.clear();
  lamps_on.clear();
  float day = time.daylight();
  if (day > 0.6f || player->pos.z < 0) return;
  std::set<int> near_by;
  for (int i = 0; i < MAP_SIZE; i++) {
    for (int k = 0; k < MAP_SIZE; k++) {
      int s = worldmap->footprint_settlement(map->posx + i, map->posy + k);
      if (s >= 0) near_by.insert(s);
    }
  }
  History &h = worldmap->history;
  for (int s = 0; s < h.settlements.size(); s++) {
    Point p(h.settlements[s].pos.x - map->posx, h.settlements[s].pos.y - map->posy);
    if (p.x >= 0 && p.y >= 0 && p.x < MAP_SIZE && p.y < MAP_SIZE) near_by.insert(s);
  }
  if (near_by.empty()) return;
  Sight_scope scope(map, 0);
  town_light.assign(E * E, 0);
  auto add = [&](int x, int y, int v) {
    if (x < 0 || y < 0 || x >= E || y >= E) return;
    unsigned char &l = town_light[x * E + y];
    l = (unsigned char)std::min(255, (int)l + v);
  };
  auto shine = [&](Tripoint abs, int radius, int strength) {
    Tripoint c = to_local(abs);
    if (c.x < 0 || c.y < 0 || c.x >= E || c.y >= E) return;
    const Light_reach &l = light_reach(abs, radius);
    for (int i = 0; i < l.lit.size(); i++) add(c.x + l.lit[i].first.x, c.y + l.lit[i].first.y, l.lit[i].second * strength / 100);
  };
  int minute = time.get_hour() * 60 + time.get_minute(), dusk = time.sunset_minute();
  int late = minute >= 12 * 60 ? minute - dusk : minute + 24 * 60 - dusk;            // minutes since sunset
  for (std::set<int>::iterator it = near_by.begin(); it != near_by.end(); it++) {
    int s = *it;
    if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
    Town_places &t = town_places(s);
    bool big = h.settlements[s].population >= LAMP_TOWN;
    for (int i = 0; i < t.lamps.size(); i++) {
      float when = 0.15f + (mix(t.lamps[i].x * 77 + t.lamps[i].y) % 100) * 0.0035f;
      Tripoint l = to_local(t.lamps[i]);
      if (day > when || map->get_name(l) != "lamp post") continue;
      lamps_on.insert(t.lamps[i]);
      shine(t.lamps[i], 7, 100);
    }
    for (int k = 0; k < 2; k++) {
      const std::vector<Tripoint> &all = t.of[k ? ROUTINE_CRAFT : ROUTINE_COMPANY];
      for (int i = 0; i < all.size(); i++) if (hearth_burning(to_local(all[i])) > 0) shine(all[i], 5, 85);
    }
    for (int i = 0; i < t.rooms.size(); i++) {
      Town_room &room = t.rooms[i];
      unsigned int r = mix(room.windows[0].x * 131 + room.windows[0].y * 7 + 5);
      bool harbor = Point(room.windows[0].x / SUBMAP_SIZE, room.windows[0].y / SUBMAP_SIZE) == h.settlements[s].pos;
      bool all_night = big && r % (harbor ? 2 : 7) == 0;
      if ((!big && r % 3) || day > 0.25f + (r / 8 % 30) * 0.01f) continue;            // small places go easy on the oil
      if (!all_night && late > (big ? 120 : 60) + (int)(r / 256 % 180)) continue;      // gone to bed
      int burning = 0;
      for (int k = 0; k < room.lamps.size(); k++) {
        if (!lamp_at(map, to_local(room.lamps[k]))) continue;                          // broken, or carried off
        burning++;
        lamps_on.insert(room.lamps[k]);
        shine(room.lamps[k], 6, 90);
      }
      if (!burning) continue;
      for (int k = 0; k < room.tiles.size(); k++) {
        Tripoint p = to_local(room.tiles[k]);
        add(p.x, p.y, 60);
        for (int d = 0; d < 9; d++) {                     // its walls
          int x = p.x + d / 3 - 1, y = p.y + d % 3 - 1;
          if (x >= 0 && y >= 0 && x < E && y < E && map->move_cost(x, y, 0) == 0 && town_light[x * E + y] < 90) town_light[x * E + y] = 90;
        }
      }
      for (int k = 0; k < room.windows.size(); k++) {
        Tripoint p = to_local(room.windows[k]);
        add(p.x, p.y, 120);
        shine(room.windows[k], 3, 60);
      }
    }
  }
}

int Game::light_at(Tripoint p)
{
  if (town_light.empty() || p.z != 0 || p.x < 0 || p.y < 0 || p.x >= E || p.y >= E || light_x != map->posx || light_y != map->posy) return 0;
  return town_light[p.x * E + p.y];
}

// How far off a lit square shows
int Game::lit_range()
{
  return std::min(DAY_LIGHT, fog_left > 0 && aboard ? 9 : std::max(7, weather_light_cap()));
}
