#include "world_params.h"
#include "rng.h"
#include <sstream>
#include <algorithm>
#include <cmath>

// See world_params.h

const World_param_def WORLD_PARAM_DEFS[WP_MAX] = {
  { "size",     "World size",              165, 450, 15, 255,
    "How wide the map is. A bigger sea holds more islands, flotillas, bandits and abandoned places." },
  { "land",     "Land in the sea",           8,  36,  2,  20,
    "How much of the open sea is island. The mainland is always there." },
  { "heat",     "Climate, north to south", -15,  12,  3,   0,
    "The average warmth at the cold end of the map and at the warm end, before seasons and weather." },
  { "rain",     "Rain",                    -30,  30, 10,   0,
    "Dry worlds run to scrub and desert, wet ones to forest and marsh." },
  { "years",    "Years since the Fall",      0,   7,  1,   4,
    "How long the survivors have had to settle, trade and fight before you arrive." },
  { "factions", "Flotillas that fled",       0,   6,  1,   3,
    "How many flotillas got away in the year of the Fall. More turn up later, and some split." },
  { "bandits",  "Bandits",                   0,   5,  1,   2,
    "Gangs at large in the first years, and how many lairs they hold today." },
  { "calm",     "Calm home waters",         50, 200, 10, 100,
    "How far the gentle water reaches from home before the heavy seas and the storm belt." },
  { "dead",     "The dead on the islands",  25, 300, 25, 100,
    "How many of the dead walk the islands and ruins. The mainland horde stays as it is." },
  { "trouble",  "Trouble at sea",           25, 300, 25, 100,
    "How often you meet something out there: raiders, castaways, wrecks, the drowned." },
  { "season",   "Length of a season",       10,  60,  5,  20,
    "Four of these make a year. Longer seasons mean longer winters." },
  { "loot",     "Loot in the ruins",        25, 200, 25, 100,
    "How much lies about in buildings, crates and caves." },
};

namespace {

const int YEARS[][2] = { {5, 10}, {10, 20}, {20, 30}, {30, 45}, {45, 70},
                         {70, 100}, {100, 125}, {125, 150} };
const int FLOTILLAS[][2] = { {3, 4}, {5, 7}, {7, 9}, {9, 13}, {13, 16},
                             {16, 20}, {20, 26} };
const int MOST_FLOTILLAS = 36;      // more than this can't be told apart on the map
const int GANGS[] = { 1, 1, 2, 3, 4, 6 };
const float LAIRS[] = { 0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f };
const char* RAIN_WORDS[] = { "arid", "dry", "rather dry", "normal", "rather wet",
                             "wet", "drenched" };

int near_int(float f) { return (int)floor(f + 0.5f); }

std::string range(int lo, int hi)
{
  std::stringstream ss;
  ss << lo;
  if (hi != lo) ss << " to " << hi;
  return ss.str();
}

} // namespace

int WORLDMAP_SIZE = 255;
World_params WORLD_RULES;
World_params NEW_WORLD;
int FIXED_SEED = -1;

World_params::World_params()
{
  for (int i = 0; i < WP_MAX; i++) v[i] = WORLD_PARAM_DEFS[i].normal;
  seed = -1;
}

void World_params::set(int which, int value)
{
  if (which < 0 || which >= WP_MAX) return;
  const World_param_def &d = WORLD_PARAM_DEFS[which];
  value = std::max(d.lo, std::min(d.hi, value));
  v[which] = d.lo + (value - d.lo + d.step / 2) / d.step * d.step;
  v[which] = std::min(d.hi, v[which]);
}

bool World_params::set(const std::string &key, int value)
{
  if (key == "seed") {
    seed = value;
    return true;
  }
  for (int i = 0; i < WP_MAX; i++) {
    if (key == WORLD_PARAM_DEFS[i].key) {
      set(i, value);
      return true;
    }
  }
  return false;
}

unsigned int stir(unsigned int n)
{
  n = (n ^ (n >> 16)) * 0x85ebca6bu;
  n = (n ^ (n >> 13)) * 0xc2b2ae35u;
  return n ^ (n >> 16);
}

void World_params::randomize()
{
  unsigned int roll = rng(0, 32767) * 32768u + rng(0, 32767);
  for (int i = 0; i < WP_MAX; i++) {
    const World_param_def &d = WORLD_PARAM_DEFS[i];
    roll = stir(roll + i + 1);
    v[i] = d.lo + d.step * (int)(roll % ((d.hi - d.lo) / d.step + 1));
  }
  seed = -1;
}

bool World_params::same_settings(const World_params &o) const
{
  for (int i = 0; i < WP_MAX; i++) {
    if (v[i] != o.v[i]) return false;
  }
  return true;
}

float World_params::scale() const
{
  return v[WP_SIZE] / (float)WORLD_PARAM_DEFS[WP_SIZE].normal;
}

void World_params::years(int &lo, int &hi) const
{
  lo = YEARS[v[WP_YEARS]][0];
  hi = YEARS[v[WP_YEARS]][1];
}

void World_params::flotillas(int &lo, int &hi) const
{
  lo = std::min(MOST_FLOTILLAS, std::max(3, near_int(FLOTILLAS[v[WP_FACTIONS]][0] * scale())));
  hi = std::min(MOST_FLOTILLAS, std::max(lo, near_int(FLOTILLAS[v[WP_FACTIONS]][1] * scale())));
}

int World_params::gangs() const
{
  return std::max(1, near_int(GANGS[v[WP_BANDITS]] * scale()));
}

float World_params::bandit_share() const
{
  return LAIRS[v[WP_BANDITS]];
}

// Where danger reaches 38, the heavy seas (Worldmap::compute_danger, _roughness)
int World_params::calm_leagues() const
{
  return near_int(55 * scale() * v[WP_CALM] / 100.0f);
}

std::string World_params::text(int which) const
{
  std::stringstream ss;
  int lo, hi;
  switch (which) {
    case WP_SIZE:     ss << v[which] << " x " << v[which]; break;
    case WP_HEAT:     ss << 4 + v[which] << " to " << 27 + v[which] << " C"; break;
    case WP_RAIN:     ss << RAIN_WORDS[(v[which] + 30) / 10]; break;
    case WP_YEARS:    years(lo, hi); ss << range(lo, hi); break;
    case WP_FACTIONS: flotillas(lo, hi); ss << range(lo, hi); break;
    case WP_BANDITS:  ss << range(gangs(), gangs() + 1) << " gangs"; break;
    case WP_CALM:     ss << calm_leagues() << " leagues"; break;
    case WP_SEASON:   ss << v[which] << " days"; break;
    default:          ss << v[which] << "%"; break;
  }
  return ss.str();
}

// By name, so settings can be added later without breaking worlds
std::string World_params::save_data() const
{
  std::stringstream ss;
  ss << "WORLD_SETTINGS " << WP_MAX + 1 << " seed " << seed;
  for (int i = 0; i < WP_MAX; i++) {
    ss << " " << WORLD_PARAM_DEFS[i].key << " " << v[i];
  }
  return ss.str();
}

void World_params::load_data(std::istream &in)
{
  *this = World_params();
  int n = 0;
  in >> n;
  for (int i = 0; i < n && in; i++) {
    std::string key;
    int value;
    in >> key >> value;
    set(key, value);
  }
}

World_preset world_preset(int i)
{
  World_preset r;
  World_params &p = r.p;
  switch (i) {
    case 1:
      r.name = "Quiet Seas";
      r.about = "Wide calm water, few bandits, fewer of the dead.";
      p.set(WP_BANDITS, 0);
      p.set(WP_CALM, 150);
      p.set(WP_DEAD, 50);
      p.set(WP_TROUBLE, 50);
      break;
    case 2:
      r.name = "Fresh Fall";
      r.about = "The dead took the cities only ten or twenty years ago. Few flotillas, many dead, much left to find.";
      p.set(WP_YEARS, 1);
      p.set(WP_FACTIONS, 1);
      p.set(WP_DEAD, 200);
      p.set(WP_LOOT, 150);
      break;
    case 3:
      r.name = "Bandit Waters";
      r.about = "Gangs everywhere, and trouble on every crossing.";
      p.set(WP_BANDITS, 5);
      p.set(WP_CALM, 80);
      p.set(WP_TROUBLE, 175);
      break;
    case 4:
      r.name = "Long Winter";
      r.about = "A cold world with long seasons, and less to live on.";
      p.set(WP_HEAT, -9);
      p.set(WP_SEASON, 40);
      p.set(WP_LOOT, 75);
      break;
    default:
      r.name = "Normal";
      r.about = "The sea as it was meant to be.";
      break;
  }
  return r;
}

int loot_copies()
{
  int pct = WORLD_RULES[WP_LOOT];
  if (pct == 100) return 1;
  return pct / 100 + (rng(1, 100) <= pct % 100 ? 1 : 0);
}
