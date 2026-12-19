// Snakeskin: weather, air temperature, and how warm (or wet) you are.
//
// The weather is rolled every few hours from the season and the local climate
// (deserts rarely see rain); it turns to snow when the air is near freezing.
// Sea storms and fog banks (sea.cpp) override it while they last.
//
// The air: the place's mean temperature (latitude and height, from worldgen)
// plus the season, the hour, and the weather.  Each body part feels that,
// warmed by the clothes over it, chilled by being wet (rain, spray, wading;
// swimming is all over), sheltered indoors and warmed near a fire.  Body heat
// drifts toward what's felt; well out of comfort it hurts the part: frostbite
// on the limbs in the cold, heatstroke (head and torso) in the heat.

#include "game.h"
#include "globals.h"
#include "rng.h"
#include "time.h"
#include "item_type.h"
#include <cmath>
#include <algorithm>
#include <sstream>

namespace {

const float K_PI = 3.14159265f;

// The year: -9 at midwinter .. +9 at midsummer, relative to the mean
float season_offset(Time &t)
{
  float year_len = 4.0f * DAYS_IN_SEASON;
  float d = int(t.get_season()) * DAYS_IN_SEASON + t.get_day() + t.get_hour() / 24.0f;
  return 9.0f * sinf(2.0f * K_PI * (d - DAYS_IN_SEASON * 0.5f) / year_len);
}

bool precipitating(int w)
{
  return w == WEATHER_DRIZZLE || w == WEATHER_RAIN || w == WEATHER_THUNDER ||
         w == WEATHER_SNOW || w == WEATHER_BLIZZARD;
}

const char* PART_WORD[HP_PART_MAX] = { "", "head", "torso", "left arm", "right arm",
                                       "left leg", "right leg" };

Body_part part_body(int hp)
{
  switch (hp) {
    case HP_PART_HEAD:      return BODY_PART_HEAD;
    case HP_PART_TORSO:     return BODY_PART_TORSO;
    case HP_PART_LEFT_ARM:  return BODY_PART_LEFT_ARM;
    case HP_PART_RIGHT_ARM: return BODY_PART_RIGHT_ARM;
    case HP_PART_LEFT_LEG:  return BODY_PART_LEFT_LEG;
    default:                return BODY_PART_RIGHT_LEG;
  }
}

// -3 freezing, -2 very cold, -1 cold, 0 fine, 1 warm, 2 hot, 3 scorching
int heat_band(int h)
{
  if (h <= -75) return -3;
  if (h <= -50) return -2;
  if (h <= -25) return -1;
  if (h >= 75) return 3;
  if (h >= 50) return 2;
  if (h >= 25) return 1;
  return 0;
}

const char* band_word(int b)
{
  switch (b) {
    case -3: return "Freezing";
    case -2: return "Very cold";
    case -1: return "Cold";
    case 1:  return "Warm";
    case 2:  return "Hot";
    case 3:  return "Scorching";
  }
  return "";
}

const char* band_color(int b)
{
  switch (b) {
    case -3: return "white";
    case -2: return "ltcyan";
    case -1: return "ltblue";
    case 1:  return "yellow";
    case 2:  return "ltred";
    case 3:  return "red";
  }
  return "ltgray";
}

} // namespace

std::string weather_name(int w)
{
  const char* names[WEATHER_MAX] = { "Clear", "Cloudy", "Fog", "Drizzle", "Rain",
                                     "Thunderstorm", "Snow", "Blizzard" };
  return (w >= 0 && w < WEATHER_MAX) ? names[w] : "Clear";
}

// The air before the weather: place, season and hour
float Game::base_air_temperature()
{
  if (!worldmap) {
    return 15.0f;
  }
  Point wt = player_world_tile();
  float t = worldmap->get_temperature(wt.x, wt.y) + season_offset(time);
  float hour = time.get_hour() + time.get_minute() / 60.0f;
  float day = cosf(2.0f * K_PI * (hour - 15.0f) / 24.0f);    // +1 mid-afternoon
  float amp = 4.0f;
  World_terrain* ter = worldmap->get_tile(wt.x, wt.y)->terrain;
  if (ter && ter->name == "desert") {
    t += 5.0f;
    amp = 9.0f;                         // scorching days, cold nights
  } else if (ter && ter->name == "scrubland") {
    t += 2.0f;
    amp = 6.0f;
  }
  if (weather != WEATHER_CLEAR && amp > 2.0f) {
    amp *= 0.5f;                        // cloud keeps the day mild
  }
  return t + amp * day;
}

int Game::weather_now()
{
  int w = weather;
  if (storm_left > 0) {
    w = WEATHER_THUNDER;
  } else if (fog_left > 0) {
    w = WEATHER_FOG;
  }
  if (base_air_temperature() <= 0.5f) {
    if (w == WEATHER_DRIZZLE || w == WEATHER_RAIN) w = WEATHER_SNOW;
    if (w == WEATHER_THUNDER) w = WEATHER_BLIZZARD;
  }
  return w;
}

// Snakeskin: the air at a world tile and turn, before weather (curing.cpp);
// below ground a cellar's steady cool
float Game::air_at(int wx, int wy, int z, int turn)
{
  if (z < 0) return 8.0f;
  if (!worldmap) return 15.0f;
  Time tm(turn);
  float t = worldmap->get_temperature(wx, wy) + season_offset(tm);
  float hour = tm.get_hour() + tm.get_minute() / 60.0f;
  float day = cosf(2.0f * K_PI * (hour - 15.0f) / 24.0f);
  float amp = 4.0f;
  World_terrain* ter = worldmap->get_tile(wx, wy)->terrain;
  if (ter && ter->name == "desert") { t += 5.0f; amp = 9.0f; }
  else if (ter && ter->name == "scrubland") { t += 2.0f; amp = 6.0f; }
  return t + amp * day;
}

float Game::air_temperature()
{
  float t = base_air_temperature();
  switch (weather_now()) {
    case WEATHER_CLOUDY:   t -= 1; break;
    case WEATHER_FOG:      t -= 1; break;
    case WEATHER_DRIZZLE:  t -= 2; break;
    case WEATHER_RAIN:     t -= 3; break;
    case WEATHER_THUNDER:  t -= 5; break;
    case WEATHER_SNOW:     t -= 1; break;
    case WEATHER_BLIZZARD: t -= 6; break;
    default:
      if (time.daylight() < 0.3f) t -= 2;      // clear nights lose their heat
      break;
  }
  if (aboard) {
    t -= 2;                                    // the wind off the water
  }
  return t;
}

// How far the light reaches through the weather
int Game::weather_light_cap()
{
  switch (weather_now()) {
    case WEATHER_FOG:      return 5;
    case WEATHER_BLIZZARD: return 6;
    case WEATHER_THUNDER:  return 12;
    case WEATHER_RAIN:     return 16;
    case WEATHER_SNOW:     return 18;
    case WEATHER_DRIZZLE:  return 24;
  }
  return 999;
}

// A new spell of weather every few hours
void Game::weather_tick()
{
  int turn = time.get_turn();
  if (turn < weather_until) {
    return;
  }
  bool first = (weather_until == 0);
  int before = weather_now();
// Season weights: clear, cloudy, fog, drizzle, rain, thunder
  int wt[6];
  switch (time.get_season()) {
    case SEASON_SUMMER: { int s[6] = { 50, 20, 4, 8, 10, 8 };  for (int i = 0; i < 6; i++) wt[i] = s[i]; } break;
    case SEASON_AUTUMN: { int s[6] = { 22, 30, 15, 15, 14, 4 }; for (int i = 0; i < 6; i++) wt[i] = s[i]; } break;
    case SEASON_WINTER: { int s[6] = { 25, 35, 10, 10, 15, 5 }; for (int i = 0; i < 6; i++) wt[i] = s[i]; } break;
    default:            { int s[6] = { 30, 30, 10, 15, 12, 3 }; for (int i = 0; i < 6; i++) wt[i] = s[i]; } break;
  }
// The local climate: dry country rarely rains, wet country often
  if (worldmap) {
    Point p = player_world_tile();
    World_terrain* ter = worldmap->get_tile(p.x, p.y)->terrain;
    std::string n = ter ? ter->name : "";
    int wet = 100;
    if (n == "desert") wet = 15;
    else if (n == "scrubland") wet = 50;
    else if (n == "swamp" || n == "salt marsh" || n == "mangrove" || n == "deep forest") wet = 150;
    for (int i = 3; i < 6; i++) wt[i] = wt[i] * wet / 100;
    if (wet < 100) wt[2] = wt[2] * wet / 100;
  }
// Weather tends to hold - dry spells more than wet ones
  if (!first && weather >= 0 && weather < 6) {
    wt[weather] += precipitating(weather) ? 12 : 30;
  }
  int total = 0;
  for (int i = 0; i < 6; i++) total += wt[i];
  int roll = rng(1, std::max(1, total)), pick = 0;
  while (pick < 5 && (roll -= wt[pick]) > 0) pick++;
  weather = pick;
  int lo = HOURS(2), hi = HOURS(6);
  if (pick == WEATHER_FOG || pick == WEATHER_DRIZZLE) { lo = HOURS(1); hi = HOURS(3); }
  if (pick == WEATHER_RAIN) { lo = HOURS(1); hi = HOURS(3); }
  if (pick == WEATHER_THUNDER) { lo = HOURS(1) / 2; hi = HOURS(2); }
  weather_until = turn + rng(lo, hi);
  if (first) {
    return;
  }
  int now = weather_now();
  if (now == before) {
    return;
  }
  switch (now) {
    case WEATHER_FOG:      add_msg("Fog rolls in."); break;
    case WEATHER_DRIZZLE:  add_msg("A light rain begins to fall."); break;
    case WEATHER_RAIN:
      add_msg(before == WEATHER_DRIZZLE ? "The rain gets heavier." : "It starts to rain.");
      break;
    case WEATHER_THUNDER:  add_msg("Thunder rumbles. The rain comes down in sheets."); break;
    case WEATHER_SNOW:     add_msg("Snow begins to fall."); break;
    case WEATHER_BLIZZARD: add_msg("A blizzard howls in."); break;
    default:
      if (before == WEATHER_FOG) add_msg("The fog lifts.");
      else if (before == WEATHER_SNOW || before == WEATHER_BLIZZARD) add_msg("The snow stops.");
      else if (precipitating(before)) add_msg("The rain stops.");
      else if (now == WEATHER_CLEAR) add_msg("The sky clears.");
      break;
  }
}

// Once a minute: wet or dry each part, warm or chill it, and hurt it if it's
// gone too far
void Game::body_tick()
{
  if (!player || !map || time.get_turn() % 10 != 0) {
    return;
  }
// Clothes: warmth per part (hands, feet and face count half), and what's
// kept dry
  float warmth[HP_PART_MAX] = { 0 };
  float sealed[HP_PART_MAX] = { 0 };          // waterproof warmth (wetsuits)
  bool dry_cover[HP_PART_MAX] = { false };
  for (int i = 0; i < player->items_worn.size(); i++) {
    Item &it = player->items_worn[i];
    if (!it.get_type() || it.get_item_class() != ITEM_CLASS_CLOTHING) continue;
    Item_type_clothing* c = static_cast<Item_type_clothing*>(it.get_type());
    bool seen[HP_PART_MAX] = { false };
    for (int b = 1; b < BODY_PART_MAX; b++) {
      if (!c->covers[b]) continue;
      HP_part hp = convert_to_HP(Body_part(b));
      if (hp <= HP_PART_NULL || hp >= HP_PART_MAX) continue;
      bool minor = (b == BODY_PART_EYES || b == BODY_PART_MOUTH ||
                    b == BODY_PART_LEFT_HAND || b == BODY_PART_RIGHT_HAND ||
                    b == BODY_PART_LEFT_FOOT || b == BODY_PART_RIGHT_FOOT);
      if (seen[hp] && minor) continue;
      warmth[hp] += (minor ? c->warmth * 0.5f : c->warmth) * it.wear_warmth();
      seen[hp] = true;
      if (c->waterproof && !minor) dry_cover[hp] = true;
      if (c->waterproof) sealed[hp] += minor ? c->warmth * 0.5f : c->warmth;
    }
  }
  float air = air_temperature();
  int w = weather_now();
  bool indoors = map->has_flag(TF_INDOORS, player->pos);
  bool in_water = !aboard && on_ship < 0 && map->has_flag(TF_WATER, player->pos);
  bool swimming = in_water && map->move_cost(player->pos) == 0;
  Point wt = player_world_tile();
  float water_t = (worldmap ? worldmap->get_temperature(wt.x, wt.y) : 15) +
                  season_offset(time) * 0.6f - 2.0f;
  bool fire = near_fire();       // hearth.cpp: an open fire, or a stove heating the room
  int rain = 0;
// Snakeskin: a canvas canopy on deck keeps the rain off you aboard (not the
// spray in rough water)
  bool canopy = aboard && boat.exists && boat_part_count("canopy") > 0;
  if (!indoors && !canopy) {
    switch (w) {
      case WEATHER_DRIZZLE:  rain = 1; break;
      case WEATHER_RAIN:     rain = 3; break;
      case WEATHER_THUNDER:  rain = 5; break;
      case WEATHER_SNOW:     rain = 1; break;
      case WEATHER_BLIZZARD: rain = 3; break;
    }
  }
  if (aboard && worldmap && worldmap->roughness(wt.x, wt.y) > 0) {
    rain += 2;                                   // spray over the rail
  }

  int worst = 0;
  std::vector<int> bitten;                       // parts the cold hurt this minute
  bool heat_hit = false;
  for (int p = HP_PART_HEAD; p < HP_PART_MAX; p++) {
    bool leg = (p == HP_PART_LEFT_LEG || p == HP_PART_RIGHT_LEG);
    bool under = swimming || (in_water && leg);
// Wet and dry
    int wet_in = dry_cover[p] ? rain / 5 : rain;
    if (under) {
      body_wet[p] = 100;
    } else if (wet_in > 0) {
      body_wet[p] = std::min(100, body_wet[p] + wet_in);
    } else if (body_wet[p] > 0) {
      int d = 1 + (air > 22 ? 1 : 0) + ((indoors || canopy) ? 1 : 0) + (fire ? 3 : 0);
      body_wet[p] = std::max(0, body_wet[p] - d);
    }
// What this part feels
    float felt;
    if (under) {
      felt = water_t + sealed[p];
    } else {
      float a = indoors ? air + (18.0f - air) * 0.5f : air;   // walls and a roof
      felt = a + warmth[p] * (body_wet[p] > 50 ? 0.5f : 1.0f) - body_wet[p] / 10.0f;
      if (fire) felt += 12;
    }
// Comfortable from 16 to 30: very cold (limbs hurt) from about 3 C felt,
// freezing below about -3; hot from 40, scorching from 45
    int target = 0;
    if (felt < 16) target = (int)((felt - 16) * 4);
    if (felt > 30) target = (int)((felt - 30) * 5);
    target = std::max(-100, std::min(100, target));
    int step = (target - body_heat[p]) / 10;
    if (step == 0 && target != body_heat[p]) step = (target > body_heat[p]) ? 1 : -1;
    body_heat[p] += step;
// Too far gone: it hurts.  Very cold bites the limbs; freezing reaches the
// head and body too.  Heat makes you sick (torso; scorching, the head too)
    int band = heat_band(body_heat[p]);
    if (abs(band) > abs(worst) || (abs(band) == abs(worst) && band < worst)) worst = band;
    bool core = (p == HP_PART_HEAD || p == HP_PART_TORSO);
    int sev = 0;
    if (band == -2) sev = core ? 0 : 1;
    if (band == -3) sev = core ? 2 : 4;
    if (band == 2)  sev = (p == HP_PART_TORSO) ? 1 : 0;
    if (band == 3)  sev = core ? 4 : 0;
    if (sev == 0) {
      body_clock[p] = std::max(0, body_clock[p] - 1);
      continue;
    }
    body_clock[p] += sev;
    if (body_clock[p] >= 12) {
      body_clock[p] = 0;
      if (band < 0) {
        bitten.push_back(p);
        player->take_damage_no_armor(DAMAGE_BASH, 1, "the cold", part_body(p));
      } else {
        heat_hit = true;
        player->take_damage_no_armor(DAMAGE_BASH, 1, "the heat", part_body(p));
      }
    }
  }
// One line for the lot: "The cold gnaws at your arms and legs."
  if (!bitten.empty()) {
    std::vector<std::string> words;
    bool arms = false, legs = false;
    for (int i = 0; i < bitten.size(); i++) {
      int p = bitten[i];
      bool arm = (p == HP_PART_LEFT_ARM || p == HP_PART_RIGHT_ARM);
      bool leg = (p == HP_PART_LEFT_LEG || p == HP_PART_RIGHT_LEG);
      int pair = arm ? (p == HP_PART_LEFT_ARM ? HP_PART_RIGHT_ARM : HP_PART_LEFT_ARM) :
                 leg ? (p == HP_PART_LEFT_LEG ? HP_PART_RIGHT_LEG : HP_PART_LEFT_LEG) : 0;
      bool both = pair && std::find(bitten.begin(), bitten.end(), pair) != bitten.end();
      if (arm && both) { if (!arms) words.push_back("arms"); arms = true; }
      else if (leg && both) { if (!legs) words.push_back("legs"); legs = true; }
      else words.push_back(PART_WORD[p]);
    }
    std::string list;
    for (int i = 0; i < words.size(); i++) {
      if (i > 0) list += (i + 1 == words.size()) ? " and " : ", ";
      list += words[i];
    }
    add_msg("<c=ltcyan>The cold gnaws at your %s.<c=/>", list.c_str());
  }
  if (heat_hit) {
    add_msg("<c=ltred>The heat makes your head swim.<c=/>");
  }
// Hurting, or getting badly cold or hot: whatever you're doing (waiting,
// sleeping, working) stops
  bool worse = (worst <= -2 && worst < body_band) || (worst >= 2 && worst > body_band);
  if ((worse || !bitten.empty() || heat_hit) && player->has_activity()) {
    player->activity = Player_activity();
  }
// Tell it when it changes
  if (worst != body_band) {
    const char* say = NULL;
    if (worst < body_band && worst < 0) {
      say = worst == -1 ? "You're getting cold." : worst == -2 ? "You're shivering hard." :
            "You're freezing!";
    } else if (worst > body_band && worst > 0) {
      say = worst == 1 ? "You're getting hot." : worst == 2 ? "You're overheating." :
            "The heat is unbearable!";
    } else if (worst == 0) {
      say = body_band < 0 ? "You warm up." : "You cool down.";
    }
    if (say) add_msg("%s", say);
    body_band = worst;
  }
}

// The HUD line: weather and air, then wet and how warm you are
std::string Game::climate_hud()
{
  std::stringstream ss;
  int w = weather_now();
  ss << "<c=ltgray>" << weather_name(w) << ", " << (int)floorf(air_temperature() + 0.5f) <<
        " C<c=/>";
  int wet = 0;
  for (int p = HP_PART_HEAD; p < HP_PART_MAX; p++) wet += body_wet[p];
  wet /= (HP_PART_MAX - 1);
  if (wet >= 70) ss << "  <c=ltblue>Soaked<c=/>";
  else if (wet >= 25) ss << "  <c=ltblue>Wet<c=/>";
  int worst = 0;
  for (int p = HP_PART_HEAD; p < HP_PART_MAX; p++) {
    int b = heat_band(body_heat[p]);
    if (abs(b) > abs(worst)) worst = b;
  }
  if (worst != 0) {
    ss << "  <c=" << band_color(worst) << ">" << band_word(worst);
// which parts are worst off
    std::string parts;
    bool arms = false, legs = false;
    for (int p = HP_PART_HEAD; p < HP_PART_MAX; p++) {
      if (heat_band(body_heat[p]) != worst) continue;
      if (p == HP_PART_LEFT_ARM || p == HP_PART_RIGHT_ARM) { if (!arms) parts += " arms"; arms = true; }
      else if (p == HP_PART_LEFT_LEG || p == HP_PART_RIGHT_LEG) { if (!legs) parts += " legs"; legs = true; }
      else parts += std::string(" ") + PART_WORD[p];
    }
    if (abs(worst) >= 2) ss << ":" << parts;
    ss << "<c=/>";
  }
  return ss.str();
}
