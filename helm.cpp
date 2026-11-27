#include "game.h"
#include "rng.h"
#include <cmath>
#include <algorithm>
#include <sstream>

/* Deadwater: the helm, and driving the boat the way CDDA drives cars.
 *
 * Every tile of the hull is a deck slot (deck_slots(): the footprint at a
 * heading of east, sorted stern to bow).  The middle slot, (0, 0) - the tile
 * the boat's position names - is the wheel.
 *
 * At the helm (H, standing on the wheel) the movement keys drive:
 *   up / down     throttle: astern, stopped, ahead 1 .. top speed
 *   left / right  turn one heading (45 degrees) to port / starboard
 *   diagonals     turn and change the throttle together
 * Every turn the boat moves as many tiles as her throttle, on her own
 * (boat_tick).  Let go of the helm (H) and she carries on while you walk the
 * deck - to a gun, to the side, ashore when she's stopped.  / engages the
 * autopilot to the marked harbor; it steers around land and reefs and stops
 * on arrival.  Hitting land runs her aground (hull damage, she stops);
 * creatures in the way are rammed.
 */

std::vector<Point> deck_slots(int cls)
{
  std::vector<Point> s = boat_offsets(BOAT_CLASSES[cls].length, boat_beam(cls),
                                      1, 0);
  for (int a = 0; a < s.size(); a++) {
    for (int b = a + 1; b < s.size(); b++) {
      if (s[b].x < s[a].x || (s[b].x == s[a].x && s[b].y < s[a].y)) {
        std::swap(s[a], s[b]);
      }
    }
  }
  return s;
}

int deck_slot_index(int cls, Point uv)
{
  std::vector<Point> s = deck_slots(cls);
  for (int i = 0; i < s.size(); i++) {
    if (s[i] == uv) return i;
  }
  return -1;
}

int helm_slot(int cls)
{
  return deck_slot_index(cls, Point(0, 0));
}

// The tile (offset from the deck tile) a slot lies on at a heading
Point slot_offset(int cls, Point uv, int hx, int hy)
{
  std::vector<Point> off = boat_offsets(BOAT_CLASSES[cls].length,
                                        boat_beam(cls), hx, hy);
  float len = std::sqrt((float)(hx * hx + hy * hy));
  float px = -hy / len, py = hx / len;
  float fx = uv.x * hx + uv.y * px, fy = uv.x * hy + uv.y * py;
  Point best(0, 0);
  float best_d = 1e9;
  for (int i = 0; i < off.size(); i++) {
    float d = (off[i].x - fx) * (off[i].x - fx) + (off[i].y - fy) * (off[i].y - fy);
    if (d < best_d) { best_d = d; best = off[i]; }
  }
  return best;
}

// Which slot a tile (offset from the deck tile) belongs to at a heading
Point slot_of_offset(int cls, Point off, int hx, int hy)
{
  int half = BOAT_CLASSES[cls].length / 2, beam = boat_beam(cls);
  float len2 = hx * hx + hy * hy, len = std::sqrt(len2);
  int u = (int)floor((off.x * hx + off.y * hy) / len2 + 0.5f);
  int v = (int)floor(off.x * (-hy / len) + off.y * (hx / len) + 0.5f);
  int vmin = (beam == 3) ? -1 : 0, vmax = (beam == 1) ? 0 : 1;
  u = std::max(-half, std::min(half, u));
  v = std::max(vmin, std::min(vmax, v));
  return Point(u, v);
}

int Game::max_throttle()
{
  int t = std::max(1, (boat.speed_rating() + 25) / 50);
  if (player->skills.get_level(SKILL_DRIVING) >= 4) t++;   // seamanship
  return t;
}

std::string Game::throttle_text()
{
  if (throttle < 0) return "astern";
  if (throttle == 0) return "stopped";
  std::stringstream ss;
  ss << "ahead " << throttle << "/" << max_throttle();
  return ss.str();
}

// Keep the player on their deck slot after the boat moves or turns
void Game::carry_player()
{
  if (!aboard || !boat.exists) return;
  Point o = slot_offset(boat.cls, deck_uv, boat.headx, boat.heady);
  Tripoint deck = to_local(boat.pos);
  player->pos = Tripoint(deck.x + o.x, deck.y + o.y, deck.z);
}

// Move the boat one tile (dx, dy), ending at heading (hx, hy).  events:
// whether this counts as sailing (rough water, things at sea).
bool Game::boat_try_move(int dx, int dy, int hx, int hy, bool events,
                         std::string *why)
{
  Tripoint deck = to_local(boat.pos);
  Tripoint next(deck.x + dx, deck.y + dy, deck.z);
  if (!footprint_ok(next, hx, hy, true, why)) return false;
  std::vector<Tripoint> before = boat_tiles();
  wake.push_back(boat.pos);
  if (wake.size() > 6) wake.erase(wake.begin());
  boat.pos = to_absolute(next);
  boat.headx = hx;
  boat.heady = hy;
  carry_player();
  std::vector<Tripoint> t = boat_tiles();
  bool reef = false;
  for (int i = 0; i < t.size(); i++) {
    if (map->get_name(t[i]) == "reef") {
      bool was = false;
      for (int k = 0; k < before.size() && !was; k++) was = (before[k] == t[i]);
      reef = reef || !was;
    }
    check_flotsam(t[i]);
  }
  if (reef) damage_hull(rng(2, 5), "The hull grinds over a reef!");
  if (events) {
    rough_water_tick(player_world_tile());
    sea_tick();
  }
  return true;
}

// Turning in place (the wheel hard over)
bool Game::boat_try_turn(int hx, int hy)
{
  Tripoint deck = to_local(boat.pos);
  if (!footprint_ok(deck, hx, hy, true, NULL)) return false;
  boat.headx = hx;
  boat.heady = hy;
  carry_player();
  return true;
}

namespace {
const int HEADINGS[8][2] = { {1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1},
                             {0,-1}, {1,-1} };      // clockwise from east
int heading_index(int hx, int hy)
{
  for (int i = 0; i < 8; i++) {
    if (HEADINGS[i][0] == hx && HEADINGS[i][1] == hy) return i;
  }
  return 0;
}
}

void Game::drive_input(int dx, int dy)
{
  autopilot = false;
  int turn = dx;                        // -1 port, +1 starboard
  int thr = -dy;                        // +1 more throttle
  if (turn != 0) {
    int i = (heading_index(boat.headx, boat.heady) + (turn > 0 ? 1 : 7)) % 8;
    if (!boat_try_turn(HEADINGS[i][0], HEADINGS[i][1])) {
      add_msg("There's no room to turn her here.");
    }
  }
  if (thr != 0) {
    throttle = std::max(-1, std::min(max_throttle(), throttle + thr));
  }
  player->use_ap(25);
  if (thr != 0) add_msg("Throttle: %s.", throttle_text().c_str());
}

void Game::walk_deck(int dx, int dy)
{
  Tripoint target(player->pos.x + dx, player->pos.y + dy, player->pos.z);
  if (boat_occupies(target)) {
    Tripoint deck = to_local(boat.pos);
    deck_uv = slot_of_offset(boat.cls, Point(target.x - deck.x, target.y - deck.y),
                             boat.headx, boat.heady);
    player->pos = target;
    player->use_ap(100);
    if (deck_uv == Point(0, 0)) {
      add_msg("You're at the wheel. <c=yellow>H<c=/> takes the helm.");
    }
    return;
  }
  if (!map->has_flag(TF_WATER, target) && player->can_move_to(map, target.x, target.y)) {
    if (throttle != 0 || autopilot) {
      add_msg("She's still under way - stop her first.");
      return;
    }
    if (msg_query_yn("Go ashore?")) {
      aboard = false;
      at_helm = false;
      player->pos = target;
      player->use_ap(100);
      add_msg("You step ashore. The %s rides at anchor behind you.",
              boat.name.c_str());
    }
    return;
  }
  add_msg("That's open water - you'd go over the side.");
}

void Game::board_boat(Tripoint target)
{
  Tripoint deck = to_local(boat.pos);
  aboard = true;
  at_helm = false;
  throttle = 0;
  autopilot = false;
  deck_uv = slot_of_offset(boat.cls, Point(target.x - deck.x, target.y - deck.y),
                           boat.headx, boat.heady);
  carry_player();
  player->use_ap(100);
  add_msg("You climb aboard the %s. The wheel is amidships - stand on it and "
          "press <c=yellow>H<c=/> to take the helm.", boat.name.c_str());
}

void Game::toggle_helm()
{
  if (!aboard) {
    add_msg("You're not aboard.");
    return;
  }
  if (at_helm) {
    at_helm = false;
    add_msg("You let go of the wheel.%s", throttle != 0 || autopilot ?
            " She holds her course and speed." : "");
    return;
  }
  if (!(deck_uv == Point(0, 0))) {
    add_msg("The wheel is amidships - stand on it first.");
    return;
  }
  at_helm = true;
  add_msg("You take the helm. <c=yellow>Up/down<c=/>: throttle, "
          "<c=yellow>left/right<c=/>: steer, <c=yellow>/<c=/>: autopilot, "
          "<c=yellow>H<c=/>: let go.");
}

void Game::toggle_autopilot()
{
  if (!aboard) {
    add_msg("You need to be aboard.");
    return;
  }
  if (autopilot) {
    autopilot = false;
    add_msg("Autopilot off. Throttle: %s.", throttle_text().c_str());
    return;
  }
  if (!at_helm) {
    add_msg("Take the helm first (stand on the wheel, H).");
    return;
  }
  if (nav_target < 0) {
    add_msg("No course set. Mark a harbor on the chart (J, or M).");
    return;
  }
  autopilot = true;
  if (throttle <= 0) throttle = max_throttle();
  add_msg("<c=ltcyan>Autopilot set for %s, %s. Let time pass (. or |) - or "
          "steer to take over.<c=/>",
          worldmap->history.settlements[nav_target].name.c_str(),
          throttle_text().c_str());
}

// The tile a gun is mounted on (local), or the player's tile
Tripoint Game::gun_tile(const std::string &id)
{
  std::vector<Point> s = deck_slots(boat.cls);
  for (int i = 0; i < boat.deck.size() && i < s.size(); i++) {
    if (boat.deck[i] == id) {
      Point o = slot_offset(boat.cls, s[i], boat.headx, boat.heady);
      Tripoint deck = to_local(boat.pos);
      return Tripoint(deck.x + o.x, deck.y + o.y, deck.z);
    }
  }
  return player->pos;
}

// Every turn: the boat moves under her own way
void Game::boat_tick()
{
  if (!boat.exists) return;
  if (!aboard) {
    throttle = 0;
    autopilot = false;
    return;
  }
  if (autopilot && throttle <= 0) throttle = max_throttle();
  int steps = abs(throttle);
  for (int s = 0; s < steps && !game_over; s++) {
    if (autopilot) {
      if (nav_target < 0 || port_here() == nav_target) {
        autopilot = false;
        throttle = 0;
        add_msg("<c=ltgreen>The autopilot brings her in and stops.<c=/>");
        player->activity = Player_activity();
        return;
      }
      course_step = Point(0, 0);
      follow_course();
      Point d = course_step;
      if (d.x == 0 && d.y == 0) {
        autopilot = false;
        throttle = 0;
        player->activity = Player_activity();
        return;
      }
      std::string why;
      if (!boat_try_move(d.x, d.y, d.x, d.y, true, &why) &&
          !boat_try_move(d.x, d.y, boat.headx, boat.heady, true, &why)) {
        add_msg("<c=yellow>The autopilot can't get past - %s. It stops her."
                "<c=/>", why == "land" ? "land" : why.c_str());
        autopilot = false;
        throttle = 0;
        player->activity = Player_activity();
        return;
      }
      continue;
    }
    int sgn = throttle > 0 ? 1 : -1;
    int dx = boat.headx * sgn, dy = boat.heady * sgn;
    std::string why;
    if (boat_try_move(dx, dy, boat.headx, boat.heady, true, &why)) continue;
// Blocked: ram whatever's in the water, or run aground
    Tripoint deck = to_local(boat.pos);
    std::vector<Tripoint> ahead =
      boat_footprint(Tripoint(deck.x + dx, deck.y + dy, deck.z), boat.headx,
                     boat.heady);
    Entity* hit = NULL;
    for (int i = 0; i < ahead.size() && !hit; i++) {
      Entity* e = entities.entity_at(ahead[i]);
      if (e && e != player) hit = e;
    }
    if (hit) {
      int dmg = rng(6, 12) * abs(throttle);
      add_msg("<c=ltred>The %s rams %s!<c=/>", boat.name.c_str(),
              hit->get_name_to_player().c_str());
      hit->take_damage(DAMAGE_BASH, dmg, "your boat", BODY_PART_TORSO);
      damage_hull(1, "The bow takes the knock.");
    } else {
      int dmg = rng(2, 4) * abs(throttle);
      damage_hull(dmg, why == "edge" ? "She can't go any further that way!" :
                       "The keel bites - she runs aground!");
      throttle = 0;
      autopilot = false;
    }
    player->activity = Player_activity();
    return;
  }
}
