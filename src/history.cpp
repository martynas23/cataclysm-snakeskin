#include "history.h"
#include "worldmap.h"
#include "rng.h"
#include "stringfunc.h"
#include "time.h"     // STARTING_YEAR
#include <sstream>
#include <algorithm>
#include <math.h>

/* See history.h for the overview.  Tuning knobs are the numbers inline; the
 * dev tool `snakeskin.exe --dump-world` writes the result to worldhistory.txt.
 */

namespace {

const char* FIRST_NAMES[] = {
  "Ada", "Abel", "Agnes", "Amos", "Ana", "Arlo", "Bea", "Bram", "Cal", "Cora",
  "Dale", "Dora", "Eli", "Edda", "Ezra", "Faye", "Finn", "Gil", "Greta",
  "Hal", "Hana", "Ike", "Iris", "Jude", "Juno", "Kai", "Kit", "Lars", "Lena",
  "Mae", "Mira", "Ned", "Nell", "Odo", "Opal", "Pete", "Pia", "Quinn", "Ray",
  "Rhea", "Sam", "Sade", "Tam", "Tess", "Ugo", "Una", "Vic", "Vera", "Wade",
  "Wren", "Yuri", "Zara", "Marek", "Ines", "Tomas", "Ruth", "Oskar", "Lidia",
  "Mateo", "Noor", "Dmitri", "Ilse", "Kofi", "Aiko", "Sven", "Rosa", "Emil"
};
// Snakeskin: the same names sorted by sex, for the player (whose name should
// match the sex they pick); a few go either way
const char* MALE_NAMES[] = {
  "Abel", "Amos", "Arlo", "Bram", "Cal", "Dale", "Eli", "Ezra", "Finn", "Gil",
  "Hal", "Ike", "Jude", "Lars", "Ned", "Odo", "Pete", "Ray", "Sam", "Tam", "Ugo",
  "Vic", "Wade", "Yuri", "Marek", "Tomas", "Oskar", "Mateo", "Dmitri", "Kofi",
  "Sven", "Emil", "Kai", "Kit", "Quinn"
};
const char* FEMALE_NAMES[] = {
  "Ada", "Agnes", "Ana", "Bea", "Cora", "Dora", "Edda", "Faye", "Greta", "Hana",
  "Iris", "Juno", "Lena", "Mae", "Mira", "Nell", "Opal", "Pia", "Rhea", "Sade",
  "Tess", "Una", "Vera", "Wren", "Zara", "Ines", "Ruth", "Lidia", "Noor", "Ilse",
  "Aiko", "Rosa", "Kai", "Kit", "Quinn"
};
const char* SURNAMES[] = {
  "Abbott", "Barlow", "Calder", "Crane", "Dunmore", "Ellery", "Fenwick",
  "Garrow", "Hale", "Harrow", "Ives", "Jessop", "Keel", "Lowell", "Marsh",
  "Mercer", "Nash", "Orme", "Pike", "Quill", "Rook", "Salter", "Shaw",
  "Teague", "Vance", "Wick", "Yarrow", "Brandt", "Okafor", "Novak", "Reyes",
  "Lindqvist", "Moreau", "Tanaka", "Kowal", "Haddad", "Silva", "Byrne",
  "Ostrova", "Achebe", "Duarte", "Larsen", "Mendez", "Petrov", "Sato"
};
const char* PLACE_PRE[] = {
  "Gull", "Salt", "Drift", "Kelp", "Tide", "Gray", "Storm", "Brine", "Heron",
  "Rook", "Wreck", "Lantern", "Anchor", "Fog", "Mist", "Pike", "Cod", "Eel",
  "Oyster", "Seal", "Tern", "Crane", "Ash", "Cinder", "Black", "Red", "White",
  "Long", "Low", "High", "Cold", "Bitter", "Rust", "Shell", "Gannet",
  "Skerry", "Wind", "Bell", "Crow", "Whale", "Puffin", "Plover", "Curlew",
  "Osprey", "Petrel", "Cormorant", "Raven", "Swan", "Otter", "Herring",
  "Mackerel", "Sturgeon", "Crab", "Limpet", "Mussel", "Barnacle", "Coral",
  "Pearl", "Amber", "Copper", "Iron", "Tin", "Silver", "Slate", "Flint",
  "Chalk", "Granite", "Sand", "Driftwood", "Pine", "Thorn", "Bramble",
  "Heather", "Fern", "Moss", "Reed", "Willow", "Birch", "Alder", "Rowan",
  "Frost", "Ice", "Snow", "Rain", "Thunder", "Squall", "Gale", "Ember",
  "Smoke", "Dusk", "Dawn", "Moon", "Star", "Sun", "North", "South", "East",
  "West", "Far", "Deep", "Broad", "Stone", "Green", "Blue", "Gold", "Hollow",
  "Lone", "Lost", "Still", "Silent", "Grim", "Widow", "Pilot", "Mast", "Sail",
  "Oar", "Keel", "Rope", "Net", "Hook", "Harpoon", "Beacon", "Barrel", "Tar"
};
const char* PLACE_SUF[] = {
  "haven", "port", "ford", "wick", "holm", "rock", "mouth", "point", "reach",
  "hold", "watch", "cove", "stead", "mere", "gate", "landing", "bay", "head",
  "ness", "wall", "bridge", "quay", "pier", "strand", "shore", "sound",
  "fell", "cliff", "bluff", "ridge", "field", "wood", "ton", "bury", "well",
  "light", "fall", "harbor", "moor", "march", "end", "rest", "wharf", "hithe",
  "combe", "garth", "thorpe", "by", "burn", "brook", "hollow", "crest",
  "ferry"
};
const char* PLACE_WHOLE[] = {
  "Last Landing", "Mercy Point", "Fort Hope", "Little Refuge",
  "Second Chance", "Saint Elmo", "New Dawn", "Lighthouse Rock", "Quarantine",
  "Keepsafe", "Shelter Bay", "Good Harbor", "Deliverance", "Patience",
  "Low Tide", "Journeys End", "Safe Harbor", "High Water", "Slack Water",
  "Fair Wind", "Lee Shore", "New Hope", "Hard Bargain", "World End",
  "Providence", "Perseverance", "Endurance", "Concord", "Resolution",
  "Fortitude", "Temperance", "Prosperity", "Solace", "Respite", "Reprieve",
  "Sanctuary", "Salvation", "Redemption", "Homecoming", "Landfall", "Leeward",
  "Windward", "Halfway", "The Moorings", "The Breakwater", "The Narrows",
  "Dry Dock", "Ferry Landing", "Pilot Station", "Customs House",
  "Signal Hill", "Lookout Point", "Cape Sorrow", "Cape Comfort",
  "Cape Farewell", "Point Despair", "Point Relief", "Port Mercy",
  "Port Plenty", "Port Sorrow", "Fort Defiance", "Fort Resolve",
  "Fort Lantern", "Camp Hopeful", "Saint Brendan", "Saint Nicholas",
  "Saint Clement", "Saint Piran", "Hangman Bay", "Smugglers Cove",
  "Dead Calm", "Seven Boats", "Three Anchors", "Nine Fathoms", "Candlewick",
  "Tidewater", "Bell Harbor", "Cold Comfort", "Better Days", "Tomorrow",
  "Plenty", "Small Mercy", "Long Wait", "First Light", "Last Light"
};
const char* ISLAND_KIND[] = {
  "Island", "Isle", "Key", "Cay", "Holm", "Skerry", "Rock", "Islet", "Atoll",
  "Reef", "Head", "Stack", "Ledge", "Shoal", "Bank", "Point", "Ness"
};
const char* ISLAND_SUF[] = {
  "holm", "ey", "ay", "oe", "say", "ness", "skerry"
};
const char* ISLAND_WHOLE[] = {
  "Dead Man Rock", "Widow Island", "Hangman Island", "Drowned Man Key",
  "Skeleton Key", "Gallows Rock", "Coffin Island", "Parson Island",
  "Smuggler Isle", "Pirate Cay", "Deserter Island", "Hermit Isle",
  "Convict Rock", "Lepers Isle", "Kings Island", "Queens Isle", "Bishop Rock",
  "Three Sisters", "Two Brothers", "Old Man Rock", "Devils Island",
  "Angel Rock", "Wolf Rock", "Goat Island", "Sheep Isle", "Hog Island",
  "Horse Island", "Rabbit Island", "Rat Island", "Snake Island",
  "Turtle Island", "Bird Island", "Bone Island", "Powder Island",
  "Treasure Cay", "Shipwreck Isle", "Anvil Rock", "Needle Rock",
  "Table Island", "Saddle Island", "Sugarloaf", "Crescent Island",
  "Ragged Island", "Broken Isle", "Split Rock", "Forgotten Isle", "Far Isle",
  "Farewell Island", "Desolation", "Disappointment", "Inaccessible",
  "Deception Island", "Danger Island", "Lonely Isle"
};
// Snakeskin: islands of the old world that kept their names after the Fall
const char* REAL_ISLANDS[] = {
  "Alderney", "Sark", "Herm", "Jethou", "Guernsey", "Jersey", "Lundy",
  "Lindisfarne", "Anglesey", "Bardsey", "Caldey", "Skomer", "Skokholm",
  "Ramsey", "Flat Holm", "Steep Holm", "Brownsea", "Tresco", "Bryher",
  "Saint Agnes", "Annet", "Samson", "Isle of Man", "Isle of Wight",
  "Isle of Skye", "Isle of Mull", "Isle of Rum", "Isle of Muck",
  "Isle of Eigg", "Canna", "Coll", "Tiree", "Iona", "Staffa", "Ulva", "Jura",
  "Islay", "Colonsay", "Oronsay", "Gigha", "Arran", "Ailsa Craig", "Raasay",
  "Scalpay", "Harris", "Lewis", "Barra", "Vatersay", "Mingulay", "Berneray",
  "Eriskay", "Benbecula", "Saint Kilda", "Rockall", "North Rona", "Hoy",
  "Rousay", "Westray", "Stronsay", "Sanday", "Shapinsay", "Papa Westray",
  "Fair Isle", "Foula", "Unst", "Yell", "Fetlar", "Whalsay", "Bressay",
  "Mousa", "Achill", "Inishmore", "Inishmaan", "Inisheer", "Inishbofin",
  "Clare Island", "Rathlin", "Tory Island", "Valentia", "Skellig Michael",
  "Great Blasket", "Heligoland", "Sylt", "Amrum", "Borkum", "Norderney",
  "Texel", "Vlieland", "Terschelling", "Ameland", "Bornholm", "Anholt",
  "Samso", "Gotland", "Oland", "Hven", "Saaremaa", "Hiiumaa", "Vardo",
  "Senja", "Hitra", "Froya", "Jan Mayen", "Bear Island", "Svalbard",
  "Surtsey", "Grimsey", "Heimaey", "Ushant", "Belle Ile", "Groix", "Oleron",
  "Noirmoutier", "Capri", "Ischia", "Procida", "Elba", "Giglio",
  "Montecristo", "Stromboli", "Lipari", "Vulcano", "Pantelleria", "Lampedusa",
  "Gozo", "Comino", "Hvar", "Vis", "Korcula", "Corfu", "Ithaca", "Paxos",
  "Zakynthos", "Kythira", "Hydra", "Naxos", "Paros", "Milos", "Santorini",
  "Patmos", "Samos", "Lemnos", "Lesbos", "Skyros", "Rhodes", "Tenedos",
  "Minorca", "Formentera", "Lanzarote", "La Gomera", "El Hierro", "Madeira",
  "Porto Santo", "Flores", "Corvo", "Faial", "Pico", "Terceira", "Nantucket",
  "Cuttyhunk", "Block Island", "Fishers Island", "Plum Island", "Monhegan",
  "Matinicus", "Vinalhaven", "Isle au Haut", "Deer Isle", "Swans Island",
  "Grand Manan", "Campobello", "Sable Island", "Cape Breton", "Fogo",
  "Anticosti", "Belle Isle", "Mackinac", "Manitoulin", "Beaver Island",
  "Isle Royale", "Alcatraz", "Angel Island", "Farallon", "Catalina",
  "San Nicolas", "Whidbey", "Orcas Island", "Lopez Island", "Vashon",
  "Bainbridge", "Salt Spring", "Galiano", "Kodiak", "Unalaska", "Attu",
  "Kiska", "Adak", "Nunivak", "Ocracoke", "Hatteras", "Roanoke", "Assateague",
  "Chincoteague", "Tangier", "Sapelo", "Tybee", "Sanibel", "Captiva",
  "Key Largo", "Dry Tortugas", "Bimini", "Eleuthera", "Inagua", "Tortuga",
  "Anegada", "Tortola", "Virgin Gorda", "Saba", "Nevis", "Montserrat",
  "Barbuda", "Bequia", "Mustique", "Carriacou", "Roatan", "Providencia",
  "Cozumel", "Saint Helena", "Ascension", "Tristan da Cunha", "Gough Island",
  "Bouvet", "South Georgia", "Kerguelen", "Heard Island", "Macquarie",
  "Robben Island", "Zanzibar", "Pemba", "Lamu", "Socotra", "Rodrigues",
  "Aldabra", "Diego Garcia", "Christmas Island", "Lombok", "Komodo",
  "Ternate", "Tidore", "Banda", "Rottnest", "Kangaroo Island", "King Island",
  "Flinders Island", "Bruny", "Lord Howe", "Norfolk Island", "Stewart Island",
  "Great Barrier", "Chatham", "Pitcairn", "Easter Island", "Juan Fernandez",
  "Chiloe", "Tahiti", "Moorea", "Bora Bora", "Rarotonga", "Niue", "Tuvalu",
  "Nauru", "Yap", "Pohnpei", "Wake Island", "Midway", "Molokai", "Lanai",
  "Niihau", "Kauai", "Sado", "Tsushima", "Iki", "Yakushima", "Hashima",
  "Miyajima", "Jeju", "Ulleung", "Lamma", "Lantau", "Olkhon", "Sakhalin"
};
const char* HOLY[] = {
  "Rising Water", "Last Lantern", "Drowned Saint", "Second Flood",
  "Quiet Dead", "Burning Sea", "Morning Star", "Ark", "Deep Mercy"
};
const char* BANDIT_COLOR[] = {
  "Black", "Red", "Rust", "Gray", "Salt", "Bone", "Blood"
};
const char* BANDIT_BEAST[] = {
  "Gulls", "Knives", "Wolves", "Sharks", "Crows", "Eels", "Hounds", "Jackals"
};
const char* ILLNESS[] = {
  "a fever", "the flux", "an old bite gone bad", "a winter cough", "infection"
};

#define PICK(arr) arr[rng(0, sizeof(arr) / sizeof(arr[0]) - 1)]

// "Gull" + "haven"; empty if the two don't join well ("Gulllanding",
// "Hollowhollow")
std::string join_name(const std::string &pre, const std::string &suf)
{
  int n = pre.size();
  if (n >= 2 && pre[n - 1] == suf[0] && pre[n - 2] == suf[0]) return "";
  std::string low = no_caps(pre);
  if ((low.size() >= suf.size() && low.substr(low.size() - suf.size()) == suf) ||
      (is_vowel(pre[n - 1]) && is_vowel(suf[0]))) return "";
  return pre + suf;
}

const nc_color FACTION_COLORS[] = {
  c_ltcyan, c_yellow, c_ltgreen, c_magenta, c_pink, c_ltblue, c_white,
  c_cyan, c_green, c_brown
};

// Snakeskin: faction map colours.  The terminal has 16 colours, which gave
// about six factions you could tell apart; on the pixel maps each faction
// gets a colour of its own instead, picked as far as possible from those of
// the factions still living.  A breakaway takes a shade near its parent's;
// bandit gangs share a family of reds, rusts and oranges.  `color` (text)
// is the nearest terminal colour.

const int TERM_RGB[16][3] = {     // as navdraw.cpp draws the terminal colours
  {0, 0, 0}, {192, 192, 192}, {192, 0, 0}, {0, 160, 0}, {0, 0, 200},
  {0, 160, 160}, {180, 0, 180}, {150, 90, 20}, {96, 96, 96},
  {255, 255, 255}, {255, 80, 80}, {80, 255, 80}, {90, 140, 255},
  {90, 255, 255}, {255, 140, 200}, {255, 255, 80},
};

unsigned int term_rgb(nc_color c)
{
  const int* q = TERM_RGB[c & 15];
  return (q[0] << 16) | (q[1] << 8) | q[2];
}

// "Redmean" distance: cheap and close enough to how far apart colours look
int color_dist(unsigned int a, unsigned int b)
{
  int r1 = (a >> 16) & 255, g1 = (a >> 8) & 255, b1 = a & 255;
  int r2 = (b >> 16) & 255, g2 = (b >> 8) & 255, b2 = b & 255;
  int rm = (r1 + r2) / 2, dr = r1 - r2, dg = g1 - g2, db = b1 - b2;
  return (int)sqrt((float)(((512 + rm) * dr * dr) >> 8) + 4 * dg * dg +
                   (((767 - rm) * db * db) >> 8));
}

unsigned int hsv_rgb(float h, float s, float v)
{
  h = fmod(h, 360.0f);
  if (h < 0) h += 360.0f;
  float c = v * s, x = c * (1 - fabs(fmod(h / 60.0f, 2.0f) - 1)), m = v - c;
  float r = 0, g = 0, b = 0;
  if      (h < 60)  { r = c; g = x; }
  else if (h < 120) { r = x; g = c; }
  else if (h < 180) { g = c; b = x; }
  else if (h < 240) { g = x; b = c; }
  else if (h < 300) { r = x; b = c; }
  else              { r = c; b = x; }
  return ((int)((r + m) * 255) << 16) | ((int)((g + m) * 255) << 8) |
         (int)((b + m) * 255);
}

// How far apart two faction colours look on the map, in OKLab (a colour
// space where equal steps look equal - greens bunch up, blues spread out),
// x 1000.  Lightness counts for half: a pale and a deep green still read as
// green on a washed-over island.
void oklab(unsigned int c, float &L, float &A, float &B)
{
  float v[3] = { ((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f,
                 (c & 255) / 255.0f };
  for (int i = 0; i < 3; i++) {
    v[i] = v[i] <= 0.04045f ? v[i] / 12.92f : pow((v[i] + 0.055f) / 1.055f, 2.4f);
  }
  float l = cbrt(0.4122214708f * v[0] + 0.5363325363f * v[1] + 0.0514459929f * v[2]);
  float m = cbrt(0.2119034982f * v[0] + 0.6806995451f * v[1] + 0.1073969566f * v[2]);
  float s = cbrt(0.0883024619f * v[0] + 0.2817188376f * v[1] + 0.6299787005f * v[2]);
  L = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
  A = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
  B = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

int faction_dist(unsigned int a, unsigned int b)
{
  float L1, A1, B1, L2, A2, B2;
  oklab(a, L1, A1, B1);
  oklab(b, L2, A2, B2);
  float dl = (L1 - L2) * 0.5f, da = A1 - A2, db = B1 - B2;
  return (int)(1000 * sqrt(dl * dl + da * da + db * db));
}

// The bandit family
const unsigned int BANDIT_RGB[] = {
  0xC8302A, 0xE85A3A, 0x9A2222, 0xD8742A, 0xB04A1C, 0x8E1C3A, 0xF07858,
  0xC05A50
};

// How common each people is, of those a world has (World_params::mix).  The first
// six add up to 100: a world from before the mix rolls as it always did
const struct { Faction_type type; int weight; } PEOPLES[] = {
  { FACTION_SETTLERS, 28 }, { FACTION_MILITARY, 18 }, { FACTION_FAITH, 15 }, { FACTION_TRADERS, 15 },
  { FACTION_NOMADS, 13 }, { FACTION_MEDICS, 11 }, { FACTION_MACHINISTS, 14 }
};
const int NUM_PEOPLES = sizeof(PEOPLES) / sizeof(PEOPLES[0]);

int clamp_int(int v, int lo, int hi)
{
  return v < lo ? lo : (v > hi ? hi : v);
}

} // namespace

Faction_type History::civil_type(bool first)
{
  int mix = world->params.mix | (1 << FACTION_SETTLERS);
  if (first) {
    std::vector<Faction_type> missing;
    for (int i = 0; i < NUM_PEOPLES; i++) {
      if (!(mix & (1 << PEOPLES[i].type))) continue;
      bool found = false;
      for (int f = 0; f < factions.size() && !found; f++) {
        found = factions[f].type == PEOPLES[i].type;
      }
      if (!found) missing.push_back(PEOPLES[i].type);
    }
    if (!missing.empty()) return missing[rng(0, missing.size() - 1)];
  }
  int total = 0;
  for (int i = 0; i < NUM_PEOPLES; i++) {
    if (mix & (1 << PEOPLES[i].type)) total += PEOPLES[i].weight;
  }
  int r = rng(1, total);
  for (int i = 0; i < NUM_PEOPLES; i++) {
    if (!(mix & (1 << PEOPLES[i].type))) continue;
    r -= PEOPLES[i].weight;
    if (r <= 0) return PEOPLES[i].type;
  }
  return FACTION_SETTLERS;
}

void History::pick_colors(int faction)
{
  Hist_faction &fac = factions[faction];
  bool bandit = (fac.type == FACTION_BANDITS);
// What it must stand apart from: the living, plus what the maps already
// use - ruins grey, the mainland's red, white for you, the magenta ring
  std::vector<unsigned int> taken;
  for (int i = 0; i < factions.size(); i++) {
    if (i == faction || factions[i].ended != -1 || i == fac.parent) continue;
    if ((factions[i].type == FACTION_BANDITS) != bandit) continue;
    taken.push_back(factions[i].rgb);
  }
  if (!bandit) {
    taken.push_back(0x6A6A6A);
    taken.push_back(0x961E19);
    taken.push_back(0xFFFFFF);
    taken.push_back(0xFF4FD8);
    taken.push_back(0x5C8A3C);        // the islands' own green
    taken.push_back(0x1C2C6E);        // the sea
    taken.push_back(0xD8742A);        // the bandits' rust and red
    taken.push_back(0xC8302A);
  }
  std::vector<unsigned int> cands;
  if (bandit) {
    for (int i = 0; i < sizeof(BANDIT_RGB) / sizeof(BANDIT_RGB[0]); i++) {
      cands.push_back(BANDIT_RGB[i]);
    }
  } else {
// Hues clear of the bandits' reds, at three strengths
    const float SV[3][2] = { {0.60f, 1.00f}, {0.85f, 0.85f}, {0.70f, 0.62f} };
    for (int hue = 32; hue <= 328; hue += 4) {
      for (int t = 0; t < 3; t++) {
        cands.push_back(hsv_rgb(hue, SV[t][0], SV[t][1]));
      }
    }
  }
// A breakaway keeps a family likeness: a shade near its parent's colour,
// but not so near it can't be told apart
  bool kin = (!bandit && fac.parent >= 0 && fac.parent < factions.size() &&
              factions[fac.parent].type != FACTION_BANDITS);
  unsigned int best = cands[0];
  int best_score = -1;
  for (int pass = 0; pass < 2 && best_score < 0; pass++) {
    for (int i = 0; i < cands.size(); i++) {
      if (kin && pass == 0) {
        int d = faction_dist(cands[i], factions[fac.parent].rgb);
        if (d < 60 || d > 130) continue;
      }
      int score = 9999;
      for (int k = 0; k < taken.size(); k++) {
        score = std::min(score, faction_dist(cands[i], taken[k]));
      }
      score += rng(0, 8);             // so every world isn't the same
      if (score > best_score) {
        best_score = score;
        best = cands[i];
      }
    }
  }
  fac.rgb = best;
// The text colour: the nearest terminal colour of the right kind
  if (bandit) {
    fac.color = color_dist(best, term_rgb(c_red)) <
                color_dist(best, term_rgb(c_ltred)) ? c_red : c_ltred;
  } else {
    int ncol = sizeof(FACTION_COLORS) / sizeof(FACTION_COLORS[0]);
    int bd = 99999;
    for (int c = 0; c < ncol; c++) {
      int d = color_dist(best, term_rgb(FACTION_COLORS[c]));
      if (d < bd) {
        bd = d;
        fac.color = FACTION_COLORS[c];
      }
    }
  }
}

std::string faction_type_name(Faction_type type)
{
  switch (type) {
    case FACTION_SETTLERS: return "settlers";
    case FACTION_MILITARY: return "military remnant";
    case FACTION_FAITH:    return "faith";
    case FACTION_TRADERS:  return "traders";
    case FACTION_BANDITS:  return "bandits";
    case FACTION_NOMADS:   return "sea nomads";
    case FACTION_MEDICS:   return "medics";
    case FACTION_MACHINISTS: return "machinists";
    default:               return "unknown";
  }
}

History::History()
{
  threat_relief = 0;
  clear();
}

void History::clear()
{
  live = false;
  keep = -1;
  touched.clear();
  cleansed.clear();
  threat_relief = 0;
  figures.clear();
  factions.clear();
  settlements.clear();
  islands.clear();
  events.clear();
  marker.clear();
  fall_year = present_year = STARTING_YEAR;
  mainland_city = "";
  world = NULL;
  year = 0;
}

// ---------------------------------------------------------------------------
// Names

bool History::name_taken(std::string name)
{
  for (int i = 0; i < settlements.size(); i++) {
    if (settlements[i].name == name) return true;
  }
  for (int i = 0; i < factions.size(); i++) {
    if (factions[i].name == name) return true;
  }
  for (int i = 0; i < islands.size(); i++) {
    if (islands[i].name == name) return true;
  }
  return (name == mainland_city);
}

std::string History::place_name()
{
  std::string ret;
  for (int tries = 0; tries < 50; tries++) {
    if (one_in(6)) {
      ret = PICK(PLACE_WHOLE);
    } else {
      ret = join_name(PICK(PLACE_PRE), PICK(PLACE_SUF));
      if (ret.empty()) continue;
    }
    if (!name_taken(ret)) {
      break;
    }
  }
  return ret;
}

std::string History::island_name()
{
  std::string ret;
  for (int tries = 0; tries < 50; tries++) {
// 40% real islands, 25% prefix + kind, 15% surname + kind, 10% one word, 10% whole
    int r = rng(1, 100);
    if (r <= 40) {
      ret = PICK(REAL_ISLANDS);
    } else if (r <= 65) {
      ret = std::string(PICK(PLACE_PRE)) + " " + PICK(ISLAND_KIND);
    } else if (r <= 80) {
      ret = std::string(PICK(SURNAMES)) + " " + PICK(ISLAND_KIND);
    } else if (r <= 90) {
      ret = join_name(PICK(PLACE_PRE), PICK(ISLAND_SUF));
      if (ret.empty()) continue;
    } else {
      ret = PICK(ISLAND_WHOLE);
    }
    if (!name_taken(ret)) {
      break;
    }
  }
  return ret;
}

std::string History::person_name(int faction)
{
  if (faction >= 0 && faction < factions.size() && factions[faction].type == FACTION_BANDITS) {
    return bandit_name(true);
  }
  return std::string(PICK(FIRST_NAMES)) + " " + PICK(SURNAMES);
}

std::string History::city_name()
{
  std::string s = PICK(SURNAMES);
  switch (rng(1, 4)) {
    case 1:  return "Port " + s;
    case 2:  return s + " City";
    case 3:  return "New " + s;
    default: return "Saint " + std::string(PICK(FIRST_NAMES));
  }
}

namespace {
// "The Breakwater" in "the Breakwater Co-operative"
std::string bare(const std::string &place)
{
  return place.compare(0, 4, "The ") == 0 ? place.substr(4) : place;
}
// Worlds made before that was minded
std::string one_the(std::string s)
{
  for (size_t at; (at = s.find("the The ")) != std::string::npos; ) s.erase(at + 4, 4);
  return s;
}
}

std::string History::faction_name(Faction_type type, std::string place)
{
  std::string ret;
  for (int tries = 0; tries < 50; tries++) {
    switch (type) {
      case FACTION_SETTLERS:
        switch (rng(1, 4)) {
          case 1:  ret = "the " + bare(place) + " Compact"; break;
          case 2:  ret = "the Free Families of " + place; break;
          case 3:  ret = "the " + bare(place) + " Fishers' Union"; break;
          default: ret = "the " + bare(place) + " Co-operative"; break;
        }
        break;
      case FACTION_MILITARY:
        switch (rng(1, 3)) {
          case 1:  ret = "the " + bare(place) + " Garrison"; break;
          case 2:  ret = "the Coastal Command"; break;
          default: ret = "the Harbor Guard of " + place; break;
        }
        break;
      case FACTION_FAITH:
        switch (rng(1, 3)) {
          case 1:  ret = "the Church of the " + std::string(PICK(HOLY)); break;
          case 2:  ret = "the Children of the " + std::string(PICK(HOLY)); break;
          default: ret = "the Congregation of " + place; break;
        }
        break;
      case FACTION_TRADERS:
        switch (rng(1, 4)) {
          case 1:  ret = "the " + bare(place) + " Yacht Club"; break;
          case 2:  ret = "the " + std::string(PICK(SURNAMES)) +
                         " Shipping Company"; break;
          case 3:  ret = "the Salvage Guild of " + place; break;
          default: ret = "the " + bare(place) + " Exchange"; break;
        }
        break;
      case FACTION_NOMADS:
        switch (rng(1, 4)) {
          case 1:  ret = "the " + bare(place) + " Drifters"; break;
          case 2:  ret = "the " + std::string(PICK(SURNAMES)) + " Flotilla"; break;
          case 3:  ret = "the Tidewalkers of " + place; break;
          default: ret = "the Raft Folk of " + place; break;
        }
        break;
      case FACTION_MEDICS:
        switch (rng(1, 4)) {
          case 1:  ret = "the " + bare(place) + " Infirmary"; break;
          case 2:  ret = "the Mercy Ship " + place; break;
          case 3:  ret = "the Physicians of " + place; break;
          default: ret = "the " + std::string(PICK(SURNAMES)) + " Clinic"; break;
        }
        break;
      case FACTION_MACHINISTS:
        switch (rng(1, 4)) {
          case 1:  ret = "the " + bare(place) + " Engine Works"; break;
          case 2:  ret = "the Fitters of " + place; break;
          case 3:  ret = "the " + std::string(PICK(SURNAMES)) + " Foundry"; break;
          default: ret = "the " + bare(place) + " Machinists' Union"; break;
        }
        break;
      case FACTION_BANDITS:
      default:
        switch (rng(1, 6)) {
          case 1:
          case 2:  ret = "the " + std::string(PICK(BANDIT_COLOR)) + " " +
                         PICK(BANDIT_BEAST); break;
          case 3:  ret = bandit_surname() + "'s Raiders"; break;
          case 4:  ret = "the " + std::string(PICK(PLACE_PRE)) +
                         "knife Company"; break;
          case 5:  ret = "the Brotherhood of the " +
                         std::string(PICK(BANDIT_COLOR)) + " Flag"; break;
          default: ret = "the Free Gunmen of " + place; break;
        }
        break;
    }
    if (!name_taken(ret)) {
      break;
    }
    place = place_name();
  }
  return ret;
}

std::string History::title_for(Faction_type type)
{
  switch (type) {
    case FACTION_SETTLERS: return one_in(2) ? "Elder" : "Speaker";
    case FACTION_MILITARY: return one_in(2) ? "Commander" : "Captain";
    case FACTION_FAITH:    return one_in(2) ? "Prophet" : "Reverend";
    case FACTION_TRADERS:  return one_in(2) ? "Director" : "Commodore";
    case FACTION_BANDITS:  return one_in(2) ? "Boss" : "Warlord";
    case FACTION_NOMADS:   return one_in(2) ? "Skipper" : "Navigator";
    case FACTION_MEDICS:   return one_in(2) ? "Doctor" : "Matron";
    case FACTION_MACHINISTS: return one_in(2) ? "Foreman" : "Chief Engineer";
    default:               return "Leader";
  }
}

// ---------------------------------------------------------------------------
// Helpers

std::string History::year_str()
{
  std::stringstream ss;
  ss << (fall_year + year);
  return ss.str();
}

void History::log(std::string text)
{
  Hist_event ev;
  ev.year = fall_year + year;
  if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') {
    text[0] = text[0] - 'a' + 'A';
  }
  ev.text = text;
  events.push_back(ev);
}

std::string History::island_ref(int island)
{
  if (island < 0 || island >= islands.size()) {
    return "the sea";
  }
  return islands[island].name;
}

Hist_island* History::get_island(int island_id)
{
  if (island_id < 0 || island_id >= islands.size()) {
    return NULL;
  }
  return &(islands[island_id]);
}

int History::island_distance(int a, int b)
{
  return rl_dist(islands[a].center, islands[b].center);
}

int History::faction_population(int faction)
{
  int ret = 0;
  for (int i = 0; i < settlements.size(); i++) {
    if (settlements[i].faction == faction &&
        settlements[i].state == SETTLEMENT_ALIVE) {
      ret += settlements[i].population;
    }
  }
  return ret;
}

std::vector<int> History::faction_settlements(int faction)
{
  std::vector<int> ret;
  for (int i = 0; i < settlements.size(); i++) {
    if (settlements[i].faction == faction &&
        settlements[i].state == SETTLEMENT_ALIVE) {
      ret.push_back(i);
    }
  }
  return ret;
}

int History::new_figure(int faction, int age)
{
  Hist_figure f;
  f.id = figures.size();
  f.name = person_name(faction);
  f.title = faction >= 0 ? title_for(factions[faction].type) : "";
  f.faction = faction;
  f.born = fall_year + year - age;
  f.died = -1;
  figures.push_back(f);
  return f.id;
}

void History::kill_figure(int f, std::string fate)
{
  if (f < 0 || f >= figures.size() || figures[f].died != -1) {
    return;
  }
  figures[f].died = fall_year + year;
  figures[f].fate = fate;
  int fac = figures[f].faction;
  if (fac >= 0 && factions[fac].leader == f) {
    factions[fac].leader = -1;
  }
}

void History::ensure_leader(int faction)
{
  Hist_faction &fac = factions[faction];
  if (fac.ended != -1 || fac.leader != -1) {
    return;
  }
  int f = new_figure(faction, rng(28, 55));
  fac.leader = f;
  log(figures[f].full_name() + " takes command of " + fac.name + ".");
}

int History::new_faction(Faction_type type, int parent, std::string place)
{
  Hist_faction fac;
  fac.id = factions.size();
  fac.type = type;
  fac.name = faction_name(type, place);
  fac.founded = fall_year + year;
  fac.ended = -1;
  fac.leader = -1;
  fac.parent = parent;
  fac.wealth = rng(5, 20) + (type == FACTION_TRADERS ? 30 : 0);
  fac.color = c_white;
  fac.rgb = 0xFFFFFF;
// Grow everyone's relation tables
  for (int i = 0; i < factions.size(); i++) {
    int rel = rng(-20, 20);
    if (factions[i].type == type) {
      rel += 20;
    }
    if (type == FACTION_BANDITS || factions[i].type == FACTION_BANDITS) {
      rel = -100;
    }
    factions[i].relations.push_back(rel);
    factions[i].war_since.push_back(-1);
    factions[i].allied.push_back(false);
    fac.relations.push_back(rel);
    fac.war_since.push_back(-1);
    fac.allied.push_back(false);
  }
  fac.relations.push_back(100);    // ourselves
  fac.war_since.push_back(-1);
  fac.allied.push_back(false);
  factions.push_back(fac);
  int id = fac.id;
  pick_colors(id);
  factions[id].leader = new_figure(id, rng(30, 55));
  return id;
}

int History::found_settlement(int faction, int island, int population,
                              int founder)
{
  Hist_settlement s;
  s.id = settlements.size();
  s.name = place_name();
  s.island = island;
  s.faction = faction;
  s.founded = fall_year + year;
  s.population = population;
  s.defense = (factions[faction].type == FACTION_MILITARY ? 15 :
               factions[faction].type == FACTION_BANDITS  ? 45 : 0);
  s.state = SETTLEMENT_ALIVE;
  s.ended = -1;
  s.starving = false;
// Settle on the coast (every settlement has a harbor): the tile with open
// sea beside it that is nearest the island's middle - dry ground if there
// is any, otherwise marsh or mangrove (some islands are rimmed with them).
  std::vector<Point> pts = world->get_island_points(island);
  Point best = islands[island].center;
  int best_dist = 9999;
  bool best_dry = false;
// A second settlement on a big island takes the coast farthest from the
// first (scored as distance to the middle, less distance from the first)
  int first = islands[island].settlement;
  Point avoid = (first != -1) ? settlements[first].pos : Point(-999, -999);
// Snakeskin: the sea has to be the open sea, not a lagoon shut inside the
// island; only an island with no such coast at all settles for any water
  for (int pass = 0; pass < 2 && best_dist == 9999; pass++)
  for (int i = 0; i < pts.size(); i++) {
    Worldmap_tile* t = world->get_tile(pts[i]);
    bool dry = !t->has_flag(WTF_WATER);
    if (best_dry && !dry) {
      continue;
    }
    bool sea = false;
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        if ((dx == 0) != (dy == 0) &&
            world->get_altitude(pts[i].x + dx, pts[i].y + dy) <= 0 &&
            (pass == 1 || world->open_sea(pts[i].x + dx, pts[i].y + dy))) {
          sea = true;
        }
      }
    }
    if (!sea) {
      continue;
    }
    int d = rl_dist(pts[i], islands[island].center);
    if (first != -1) {
      d = d - 3 * std::min(30, rl_dist(pts[i], avoid)) + 200;
    }
    if (d < best_dist || (dry && !best_dry)) {
      best_dist = d;
      best = pts[i];
      best_dry = dry;
    }
  }
// Snakeskin: up a river.  Where the island has a river you can sail up from
// the sea, half the time the harbor stands on its bank inland instead (at
// least two leagues up), the dry bank nearest the middle.
  {
    Point rbest(-1, -1);
    int rbest_d = 9999;
    for (int i = 0; i < pts.size(); i++) {
      Worldmap_tile* t = world->get_tile(pts[i]);
      if (t->has_flag(WTF_WATER)) continue;
      int depth = 0;
      bool coast = false;
      for (int k = 0; k < 4; k++) {
        int nx = pts[i].x + (k == 0) - (k == 1), ny = pts[i].y + (k == 2) - (k == 3);
        depth = std::max(depth, world->river_depth(nx, ny));
        coast = coast || world->get_altitude(nx, ny) <= 0;
      }
      if (depth < 2 || coast) continue;
      int d = rl_dist(pts[i], islands[island].center) - depth;
      if (first != -1) {
        d = d - 3 * std::min(30, rl_dist(pts[i], avoid)) + 200;
      }
      if (d < rbest_d) {
        rbest_d = d;
        rbest = pts[i];
      }
    }
    if (rbest.x >= 0 && one_in(2)) {
      best = rbest;
    }
  }
  s.pos = best;
  settlements.push_back(s);
  if (first == -1) {
    islands[island].settlement = s.id;
  } else {
    islands[island].second = s.id;
  }
  islands[island].last_settlement = s.id;
  touched.insert(s.id);
  (void)founder;
  return s.id;
}

void History::settlement_falls(int s, Settlement_state how, std::string text)
{
  Hist_settlement &set = settlements[s];
  touched.insert(s);
  set.state = how;
  set.ended = fall_year + year;
  set.population = 0;
  if (islands[set.island].settlement == s) {
    islands[set.island].settlement = islands[set.island].second;
    islands[set.island].second = -1;
  } else if (islands[set.island].second == s) {
    islands[set.island].second = -1;
  }
  log(text);
}

// Pick an island for a faction to settle, near `from`.  Returns -1 if none.
int History::pick_island(int faction, Point from, int range, bool reclaim)
{
  std::vector<int> options;
  std::vector<int> weights;
  int total = 0;
  bool bandit = (factions[faction].type == FACTION_BANDITS);
  for (int i = 0; i < islands.size(); i++) {
    Hist_island &isl = islands[i];
    if (isl.size < 6 || i == world->get_mainland_id() || (live && keep_isl.count(i))) {
      continue;
    }
// Snakeskin: an island of 110+ tiles (not home) has room for a second
// settlement of another faction - settlers or a bandit gang - on its far side
    bool share = false;
    if (isl.settlement != -1) {
      if (isl.size < 110 || isl.second != -1 || i == 0 ||
          settlements[isl.settlement].faction == faction) {
        continue;
      }
      share = true;
    }
    if (isl.last_settlement != -1 && !reclaim) {
      continue;
    }
    if (isl.last_settlement != -1 &&
        settlements[isl.last_settlement].ended > fall_year + year - 5) {
      continue;   // too soon to go back
    }
    int d = rl_dist(from, isl.center);
    if (range > 0 && d > range) {
      continue;
    }
    int w;
    if (bandit) {
// Bandits like small, out-of-the-way rocks, well away from home waters and
// from other lairs, so they spread across the whole sea
      if (!islands.empty() && rl_dist(isl.center, islands[0].center) < 14) {
        continue;
      }
      w = 2000 / (isl.size + 20) + 10;
      int nearest = 60;
      for (int s = 0; s < settlements.size(); s++) {
        if (settlements[s].state == SETTLEMENT_ALIVE &&
            factions[settlements[s].faction].type == FACTION_BANDITS) {
          nearest = std::min(nearest, rl_dist(isl.center,
                                              islands[settlements[s].island].center));
        }
      }
      w = w * (nearest + 4) / 16;
    } else if (factions[faction].type == FACTION_NOMADS) {
      w = 1500 / (isl.size + 20) + 10;
    } else {
      w = isl.capacity * 10 / (d / 3 + 12);
      w = w * (220 - isl.danger) / 220;
    }
// Snakeskin: every people has its own waters.  With a harbor already, they
// settle close to it, and hardly ever nearer to someone else's; newcomers and
// nomads look for a stretch of sea nobody holds.  Bandits go anywhere.
    bool crowded = false;
    if (!bandit) {
      bool nomad = (factions[faction].type == FACTION_NOMADS);
      int own = 9999, other = 9999;
      for (int s = 0; s < settlements.size(); s++) {
        if (settlements[s].state != SETTLEMENT_ALIVE ||
            factions[settlements[s].faction].type == FACTION_BANDITS) continue;
        int sd = rl_dist(isl.center, islands[settlements[s].island].center);
        int &near_s = (settlements[s].faction == faction) ? own : other;
        near_s = std::min(near_s, sd);
      }
      if (!nomad && own < 9999) {
        if (other <= own || other < 12) continue;      // someone else's waters
        w = w * 32 / (own + 8);
      } else {
        int open = std::min(other, 60);
        w = w * (open + 4) / 16;
        crowded = other < 24;
      }
      if (crowded) w = std::max(1, w / 20);
    }
    if (share) {
      w = std::max(1, w * 2 / 5);              // empty islands first
    }
    if (w <= 0) {
      continue;
    }
    options.push_back(i);
    weights.push_back(w);
    total += w;
  }
  if (total <= 0) {
    return -1;
  }
  int roll = rng(1, total);
  for (int i = 0; i < options.size(); i++) {
    roll -= weights[i];
    if (roll <= 0) {
      return options[i];
    }
  }
  return options.back();
}

// Snakeskin: how far a harbor's word carries, in leagues
int History::reach_of(int s)
{
  return 14 + std::min(12, settlements[s].population / 50);
}

// Whose waters these are: the people whose harbor holds the most sway here, or
// -1 for the open sea.  Nomads hold no waters; bandits prowl what's left round
// their lairs.
int History::waters_of(Point p)
{
  int best = -1, best_v = 100;             // percent of a harbor's reach
  for (int s = 0; s < settlements.size(); s++) {
    Hist_settlement &set = settlements[s];
    if (set.state != SETTLEMENT_ALIVE || factions[set.faction].type == FACTION_BANDITS ||
        factions[set.faction].type == FACTION_NOMADS) continue;
    int dx = set.pos.x - p.x, dy = set.pos.y - p.y, r = reach_of(s);
    int v = (dx * dx + dy * dy) * 100 / (r * r);
    if (v < best_v) {
      best_v = v;
      best = set.faction;
    }
  }
  if (best != -1) return best;
  for (int s = 0; s < settlements.size(); s++) {
    Hist_settlement &set = settlements[s];
    if (set.state != SETTLEMENT_ALIVE || factions[set.faction].type != FACTION_BANDITS) continue;
    int dx = set.pos.x - p.x, dy = set.pos.y - p.y, r = reach_of(s);
    int v = (dx * dx + dy * dy) * 100 / (r * r);
    if (v < best_v) {
      best_v = v;
      best = set.faction;
    }
  }
  return best;
}

// ---------------------------------------------------------------------------
// The simulation

void History::simulate(Worldmap* w)
{
  clear();
  world = w;
  int y0, y1;
  world->params.years(y0, y1);
  int years = rng(y0, y1);
  present_year = STARTING_YEAR;
  fall_year = present_year - years;

  setup_islands();
  the_fall();
  for (year = 0; year <= years; year++) {
    run_year();
  }
  year = years;
  finish();
}

// Keep the same history going for more years; the present moves forward.
void History::advance(Worldmap* w, int years)
{
  if (events.empty()) {
    return;   // nothing to continue (e.g. a world loaded without history)
  }
  world = w;
  for (int i = 0; i < years; i++) {
    year++;
    run_year();
  }
  present_year = fall_year + year;
  finish();
}

bool History::skip_live()
{
  return live && !one_in(4);
}

// Snakeskin: a season of play.  The world's year follows the game's calendar.
void History::live_season(int year_now, int keep_s, std::vector<int> &changed)
{
  if (events.empty() || !world) {
    return;
  }
  if (year_now > fall_year + year) {
    year = year_now - fall_year;
  }
  present_year = fall_year + year;
  live = true;
  keep = keep_s;
  touched.clear();
  if (one_in(4)) {
    arrivals();
  }
  tend_settlements();
  faction_affairs();
  diplomacy();
  bury_dead_factions();
  age_figures();
  live = false;
  keep = -1;
  changed.assign(touched.begin(), touched.end());
  touched.clear();
  rebuild_markers();
}

void History::run_year()
{
  arrivals();
  tend_settlements();
  faction_affairs();
  diplomacy();
  bury_dead_factions();
  age_figures();
  if (WORLDGEN_PROGRESS) {
    WORLDGEN_PROGRESS(world, "", fall_year + year);
  }
}

void History::setup_islands()
{
  std::vector<int> ids = world->get_island_ids();
  int max_id = 0;
  for (int i = 0; i < ids.size(); i++) {
    max_id = std::max(max_id, ids[i]);
  }
  islands.resize(max_id + 1);
  for (int k = 0; k < ids.size(); k++) {
    int id = ids[k];
    Hist_island &isl = islands[id];
    isl.id = id;
    isl.settlement = isl.last_settlement = isl.second = -1;
    std::vector<Point> pts = world->get_island_points(id);
    isl.size = pts.size();
    long sx = 0, sy = 0, danger = 0;
    int farmland = 0, town = 0;
    for (int i = 0; i < pts.size(); i++) {
      sx += pts[i].x;
      sy += pts[i].y;
      danger += world->get_danger(pts[i].x, pts[i].y);
      Worldmap_tile* t = world->get_tile(pts[i]);
      if (t->terrain) {
        std::string n = t->terrain->name;
        if (n == "field" || n == "forest" || n == "farm plot" || n == "beach" ||
            n == "meadow" || n == "wild orchard" || n == "pine woods" ||
            n == "deep forest" || n == "scrubland") {
          farmland++;
        } else if (t->has_flag(WTF_SHOP) || n == "house" || n == "road") {
          town++;
        }
      }
    }
    isl.danger = pts.empty() ? 0 : danger / (int)pts.size();
    isl.capacity = farmland * 14 + town * 8 + isl.size * 2;
// Center: the island tile closest to the centroid
    Point cen(pts.empty() ? 0 : sx / (int)pts.size(),
              pts.empty() ? 0 : sy / (int)pts.size());
    isl.center = cen;
    int best = 9999;
    for (int i = 0; i < pts.size(); i++) {
      int d = rl_dist(pts[i], cen);
      if (d < best) {
        best = d;
        isl.center = pts[i];
      }
    }
    if (id == world->get_mainland_id()) {
      isl.name = "the mainland";
    } else if (isl.size >= 6) {
      isl.name = island_name();
    } else {
      isl.name = "a nameless rock";
    }
  }
}

void History::the_fall()
{
  mainland_city = city_name();
  year = 0;
  log("The Fall. The dead rise across the mainland and " + mainland_city +
      " is overrun within a month.");
  log("Whoever can find a boat flees for the islands.");

// Nine to thirteen flotillas in a normal world.  At least one band of
// settlers, and two or three bands of deserters who keep their rifles and
// take to raiding (world_params.cpp has the other numbers).
  int most, fewest, gangs = world->params.gangs();
  world->params.flotillas(fewest, most);
  int count = rng(fewest, most);
  gangs = std::min(gangs, count - 1);
  for (int i = 0; i < count; i++) {
    Faction_type type;
    if (i == 0) {
      type = FACTION_SETTLERS;
    } else if (i <= gangs || (i == gangs + 1 && one_in(2))) {
      type = FACTION_BANDITS;
    } else {
      type = civil_type(true);         // every people of this world's gets a boat first
    }
    int fac = new_faction(type, -1, place_name());
    factions[fac].founded = fall_year;   // all set sail in the year of the Fall
  }
}

void History::arrivals()
{
  Point mainland_pt(-1, -1);
  if (world->get_mainland_id() >= 0 &&
      world->get_mainland_id() < islands.size()) {
    mainland_pt = islands[world->get_mainland_id()].center;
  }

// The first flotillas make landfall in the first two years
  if (year <= 2) {
    for (int f = 0; f < factions.size(); f++) {
      Hist_faction &fac = factions[f];
      bool landed = false;
      for (int s = 0; !landed && s < settlements.size(); s++) {
        landed = (settlements[s].faction == f);
      }
      if (fac.parent != -1 || landed || fac.ended != -1) {
        continue;
      }
      if (year < 2 && !one_in(2)) {
        continue;    // still at sea
      }
      int island;
// The first settlers find the home island; it stays the player's harbor
      if (f == 0 && islands[0].settlement == -1) {
        island = 0;
      } else {
        island = pick_island(f, Point(rng(20, WORLDMAP_SIZE - 21),
                                      rng(20, WORLDMAP_SIZE - 21)), 0, false);
      }
      if (island == -1) {
        continue;
      }
      ensure_leader(f);
      int pop = (fac.type == FACTION_BANDITS ? rng(70, 130) : rng(60, 220));
      int s = found_settlement(f, island, pop, fac.leader);
      Hist_settlement &set = settlements[s];
      std::stringstream ss;
      if (fac.type == FACTION_BANDITS) {
        ss << "Deserters with stolen rifles, led by " <<
              figures[fac.leader].full_name() << ", call themselves " <<
              fac.name << " and make a lair at " << set.name << " on " <<
              island_ref(island) << ".";
      } else {
        ss << figures[fac.leader].full_name() << " brings " << pop <<
              " survivors ashore on " << island_ref(island) <<
              " and founds " << set.name << ". They call themselves " <<
              fac.name << ".";
      }
      log(ss.str());
    }
  }

// Stragglers keep coming for a while
  if (year >= 2 && year <= 15 && one_in(4)) {
    std::vector<int> alive;
    for (int i = 0; i < settlements.size(); i++) {
      if (settlements[i].state == SETTLEMENT_ALIVE &&
          factions[settlements[i].faction].type != FACTION_BANDITS) {
        alive.push_back(i);
      }
    }
    if (!alive.empty()) {
      int s = alive[rng(0, alive.size() - 1)];
      int n = rng(10, 60);
      settlements[s].population += n;
      std::stringstream ss;
      ss << "A boat of " << n << " refugees from " << mainland_city <<
            " limps into " << settlements[s].name << ".";
      log(ss.str());
    }
  }

// There are always bandits.  When a gang dies, another rises; there are
// never fewer than two for long (in a normal world).
  if (bandit_gangs() < world->params.gangs() && year >= 4 && one_in(5)) {
    spawn_bandits();
  }

// Late in the first decade, a new group may form out at sea
  if (year >= 3 && year <= 35 &&
      one_in(std::max(1, (int)(6 / world->params.scale() + 0.5f)))) {
    Faction_type type = one_in(4) ? FACTION_BANDITS : civil_type();
    int f = new_faction(type, -1, place_name());
    int island = pick_island(f, mainland_pt, 0, true);
    if (island == -1) {
      factions[f].ended = fall_year + year;
    } else {
      int s = found_settlement(f, island, rng(30, 90), factions[f].leader);
      log(figures[factions[f].leader].full_name() +
          " leads a late flotilla to " + island_ref(island) + ", founding " +
          settlements[s].name + " as " + factions[f].name + ".");
    }
  }
}

bool History::bandits_alive()
{
  for (int f = 0; f < factions.size(); f++) {
    if (factions[f].type == FACTION_BANDITS && factions[f].ended == -1) {
      return true;
    }
  }
  return false;
}

// A new gang breaks off from some settlement and takes to the sea.
void History::spawn_bandits()
{
  std::vector<int> alive;
  for (int i = 0; i < settlements.size(); i++) {
    if (settlements[i].state == SETTLEMENT_ALIVE && !(live && kept(i))) {
      alive.push_back(i);
    }
  }
  if (!alive.empty()) {
    int from = alive[rng(0, alive.size() - 1)];
    int f = new_faction(FACTION_BANDITS, -1, place_name());
    int island = pick_island(f, islands[settlements[from].island].center,
                             50, true);
    if (island == -1) {
      factions[f].ended = fall_year + year;
    } else {
      int n = rng(40, 80);
      settlements[from].population = std::max(10,
                                       settlements[from].population - n);
      int s = found_settlement(f, island, n, factions[f].leader);
      const char* why[] = { "Exiles", "Deserters", "Smugglers",
                            "Mutineers", "Debtors" };
      log(std::string(PICK(why)) + " from " + settlements[from].name +
          " steal boats and rifles and follow " +
          figures[factions[f].leader].full_name() + " to " +
          island_ref(island) + ". They call themselves " +
          factions[f].name + ".");
      (void)s;
    }
  }
}

void History::tend_settlements()
{
  for (int s = 0; s < settlements.size(); s++) {
    if (settlements[s].state != SETTLEMENT_ALIVE ||
        settlements[s].founded == fall_year + year || skip_live()) {
      continue;
    }
    Hist_settlement &set = settlements[s];
    Hist_island &isl = islands[set.island];
    Hist_faction &fac = factions[set.faction];
    bool bandit = (fac.type == FACTION_BANDITS);
    int cap = bandit ? isl.capacity / 3 + 60 : isl.capacity;
    if (fac.type == FACTION_SETTLERS) {
      cap = cap * 5 / 4;
    }

// Growth, or famine
    if (set.population > cap) {
      int lost = (set.population - cap) / 3 + 1;
      set.population -= lost;
      if (!set.starving) {
        std::stringstream ss;
        ss << "Famine on " << island_ref(set.island) << ": " << set.name <<
              " cannot feed its " << set.population + lost << " people.";
        log(ss.str());
      }
      set.starving = true;
    } else {
      float rate = (bandit ? 0.015f : 0.045f) *
                   (1.0f - (float)set.population / cap);
      set.population += (int)(set.population * rate) + rng(-2, 3);
      set.starving = false;
    }
    if ((set.island == 0 || kept(s)) && set.population < 25) {
      set.population = 25;    // the home harbor always hangs on
    }
    if (set.population < 8) {
      settlement_falls(s, SETTLEMENT_ABANDONED, "The last families leave " +
                       set.name + " on " + island_ref(set.island) +
                       "; it stands empty.");
      continue;
    }

// Small things
    if (year == 1 + (set.founded - fall_year) && !bandit && one_in(3)) {
      log("The first child is born in " + set.name + ".");
    }
    if (rng(1, 1000) <= 6 && set.population > 60) {
      int lost = set.population * rng(5, 12) / 100;
      set.population -= lost;
      std::stringstream ss;
      ss << "A storm wrecks the fishing boats of " << set.name << "; " <<
            lost << " drown.";
      log(ss.str());
    }
    if (rng(1, 1000) <= 4 && !bandit && set.population > 150) {
      const char* works[] = { "relights the old lighthouse",
                              "digs a deep well", "builds a schoolhouse",
                              "rigs a windmill", "opens a market",
                              "salvages a ferry and makes it a hall",
                              "starts a radio station" };
      log(set.name + " " + PICK(works) + ".");
    }

// Walls
    if (set.defense < 70 && set.population >= 120 &&
        rng(1, 100) <= 4 + isl.danger / 10) {
      set.defense += rng(8, 15);
      if (set.defense > 70) set.defense = 70;
      if (one_in(2) || set.defense <= 25) {
        const char* works[] = { "a palisade", "a seawall", "watchtowers",
                                "a ring of barbed wire", "gun platforms" };
        log(set.name + " raises " + PICK(works) + " against the dead.");
      }
    }

// The dead.  The home island's settlement never falls to them.
    if (set.island != 0 && !kept(s)) {
      float d = isl.danger / 100.0f;
      float p = 0.0015f + 0.05f * d * d * (1.0f - set.defense / 100.0f);
      if (set.population < 100) {
        p *= 1.5f;
      }
      if (rng(1, 100000) <= (int)(p * 100000)) {
        int survivors = set.population * rng(0, 30) / 100;
        std::string how;
        switch (rng(1, 4)) {
          case 1:  how = "A horde crosses the shallows at low tide"; break;
          case 2:  how = "Someone hid a bite"; break;
          case 3:  how = "The dead wash ashore after a storm"; break;
          default: how = "The walls fail in the night"; break;
        }
        int home = set.faction;
        std::stringstream ss;
        ss << how << ": " << set.name << " on " << island_ref(set.island) <<
              " is overrun.";
        if (survivors > 0) {
          ss << " " << survivors << " escape by boat.";
        } else {
          ss << " No one escapes.";
        }
        int old_island = set.island;
        settlement_falls(s, SETTLEMENT_OVERRUN, ss.str());
        if (one_in(3) && factions[home].leader != -1) {
          int f = factions[home].leader;
          std::vector<int> others = faction_settlements(home);
          if (others.empty()) {
            kill_figure(f, "died when " + settlements[s].name + " fell");
          }
        }
// Survivors go to the nearest settlement of their own faction
        if (survivors > 0) {
          int best = -1, best_d = 9999;
          std::vector<int> own = faction_settlements(home);
          for (int i = 0; i < own.size(); i++) {
            int d = island_distance(old_island, settlements[own[i]].island);
            if (d < best_d) {
              best_d = d;
              best = own[i];
            }
          }
          if (best != -1) {
            settlements[best].population += survivors;
          } else if (survivors >= 15) {
            int island = pick_island(home, isl.center, 40, true);
            if (island != -1) {
              int ns = found_settlement(home, island, survivors, -1);
              log("The survivors of " + settlements[s].name +
                  " start again at " + settlements[ns].name + " on " +
                  island_ref(island) + ".");
            }
          }
        }
      }
    }
  }
}

void History::faction_affairs()
{
  int nfac = factions.size();
  for (int f = 0; f < nfac; f++) {
    if (factions[f].ended != -1) {
      continue;
    }
    std::vector<int> own = faction_settlements(f);
    if (own.empty() || skip_live()) {
      continue;
    }
    Faction_type type = factions[f].type;

// Leaders age and die
    int ldr = factions[f].leader;
    if (ldr != -1) {
      int age = fall_year + year - figures[ldr].born;
      int p = 2 + (age > 60 ? (age - 60) : 0);
      if (rng(1, 100) <= p) {
        std::string fate = (age > 65 && one_in(2)) ? "of old age" :
                           PICK(ILLNESS);
        std::stringstream ss;
        ss << figures[ldr].full_name() << " of " << factions[f].name <<
              " dies of " << fate << " at " << age << ".";
        if (fate == "of old age") {
          ss.str("");
          ss << figures[ldr].full_name() << " of " << factions[f].name <<
                " dies of old age at " << age << ".";
        }
        log(ss.str());
        kill_figure(ldr, fate == "of old age" ? "died of old age" :
                                                 "died of " + fate);
      }
    }
    ensure_leader(f);

// Sea nomads never stay long: now and then a camp pulls up stakes and sails
// for another island, leaving the old one empty
    if (type == FACTION_NOMADS && year >= 4) {
      for (int k = 0; k < own.size(); k++) {
        if (settlements[own[k]].state != SETTLEMENT_ALIVE || !one_in(9) ||
            kept(own[k])) continue;
        Point at = islands[settlements[own[k]].island].center;
        int island = pick_island(f, at, 50, true);   // they keep to their own stretch of sea
        if (island == -1) continue;
        int pop = settlements[own[k]].population;
        std::string from = settlements[own[k]].name;
        int ns = found_settlement(f, island, pop, -1);
        settlement_falls(own[k], SETTLEMENT_ABANDONED, factions[f].name +
                         " pull up stakes at " + from + " and sail for " +
                         island_ref(island) + ", where they make camp at " +
                         settlements[ns].name + ".");
        settlements[ns].population = pop;
      }
    }

// Colonies
    for (int k = 0; k < own.size(); k++) {
      Hist_settlement &set = settlements[own[k]];
      int cap = islands[set.island].capacity;
      bool bandit = (type == FACTION_BANDITS);
      int need = bandit ? 100 : 150;
      if (set.population >= need &&
          (bandit || set.population * 10 >= cap * 4 ||
           set.population >= 400) && one_in(bandit ? 3 : 4)) {
        int island = pick_island(f, islands[set.island].center,
                                 bandit ? 70 : 30, true);
        if (island == -1) {
          continue;
        }
        int moving = std::max(25, set.population / 5);
        set.population -= moving;
        int old = islands[island].last_settlement;   // ruins, if any
        std::string from = set.name;
        int ns = found_settlement(f, island, moving, -1);
        std::stringstream ss;
        if (old != -1) {
          ss << moving << " settlers from " << from << " return to " <<
                island_ref(island) << ", building " << settlements[ns].name <<
                " on the ruins of " << settlements[old].name << ".";
        } else if (bandit) {
          ss << factions[f].name << " open a new lair at " <<
                settlements[ns].name << " on " << island_ref(island) << ".";
        } else {
          ss << moving << " settlers from " << from << " found " <<
                settlements[ns].name << " on " << island_ref(island) << ".";
        }
        log(ss.str());
      }
    }

// Expeditions into the dead city
    if (type != FACTION_BANDITS && faction_population(f) >= 300 &&
        rng(1, 100) <= 3) {
      int leader = new_figure(f, rng(22, 45));
      figures[leader].title = "Captain";
      std::string who = figures[leader].full_name();
      int roll = rng(1, 100);
      if (roll <= 50) {
        log(who + " of " + factions[f].name + " leads an expedition into " +
            mainland_city + ". None of them come back.");
        kill_figure(leader, "lost in " + mainland_city);
      } else if (roll <= 85) {
        factions[f].wealth += rng(15, 40);
        log(who + " of " + factions[f].name + " returns from " +
            mainland_city + " with fuel, medicine and guns.");
      } else {
        int s = own[rng(0, own.size() - 1)];
        log(who + " of " + factions[f].name + " returns from " +
            mainland_city + " with something worse than salvage.");
        kill_figure(leader, "turned, after an expedition to " +
                    mainland_city);
        if (settlements[s].island != 0 && !kept(s)) {
          settlement_falls(s, SETTLEMENT_OVERRUN, "The sickness spreads, and " +
                           settlements[s].name + " on " +
                           island_ref(settlements[s].island) +
                           " is overrun from within.");
        } else {
          settlements[s].population = settlements[s].population * 2 / 3;
          log("A third of " + settlements[s].name +
              " die before the outbreak is burned out.");
        }
      }
    }

// Schisms
    own = faction_settlements(f);
    if (own.size() >= 3 && type != FACTION_BANDITS && rng(1, 100) <= 4) {
      int capital = own[0];
      int farthest = -1, far_dist = -1;
      for (int k = 1; k < own.size(); k++) {
        int d = island_distance(settlements[capital].island,
                                settlements[own[k]].island);
        if (d > far_dist) {
          far_dist = d;
          farthest = own[k];
        }
      }
// Snakeskin: only a far shore breaks away, and it takes what lies nearer to it
// than to the capital, so both keep waters of their own
      if (farthest != -1 && far_dist >= 24 && settlements[farthest].island != 0 &&
          !kept(farthest)) {
        Faction_type nt = type;
        if (one_in(4)) {
          nt = civil_type();
        }
        int nf = new_faction(nt, f, settlements[farthest].name);
        std::string leaver = settlements[farthest].name;
        settlements[farthest].faction = nf;
        touched.insert(farthest);
        for (int k = 1; k < own.size(); k++) {
          if (own[k] != farthest && settlements[own[k]].island != 0 && !kept(own[k]) &&
              island_distance(settlements[own[k]].island, settlements[farthest].island) <
              island_distance(settlements[own[k]].island, settlements[capital].island)) {
            settlements[own[k]].faction = nf;
            touched.insert(own[k]);
          }
        }
        factions[nf].relations[f] = factions[f].relations[nf] = -40;
        log(leaver + " breaks away from " + factions[f].name + " under " +
            figures[factions[nf].leader].full_name() + ", proclaiming " +
            factions[nf].name + ".");
      }
    }

// Hard times breed pirates
    if (type == FACTION_MILITARY && year >= 10 && rng(1, 1000) <= 8 &&
        faction_population(f) < 200 &&
        !(keep >= 0 && keep < settlements.size() && settlements[keep].faction == f)) {
      for (int k = 0; k < own.size(); k++) touched.insert(own[k]);
      std::string old = factions[f].name;
      factions[f].type = FACTION_BANDITS;
      pick_colors(f);
      for (int o = 0; o < factions.size(); o++) {
        if (o != f) {
          factions[f].relations[o] = factions[o].relations[f] = -100;
          factions[f].allied[o] = factions[o].allied[f] = false;
        }
      }
      log("Starving and desperate, " + old + " turn to piracy.");
    }
  }
}

void History::diplomacy()
{
  int n = factions.size();
  for (int a = 0; a < n; a++) {
    if (factions[a].ended != -1 || faction_settlements(a).empty()) {
      continue;
    }
    for (int b = a + 1; b < n; b++) {
      if (factions[b].ended != -1 || faction_settlements(b).empty() || skip_live()) {
        continue;
      }
      Hist_faction &A = factions[a], &B = factions[b];
      bool bandits = (A.type == FACTION_BANDITS || B.type == FACTION_BANDITS);
      if (bandits) {
        A.relations[b] = B.relations[a] = -100;
        if (A.war_since[b] == -1) {
          A.war_since[b] = B.war_since[a] = fall_year + year;
        }
        continue;
      }
// Neighbours rub each other the wrong way
      int rel = A.relations[b] + rng(-5, 5);
      std::vector<int> sa = faction_settlements(a),
                       sb = faction_settlements(b);
      bool close = false;
      for (int i = 0; !close && i < sa.size(); i++) {
        for (int j = 0; !close && j < sb.size(); j++) {
          if (island_distance(settlements[sa[i]].island,
                              settlements[sb[j]].island) <= 18) {
            close = true;
          }
        }
      }
      if (close) {
        rel -= 3;
      }
      if (A.type == B.type) {
        rel += 1;
      }
      rel = clamp_int(rel, -100, 100);
      A.relations[b] = B.relations[a] = rel;

      if (A.war_since[b] == -1) {
        if (rel <= -35 && one_in(3)) {
          A.war_since[b] = B.war_since[a] = fall_year + year;
          A.allied[b] = B.allied[a] = false;
          log("War breaks out between " + A.name + " and " + B.name + ".");
        } else if (rel >= 60 && !A.allied[b]) {
          A.allied[b] = B.allied[a] = true;
          log(A.name + " and " + B.name + " swear an alliance.");
        } else if (rel < 30 && A.allied[b]) {
          A.allied[b] = B.allied[a] = false;
          log("The alliance between " + A.name + " and " + B.name +
              " quietly ends.");
        }
      } else {
        int length = fall_year + year - A.war_since[b];
        if (length >= 3 && rng(1, 100) <= 10 + length * 2) {
          A.war_since[b] = B.war_since[a] = -1;
          A.relations[b] = B.relations[a] = -10;
          std::vector<int> towns = faction_settlements(rng(0, 1) ? a : b);
          std::string where = towns.empty() ? "at sea" :
                              "at " + settlements[towns[0]].name;
          log(A.name + " and " + B.name + " make peace " + where + ".");
        }
      }
    }
  }

// Raids
  for (int a = 0; a < n; a++) {
    if (factions[a].ended != -1 || faction_settlements(a).empty()) {
      continue;
    }
    bool bandit = (factions[a].type == FACTION_BANDITS);
    std::vector<int> enemies;
    for (int b = 0; b < n; b++) {
      if (b != a && factions[a].war_since[b] != -1 &&
          factions[b].ended == -1 && !faction_settlements(b).empty()) {
        enemies.push_back(b);
      }
    }
    if (enemies.empty() || skip_live()) {
      continue;
    }
    if (rng(1, 100) <= (bandit ? 55 : 35)) {
      raid(a, enemies[rng(0, enemies.size() - 1)]);
    }
  }
}

void History::raid(int a, int b)
{
  std::vector<int> mine = faction_settlements(a),
                   theirs = faction_settlements(b);
  if (mine.empty() || theirs.empty()) {
    return;
  }
// Strike the enemy settlement closest to any of ours
  int target = -1, base = -1, best = 9999;
  for (int i = 0; i < mine.size(); i++) {
    for (int j = 0; j < theirs.size(); j++) {
      int d = island_distance(settlements[mine[i]].island,
                              settlements[theirs[j]].island);
      if (d < best) {
        best = d;
        base = mine[i];
        target = theirs[j];
      }
    }
  }
  if (best > 60) {
    return;    // too far to sail to
  }
  Hist_faction &A = factions[a], &B = factions[b];
  Hist_settlement &T = settlements[target];
// Bandit lairs are hidden; most hunts find nothing
  if (B.type == FACTION_BANDITS && A.type != FACTION_BANDITS && rng(1, 100) <= 60) {
    return;
  }
  float mil;
  switch (A.type) {
    case FACTION_MILITARY: mil = 1.6f; break;
    case FACTION_BANDITS:  mil = 2.2f; break;
    case FACTION_FAITH:    mil = 1.1f; break;
    case FACTION_TRADERS:  mil = 0.9f; break;
    default:               mil = 0.8f; break;
  }
  float attack = faction_population(a) * 0.25f * mil * rng(60, 140) / 100.0f +
                 A.wealth / 2;
  float defend = T.population * (1.0f + T.defense / 40.0f) * 0.5f;
  if (B.type == FACTION_MILITARY) {
    defend *= 1.3f;
  }
  std::string verb = (A.type == FACTION_BANDITS ? "raid" : "attack");
  std::stringstream ss;

  if (attack > defend * 1.6f && T.island != 0 && !kept(target) && one_in(2)) {
    if (A.type == FACTION_BANDITS || one_in(3)) {
      int dead = T.population;
      settlement_falls(target, SETTLEMENT_RAZED, "");
      events.pop_back();
      ss << A.name << " " << verb << " " << T.name << " on " <<
            island_ref(T.island) << " and burn it to the waterline. " <<
            dead << " are killed or carried off.";
      log(ss.str());
      A.wealth += 20;
      if (A.type == FACTION_BANDITS) {
        settlements[base].population += dead / 10;
      }
    } else {
      T.faction = a;
      touched.insert(target);
      T.population = T.population * 3 / 4;
      ss << A.name << " storm " << T.name << " on " << island_ref(T.island) <<
            "; it now flies their flag.";
      log(ss.str());
    }
    if (B.leader != -1 && one_in(4)) {
      int l = B.leader;
      log(figures[l].full_name() + " of " + B.name + " is killed defending " +
          T.name + ".");
      kill_figure(l, "killed defending " + T.name);
    }
  } else if (attack > defend) {
    int lost = T.population * rng(8, 22) / 100;
    T.population -= lost;
    A.wealth += 8;
    B.wealth = std::max(0, B.wealth - 8);
    if (A.type == FACTION_BANDITS) {
      settlements[base].population += lost / 5;
    }
    if (one_in(3)) {   // don't log every successful raid
      ss << A.name << " " << verb << " " << T.name << ", taking food and " <<
            "fuel; " << lost << " defenders die.";
      log(ss.str());
    }
  } else {
    int lost = settlements[base].population * rng(5, 20) / 100;
    settlements[base].population -= lost;
    if (one_in(2)) {
      ss << "The defenders of " << T.name << " drive off " << A.name << ".";
      log(ss.str());
    }
    if (A.leader != -1 && one_in(8)) {
      int l = A.leader;
      log(figures[l].full_name() + " of " + A.name + " dies in the failed " +
          verb + " on " + T.name + ".");
      kill_figure(l, "killed attacking " + T.name);
    }
  }
}

// Snakeskin: everyone ages, not only sitting leaders (faction_affairs gives
// those their own announced death). Captains, deposed leaders and leaders of
// landless factions used to live for centuries.
void History::age_figures()
{
  int now = fall_year + year;
  for (int i = 0; i < figures.size(); i++) {
    Hist_figure &f = figures[i];
    if (f.died != -1 || skip_live()) continue;
    int fac = f.faction;
    bool sitting = fac >= 0 && fac < factions.size() && factions[fac].leader == i &&
                   factions[fac].ended == -1 && !faction_settlements(fac).empty();
    if (sitting) continue;
    int age = now - f.born;
    int permille = 10;
    if (age > 45) permille += (age - 45) * (age - 45) * 10 / 4;
    if (age >= 95 || rng(1, 1000) <= permille) {
      kill_figure(i, age >= 60 ? "died of old age" : std::string("died of ") + PICK(ILLNESS));
      if (fac >= 0 && fac < factions.size() && factions[fac].leader == -1) {
        ensure_leader(fac);       // a flotilla still at sea needs someone at its head
      }
    }
  }
}

void History::settle_ages()
{
  int now = fall_year + year;
  for (int i = 0; i < figures.size(); i++) {
    Hist_figure &f = figures[i];
    if (f.died != -1 || now - f.born <= 100) continue;
    f.died = f.born + 62 + (i * 7919) % 30;
    f.fate = "died of old age";
    int fac = f.faction;
    if (fac >= 0 && fac < factions.size() && factions[fac].leader == i) {
      factions[fac].leader = -1;
      if (factions[fac].ended == -1) {
        int nf = new_figure(fac, rng(28, 55));
        factions[fac].leader = nf;
      }
    }
  }
}

void History::bury_dead_factions()
{
  for (int f = 0; f < factions.size(); f++) {
    if (factions[f].ended != -1 || factions[f].founded == fall_year + year) {
      continue;
    }
    if (faction_settlements(f).empty() && (year > 2 || factions[f].parent != -1)) {
      factions[f].ended = fall_year + year;
      if (factions[f].leader != -1) {
        kill_figure(factions[f].leader, "vanished with " + factions[f].name);
      }
      log(factions[f].name + " are no more.");
      for (int o = 0; o < factions.size(); o++) {
        if (o != f && o < factions[f].war_since.size()) {
          factions[f].war_since[o] = -1;
          factions[o].war_since[f] = -1;
        }
      }
    }
  }
}

void History::finish()
{
// Enough lairs that every part of the sea has its raiders: one per dozen
// islands worth settling, 4 to 8 in a normal world
  int worth = 0;
  for (int i = 0; i < islands.size(); i++) {
    if (islands[i].size >= 6 && i != world->get_mainland_id()) worth++;
  }
  float share = world->params.bandit_share(),
        area = world->params.scale() * world->params.scale();
  int want = std::max(std::max(1, (int)(4 * share * std::min(1.0f, area))),
                      std::min((int)(8 * share * area), (int)(worth * share / 12)));
  for (int tries = 0; tries < std::max(12, want * 2) && bandit_lairs() < want; tries++) {
    if (bandit_gangs() < world->params.gangs() + 1 || one_in(2)) {
      spawn_bandits();
    } else {                       // an existing gang opens another lair
      std::vector<int> lairs;
      for (int s = 0; s < settlements.size(); s++) {
        if (settlements[s].state == SETTLEMENT_ALIVE &&
            factions[settlements[s].faction].type == FACTION_BANDITS) {
          lairs.push_back(s);
        }
      }
      if (lairs.empty()) continue;
      Hist_settlement &from = settlements[lairs[rng(0, lairs.size() - 1)]];
      int f = from.faction;
      int island = pick_island(f, islands[from.island].center, 0, true);
      if (island == -1) continue;
      int ns = found_settlement(f, island, rng(35, 70), -1);
      log(factions[f].name + " open a new lair at " + settlements[ns].name +
          " on " + island_ref(island) + ".");
    }
  }
// Snakeskin: and never so few harbors that there's nobody to trade with: the
// peoples left settle more of their own waters, or late boats find empty sea
  int civil = std::max(3, std::min((int)(13 * area), worth / 5));
  std::set<int> tried;
  for (int tries = 0; tries < civil * 3; tries++) {
    std::vector<int> towns;
    for (int s = 0; s < settlements.size(); s++) {
      if (settlements[s].state == SETTLEMENT_ALIVE &&
          factions[settlements[s].faction].type != FACTION_BANDITS) towns.push_back(s);
    }
// Everyone this world is meant to have holds at least one harbor, if there's room
    int people = -1;
    for (int i = 0; i < NUM_PEOPLES && people < 0; i++) {
      if (!(world->params.mix & (1 << PEOPLES[i].type)) || tried.count(PEOPLES[i].type)) continue;
      bool here = false;
      for (int s = 0; s < towns.size() && !here; s++) {
        here = factions[settlements[towns[s]].faction].type == PEOPLES[i].type;
      }
      if (!here) people = PEOPLES[i].type;
    }
    if ((int)towns.size() >= civil && people < 0) break;
    if (people >= 0) tried.insert(people);
    int from = (people >= 0 || towns.empty() || one_in(3)) ? -1 : towns[rng(0, towns.size() - 1)];
    if (from >= 0) {
      int f = settlements[from].faction;
      int island = pick_island(f, islands[settlements[from].island].center, 30, true);
      if (island == -1) continue;
      int ns = found_settlement(f, island, rng(50, 130), -1);
      log("Families from " + settlements[from].name + " found " + settlements[ns].name +
          " on " + island_ref(island) + ".");
    } else {
      int f = new_faction(people >= 0 ? Faction_type(people) : civil_type(), -1, place_name());
      int island = pick_island(f, Point(WORLDMAP_SIZE / 2, WORLDMAP_SIZE / 2), 0, true);
      if (island == -1) {
        factions[f].ended = fall_year + year;
        continue;
      }
      int ns = found_settlement(f, island, rng(80, 180), factions[f].leader);
      log(figures[factions[f].leader].full_name() + " leads a late flotilla to " +
          island_ref(island) + ", founding " + settlements[ns].name + " as " +
          factions[f].name + ".");
    }
  }
  rebuild_markers();
}

int History::bandit_gangs()
{
  int n = 0;
  for (int f = 0; f < factions.size(); f++) {
    if (factions[f].type == FACTION_BANDITS && factions[f].ended == -1) n++;
  }
  return n;
}

int History::bandit_lairs()
{
  int n = 0;
  for (int s = 0; s < settlements.size(); s++) {
    if (settlements[s].state == SETTLEMENT_ALIVE &&
        factions[settlements[s].faction].type == FACTION_BANDITS) n++;
  }
  return n;
}

void History::rebuild_markers()
{
  marker.clear();
  for (int s = 0; s < settlements.size(); s++) {
    Point p = settlements[s].pos;
    int key = p.x * WORLDMAP_SIZE + p.y;
// A living settlement takes precedence over older ruins on the same tile
    if (marker.count(key) == 0 || settlements[s].state == SETTLEMENT_ALIVE) {
      marker[key] = s;
    }
  }
}

Island_state History::island_state(int island_id)
{
  if (world && island_id == world->get_mainland_id()) {
    return ISLAND_MAINLAND;
  }
  Hist_island* isl = get_island(island_id);
  if (!isl) {
    return ISLAND_WILD;
  }
  if (isl->settlement != -1) {
    return (factions[settlements[isl->settlement].faction].type ==
            FACTION_BANDITS ? ISLAND_LAIR : ISLAND_SETTLED);
  }
  if (isl->last_settlement != -1) {
    return ISLAND_RUINS;
  }
  return ISLAND_WILD;
}

bool History::marker_at(int x, int y, glyph &sym)
{
  std::map<int, int>::iterator it = marker.find(x * WORLDMAP_SIZE + y);
  if (it == marker.end()) {
    return false;
  }
  Hist_settlement &s = settlements[it->second];
  if (s.state == SETTLEMENT_ALIVE) {
    sym = glyph('*', factions[s.faction].color, c_black);
  } else {
    sym = glyph('*', c_dkgray, c_black);
  }
  return true;
}

// ---------------------------------------------------------------------------
// Output

std::string History::random_person_name(bool male)
{
  return random_first_name(male) + " " + PICK(SURNAMES);
}

std::string History::random_first_name(bool male)
{
  return male ? PICK(MALE_NAMES) : PICK(FEMALE_NAMES);
}

int History::colonize(int faction, int island, int population, std::string text)
{
  year = present_year - fall_year;
  int s = found_settlement(faction, island, population, -1);
  log(text);
  return s;
}

void History::fall(int s, Settlement_state how, std::string text)
{
  year = present_year - fall_year;
  settlement_falls(s, how, text);
}

void History::change_hands(int s, int faction, std::string text)
{
  year = present_year - fall_year;
  if (s < 0 || s >= settlements.size()) return;
  settlements[s].faction = faction;
  log(text);
}

std::string History::chronicle()
{
  std::stringstream ss;
  ss << "THE CHRONICLE OF THE ISLANDS\n";
  ss << "The Fall of " << mainland_city << " (" << fall_year << ") to the " <<
        "present day (" << present_year << ")\n\n";

  int last_year = -9999;
  for (int i = 0; i < events.size(); i++) {
    if (events[i].text.empty()) {
      continue;
    }
    if (events[i].year != last_year) {
      ss << "\n" << events[i].year << " (year " <<
            events[i].year - fall_year << ")\n";
      last_year = events[i].year;
    }
    ss << "  " << events[i].text << "\n";
  }

  ss << "\n\nFACTIONS\n";
  for (int f = 0; f < factions.size(); f++) {
    Hist_faction &fac = factions[f];
    ss << "\n" << fac.name << " (" << faction_type_name(fac.type) << ")\n";
    ss << "  founded " << fac.founded;
    if (fac.parent != -1) {
      ss << ", splitting from " << factions[fac.parent].name;
    }
    if (fac.ended != -1) {
      ss << "; destroyed " << fac.ended << "\n";
      continue;
    }
    ss << "\n  leader: " << (fac.leader != -1 ?
                               figures[fac.leader].full_name() : "none") <<
          "\n  people: " << faction_population(f) << ", wealth " <<
          fac.wealth << "\n  holds: ";
    std::vector<int> own = faction_settlements(f);
    for (int k = 0; k < own.size(); k++) {
      ss << (k ? ", " : "") << settlements[own[k]].name << " (" <<
            island_ref(settlements[own[k]].island) << ", " <<
            settlements[own[k]].population << ")";
    }
    ss << "\n  at war with: ";
    bool any = false;
    for (int o = 0; o < factions.size(); o++) {
      if (o != f && fac.war_since[o] != -1 && factions[o].ended == -1) {
        ss << (any ? ", " : "") << factions[o].name;
        any = true;
      }
    }
    ss << (any ? "" : "no one") << "\n  allies: ";
    any = false;
    for (int o = 0; o < factions.size(); o++) {
      if (o != f && fac.allied[o] && factions[o].ended == -1) {
        ss << (any ? ", " : "") << factions[o].name;
        any = true;
      }
    }
    ss << (any ? "" : "none") << "\n";
  }

  ss << "\n\nISLANDS (named, by size)\n";
  const char* state_names[] = { "wild", "settled", "bandit lair", "ruins",
                                "mainland" };
  for (int i = 0; i < islands.size(); i++) {
    if (islands[i].size < 6) {
      continue;
    }
    ss << "  " << islands[i].name << " [" << i << "] size " <<
          islands[i].size << ", danger " << islands[i].danger << ": " <<
          state_names[island_state(i)];
    if (islands[i].settlement != -1) {
      Hist_settlement &s = settlements[islands[i].settlement];
      ss << " - " << s.name << " of " << factions[s.faction].name << " (" <<
            s.population << ")";
    } else if (islands[i].last_settlement != -1) {
      Hist_settlement &s = settlements[islands[i].last_settlement];
      const char* how[] = { "", "overrun", "razed", "abandoned" };
      ss << " - " << s.name << ", " << how[s.state] << " in " << s.ended;
    }
    ss << "\n";
  }
  return ss.str();
}

// ---------------------------------------------------------------------------
// Save/load.  Strings go through save_str/load_str (savegame.cpp), which turn
// spaces into '|' so every value is a single token.

std::string save_str(const std::string &s);
std::string load_str(std::istream &in);

void History::save_data(std::ostream& out)
{
  out << "HISTORY 2\n";
  out << fall_year << " " << present_year << " " << year << " " <<
         save_str(mainland_city) << "\n";
  out << islands.size() << "\n";
  for (int i = 0; i < islands.size(); i++) {
    Hist_island &isl = islands[i];
    out << isl.id << " " << save_str(isl.name) << " " << isl.size << " " <<
           isl.center.x << " " << isl.center.y << " " << isl.danger << " " <<
           isl.capacity << " " << isl.settlement << " " <<
           isl.last_settlement << "\n";
  }
  out << figures.size() << "\n";
  for (int i = 0; i < figures.size(); i++) {
    Hist_figure &f = figures[i];
    out << f.id << " " << save_str(f.name) << " " << save_str(f.title) <<
           " " << f.faction << " " << f.born << " " << f.died << " " <<
           save_str(f.fate) << "\n";
  }
  out << factions.size() << "\n";
  for (int i = 0; i < factions.size(); i++) {
    Hist_faction &f = factions[i];
    out << f.id << " " << save_str(f.name) << " " << int(f.type) << " " <<
           int(f.color) << " " << f.founded << " " << f.ended << " " <<
           f.leader << " " << f.parent << " " << f.wealth << " " <<
           f.relations.size();
    out << " " << f.rgb;      // HISTORY 2
    for (int k = 0; k < f.relations.size(); k++) {
      out << " " << f.relations[k] << " " << f.war_since[k] << " " <<
             (f.allied[k] ? 1 : 0);
    }
    out << "\n";
  }
  out << settlements.size() << "\n";
  for (int i = 0; i < settlements.size(); i++) {
    Hist_settlement &s = settlements[i];
    out << s.id << " " << save_str(s.name) << " " << s.island << " " <<
           s.pos.x << " " << s.pos.y << " " << s.faction << " " << s.founded <<
           " " << s.population << " " << s.defense << " " << int(s.state) <<
           " " << s.ended << " " << (s.starving ? 1 : 0) << "\n";
  }
  out << events.size() << "\n";
  for (int i = 0; i < events.size(); i++) {
    out << events[i].year << " " << save_str(events[i].text) << "\n";
  }
}

bool History::load_data(std::istream& in, Worldmap* w)
{
  clear();
  world = w;
  std::string tag;
  int version, n;
  in >> tag >> version;
  if (tag != "HISTORY") {
    return false;
  }
  in >> fall_year >> present_year >> year;
  mainland_city = load_str(in);
  in >> n;
  islands.resize(n);
  for (int i = 0; i < n; i++) {
    Hist_island &isl = islands[i];
    in >> isl.id;
    isl.name = load_str(in);
    in >> isl.size >> isl.center.x >> isl.center.y >> isl.danger >>
          isl.capacity >> isl.settlement >> isl.last_settlement;
  }
  in >> n;
  figures.resize(n);
  for (int i = 0; i < n; i++) {
    Hist_figure &f = figures[i];
    in >> f.id;
    f.name = load_str(in);
    f.title = load_str(in);
    in >> f.faction >> f.born >> f.died;
    f.fate = load_str(in);
  }
  in >> n;
  factions.resize(n);
  for (int i = 0; i < n; i++) {
    Hist_faction &f = factions[i];
    int type, color, rels;
    in >> f.id;
    f.name = one_the(load_str(in));
    in >> type >> color >> f.founded >> f.ended >> f.leader >> f.parent >>
          f.wealth >> rels;
    f.type = Faction_type(type);
    f.color = nc_color(color);
    f.rgb = term_rgb(f.color);     // older saves: the colour they had
    if (version >= 2) in >> f.rgb;
    f.relations.resize(rels);
    f.war_since.resize(rels);
    f.allied.resize(rels);
    for (int k = 0; k < rels; k++) {
      int al;
      in >> f.relations[k] >> f.war_since[k] >> al;
      f.allied[k] = (al != 0);
    }
  }
  in >> n;
  settlements.resize(n);
  for (int i = 0; i < n; i++) {
    Hist_settlement &s = settlements[i];
    int state, starving;
    in >> s.id;
    s.name = load_str(in);
    in >> s.island >> s.pos.x >> s.pos.y >> s.faction >> s.founded >>
          s.population >> s.defense >> state >> s.ended >> starving;
    s.state = Settlement_state(state);
    s.starving = (starving != 0);
  }
  in >> n;
  events.resize(n);
  for (int i = 0; i < n; i++) {
    in >> events[i].year;
    events[i].text = one_the(load_str(in));
  }
  if (!in.fail()) settle_ages();
  link_islands();
  rebuild_markers();
  return !in.fail();
}

int History::island_threat(int island_id)
{
  Hist_island* isl = get_island(island_id);
  if (!isl) {
    return 1;
  }
  unsigned int h = 2166136261u;
  for (int i = 0; i < isl->name.size(); i++) {
    h = (h ^ (unsigned char)isl->name[i]) * 16777619u;
  }
  int roll = (int)(h % 100) + isl->danger / 2;
  if (isl->settlement != -1 && isl->settlement < settlements.size()) {
    int t = factions[settlements[isl->settlement].faction].type;
    if (t == FACTION_FAITH) roll -= 25;          // they burn their dead
    if (t == FACTION_MILITARY) roll -= 15;       // and soldiers patrol
  }
  int t = roll < 45 ? 0 : roll < 90 ? 1 : 2;
  if (cleansed.count(island_id)) return 0;
  return std::max(0, t - threat_relief);
}

// The nearest living settlement on an island to p (a big island can have two)
int History::settlement_near(int island_id, Point p)
{
  Hist_island* isl = get_island(island_id);
  if (!isl) return -1;
  int a = isl->settlement, b = isl->second;
  if (a == -1) return b;
  if (b == -1) return a;
  return rl_dist(p, settlements[a].pos) <= rl_dist(p, settlements[b].pos) ? a : b;
}

// A ruin that's been built over: a living settlement within 3 tiles of it
bool History::resettled(int s)
{
  if (s < 0 || s >= settlements.size()) return false;
  for (int o = 0; o < settlements.size(); o++) {
    if (o != s && settlements[o].state == SETTLEMENT_ALIVE &&
        rl_dist(settlements[o].pos, settlements[s].pos) <= 3) {
      return true;
    }
  }
  return false;
}

void History::link_islands()
{
  for (int i = 0; i < islands.size(); i++) islands[i].second = -1;
  for (int s = 0; s < settlements.size(); s++) {
    Hist_settlement &set = settlements[s];
    if (set.state != SETTLEMENT_ALIVE || set.island < 0 ||
        set.island >= islands.size()) continue;
    Hist_island &isl = islands[set.island];
    if (isl.settlement == -1) isl.settlement = s;
    else if (isl.settlement != s && isl.second == -1) isl.second = s;
  }
}
