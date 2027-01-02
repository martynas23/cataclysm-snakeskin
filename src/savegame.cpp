#include "game.h"
#include "history.h"
#include "files.h"
#include "window.h"
#include "monster.h"
#include "globals.h"
#include "navdraw.h"
#include "emblem.h"
#include "worldmap.h"
#include "worldgen_ui.h"
#include <algorithm>
#include <set>
#include <fstream>
#include <sstream>
#include <map>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <unistd.h>

/* Snakeskin: saving and loading.
 *
 * A save is one text file, SAVE_DIR/saves/<world name>.sav:
 *   SNAKESKIN_SAVE <version>
 *   the world        (Worldmap::save_data - terrain, spawns, biomes, layers)
 *   HISTORY ...      (History::save_data)
 *   OVERRIDES / FOOTPRINT (what the history did to the map)
 *   GAME ...         (clock, player, boat, money, cargo, standing, weather,
 *                     navigation, and the monsters around you)
 * The local map itself lives in SAVE_DIR/<world name>/map.X.Y sector files,
 * which the submap pool already reads and writes; saving flushes them.
 *
 * S saves and quits.  "Load" on the start menu lists the saves.  A save is
 * not deleted when you die - load it again if you like.
 */

const int SAVE_VERSION = 1;

// Strings as single tokens: spaces become '|', empty becomes '~'
std::string save_str(const std::string &s)
{
  if (s.empty()) {
    return "~";
  }
  std::string r = s;
  for (int i = 0; i < r.size(); i++) {
    if (r[i] == ' ' || r[i] == '\n' || r[i] == '\t') {
      r[i] = '|';
    }
  }
  return r;
}

// A note you wrote can hold line breaks, bars and a lone tilde
static std::string note_escape(const std::string &s)
{
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] == '\\') o += "\\\\";
    else if (s[i] == '\n') o += "\\n";
    else if (s[i] == '|') o += "\\p";
    else if (s[i] == '~') o += "\\t";
    else o += s[i];
  }
  return o;
}

static std::string note_unescape(const std::string &s)
{
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] != '\\' || i + 1 >= s.size()) { o += s[i]; continue; }
    char c = s[++i];
    o += c == 'n' ? '\n' : c == 'p' ? '|' : c == 't' ? '~' : c;
  }
  return o;
}

std::string load_str(std::istream &in)
{
  std::string r;
  in >> r;
  if (r == "~") {
    return "";
  }
  for (int i = 0; i < r.size(); i++) {
    if (r[i] == '|') {
      r[i] = ' ';
    }
  }
  return r;
}

namespace {
// The chart as its size and runs: how many leagues without a mark, how many
// with, and so on.  Twice over: everything on it, then what's only an outline.
void write_chart_runs(std::ostream &out, const std::vector<char> &chart, bool outline)
{
  std::vector<int> runs;
  bool cur = false;
  int len = 0;
  for (int i = 0; i < chart.size(); i++) {
    bool on = outline ? chart[i] == CHART_OUTLINE : chart[i] != CHART_NONE;
    if (on != cur) {
      runs.push_back(len);
      cur = on;
      len = 0;
    }
    len++;
  }
  runs.push_back(len);
  out << chart.size() << " " << runs.size();
  for (int i = 0; i < runs.size(); i++) out << " " << runs[i];
}

void read_chart_runs(std::istream &in, std::vector<char> &chart, bool outline)
{
  int size = 0, nruns = 0;
  in >> size >> nruns;
  if (!in || size < 0 || size > 1000000) return;
  if (!outline) chart.assign(size, CHART_NONE);
  int at = 0;
  for (int i = 0; i < nruns && in; i++) {
    int len;
    in >> len;
    for (int k = 0; k < len && at < size && at < chart.size(); k++, at++) {
      if (i % 2) chart[at] = outline ? CHART_OUTLINE : CHART_SEEN;
    }
  }
}


void save_item(std::ostream &out, Item &it)
{
  out << it.save_data() << "\n";
}

Item load_item(std::istream &in)
{
  Item it;
  it.load_data(in);
  return it;
}

void save_items(std::ostream &out, std::vector<Item> &items)
{
  out << items.size() << "\n";
  for (int i = 0; i < items.size(); i++) {
    save_item(out, items[i]);
  }
}

std::vector<Item> load_items(std::istream &in)
{
  std::vector<Item> ret;
  int n;
  in >> n;
  for (int i = 0; i < n && in.good(); i++) {
    Item it = load_item(in);
    if (it.is_real()) {
      ret.push_back(it);
    }
  }
  return ret;
}

std::string save_path(const std::string &world)
{
  return SAVE_DIR + "/saves/" + world + ".sav";
}

// Snakeskin: the local map's sector files (SAVE_DIR/<world>/map.X.Y) are
// written whenever you sail out of a sector, not when you save.  So that a
// reload can't bring back things you've since dropped, used or looted, a save
// copies them aside (SAVE_DIR/saves/<world>.sectors) and a load puts that
// copy back.
std::string sector_dir(const std::string &world)
{
  return SAVE_DIR + "/" + world;
}

std::string snapshot_dir(const std::string &world)
{
  return SAVE_DIR + "/saves/" + world + ".sectors";
}

bool copy_file(const std::string &from, const std::string &to)
{
  std::ifstream in(from.c_str(), std::ios::binary);
  std::ofstream out(to.c_str(), std::ios::binary | std::ios::trunc);
  if (!in.is_open() || !out.is_open()) {
    return false;
  }
  out << in.rdbuf();
  return !out.fail();
}

std::vector<std::string> sector_files(const std::string &dir)
{
  std::vector<std::string> all = files_in(dir), ret;
  for (int i = 0; i < all.size(); i++) {
    if (all[i].compare(0, 4, "map.") == 0) {
      ret.push_back(all[i]);
    }
  }
  return ret;
}

// Make `to` hold exactly the sector files in `from`
bool mirror_sectors(const std::string &from, const std::string &to)
{
  if (!directory_exists(to) && !create_directory(to)) {
    return false;
  }
  std::vector<std::string> old = sector_files(to);
  for (int i = 0; i < old.size(); i++) {
    std::remove((to + "/" + old[i]).c_str());
  }
  std::vector<std::string> files = sector_files(from);
  bool ok = true;
  for (int i = 0; i < files.size(); i++) {
    ok = copy_file(from + "/" + files[i], to + "/" + files[i]) && ok;
  }
  return ok;
}

void save_contract(std::ostream &out, const Contract &c)
{
  out << save_str(c.cargo) << " " << c.crates << " " << c.lost << " " <<
         c.value << " " << c.from << " " << c.to << " " << c.faction << " " <<
         c.pay << " " << c.deadline << " " <<
         (c.thief ? 1 : c.overdue ? 2 : 0) << "\n";   // 2: late, not yet theft
}

Contract load_contract(std::istream &in)
{
  Contract c;
  int od;
  c.cargo = load_str(in);
  in >> c.crates >> c.lost >> c.value >> c.from >> c.to >> c.faction >>
        c.pay >> c.deadline >> od;
  c.overdue = (od != 0);
  c.thief = (od == 1);
  return c;
}

void save_ints(std::ostream &out, const std::vector<int> &v)
{
  out << v.size();
  for (int i = 0; i < v.size(); i++) {
    out << " " << v[i];
  }
  out << "\n";
}

void load_ints(std::istream &in, std::vector<int> &v)
{
  int n = 0;
  in >> n;
  v.assign(std::max(0, n), 0);
  for (int i = 0; i < n; i++) {
    in >> v[i];
  }
}

} // namespace

bool save_exists(const std::string &name)
{
  return file_exists(save_path(name));
}

// Snakeskin: a new character in an old voyage's world.  The world part of the
// save as it stands (map, history - who fell, who grew, wars - and overrides),
// then from the game part only what belongs to the world: the clock, item
// numbering (the sector files hold items), cleansed islands, ruins searched,
// fruit picked, live history and its stale tiles, graves' inscriptions and
// burials.  The tags come in a fixed order after the player's things, so they
// are found by scanning tokens, as peek_save does.
bool read_world_carry(const std::string &save, Worldmap* wm, World_carry &c)
{
  c = World_carry();
  std::ifstream in(save_path(save).c_str());
  if (!in.is_open()) return false;
  std::string tag;
  int version;
  in >> tag >> version;
  std::getline(in, tag);
  if (version != SAVE_VERSION) return false;
  if (!wm->load_data(in) || !wm->history.load_data(in, wm) || !wm->load_overrides(in)) {
    return false;
  }
  in >> tag >> version;
  if (tag != "GAME") return false;
  c.time.load_data(in);
  in >> c.item_uid >> c.furniture_uid;
  if (in.fail()) return false;
  c.base_year = c.time.get_year();          // older saves: their first spring
  bool home = false;
  std::string t;
  while (in >> t) {
    if (t == "END") break;
    if (!home) {                            // nothing to find before HOME
      if (t != "HOME") continue;
      home = true;
      int hs, hf, hr;
      in >> hs >> hf >> hr >> std::ws;
      if (isdigit(in.peek())) in >> c.base_year;
    } else if (t == "STORY") {
      int ch, t1, t2, n;
      in >> ch >> t1 >> t2 >> c.threat_relief >> n;
      for (int i = 0; i < n && in; i++) { int id; in >> id; c.cleansed.insert(id); }
    } else if (t == "TRIBUTE") {            // ...then the world's creatures
      int n = 0;
      in >> n;
      for (int i = 0; i < 2 * n && in; i++) { int v; in >> v; }
      in >> n;
      for (int i = 0; i < n && in; i++) {
        World_carry::Creature cr;
        cr.type = load_str(in);
        in >> cr.pos.x >> cr.pos.y >> cr.pos.z >> cr.hp;
        c.creatures.push_back(cr);
      }
    } else if (t == "SEARCHED") {
      int n = 0;
      in >> n;
      for (int i = 0; i < n && in; i++) { int s; in >> s; c.searched.insert(s); }
    } else if (t == "PICKED") {
      int n = 0;
      in >> n;
      for (int i = 0; i < n && in; i++) {
        int x, y, k;
        in >> x >> y >> k;
        c.picked[Point(x, y)] = k;
      }
    } else if (t == "LIVE") {
      int n = 0;
      in >> c.world_season >> c.live_events >> n;
      for (int i = 0; i < n && in; i++) { int k; in >> k; c.stale.insert(k); }
    } else if (t == "GRAVES") {
      int n = 0;
      in >> n;
      for (int i = 0; i < n && in; i++) {
        Point p;
        in >> p.x >> p.y;
        c.grave_names[p] = load_str(in);
      }
    } else if (t == "BURIED") {
      int n = 0;
      in >> n;
      for (int i = 0; i < n && in; i++) {
        Point p;
        int turn;
        in >> p.x >> p.y >> turn;
        c.grave_buried[p] = turn;
      }
      break;                                // the rest is the old character's
    }
  }
  c.ok = home;
  return c.ok;
}

// The old voyage's local map as it was saved (its snapshot; else its live
// sector folder) becomes the new save's sector folder
bool copy_world_sectors(const std::string &from_save, const std::string &to)
{
  std::string src = snapshot_dir(from_save);
  if (!directory_exists(src)) src = sector_dir(from_save);
  if (!directory_exists(src)) return true;  // never left her first sector
  return mirror_sectors(src, sector_dir(to));
}

// Snakeskin: a world's name is also its sector folder and save file, and a new
// game wipes that folder - so never one that's in use, or that can't be a file
std::string world_name_problem(const std::string &name)
{
  if (name.empty()) return "It needs a name.";
  for (size_t i = 0; i < name.size(); i++) {
    char ch = name[i];
    if (!isalnum((unsigned char)ch) && ch != ' ' && ch != '-' && ch != '\'') {
      return "Letters, numbers, spaces, - and ' only.";
    }
  }
  if (name[0] == ' ' || name[name.size() - 1] == ' ') return "No spaces at the ends.";
  std::string low = no_caps(name);
  static const char* reserved[] = { "saves", "worlds", "con", "prn", "aux", "nul" };
  for (size_t i = 0; i < sizeof(reserved) / sizeof(reserved[0]); i++) {
    if (low == reserved[i]) return "That name can't be used.";
  }
  if (low.size() == 4 && (low.compare(0, 3, "com") == 0 || low.compare(0, 3, "lpt") == 0) &&
      isdigit((unsigned char)low[3])) {
    return "That name can't be used.";
  }
  if (directory_exists(sector_dir(name)) || file_exists(save_path(name)) ||
      directory_exists(snapshot_dir(name)) ||
      file_exists(SAVE_DIR + "/worlds/" + name + ".map")) {
    return "There is already a world of that name.";
  }
  return "";
}

// "Cantoral (Joss Hale)": the world, and whose game this is - never a name a
// save, sector folder or kept world already has
std::string save_name_for(Worldmap* wm, const std::string &who,
                          const std::vector<std::string> &kept)
{
  std::string w;
  for (size_t i = 0; i < who.size(); i++) {
    char ch = who[i];
    if (isalnum((unsigned char)ch) || ch == ' ' || ch == '-' || ch == '\'') w += ch;
  }
  while (!w.empty() && w[w.size() - 1] == ' ') w.erase(w.size() - 1);
  std::string base = wm->world_title() + (w.empty() ? "" : " (" + w + ")");
  std::string name = base;
  for (int k = 2; k < 500; k++) {
    if (!directory_exists(sector_dir(name)) && !file_exists(save_path(name)) &&
        !directory_exists(snapshot_dir(name)) &&
        std::find(kept.begin(), kept.end(), name) == kept.end()) {
      break;
    }
    name = base + " " + std::to_string(k);
  }
  return name;
}

bool Game::save_game()
{
  if (!worldmap || !player || !map) {
    return false;
  }
  std::string dir = SAVE_DIR + "/saves";
  if (!directory_exists(dir) && !create_directory(dir)) {
    popup("Couldn't create %s.", dir.c_str());
    return false;
  }
  drop_burial_bodies();      // bodies being carried to the churchyard
  town_put_down();           // and the wood and the fish
  SUBMAP_POOL.save_all();    // the local map, as it is now
  if (!mirror_sectors(sector_dir(worldmap->get_name()),
                      snapshot_dir(worldmap->get_name()))) {
    popup("Couldn't copy the map sectors aside; a reload may not match.");
  }

  std::ofstream out(save_path(worldmap->get_name()).c_str());
  if (!out.is_open()) {
    popup("Couldn't write the save file.");
    return false;
  }
  out << "SNAKESKIN_SAVE " << SAVE_VERSION << "\n";
  out << worldmap->save_data() << "\n";
  worldmap->history.save_data(out);
  worldmap->save_overrides(out);

  out << "GAME " << SAVE_VERSION << "\n";
  out << time.save_data() << "\n";
  out << next_item_uid << " " << next_furniture_uid << "\n";

// The player
  Player* p = player;
  Tripoint pa = to_absolute(p->pos);
  out << save_str(p->name) << " " << (p->male ? 1 : 0) << " " <<
         save_str(p->profession ? p->profession->name : "") << "\n";
  out << pa.x << " " << pa.y << " " << pa.z << "\n";
  Stats &st = p->stats;
  out << st.strength << " " << st.dexterity << " " << st.intelligence << " " <<
         st.perception << " " << st.strength_max << " " << st.dexterity_max <<
         " " << st.intelligence_max << " " << st.perception_max << "\n";
  out << p->skills.save_data() << "\n";
  out << p->traits.size();
  for (int i = 0; i < p->traits.size(); i++) {
    out << " " << (p->traits[i] ? 1 : 0);
  }
  out << "\n";
  out << p->experience << " " << p->hunger << " " << p->thirst << " " <<
         p->fatigue << " " << p->stomach_food << " " << p->stomach_water <<
         " " << p->pain << " " << p->painkill << " " << p->morale << "\n";
  for (int i = 0; i < HP_PART_MAX; i++) {
    out << p->current_hp[i] << " " << p->max_hp[i] << " ";
  }
  out << "\n" << p->effects.size() << "\n";
  for (int i = 0; i < p->effects.size(); i++) {
    Status_effect &e = p->effects[i];
    out << int(e.type) << " " << e.duration << " " << e.level << " " <<
           e.step_down.size();
    for (int k = 0; k < e.step_down.size(); k++) {
      out << " " << e.step_down[k];
    }
    out << "\n";
  }
  out << p->chapters_read.size();
  for (std::map<std::string, int>::iterator it = p->chapters_read.begin();
       it != p->chapters_read.end(); it++) {
    out << " " << save_str(it->first) << " " << it->second;
  }
  out << "\n";
  save_item(out, p->weapon);
  save_items(out, p->inventory);
  save_items(out, p->items_worn);

// The boat
  out << (aboard ? 1 : 0) << " " << (boat.exists ? 1 : 0) << " " <<
         boat.pos.x << " " << boat.pos.y << " " << boat.pos.z << " " <<
         save_str(boat.name) << " " << boat.cls << " " << boat.plating << " " <<
         boat.engine << " " << boat.hold_level << " " << boat.invested << " " <<
         boat.guns_mg << " " << boat.guns_cannon << " " << boat.mg_ammo <<
         " " << boat.shells << " " << boat.cannon_ready << " " << boat.hull <<
         " " << boat.headx << " " << boat.heady << "\n";

// Money, cargo, standing, weather, navigation
  out << cash << " " << last_port << " " << nav_target << " " << storm_left <<
         " " << wind_dx << " " << wind_dy << " " << raider_faction << " " <<
         patrol_faction << " " << sea_calm << "\n";
  out << contracts.size() << "\n";
  for (int i = 0; i < contracts.size(); i++) {
    save_contract(out, contracts[i]);
  }
  out << standing.size();
  for (int i = 0; i < standing.size(); i++) {
    out << " " << standing[i];
  }
  out << "\n";
  out << "GRUDGE " << grudge.size();
  for (int i = 0; i < grudge.size(); i++) {
    out << " " << grudge[i];
  }
  out << "\n";
  out << "HOME " << home_settlement << " " << home_faction << " " << home_role << " " <<
         TIME_BASE_YEAR << "\n";
  {
    History &sh = worldmap->history;
    out << "STORY " << story_chapter << " " << story_target << " " << story_target2 <<
           " " << sh.threat_relief << " " << sh.cleansed.size();
    for (std::set<int>::iterator it = sh.cleansed.begin(); it != sh.cleansed.end(); it++) {
      out << " " << *it;
    }
    int nq = 0;
    for (int i = 0; i < quests.size(); i++) if (quests[i].story) nq++;
    out << " " << nq;
    for (int i = 0; i < quests.size(); i++) {
      if (quests[i].story) out << " " << i << " " << quests[i].story;
    }
    out << "\n";
  }
  out << "TRIBUTE " << tribute_day.size();
  for (std::map<int, int>::iterator it = tribute_day.begin(); it != tribute_day.end(); it++) {
    out << " " << it->first << " " << it->second;
  }
  out << "\n";

// Monsters around you
  int count = 0;
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    if ((*it)->is_monster() && !(*it)->dead && !crew_ship.count((*it)->uid)) count++;
  }
  out << count << "\n";
  for (std::list<Entity*>::iterator it = entities.instances.begin();
       it != entities.instances.end(); it++) {
    if (!(*it)->is_monster() || (*it)->dead || crew_ship.count((*it)->uid)) continue;
    Monster* mon = static_cast<Monster*>(*it);   // ships sail off; new ones come
    Tripoint a = to_absolute(mon->pos);
    out << save_str(mon->type ? mon->type->name : "") << " " << a.x << " " <<
           a.y << " " << a.z << " " << mon->current_hp << "\n";
  }
// Job boards and the day's markets, so reloading doesn't reroll the offers or
// reset prices
  out << "BOARDS " << boards.size() << "\n";
  for (std::map<int, Port_board>::iterator it = boards.begin();
       it != boards.end(); it++) {
    out << it->first << " " << it->second.turn_made << " " <<
           it->second.offers.size() << "\n";
    for (int i = 0; i < it->second.offers.size(); i++) {
      save_contract(out, it->second.offers[i]);
    }
  }
  out << "MARKETS " << markets.size() << "\n";
  for (std::map<int, Market_state>::iterator it = markets.begin();
       it != markets.end(); it++) {
    out << it->first << " " << it->second.day << "\n";
    save_ints(out, it->second.stock);
    save_ints(out, it->second.bought);
    save_ints(out, it->second.sold);
  }
// Goals and what counts toward them
  out << "GOALS " << p->missions.size() << "\n";
  for (int i = 0; i < p->missions.size(); i++) {
    Mission &m = p->missions[i];
    out << int(m.type) << " " << save_str(m.target_name) << " " <<
           m.target_count << " " << m.original_target_count << " " << m.xp <<
           "\n";
  }
  out << "VISITED " << ports_visited.size();
  for (std::set<int>::iterator it = ports_visited.begin();
       it != ports_visited.end(); it++) {
    out << " " << *it;
  }
  out << "\nSEARCHED " << ruins_searched.size();
  for (std::set<int>::iterator it = ruins_searched.begin();
       it != ruins_searched.end(); it++) {
    out << " " << *it;
  }
  out << "\n";
// The chart as runs (0s, 1s, 0s...), the harbors you know, and the local
// map you've seen
  {
    out << "CHART ";
    write_chart_runs(out, chart, false);
    out << "\nOUTLINE ";
    write_chart_runs(out, chart, true);
    out << "\nHARBORS " << known_harbors.size();
    for (std::set<int>::iterator it = known_harbors.begin();
         it != known_harbors.end(); it++) out << " " << *it;
    out << "\nMEMORY " << tile_memory.size() << "\n";
    const char* hex = "0123456789abcdef";
    for (std::map<long long, std::vector<char> >::iterator it =
         tile_memory.begin(); it != tile_memory.end(); it++) {
      out << it->first << " ";
      const std::vector<char> &v = it->second;
      for (int i = 0; i < v.size(); i += 4) {
        int nib = 0;
        for (int k = 0; k < 4; k++) {
          if (i + k < v.size() && v[i + k]) nib |= (1 << k);
        }
        out << hex[nib];
      }
      out << "\n";
    }
// Snakeskin: which remembered tiles had furniture on them
    out << "MEMFURN " << tile_memory.size() << "\n";
    for (std::map<long long, std::vector<char> >::iterator it =
         tile_memory.begin(); it != tile_memory.end(); it++) {
      out << it->first << " ";
      const std::vector<char> &v = it->second;
      for (int i = 0; i < v.size(); i += 4) {
        int nib = 0;
        for (int k = 0; k < 4; k++) {
          if (i + k < v.size() && v[i + k] == 2) nib |= (1 << k);
        }
        out << hex[nib];
      }
      out << "\n";
    }
  }
  out << "PAINT " << boat.paint << "\n";
  out << "DECK " << boat.deck.size();
  for (int i = 0; i < boat.deck.size(); i++) {
    out << " " << save_str(boat.deck[i]);
  }
  out << "\n";
  out << "QUESTS " << quests.size() << "\n";
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    out << q.type << " " << q.giver << " " << q.faction << " " <<
           save_str(q.giver_name) << " " << save_str(q.target) << " " <<
           q.target_place << " " << q.need << " " << q.have << " " << q.cash <<
           " " << q.xp << " " << q.standing << " " << q.deadline << " " <<
           (q.done ? 1 : 0) << "\n";
  }
// Fruit picked this season (older seasons have grown back)
  int this_season = time.get_year() * 4 + int(time.get_season()), npicked = 0;
  for (std::map<Point, int, Pointcomp>::iterator it = plants_picked.begin();
       it != plants_picked.end(); it++) {
    if (it->second == this_season) npicked++;
  }
  out << "PICKED " << npicked;
  for (std::map<Point, int, Pointcomp>::iterator it = plants_picked.begin();
       it != plants_picked.end(); it++) {
    if (it->second == this_season) {
      out << " " << it->first.x << " " << it->first.y << " " << it->second;
    }
  }
  out << "\n";
// Weather and how warm and wet you are
  out << "CLIMATE " << weather << " " << weather_until << " " << body_band;
  for (int i = 0; i < HP_PART_MAX; i++) {
    out << " " << body_heat[i] << " " << body_wet[i] << " " << body_clock[i];
  }
  out << "\n";
  int nfleet = 0;                                  // optional: boats of yours left moored
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    if (it->second.owned) nfleet++;
  }
  out << "FLEET " << nfleet << "\n";
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    if (!it->second.owned) continue;
    Ship_info &si = it->second;
    out << si.kind << " " << si.pos.x << " " << si.pos.y << " " << si.pos.z << " " <<
           si.hx << " " << si.hy << " " << si.hull << " " << si.hull_max << " " <<
           boat_save_line(si.stored) << "\n";
  }
  out << "BUILT " << built_by_you.size();          // optional: what you built
  for (std::set<Point, Pointcomp>::iterator it = built_by_you.begin();
       it != built_by_you.end(); it++) {
    out << " " << it->x << " " << it->y;
  }
  out << "\n";
  out << "YOURS " << yours_on_ground.size();        // optional: things you dropped
  for (std::set<int>::iterator it = yours_on_ground.begin();
       it != yours_on_ground.end(); it++) {
    out << " " << *it;
  }
  out << "\n";
  out << "LIVE " << world_season << " " << live_events << " " <<   // optional
         SUBMAP_POOL.stale.size();
  for (std::set<int>::iterator it = SUBMAP_POOL.stale.begin();
       it != SUBMAP_POOL.stale.end(); it++) {
    out << " " << *it;
  }
  out << "\n";
  out << "GRAVES " << grave_names.size() << "\n";       // optional: inscriptions
  for (std::map<Point, std::string, Pointcomp>::iterator it = grave_names.begin();
       it != grave_names.end(); it++) {
    out << it->first.x << " " << it->first.y << " " << save_str(it->second) << "\n";
  }
  out << "BURIED " << grave_buried.size();              // optional: when
  for (std::map<Point, int, Pointcomp>::iterator it = grave_buried.begin();
       it != grave_buried.end(); it++) {
    out << " " << it->first.x << " " << it->first.y << " " << it->second;
  }
  out << "\n";
  out << "PRACTICE " << SKILL_MAX;                       // optional: learning by doing
  for (int i = 0; i < SKILL_MAX; i++) out << " " << player->skills.practice[i];
  out << "\n";
  out << "MENDING " << HP_PART_MAX;                     // optional: broken bones
  for (int i = 0; i < HP_PART_MAX; i++) out << " " << player->mend[i] << " " << (player->splinted[i] ? 1 : 0);
  out << "\n";
  out << "GIVERS " << quests.size();                    // optional: who gave each quest
  for (int i = 0; i < quests.size(); i++) {
    Entity* g = quest_giver(quests[i]);
// -2: the giver died; -3: they had one, gone missing (found again at home)
    int gu = quests[i].giver_uid;
    int none = (gu == -2) ? -2 : (gu == -1) ? -1 : -3;
    Tripoint a = g ? to_absolute(g->pos) : Tripoint(none, none, 0);
    out << " " << a.x << " " << a.y << " " << (g && g->uid == quest_mark_uid ? 1 : 0);
  }
  out << "\n";
  {                                                     // optional: people you've met
    std::vector<std::string> lines;
    for (std::map<int, Person>::iterator it = people_known.begin();
         it != people_known.end(); it++) {
      Entity* e = entities.lookup_uid(it->first);
      if (!e || e->dead) continue;
      Tripoint a = to_absolute(e->pos);
      std::stringstream ls;
      ls << " " << a.x << " " << a.y << " " << (it->second.known ? 1 : 0) << " " <<
            it->second.age << " " << (it->second.male ? 1 : 0) << " " << save_str(it->second.name);
      lines.push_back(ls.str());
    }
    out << "PEOPLE2 " << lines.size();
    for (int i = 0; i < lines.size(); i++) out << lines[i];
    out << "\n";
  }
  if (!adrift.empty()) {                     // optional: your crates in the water
    out << "ADRIFT " << adrift.size();
    for (std::map<Point, Adrift_crate, Pointcomp>::iterator it = adrift.begin();
         it != adrift.end(); it++) {
      out << " " << it->first.x << " " << it->first.y << " " <<
             save_str(it->second.cargo) << " " << it->second.value << " " <<
             it->second.from << " " << it->second.to << " " << it->second.faction;
    }
    out << "\n";
  }
  if (!photos.empty()) {                     // optional: photos on your camera
    out << "PHOTOS " << next_photo << " " << photos.size() << "\n";
    for (int i = 0; i < photos.size(); i++) out << photo_save_line(photos[i]) << "\n";
  }
  if (!photos_sold.empty()) {                            // optional: prints harbors bought
    out << "SOLDPHOTOS " << photos_sold.size();
    for (std::set<std::pair<int, int> >::iterator it = photos_sold.begin(); it != photos_sold.end(); it++) {
      out << " " << it->first << " " << it->second;
    }
    out << "\n";
  }
  if (!dig_marks.empty()) {                              // optional: holes not yet found
    out << "DIGMARKS " << dig_marks.size();
    for (std::map<Point, int, Pointcomp>::iterator it = dig_marks.begin(); it != dig_marks.end(); it++) {
      out << " " << it->first.x << " " << it->first.y << " " << it->second;
    }
    out << "\n";
  }
  if (boat.exists && !boat.lockers.empty()) {           // optional: stowed aboard
    out << "LOCKERS " << boat.lockers.size() << "\n";
    for (int i = 0; i < boat.lockers.size(); i++) {
      out << boat.lockers[i].save_data() << "\n";
    }
  }
// Snakeskin (2026-12-19): what older saves lost, one tagged line (or group) each;
// unknown tags are skipped, so later additions don't break this
  out << "XTRA\n";
  out << "serials " << contracts.size();
  for (int i = 0; i < contracts.size(); i++) out << " " << contracts[i].serial;
  out << " " << next_cargo_serial << "\n";
  out << "ap " << player->action_points << "\n";
  if (!survey.empty()) {
    out << "survey " << survey.size();
    std::string packed;
    for (std::map<int, std::string>::iterator it = survey.begin(); it != survey.end(); it++) {
      packed.clear();                          // "12g3w": runs of a letter
      const std::string &c = it->second;
      for (int a = 0, b = 0; a < (int)c.size(); a = b) {
        while (b < (int)c.size() && c[b] == c[a]) b++;
        if (b - a > 1) packed += std::to_string(b - a);
        packed += c[a];
      }
      out << " " << it->first << " " << packed;
    }
    out << "\n";
  }
  town_save(out);
  out << "sighted " << sighted.size();
  for (std::map<int, std::string>::iterator it = sighted.begin(); it != sighted.end(); it++) {
    out << " " << it->first << " ";
    for (int i = 0; i < (int)it->second.size(); i += 4) {
      int v = 0;
      for (int k = 0; k < 4; k++) v = v * 2 + (it->second[i + k] == '1');
      out << "0123456789abcdef"[v];
    }
  }
  out << "\n";
  out << "questtaken " << quests.size();
  for (int i = 0; i < quests.size(); i++) out << " " << quests[i].taken;
  int today = time.get_turn() / DAYS(1), nf = 0;
  for (std::map<int, std::pair<int, int> >::iterator it = fished.begin(); it != fished.end(); it++) nf += it->second.first == today;
  out << "\nfished " << nf;
  for (std::map<int, std::pair<int, int> >::iterator it = fished.begin(); it != fished.end(); it++) {
    if (it->second.first == today) out << " " << it->first << " " << today << " " << it->second.second;
  }
  out << "\ntowndeaths " << town_deaths.size();
  for (std::map<int, int>::iterator it = town_deaths.begin(); it != town_deaths.end(); it++) {
    out << " " << it->first << " " << it->second;
  }
  out << "\n";
  out << "breath " << swim_breath << "\n";
  {
    std::vector<Monster*> mons;               // the same ones, in the same order, as above
    for (std::list<Entity*>::iterator it = entities.instances.begin();
         it != entities.instances.end(); it++) {
      if (!(*it)->is_monster() || (*it)->dead || crew_ship.count((*it)->uid)) continue;
      mons.push_back(static_cast<Monster*>(*it));
    }
    out << "mons " << mons.size() << "\n";
    for (int i = 0; i < mons.size(); i++) {
      Monster* m = mons[i];
      out << (m->has_post ? 1 : 0) << " " << m->post.x << " " << m->post.y << " " << m->post.z <<
             " " << (m->asleep ? 1 : 0) << " " << (m->angry ? 1 : 0) << " " << m->awake_until <<
             " " << m->shots_fired << "\n";
    }
// Held in a trap, or still paying for one: "montraps n" then index, turns held,
// pinned, action points (2026-12-20; a separate tag, so older saves still load)
    std::vector<int> held;
    for (int i = 0; i < mons.size(); i++) {
      if (mons[i]->trapped > 0 || mons[i]->action_points < 0) held.push_back(i);
    }
    if (!held.empty()) {
      out << "montraps " << held.size() << "\n";
      for (int j = 0; j < held.size(); j++) {
        Monster* m = mons[held[j]];
        out << held[j] << " " << m->trapped << " " << (m->trap_pinned ? 1 : 0) << " " <<
               m->action_points << "\n";
      }
    }
  }
  {
    int k = 0;                                // boats of yours left moored, as in FLEET
    for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
      if (!it->second.owned) continue;
      Ship_info &si = it->second;
      if (!si.stored.lockers.empty() || !si.hold.empty()) {
        out << "fleetlockers " << k << " " << si.stored.lockers.size() << " " << si.hold.size() << "\n";
        for (int i = 0; i < si.stored.lockers.size(); i++) out << si.stored.lockers[i].save_data() << "\n";
        for (int i = 0; i < si.hold.size(); i++) out << si.hold[i].save_data() << "\n";
      }
      out << "fleetfuel " << k << " " << si.stored.fuel << "\n";
      if (si.stored.tuning) out << "fleettuning " << k << " " << si.stored.tuning << "\n";
      k++;
    }
  }
  if (boat.exists) out << "fuel " << boat.fuel << "\n";
  if (boat.exists && boat.tuning) out << "tuning " << boat.tuning << "\n";
  for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
    Ship_info &si = it->second;               // derelicts drift where they are, with their loot
    if (si.owned || !si.derelict) continue;
    out << "derelict " << si.kind << " " << si.cls << " " << si.pos.x << " " << si.pos.y << " " <<
           si.pos.z << " " << si.hx << " " << si.hy << " " << si.hull << " " << si.hull_max << " " <<
           si.faction << " " << si.home << " " << si.hold.size() << "\n";
    for (int i = 0; i < si.hold.size(); i++) out << si.hold[i].save_data() << "\n";
    if (si.stripped) out << "stripped " << si.pos.x << " " << si.pos.y << "\n";   // the one above
    if (si.cannon) out << "gunboat " << si.pos.x << " " << si.pos.y << "\n";
    if (si.fuel >= 0) out << "wreckfuel " << si.pos.x << " " << si.pos.y << " " << si.fuel << "\n";
  }
  for (std::map<int, Shop_state>::iterator it = shops.begin(); it != shops.end(); it++) {
    int n = 0;                                // what you've bought and sold at the outfitters
    std::map<std::string, int> &d = it->second.delta;
    for (std::map<std::string, int>::iterator k = d.begin(); k != d.end(); k++) n += k->second != 0;
    if (n == 0) continue;
    out << "shop " << it->first << " " << it->second.period << " " << n << "\n";
    for (std::map<std::string, int>::iterator k = d.begin(); k != d.end(); k++) {
      if (k->second != 0) out << k->second << " " << save_str(k->first) << "\n";
    }
  }
  for (int i = 0; i < sea_notes.size(); i++) {      // messages in bottles
    Sea_note &n = sea_notes[i];
    out << "note " << n.turn << " " << n.kind << " " << n.island << " " << n.tile.x << " " <<
           n.tile.y << " " << n.chart.x << " " << n.chart.y << " " << n.dx << " " << n.dy << " " <<
           n.mark << " " << (n.placed ? 1 : 0) << " " << (n.spotted ? 1 : 0) << " " <<
           (n.found ? 1 : 0) << " " << n.tree.x << " " << n.tree.y << " " << n.cache.x << " " <<
           n.cache.y << " " << save_str(note_escape(n.title)) << " " <<
           save_str(note_escape(n.text)) << "\n";
  }
  if (player->looks.set) {
    out << "looks " << LOOK_MAX;
    for (int i = 0; i < LOOK_MAX; i++) out << " " << player->looks.part(i);
    out << "\n";
  }
  if (on_ship >= 0 && ships.count(on_ship) && !ships[on_ship].derelict) {
    out << "visiting 1\n";                    // aboard a ship under her own crew: she's not kept
  }
  if (!factions_met.empty()) {
    out << "met " << factions_met.size();
    for (std::set<int>::iterator it = factions_met.begin(); it != factions_met.end(); it++) out << " " << *it;
    out << "\n";
  }
  farm_save(out);                             // crops, rain barrels (farming.cpp)
  trap_save(out);                             // your traps (traps.cpp)
  curing_save(out);                           // racks (curing.cpp)
  out << "XEND\n";
  out << "END\n";
  out.close();
  return true;
}

bool Game::load_game(std::string world_name)
{
  std::ifstream in(save_path(world_name).c_str());
  if (!in.is_open()) {
    popup("Couldn't open the save for %s.", world_name.c_str());
    return false;
  }
  std::string tag;
  int version;
  in >> tag >> version;
  std::getline(in, tag);   // rest of the header line
  if (version != SAVE_VERSION) {
    popup("That save is from a different version of Snakeskin.");
    return false;
  }

  worldmap = new Worldmap;
  if (!worldmap->load_data(in) ||
      !worldmap->history.load_data(in, worldmap) ||
      !worldmap->load_overrides(in)) {
    popup("The save file is damaged (world).");
    return false;
  }
  if (!worldmap->has_wildlife()) {   // Snakeskin: worlds made before animals were placed
    worldmap->place_wildlife();
  }

  in >> tag >> version;
  if (tag != "GAME") {
    popup("The save file is damaged (game): expected GAME, read '%s'.",
          tag.substr(0, 40).c_str());
    return false;
  }
  time.load_data(in);
  in >> next_item_uid >> next_furniture_uid;

// The player
  player = new Player;
  player->prep_new_character();
  Player* p = player;
  int male;
  p->name = load_str(in);
  in >> male;
  p->male = (male != 0);
  std::string prof = load_str(in);
  p->profession = prof.empty() ? NULL : PROFESSIONS.lookup_name(prof);
  Tripoint pa;
  in >> pa.x >> pa.y >> pa.z;
  Stats &st = p->stats;
  in >> st.strength >> st.dexterity >> st.intelligence >> st.perception >>
        st.strength_max >> st.dexterity_max >> st.intelligence_max >>
        st.perception_max;
  p->skills.load_data(in);
  int n;
  in >> n;
  p->traits.assign(n, false);
  for (int i = 0; i < n; i++) {
    int t;
    in >> t;
    p->traits[i] = (t != 0);
  }
  in >> p->experience >> p->hunger >> p->thirst >> p->fatigue >>
        p->stomach_food >> p->stomach_water >> p->pain >> p->painkill >>
        p->morale;
  for (int i = 0; i < HP_PART_MAX; i++) {
    in >> p->current_hp[i] >> p->max_hp[i];
  }
  in >> n;
  p->effects.clear();
  for (int i = 0; i < n; i++) {
    Status_effect e;
    int type, steps;
    in >> type >> e.duration >> e.level >> steps;
    e.type = Status_effect_type(type);
    e.step_down.clear();
    for (int k = 0; k < steps; k++) {
      int sd;
      in >> sd;
      e.step_down.push_back(sd);
    }
    p->effects.push_back(e);
  }
  in >> n;
  p->chapters_read.clear();
  for (int i = 0; i < n; i++) {
    std::string book = load_str(in);
    int ch;
    in >> ch;
    p->chapters_read[book] = ch;
  }
  p->weapon = load_item(in);
  p->inventory = load_items(in);
  p->items_worn = load_items(in);
  p->missions.clear();     // goals are read near the end (GOALS)

// The boat
  int ab, ex;
  in >> ab >> ex >> boat.pos.x >> boat.pos.y >> boat.pos.z;
  boat.name = load_str(in);
  in >> boat.cls >> boat.plating >> boat.engine >> boat.hold_level >>
        boat.invested >> boat.guns_mg >> boat.guns_cannon >> boat.mg_ammo >>
        boat.shells >> boat.cannon_ready >> boat.hull >> boat.headx >>
        boat.heady;
  aboard = (ab != 0);
  boat.exists = (ex != 0);
  int hull = boat.hull;
  boat.hull_max = boat.hull = 1;
  boat.recompute();
  boat.hull = std::min(hull, boat.hull_max);
  boat.fuel = boat.fuel_max;               // a save from before diesel: full (XTRA "fuel")

// Money, cargo, standing, weather, navigation
  in >> cash >> last_port >> nav_target >> storm_left >> wind_dx >> wind_dy >>
        raider_faction >> patrol_faction >> sea_calm;
  in >> n;
  contracts.clear();
  for (int i = 0; i < n; i++) {
    contracts.push_back(load_contract(in));
  }
  in >> n;
  standing.assign(n, 0);
  for (int i = 0; i < n; i++) {
    in >> standing[i];
  }
// Grudges came later; older saves don't have them
  {
    std::streampos before = in.tellg();
    std::string tag;
    grudge.clear();
    if (in >> tag && tag == "GRUDGE") {
      in >> n;
      grudge.assign(n, 0);
      for (int i = 0; i < n; i++) {
        in >> grudge[i];
      }
    } else {
      in.clear();
      in.seekg(before);
    }
  }
// Home (newer saves); older ones started on the home island
  {
    std::streampos before = in.tellg();
    std::string tag;
    home_settlement = worldmap->start_settlement;
    if (home_settlement < 0 && !worldmap->history.islands.empty()) {
      home_settlement = worldmap->history.islands[0].settlement;
    }
    home_faction = home_settlement >= 0 ?
                   worldmap->history.settlements[home_settlement].faction : -1;
    home_role = 0;
    in >> std::ws;            // peek, don't seek: text-mode seeks drift
    TIME_BASE_YEAR = time.get_year();   // older saves: their first spring
    if (in.peek() == 'H') {
      in >> tag >> home_settlement >> home_faction >> home_role;
      in >> std::ws;
      if (isdigit(in.peek())) in >> TIME_BASE_YEAR;
    }
    story_chapter = 1;
    story_target = story_target2 = -1;
    story_marks.clear();
    in >> std::ws;
    if (in.peek() == 'S') {
      History &sh = worldmap->history;
      int nc, nq;
      in >> tag >> story_chapter >> story_target >> story_target2 >> sh.threat_relief >> nc;
      sh.cleansed.clear();
      for (int i = 0; i < nc; i++) {
        int id;
        in >> id;
        sh.cleansed.insert(id);
      }
      in >> nq;
      for (int i = 0; i < nq; i++) {
        int qi, ch;
        in >> qi >> ch;
        story_marks.push_back(std::make_pair(qi, ch));
      }
    }
    tribute_day.clear();
    in >> std::ws;
    if (in.peek() == 'T') {
      int n2;
      in >> tag >> n2;
      for (int i = 0; i < n2; i++) {
        int k, v;
        in >> k >> v;
        tribute_day[k] = v;
      }
    }
  }

// The map around the player
  Point wt(pa.x / SUBMAP_SIZE, pa.y / SUBMAP_SIZE);
  SUBMAP_POOL.reset();
  if (directory_exists(snapshot_dir(worldmap->get_name()))) {
    mirror_sectors(snapshot_dir(worldmap->get_name()),
                   sector_dir(worldmap->get_name()));
  }
  SUBMAP_POOL.load_area_centered_on(wt.x, wt.y);
  map = new Map;
  entities.clear();         // Snakeskin: before the map spawns what's due here (was after: lost)
  active_items.clear();     // pointers into the game we're leaving
  map->generate(worldmap, wt.x - MAP_SIZE / 2, wt.y - MAP_SIZE / 2,
                pa.z);   // Snakeskin: the level you saved on (upstairs, underground)
  entities.add_entity(player);
  player->pos = to_local(pa);

// Monsters
  std::vector<Monster*> loaded_mons;        // in save order (XTRA "mons" follows them)
  in >> n;
  for (int i = 0; i < n; i++) {
    std::string type = load_str(in);
    Tripoint a;
    int hp;
    in >> a.x >> a.y >> a.z >> hp;
    Monster_type* mt = MONSTER_TYPES.lookup_name(type);
    Tripoint loc = to_local(a);
    loaded_mons.push_back(NULL);
    if (!mt || entities.entity_at(loc)) {
      continue;
    }
    Monster* mon = new Monster(mt);
    mon->pos = loc;
    mon->current_hp = hp;
    entities.add_entity(mon);
    loaded_mons.back() = mon;
  }
// Job boards and markets (older saves don't have them; they rebuild)
  boards.clear();
  markets.clear();
  shops.clear();
  factions_met.clear();
  sea_notes.clear();
  waters_now = -2;
  waters_told = -1;
  waters_told_turn = 0;
  {
    std::string t;
    in >> t;
    if (t == "BOARDS") {
      in >> n;
      for (int i = 0; i < n; i++) {
        int s, offers;
        in >> s;
        Port_board &b = boards[s];
        in >> b.turn_made >> offers;
        for (int k = 0; k < offers; k++) {
          b.offers.push_back(load_contract(in));
        }
      }
      in >> t;
    }
    if (t == "MARKETS") {
      in >> n;
      for (int i = 0; i < n; i++) {
        int s;
        in >> s;
        Market_state &m = markets[s];
        in >> m.day;
        load_ints(in, m.stock);
        load_ints(in, m.bought);
        load_ints(in, m.sold);
      }
      in >> t;
    }
    ports_visited.clear();
    ruins_searched.clear();
    if (t == "GOALS") {
      in >> n;
      player->missions.clear();
      for (int i = 0; i < n; i++) {
        Mission m;
        int type;
        in >> type;
        m.type = Mission_type(type);
        m.target_name = load_str(in);
        in >> m.target_count >> m.original_target_count >> m.xp;
        m.personal = true;
        m.status = MISSION_STATUS_ACTIVE;
        if (m.type > MISSION_READ_GENRE && m.type < MISSION_MAX) {
          player->missions.push_back(m);
        }
      }
      in >> t;
    }
    if (t == "VISITED") {
      in >> n;
      for (int i = 0; i < n; i++) {
        int s;
        in >> s;
        ports_visited.insert(s);
      }
      in >> t;
    }
    if (t == "SEARCHED") {
      in >> n;
      for (int i = 0; i < n; i++) {
        int s;
        in >> s;
        ruins_searched.insert(s);
      }
      in >> t;
    }
    chart.clear();
    known_harbors.clear();
    tile_memory.clear();
    survey.clear();
    survey_hash.clear();
    fished.clear();
    routines.clear();
    places_in_town.clear();
    town_deaths.clear();
    survey_at = Point(-1, -1);
    bool had_chart = false;
    if (t == "CHART") {
      read_chart_runs(in, chart, false);
      had_chart = true;
      in >> t;
    }
    if (t == "OUTLINE") {              // (newer saves: which of it is only by report)
      read_chart_runs(in, chart, true);
      in >> t;
    }
    if (t == "HARBORS") {
      in >> n;
      for (int i = 0; i < n; i++) {
        int s;
        in >> s;
        known_harbors.insert(s);
      }
      in >> t;
    }
    if (t == "MEMORY") {
      in >> n;
      for (int i = 0; i < n; i++) {
        long long key;
        std::string bits;
        in >> key >> bits;
        std::vector<char> &v = tile_memory[key];
        v.assign(SUBMAP_SIZE * SUBMAP_SIZE, 0);
        for (int k = 0; k < bits.size(); k++) {
          char c = bits[k];
          int nib = (c >= 'a') ? c - 'a' + 10 : c - '0';
          for (int b = 0; b < 4; b++) {
            if (k * 4 + b < v.size() && (nib & (1 << b))) v[k * 4 + b] = 2;
          }
        }
      }
      in >> t;
// Snakeskin: the furniture flags (an older save keeps everything it showed)
      if (t == "MEMFURN") {
        in >> n;
        for (int i = 0; i < n; i++) {
          long long key;
          std::string bits;
          in >> key >> bits;
          std::vector<char> &v = tile_memory[key];
          if (v.empty()) v.assign(SUBMAP_SIZE * SUBMAP_SIZE, 0);
          for (int k = 0; k < bits.size(); k++) {
            char c = bits[k];
            int nib = (c >= 'a') ? c - 'a' + 10 : c - '0';
            for (int b = 0; b < 4; b++) {
              int idx = k * 4 + b;
              if (idx < v.size() && v[idx] != 0) v[idx] = (nib & (1 << b)) ? 2 : 1;
            }
          }
        }
        in >> t;
      }
    }
    if (!had_chart) {   // an older save: it keeps the whole chart
      chart.assign(WORLDMAP_SIZE * WORLDMAP_SIZE, 1);
      for (int s = 0; s < worldmap->history.settlements.size(); s++) {
        known_harbors.insert(s);
      }
    }
    worldmap->chart_known = &chart;
    worldmap->chart_harbors = &known_harbors;
    worldmap->chart_factions = &factions_met;
    boat.paint = 0;
    if (t == "PAINT") {
      in >> boat.paint;
      in >> t;
    }
    if (t == "DECK") {
      in >> n;
      boat.deck.clear();
      for (int i = 0; i < n; i++) {
        boat.deck.push_back(load_str(in));
      }
      boat.recompute();
      boat.hull = std::min(hull, boat.hull_max);   // Snakeskin: the plating's share counts once
      in >> t;
    }
    quests.clear();
    if (t == "QUESTS") {
      in >> n;
      for (int i = 0; i < n; i++) {
        Quest q;
        int done;
        in >> q.type >> q.giver >> q.faction;
        q.giver_name = load_str(in);
        q.target = load_str(in);
        if (q.target.compare(0, 9, "islander:") == 0) {
          q.faction_target = atoi(q.target.c_str() + 9);
        }
        in >> q.target_place >> q.need >> q.have >> q.cash >> q.xp >>
              q.standing >> q.deadline >> done;
        q.done = (done != 0);
        quests.push_back(q);
      }
    }
  }
  plants_picked.clear();
  in >> std::ws;
  if (in.peek() == 'P') {                    // optional: PICKED
    std::string pt;
    int n = 0;
    in >> pt >> n;
    for (int i = 0; i < n; i++) {
      int x, y, k;
      in >> x >> y >> k;
      plants_picked[Point(x, y)] = k;
    }
  }
  in >> std::ws;
  if (in.peek() == 'C') {                    // optional: CLIMATE
    std::string ct;
    in >> ct >> weather >> weather_until >> body_band;
    for (int i = 0; i < HP_PART_MAX; i++) {
      in >> body_heat[i] >> body_wet[i] >> body_clock[i];
    }
  } else {
    weather = WEATHER_CLEAR;
    weather_until = 0;
  }
  in >> std::ws;
  std::vector<int> fleet_ids;               // in save order (XTRA "fleetlockers" follows them)
  if (in.peek() == 'F') {                    // optional: FLEET
    std::string ft;
    int n = 0;
    in >> ft >> n;
    for (int i = 0; i < n; i++) {
      Ship_info si;
      in >> si.kind >> si.pos.x >> si.pos.y >> si.pos.z >> si.hx >> si.hy >> si.hull >>
            si.hull_max;
      si.stored = boat_load_line(in);
      si.cls = si.stored.cls;
      si.faction = si.home = -1;
      si.dest = Point(si.pos.x, si.pos.y);
      si.goal = Point(-1, -1);
      si.next_move = 0;
      si.sated = si.angry = si.recall = false;
      si.derelict = si.owned = true;
      si.fetch = false;
      si.fetch_stuck = 0;
      si.stuck = si.shore_quiet = 0;
      si.best_d = 999999;
      fleet_ids.push_back(next_ship_id);
      ships[next_ship_id++] = si;
    }
  }
  built_by_you.clear();
  in >> std::ws;
  if (in.peek() == 'B') {                    // optional: BUILT
    std::string bt;
    int n = 0;
    in >> bt >> n;
    for (int i = 0; i < n; i++) {
      int x, y;
      in >> x >> y;
      built_by_you.insert(Point(x, y));
    }
  }
  yours_on_ground.clear();
  in >> std::ws;
  if (in.peek() == 'Y') {                    // optional: YOURS
    std::string yt;
    int n = 0;
    in >> yt >> n;
    for (int i = 0; i < n; i++) {
      int uid;
      in >> uid;
      yours_on_ground.insert(uid);
    }
  }
  world_season = -1;
  live_events = worldmap->history.events.size();
  SUBMAP_POOL.stale.clear();
  in >> std::ws;
  if (in.peek() == 'L') {                    // optional: LIVE
    std::string lt;
    int n = 0;
    in >> lt >> world_season >> live_events >> n;
    for (int i = 0; i < n; i++) {
      int t;
      in >> t;
      SUBMAP_POOL.stale.insert(t);
    }
  }
  grave_names.clear();
  in >> std::ws;
  if (in.peek() == 'G') {                    // optional: GRAVES
    std::string gt;
    int n = 0;
    in >> gt >> n;
    for (int i = 0; i < n; i++) {
      Point p;
      in >> p.x >> p.y;
      grave_names[p] = load_str(in);
    }
  }
  grave_buried.clear();
  in >> std::ws;
  if (in.peek() == 'B') {                    // optional: BURIED
    std::string bt;
    int n = 0;
    in >> bt >> n;
    for (int i = 0; i < n; i++) {
      Point p;
      int turn;
      in >> p.x >> p.y >> turn;
      grave_buried[p] = turn;
    }
  }
  in >> std::ws;
  if (in.peek() == 'P') {                    // optional: PRACTICE
    std::string pt;
    int n = 0;
    in >> pt >> n;
    for (int i = 0; i < n; i++) {
      int v = 0;
      in >> v;
      if (i < SKILL_MAX) player->skills.practice[i] = v;
    }
  }
  in >> std::ws;
  if (in.peek() == 'M') {                    // optional: MENDING
    std::string mt;
    int n = 0;
    in >> mt >> n;
    for (int i = 0; i < n; i++) {
      int m = 0, sp = 0;
      in >> m >> sp;
      if (i < HP_PART_MAX) { player->mend[i] = m; player->splinted[i] = (sp != 0); }
    }
  }
  quest_mark_uid = -1;
  in >> std::ws;
  if (in.peek() == 'G') {                    // optional: GIVERS
    std::string gt;
    int n = 0;
    in >> gt >> n;
    for (int i = 0; i < n; i++) {
      int ax = -1, ay = -1, marked = 0;
      in >> ax >> ay >> marked;
      if (i >= quests.size() || ax == -1) continue;
      if (ax < 0) {                            // -2 dead, -3 missing
        quests[i].giver_uid = ax;
        continue;
      }
      Entity* e = entities.entity_at(to_local(Tripoint(ax, ay, 0)));
      if (e && e != player) {
        quests[i].giver_uid = e->uid;
        if (marked) quest_mark_uid = e->uid;
      } else {
        quests[i].giver_uid = -3;              // turns up again at home
      }
    }
  }
  people_known.clear();
  in >> std::ws;
  if (in.peek() == 'P') {                    // optional: PEOPLE
    std::string pt;
    int n = 0;
    in >> pt >> n;
    for (int i = 0; i < n; i++) {
      int ax, ay, known, age, male = -1;
      in >> ax >> ay >> known >> age;
      if (pt == "PEOPLE2") in >> male;
      std::string name = load_str(in);
      Entity* e = entities.entity_at(to_local(Tripoint(ax, ay, 0)));
      if (!e || e == player) continue;
      Person p;
      p.name = name;
      p.age = age;
      p.known = (known != 0);
      p.male = (male >= 0) ? (male != 0) : islander_male(e->uid, e->get_name());
      people_known[e->uid] = p;
    }
  }
  adrift.clear();
  in >> std::ws;
  if (in.peek() == 'A') {                    // optional: ADRIFT
    std::string at;
    int n = 0;
    in >> at >> n;
    for (int i = 0; i < n; i++) {
      int x, y;
      Adrift_crate ad;
      in >> x >> y;
      ad.cargo = load_str(in);
      in >> ad.value >> ad.from >> ad.to >> ad.faction;
      adrift[Point(x, y)] = ad;
    }
  }
  photos.clear();
  next_photo = 1;
  in >> std::ws;
  if (in.peek() == 'P') {                    // optional: PHOTOS
    std::string pt;
    int n = 0;
    in >> pt >> next_photo >> n;
    for (int i = 0; i < n; i++) {
      Photo ph;
      if (!photo_load_line(in, ph)) break;
      photos.push_back(ph);
    }
  }
  in >> std::ws;
  photos_sold.clear();
  if (in.peek() == 'S') {                    // optional: SOLDPHOTOS
    std::string pt;
    int n = 0;
    in >> pt >> n;
    for (int i = 0; i < n; i++) {
      int a, b;
      in >> a >> b;
      photos_sold.insert(std::make_pair(a, b));
    }
    in >> std::ws;
  }
  dig_marks.clear();
  if (in.peek() == 'D') {                    // optional: DIGMARKS
    std::string dt;
    int n = 0;
    in >> dt >> n;
    for (int i = 0; i < n; i++) {
      int x, y, f;
      in >> x >> y >> f;
      dig_marks[Point(x, y)] = f;
    }
  }
  in >> std::ws;
  boat.lockers.clear();
  if (in.peek() == 'L') {                    // optional: LOCKERS
    std::string lt;
    int n = 0;
    in >> lt >> n;
    for (int i = 0; i < n; i++) {
      Item it;
      if (!it.load_data(in)) break;
      boat.lockers.push_back(it);
    }
  }
  in >> std::ws;
  int saved_ap = 0, visiting = 0;
  bool have_ap = false;
  if (in.peek() == 'X') {                    // optional: XTRA (see save_game)
    std::string tag;
    in >> tag;
    while (in >> tag && tag != "XEND") {
      if (tag == "serials") {
        int nc = 0;
        in >> nc;
        for (int i = 0; i < nc; i++) {
          int s = 0;
          in >> s;
          if (i < contracts.size()) contracts[i].serial = s;
        }
        in >> next_cargo_serial;
      } else if (tag == "survey") {
        int ns = 0;
        in >> ns;
        for (int i = 0; i < ns; i++) {
          int key = 0;
          std::string packed, cells;
          in >> key >> packed;
          int run = 0;
          for (int k = 0; k < (int)packed.size() && cells.size() < 4096; k++) {
            if (packed[k] >= '0' && packed[k] <= '9') {
              run = std::min(4096, run * 10 + packed[k] - '0');
              continue;
            }
            cells.append(std::max(1, run), packed[k]);
            run = 0;
          }
          survey[key] = cells;
        }
      } else if (town_load(in, tag)) {
      } else if (tag == "sighted") {
        int ns = 0;
        in >> ns;
        for (int i = 0; i < ns; i++) {
          int key = 0;
          std::string hex, all;
          in >> key >> hex;
          for (int k = 0; k < (int)hex.size(); k++) {
            int v = hex[k] <= '9' ? hex[k] - '0' : hex[k] - 'a' + 10;
            for (int b = 3; b >= 0; b--) all += v >> b & 1 ? '1' : '0';
          }
          if (all.size() == SURVEY_SIDE * SURVEY_SIDE) sighted[key] = all;
        }
      } else if (tag == "questtaken") {
        int nq = 0;
        in >> nq;
        for (int i = 0; i < nq; i++) {
          int turn = 0;
          in >> turn;
          if (i < quests.size()) quests[i].taken = turn;
        }
      } else if (tag == "fished") {
        int nf = 0;
        in >> nf;
        for (int i = 0; i < nf; i++) {
          int key = 0, day = 0, n = 0;
          in >> key >> day >> n;
          fished[key] = std::make_pair(day, n);
        }
      } else if (tag == "towndeaths") {
        int nt = 0;
        in >> nt;
        for (int i = 0; i < nt; i++) {
          int town = 0, n = 0;
          in >> town >> n;
          town_deaths[town] = n;
        }
      } else if (tag == "ap") {
        in >> saved_ap;
        have_ap = true;
      } else if (tag == "crops" || tag == "crops2" || tag == "rain") {
        farm_load(in, tag);
      } else if (tag == "traps") {
        trap_load(in);
      } else if (tag == "racks") {
        curing_load(in);
      } else if (tag == "breath") {
        in >> swim_breath;
      } else if (tag == "mons") {
        int nm = 0;
        in >> nm;
        for (int i = 0; i < nm; i++) {
          int hp_, as, an, au, sf;
          Tripoint p;
          in >> hp_ >> p.x >> p.y >> p.z >> as >> an >> au >> sf;
          Monster* m = i < loaded_mons.size() ? loaded_mons[i] : NULL;
          if (!m) continue;
          m->has_post = (hp_ != 0);
          m->post = p;
          m->asleep = (as != 0);
          m->angry = (an != 0);
          m->awake_until = au;
          m->shots_fired = sf;
        }
      } else if (tag == "montraps") {
        int nm = 0;
        in >> nm;
        for (int i = 0; i < nm; i++) {
          int idx = -1, tr = 0, pin = 0, ap = 0;
          in >> idx >> tr >> pin >> ap;
          Monster* m = (idx >= 0 && idx < loaded_mons.size()) ? loaded_mons[idx] : NULL;
          if (!m) continue;
          m->trapped = tr;
          m->trap_pinned = (pin != 0);
          m->action_points = ap;
        }
      } else if (tag == "fleetlockers") {
        int k = 0, nl = 0, nh = 0;
        in >> k >> nl >> nh;
        Ship_info* si = (k >= 0 && k < fleet_ids.size() && ships.count(fleet_ids[k])) ?
                        &ships[fleet_ids[k]] : NULL;
        for (int i = 0; i < nl + nh; i++) {
          Item it;
          if (!it.load_data(in)) break;
          if (!si) continue;
          if (i < nl) si->stored.lockers.push_back(it);
          else si->hold.push_back(it);
        }
      } else if (tag == "derelict") {
        Ship_info si;
        int nh = 0;
        in >> si.kind >> si.cls >> si.pos.x >> si.pos.y >> si.pos.z >> si.hx >> si.hy >>
              si.hull >> si.hull_max >> si.faction >> si.home >> nh;
        for (int i = 0; i < nh; i++) {
          Item it;
          if (!it.load_data(in)) break;
          si.hold.push_back(it);
        }
        si.dest = Point(si.pos.x, si.pos.y);
        si.goal = Point(-1, -1);
        si.next_move = 0;
        si.sated = si.angry = si.recall = si.owned = si.fetch = false;
        si.derelict = true;
        si.fetch_stuck = si.stuck = si.shore_quiet = 0;
        si.best_d = 999999;
        ships[next_ship_id++] = si;
      } else if (tag == "shop") {
        int key = 0, period = 0, n = 0;
        in >> key >> period >> n;
        shops[key].period = period;
        for (int i = 0; i < n; i++) {
          int d = 0;
          in >> d;
          shops[key].delta[load_str(in)] = d;
        }
      } else if (tag == "note") {
        Sea_note n;
        int p = 0, sp = 0, fo = 0;
        n.tree = n.cache = Tripoint(0, 0, 0);
        in >> n.turn >> n.kind >> n.island >> n.tile.x >> n.tile.y >> n.chart.x >> n.chart.y >>
              n.dx >> n.dy >> n.mark >> p >> sp >> fo >> n.tree.x >> n.tree.y >> n.cache.x >> n.cache.y;
        n.title = note_unescape(load_str(in));
        n.text = note_unescape(load_str(in));
        n.placed = p != 0;
        n.spotted = sp != 0;
        n.found = fo != 0;
        if (n.mark < 0 || n.mark > 2) n.mark = 0;
        if (in && (n.kind == 3 || (n.island >= 0 && n.island < worldmap->history.islands.size()))) sea_notes.push_back(n);
      } else if (tag == "met") {
        int n = 0;
        in >> n;
        for (int i = 0; i < n; i++) {
          int f = -1;
          in >> f;
          if (f >= 0 && f < worldmap->history.factions.size()) factions_met.insert(f);
        }
      } else if (tag == "looks") {
        int n = 0;
        in >> n;
        for (int i = 0; i < n; i++) {
          int v = 0;
          in >> v;
          if (i < LOOK_MAX) player->looks.part(i) = std::max(0, std::min(looks_count(i) - 1, v));
        }
        player->looks.set = true;
      } else if (tag == "visiting") {
        in >> visiting;
      } else if (tag == "gunboat") {
        int sx = 0, sy = 0;
        in >> sx >> sy;
        for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
          if (!it->second.owned && it->second.pos.x == sx && it->second.pos.y == sy) {
            it->second.cannon = true;
          }
        }
      } else if (tag == "fuel") {
        int f = 0;
        in >> f;
        boat.fuel = std::max(0, std::min(boat.fuel_max, f));
      } else if (tag == "tuning") {
        int n = 0;
        in >> n;
        boat.tuning = std::max(0, std::min(3, n));
      } else if (tag == "fleettuning") {
        int k = -1, n = 0;
        in >> k >> n;
        if (k >= 0 && k < fleet_ids.size() && ships.count(fleet_ids[k])) {
          ships[fleet_ids[k]].stored.tuning = std::max(0, std::min(3, n));
        }
      } else if (tag == "fleetfuel") {
        int k = -1, f = 0;
        in >> k >> f;
        if (k >= 0 && k < fleet_ids.size() && ships.count(fleet_ids[k])) {
          Boat &b = ships[fleet_ids[k]].stored;
          b.fuel = std::max(0, std::min(b.fuel_max, f));
        }
      } else if (tag == "wreckfuel") {
        int sx = 0, sy = 0, f = 0;
        in >> sx >> sy >> f;
        for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
          if (!it->second.owned && it->second.pos.x == sx && it->second.pos.y == sy) {
            it->second.fuel = f;
          }
        }
      } else if (tag == "stripped") {
        int sx = 0, sy = 0;
        in >> sx >> sy;
        for (std::map<int, Ship_info>::iterator it = ships.begin(); it != ships.end(); it++) {
          if (!it->second.owned && it->second.pos.x == sx && it->second.pos.y == sy) {
            it->second.stripped = true;
          }
        }
      } else {
        std::string rest;                    // a tag from a later version: skip its line
        std::getline(in, rest);
      }
    }
  }
  for (int i = 0; i < story_marks.size(); i++) {     // which quests are chapters
    if (story_marks[i].first >= 0 && story_marks[i].first < quests.size()) {
      quests[story_marks[i].first].story = story_marks[i].second;
    }
  }
  story_marks.clear();
  player->assign_personal_missions(false);   // top up to three goals
  if (in.fail()) {
    popup("The save file is damaged (end).");
    return false;
  }

// Things that are rebuilt rather than saved
  wake.clear();
  if (nav_target >= 0) {
    int t = nav_target;
    set_nav_target(t, true);
  }
  last_target = -1;
  new_messages = 0;
  game_over = false;
  reset_cargo_items();      // crate items are rebuilt from the contracts
  on_ship = -1;             // Snakeskin: standing on a derelict's deck (XTRA keeps her)
  if (!aboard) {
    int sid = ship_covering(player->pos);
    if (sid >= 0 && ships.count(sid)) on_ship = sid;
    if (visiting && on_ship < 0 && boat.exists) {   // back on your own deck: they've sailed
      std::vector<Tripoint> deck = boat_tiles();
      if (!deck.empty() && rl_dist(deck[0], player->pos) <= 60) board_boat(to_local(boat.pos));
      player->action_points += 100;
    }
  }
  resume_turn = false;
  if (have_ap) {   // Snakeskin: saved mid-turn - carry on (below zero: still caught in a trap)
    player->action_points = saved_ap;
    resume_turn = true;
  }
  if (player->weapon.is_active()) add_active_item(&player->weapon);   // lit, still lit
  for (int i = 0; i < player->inventory.size(); i++) {
    if (player->inventory[i].is_active()) add_active_item(&player->inventory[i]);
  }
  for (int i = 0; i < player->items_worn.size(); i++) {
    if (player->items_worn[i].is_active()) add_active_item(&player->items_worn[i]);
  }
  relocate_boat();          // a hull from an older save may need more room
  throttle = 0;
  if (aboard && boat.exists) {
    player->pos = to_local(boat.pos);
    deck_uv = Point(0, 0);
    at_helm = true;
  } else {
    at_helm = false;
  }
  add_msg("<c=ltgreen>Welcome back to %s. It is %s.<c=/>",
          worldmap->world_title().c_str(), time.get_text().c_str());
  return true;
}

// Snakeskin: what the load screen shows of a save, read from the file
// itself - the world, who you are, the date, and the chart you've made.
namespace {
struct Save_peek
{
  std::string name, error, who, date;
  Worldmap* wm;
  std::vector<char> chart;
  std::set<int> harbors;
  Point pos;              // world tile you're on
  int charted;            // world tiles on your chart
  int home_faction;       // whose emblem to show
  Save_peek() : wm(NULL), pos(-1, -1), charted(0), home_faction(-1) { }
  ~Save_peek() { delete wm; }
};

void peek_save(const std::string &world, Save_peek &pk)
{
  delete pk.wm;
  pk.wm = NULL;
  pk.name = world;
  pk.error.clear();
  pk.who.clear();
  pk.date.clear();
  pk.chart.clear();
  pk.harbors.clear();
  pk.charted = 0;
  pk.home_faction = -1;
  pk.pos = Point(-1, -1);
  std::ifstream in(save_path(world).c_str());
  if (!in.is_open()) {
    pk.error = "Couldn't open this save.";
    return;
  }
  std::string tag;
  int version = -1;
  in >> tag >> version;
  std::getline(in, tag);
  if (version != SAVE_VERSION) {
    pk.error = "From another version of Snakeskin - it won't load.";
    return;
  }
  Worldmap* wm = new Worldmap;
  if (!wm->load_data(in) || !wm->history.load_data(in, wm) ||
      !wm->load_overrides(in)) {
    delete wm;
    pk.error = "This save is damaged.";
    return;
  }
  in >> tag >> version;
  if (tag != "GAME") {
    delete wm;
    pk.error = "This save is damaged.";
    return;
  }
  Time t;
  t.load_data(in);
  int uid_a, uid_b, male;
  in >> uid_a >> uid_b;
  std::string pname = load_str(in);
  in >> male;
  std::string prof = load_str(in);
  Tripoint pa;
  in >> pa.x >> pa.y >> pa.z;
  pk.who = pname.empty() ? std::string("Nameless") : pname;
  if (!prof.empty()) {
    pk.who += ", " + prof;
  }
  pk.date = t.get_text();
  pk.pos = Point(pa.x / SUBMAP_SIZE, pa.y / SUBMAP_SIZE);
// The chart is tagged, well after the inventory
  const int W = WORLDMAP_SIZE;
  bool found = false;
  int home_s = -1;
  while (in >> tag) {
    if (tag == "HOME") {
      in >> home_s >> pk.home_faction;
    } else if (tag == "CHART") {
      found = true;
      break;
    }
  }
  History &hh = wm->history;
  if (pk.home_faction >= 0 && pk.home_faction < hh.factions.size()) {
    pk.who += " of " + hh.factions[pk.home_faction].name;
    if (home_s >= 0 && home_s < hh.settlements.size()) {
      pk.who += ", from " + hh.settlements[home_s].name;
    }
  } else {
    pk.home_faction = -1;
  }
  if (found) {
    read_chart_runs(in, pk.chart, false);
    in >> tag;
    if (tag == "OUTLINE") {
      read_chart_runs(in, pk.chart, true);
      in >> tag;
    }
    if (pk.chart.size() != W * W) pk.chart.clear();
    if (tag == "HARBORS") {
      int n;
      in >> n;
      for (int i = 0; i < n && in; i++) {
        int h;
        in >> h;
        pk.harbors.insert(h);
      }
    }
  }
  if (pk.chart.empty()) {
    pk.chart.assign(W * W, 1);         // an older save kept the whole chart
  }
  for (int i = 0; i < pk.chart.size(); i++) {
    if (pk.chart[i]) pk.charted++;
  }
  wm->chart_known = &pk.chart;
  wm->chart_harbors = &pk.harbors;
  wm->chart_boat = pk.pos;
  wm->chart_heading = Point(0, 0);
  wm->chart_target = -1;
  wm->chart_cargo.clear();
  wm->chart_fleet.clear();
  pk.wm = wm;
}

// The explored part of the chart, zoomed to fit (px, py, pw, ph: cells)
void draw_save_chart(Window &w, Save_peek &pk, int px, int py, int pw, int ph)
{
  const int W = WORLDMAP_SIZE;
  int x0 = W, y0 = W, x1 = -1, y1 = -1;
  for (int x = 0; x < W; x++) {
    for (int y = 0; y < W; y++) {
      if (pk.chart[x * W + y]) {
        x0 = std::min(x0, x); x1 = std::max(x1, x);
        y0 = std::min(y0, y); y1 = std::max(y1, y);
      }
    }
  }
  if (x1 < 0) {
    x0 = x1 = pk.pos.x;
    y0 = y1 = pk.pos.y;
  }
  if (pk.pos.x >= 0) {
    x0 = std::min(x0, pk.pos.x); x1 = std::max(x1, pk.pos.x);
    y0 = std::min(y0, pk.pos.y); y1 = std::max(y1, pk.pos.y);
  }
  int bw = std::max(24, x1 - x0 + 9), bh = std::max(16, y1 - y0 + 9);
  int cx = (x0 + x1 + 1) / 2, cy = (y0 + y1 + 1) / 2;
  if (pixel_screen_ok()) {
    int fw, fh;
    get_font_size(fw, fh);
    int ppt = std::max(1, std::min(12, std::min(pw * fw / bw, ph * fh / bh)));
    draw_chart_pixels(pk.wm, px * fw, py * fh, pw * fw, ph * fh, cx, cy, ppt,
                      Chart_look(ppt >= 3));
    return;
  }
// No pixel buffer: one cell per few leagues
  int step = std::max(1, std::max((bw + pw - 1) / pw, (bh + ph - 1) / ph));
  for (int i = 0; i < pw; i++) {
    for (int j = 0; j < ph; j++) {
      int tx = cx + (i - pw / 2) * step, ty = cy + (j - ph / 2) * step;
      if (pk.pos.x >= 0 && abs(tx - pk.pos.x) * 2 < step + 1 &&
          abs(ty - pk.pos.y) * 2 < step + 1) {
        w.putch(px + i, py + j, c_white, c_blue, '@');
      } else if (tx >= 0 && ty >= 0 && tx < W && ty < W && pk.chart[tx * W + ty]) {
        w.putglyph(px + i, py + j, pk.wm->chart_glyph(tx, ty));
      }
    }
  }
}
} // namespace

// Snakeskin: the start menu's Load and Manage worlds, one screen.  Saved
// games and kept worlds (save/worlds) together on the left; the highlighted
// one's world, date and explored chart on the right.  Enter loads a save;
// n on a save starts a new character in its world as it was left, Enter or n
// on a kept world starts one there - straight into the start picker.  c makes a
// world, d deletes.  start_on_save: the cursor starts on the first saved game
// (Load), else at the top.  Returns
// 1 if a game was loaded, 2 to start a new game in new_world, else 0.
int Game::worlds_menu(std::string &new_world, bool start_on_save)
{
  struct Row { std::string name; bool save, kept; };
  std::string cur_name;
  bool start_new = false;
  std::vector<Row> rows;
  int sel = 0, top = 0;
  bool rebuild = true;
  std::string focus;                  // put the cursor on this row after a rebuild
  Save_peek pk;
  Worldmap* kept_wm = NULL;           // a kept world's facts, for one with no save
  std::string kept_name;
  int xdim, ydim;
  get_screen_dims(xdim, ydim);
  Window w(0, 0, xdim, ydim);
  int listw = std::max(24, std::min(34, xdim / 4 + 4));
  bool loaded = false, done = false;
  while (!done) {
    if (rebuild) {
      rebuild = false;
      std::string keep_sel = !focus.empty() ? focus :
                             (sel < rows.size()) ? rows[sel].name : "";
      focus.clear();
      std::set<std::string> saves, kept(worldmap_names.begin(), worldmap_names.end());
      std::vector<std::string> files = files_in(SAVE_DIR + "/saves", ".sav");
      for (int i = 0; i < files.size(); i++) {
        if (files[i].size() > 4 && files[i].substr(files[i].size() - 4) == ".sav") {
          saves.insert(files[i].substr(0, files[i].size() - 4));
        }
      }
      std::set<std::string> all = saves;
      all.insert(kept.begin(), kept.end());
      rows.clear();
      for (std::set<std::string>::iterator it = all.begin(); it != all.end(); it++) {
        Row r;
        r.name = *it;
        r.save = saves.count(*it) > 0;
        r.kept = kept.count(*it) > 0;
        rows.push_back(r);
      }
      if (!keep_sel.empty()) {
        for (int i = 0; i < rows.size(); i++) if (rows[i].name == keep_sel) sel = i;
      } else if (start_on_save) {
        for (int i = rows.size() - 1; i >= 0; i--) if (rows[i].save) sel = i;
        start_on_save = false;
      }
    }
    sel = std::max(0, std::min(sel, (int)rows.size() - 1));
    Row r;                            // the highlighted one (neither: the list's empty)
    r.save = r.kept = false;
    if (!rows.empty()) r = rows[sel];
    if (r.save && pk.name != r.name) {
      peek_save(r.name, pk);
    }
    if (!r.save && r.kept && kept_name != r.name) {
      delete kept_wm;
      kept_wm = new Worldmap;
      kept_name = r.name;
      if (!kept_wm->load_from_file(SAVE_DIR + "/worlds/" + r.name + ".map")) {
        delete kept_wm;
        kept_wm = NULL;
      }
    }
    if (r.save && pk.wm) pk.wm->make_current();     // the one on show
    else if (r.kept && kept_wm) kept_wm->make_current();
    w.clear();
    w.putstr(1, 0, c_white, c_black, "Worlds");
    int nrows = ydim - 4;
    if (sel < top) top = sel;
    if (sel >= top + nrows) top = sel - nrows + 1;
    for (int i = top; i < rows.size() && i < top + nrows; i++) {
      bool on = (i == sel);
      std::string tag = rows[i].save ? "voyage" : "world";
      std::string line = rows[i].name;
      int room = listw - 3 - (int)tag.size();
      if ((int)line.size() > room) line = line.substr(0, room);
      line += std::string(room - line.size(), ' ') + tag;
      nc_color fg = on ? c_black : !rows[i].save ? c_ltcyan : c_ltgray;
      w.putstr_n(1, 2 + i - top, fg, on ? c_ltgray : c_black, listw - 2, " %s", line.c_str());
    }
    for (int y = 2; y < ydim - 2; y++) {
      w.putch(listw, y, c_dkgray, c_black, LINE_XOXO);
    }
    int ix = listw + 2, iw = xdim - ix - 1 - 10;     // 10: the emblem
    int map_y = 8;
    bool chart = false;
    std::string keys;
    if (rows.empty()) {
      w.putstr_n(1, 2, c_dkgray, c_black, listw - 2, " None yet.");
      keys = "c: create a world   Esc: back";
    } else if (r.save) {
      w.putstr_n(ix, 2, c_ltcyan, c_black, iw, "%s", r.name.c_str());
      if (!pk.error.empty()) {
        w.putstr_n(ix, 4, c_ltred, c_black, iw, "%s", pk.error.c_str());
      } else {
        w.putstr_n(ix, 3, c_white, c_black, iw, "%s", pk.who.c_str());
        w.putstr_n(ix, 4, c_yellow, c_black, iw, "%s", pk.date.c_str());
        int pct = (pk.charted * 1000 / (WORLDMAP_SIZE * WORLDMAP_SIZE) + 5) / 10;
        std::stringstream cs;
        cs << "Charted: " << pk.charted << " square leagues (" << pct <<
              "% of the world), " << pk.harbors.size() << " harbor" <<
              (pk.harbors.size() == 1 ? "" : "s") << " known";
        w.putstr_n(ix, 5, c_ltgray, c_black, iw, "%s", cs.str().c_str());
        chart = (pk.wm != NULL);
      }
      keys = "Enter: load   n: new character in this world   d: delete   c: create a world   Esc: back";
    } else {
      w.putstr_n(ix, 2, c_ltcyan, c_black, iw, "%s", r.name.c_str());
      if (!kept_wm) {
        w.putstr_n(ix, 4, c_ltred, c_black, iw, "This world's file won't load.");
      } else {
        History &h = kept_wm->history;
        int alive = 0;
        std::set<int> facs;
        for (int s = 0; s < h.settlements.size(); s++) {
          if (h.settlements[s].state != SETTLEMENT_ALIVE) continue;
          alive++;
          facs.insert(h.settlements[s].faction);
        }
        std::stringstream fs;
        fs << alive << " settlements, " << facs.size() << " factions, " <<
              h.islands.size() << " islands";
        w.putstr_n(ix, 3, c_yellow, c_black, iw, "The year %d", h.present_year);
        w.putstr_n(ix, 4, c_ltgray, c_black, iw, "%s", fs.str().c_str());
        w.putstr_n(ix, 6, c_dkgray, c_black, iw, "Nobody has sailed it yet.");
      }
      keys = "Enter: new game in this world   d: delete   c: create a world   Esc: back";
    }
    w.putstr_n(1, ydim - 1, c_dkgray, c_black, xdim - 2, "%s%s",
               rows.empty() ? "" : "Up/Down: choose   ", keys.c_str());
    w.refresh();
    if (chart) {
      draw_save_chart(w, pk, ix, map_y, iw + 10, ydim - 2 - map_y);
      if (pk.home_faction >= 0 && pixel_screen_ok()) {
        int fw, fh;
        get_font_size(fw, fh);
        int size = std::min(9 * fw, 5 * fh);
        draw_faction_emblem(pk.wm->history, pk.home_faction,
                            (xdim - 1) * fw - size, 2 * fh - fh / 2, size);
      }
      if (!pixel_screen_ok()) {
        w.refresh();
      }
    }
    long ch = input();
    int n = std::max(1, (int)rows.size());
    if (ch == KEY_UP || ch == 'k' || ch == '8') {
      sel = (sel + n - 1) % n;
    } else if (ch == KEY_DOWN || ch == 'j' || ch == '2') {
      sel = (sel + 1) % n;
    } else if (ch == KEY_ESC || ch == 'q' || ch == 'Q') {
      done = true;
    } else if ((ch == '\n' || ch == 'l') && r.save) {
      if (!pk.error.empty()) {
        popup("%s", pk.error.c_str());
      } else {
        std::string chosen = r.name;
        delete pk.wm;              // free the preview before the real load
        pk.wm = NULL;
        pk.name.clear();
        delete kept_wm;
        kept_wm = NULL;
        loaded = load_game(chosen);
        if (loaded) done = true;
      }
    } else if ((ch == 'n' || ch == 'N') && r.save) {
// A new character in this voyage's world, as it was left (setup_new_game)
      if (!pk.wm || !pk.error.empty()) {
        popup("%s", pk.error.empty() ? "This save won't load." : pk.error.c_str());
      } else {
        cur_name = r.name;
        start_new = done = true;
      }
    } else if ((ch == '\n' || ch == 'n' || ch == 'N') && r.kept) {
      cur_name = r.name;
      start_new = done = true;
    } else if (ch == 'c' || ch == 'C') {
      Worldmap* nw = new Worldmap;
      if (worldgen_screen(nw, false)) {
        for (int tries = 0; tries < 50; tries++) {
          bool taken = nw->get_name().empty() ||
                       std::find(worldmap_names.begin(), worldmap_names.end(),
                                 nw->get_name()) != worldmap_names.end() ||
                       directory_exists(SAVE_DIR + "/" + nw->get_name()) ||
                       file_exists(save_path(nw->get_name()));
          if (!taken) break;
          nw->randomize_name();
        }
        create_directory(SAVE_DIR + "/worlds");
        if (nw->save_to_name()) {
          worldmap_names.push_back(nw->get_name());
          std::sort(worldmap_names.begin(), worldmap_names.end());
          rebuild = true;
          focus = nw->get_name();
        }
      }
      delete nw;
      get_screen_dims(xdim, ydim);
      kept_name.clear();
    } else if ((ch == 'd' || ch == 'D') && !rows.empty()) {
      bool del_save = false, del_world = false;
      if (r.save && r.kept) {
        long k = popup_getkey("Delete what of %s?\n\n  a) the saved voyage\n  b) the kept "
                              "world\n  c) both\n\n  any other key: neither", r.name.c_str());
        del_save = (k == 'a' || k == 'c');
        del_world = (k == 'b' || k == 'c');
        if (del_save || del_world) {
          if (!query_yn("Really? It can't be undone.")) del_save = del_world = false;
        }
      } else if (r.save) {
        del_save = query_yn("Delete the save for %s? It can't be undone.", r.name.c_str());
      } else {
        del_world = query_yn("Delete the world %s? It can't be undone.", r.name.c_str());
      }
      if (del_save) {
        std::string snap = snapshot_dir(r.name);
        std::vector<std::string> sf = sector_files(snap);
        for (int i = 0; i < sf.size(); i++) {
          std::remove((snap + "/" + sf[i]).c_str());
        }
        rmdir(snap.c_str());
        std::remove(save_path(r.name).c_str());
        pk.name.clear();
      }
      if (del_world) {
        remove_file(SAVE_DIR + "/worlds/" + r.name + ".map");
        std::vector<std::string>::iterator it =
          std::find(worldmap_names.begin(), worldmap_names.end(), r.name);
        if (it != worldmap_names.end()) worldmap_names.erase(it);
        kept_name.clear();
      }
      if (del_save || del_world) rebuild = true;
    }
  }
  delete kept_wm;
  delete pk.wm;
  pk.wm = NULL;
  new_world = cur_name;
  return loaded ? 1 : start_new ? 2 : 0;
}

// Snakeskin: death.  A head or torso at zero (or thirst, or hunger) ends the
// run: say how, and the save goes with you - it's a roguelike.
bool Game::check_player_death()
{
  if (!player || !player->killed) {
    return false;
  }
  if (game_over) {
    return true;
  }
  game_over = true;
  player->action_points = 0;
  std::string cause = player->killed_by;
  if (cause.empty()) {
    cause = "your wounds";
  }
  if (cause == "you" || cause == "You") {
    cause = "your own hand";
  }
  if (cause.compare(0, 4, "The ") == 0 || cause.compare(0, 2, "A ") == 0 ||
      cause.compare(0, 3, "An ") == 0) {
    cause[0] = cause[0] - 'A' + 'a';      // "killed by the guard"
  }
  add_msg("<c=red>You die.<c=/>");
  draw_all();
  std::stringstream ss;
  bool at_sea = swimming();
  if (at_sea && cause == "drowning") {
    ss << "You drowned, lost at sea.\n\n";
  } else if (at_sea) {
    ss << "You died in the sea, killed by " << cause << ".\n\n";
  } else {
    ss << "You died, killed by " << cause << ".\n\n";
  }
  ss << "It was " << time.get_text() << ". ";

  if (worldmap && at_sea) {
// Where the sea took you: off the nearest harbor
    History &h = worldmap->history;
    Point here = player_world_tile();
    int best = -1, best_d = 9999;
    for (int i = 0; i < h.settlements.size(); i++) {
      if (h.settlements[i].state != SETTLEMENT_ALIVE) continue;
      int d = rl_dist(here, h.settlements[i].pos);
      if (d < best_d) { best_d = d; best = i; }
    }
    if (best >= 0 && best_d <= 60) {
      int dx = here.x - h.settlements[best].pos.x, dy = here.y - h.settlements[best].pos.y;
      std::string dir = std::string(dy * 2 < -best_d ? "north" : dy * 2 > best_d ? "south" : "") +
                        (dx * 2 > best_d ? "east" : dx * 2 < -best_d ? "west" : "");
      if (best_d == 0 || dir.empty()) {
        ss << "The sea took your body just off " << h.settlements[best].name << ".\n\n";
      } else {
        ss << "The sea took your body " << best_d << (best_d == 1 ? " league " : " leagues ") <<
              dir << " of " << h.settlements[best].name << ".\n\n";
      }
    } else {
      ss << "The sea took your body, far out on the open water of " <<
            worldmap->world_title() << ".\n\n";
    }
  } else if (worldmap) {
    ss << "Your body lies somewhere in " << worldmap->world_title() << ".\n\n";
  }
  ss << "You had $" << cash;
  if (boat.exists) {
    ss << " and the " << BOAT_CLASSES[boat.cls].name << " " << boat.name;
  }
  ss << ".";
  int owed = 0;
  for (int i = 0; i < contracts.size(); i++) {
    if (contracts[i].faction >= 0) {
      owed += contracts[i].crates + contracts[i].lost;
    }
  }
  if (owed > 0) {
    ss << " " << owed << " crates of other people's cargo will never arrive.";
  }
  if (worldmap && !SCRIPT_MODE) {   // test runs keep their fixture saves
    std::string path = save_path(worldmap->get_name());
    std::string snap = snapshot_dir(worldmap->get_name());
    std::vector<std::string> files = sector_files(snap);
    for (int i = 0; i < files.size(); i++) {
      std::remove((snap + "/" + files[i]).c_str());
    }
    rmdir(snap.c_str());
    if (std::remove(path.c_str()) == 0) {

      ss << "\n\nYour save is gone with you.";
    }
  }
  popup("%s", ss.str().c_str());
  return true;
}
