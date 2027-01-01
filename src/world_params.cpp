#include "settings.h"
#include "world_params.h"
#include "rng.h"
#include "history.h"
#include <sstream>
#include <vector>
#include <algorithm>
#include <cmath>

// See world_params.h

const World_param_def WORLD_PARAM_DEFS[WP_MAX] = {
  { "size",     "World size",              165, 450, 15, 255,
    "How wide the map is. A bigger sea holds more islands, flotillas, bandits and abandoned places." },
  { "land",     "Land in the sea",           8,  36,  2,  20,
    "How much of the open sea is island. The mainland is always there." },
  { "heat",     "Climate",                 -15,  12,  3,   0,
    "The average warmth, the same all over the map, before seasons and weather." },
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
  { "isles",    "Size of the islands",       0,   4,  1,   2,
    "Whether the land is broken into many little islands or gathered into a few great ones." },
  { "shape",    "Lie of the land",           0,   3,  1,   0,
    "How the islands lie: scattered, in long chains, in a ring round you, or in clusters far apart." },
  { "coast",    "Depth of the mainland",    10,  22,  2,  14,
    "How far the dead mainland reaches out from its edge of the map." },
  { "peoples",  "Peoples of the islands",    0, 0x7fff, 1, 0,
    "Who lives out here besides settlers and bandits. At random, every world gets a different handful." },
};

const World_people WORLD_PEOPLES[] = {
  { FACTION_MILITARY, "military" }, { FACTION_FAITH, "faith" }, { FACTION_TRADERS, "traders" },
  { FACTION_NOMADS, "nomads" }, { FACTION_MEDICS, "medics" }, { FACTION_MACHINISTS, "machinists" }
};
const int NUM_WORLD_PEOPLES = sizeof(WORLD_PEOPLES) / sizeof(WORLD_PEOPLES[0]);
// Worlds from before the mix had all of these
const int OLD_MIX = (1 << FACTION_MILITARY) | (1 << FACTION_FAITH) | (1 << FACTION_TRADERS) |
                    (1 << FACTION_NOMADS) | (1 << FACTION_MEDICS);

namespace {

const int YEARS[][2] = { {5, 10}, {10, 20}, {20, 30}, {30, 45}, {45, 70},
                         {70, 100}, {100, 125}, {125, 150} };
const int FLOTILLAS[][2] = { {3, 4}, {5, 7}, {7, 9}, {9, 13}, {13, 16},
                             {16, 20}, {20, 26} };
const int MOST_FLOTILLAS = 36;      // more than this can't be told apart on the map
const int GANGS[] = { 1, 1, 2, 3, 4, 6 };
const float ISLE_FREQ[] = { 1.7f, 1.3f, 1.0f, 0.72f, 0.5f };
const char* ISLE_WORDS[] = { "tiny", "small", "normal", "large", "huge" };
const char* SHAPE_WORDS[] = { "scattered", "in chains", "a ring", "in clusters" };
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
std::string FIXED_SEED_TEXT;

World_params::World_params()
{
  for (int i = 0; i < WP_MAX; i++) v[i] = WORLD_PARAM_DEFS[i].normal;
  seed = -1;
  mix = OLD_MIX;
}

// Worked out from the seed without touching the dice, once, when the world is
// made: peoples added to the game later don't turn up in worlds already made
void World_params::pick_mix()
{
  mix = 0;
  if (v[WP_PEOPLES]) {
    for (int i = 0; i < NUM_WORLD_PEOPLES; i++) mix |= v[WP_PEOPLES] & (1 << WORLD_PEOPLES[i].type);
    return;
  }
  unsigned int roll = stir((unsigned int)seed ^ 0x6d697821u);
  int want = std::min(NUM_WORLD_PEOPLES, 3 + (int)(roll % 3));
  std::vector<int> left;
  for (int i = 0; i < NUM_WORLD_PEOPLES; i++) left.push_back(WORLD_PEOPLES[i].type);
  for (int n = 0; n < want; n++) {
    roll = stir(roll + n + 1);
    int k = roll % left.size();
    mix |= 1 << left[k];
    left.erase(left.begin() + k);
  }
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
    seed_text = "";
    return true;
  }
  if (key == "kind") {                       // --set kind=7: a ready-made world
    World_params p = world_preset(value).p;
    for (int i = 0; i < WP_MAX; i++) v[i] = p.v[i];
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

// A plain number means what it always did, so old seeds still make their worlds
void World_params::set_seed(const std::string &text)
{
  seed_text = "";
  bool number = true;
  for (size_t i = 0; i < text.size() && seed_text.size() < SEED_LETTERS; i++) {
    char c = text[i];
    if (c >= 'a' && c <= 'z') c += 'A' - 'a';
    if (c >= 'A' && c <= 'Z') number = false;
    else if (c < '0' || c > '9') continue;
    seed_text += c;
  }
  if (seed_text.empty()) {
    seed = -1;
  } else if (number && seed_text.size() <= 9 && (seed_text[0] != '0' || seed_text.size() == 1)) {
    seed = 0;
    for (size_t i = 0; i < seed_text.size(); i++) seed = seed * 10 + (seed_text[i] - '0');
  } else {
    unsigned int h = 2166136261u;
    for (size_t i = 0; i < seed_text.size(); i++) h = (h ^ (unsigned char)seed_text[i]) * 16777619u;
    seed = (int)(stir(h) & 0x7fffffff);
  }
}

// Eight letters and numbers, none that look alike
void World_params::roll_seed()
{
  const char* from = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  std::string s(1, from[rng(0, 23)]);
  while (s.size() < 8) s += from[rng(0, 31)];
  set_seed(s);
}

std::string World_params::seed_label() const
{
  if (!seed_text.empty()) return seed_text;
  if (seed < 0) return "";
  std::stringstream ss;
  ss << seed;
  return ss.str();
}

float World_params::isle_freq() const
{
  return ISLE_FREQ[v[WP_ISLES]];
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
  v[WP_PEOPLES] = 0;                 // a roll of its own (pick_mix)
  set_seed("");
}

bool World_params::same_settings(const World_params &o) const
{
  for (int i = 0; i < WP_MAX; i++) {
    if (v[i] != o.v[i]) return false;
  }
  return true;
}

int World_params::mean_temperature() const
{
  return 15 + v[WP_HEAT];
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
  return near_int(55 * calm_scale() * v[WP_CALM] / 100.0f);
}

// A big world has more sea, not a starter boat that can go everywhere: past
// the normal size the calm grows a fifth as fast as the world, and the heavy
// seas take up the room
float World_params::calm_scale() const
{
  float s = scale();
  return s <= 1 ? s : 1 + (s - 1) * 0.2f;
}

std::string World_params::text(int which) const
{
  std::stringstream ss;
  int lo, hi;
  switch (which) {
    case WP_SIZE:     ss << v[which] << " x " << v[which]; break;
    case WP_HEAT:     ss << "about " << temperature_text(mean_temperature()); break;
    case WP_RAIN:     ss << RAIN_WORDS[(v[which] + 30) / 10]; break;
    case WP_YEARS:    years(lo, hi); ss << range(lo, hi); break;
    case WP_FACTIONS: flotillas(lo, hi); ss << range(lo, hi); break;
    case WP_BANDITS:  ss << range(gangs(), gangs() + 1) << " gangs"; break;
    case WP_CALM:     ss << calm_leagues() << " leagues"; break;
    case WP_ISLES:    ss << ISLE_WORDS[v[which]]; break;
    case WP_SHAPE:    ss << SHAPE_WORDS[v[which]]; break;
    case WP_SEASON:   ss << v[which] << " days"; break;
    case WP_PEOPLES:  ss << (v[which] ? "chosen" : "a random handful"); break;
    default:          ss << v[which] << "%"; break;
  }
  return ss.str();
}

// By name, so settings can be added later without breaking worlds
std::string World_params::save_data() const
{
  std::stringstream ss;
  bool text = !seed_text.empty();
  ss << "WORLD_SETTINGS " << WP_MAX + 2 + text << " seed " << seed << " mix " << mix;
  if (text) ss << " seedtext_" << seed_text << " 1";     // older versions skip it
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
    if (key.compare(0, 9, "seedtext_") == 0) seed_text = key.substr(9);
    else if (key == "mix") mix = value;
    else set(key, value);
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
    case 5:
      r.name = "Thousand Isles";
      r.about = "Little islands everywhere, never far from the next.";
      p.set(WP_ISLES, 0);
      p.set(WP_LAND, 30);
      break;
    case 6:
      r.name = "Great Islands";
      r.about = "A few huge islands with country to get lost in, and long crossings between.";
      p.set(WP_ISLES, 4);
      p.set(WP_LAND, 30);
      break;
    case 7:
      r.name = "The Ring";
      r.about = "You start in the middle of a great lagoon, with a broken ring of islands all round.";
      p.set(WP_SHAPE, 2);
      p.set(WP_LAND, 20);
      p.set(WP_CALM, 130);
      break;
    case 8:
      r.name = "Island Chains";
      r.about = "Long strings of islands: follow a chain, or strike out over deep water to the next.";
      p.set(WP_SHAPE, 1);
      p.set(WP_LAND, 18);
      break;
    case 9:
      r.name = "Far Clusters";
      r.about = "Islands huddled in groups, with wide empty sea from one group to another.";
      p.set(WP_SHAPE, 3);
      p.set(WP_LAND, 18);
      break;
    case 10:
      r.name = "Empty Ocean";
      r.about = "A big sea with hardly any land in it. Stock up before you leave.";
      p.set(WP_SIZE, 330);
      p.set(WP_LAND, 8);
      p.set(WP_CALM, 130);
      break;
    case 11:
      r.name = "Drowned World";
      r.about = "A century of rain and rising water. Only the hilltops are left, and what was stored on them.";
      p.set(WP_LAND, 10);
      p.set(WP_ISLES, 1);
      p.set(WP_RAIN, 30);
      p.set(WP_YEARS, 6);
      p.set(WP_LOOT, 125);
      break;
    case 12:
      r.name = "Burning Sands";
      r.about = "Hot and dry: desert, scrub, and islands worth fighting over for their water.";
      p.set(WP_HEAT, 12);
      p.set(WP_RAIN, -30);
      p.set(WP_TROUBLE, 125);
      break;
    case 13:
      r.name = "Green Hell";
      r.about = "Steaming jungle and swamp, and the dead between the trees.";
      p.set(WP_HEAT, 9);
      p.set(WP_RAIN, 30);
      p.set(WP_LAND, 26);
      p.set(WP_DEAD, 175);
      break;
    case 14:
      r.name = "Old World";
      r.about = "A hundred and twenty-five years and more since the Fall: long feuds, many ruins, little left lying about.";
      p.set(WP_YEARS, 7);
      p.set(WP_FACTIONS, 4);
      p.set(WP_LOOT, 50);
      break;
    case 15:
      r.name = "Looming Shore";
      r.about = "The dead mainland takes up far more of the map, and its rough water comes close to home.";
      p.set(WP_COAST, 22);
      p.set(WP_CALM, 80);
      p.set(WP_DEAD, 125);
      break;
    case 16:
      r.name = "Hell and High Water";
      r.about = "The dead on every island, gangs on every sea, storms at the door and not much to eat.";
      p.set(WP_BANDITS, 5);
      p.set(WP_CALM, 50);
      p.set(WP_DEAD, 300);
      p.set(WP_TROUBLE, 300);
      p.set(WP_LOOT, 50);
      break;
    case 17:
      r.name = "Crowded Sea";
      r.about = "Flotillas on every shore: trade, talk and quarrels wherever you put in.";
      p.set(WP_FACTIONS, 6);
      p.set(WP_LAND, 28);
      p.set(WP_YEARS, 5);
      p.set(WP_BANDITS, 1);
      break;
    case 18:
      r.name = "Pocket Sea";
      r.about = "A small world, quick to make and quick to cross.";
      p.set(WP_SIZE, 165);
      p.set(WP_LAND, 24);
      p.set(WP_CALM, 130);
      break;
    case 19:
      r.name = "Wide World";
      r.about = "As much sea as there is room for. Takes a while to make, and a lifetime to see.";
      p.set(WP_SIZE, 450);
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
