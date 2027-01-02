#include "starts.h"
#include "worldmap.h"
#include "history.h"
#include "player.h"
#include "item.h"
#include "item_type.h"
#include "globals.h"
#include <cstdlib>
#include <cctype>
#include <algorithm>

Start_choice START_CHOICE;

namespace {

#define NOSK SKILL_NULL
const Start_role ROLES_SETTLERS[] = {
  { "Fisher", "Nets, knots and weather. At home on the water.",
    10, 10, 11, 9, { SKILL_SURVIVAL, SKILL_COOKING, SKILL_DRIVING, NOSK }, { 2, 1, 1, 0 },
    { "hunting knife", "rope", "fishing rod", NULL }, 0 },
  { "Farmer", "Strong back, green thumb.",
    12, 9, 10, 9, { SKILL_BOTANY, SKILL_COOKING, SKILL_BASH, NOSK }, { 3, 2, 1, 0 },
    { "shovel", "2 beef jerky", NULL }, 0 },
  { "Carpenter", "Walls, roofs and hulls.",
    11, 10, 9, 10, { SKILL_CONSTRUCTION, SKILL_MECHANICS, NOSK, NOSK }, { 3, 1, 0, 0 },
    { "hammer", "nails", "4 wood plank", NULL }, 0 },
  { "Miner", "Knows which seams pay and which roofs hold.",
    12, 9, 10, 9, { SKILL_CONSTRUCTION, SKILL_SURVIVAL, SKILL_BASH, NOSK }, { 2, 1, 1, 0 },
    { "pickaxe", "flashlight", "batteries", NULL }, 0 },
  { "Smith", "Keeps the tools sharp and the hinges hung.",
    12, 10, 9, 10, { SKILL_MECHANICS, SKILL_BASH, NOSK, NOSK }, { 3, 1, 0, 0 },
    { "hammer", "tongs", "2 steel bar", NULL }, 0 },
  { "Trapper", "Eats what the island offers.",
    10, 11, 11, 9, { SKILL_BOWS, SKILL_SURVIVAL, SKILL_COOKING, NOSK }, { 2, 2, 1, 0 },
    { "short bow", "2 wood arrow", "hunting knife", NULL }, 0 },
  { "Cook", "Makes a meal out of anything.",
    10, 10, 10, 10, { SKILL_COOKING, SKILL_SURVIVAL, SKILL_BARTER, NOSK }, { 3, 1, 1, 0 },
    { "cooking pot", "frying pan", "lighter", "4 beef jerky", NULL }, 0 },
};
const Start_role ROLES_MILITARY[] = {
  { "Rifleman", "Drilled, armed and used to orders.",
    11, 11, 10, 8, { SKILL_RIFLES, SKILL_DODGE, SKILL_MELEE, NOSK }, { 3, 1, 1, 0 },
    { "Ruger Mini-14", "5.56 NATO", NULL }, 0 },
  { "Corpsman", "Patches soldiers up under fire.",
    10, 10, 10, 10, { SKILL_FIRST_AID, SKILL_RIFLES, SKILL_DODGE, NOSK }, { 3, 1, 1, 0 },
    { "first aid kit", "4 bandages", "baton", NULL }, 0 },
  { "Engineer", "Keeps the boats and the walls standing.",
    10, 10, 9, 11, { SKILL_MECHANICS, SKILL_CONSTRUCTION, SKILL_RIFLES, NOSK }, { 3, 2, 1, 0 },
    { "wrench", "hammer", NULL }, 0 },
  { "Smith", "Keeps the tools sharp and the hinges hung.",
    12, 10, 9, 10, { SKILL_MECHANICS, SKILL_BASH, NOSK, NOSK }, { 3, 1, 0, 0 },
    { "hammer", "tongs", "2 steel bar", NULL }, 0 },
  { "Sapper", "Digs where the enemy isn't looking.",
    12, 10, 10, 9, { SKILL_CONSTRUCTION, SKILL_SURVIVAL, SKILL_RIFLES, NOSK }, { 2, 1, 1, 0 },
    { "shovel", "rope", "flashlight", NULL }, 0 },
};
const Start_role ROLES_FAITH[] = {
  { "Preacher", "A voice people listen to.",
    9, 9, 10, 12, { SKILL_SPEECH, SKILL_BARTER, NOSK, NOSK }, { 3, 1, 0, 0 },
    { NULL }, 10 },
  { "Gravedigger", "Puts the dead back in the ground.",
    13, 10, 9, 8, { SKILL_BASH, SKILL_MELEE, SKILL_DODGE, NOSK }, { 2, 2, 1, 0 },
    { "shovel", NULL }, 0 },
  { "Caretaker", "Tends the sick and feeds the hungry.",
    10, 10, 10, 10, { SKILL_FIRST_AID, SKILL_COOKING, SKILL_SPEECH, NOSK }, { 2, 2, 1, 0 },
    { "4 bandages", NULL }, 0 },
  { "Photographer", "Has pictures of places most people only hear about.",
    9, 10, 12, 10, { SKILL_SPEECH, SKILL_BARTER, SKILL_DODGE, NOSK }, { 2, 1, 1, 0 },
    { "camera", "flashlight", NULL }, 20 },
  { "Tailor", "Nobody freezes on their watch.",
    9, 11, 10, 11, { SKILL_SURVIVAL, SKILL_BARTER, NOSK, NOSK }, { 2, 1, 0, 0 },
    { "sewing kit", "6 rag", "wool blanket", NULL }, 0 },
};
const Start_role ROLES_TRADERS[] = {
  { "Merchant", "Knows what everything's worth.",
    9, 9, 10, 12, { SKILL_BARTER, SKILL_SPEECH, NOSK, NOSK }, { 3, 2, 0, 0 },
    { NULL }, 80 },
  { "Navigator", "Reads the sea like a book.",
    10, 10, 12, 10, { SKILL_DRIVING, SKILL_SURVIVAL, SKILL_BARTER, NOSK }, { 3, 1, 1, 0 },
    { "flashlight", NULL }, 20 },
  { "Salvager", "Strips wrecks for anything that sells.",
    11, 11, 10, 9, { SKILL_MECHANICS, SKILL_MELEE, SKILL_BARTER, NOSK }, { 2, 1, 1, 0 },
    { "crowbar", NULL }, 20 },
  { "Photographer", "Has pictures of places most people only hear about.",
    9, 10, 12, 10, { SKILL_SPEECH, SKILL_BARTER, SKILL_DODGE, NOSK }, { 2, 1, 1, 0 },
    { "camera", "flashlight", NULL }, 20 },
  { "Tailor", "Nobody freezes on their watch.",
    9, 11, 10, 11, { SKILL_SURVIVAL, SKILL_BARTER, NOSK, NOSK }, { 2, 1, 0, 0 },
    { "sewing kit", "6 rag", "wool blanket", NULL }, 0 },
  { "Diver", "Goes down where the wrecks are.",
    10, 11, 10, 9, { SKILL_SURVIVAL, SKILL_DRIVING, SKILL_DODGE, NOSK }, { 2, 1, 1, 0 },
    { "^wetsuit", "rope", NULL }, 0 },
};
const Start_role ROLES_NOMADS[] = {
  { "Helmsman", "Has steered through worse.",
    10, 11, 11, 9, { SKILL_DRIVING, SKILL_SURVIVAL, NOSK, NOSK }, { 3, 1, 0, 0 },
    { NULL }, 0 },
  { "Scavenger", "Goes ashore where others won't.",
    10, 12, 10, 9, { SKILL_CUT, SKILL_DODGE, SKILL_SURVIVAL, NOSK }, { 2, 2, 1, 0 },
    { "machete", NULL }, 0 },
  { "Net-caster", "Feeds the flotilla.",
    11, 10, 10, 9, { SKILL_SURVIVAL, SKILL_COOKING, SKILL_DRIVING, NOSK }, { 2, 2, 1, 0 },
    { "fishing net", NULL }, 0 },
  { "Miner", "Knows which seams pay and which roofs hold.",
    12, 9, 10, 9, { SKILL_CONSTRUCTION, SKILL_SURVIVAL, SKILL_BASH, NOSK }, { 2, 1, 1, 0 },
    { "pickaxe", "flashlight", "batteries", NULL }, 0 },
  { "Trapper", "Eats what the island offers.",
    10, 11, 11, 9, { SKILL_BOWS, SKILL_SURVIVAL, SKILL_COOKING, NOSK }, { 2, 2, 1, 0 },
    { "short bow", "2 wood arrow", "hunting knife", NULL }, 0 },
  { "Diver", "Goes down where the wrecks are.",
    10, 11, 10, 9, { SKILL_SURVIVAL, SKILL_DRIVING, SKILL_DODGE, NOSK }, { 2, 1, 1, 0 },
    { "^wetsuit", "rope", NULL }, 0 },
};
const Start_role ROLES_MEDICS[] = {
  { "Doctor", "Trained before the Fall.",
    9, 10, 10, 12, { SKILL_FIRST_AID, SKILL_SPEECH, NOSK, NOSK }, { 4, 1, 0, 0 },
    { "2 first aid kit", "6 bandages", NULL }, 0 },
  { "Orderly", "Holds the patients down.",
    12, 10, 10, 9, { SKILL_FIRST_AID, SKILL_MELEE, SKILL_BASH, NOSK }, { 2, 2, 1, 0 },
    { "baton", "4 bandages", NULL }, 0 },
  { "Herbalist", "Makes do with what grows.",
    9, 10, 11, 11, { SKILL_BOTANY, SKILL_FIRST_AID, SKILL_COOKING, NOSK }, { 3, 2, 1, 0 },
    { "aspirin", "4 bandages", NULL }, 0 },
  { "Cook", "Makes a meal out of anything.",
    10, 10, 10, 10, { SKILL_COOKING, SKILL_SURVIVAL, SKILL_BARTER, NOSK }, { 3, 1, 1, 0 },
    { "cooking pot", "frying pan", "lighter", "4 beef jerky", NULL }, 0 },
};
const Start_role ROLES_MACHINISTS[] = {
  { "Fitter", "Can hear what's wrong with an engine.",
    11, 11, 10, 10, { SKILL_MECHANICS, SKILL_ELECTRONICS, SKILL_CONSTRUCTION, NOSK }, { 4, 1, 1, 0 },
    { "wrench", "screwdriver", "work gloves", NULL }, 0 },
  { "Smith", "Keeps the tools sharp and the hinges hung.",
    12, 10, 9, 10, { SKILL_MECHANICS, SKILL_BASH, NOSK, NOSK }, { 3, 1, 0, 0 },
    { "hammer", "tongs", "2 steel bar", NULL }, 0 },
  { "Electrician", "Finds the one bad wire in fifty.",
    9, 12, 11, 11, { SKILL_ELECTRONICS, SKILL_MECHANICS, NOSK, NOSK }, { 3, 2, 0, 0 },
    { "screwdriver", "2 data cable", "flashlight", "batteries", NULL }, 0 },
  { "Scrapper", "Takes apart what other people walk past.",
    12, 10, 10, 9, { SKILL_MECHANICS, SKILL_SURVIVAL, SKILL_BASH, NOSK }, { 2, 1, 2, 0 },
    { "crowbar", "hand saw", "3 scrap metal", NULL }, 0 },
  { "Test pilot", "Somebody has to open the throttle first.",
    10, 11, 11, 9, { SKILL_DRIVING, SKILL_MECHANICS, SKILL_DODGE, NOSK }, { 3, 2, 1, 0 },
    { "wrench", "lighter", NULL }, 10 },
};
const Start_role ROLES_BANDITS[] = {
  { "Gunman", "Shoots first.",
    11, 11, 11, 8, { SKILL_RIFLES, SKILL_DODGE, NOSK, NOSK }, { 3, 1, 0, 0 },
    { "Ruger 10/22", ".22 LR", NULL }, 0 },
  { "Cutthroat", "Up close and quiet.",
    11, 12, 10, 8, { SKILL_CUT, SKILL_DODGE, SKILL_MELEE, NOSK }, { 3, 2, 1, 0 },
    { "machete", NULL }, 0 },
  { "Smuggler", "Knows every fence and back channel.",
    9, 10, 11, 11, { SKILL_DRIVING, SKILL_BARTER, SKILL_SPEECH, NOSK }, { 2, 2, 1, 0 },
    { NULL }, 40 },
  { "Burglar", "Every lock is a question.",
    9, 12, 11, 9, { SKILL_MECHANICS, SKILL_DODGE, SKILL_CUT, NOSK }, { 2, 1, 1, 0 },
    { "lock pick", "screwdriver", "pocket knife", NULL }, 10 },
  { "Grave robber", "The dead don't need it.",
    11, 10, 10, 9, { SKILL_CONSTRUCTION, SKILL_SURVIVAL, SKILL_BASH, NOSK }, { 1, 1, 1, 0 },
    { "shovel", "crowbar", NULL }, 0 },
};
// Castaways (a ruined island): every one can cut (a knife or the hatchet) and
// knows enough survival to twist rope; the wreck on the beach does the rest
const Start_role ROLES_CASTAWAY[] = {
  { "Deckhand", "Went over the side with the rigging. Knows knots.",
    10, 11, 10, 9, { SKILL_SURVIVAL, SKILL_DRIVING, SKILL_DODGE, NOSK }, { 2, 1, 1, 0 },
    { "pocket knife", "rope", NULL }, 0 },
  { "Woodcutter", "Knows how a tree wants to fall.",
    12, 10, 9, 9, { SKILL_SURVIVAL, SKILL_CONSTRUCTION, SKILL_CUT, NOSK }, { 1, 2, 1, 0 },
    { "hatchet", NULL }, 0 },
  { "Beachcomber", "Lives off what the tide brings in.",
    10, 10, 12, 10, { SKILL_SURVIVAL, SKILL_COOKING, SKILL_FIRST_AID, NOSK }, { 2, 1, 1, 0 },
    { "pocket knife", "2 bandages", "2 beef jerky", NULL }, 0 },
};
#undef NOSK

} // namespace

const Start_role* start_roles(int faction_type, int &count)
{
#define ROLES(a) { count = sizeof(a) / sizeof(a[0]); return a; }
  if (faction_type < 0) ROLES(ROLES_CASTAWAY);
  switch (faction_type) {
    case FACTION_MILITARY: ROLES(ROLES_MILITARY);
    case FACTION_FAITH:    ROLES(ROLES_FAITH);
    case FACTION_TRADERS:  ROLES(ROLES_TRADERS);
    case FACTION_NOMADS:   ROLES(ROLES_NOMADS);
    case FACTION_MEDICS:   ROLES(ROLES_MEDICS);
    case FACTION_MACHINISTS: ROLES(ROLES_MACHINISTS);
    case FACTION_BANDITS:  ROLES(ROLES_BANDITS);
    default:               ROLES(ROLES_SETTLERS);
  }
#undef ROLES
}

namespace {

int kind_base(Faction_type t)
{
  switch (t) {
    case FACTION_SETTLERS: return 1;
    case FACTION_TRADERS:  return 1;
    case FACTION_MEDICS:   return 2;
    case FACTION_MACHINISTS: return 2;
    case FACTION_FAITH:    return 2;
    case FACTION_MILITARY: return 3;
    case FACTION_NOMADS:   return 3;
    case FACTION_BANDITS:  return 6;
    default:               return 2;
  }
}

bool at_war(History &h, int a, int b)
{
  if (a < 0 || b < 0 || a >= h.factions.size() || b >= h.factions.size()) return false;
  Hist_faction &f = h.factions[a];
  return b < f.war_since.size() && f.war_since[b] != -1;
}

void add_reason(std::string* why, const std::string &r)
{
  if (!why) return;
  if (!why->empty()) *why += ", ";
  *why += r;
}

} // namespace

bool castaway_site(Worldmap* world, int s)
{
  History &h = world->history;
  if (s < 0 || s >= h.settlements.size()) return false;
  Hist_settlement &st = h.settlements[s];
  if (st.state == SETTLEMENT_ALIVE) return false;
  int isl = world->get_island_id(st.pos.x, st.pos.y);
  if (isl < 0 || isl == world->get_mainland_id()) return false;
  for (int o = 0; o < h.settlements.size(); o++) {
    Hist_settlement &ot = h.settlements[o];
    if (o == s || world->get_island_id(ot.pos.x, ot.pos.y) != isl) continue;
    if (ot.state == SETTLEMENT_ALIVE) return false;      // somebody lives here
    if (o < s) return false;                             // one ruin speaks for the island
  }
  std::vector<Point> pts = world->get_island_points(isl);
  int woods = 0, beach = 0;
  for (int i = 0; i < pts.size(); i++) {
    Worldmap_tile* t = world->get_tile(pts[i].x, pts[i].y);
    if (!t || !t->terrain) continue;
    const std::string &n = t->terrain->name;
    if (n == "forest" || n == "deep forest" || n == "pine woods" || n == "wild orchard" ||
        n == "mangrove") woods++;
    if (n == "beach") beach++;
  }
  if (woods < 2 || beach < 1) return false;
  for (int o = 0; o < h.settlements.size(); o++) {
    Hist_settlement &ot = h.settlements[o];
    if (ot.state == SETTLEMENT_ALIVE && ot.faction >= 0 &&
        h.factions[ot.faction].type != FACTION_BANDITS && rl_dist(ot.pos, st.pos) <= 45) {
      return true;
    }
  }
  return false;
}

int start_difficulty(Worldmap* world, int s, std::string* why)
{
  if (why) why->clear();
  History &h = world->history;
  if (s < 0 || s >= h.settlements.size()) return 0;
  Hist_settlement &st = h.settlements[s];
  bool castaway = (st.state != SETTLEMENT_ALIVE);
  int fac = castaway ? -1 : st.faction;
  Faction_type kind = (fac >= 0 && fac < h.factions.size()) ? h.factions[fac].type
                                                             : FACTION_SETTLERS;
  int score = castaway ? 3 : kind_base(kind);
  if (castaway) add_reason(why, "no boat, no friends, no money");
  if (kind == FACTION_BANDITS) add_reason(why, "everyone else wants you dead");

// How far to the dead mainland
  int mid = world->get_mainland_id();
  int md = 9999;
  std::vector<Point> main_pts = world->get_island_points(mid);
  for (int i = 0; i < main_pts.size(); i += 3) {
    md = std::min(md, rl_dist(main_pts[i], st.pos));
  }
  if (md < 25) { score += 2; add_reason(why, "on the mainland's doorstep"); }
  else if (md < 45) { score += 1; add_reason(why, "close to the mainland"); }

// The edge of the world is all storm
  int mside = world->get_mainland_side();
  int e = 9999;
  if (mside != 0) e = std::min(e, st.pos.y);
  if (mside != 1) e = std::min(e, WORLDMAP_SIZE - 1 - st.pos.x);
  if (mside != 2) e = std::min(e, WORLDMAP_SIZE - 1 - st.pos.y);
  if (mside != 3) e = std::min(e, st.pos.x);
  if (e < 18) { score += 1; add_reason(why, "at the edge of the storms"); }

// Neighbours: lairs, enemies, and somewhere to trade
  int lairs = 0, friends = 0;
  bool enemies = false;
  for (int o = 0; o < h.settlements.size(); o++) {
    Hist_settlement &ot = h.settlements[o];
    if (o == s || ot.state != SETTLEMENT_ALIVE) continue;
    int d = rl_dist(ot.pos, st.pos);
    bool lair = (ot.faction >= 0 && h.factions[ot.faction].type == FACTION_BANDITS);
    if (kind == FACTION_BANDITS) {
      if (lair && ot.faction != fac && at_war(h, fac, ot.faction) && d <= 30) enemies = true;
      if (lair && d <= 45 && !at_war(h, fac, ot.faction)) friends++;
      continue;
    }
    if (lair && d <= 25) lairs++;
    if (!lair && at_war(h, fac, ot.faction) && d <= 30) enemies = true;
    if (!lair && !at_war(h, fac, ot.faction) && d <= 35) friends++;
  }
  if (lairs > 0) {
    score += std::min(2, lairs);
    add_reason(why, lairs == 1 ? "a bandit lair near" : "bandit lairs near");
  }
  if (enemies) { score += 1; add_reason(why, "enemies near"); }
  if (friends <= 1) { score += 1; add_reason(why, "few harbors near"); }
  else if (friends >= 5) { score -= 1; add_reason(why, "busy waters"); }

// The dead outside the walls
  int threat = h.island_threat(st.island);
  if (threat == 1) { score += 1; add_reason(why, "a troubled island"); }
  if (threat == 2) { score += 2; add_reason(why, "a half-overrun island"); }
  return std::max(0, score);
}

std::string difficulty_word(int score)
{
  if (score <= 1) return "Easy";
  if (score <= 3) return "Normal";
  if (score <= 5) return "Hard";
  if (score <= 7) return "Very hard";
  return "Brutal";
}

nc_color difficulty_color(int score)
{
  if (score <= 1) return c_ltgreen;
  if (score <= 3) return c_white;
  if (score <= 5) return c_yellow;
  if (score <= 7) return c_ltred;
  return c_red;
}

std::string start_blurb(int faction_type)
{
  switch (faction_type) {
    case -1:               return "Castaway. A ruined island, a wreck on the beach, and the sea all round.";
    case FACTION_SETTLERS: return "Fishing folk. Cheap food, few enemies.";
    case FACTION_MILITARY: return "Soldiers. You start armed; their wars are yours.";
    case FACTION_FAITH:    return "A congregation. Quiet islands; others trust you.";
    case FACTION_TRADERS:  return "Merchants. More money and better pay.";
    case FACTION_NOMADS:   return "Sea folk. A skiff of your own and little else.";
    case FACTION_MEDICS:   return "Doctors. Medicine, first aid, a free clinic.";
    case FACTION_MACHINISTS: return "Engine builders. Tools, steel, and the fastest boats afloat.";
    case FACTION_BANDITS:  return "Raiders. A skiff and a rifle. Every harbor but a lair is shut to you.";
    default:               return "";
  }
}

// Stats, skills and kit from your role (in place of the old character screens)
void Player::apply_role(const Start_role &r)
{
  stats = Stats(r.str, r.dex, r.intl, r.per);
  stats.strength_max     = stats.strength;      // as the old character screen did
  stats.dexterity_max    = stats.dexterity;
  stats.intelligence_max = stats.intelligence;
  stats.perception_max   = stats.perception;
  for (int k = 0; k < 4; k++) {
    if (r.skill[k] != SKILL_NULL) skills.set_level(r.skill[k], r.level[k]);
  }
  int max_sk = stats.intelligence / 5;
  for (int i = 0; i < SKILL_MAX; i++) {
    Skill_type sk = Skill_type(i);
    if (is_skill_mental(sk)) skills.set_max_level(sk, max_sk + skills.get_level(sk));
  }
  for (int k = 0; k < 6 && r.items[k]; k++) {
    std::string n = r.items[k];
    bool packed = (!n.empty() && n[0] == '^');      // clothing carried, not worn
    if (packed) n = n.substr(1);
    int count = 1;
    size_t sp = n.find(' ');
    bool counted = (sp != std::string::npos && sp > 0);
    for (size_t c = 0; counted && c < sp; c++) {
      if (!isdigit((unsigned char)n[c])) counted = false;   // "7.62 NATO" is a name
    }
    if (counted) {
      count = atoi(n.c_str());
      n = n.substr(sp + 1);
    }
    Item_type* t = ITEM_TYPES.lookup_name(n);
    if (!t) continue;
    for (int c = 0; c < count; c++) {
      Item it(t);
      it.prep_for_generation();
      if (it.get_item_class() == ITEM_CLASS_CLOTHING && !packed) items_worn.push_back(it);
      else inventory.push_back(it);
    }
  }
// In hand from the start: the role's gun, else its best blade or club
  if (!weapon.is_real()) {
    int pick = -1, best = 7;
    for (int i = 0; i < inventory.size(); i++) {
      Item &it = inventory[i];
      if (it.get_item_class() == ITEM_CLASS_LAUNCHER) { pick = i; break; }
      if (it.get_item_class() == ITEM_CLASS_MISC && it.get_type()) {
        int dmg = 0;
        for (int d = 0; d < DAMAGE_MAX; d++) dmg += it.get_type()->damage[d];
        if (dmg > best) { best = dmg; pick = i; }
      }
    }
    if (pick >= 0) {
      weapon = inventory[pick];
      inventory.erase(inventory.begin() + pick);
    }
  }
  assign_personal_missions();
}


// ---------------------------------------------------------------------------
// The game side of a start: what your faction kind gives you.

#include "game.h"

int Game::home_kind()
{
  if (!worldmap || home_faction < 0 ||
      home_faction >= worldmap->history.factions.size()) return -1;
  return worldmap->history.factions[home_faction].type;
}

void Game::faction_start()
{
  History &h = worldmap->history;
  int kind = home_kind();
  int nroles = 0;
  const Start_role* roles = start_roles(kind, nroles);
  int extra = (home_role >= 0 && home_role < nroles) ? roles[home_role].cash : 0;
  switch (kind) {
    case FACTION_TRADERS:  cash = 120; break;
    case FACTION_MEDICS:   cash = 60;  break;
    case FACTION_MACHINISTS: cash = 50; break;
    case FACTION_MILITARY: cash = 60;  break;
    case FACTION_NOMADS:   cash = 15;  break;
    case FACTION_BANDITS:  cash = 20;  break;
    case -1:               cash = 3;   break;     // a castaway's pockets
    default:               cash = 40;  break;
  }
  cash += extra;
  if (TESTING_MODE) cash = 5000;
// Who likes you
  standing.assign(h.factions.size(), 0);
  for (int f = 0; f < h.factions.size(); f++) {
    if (h.factions[f].ended != -1) continue;
    bool lair = (h.factions[f].type == FACTION_BANDITS);
    bool war = (home_faction >= 0 && f < h.factions[home_faction].war_since.size() &&
                h.factions[home_faction].war_since[f] != -1);
    bool ally = (home_faction >= 0 && f < h.factions[home_faction].allied.size() &&
                 h.factions[home_faction].allied[f]);
    int v = 0;
    if (f == home_faction) {
      v = (kind == FACTION_BANDITS) ? 40 : 25;
    } else if (kind == FACTION_BANDITS) {
      v = lair ? (war ? -30 : -10) : -60;   // one good deed won't clear a bandit's name
    } else if (!lair) {
      if (war) v = (kind == FACTION_MILITARY) ? -40 : -30;
      else if (ally) v = 10;
      if (kind == FACTION_FAITH && !war) v += 10;
    }
    standing[f] = v;
  }
// Nomads and bandits start with a skiff of their own
  if (kind == FACTION_NOMADS || kind == FACTION_BANDITS) {
    place_boat_near_player();
  }
// What you know of the sea
  ensure_chart();
  if (kind < 0) {                    // a castaway saw one harbor's lights before the wreck
    int hb = castaway_harbor();
    if (hb >= 0) {
      know_harbor(hb);
      reveal_chart(h.settlements[hb].pos, 0, false);
    }
  }
// (other harbors you find for yourself: sailing, charts, talk)
}

// The nearest living harbor a castaway could make for (not a lair)
int Game::castaway_harbor()
{
  History &h = worldmap->history;
  if (home_settlement < 0 || home_settlement >= h.settlements.size()) return -1;
  Point from = h.settlements[home_settlement].pos;
  int best = -1, best_d = 9999;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &st = h.settlements[s];
    if (st.state != SETTLEMENT_ALIVE || st.faction < 0 ||
        h.factions[st.faction].type == FACTION_BANDITS) continue;
    int d = rl_dist(st.pos, from);
    if (d < best_d) { best_d = d; best = s; }
  }
  return best;
}

// Wreckage along the tide line round a castaway: two logs, a little rope,
// rags, planks, something to eat and drink, a lighter.  With the trees on
// the island and the knife or hatchet you came with, enough for a raft.
void Game::castaway_wreck()
{
  const char* what[] = { "2 log", "2 rope", "6 rag", "3 wood plank", "2 water",
                         "2 beef jerky", "1 lighter" };
  std::vector<Tripoint> spots;
  for (int r = 1; r <= 6 && spots.size() < 14; r++) {
    for (int dx = -r; dx <= r; dx++) {
      for (int dy = -r; dy <= r; dy++) {
        if (abs(dx) != r && abs(dy) != r) continue;
        Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
        if (map->has_flag(TF_WATER, p) || map->move_cost(p.x, p.y, p.z) <= 0 ||
            map->furniture_at(p)) continue;
        spots.push_back(p);
      }
    }
  }
  if (spots.empty()) spots.push_back(player->pos);
  for (int i = 0; i < sizeof(what) / sizeof(what[0]); i++) {
    std::string n = what[i];
    size_t sp = n.find(' ');
    int count = atoi(n.substr(0, sp).c_str());
    Item_type* t = ITEM_TYPES.lookup_name(n.substr(sp + 1));
    if (!t) continue;
    Tripoint p = spots[rng(0, spots.size() - 1)];
    for (int c = 0; c < count; c++) {
      Item it(t);
      it.prep_for_generation();
      map->add_item(it, p);
    }
  }
}

// Snakeskin: the role you started as
bool Game::role_is(const char* name)
{
  int n = 0;
  const Start_role* roles = start_roles(home_kind(), n);
  return home_role >= 0 && home_role < n && std::string(roles[home_role].name) == name;
}
