#include "game.h"
bool tillable_terrain(const std::string &ter);   // farming.cpp
bool trap_terrain(const std::string &ter);       // traps.cpp
bool pit_ground(const std::string &ter);
#include "window.h"
#include "rng.h"
#include "item_type.h"
#include "files.h"
#include "skill.h"
#include <fstream>
#include <sstream>
#include <map>
#include <algorithm>
#include "mapgen.h"

void add_counted(std::vector<Item> &items, Item_type* it, int n);       // map.cpp
void drop_debris(const std::string &spec, std::vector<Item> &items, bool careful);

/* Snakeskin: crafting (&), construction (*) and the boat editor (B).
 *
 * Recipes and constructions are data (data/recipes.dat, constructions.dat):
 * tools, components, a skill, and time.  Tools and components can be in your
 * pack or on the ground right next to you.  Work is a timed activity that a
 * hostile coming into view interrupts; nothing is used up until it's done.
 *
 * The boat editor shows the deck as a grid (two cells abeam per tile of
 * length) and installs part items into it: cargo lockers, armor plates, gun
 * mounts, outboard motors, nets, lanterns, bunks, solar stills.  Away from a
 * shipyard you do it yourself (tools, skill, time); at a shipyard the yard
 * does it at once, for cash, and sells the parts.
 */

namespace {

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

std::string trim_s(const std::string &s)
{
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return "";
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

// "nails 10" -> ("nails", 10)
std::pair<std::string, int> name_count(const std::string &s)
{
  std::string t = trim_s(s);
  size_t sp = t.find_last_of(' ');
  if (sp != std::string::npos) {
    std::string tail = t.substr(sp + 1);
    bool digits = !tail.empty();
    for (int i = 0; i < tail.size(); i++) digits = digits && isdigit(tail[i]);
    if (digits) {
      return std::make_pair(trim_s(t.substr(0, sp)), atoi(tail.c_str()));
    }
  }
  return std::make_pair(t, 1);
}

std::vector<std::string> split_alts(const std::string &s)
{
  std::vector<std::string> ret;
  std::stringstream ss(s);
  std::string part;
  while (std::getline(ss, part, '|')) {
    part = trim_s(part);
    if (!part.empty()) ret.push_back(part);
  }
  return ret;
}

std::vector<Job> RECIPES, CONSTRUCTIONS;
bool jobs_loaded = false;

void load_jobs(const std::string &file, const std::string &tag,
               std::vector<Job> &out)
{
  std::ifstream in((DATA_DIR + "/" + file).c_str());
  std::string line;
  Job job;
  bool open = false;
  while (std::getline(in, line)) {
    std::string t = trim_s(line);
    if (t.empty() || t[0] == '#') continue;
    if (t == "done") {
      if (open) out.push_back(job);
      open = false;
      continue;
    }
    size_t colon = t.find(':');
    if (colon == std::string::npos) continue;
    std::string key = trim_s(t.substr(0, colon)), val = trim_s(t.substr(colon + 1));
    if (key == tag) {
      job = Job();
      job.name = val;
      open = true;
    } else if (!open) {
      continue;
    } else if (key == "category") {
      job.category = val;
    } else if (key == "result") {
      std::pair<std::string, int> nc = name_count(val);
      job.result = nc.first;
      job.result_count = nc.second;
    } else if (key == "time") {
      job.minutes = atoi(val.c_str());
    } else if (key == "skill") {
      std::pair<std::string, int> nc = name_count(val);
      Skill_type sk = lookup_skill_type(nc.first);
      if (sk != SKILL_NULL && nc.second > 0) job.skills.push_back(std::make_pair(sk, nc.second));
    } else if (key == "quality") {
      job.qualities.push_back(name_count(val));
    } else if (key == "practice") {
      std::vector<std::string> alts = split_alts(val);
      for (int i = 0; i < alts.size(); i++) {
        Skill_type sk = lookup_skill_type(alts[i]);
        if (sk != SKILL_NULL) job.trains.push_back(sk);
      }
    } else if (key == "near") {
      job.nears.push_back(split_alts(val));
    } else if (key == "tool") {
      job.tools.push_back(split_alts(val));
    } else if (key == "component") {
      std::vector<std::string> alts = split_alts(val);
      std::vector<std::pair<std::string, int> > group;
      for (int i = 0; i < alts.size(); i++) group.push_back(name_count(alts[i]));
      job.comps.push_back(group);
    } else if (key == "needs") {
      job.needs = val;
    } else if (key == "terrain") {
      job.terrain = val;
    } else if (key == "furniture") {
      job.furniture = val;
    } else if (key == "yields") {
      std::vector<std::string> parts = split_alts(val);   // a 2 | b 3: all
      for (int i = 0; i < parts.size(); i++) {
        job.yields.push_back(name_count(parts[i]));
      }
    }
  }
}

// Snakeskin: tool qualities (data/qualities.dat): what a tool is good for, and
// how good.  A hunting knife cuts at 2, a stone knife at 1.
std::map<std::string, std::map<std::string, int> > ITEM_QUALITIES;
std::map<std::string, std::string> QUALITY_NAMES;    // cutting -> "cutting edge"

void load_qualities()
{
  std::ifstream in((DATA_DIR + "/qualities.dat").c_str());
  std::string line, q;
  while (std::getline(in, line)) {
    std::string t = trim_s(line);
    if (t.empty() || t[0] == '#') continue;
    if (t == "done") {
      q = "";
      continue;
    }
    if (t.compare(0, 8, "quality:") == 0) {
      std::string rest = trim_s(t.substr(8));
      size_t bar = rest.find('|');
      q = trim_s(rest.substr(0, bar));
      QUALITY_NAMES[q] = bar == std::string::npos ? q : trim_s(rest.substr(bar + 1));
      continue;
    }
    if (q.empty()) continue;
    std::pair<std::string, int> nc = name_count(t);
    ITEM_QUALITIES[nc.first][q] = nc.second;
  }
}

void ensure_jobs()
{
  if (jobs_loaded) return;
  jobs_loaded = true;
  load_jobs("recipes.dat", "recipe", RECIPES);
  load_jobs("constructions.dat", "construction", CONSTRUCTIONS);
  load_qualities();
}

int item_quality(Item &it, const std::string &q)
{
  if (!it.is_real()) return 0;
  std::map<std::string, std::map<std::string, int> >::iterator f =
    ITEM_QUALITIES.find(it.get_name());
  if (f == ITEM_QUALITIES.end()) return 0;
  std::map<std::string, int>::iterator g = f->second.find(q);
  if (g == f->second.end()) return 0;
  int lv = g->second;
  if (it.wear >= 3) lv = std::max(1, lv - 1);     // Snakeskin: badly damaged tools
  return lv;
}

// Harder work teaches more: each level of skill asked adds a fifth
int job_xp(const Job &j, int base)
{
  int lv = 0;
  for (int k = 0; k < j.skills.size(); k++) lv += j.skills[k].second;
  return base + base * lv / 5 + lv * 2;
}

// Snakeskin: what a job teaches - its practice: line, else the skills it asks
// for, else what its category is about
void job_practice(Entity* who, const Job &j, int points)
{
  std::vector<Skill_type> sks = j.trains;
  if (sks.empty()) {
    for (int k = 0; k < j.skills.size(); k++) sks.push_back(j.skills[k].first);
  }
  if (sks.empty()) {
    const std::string &c = j.category;
    Skill_type sk = (c == "smithing") ? SKILL_MECHANICS :
                    (c == "medicine") ? SKILL_FIRST_AID :
                    (c == "food") ? SKILL_COOKING :
                    (c == "basics" || c == "primitive" || c == "clothes" ||
                     c == "leather") ? SKILL_SURVIVAL : SKILL_CONSTRUCTION;
    sks.push_back(sk);
  }
  for (int k = 0; k < sks.size(); k++) who->practice_skill(sks[k], points);
}

std::string quality_name(const std::string &q)
{
  std::map<std::string, std::string>::iterator f = QUALITY_NAMES.find(q);
  return f == QUALITY_NAMES.end() ? q : f->second;
}

// ---- What you have: your pack, your hands, and the ground next to you

int item_amount(Item &it, const std::string &name)
{
  if (it.is_rotten()) return 0;                 // Snakeskin: spoiled food is no ingredient
  if (!it.contents.empty() && it.contents[0].is_rotten()) return 0;
  if (it.get_name() == name) {
    if (it.get_item_class() == ITEM_CLASS_AMMO) return std::max(1, it.charges);
    return std::max(1, it.count);
  }
// In a bottle or a bag: count the portions inside (two drinks of water)
  if (!it.contents.empty() && it.contents[0].get_name() == name) {
    return std::max(1, it.contents[0].charges);
  }
  return 0;
}

} // namespace

// Snakeskin: is this a tool with qualities? (item condition, item.cpp)
bool item_has_qualities(const std::string &name)
{
  return ITEM_QUALITIES.count(name) > 0;
}

int Game::have_amount(const std::string &name)
{
  int n = 0;
  for (int i = 0; i < player->inventory.size(); i++) {
    n += item_amount(player->inventory[i], name);
  }
  if (player->weapon.is_real()) n += item_amount(player->weapon, name);
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tile* t = map->get_tile(player->pos.x + dx, player->pos.y + dy,
                              player->pos.z);
      if (!t) continue;
      for (int i = 0; i < t->items.size(); i++) {
        n += item_amount(t->items[i], name);
      }
    }
  }
  return n;
}

// The best level of a tool quality among what you carry, wield, or have on
// the ground next to you
int Game::best_quality(const std::string &quality, std::string *which)
{
  ensure_jobs();
  int best = 0;
  std::string name;
  for (int i = 0; i < player->inventory.size(); i++) {
    int q = item_quality(player->inventory[i], quality);
    if (q > best) { best = q; name = player->inventory[i].get_name(); }
  }
  int q = item_quality(player->weapon, quality);
  if (q > best) { best = q; name = player->weapon.get_name(); }
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tile* t = map->get_tile(player->pos.x + dx, player->pos.y + dy, player->pos.z);
      if (!t) continue;
      for (int i = 0; i < t->items.size(); i++) {
        int q = item_quality(t->items[i], quality);
        if (q > best) { best = q; name = t->items[i].get_name(); }
      }
    }
  }
  if (which) *which = name;
  return best;
}

// Are you standing by one of these?  "fire": any lit hearth or open fire;
// "lit forge": a forge with a fire in it; else terrain or furniture by name
bool Game::near_station(const std::string &what)
{
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tripoint p(player->pos.x + dx, player->pos.y + dy, player->pos.z);
      Tile* t = map->get_tile(p);
      if (!t) continue;
      std::string ter = t->terrain ? t->terrain->name : "";
      std::string furn = t->furniture.is_real() ? t->furniture.get_name() : "";
      bool fire = t->field.is_valid() && t->field.type &&
                  (t->field.type->name == "hearth fire" || t->field.type->name == "fire");
      if (what == "fire" && fire) return true;
      if (what == "sea water") return near_sea_water();      // Snakeskin: curing.cpp
      if (what == "lit forge" && ter == "forge" && fire) return true;
      if (what == ter || what == furn) return true;
    }
  }
  return false;
}

namespace {

// Snakeskin: the oldest food used up by the last job (0..1), so what's made of
// it is as old (salting meat that's on the turn doesn't make it fresh)
float TAKEN_ROT = 0;

// Use up n of something from a list of items; returns how many are left
int take_from(std::vector<Item> &items, const std::string &name, int n)
{
  for (int i = items.size() - 1; i >= 0 && n > 0; i--) {
    Item &it = items[i];
    int have = item_amount(it, name);
    if (have == 0) continue;
    TAKEN_ROT = std::max(TAKEN_ROT, it.rot_fraction());
    if (!it.contents.empty()) TAKEN_ROT = std::max(TAKEN_ROT, it.contents[0].rot_fraction());
    if (it.get_name() == name && it.get_item_class() == ITEM_CLASS_AMMO &&
        it.charges > n) {
      it.charges -= n;
      return 0;
    }
    if (it.get_name() == name && it.count > n) {
      it.count -= n;
      return 0;
    }
// Out of a container: take portions, and leave you the bottle or bag
    if (it.get_name() != name) {
      Item &in = it.contents[0];
      if (in.charges > n) {
        in.charges -= n;
        return 0;
      }
      n -= have;
      it.contents.clear();
      continue;
    }
    n -= have;
    items.erase(items.begin() + i);
  }
  return n;
}

} // namespace

void Game::use_amount(const std::string &name, int n)
{
  n = take_from(player->inventory, name, n);
  for (int dx = -1; dx <= 1 && n > 0; dx++) {
    for (int dy = -1; dy <= 1 && n > 0; dy++) {
      Tile* t = map->get_tile(player->pos.x + dx, player->pos.y + dy,
                              player->pos.z);
      if (t) n = take_from(t->items, name, n);
    }
  }
}

// Can you do this job?  Lines describing each requirement go in `lines`.
bool Game::job_ready(const Job &job, std::vector<std::string> *lines)
{
  bool ok = true;
  for (int k = 0; k < job.skills.size(); k++) {
    Skill_type sk = job.skills[k].first;
    int need = job.skills[k].second;
    int lv = player->skills.get_level(sk);
    bool good = lv >= need;
    ok = ok && good;
    if (lines) lines->push_back(std::string(good ? "<c=ltgreen>" : "<c=ltred>") +
                                "Skill: " + skill_type_user_name(sk) +
                                " " + num(need) + " (you: " + num(lv) + ")<c=/>");
  }
  for (int k = 0; k < job.qualities.size(); k++) {
    std::string which;
    int need = job.qualities[k].second;
    int lv = best_quality(job.qualities[k].first, &which);
    bool good = lv >= need;
    ok = ok && good;
    if (lines) {
      std::string have = lv > 0 ? " (your best: " + which + ", " + num(lv) + ")" :
                                  " (you have none)";
      lines->push_back(std::string(good ? "" : "<c=ltred>*<c=/> ") + "Tool: " +
                       std::string(good ? "<c=ltgreen>" : "<c=ltgray>") +
                       quality_name(job.qualities[k].first) + " " + num(need) +
                       "<c=/>" + have);
    }
  }
  for (int g = 0; g < job.nears.size(); g++) {
    bool good = false;
    std::string text;
    for (int k = 0; k < job.nears[g].size(); k++) {
      bool has = near_station(job.nears[g][k]);
      good = good || has;
      std::string n = job.nears[g][k] == "fire" ? "a lit fire" :
                      job.nears[g][k] == "lit forge" ? "a lit forge" :
                      job.nears[g][k] == "sea water" ? "the sea" :
                      "a " + job.nears[g][k];
      text += (k ? " or " : "") + std::string(has ? "<c=ltgreen>" : "<c=ltgray>") +
              n + "<c=/>";
    }
    ok = ok && good;
    if (lines) lines->push_back(std::string(good ? "" : "<c=ltred>*<c=/> ") +
                                "Beside: " + text);
  }
  for (int g = 0; g < job.tools.size(); g++) {
    bool good = false;
    std::string text;
    for (int k = 0; k < job.tools[g].size(); k++) {
      bool has = have_amount(job.tools[g][k]) > 0;
      good = good || has;
      text += (k ? " or " : "") + std::string(has ? "<c=ltgreen>" : "<c=ltgray>") +
              job.tools[g][k] + "<c=/>";
    }
    ok = ok && good;
    if (lines) lines->push_back(std::string(good ? "" : "<c=ltred>*<c=/> ") +
                                "Tool: " + text);
  }
  for (int g = 0; g < job.comps.size(); g++) {
    bool good = false;
    std::string text;
    for (int k = 0; k < job.comps[g].size(); k++) {
      const std::pair<std::string, int> &c = job.comps[g][k];
      int have = have_amount(c.first);
      bool has = have >= c.second;
      good = good || has;
      text += (k ? " or " : "") + std::string(has ? "<c=ltgreen>" : "<c=ltgray>") +
              num(c.second) + " " + c.first + " (" + num(have) + ")<c=/>";
    }
    ok = ok && good;
    if (lines) lines->push_back(std::string(good ? "" : "<c=ltred>*<c=/> ") +
                                "Uses: " + text);
  }
  return ok;
}

void Game::use_job_components(const Job &job)
{
  for (int g = 0; g < job.comps.size(); g++) {
    for (int k = 0; k < job.comps[g].size(); k++) {
      const std::pair<std::string, int> &c = job.comps[g][k];
      if (have_amount(c.first) >= c.second) {
        use_amount(c.first, c.second);
        break;
      }
    }
  }
}

// Does the target square suit this construction?
bool Game::site_ok(const Job &job, Tripoint p, std::string &why)
{
  Tile* t = map->get_tile(p);
  if (!t || !t->terrain) {
    why = "There's nothing there to build on.";
    return false;
  }
  std::string ter = t->terrain->name;
  if (entities.entity_at(p)) {
    why = "Someone's in the way.";
    return false;
  }
  if (boat_occupies(p)) {
    why = "Your boat's in the way.";
    return false;
  }
  if (trap_terrain(ter)) {                   // Snakeskin: traps.cpp
    why = "One of your traps is there.";
    return false;
  }
  if (job.needs == "raft") {
    if (boat.exists) {
      why = "You've a boat already.";
      return false;
    }
    if (!map->has_flag(TF_WATER, p) || ter == "wooden pier") {
      why = "A raft is lashed together at the water's edge.";
      return false;
    }
    return true;
  }
  if (job.needs == "water") {
    if (!map->has_flag(TF_WATER, p) || ter == "wooden pier") {
      why = "A pier goes out over water.";
      return false;
    }
    return true;
  }
  if (job.needs == "window") {
    if (ter.find("window") == std::string::npos) {
      why = "That needs a window.";
      return false;
    }
    return true;
  }
  if (job.needs == "door_frame") {
    if (ter != "door frame" && ter != "broken door" && ter != "open broken door") {
      why = "That needs an empty door frame.";
      return false;
    }
    return true;
  }
  if (job.needs == "tree") {
    if (!is_tree_name(ter)) {
      why = "That needs a tree.";
      return false;
    }
    return true;
  }
// Snakeskin: more things to build on, or take apart
  if (job.needs == "shallows") {
    if (ter != "shallow water" && ter != "shallow salt water" &&
        ter != "seeping water") {
      why = "That needs shallow water to fill in.";
      return false;
    }
    return true;
  }
  if (job.needs == "window_frame") {
    if (ter != "window frame") {
      why = "That needs an empty window frame.";
      return false;
    }
    return true;
  }
  if (job.needs == "door") {
    if (ter != "closed door" && ter != "open door") {
      why = "That needs a door.";
      return false;
    }
    return true;
  }
  if (job.needs == "brush") {
    if (ter != "underbrush" && ter != "blueberry bush" && ter != "tall grass" &&
        ter != "heather" && ter != "dry grass") {
      why = "That needs brush or tall grass.";
      return false;
    }
    return true;
  }
  if (job.needs == "boulder") {
    if (ter != "boulder") {
      why = "That needs a boulder.";
      return false;
    }
    return true;
  }
  if (job.needs == "stone_wall") {
    if (ter != "stone wall" && ter != "short stone wall") {
      why = "That needs a stone wall.";
      return false;
    }
    return true;
  }
  if (job.needs == "wood_floor") {
    if (ter != "wood floor" && ter != "floor") {
      why = "That needs a plank floor.";
      return false;
    }
    if (t->furniture.is_real() || !t->items.empty()) {
      why = "Clear that floor first.";
      return false;
    }
    return true;
  }
  if (job.needs == "wood_wall") {
    if (ter != "wood wall" && ter != "short wood wall" &&
        ter != "stockade fence" && ter != "picket fence") {
      why = "That needs a wooden wall or fence.";
      return false;
    }
    return true;
  }
  if (job.needs == "appliance") {             // Snakeskin: wiring to strip out
    std::string ter = t->terrain ? t->terrain->name : "";
    if (ter != "fridge" && ter != "display fridge" && ter != "broken display fridge" &&
        ter != "snack machine" && ter != "broken snack machine" && ter != "machinery") {
      why = "That needs a fridge, a vending machine or machinery.";
      return false;
    }
    return true;
  }
  if (job.needs == "deconstruct") {
    int minutes;
    std::string tool;
    if (!deconstruct_need(p, minutes, tool)) {
      why = "There's nothing there to take apart.";
      return false;
    }
    if (!tool.empty()) {
      why = "You'd need " + tool + " to take that apart.";
      return false;
    }
    return true;
  }
  if (job.needs == "wood_furniture") {
    std::string f = t->furniture.is_real() ? t->furniture.get_name() : "";
    if (f != "crate" && f != "tall crate" && f != "open crate" && f != "open tall crate" &&
        f != "table" && f != "wood chair" &&
        f != "bench" && f != "desk" && f != "stool" && f != "floating crate") {
      why = "That needs wooden furniture to break up.";
      return false;
    }
    return true;
  }
// Snakeskin: digging down and out (z-levels).  The level below starts solid.
  if (job.needs == "dig_soil" || job.needs == "dig_rock") {
    bool rock = job.needs == "dig_rock";
    if (p.z != (rock ? -1 : 0)) {
      why = rock ? "Rock lies under the soil - dig down to it first." :
                   "You dig down from the ground.";
      return false;
    }
    if (map->has_flag(TF_WATER, p) || !map->has_flag(TF_FLOOR, p) ||
        map->has_flag(TF_STAIRS_UP, p) || map->has_flag(TF_STAIRS_DOWN, p) ||
        t->furniture.is_real() || map->move_cost(p) == 0 ||
        ter.find("pier") != std::string::npos || ter == "hole") {
      why = "You need clear, open ground for that.";
      return false;
    }
    if (!t->items.empty()) {
      why = "Clear the things off that square first.";
      return false;
    }
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        if (map->has_flag(TF_WATER, p.x + dx, p.y + dy, p.z)) {
          why = "Too near the water - it would flood.";
          return false;
        }
      }
    }
    Tripoint foot(p.x, p.y, p.z - 1);
    Tile* below = map->get_tile(foot);
    std::string bn = below && below->terrain ? below->terrain->name : "";
    if (bn != "packed earth" && bn != "solid rock" && bn != "earth floor" &&
        bn != "rock floor") {
      why = bn == "buried stone" ? "A stone lies just under the ground there." :
            bn == "root-bound earth" ? "Roots - too thick to dig down through." :
                                       "You can't dig down there.";
      return false;
    }
    if (dig_floods(foot)) {
      why = "Too near the water - it would flood.";
      return false;
    }
    return true;
  }
  if (job.needs == "earth" || job.needs == "rock") {
    if (ter != (job.needs == "earth" ? "packed earth" : "solid rock")) {
      why = job.needs == "earth" ? "That needs packed earth to dig." :
                                   "That needs solid rock to cut.";
      return false;
    }
    return true;
  }
  if (job.needs == "steps_down") {
    if (ter != "dug steps down") {
      why = "That goes over steps you've dug.";
      return false;
    }
    if (!t->items.empty()) {
      why = "Clear the things off the steps first.";
      return false;
    }
    return true;
  }
  if (job.needs == "dig_up" || job.needs == "dig_up_rock") {   // Snakeskin
    bool rock = job.needs == "dig_up_rock";
    if (p.z != (rock ? -2 : -1)) {
      why = rock ? "You cut up through the rock from the caves." :
                   "You dig up from a tunnel just under the ground.";
      return false;
    }
    if (rock ? (ter != "solid rock" && ter != "rock floor" && ter != "cave floor") :
               (ter != "packed earth" && ter != "earth floor")) {
      why = rock ? "That needs rock to cut steps into." : "That needs earth to dig steps into.";
      return false;
    }
    if (t->furniture.is_real() || !t->items.empty()) {
      why = "Clear that square first.";
      return false;
    }
    if (dig_floods(p)) {
      why = "Too near the water - it would flood.";
      return false;
    }
    return surface_kind(Tripoint(p.x, p.y, p.z + 1), why) > 0;
  }
  if (job.needs == "iron vein" || job.needs == "coal seam" ||   // Snakeskin
      job.needs == "gem pocket" || job.needs == "buried stone" ||
      job.needs == "root-bound earth") {
    if (ter != job.needs) {
      why = std::string("That needs ") + (job.needs == "iron vein" ? "a vein of iron" :
            job.needs == "coal seam" ? "a seam of coal" :
            job.needs == "buried stone" ? "a stone in the earth" :
            job.needs == "root-bound earth" ? "earth bound with roots" : "glittering rock") + ".";
      return false;
    }
    return true;
  }
  if (job.needs == "soil") {                 // Snakeskin: a plot to farm
    if (p.z != 0 || map->has_flag(TF_INDOORS, p) || !tillable_terrain(ter) ||
        t->furniture.is_real() || !t->items.empty()) {
      why = "That needs open soil, clear of things - grass or bare earth, outdoors.";
      return false;
    }
    return true;
  }
  if (job.needs == "open_sky") {             // Snakeskin: a rain barrel wants the sky
    if (p.z < 0 || map->has_flag(TF_INDOORS, p) || map->has_flag(TF_WATER, p) ||
        !map->has_flag(TF_FLOOR, p) || t->furniture.is_real() || !t->items.empty() ||
        map->move_cost(p.x, p.y) == 0) {
      why = "A rain barrel needs clear ground under the open sky.";
      return false;
    }
    return true;
  }
  if (job.needs == "pit_site") {             // Snakeskin: a trap pit (traps.cpp)
    if (p.z > 0) {
      why = "There's a room under this floor, not earth.";
      return false;
    }
    if (ter == "hole") return true;
    if (map->has_flag(TF_INDOORS, p) || map->has_flag(TF_WATER, p) || !pit_ground(ter) ||
        t->furniture.is_real() || map->has_flag(TF_STAIRS_UP, p) ||
        map->has_flag(TF_STAIRS_DOWN, p)) {
      why = "That needs open soil to dig in, or a pit.";
      return false;
    }
    return true;
  }
  if (job.needs == "by_tree") {              // Snakeskin: rigged from a tree (traps.cpp)
    bool tree = false;
    for (int dx = -1; dx <= 1 && !tree; dx++) {
      for (int dy = -1; dy <= 1 && !tree; dy++) {
        if ((dx || dy) && is_tree_name(map->get_name(p.x + dx, p.y + dy, p.z))) tree = true;
      }
    }
    if (!tree) {
      why = "That has to be rigged beside a tree.";
      return false;
    }
  }
  if (job.needs == "hole" || job.needs == "rubble") {
    if (ter != job.needs) {
      why = "That needs " + std::string(job.needs == "hole" ? "a pit" : "rubble") +
            ".";
      return false;
    }
    return true;
  }
// ground: open floor, not water, nothing on it
  if (p.z > 0 && (job.terrain == "hole" || job.terrain == "dirt mound")) {
    why = "There's a room under this floor, not earth.";
    return false;
  }
  if (map->has_flag(TF_WATER, p) || !map->has_flag(TF_FLOOR, p) ||
      t->furniture.is_real() || map->move_cost(p.x, p.y) == 0) {
    why = "You need clear, open ground for that.";
    return false;
  }
// Things lying there only get in the way of something solid
  if (!t->items.empty() && (job.terrain.find("wall") != std::string::npos ||
                            job.terrain.find("fence") != std::string::npos ||
                            job.terrain == "closed door")) {
    why = "Clear the things off that square first.";
    return false;
  }
  return true;
}

// ---- Menus

// A list of jobs on the left, the one under the cursor on the right.
// Returns the chosen index, or -1.
int Game::job_menu(const std::string &title, std::vector<Job> &jobs)
{
  extern int TERM_COLS, TERM_ROWS;
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  int sel = 0, top = 0;
  int list_w = 40, rows = TERM_ROWS - 5;
// Snakeskin: categories along the top (left/right or Tab), "all" first
  std::vector<std::string> cats;
  cats.push_back("all");
  for (int i = 0; i < jobs.size(); i++) {
    if (std::find(cats.begin(), cats.end(), jobs[i].category) == cats.end() &&
        !jobs[i].category.empty()) {
      cats.push_back(jobs[i].category);
    }
  }
  static std::map<std::string, int> last_cat;     // per menu
  int cat = last_cat.count(title) ? last_cat[title] : 0;
  if (cat >= (int)cats.size()) cat = 0;
  bool ready_only = false;
  std::string filter;                    // Snakeskin: / searches by name
  while (true) {
    std::vector<int> shown;
    for (int i = 0; i < jobs.size(); i++) {
      if (cat != 0 && filter.empty() && jobs[i].category != cats[cat]) continue;
      if (ready_only && !job_ready(jobs[i], NULL)) continue;
      if (!filter.empty()) {
        std::string n = jobs[i].name + " " + jobs[i].result + " " + jobs[i].category;
        for (size_t c = 0; c < n.size(); c++) n[c] = tolower(n[c]);
        if (n.find(filter) == std::string::npos) continue;
      }
      shown.push_back(i);
    }
    if (sel >= (int)shown.size()) sel = std::max(0, (int)shown.size() - 1);
    w.clear();
    w.putstr_n(1, 0, c_ltblue, c_black, 20, "%s", title.c_str());
    int cx = 11;
    for (int c = 0; c < cats.size(); c++) {
      std::string label = cats[c];
      if (cx + (int)label.size() + 2 >= TERM_COLS) break;
      w.putstr_n(cx, 0, c == cat ? c_black : c_ltgray, c == cat ? c_ltblue : c_black,
                 label.size() + 2, " %s ", label.c_str());
      cx += label.size() + 3;
    }
    if (ready_only) {
      w.putstr_n(1, 1, c_ltgreen, c_black, 30, "%s", "(only what you can do now)");
    }
    if (!filter.empty()) {
      w.putstr_n(ready_only ? 28 : 1, 1, c_yellow, c_black, 38, "search: %s", filter.c_str());
    }
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    if (shown.empty()) {
      w.putstr_n(1, 3, c_dkgray, c_black, list_w - 2, "%s", "Nothing here.");
    }
    for (int r = top; r < shown.size() && r < top + rows; r++) {
      int i = shown[r];
      bool ready = job_ready(jobs[i], NULL);
      nc_color col = (r == sel) ? (ready ? c_white : c_ltgray) :
                                  (ready ? c_ltgreen : c_dkgray);
      std::string label = jobs[i].name;
      if (cat == 0 && !jobs[i].category.empty()) {
        std::string cn = jobs[i].category;
        if (cn.size() < 10) cn += std::string(10 - cn.size(), ' ');
        label = cn.substr(0, 10) + " " + label;
      }
      if (r == sel) {                   // Snakeskin: a highlight bar
        std::string t = "> " + label;
        t.resize(std::max(0, list_w - 2), ' ');
        w.putstr_raw(1, 3 + r - top, c_black, ready ? c_ltgreen : c_ltgray, t);
      } else {
        w.putstr_n(1, 3 + r - top, col, c_black, list_w - 2, "%s%s", "  ", label.c_str());
      }
    }
    for (int y = 1; y < TERM_ROWS - 1; y++) {
      w.putch(list_w, y, c_dkgray, c_black, LINE_XOXO);
    }
    if (!shown.empty()) {
      Job &j = jobs[shown[sel]];
      int x = list_w + 2, y = 2, wd = TERM_COLS - x - 1;
      w.putstr_n(x, y++, c_white, c_black, wd, "%s", j.name.c_str());
      y++;
      if (!j.result.empty()) {
        w.putstr_n(x, y++, c_ltgray, c_black, wd, "Makes: %d %s",
                   j.result_count, j.result.c_str());
      }
      if (!j.terrain.empty() || !j.furniture.empty() || !j.yields.empty() ||
          j.needs == "raft") {
        std::string on = j.needs == "water" || j.needs == "raft" ? "over water" :
                         j.needs == "window" ? "on a window" :
                         j.needs == "door_frame" ? "in a door frame" :
                         j.needs == "hole" ? "on a pit" :
                         j.needs == "rubble" ? "on rubble" :
                         j.needs == "tree" ? "on a tree" :
                         j.needs == "wood_wall" ? "on a wooden wall or fence" :
                         j.needs == "wood_furniture" ? "on wooden furniture" :
                         j.needs == "deconstruct" ? "on a wall, fence, fitting or furniture" :
                         j.needs == "appliance" ? "on a fridge or machine" :
                         j.needs == "shallows" ? "in shallow water" :
                         j.needs == "window_frame" ? "in a window frame" :
                         j.needs == "door" ? "on a door" :
                         j.needs == "brush" ? "on brush" :
                         j.needs == "boulder" ? "on a boulder" :
                         j.needs == "stone_wall" ? "on a stone wall" :
                         j.needs == "wood_floor" ? "on a plank floor" :
                         j.needs == "earth" ? "on packed earth, below ground" :
                         j.needs == "rock" ? "on solid rock, below ground" :
                         j.needs == "dig_rock" ? "on a floor below ground" :
                         j.needs == "steps_down" ? "on dug steps" :
                         j.needs == "iron vein" ? "on a vein of iron" :
                         j.needs == "coal seam" ? "on a seam of coal" :
                         j.needs == "gem pocket" ? "on glittering rock" :
                         j.needs == "buried stone" ? "on a stone in the earth" :
                         j.needs == "root-bound earth" ? "on roots in the earth" :
                         j.needs == "dig_up" ? "on earth, below ground" :
                         j.needs == "dig_up_rock" ? "on rock, in the caves" :
                         j.needs == "pit_site" ? "on open soil, or in a pit" :
                         j.needs == "by_tree" ? "on open ground beside a tree" :
                         j.needs == "soil" ? "on open soil, outdoors" :
                                                       "on open ground";
        std::string res = j.needs == "raft" ? "a raft of your own" :
                          j.needs == "deconstruct" ? "what it was made of" :
                          !j.terrain.empty() ? j.terrain :
                          !j.furniture.empty() ? j.furniture : "cleared";
        w.putstr_n(x, y++, c_ltgray, c_black, wd, "Where: %s   Leaves: %s",
                   on.c_str(), res.c_str());
        if (!j.yields.empty()) {
          std::string g;
          for (int k = 0; k < j.yields.size(); k++) {
            g += (k ? ", " : "") + num(j.yields[k].second) + " " +
                 j.yields[k].first;
          }
          w.putstr_n(x, y++, c_ltgreen, c_black, wd, "Gives: %s", g.c_str());
        }
      }
      w.putstr_n(x, y++, c_ltgray, c_black, wd, "Time: %d minutes", j.minutes);
      y++;
      std::vector<std::string> lines;
      bool ready = job_ready(j, &lines);
// Long lists of alternatives wrap at their "or"s (colour tags don't count)
      for (int i = 0; i < lines.size(); i++) {
        std::string rest = lines[i], cur;
        while (true) {
          size_t cut = rest.find(" or ");
          std::string piece = cut == std::string::npos ? rest : rest.substr(0, cut + 4);
          std::string test = cur + piece, plain;
          for (size_t c = 0; c < test.size(); c++) {
            if (test[c] == '<' && test.compare(c, 3, "<c=") == 0) {
              size_t e = test.find('>', c);
              if (e != std::string::npos) { c = e; continue; }
            }
            plain += test[c];
          }
          if (!cur.empty() && (int)plain.size() > wd) {
            w.putstr_n(x, y++, c_ltgray, c_black, wd, "%s", cur.c_str());
            cur = "      " + piece;
          } else {
            cur = test;
          }
          if (cut == std::string::npos) break;
          rest = rest.substr(cut + 4);
        }
        w.putstr_n(x, y++, c_ltgray, c_black, wd, "%s", cur.c_str());
      }
      y++;
      w.putstr_n(x, y, ready ? c_ltgreen : c_ltred, c_black, wd, "%s",
                 ready ? "You can do this. Enter to start." :
                         "You're missing something (marked *).");
    }
    w.putstr_n(1, TERM_ROWS - 1, c_dkgray, c_black, TERM_COLS - 2, "%s",
               "up/down: choose   left/right or Tab: category   r: only what you can do"
               "   /: search   Enter: do it   Esc: back");
    w.refresh();
    long ch = input();
    if (ch == '/') {
      std::string f = string_input_popup("Search for:");
      for (size_t c = 0; c < f.size(); c++) f[c] = tolower(f[c]);
      filter = f;
      sel = top = 0;
      continue;
    }
    if (ch == KEY_ESC && !filter.empty()) {    // Esc clears the search first
      filter = "";
      sel = top = 0;
      continue;
    }
    if (ch == KEY_ESC || ch == 'q') return -1;
    if (ch == '\n' && !shown.empty()) return shown[sel];
    if (ch == 'r') {
      ready_only = !ready_only;
      sel = top = 0;
      continue;
    }
    Point p = input_direction(ch);
    if (ch == '\t' || ch == KEY_RIGHT || p.x == 1) {
      cat = (cat + 1) % cats.size();
      sel = top = 0;
      last_cat[title] = cat;
      continue;
    }
    if (ch == KEY_LEFT || p.x == -1) {
      cat = (cat + cats.size() - 1) % cats.size();
      sel = top = 0;
      last_cat[title] = cat;
      continue;
    }
    int n = shown.size();               // Snakeskin: the ends wrap round
    if (n > 0 && (ch == KEY_DOWN || p.y == 1)) sel = (sel + 1) % n;
    if (n > 0 && (ch == KEY_UP || p.y == -1)) sel = (sel + n - 1) % n;
  }
}

void Game::start_work(int kind, int index, Tripoint target, int cell,
                      std::string part, int minutes, const std::string &what)
{
  work.kind = kind;
  work.index = index;
  work.target = target;
  work.cell = cell;
  work.part = part;
  work.what = what;
  int speed = std::max(10, player->get_speed());
  extern bool SCRIPT_QUICK_WORK;     // testmode.cpp {quickwork:1}
  int full = MINUTES(minutes) * 100 * 100 / speed;
  if (kind == WORK_FISH) {                 // nobody knows how long it takes
    paused_left = 0;
    player->set_activity(PLAYER_ACTIVITY_WORK, SCRIPT_QUICK_WORK ? 1 : full);
    add_msg("You cast your line.");
    return;
  }
// Snakeskin: the same job, broken off earlier, goes on from where it stopped
  if (paused_left > 0 && paused_left < full && paused_work.kind == kind &&
      paused_work.index == index && paused_work.cell == cell &&
      paused_work.part == part && paused_at == to_absolute(target)) {
    player->set_activity(PLAYER_ACTIVITY_WORK, SCRIPT_QUICK_WORK ? 1 : paused_left);
    int left = std::max(1, (int)((long long)minutes * paused_left / full));
    add_msg("You go back to %s. (%d of %d minutes left)", what.c_str(), left, minutes);
    return;
  }
  paused_left = 0;
  player->set_activity(PLAYER_ACTIVITY_WORK, SCRIPT_QUICK_WORK ? 1 : full);
  add_msg(kind == WORK_BUILD ? "You set to work: %s. (%d minutes)" :
                               "You start %s. (%d minutes)", what.c_str(), minutes);
}

void Game::crafting_menu()
{
  ensure_jobs();
  if (RECIPES.empty()) {
    add_msg("No recipes (data/recipes.dat is missing).");
    return;
  }
  int i = job_menu("CRAFTING", RECIPES);
  erase();
  if (i == -1) return;
  if (!job_ready(RECIPES[i], NULL)) {
    add_msg("You don't have what you need to make %s.", RECIPES[i].name.c_str());
    return;
  }
  if (!fire_lasts(RECIPES[i])) return;
  start_work(WORK_CRAFT, i, player->pos, -1, "", RECIPES[i].minutes,
             "making " + RECIPES[i].name);
}

// Work beside a fire needs the fire to outlast it: say so before you start,
// not when it goes out under you
bool Game::fire_lasts(const Job &job)
{
  for (int g = 0; g < job.nears.size(); g++) {
    bool want_fire = false, forge = false;
    for (int k = 0; k < job.nears[g].size(); k++) {
      if (job.nears[g][k] == "fire") want_fire = true;
      if (job.nears[g][k] == "lit forge") want_fire = forge = true;
    }
    if (!want_fire) continue;
    int best = 0;
    std::string where = "fire";
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        Tile* t = map->get_tile(player->pos.x + dx, player->pos.y + dy, player->pos.z);
        if (!t || !t->field.is_valid() || !t->field.type) continue;
        const std::string &fn = t->field.type->name;
        if (fn != "hearth fire" && fn != "fire") continue;
        std::string ter = t->terrain ? t->terrain->name : "";
        if (forge && ter != "forge") continue;
        if (t->field.get_full_duration() > best) {
          best = t->field.get_full_duration();
          where = ter.empty() || fn == "fire" ? "fire" : ter;
        }
      }
    }
    if (best < MINUTES(job.minutes)) {
      add_msg("The %s won't burn long enough for that (%d minutes left, %d needed).",
              where.c_str(), best / MINUTES(1), job.minutes);
      return false;
    }
  }
  return true;
}

void Game::construction_menu()
{
  ensure_jobs();
  if (CONSTRUCTIONS.empty()) {
    add_msg("Nothing to build (data/constructions.dat is missing).");
    return;
  }
  int i = job_menu("CONSTRUCTION", CONSTRUCTIONS);
  erase();
  if (i == -1) return;
  Job &j = CONSTRUCTIONS[i];
  if (!job_ready(j, NULL)) {
    add_msg("You don't have what you need for %s.", j.name.c_str());
    return;
  }
  if (!fire_lasts(j)) return;
  Point dir = ask_direction("Build " + j.name + " where?");
  if (dir.x == -2 || (dir.x == 0 && dir.y == 0 && j.needs != "hole")) {
    return;
  }
  Tripoint p = player->pos + dir;
  std::string why;
  if (!site_ok(j, p, why)) {
    add_msg("%s", why.c_str());
    return;
  }
  if (j.needs == "deconstruct") {
    int minutes = j.minutes;
    std::string tool;
    deconstruct_need(p, minutes, tool);
    Tile* tt = map->get_tile(p);
    std::string what = (tt && tt->furniture.is_real()) ? tt->furniture.get_name() :
                       (tt && tt->terrain) ? tt->terrain->name : std::string("thing");
    start_work(WORK_BUILD, i, p, -1, "", minutes, "taking apart the " + what);
    return;
  }
  start_work(WORK_BUILD, i, p, -1, "", j.minutes, j.name);
}

// The work's done (or should be): check again, use things up, make the thing
void Game::finish_work()
{
  ensure_jobs();
  if (work.kind == WORK_CRAFT && work.index >= 0 && work.index < RECIPES.size()) {
    Job &j = RECIPES[work.index];
    std::vector<std::string> lines;
    if (!job_ready(j, &lines)) {
// Say what's missing: the first line job_ready marked (colour tags stripped)
      std::string miss;
      for (int k = 0; k < lines.size() && miss.empty(); k++) {
        if (lines[k].find("*<c=/>") == std::string::npos &&
            lines[k].compare(0, 9, "<c=ltred>") != 0) continue;
        for (size_t c = 0; c < lines[k].size(); c++) {
          if (lines[k][c] == '<') {
            size_t e = lines[k].find('>', c);
            if (e != std::string::npos) { c = e; continue; }
          }
          miss += lines[k][c];
        }
      }
      size_t a = miss.find_first_not_of(" *");
      miss = a == std::string::npos ? "" : miss.substr(a);
      add_msg("You can't finish %s - %s", j.name.c_str(),
              miss.empty() ? "something you needed is gone." : ("missing " + miss + ".").c_str());
      return;
    }
    TAKEN_ROT = 0;
    use_job_components(j);
    Item_type* type = ITEM_TYPES.lookup_name(j.result);
    if (!type) {
      add_msg("(No such item: %s)", j.result.c_str());
      return;
    }
    int dropped = 0;
    for (int k = 0; k < j.result_count; k++) {
      Item it(type);
      if (it.perishable()) {               // Snakeskin: as old as what went into it
        it.set_rot_fraction(std::min(0.95f, TAKEN_ROT));
        it.rot_turn = time.get_turn();
      }
      it.prep_for_generation();
      if (!player->add_item(it)) {
        map->add_item(it, player->pos);
        dropped++;
      }
    }
    add_msg("<c=ltgreen>You finish %s.%s<c=/>", work.what.c_str(),
            dropped ? " Some of it goes at your feet." : "");
    job_practice(player, j, job_xp(j, 4 + j.minutes / 5));
  } else if (work.kind == WORK_BUILD && work.index >= 0 &&
             work.index < CONSTRUCTIONS.size()) {
    Job &j = CONSTRUCTIONS[work.index];
    std::string why;
    if (!job_ready(j, NULL) || !site_ok(j, work.target, why)) {
      add_msg("You can't finish %s. %s", j.name.c_str(), why.c_str());
      return;
    }
    use_job_components(j);
    if (j.needs == "raft") {
      launch_raft(work.target);
      job_practice(player, j, job_xp(j, 4 + j.minutes / 5));
      return;
    }
    Tile* t = map->get_tile(work.target);
// Snakeskin: steps down come out on steps up at the foot; digging out near
// water lets it in
    bool flooded = (j.needs == "earth" || j.needs == "rock") &&
                   dig_floods(work.target);
    if (j.needs == "dig_up" || j.needs == "dig_up_rock") {
      break_through_above(work.target);
    }
    if (work.target.z == 0 && (j.needs == "dig_soil" || j.terrain.find("pit") != std::string::npos ||
                               j.terrain == "hole")) {
      mark_dug(work.target);                   // a hole in their ground
    }
    if (j.needs == "earth" && !flooded && one_in(14)) {   // something buried
      Item_group* g = ITEM_GROUPS.lookup_name("items_buried");
      Item_type* it = g ? g->pick_type() : NULL;
      if (it) {
        map->add_item(Item(it), work.target);
        add_msg("You turn up %s.", Item(it).get_name_indefinite().c_str());
      }
    }
    if (j.needs == "dig_soil" || j.needs == "dig_rock") {
      Tile* below = map->get_tile(work.target.x, work.target.y, work.target.z - 1);
      Terrain* up = TERRAIN.lookup_name("dug steps up");
      if (below && up) below->set_terrain(up);
    }
    if (!j.terrain.empty()) {
      std::string tn = flooded ? "seeping water" : j.terrain;
      if (work.target.z > 0 && tn == "dirt") tn = "wood floor";   // upstairs: the boards, not earth
      if (j.needs == "shallows" && work.target.z < 0) {
        tn = "earth floor";         // a flooded square underground, filled
      }
      Terrain* ter = TERRAIN.lookup_name(tn);
      std::string was_ter = t && t->terrain ? t->terrain->name : "";
      if (ter && t) t->set_terrain(ter);
      if (tn == "rain barrel") rain_barrel_built(work.target);   // Snakeskin: farming.cpp
      if (trap_terrain(tn)) trap_built(work.target, was_ter);    // traps.cpp
      if (tn == "drying rack") rack_built(work.target, 0);      // curing.cpp
      if (tn == "smoking rack") rack_built(work.target, 1);
    }
    if (flooded) {
      add_msg("<c=ltblue>Water seeps in as you break through.<c=/>");
    }
    if (!j.furniture.empty()) {
      Furniture_type* ft = FURNITURE_TYPES.lookup_name(j.furniture);
      if (ft && t) t->add_furniture(ft, get_furniture_uid());
    }
    if (j.needs == "wood_furniture") {
// Snakeskin: what it was made of, all of it (smashing gives only a part)
      Furniture* f = map->furniture_at(work.target);
      if (f && f->type && f->type->components) {
        std::vector<Item> got;
        Item_group* g = f->type->components;
        for (int k = 0; k < g->item_types.size(); k++) {
          add_counted(got, g->item_types[k].item, g->item_types[k].number);
        }
        for (int k = 0; k < got.size(); k++) map->add_item(got[k], work.target);
      }
      map->clear_furniture(work.target);
    }
    if (j.needs == "deconstruct") {
      take_apart(work.target);
    }
    {
      std::vector<Item> got;
      for (int k = 0; k < j.yields.size(); k++) {
        add_counted(got, ITEM_TYPES.lookup_name(j.yields[k].first), j.yields[k].second);
      }
      for (int k = 0; k < got.size(); k++) map->add_item(got[k], work.target);
    }
    if (!j.terrain.empty() || !j.furniture.empty()) {
      Tripoint a = to_absolute(work.target);
      built_by_you.insert(Point(a.x, a.y));
    }
    add_msg("<c=ltgreen>Done: %s.<c=/>", work.what.c_str());
    if (j.category == "digging" || j.needs == "pit_site" || j.needs == "soil") cache_dug(work.target);
    job_practice(player, j, job_xp(j, 4 + j.minutes / 5));
  } else if (work.kind == WORK_INSTALL) {
    finish_part_work(true);
  } else if (work.kind == WORK_MEND) {
    finish_mend();
  } else if (work.kind == WORK_REPAIR) {
    finish_repair();
  } else if (work.kind == WORK_LOCKPICK) {
    finish_pick_lock();
  } else if (work.kind == WORK_PRY) {
    finish_pry_crate();
  } else if (work.kind == WORK_STRIP) {
    finish_strip_ship(work.index);
  } else if (work.kind == WORK_FISH) {
    finish_fishing();
  } else if (work.kind == WORK_DIG_CACHE) {
    finish_dig_cache();
  } else if (work.kind == WORK_DIG_GRAVE) {
    finish_dig_grave();
  } else if (work.kind == WORK_REMOVE) {
    finish_part_work(false);
  }
}

// Snakeskin: what's over a square you'd dig steps up from.  0: you can't
// (why says so), 1: ground (it opens as steps down), 2: a floor (you break
// through the boards), 3: a crate (its bottom gives way under you).
int Game::surface_kind(Tripoint above, std::string &why)
{
  Tile* t = map->get_tile(above);
  if (!t || !t->terrain) {
    why = "You can't dig up there.";
    return 0;
  }
  std::string n = t->terrain->name;
  if (above.z < 0) {                       // up from the caves into the earth
    if (n == "packed earth" || n == "earth floor") return 1;
    if (t->has_flag(TF_WATER)) {
      why = "Water above - it would pour in.";
    } else if (n == "buried stone") {
      why = "A stone sits right over it.";
    } else {
      why = "You can't dig up into that.";
    }
    return 0;
  }
  if (t->has_flag(TF_WATER) || n.find("pier") != std::string::npos) {
    why = "Water above - it would pour in.";
    return 0;
  }
  if (t->has_flag(TF_STAIRS_UP) || t->has_flag(TF_STAIRS_DOWN) || n == "hole" ||
      n.find("grave") != std::string::npos) {
    why = "You can't dig up there.";
    return 0;
  }
  if (is_tree_name(n) || n.find("tree") != std::string::npos || n.find("stump") != std::string::npos ||
      n.find("bush") != std::string::npos) {
    why = "Roots - too thick to dig up through.";
    return 0;
  }
  if (t->furniture.is_real()) {
    if (t->furniture.get_name().find("crate") != std::string::npos) return 3;
    why = "Something heavy stands over it.";
    return 0;
  }
  if (map->move_cost(above) == 0 || n.find("wall") != std::string::npos ||
      n.find("door") != std::string::npos || n.find("window") != std::string::npos ||
      n.find("fence") != std::string::npos) {
    why = "Solid footings above - you can't break through.";
    return 0;
  }
  if (t->has_flag(TF_INDOORS) || n.find("floor") != std::string::npos) {
    if (n.find("floor") == std::string::npos) {
      why = "Something heavy stands over it.";
      return 0;
    }
    return 2;
  }
  return 1;
}

// Snakeskin: the steps come up through whatever's over them.  Ground opens;
// boards splinter; a crate's bottom gives way and what was in it comes down
// with you.  Loud: sleepers wake, and a witness up there sees the damage.
void Game::break_through_above(Tripoint p)
{
  Tripoint above(p.x, p.y, p.z + 1);
  std::string why;
  int kind = surface_kind(above, why);
  Tile* t = map->get_tile(above);
  if (!t || kind == 0) return;
  Terrain* steps = TERRAIN.lookup_name("dug steps down");
  Terrain* hole = TERRAIN.lookup_name("hole in the floor");
// the steps first, so what falls has somewhere to land
  Tile* here = map->get_tile(p);
  Terrain* steps_up = TERRAIN.lookup_name("dug steps up");
  if (here && steps_up) here->set_terrain(steps_up);
  std::vector<Item>* up = map->items_at(above);
  int fell = 0;
  if (up) {
    for (int i = 0; i < up->size(); i++) map->add_item((*up)[i], p);
    fell = up->size();
    up->clear();
  }
  bool boards = kind == 2 || (kind == 3 && (t->has_flag(TF_INDOORS) ||
                 t->terrain->name.find("floor") != std::string::npos));
  if (kind == 3) {
    t->remove_furniture();
    Item_type* plank = ITEM_TYPES.lookup_name("wood plank");
    if (plank) map->add_item(Item(plank), p);
  }
  if (kind == 1 || above.z < 0) {
    if (steps) t->set_terrain(steps);
    add_msg("You break through to the %s.", above.z < 0 ? "earth above" : "surface");
    if (above.z == 0) mark_dug(above);
  } else {
    Terrain* to = boards ? hole : steps;
    if (to) t->set_terrain(to);
    if (kind == 3) {
      add_msg("The bottom of the crate gives way%s.", fell ? " and its contents tumble down" : "");
    } else {
      add_msg("The floorboards splinter and give way%s.", fell ? " - things tumble down" : "");
    }
    wake_sleepers(above, 14);
    if (above.z == 0) mark_dug(above);          // loud, but you know what it was
// A witness up there: vandalism on their property
    Tripoint keep = player->pos;
    player->pos = above;
    property_crime(above, GRUDGE_DAMAGE);
    player->pos = keep;
  }
}

// Snakeskin: would digging out this square below ground let water in?  Any
// water in the 3x3 on the level above; for deeper levels, a lake or the sea
// over any of those squares on the world map too (that level isn't loaded).
bool Game::dig_floods(Tripoint p)
{
  if (p.z >= 0) {
    return false;
  }
  for (int dx = -1; dx <= 1; dx++) {
    for (int dy = -1; dy <= 1; dy++) {
      Tripoint q(p.x + dx, p.y + dy, p.z + 1);
      if (map->has_flag(TF_WATER, q)) {
        return true;
      }
      if (p.z + 1 < 0 && worldmap) {
        Tripoint a = to_absolute(q);
        Worldmap_tile* wt = worldmap->get_tile(a.x / SUBMAP_SIZE, a.y / SUBMAP_SIZE);
        if (wt && wt->terrain && wt->terrain->has_flag(WTF_WATER)) {
          return true;
        }
      }
    }
  }
  return false;
}

// The raft is done: she's your boat now, afloat where you built her
void Game::launch_raft(Tripoint where)
{
  boat = Boat();
  boat.cls = BOAT_RAFT;
  boat.name = "Raft";
  boat.deck.clear();
  boat.recompute();
  boat.hull = boat.hull_max;
  int hx = where.x - player->pos.x, hy = where.y - player->pos.y;
  boat.headx = hx > 0 ? 1 : hx < 0 ? -1 : 0;
  boat.heady = hy > 0 ? 1 : hy < 0 ? -1 : 0;
  if (boat.headx == 0 && boat.heady == 0) boat.headx = 1;
  boat.exists = true;
  boards.clear();
  if (!berth_near(where, 8) && !place_boat_near_player()) {
    boat.pos = to_absolute(where);
  }
  add_msg("<c=ltgreen>You lash the last log and push the raft out. She floats.<c=/>");
}

// A hostile in sight stops the work (nothing's used up)
bool Game::work_interrupted()
{
  if (trap_alarm) {                         // Snakeskin: a tripwire of yours (traps.cpp)
    trap_alarm = false;
    add_msg("<c=yellow>You stop %s - your tripwire rattled.<c=/>", work.what.c_str());
    return true;
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e == player || !e->is_monster()) continue;
    if (static_cast<Monster*>(e)->is_enemy(player) && player->can_sense(e) &&
        rl_dist(player->pos, e->pos) <= 10) {
      add_msg("<c=yellow>You stop %s - %s is coming.<c=/>", work.what.c_str(),
              e->get_name_to_player().c_str());
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
// Boat parts

const Part_def PART_DEFS[] = {
  { "locker",  "cargo locker",       "cargo locker",     30, 0, false,
    "+2 crates in the hold",                 '=', c_brown,  60 },
  { "plate",   "armor plate",        "armor plate",      45, 1, false,
    "+12 hull",                              '#', c_ltgray, 120 },
  { "mg",      "machine gun mount",  "deck machine gun", 60, 2, false,
    "machine gun",                           'M', c_ltred,  400 },
  { "cannon",  "cannon mount",       "deck cannon",      90, 2, false,
    "cannon",                                'C', c_red,    650 },
  { "motor",   "outboard motor",     "outboard motor",   90, 2, true,
    "faster under way (stern only)",         '&', c_ltcyan, 350 },
  { "net",     "fishing net",        "fishing net",      20, 0, false,
    "catches fish while you're aboard",      '%', c_cyan,   40 },
  { "lantern", "deck lantern",       "deck lantern",     15, 0, false,
    "lights the water around you at night",  '*', c_yellow, 35 },
  { "bunk",    "bunk",               "bunk",             40, 0, false,
    "wounds mend faster aboard",             'b', c_white,  50 },
  { "still",   "solar still",        "solar still",      30, 0, false,
    "a bottle of fresh water every 3 hours", '~', c_ltblue, 70 },
  { "canopy",  "canvas canopy",      "canvas canopy",    25, 0, false,
    "keeps the rain and snow off you aboard", '^', c_ltgray, 60 }
};
// Snakeskin: the keys that pick a part - none of them a move key (hjklyubn)
// or one the editor already uses (x, q)
const char* PART_KEYS = "acdefgimoprstvwz";
int part_key_index(long ch)
{
  for (int i = 0; PART_KEYS[i]; i++) {
    if (PART_KEYS[i] == ch) return i;
  }
  return -1;
}
const int NUM_PART_DEFS = sizeof(PART_DEFS) / sizeof(PART_DEFS[0]);

const Part_def* part_def(const std::string &id)
{
  for (int i = 0; i < NUM_PART_DEFS; i++) {
    if (id == PART_DEFS[i].id) return &PART_DEFS[i];
  }
  return NULL;
}

int Game::boat_part_count(const std::string &id)
{
  int n = 0;
  for (int i = 0; i < boat.deck.size(); i++) {
    if (boat.deck[i] == id) n++;
  }
  return n;
}

// Can you get at the boat to work on her?
bool Game::near_boat()
{
  if (!boat.exists) return false;
  if (aboard) return true;
  Tripoint deck = to_local(boat.pos);
  return deck.z == player->pos.z && hull_distance(player->pos) <= 1;   // beside any part of her
}

void Game::finish_part_work(bool install)
{
  const Part_def* pd = part_def(work.part);
  if (!pd || work.cell < 0 || work.cell >= boat.deck.size()) return;
  if (install) {
    if (!boat.deck[work.cell].empty()) {
      add_msg("Something's already fitted there.");
      return;
    }
    if (have_amount(pd->item) < 1) {
      add_msg("You can't finish - the %s is gone.", pd->item);
      return;
    }
    use_amount(pd->item, 1);
    boat.deck[work.cell] = pd->id;
    boat.recompute();
    add_msg("<c=ltgreen>You fit the %s.<c=/>", pd->name);
    player->practice_skill(SKILL_MECHANICS, 6 + pd->minutes / 5);
    if (std::string(pd->id) == "motor" || std::string(pd->id) == "lantern") {
      player->practice_skill(SKILL_ELECTRONICS, 4 + pd->minutes / 10);   // wiring it in
    }
  } else {
    if (boat.deck[work.cell] != pd->id) return;
    boat.deck[work.cell] = "";
    boat.recompute();
    Item_type* type = ITEM_TYPES.lookup_name(pd->item);
    if (type) {
      Item it(type);
      if (!player->add_item(it)) map->add_item(it, player->pos);
    }
    add_msg("<c=ltgreen>You take out the %s.<c=/>", pd->name);
  }
}

// What a yard of this level (Game::yard_level) sells and fits.  They'll fit a
// plate or a motor you bring them anywhere, but guns take the gear for it.
static bool yard_fits(const Part_def &pd, int level, bool own, bool works)
{
  std::string id = pd.id;
  if (id == "motor" && works) return true;            // the machinists: any size of harbor
  if (id == "cannon") return level >= 2;
  if (id == "mg") return level >= 1;
  if (id == "motor" || id == "plate") return own || level >= 1;
  return true;
}

// What a yard asks for a part; machinists all but give motors away
static int yard_price(const Part_def &pd, int price_pct, bool works)
{
  int p = pd.price * price_pct / 100;
  return works && std::string(pd.id) == "motor" ? p * 55 / 100 : p;
}

// The deck, drawn as a grid: stern on the left, bow on the right
void Game::boat_editor(bool yard, int price_pct, int level, bool works)
{
  extern int TERM_COLS, TERM_ROWS;
  if (!boat.exists) {
    add_msg("You don't have a boat.");
    return;
  }
  if (!yard && !near_boat()) {
    add_msg("You need to be aboard the %s, or right beside her.",
            boat.name.c_str());
    return;
  }
  boat.recompute();
  Window w(0, 0, TERM_COLS, TERM_ROWS);
  int cur = 0;
  std::string note;
  nc_color note_col = c_ltgray;
  while (true) {
    int L = boat.length, cells = boat.deck.size();
    std::vector<Point> slots = deck_slots(boat.cls);
    int half = L / 2, beam = boat_beam(boat.cls);
    int vmin = (beam == 3) ? -1 : 0;
    if (cells != slots.size()) boat.recompute();
    cells = boat.deck.size();
    if (cur < 0 || cur >= cells) cur = 0;
    if (boat.deck[cur] == "helm") cur = (cur + 1) % cells;
    w.clear();
    w.putstr_n(1, 0, c_ltblue, c_black, TERM_COLS - 2, "%s%s",
               yard ? "SHIPYARD - FITTING OUT THE " : "WORKING ON THE ",
               boat.name.c_str());
    w.putstr_n(1, 1, c_ltgray, c_black, TERM_COLS - 2,
               "A %s: hull %d/%d, hold %d crates, top speed %d, guns %d/%d "
               "mounts, seaworthiness %d", boat.class_name().c_str(), boat.hull,
               boat.hull_max, boat.hold_max, max_throttle(),
               boat.mounts_used(), boat.mounts, seaworthiness());
// The grid: one square per hull tile, stern on the left, the wheel amidships
    int gx = 4, gy = 4, cw = 7;
    w.putstr_n(gx, gy - 1, c_dkgray, c_black, 60, "%s", "stern");
    w.putstr_n(gx + L * cw - 3, gy - 1, c_dkgray, c_black, 20, "%s", "bow >");
    for (int c = 0; c < cells && c < slots.size(); c++) {
      int x = gx + (slots[c].x + half) * cw, y = gy + (slots[c].y - vmin) * 3;
      const Part_def* pd = part_def(boat.deck[c]);
      bool sel = (c == cur), helm = (boat.deck[c] == "helm");
      nc_color frame = sel ? c_ltcyan : helm ? c_brown : c_dkgray;
      w.putch(x, y, frame, c_black, LINE_OXXO);
      w.putch(x + cw - 1, y, frame, c_black, LINE_OOXX);
      w.putch(x, y + 2, frame, c_black, LINE_XXOO);
      w.putch(x + cw - 1, y + 2, frame, c_black, LINE_XOOX);
      for (int k = 1; k < cw - 1; k++) {
        w.putch(x + k, y, frame, c_black, LINE_OXOX);
        w.putch(x + k, y + 2, frame, c_black, LINE_OXOX);
      }
      w.putch(x, y + 1, frame, c_black, LINE_XOXO);
      w.putch(x + cw - 1, y + 1, frame, c_black, LINE_XOXO);
      if (helm) {
        w.putch(x + 3, y + 1, c_yellow, c_black, 'H');
      } else if (pd) {
        w.putch(x + 3, y + 1, pd->col, c_black, pd->sym);
      } else {
        w.putch(x + 3, y + 1, c_dkgray, c_black, '.');
      }
    }
    int py = gy + beam * 3 + 1;
    const Part_def* here = part_def(boat.deck[cur]);
    std::string side = (beam == 1) ? "on the centreline" :
                       (slots[cur].y < 0) ? "port side" :
                       (slots[cur].y > 0) ? "starboard side" : "centre";
    if (beam == 2) side = slots[cur].y == 0 ? "port side" : "starboard side";
    w.putstr_n(1, py++, c_white, c_black, TERM_COLS - 2, "Deck square: %s, %s",
               side.c_str(), slots[cur].x == -half ? "at the stern" :
               slots[cur].x == half ? "at the bow" : "amidships");
    if (here) {
      w.putstr_n(3, py++, here->col, c_black, TERM_COLS - 4, "%s - %s",
                 here->name, here->effect);
    } else {
      w.putstr_n(3, py++, c_dkgray, c_black, TERM_COLS - 4, "%s",
                 "bare deck");
    }
    py++;
// What you could fit
    w.putstr_n(1, py++, c_white, c_black, TERM_COLS - 2, "%s",
               yard ? "PARTS (the yard sells and fits them)" :
                      "PARTS YOU'RE CARRYING");
    std::vector<int> offer;
    for (int i = 0; i < NUM_PART_DEFS; i++) {
      int have = have_amount(PART_DEFS[i].item);
      if (!yard && have == 0) continue;
      offer.push_back(i);
      const Part_def &pd = PART_DEFS[i];
      std::string line = std::string(1, PART_KEYS[offer.size() - 1]) + ") " +
                         pd.name + " - " + pd.effect;
      bool here = !yard || yard_fits(pd, level, have > 0, works);
      if (!here) {
        line += "  not here";
      } else if (yard) {
        line += "  $" + num(yard_price(pd, price_pct, works)) +
                (have ? "  (or yours: " + num(have) + ")" : "");
      } else {
        line += "  (" + num(pd.minutes) + " min" +
                (pd.mechanics ? ", mechanics " + num(pd.mechanics) : "") + ")";
      }
      w.putstr_n(3, py++, here ? c_ltgray : c_dkgray, c_black, TERM_COLS - 4, "%s", line.c_str());
    }
    if (offer.empty()) {
      w.putstr_n(3, py++, c_dkgray, c_black, TERM_COLS - 4, "%s",
                 "None. Craft them (&) or buy them at a shipyard.");
    }
    if (!note.empty()) {
      w.putstr_n(1, TERM_ROWS - 3, note_col, c_black, TERM_COLS - 2, "%s",
                 note.c_str());
    }
    w.putstr_n(1, TERM_ROWS - 1, c_dkgray, c_black, TERM_COLS - 2, "%s",
               yard ? "arrows: pick a square   letter: fit that part there   "
                      "x: take the part out   Esc: done" :
                      "arrows: pick a square   letter: fit that part there   "
                      "x: take out   Esc: done   (hammer or wrench)");
    w.refresh();
    long ch = input();
    note = "";
    note_col = c_yellow;
    if (ch == KEY_ESC || ch == 'q') {
      erase();
      return;
    }
    Point p = input_direction(ch);
    if (p.x != -2 && part_key_index(ch) < 0) {
      int to = deck_slot_index(boat.cls, Point(slots[cur].x + p.x,
                                               slots[cur].y + p.y));
      if (to >= 0 && to < cells) {
        cur = to;
        if (boat.deck[cur] == "helm") {       // step over the wheel
          int past = deck_slot_index(boat.cls, Point(slots[cur].x + p.x,
                                                     slots[cur].y + p.y));
          if (past >= 0 && past < cells) cur = past;
          else note = "That's the wheel - it stays where it is.";
        }
      }
      continue;
    }
    if (boat.deck[cur] == "helm" && (ch == 'x' || part_key_index(ch) >= 0)) {
      note = "That's the wheel - it stays where it is.";
      continue;
    }
    bool tools_ok = have_amount("hammer") > 0 || have_amount("wrench") > 0;
    if (ch == 'x') {
      if (!here) {
        note = "There's nothing fitted there.";
        continue;
      }
      if (yard) {
        boat.deck[cur] = "";
        boat.recompute();
        Item_type* type = ITEM_TYPES.lookup_name(here->item);
        if (type) {
          Item it(type);
          if (!player->add_item(it)) map->add_item(it, player->pos);
        }
        note = std::string("The yard takes out the ") + here->name +
               " and hands it to you.";
        note_col = c_ltgreen;
        continue;
      }
      if (!tools_ok) {
        note = "You need a hammer or a wrench.";
        continue;
      }
      erase();
      start_work(WORK_REMOVE, -1, player->pos, cur, here->id,
                 std::max(10, here->minutes / 2),
                 std::string("taking out the ") + here->name);
      return;
    }
    int pk = part_key_index(ch);
    if (pk >= 0 && pk < (int)offer.size()) {
      const Part_def &pd = PART_DEFS[offer[pk]];
      if (here) {
        note = std::string("The ") + here->name + " is in the way - take it "
               "out first (x).";
        continue;
      }
      if (pd.stern_only && slots[cur].x != -half) {
        note = std::string("A ") + pd.name + " goes at the stern.";
        continue;
      }
      bool gun = (std::string(pd.id) == "mg" || std::string(pd.id) == "cannon");
      if (gun && boat.mounts_used() >= boat.mounts) {
        note = "Every gun mount is taken. A bigger boat has more.";
        continue;
      }
      bool own = have_amount(pd.item) > 0;
      if (yard && !yard_fits(pd, level, own, works)) {
        note = "\"Not here. You'd want a bigger harbor for that.\"";
        continue;
      }
      if (yard) {
        int price = own ? 20 * price_pct / 100 : yard_price(pd, price_pct, works);
        if (cash < price) {
          note = "That's $" + num(price) + ". You don't have it.";
          continue;
        }
        cash -= price;
        if (own) use_amount(pd.item, 1);
        boat.deck[cur] = pd.id;
        if (std::string(pd.id) == "mg") boat.mg_ammo += 50;
        if (std::string(pd.id) == "cannon") boat.shells += 5;
        boat.recompute();
        note = std::string("The yard fits a ") + pd.name + " for $" +
               num(price) + ".";
        note_col = c_ltgreen;
        player->check_mission(MISSION_OUTFIT, "boat");
        continue;
      }
      if (!tools_ok) {
        note = "You need a hammer or a wrench.";
        continue;
      }
      if (player->skills.get_level(SKILL_MECHANICS) < pd.mechanics) {
        note = std::string("Fitting a ") + pd.name + " takes Mechanics " +
               num(pd.mechanics) + ". A shipyard could do it.";
        continue;
      }
      erase();
      start_work(WORK_INSTALL, -1, player->pos, cur, pd.id, pd.minutes,
                 std::string("fitting the ") + pd.name);
      return;
    }
  }
}

// Each turn: what the boat's fittings do for you
void Game::boat_part_effects()
{
  if (!aboard || !boat.exists) return;
  int nets = boat_part_count("net"), stills = boat_part_count("still");
  if (nets > 0 && minute_timer(20) && rng(1, 100) <= 20 * nets) {
    Item_type* fish = ITEM_TYPES.lookup_name("raw fish");
    if (fish) {
      Item it(fish);
      if (player->add_item(it)) {
        add_msg("<c=ltcyan>Something silver flops in the net - a fish.<c=/>");
      }
    }
  }
  if (stills > 0 && minute_timer(180)) {
    Item_type* water = ITEM_TYPES.lookup_name("water");
    for (int i = 0; i < stills && water; i++) {
      Item it(water);
      it.prep_for_generation();
      if (player->add_item(it)) {
        add_msg("<c=ltblue>The still has filled a bottle with fresh water.<c=/>");
      }
    }
  }
}

void Game::boat_part_light()
{
  if (aboard && boat.exists && boat_part_count("lantern") > 0 &&
      get_light_level() < 8) {
    set_temp_light_level(8);
  }
// Lit hearths and open fires light the ground around them
  if (ambient_light() < 7 && map && player) {
    for (int x = player->pos.x - 6; x <= player->pos.x + 6; x++) {
      for (int y = player->pos.y - 6; y <= player->pos.y + 6; y++) {
        Tile* t = map->get_tile(x, y, player->pos.z);
        if (!t || !t->terrain) continue;
        if (t->field.is_valid() && t->field.type &&
            (t->field.type->name == "fire" || t->field.type->name == "hearth fire")) {
          set_temp_light_level(7);
          return;
        }
      }
    }
  }
}

// Apply a hull patch: aboard or beside the boat
bool Game::use_hull_patch(Item it)
{
  if (!near_boat()) {
    add_msg("You need to be at your boat to patch her.");
    return false;
  }
  if (boat.hull >= boat.hull_max) {
    add_msg("The %s doesn't need patching.", boat.name.c_str());
    return false;
  }
  player->remove_item_uid(it.get_uid());
  int fix = std::min(15, boat.hull_max - boat.hull);
  boat.hull += fix;
  add_msg("<c=ltgreen>You nail the patch over the worst of it. Hull +%d.<c=/>",
          fix);
  player->use_ap(300);
  return true;
}

// Older saves and class changes: make the deck the right size, gun counts
// become gun parts.  Returns what parts that no longer fit were worth.
// After a class change: the deck is already re-laid for the new hull
// (Boat::recompute).  Parts from `old_deck` that didn't make it across, guns
// beyond the new mounts, and stern-only parts not at the stern are sold back
// at half price.  Returns the refund.
int Game::fit_deck(const std::vector<std::string> &old_deck)
{
  boat.recompute();
  int refund = 0;
// Parts lost in the re-lay
  std::map<std::string, int> had, have;
  for (int i = 0; i < old_deck.size(); i++) had[old_deck[i]]++;
  for (int i = 0; i < boat.deck.size(); i++) have[boat.deck[i]]++;
  for (std::map<std::string, int>::iterator it = had.begin(); it != had.end(); it++) {
    const Part_def* pd = part_def(it->first);
    int lost = it->second - have[it->first];
    if (pd && lost > 0) refund += lost * pd->price / 2;
  }
// Guns over the mounts, motors away from the stern
  std::vector<Point> slots = deck_slots(boat.cls);
  int half = BOAT_CLASSES[boat.cls].length / 2;
  int guns = 0;
  for (int i = 0; i < boat.deck.size() && i < slots.size(); i++) {
    const Part_def* pd = part_def(boat.deck[i]);
    if (!pd) continue;
    bool gun = (boat.deck[i] == "mg" || boat.deck[i] == "cannon");
    if (gun) guns++;
    if ((gun && guns > BOAT_CLASSES[boat.cls].mounts) ||
        (pd->stern_only && slots[i].x != -half)) {
      refund += pd->price / 2;
      boat.deck[i] = "";
    }
  }
  boat.recompute();
  return refund;
}

// ---------------------------------------------------------------------------
// Sleep ($): lie down until you're rested.  Anything hostile close by, or
// getting hurt, wakes you.  You mend faster asleep (player.cpp), more so in
// a bunk aboard.

void Game::go_to_sleep()
{
  if (player->fatigue < 60) {
    add_msg("You're not tired enough to sleep.");
    return;
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e != player && e->is_monster() &&
        static_cast<Monster*>(e)->is_enemy(player) && player->can_sense(e)) {
      add_msg("<c=yellow>Not with %s in sight.<c=/>",
              e->get_name_to_player().c_str());
      return;
    }
  }
  for (int i = 0; i < player->inventory.size(); i++) {
    Item &it = player->inventory[i];
    if (it.is_active() && it.get_name() == "flashlight") {
      it.power_off();
      add_msg("You switch off your flashlight.");
    }
  }
  int minutes = std::min(600, player->fatigue * 3 + 15);
  sleep_hp = 0;
  for (int i = 0; i < HP_PART_MAX; i++) sleep_hp += player->current_hp[i];
  player->set_activity(PLAYER_ACTIVITY_SLEEP, MINUTES(minutes) * 100);
  if (aboard) {
    add_msg(boat_part_count("bunk") ? "You turn in to your bunk." :
            "You curl up in the bottom of the boat and sleep.");
  } else {
    add_msg("You find a spot and sleep.");
  }
}

bool Game::sleep_interrupted()
{
  int hp = 0;
  for (int i = 0; i < HP_PART_MAX; i++) hp += player->current_hp[i];
  if (hp < sleep_hp) {
    add_msg("<c=ltred>You wake with a start - you're hurt!<c=/>");
    return true;
  }
  if (trap_alarm) {                         // Snakeskin: a tripwire of yours (traps.cpp)
    trap_alarm = false;
    add_msg("<c=yellow>The rattle of your tripwire wakes you.<c=/>");
    return true;
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e == player || !e->is_monster()) continue;
    if (static_cast<Monster*>(e)->is_enemy(player) &&
        rl_dist(player->pos, e->pos) <= 6 && player->can_sense(e)) {
      add_msg("<c=yellow>Something wakes you: %s, close by.<c=/>",
              e->get_name_to_player().c_str());
      return true;
    }
  }
  return false;
}

// ---------------------------------------------------------------------------
// Waiting (|): let time pass, until something comes

bool Game::danger_near(int range, const char* doing)
{
  if (trap_alarm) {                         // Snakeskin: a tripwire of yours (traps.cpp)
    trap_alarm = false;
    add_msg("<c=yellow>You stop %s - your tripwire rattled.<c=/>", doing);
    return true;
  }
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    Entity* e = *it;
    if (e == player || !e->is_monster()) continue;
    if (static_cast<Monster*>(e)->is_enemy(player) && player->can_sense(e) &&
        rl_dist(player->pos, e->pos) <= range) {
      add_msg("<c=yellow>You stop %s - %s.<c=/>", doing,
              e->get_name_to_player().c_str());
      return true;
    }
  }
  return false;
}

void Game::wait_menu()
{
  draw_all();
  int wn = weather_now();
  bool foul = (wn == WEATHER_FOG || wn == WEATHER_DRIZZLE || wn == WEATHER_RAIN ||
               wn == WEATHER_THUNDER || wn == WEATHER_SNOW || wn == WEATHER_BLIZZARD);
  std::string menu = "Wait how long?\n\n  a) 30 minutes\n  b) an hour\n"
                     "  c) three hours\n  d) until dark\n  e) until morning\n";
  if (foul) menu += "  f) until the weather clears\n";
  menu += "\n  any other key: never mind";
  long ch = popup_getkey("%s", menu.c_str());
  wait_clear = false;
  int minutes = 0;
  int hour = time.get_hour(), minute = time.get_minute();
  int now = hour * 60 + minute;
  if (ch == 'a') minutes = 30;
  else if (ch == 'b') minutes = 60;
  else if (ch == 'c') minutes = 180;
  else if (ch == 'd') minutes = ((20 * 60) - now + 24 * 60) % (24 * 60);
  else if (ch == 'e') minutes = ((6 * 60) - now + 24 * 60) % (24 * 60);
  else if (ch == 'f' && foul) { minutes = 24 * 60; wait_clear = true; }
  else return;
  if (minutes <= 0) minutes = 30;
  if (danger_near(12, "waiting")) return;
  player->set_activity(PLAYER_ACTIVITY_WAIT, MINUTES(minutes) * 100);
  add_msg("You wait.");
}

// A tin of paint: a fresh coat for the hull (apply it at the boat)
bool Game::use_paint(Item it)
{
  static const char* colours[] = { "", "red", "blue", "green", "yellow", "white", "purple", "black" };
  int idx = 0;
  for (int i = 1; i < 8; i++) {
    if (it.get_name() == std::string("tin of ") + colours[i] + " paint") idx = i;
  }
  if (!boat.exists || !near_boat()) {
    add_msg("You need to be at your boat to paint her.");
    return false;
  }
  if (idx == 0) return false;
  player->remove_item_uid(it.get_uid());
  boat.paint = idx;
  player->use_ap(600);
  add_msg("<c=ltgreen>You give the %s a coat of %s paint. She looks like a "
          "new boat.<c=/>", boat.name.c_str(), colours[idx]);
  return true;
}

// Snakeskin: e on a tree - offer to chop it down (the "chop down a tree"
// construction: a log and some branches, with a hatchet or an axe)
void Game::chop_tree(Tripoint where)
{
  ensure_jobs();
  int idx = -1;
  for (int i = 0; i < CONSTRUCTIONS.size(); i++) {
    if (CONSTRUCTIONS[i].name == "chop down a tree") idx = i;
  }
  if (idx == -1) {
    add_msg("That is %s.", map->get_name_indefinite(where).c_str());
    return;
  }
  Job &j = CONSTRUCTIONS[idx];
  if (!job_ready(j, NULL)) {
    add_msg("A good tree. You'd need an axe to fell it.");
    return;
  }
  std::string why;
  if (!site_ok(j, where, why)) {
    add_msg("%s", why.c_str());
    return;
  }
  if (!query_yn("Chop down the %s?", map->get_name(where).c_str())) {
    return;
  }
  start_work(WORK_BUILD, idx, where, -1, "", j.minutes, j.name);
}

// ---- Mending clothes: a with a sewing kit.  One piece of the clothing's own
// material (rags; leather scraps; ballistic panels or ceramic plates for combat
// armour) mends a step; two reinforce new clothes (++).  Survival helps.

int quest_item_count(Player* p, const std::string &name);
void quest_take_items(Player* p, const std::string &name, int n);

void Game::mend_clothing()
{
  Item it = player->inventory_single("Mend what?");
  if (!it.is_real()) {
    return;
  }
  if (it.get_item_class() != ITEM_CLASS_CLOTHING) {
    add_msg("You can't mend %s.", it.get_name_indefinite().c_str());
    return;
  }
  if (it.wear == -1) {
    add_msg("Your %s is as good as needle and thread can make it.", it.display_name().c_str());
    return;
  }
  Item_type_clothing* ct = static_cast<Item_type_clothing*>(it.get_type());
  std::string mat = ct->repair_with;
  int rags = (it.wear == 0) ? 2 : 1;
  if (quest_item_count(player, mat) < rags) {
    Item_type* mt = ITEM_TYPES.lookup_name(mat);
    std::string mname = !mt ? mat : rags == 1 ? mt->get_name() : mt->get_name_plural();
    add_msg("You need %s%s to mend your %s.", rags == 1 ? "" : "two ", mname.c_str(),
            it.get_name().c_str());
    return;
  }
  bool reinforce = (it.wear == 0);
  start_work(WORK_MEND, it.get_uid(), player->pos, -1, "",
             reinforce ? 40 : 20,
             std::string(reinforce ? "reinforcing your " : "mending your ") + it.display_name());
}

// ---- Repairing gear yourself: a with a screwdriver (guns), a whetstone
// (blades) or a hammer (clubs, tools).  Guns take scrap metal, or another gun
// of the same kind stripped for parts (two steps at once, and likelier).  A
// badly damaged blade has to go on an anvil first, with scrap metal.  Skill
// sets how far you can get: under 3 to worn (|\), 3+ good (||), 5+ at a
// workbench reinforced (++).  Mechanics for guns and tools, survival for blades.

namespace {
int repair_kind_of(Item &it)
{
  if (!it.is_real() || !it.has_condition() ||
      it.get_item_class() == ITEM_CLASS_CLOTHING) return -1;
  if (it.get_item_class() == ITEM_CLASS_LAUNCHER) return 0;
  Item_type* t = it.get_type();
  if (t->damage[DAMAGE_CUT] > 0 && t->damage[DAMAGE_CUT] >= t->damage[DAMAGE_BASH]) return 1;
  return 2;
}
const char* REPAIR_TOOL[3] = { "screwdriver", "whetstone", "hammer" };
}

int Game::repair_tool_kind(Item &tool)
{
  if (!tool.is_real()) return -1;
  ensure_jobs();
  if (tool.get_name() == "whetstone") return 1;
  if (item_quality(tool, "screwing") >= 1) return 0;
  if (item_quality(tool, "hammering") >= 2) return 2;
  return -1;
}

void Game::repair_gear(int kind)
{
  Item pick = player->inventory_single(kind == 0 ? "Work on which gun?" :
                                       kind == 1 ? "Sharpen what?" : "Repair what?");
  if (!pick.is_real()) return;
  Item* it = player->ref_item_uid(pick.get_uid());
  if (!it) return;
  std::string name = it->display_name();
  if (repair_kind_of(*it) != kind) {
    add_msg("You can't fix %s with a %s.", it->get_name_indefinite().c_str(), REPAIR_TOOL[kind]);
    return;
  }
  Skill_type sk = (kind == 1) ? SKILL_SURVIVAL : SKILL_MECHANICS;
  int lv = player->skills.get_level(sk);
  bool bench = near_station("workbench") || near_station("rough workbench");
  if (it->wear == -1) {
    add_msg("Your %s is in the best shape it can be.", name.c_str());
    return;
  }
  int best = (lv >= 5 && bench) ? -1 : (lv >= 3) ? 0 : 1;
  if (it->wear <= best) {
    add_msg(it->wear == 0 ? "Your %s is in good order." :
                            "You've done all you know how for your %s.", name.c_str());
    return;
  }
  std::string mat;
  int donor = -1;
  if (kind == 0) {
    for (int i = 0; i < player->inventory.size(); i++) {
      Item &o = player->inventory[i];
      if (o.get_uid() != it->get_uid() && o.get_type() == it->get_type()) {
        donor = o.get_uid();
        break;
      }
    }
    if (donor >= 0 && it->wear > 0 &&
        query_yn("Strip your other %s for parts?", name.c_str())) {
      mat = "donor";
    } else if (quest_item_count(player, "scrap metal") >= 1) {
      mat = "scrap metal";
      donor = -1;
    } else {
      add_msg("You need scrap metal, or another %s for parts.", name.c_str());
      return;
    }
  } else if (kind == 1) {
    if (it->wear >= 3) {
      if (!near_station("anvil") && !near_station("stone anvil")) {
        add_msg("Your %s is past a whetstone - it needs an anvil.", name.c_str());
        return;
      }
      if (quest_item_count(player, "scrap metal") < 1) {
        add_msg("You need scrap metal to beat the edge back into your %s.", name.c_str());
        return;
      }
      mat = "scrap metal";
    }
  } else {
    if (quest_item_count(player, "scrap metal") >= 1) mat = "scrap metal";
    else if (quest_item_count(player, "wood plank") >= 1) mat = "wood plank";
    else {
      add_msg("You need scrap metal or a plank to fix your %s.", name.c_str());
      return;
    }
  }
  bool reinforce = (it->wear == 0);
  int minutes = reinforce ? 90 : (mat == "donor") ? 60 : 30;
  if (kind == 1 && it->wear >= 3) minutes += 30;
  std::string what = std::string(reinforce ? "reinforcing your " :
                                 kind == 1 ? "sharpening your " : "repairing your ") + name;
  start_work(WORK_REPAIR, it->get_uid(), player->pos, mat == "donor" ? donor : -1,
             std::string(1, char('0' + kind)) + ":" + mat, minutes, what);
}

void Game::finish_repair()
{
  Item* it = player->ref_item_uid(work.index);
  if (!it || work.part.size() < 2) return;
  int kind = work.part[0] - '0';
  std::string mat = work.part.substr(2);
  std::string name = it->display_name();
  if (mat == "donor") {
    if (!player->ref_item_uid(work.cell)) {
      add_msg("The gun you meant to strip for parts is gone.");
      return;
    }
    player->remove_item_uid(work.cell, 1);
    it = player->ref_item_uid(work.index);     // the pack moved
    if (!it) return;
  } else if (!mat.empty()) {
    if (quest_item_count(player, mat) < 1) {
      add_msg("You've run out of %s.", mat.c_str());
      return;
    }
    quest_take_items(player, mat, 1);
    it = player->ref_item_uid(work.index);
    if (!it) return;
  }
  Skill_type sk = (kind == 1) ? SKILL_SURVIVAL : SKILL_MECHANICS;
  int lv = player->skills.get_level(sk);
  bool bench = near_station("workbench") || near_station("rough workbench");
  int best = (lv >= 5 && bench) ? -1 : (lv >= 3) ? 0 : 1;
  bool reinforce = (it->wear == 0);
  int chance = reinforce ? 25 + 8 * lv :
               55 + 8 * lv + (mat == "donor" ? 20 : 0) - 5 * it->wear;
  chance = std::max(10, std::min(95, chance));
  player->practice_skill(sk, reinforce ? 10 : 6);
  if (rng(1, 100) <= chance) {
    int steps = (mat == "donor" && !reinforce) ? 2 : 1;
    it->wear = std::max(best, it->wear - steps);
    add_msg(reinforce ? "<c=ltgreen>You reinforce your %s (%s).<c=/>" :
            kind == 1 ? "<c=ltgreen>You put the edge back on your %s (%s).<c=/>" :
                        "<c=ltgreen>You repair your %s (%s).<c=/>",
            name.c_str(), it->condition_bar(false).c_str());
  } else if (one_in(4) && it->wear < 4 && !reinforce) {
    it->wear++;
    add_msg("<c=yellow>You slip, and your %s is worse for it (%s).<c=/>", name.c_str(),
            it->condition_bar(false).c_str());
  } else {
    add_msg("Your work on the %s doesn't come right.", name.c_str());
  }
}

// ---- A permanent marker: write a name on anything you carry.  It's called
// that in your lists and in what happens to it.  Write nothing to rub it off.
void Game::name_item()
{
  Item pick = player->inventory_single("Write a name on what?");
  if (!pick.is_real()) return;
  Item* it = player->ref_item_uid(pick.get_uid());
  if (!it) return;
  std::string was = it->display_name();
  std::string nn = string_edit_popup(it->custom_name, "Name your %s:", it->get_name().c_str());
  while (!nn.empty() && nn[0] == ' ') nn.erase(0, 1);
  while (!nn.empty() && nn[nn.size() - 1] == ' ') nn.erase(nn.size() - 1);
  if (nn.size() > 40) nn = nn.substr(0, 40);
  if (nn == it->custom_name) return;
  if (nn.empty()) {
    it->custom_name.clear();
    add_msg("You scrub the name off your %s.", it->get_name().c_str());
  } else {
    it->custom_name = nn;
    add_msg("You write \"%s\" on your %s.", nn.c_str(), was.c_str());
  }
  player->use_ap(100);
}

// ---- Picking a lock: e on a locked door with lock picks (or, badly, a
// screwdriver).  Ten minutes or so of quiet work; anyone of theirs who sees
// you at it calls the guards.  Mechanics and a steady hand help.
bool Game::pick_lock(Tripoint door)
{
  int tool = 0;                              // 2 lock pick, 1 screwdriver
  if (quest_item_count(player, "lock pick") > 0) tool = 2;
  else {
    for (int i = 0; i < player->inventory.size() && !tool; i++) {
      if (item_quality(player->inventory[i], "screwing") >= 1) tool = 1;
    }
    if (!tool && item_quality(player->weapon, "screwing") >= 1) tool = 1;
  }
  if (!tool) {
    add_msg("The door is locked.");
    return true;
  }
  if (!query_yn(tool == 2 ? "The door is locked. Pick the lock?" :
                            "The door is locked. Try the lock with your screwdriver?")) {
    return true;
  }
  start_work(WORK_LOCKPICK, tool, door, -1, "", tool == 2 ? 8 : 15, "picking the lock");
  return true;
}

void Game::finish_pick_lock()
{
  Tripoint door = work.target;
  Tile* dt = map->get_tile(door);
  if (!dt || !dt->terrain || dt->terrain->name != "locked door") return;
  int tool = work.index;
  int lv = player->skills.get_level(SKILL_MECHANICS);
  int chance = (tool == 2 ? 55 : 20) + 8 * lv + 3 * (player->stats.dexterity - 10);
  chance = std::max(5, std::min(95, chance));
  player->practice_skill(SKILL_MECHANICS, 4);
  if (rng(1, 100) <= chance) {
    Terrain* closed = TERRAIN.lookup_name("closed door");
    Tile* t = map->get_tile(door);
    if (closed && t) t->set_terrain(closed);
    add_msg("<c=ltgreen>The lock gives.<c=/>");
  } else if (tool == 2 && one_in(8)) {
    quest_take_items(player, "lock pick", 1);
    add_msg("<c=yellow>Your lock pick snaps in the lock.<c=/>");
  } else {
    add_msg("The lock won't give.");
  }
}

void Game::finish_mend()
{
  Item* it = player->ref_item_uid(work.index);
  if (!it || it->get_item_class() != ITEM_CLASS_CLOTHING) {
    return;
  }
  bool reinforce = (it->wear == 0);
  int rags = reinforce ? 2 : 1;
  Item_type_clothing* ct = static_cast<Item_type_clothing*>(it->get_type());
  if (quest_item_count(player, ct->repair_with) < rags) {
    add_msg("You've run out of what you were mending it with.");
    return;
  }
  quest_take_items(player, ct->repair_with, rags);
  int skill = player->skills.get_level(SKILL_SURVIVAL);
  int chance = (reinforce ? 35 + 8 * skill : 70 + 5 * skill) - ct->repair_difficulty;
  chance = std::max(5, chance);
  if (rng(1, 100) <= chance) {
    it->wear--;
    add_msg(reinforce ? "You reinforce your %s." : "You mend your %s.", it->display_name().c_str());
    player->practice_skill(SKILL_SURVIVAL, reinforce ? 8 : 5);
  } else if (!reinforce && one_in(6) && it->wear < 4) {
    it->wear++;
    add_msg("<c=yellow>The patch tears loose and takes more of your %s with it.<c=/>",
            it->display_name().c_str());
  } else {
    add_msg("The patch on your %s won't hold.", it->get_name().c_str());
  }
}

// Snakeskin test command {build}: a construction by name, as the menu starts it
// Snakeskin test: {craft:recipe name} - as the crafting menu would
std::string Game::test_craft(std::string name)
{
  ensure_jobs();
  for (int i = 0; i < RECIPES.size(); i++) {
    if (RECIPES[i].name != name) continue;
    std::vector<std::string> lines;
    if (!job_ready(RECIPES[i], &lines)) {
      std::string miss;
      for (int k = 0; k < lines.size(); k++) miss += " | " + lines[k];
      return "craft: can't make " + name + miss;
    }
    start_work(WORK_CRAFT, i, player->pos, -1, "", RECIPES[i].minutes, "making " + name);
    return "craft: started " + name;
  }
  return "craft: no recipe " + name;
}

std::string Game::test_build(std::string name, Tripoint p)
{
  ensure_jobs();
  for (int i = 0; i < CONSTRUCTIONS.size(); i++) {
    Job &j = CONSTRUCTIONS[i];
    if (j.name != name) continue;
    std::string why;
    if (!job_ready(j, NULL)) return "build: not ready " + name;
    if (!site_ok(j, p, why)) return "build: refused " + name + ": " + why;
    start_work(WORK_BUILD, i, p, -1, "", j.minutes, j.name);
    return "build: started " + name;
  }
  return "build: no such job " + name;
}

// Snakeskin: timed work that digs their ground at the surface (witnessed)
// Snakeskin: pulling apart something built (not felling trees or clearing brush)
bool Game::salvage_work()
{
  ensure_jobs();
  if (work.index < 0 || work.index >= CONSTRUCTIONS.size()) return false;
  const Job &j = CONSTRUCTIONS[work.index];
  return j.category == "salvage" && j.needs != "tree" && j.needs != "brush" &&
         j.needs != "boulder" && j.needs != "rubble";
}

bool Game::digging_work()
{
  ensure_jobs();
  if (work.index < 0 || work.index >= CONSTRUCTIONS.size()) return false;
  const Job &j = CONSTRUCTIONS[work.index];
  return j.category == "digging" || j.category == "earthworks";
}

// Snakeskin: a hole you made in a living settlement's ground.  Nobody saw you
// make it, but the first of them to come past it will see it.
void Game::mark_dug(Tripoint local)
{
  Tripoint a = to_absolute(local);
  if (built_by_you.count(Point(a.x, a.y)) && dig_marks.count(Point(a.x, a.y))) return;
  int fac = property_owner(local);
  if (fac < 0) return;
  dig_marks[Point(a.x, a.y)] = fac;
}

void Game::dig_marks_tick()
{
  if (dig_marks.empty() || !player || !map || time.get_turn() % 10 != 0) return;
  int see = (time.daylight() < 0.3f) ? 6 : 15;
  for (std::map<Point, int, Pointcomp>::iterator it = dig_marks.begin(); it != dig_marks.end(); ) {
    Tripoint l = to_local(Tripoint(it->first.x, it->first.y, 0));
    Tile* t = map->get_tile(l);
    if (!t || !t->terrain) { it++; continue; }               // not loaded: later
    const std::string &n = t->terrain->name;
    if (n.find("dug") == std::string::npos && n.find("hatch") == std::string::npos &&
        n.find("hole") == std::string::npos && n.find("pit") == std::string::npos) {
      dig_marks.erase(it++);                                // filled in
      continue;
    }
    Entity* finder = NULL;
    for (std::list<Entity*>::iterator e = entities.instances.begin();
         e != entities.instances.end() && !finder; e++) {
      Entity* p = *e;
      if (!p->is_monster() || !is_islander(p) || static_cast<Monster*>(p)->angry ||
          static_cast<Monster*>(p)->asleep || p->pos.z != 0 || rl_dist(p->pos, l) > see ||
          faction_at(p->pos) != it->second) continue;
      if (map->senses(p->pos, l, see, SENSE_SIGHT)) finder = p;
    }
    if (!finder) { it++; continue; }
    int fac = it->second;
    int s = settlement_at(l);
    std::string where = (s >= 0 && s < worldmap->history.settlements.size()) ?
                        worldmap->history.settlements[s].name : worldmap->history.factions[fac].name;
    change_standing(fac, -6, true);
    if (player->pos.z == 0 && player_sees(finder->pos)) {
      add_msg("<c=ltred>%s finds the hole dug in the ground there.<c=/>",
              capitalize(finder->get_name_to_player()).c_str());
    } else {
      add_msg("<c=ltred>Word goes round %s: someone has been digging there.<c=/>", where.c_str());
    }
    dig_marks.erase(it++);
  }
}

// Snakeskin: taking things apart (construction "take something apart").
// What's on the square: furniture first, then built terrain with debris.
// Trees, brush and boulders have their own jobs.  minutes: how long; tool:
// empty if you have what it takes, else what's missing ("a hammer or...").
bool Game::deconstruct_need(Tripoint p, int &minutes, std::string &tool)
{
  Tile* t = map->get_tile(p);
  tool = "";
  if (!t) return false;
  std::string made;
  if (t->furniture.is_real() && t->furniture.type) {
    Item_group* g = t->furniture.type->components;
    if (!g || g->item_types.empty()) return false;
    for (int k = 0; k < g->item_types.size(); k++) {
      if (g->item_types[k].item) made += g->item_types[k].item->name + " ";
    }
    minutes = 20;
  } else {
    if (!t->terrain || t->terrain->debris.empty()) return false;
    const std::string &n = t->terrain->name;
    if (n.find("tree") != std::string::npos || n == "underbrush" || n == "hedge" ||
        n == "stump" || n == "boulder" || n == "timber prop") {
      return false;
    }
    made = t->terrain->debris;
    minutes = 30;
  }
  bool metal = made.find("scrap metal") != std::string::npos ||
               made.find("metal pole") != std::string::npos;
  bool stone = made.find("rock") != std::string::npos;
  bool wood = made.find("plank") != std::string::npos ||
              made.find("chunk of wood") != std::string::npos ||
              made.find("log") != std::string::npos || made.find("dowel") != std::string::npos;
  if (metal) {
    minutes += 15;
    if (best_quality("wrenching") < 1 && best_quality("screwing") < 1 &&
        best_quality("sawing") < 2) {
      tool = "a wrench or a screwdriver";
    }
  } else if (stone) {
    minutes += 30;
    if (best_quality("hammering") < 2 && best_quality("mining") < 1) {
      tool = "a hammer or a pick";
    }
  } else if (wood) {
    if (best_quality("hammering") < 1 && best_quality("prying") < 1) {
      tool = "a hammer or a prying tool";
    }
  } else if (best_quality("cutting") < 1) {
    tool = "a blade";
  }
  if (made.find("log") != std::string::npos && !metal) minutes += 20;
  return true;
}

void Game::take_apart(Tripoint p)
{
  Tile* t = map->get_tile(p);
  if (!t) return;
  std::vector<Item> got;
  std::string what = map->get_name(p);
  if (t->furniture.is_real() && t->furniture.type) {
    Item_group* g = t->furniture.type->components;
    for (int k = 0; g && k < g->item_types.size(); k++) {
      add_counted(got, g->item_types[k].item, g->item_types[k].number);
    }
    map->clear_furniture(p);
  } else if (t->terrain) {
    drop_debris(t->terrain->debris, got, true);
    std::string res = t->terrain->destroy_result;
    if (res == "rubble" || res.empty()) {
      res = map->has_flag(TF_INDOORS, p) ? "floor" : "dirt";
    }
    Terrain* ter = TERRAIN.lookup_name(res);
    if (ter) t->set_terrain(ter);
  }
  for (int k = 0; k < got.size(); k++) map->add_item(got[k], p);
  (void)what;
}

// Snakeskin: crates (harbor stores, cargo on the quays) are nailed shut.  A
// prying tool takes the lid off (an open crate, its goods in reach); then e
// on it is the pickup list.  Their crates: prying is caught as theft.
bool Game::crate_interact(Tripoint t)
{
  Tile* tile = map->get_tile(t);
  if (!tile || !tile->furniture.is_real()) return false;
  std::string fn = tile->furniture.get_name();
  if (fn == "open crate" || fn == "open tall crate") {
    if (tile->items.empty()) {
      add_msg("The %s is empty.", fn.c_str());
      return true;
    }
    int before = tile->items.size();
    std::map<int, std::pair<int, int> > had = carried_snapshot();
    pickup_items(t);
    Tile* after = map->get_tile(t);
    if (after && after->items.size() < before) theft_check(had, t);
    return true;
  }
  if (fn != "crate" && fn != "tall crate") return false;
  ensure_jobs();                       // (loads the tool qualities)
  int pry = 0;                         // your own pack and hand only
  std::string with;
  for (int i = 0; i < player->inventory.size(); i++) {
    int q = item_quality(player->inventory[i], "prying");
    if (q > pry) { pry = q; with = player->inventory[i].get_name(); }
  }
  int q = item_quality(player->weapon, "prying");
  if (q > pry) { pry = q; with = player->weapon.get_name(); }
  if (pry < 1) {
    add_msg("The lid's nailed down. You'd need something to pry it with.");
    return true;
  }
  if (!query_yn("Pry the lid off the %s with your %s?", fn.c_str(), with.c_str())) {
    return true;
  }
  int minutes = (pry >= 3) ? 2 : (pry == 2) ? 4 : 8;
  if (fn == "tall crate") minutes += 2;
  start_work(WORK_PRY, pry, t, -1, "", minutes, "prying open the " + fn);
  return true;
}

void Game::finish_pry_crate()
{
  Tripoint t = work.target;
  Tile* tile = map->get_tile(t);
  if (!tile || !tile->furniture.is_real()) return;
  std::string fn = tile->furniture.get_name();
  if (fn != "crate" && fn != "tall crate") return;
  Furniture_type* open = FURNITURE_TYPES.lookup_name("open " + fn);
  if (!open) return;
  int uid = tile->furniture.get_uid();
  tile->furniture.set_type(open);
  tile->furniture.set_uid(uid);
  player->practice_skill(SKILL_MECHANICS, 1);
  if (tile->items.empty()) {
    add_msg("The lid comes away with a screech of nails. The crate is empty.");
    return;
  }
  std::string list;
  for (int i = 0; i < tile->items.size() && i < 4; i++) {
    list += (i ? ", " : "") + tile->items[i].get_name_indefinite();
  }
  if (tile->items.size() > 4) list += ", and more";
  add_msg("The lid comes away with a screech of nails. Inside: %s.", list.c_str());
}
