#include "game.h"
#include "globals.h"
#include "worldmap.h"
#include "catacurse.h"
#include <fstream>
#include <sstream>

/* Scripted test runs (main.cpp: --keys, --script, --load, --new, --seed).
 * When the key queue runs dry the run ends and this writes <out>/log.txt: the
 * state of the game and the whole message log, so a run can be checked
 * without looking at a screenshot.
 */

namespace {
std::string strip_tags(std::string s)
{
  size_t a;
  while ((a = s.find("<c=")) != std::string::npos) {
    size_t b = s.find('>', a);
    if (b == std::string::npos) break;
    s.erase(a, b - a + 1);
  }
  return s;
}
}

void Game::script_report()
{
  std::ofstream out((SCRIPT_OUT + "/log.txt").c_str());
  if (!out.is_open()) {
    return;
  }
  if (!player || !worldmap) {
    out << "no game in progress\n";
    return;
  }
  Point wt = player_world_tile();
  out << "world " << worldmap->get_name() << "  " << time.get_text(true) <<
         "  turn " << time.get_turn() << "\n";
  out << "player " << player->name << " at " << player->pos.x << "," <<
         player->pos.y << " (local), world tile " << wt.x << "," << wt.y << "\n";
  out << "hp";
  for (int i = 1; i < HP_PART_MAX; i++) {
    out << " " << HP_part_name(HP_part(i)) << "=" << player->current_hp[i];
  }
  out << "\ncash $" << cash << "  xp " << player->experience << "\n";
  History &h = worldmap->history;
  if (home_settlement >= 0 && home_settlement < h.settlements.size()) {
    out << "home " << h.settlements[home_settlement].name << " of " <<
           h.factions[home_faction].name << " (" <<
           faction_type_name(h.factions[home_faction].type) << "), story chapter " <<
           story_chapter << "\n";
  }
  if (boat.exists) {
    out << "boat " << boat.name << " hull " << boat.hull << "/" << boat.hull_max <<
           " pos " << boat.pos.x << "," << boat.pos.y << " heading " <<
           boat.headx << "," << boat.heady << (aboard ? " aboard" : " ashore") <<
           (at_helm ? " at helm" : "") << " throttle " << throttle << "\n";
  } else {
    out << "no boat\n";
  }
  if (nav_target >= 0) {
    out << "nav " << nav_heading() << "\n";
  }
  for (int i = 0; i < contracts.size(); i++) {
    out << "contract " << contracts[i].crates << " crates to settlement " <<
           contracts[i].to << "\n";
  }
  for (int i = 0; i < quests.size(); i++) {
    out << "quest " << quest_text(quests[i]) << (quests[i].done ? " (done)" : "") <<
           "\n";
  }
  out << "\n== messages ==\n";
  for (int i = 0; i < messages.size(); i++) {
    out << strip_tags(messages[i].text);
    if (messages[i].count > 1) out << " x" << messages[i].count;
    out << "\n";
  }
  out << "\n== notes ==\n";
}

// {map:name}: the whole loaded local map as text (terrain or furniture glyph,
// @ you, B your hull), sight ignored, to <out>/name.txt
void Game::script_command(const std::string &cmd, const std::string &arg)
{
  if (cmd == "map" && map && player) {
    std::ofstream out((SCRIPT_OUT + "/" + arg + ".txt").c_str());
    int n = MAP_SIZE * SUBMAP_SIZE;
    for (int y = 0; y < n; y++) {
      std::string row;
      for (int x = 0; x < n; x++) {
        Tripoint p(x, y, player->pos.z);
        char ch;
        if (player->pos.x == x && player->pos.y == y) ch = '@';
        else if (boat.exists && boat_occupies(p)) ch = 'B';
        else {
          Tile* t = map->get_tile(x, y, player->pos.z);
          long sym = t ? t->top_glyph().symbol : ' ';
          ch = (sym >= 32 && sym < 127) ? (char)sym : '#';
        }
        row += ch;
      }
      out << row << "\n";
    }
  }
}

void game_script_command(const std::string &cmd, const std::string &arg)
{
  GAME.script_command(cmd, arg);
}

void game_script_report()
{
  GAME.script_report();
}
