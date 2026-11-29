#include "game.h"
#include "rng.h"
#include "monster.h"
#include <cmath>
#include <algorithm>
#include <sstream>

/* Snakeskin: the helm, and driving the boat the way CDDA drives cars.
 *
 * Every tile of the hull is a deck slot (deck_slots(): the footprint at a
 * heading of east, sorted stern to bow).  The middle slot, (0, 0) - the tile
 * the boat's position names - is the wheel.
 *
 * At the helm (H, standing on the wheel) the movement keys drive:
 *   up / down     throttle: astern, stopped, ahead 1 .. top speed
 *   left / right  put the wheel over: the steering cursor ahead of the bow
 *                 moves one heading (45 degrees), up to 90 each way
 *   diagonals     both at once
 * As in CDDA she doesn't turn standing still: every tile she makes, she
 * swings one heading toward the cursor if there's room, so you steer her out
 * of a berth by going ahead or astern with the wheel over.  Every turn the
 * boat moves as many tiles as her throttle, on her own (boat_tick).  Let go of the helm (H) and she carries on while you walk the
 * deck - to a gun, to the side, ashore when she's stopped.  Nobody steers
 * for you: hitting land runs her aground (hull damage, she stops);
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

// The heading one step from (hx, hy) toward (tx, ty), or (hx, hy) itself
static void step_toward(int hx, int hy, int tx, int ty, int &ox, int &oy)
{
  int cur = heading_index(hx, hy), want = heading_index(tx, ty);
  int rel = (want - cur + 8) % 8;
  if (rel > 4) rel -= 8;
  int i = (rel == 0) ? cur : (cur + (rel > 0 ? 1 : 7)) % 8;
  ox = HEADINGS[i][0];
  oy = HEADINGS[i][1];
}

void Game::drive_input(int dx, int dy)
{
  int turn = dx;                        // -1 port, +1 starboard
  int thr = -dy;                        // +1 more throttle
  if (steer_hx == 0 && steer_hy == 0) {
    steer_hx = boat.headx;
    steer_hy = boat.heady;
  }
  if (turn != 0) {
// The wheel: the cursor moves a heading, never more than 90 degrees off the bow
    int cur = heading_index(boat.headx, boat.heady);
    int rel = (heading_index(steer_hx, steer_hy) - cur + 8) % 8;
    if (rel > 4) rel -= 8;
    rel = std::max(-2, std::min(2, rel + (turn > 0 ? 1 : -1)));
    int i = (cur + rel + 8) % 8;
    steer_hx = HEADINGS[i][0];
    steer_hy = HEADINGS[i][1];
  }
  if (thr != 0) {
    throttle = std::max(-1, std::min(max_throttle(), throttle + thr));
  }
  player->use_ap(25);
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
  if (throttle == 0 && GAME.step_onto_ship(target)) {   // across to an empty ship
    return;
  }
  if ((!map->has_flag(TF_WATER, target) || wadeable(target)) &&
      player->can_move_to(map, target.x, target.y)) {
    if (throttle != 0) {
      add_msg("She's still under way - stop her first.");
      return;
    }
    if (msg_query_yn("Go ashore?")) {
      aboard = false;
      at_helm = false;
      player->pos = target;
      player->use_ap(100);
      add_msg(wadeable(target) ?
              "You climb over the side into the shallows. The %s rides at anchor behind you." :
              "You step ashore. The %s rides at anchor behind you.",
              boat.name.c_str());
    }
    return;
  }
  add_msg("That's open water - you'd go over the side.");
}

// Snakeskin: shallows you can wade (not deep water, not a reef)
bool Game::wadeable(Tripoint p)
{
  Tile* t = map->get_tile(p);
  return t && t->terrain && map->has_flag(TF_WATER, p) && t->terrain->movecost > 0;
}

void Game::board_boat(Tripoint target)
{
  Tripoint deck = to_local(boat.pos);
  aboard = true;
  at_helm = false;
  throttle = 0;
  deck_uv = slot_of_offset(boat.cls, Point(target.x - deck.x, target.y - deck.y),
                           boat.headx, boat.heady);
  carry_player();
  player->use_ap(100);
  add_msg("You climb aboard the %s. Press <c=yellow>H<c=/> to take the helm.",
          boat.name.c_str());
}

void Game::toggle_helm()
{
  if (!aboard && on_ship >= 0 && ships.count(on_ship) && ships[on_ship].derelict) {
    claim_ship(on_ship);                     // an empty ship's wheel: take her
    return;
  }
  if (!aboard) {
    add_msg("You're not aboard.");
    return;
  }
  if (at_helm) {
    at_helm = false;
    add_msg("You let go of the wheel.%s", throttle != 0 ?
            " She holds her course and speed." : "");
    return;
  }
  if (!(deck_uv == Point(0, 0))) {
    return;
  }
  at_helm = true;
  steer_hx = boat.headx;
  steer_hy = boat.heady;
  add_msg("You take the helm. <c=yellow>Up/down<c=/>: throttle, "
          "<c=yellow>left/right<c=/>: steer, "
          "<c=yellow>H<c=/>: let go.");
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
    return;
  }
  int steps = abs(throttle);
  if (steer_hx == 0 && steer_hy == 0) {
    steer_hx = boat.headx;
    steer_hy = boat.heady;
  }
  for (int s = 0; s < steps && !game_over; s++) {
    int sgn = throttle > 0 ? 1 : -1;
// Swing a heading toward the wheel as she makes this tile, if there's room
    int nhx, nhy;
    step_toward(boat.headx, boat.heady, steer_hx, steer_hy, nhx, nhy);
    if ((nhx != boat.headx || nhy != boat.heady) &&
        boat_try_move(nhx * sgn, nhy * sgn, nhx, nhy, true, NULL)) {
      continue;
    }
    int dx = boat.headx * sgn, dy = boat.heady * sgn;
    std::string why;
    if (boat_try_move(dx, dy, boat.headx, boat.heady, true, &why)) continue;
// Islanders wading in the way get out of it
    if (clear_islanders_ahead(dx, dy, boat.headx, boat.heady) &&
        boat_try_move(dx, dy, boat.headx, boat.heady, true, &why)) {
      continue;
    }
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
    }
    player->activity = Player_activity();
    return;
  }
}

// Friendly islanders in the tiles the hull is about to take step aside
// (onto any free tile next to them she won't cover).  Returns true if the way
// is now clear of them and nothing else is there.
bool Game::clear_islanders_ahead(int dx, int dy, int hx, int hy)
{
  Tripoint deck = to_local(boat.pos);
  std::vector<Tripoint> ahead =
    boat_footprint(Tripoint(deck.x + dx, deck.y + dy, deck.z), hx, hy);
  bool moved = false;
  for (int i = 0; i < ahead.size(); i++) {
    Entity* e = entities.entity_at(ahead[i]);
    if (!e || e == player) continue;
    if (!is_islander(e) || !e->is_monster() || static_cast<Monster*>(e)->angry) {
      return false;
    }
    bool done = false;
    for (int ox = -1; ox <= 1 && !done; ox++) {
      for (int oy = -1; oy <= 1 && !done; oy++) {
        Tripoint q(e->pos.x + ox, e->pos.y + oy, e->pos.z);
        bool in_way = boat_occupies(q);
        for (int k = 0; k < ahead.size() && !in_way; k++) in_way = (ahead[k] == q);
        if (in_way || entities.entity_at(q) || !e->can_move_to(map, q.x, q.y)) {
          continue;
        }
        if (player->can_sense(e)) {
          add_msg("%s scrambles out of the way.",
                  capitalize(e->get_name_to_player()).c_str());
        }
        e->pos = q;
        done = moved = true;
      }
    }
    if (!done) return false;
  }
  return moved;
}
