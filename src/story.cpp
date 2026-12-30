#include "game.h"
#include "history.h"
#include "window.h"
#include "rng.h"
#include "globals.h"
#include "stringfunc.h"
#include <sstream>
#include <algorithm>

/* Faction storylines.  Every faction kind has an arc of five chapters, handed
 * out by your faction's leader when you talk to your own people (and have a
 * boat).  Chapters are quests (quests.cpp does the counting and the paying);
 * a story quest carries its chapter in Quest::story.  The last chapter
 * changes the world:
 *   settlers  New Ground      a colony on a wild island
 *   military  Clear the Sea   a bandit lair burned out
 *   faith     Burn the Dead   an island swept clean of the dead
 *   traders   The Sea-Road    a trading post at the far end of the road
 *   nomads    The Far Water   a haven out in the storm belt
 *   medics    The Cure        the dead thin out on every island
 *   bandits   King of the Sea a harbor taken for your gang
 *   machinists  The Great Engine  a new engine yard; their engine work at half price (engine_pct)
 */

int quest_landmark(const Quest &q);                         // quests.cpp
std::string quest_wrap(const std::string &text, int width);  // quests.cpp

namespace {

std::string num(int n)
{
  std::stringstream ss;
  ss << n;
  return ss.str();
}

const char* ARC_TITLE[FACTION_MAX] = {
  "New Ground", "Clear the Sea", "Burn the Dead", "The Sea-Road",
  "King of the Sea", "The Far Water", "The Cure", "The Great Engine"
};

} // namespace

std::string Game::story_title()
{
  int k = home_kind();
  return (k >= 0 && k < FACTION_MAX) ? ARC_TITLE[k] : "";
}

std::string Game::leader_name()
{
  History &h = worldmap->history;
  if (home_faction < 0) return "Your leader";
  int l = h.factions[home_faction].leader;
  if (l >= 0 && l < h.figures.size() && h.figures[l].died == -1) {
    return h.figures[l].full_name();
  }
  return "The council of " + h.factions[home_faction].name;
}

// Where the arc goes, chosen when it starts
// (a world may have nothing at the right distance: then any distance will do)
void Game::story_pick_targets()
{
  story_look_for_targets(false);
  if (story_target == -1) story_look_for_targets(true);
}

void Game::story_look_for_targets(bool anywhere)
{
  History &h = worldmap->history;
  int kind = home_kind();
  Point home = h.settlements[home_settlement].pos;
  story_target = story_target2 = -1;
  int best = -1, best_score = 99999;
  switch (kind) {
    case FACTION_MACHINISTS:              // ...and the drawings: a landmark, the nearer the better
      for (int i = 0; i < worldmap->landmarks.size(); i++) {
        Worldmap::Landmark &L = worldmap->landmarks[i];
        int score = rl_dist(home, L.pos) + abs(L.difficulty - 2) * 25;
        if (score < best_score) { best_score = score; best = i; }
      }
      story_target2 = best;
      best = -1;
      best_score = 99999;
    case FACTION_SETTLERS:
    case FACTION_NOMADS:
      for (int i = 0; i < h.islands.size(); i++) {
        Hist_island &isl = h.islands[i];
        if (isl.id == worldmap->get_mainland_id() || isl.id == worldmap->start_island ||
            isl.size < (kind == FACTION_NOMADS ? 8 : 12) ||
            (h.island_state(isl.id) != ISLAND_WILD &&      // or, failing that, ruins
             !(anywhere && kind != FACTION_NOMADS &&
               h.island_state(isl.id) == ISLAND_RUINS))) continue;
        int d = rl_dist(home, isl.center);
        int score;
        if (kind != FACTION_NOMADS) {
          if (!anywhere && (d < 12 || d > 50)) continue;
          score = abs(d - 25) + isl.danger +
                  (h.island_state(isl.id) == ISLAND_RUINS ? 1000 : 0);
        } else {
          if (worldmap->roughness(isl.center.x, isl.center.y) < 1 &&
              isl.danger < 62) continue;
          score = d;
        }
        if (score < best_score) { best_score = score; best = isl.id; }
      }
      story_target = best;
      break;
    case FACTION_MILITARY:
      for (int s = 0; s < h.settlements.size(); s++) {
        Hist_settlement &st = h.settlements[s];
        if (st.state != SETTLEMENT_ALIVE || h.factions[st.faction].type != FACTION_BANDITS) continue;
        int d = rl_dist(home, st.pos);
        if (d < best_score) { best_score = d; best = s; }
      }
      story_target = best;
      break;
    case FACTION_FAITH:
      for (int i = 0; i < h.islands.size(); i++) {
        Hist_island &isl = h.islands[i];
        if (isl.id == worldmap->get_mainland_id() || isl.id == worldmap->start_island ||
            isl.size < 8) continue;
        int t = h.island_threat(isl.id);
        if (t == 0 || h.island_state(isl.id) == ISLAND_LAIR) continue;
        int d = rl_dist(home, isl.center);
        if (!anywhere && d > 60) continue;
        int score = d + (t == 2 ? 0 : 25);
        if (score < best_score) { best_score = score; best = isl.id; }
      }
      story_target = best;
      break;
    case FACTION_TRADERS: {
      for (int s = 0; s < h.settlements.size(); s++) {
        Hist_settlement &st = h.settlements[s];
        if (st.state != SETTLEMENT_ALIVE || st.faction == home_faction ||
            h.factions[st.faction].type == FACTION_BANDITS) continue;
        int d = rl_dist(home, st.pos);
        if (!anywhere && d < 40) continue;
        int score = abs(d - 70);
        if (score < best_score) { best_score = score; best = s; }
      }
      story_target = best;
      if (best >= 0) {
        Point farp = h.settlements[best].pos;
        Point mid((home.x + farp.x) / 2, (home.y + farp.y) / 2);
        int b2 = -1, b2s = 99999;
        for (int i = 0; i < h.islands.size(); i++) {
          Hist_island &isl = h.islands[i];
          if (isl.id == worldmap->get_mainland_id() || isl.size < 8 ||
              h.island_state(isl.id) != ISLAND_WILD) continue;
          int d = rl_dist(mid, isl.center);
          if (d < b2s) { b2s = d; b2 = isl.id; }
        }
        story_target2 = b2;
      }
    } break;
    case FACTION_MEDICS:
      for (int i = 0; i < worldmap->landmarks.size(); i++) {
        Worldmap::Landmark &L = worldmap->landmarks[i];
        int score = rl_dist(home, L.pos) + (L.difficulty == 3 ? 0 : 60);
        if (score < best_score) { best_score = score; best = i; }
      }
      story_target = best;
      best = -1; best_score = 99999;
      for (int i = 0; i < worldmap->landmarks.size(); i++) {
        Worldmap::Landmark &L = worldmap->landmarks[i];
        if (i == story_target) continue;
        int score = rl_dist(home, L.pos) + L.difficulty * 20;
        if (score < best_score) { best_score = score; best = i; }
      }
      story_target2 = best;
      break;
    case FACTION_BANDITS:
      for (int s = 0; s < h.settlements.size(); s++) {
        Hist_settlement &st = h.settlements[s];
        if (st.state != SETTLEMENT_ALIVE || h.factions[st.faction].type == FACTION_BANDITS) continue;
        int d = rl_dist(home, st.pos);
        if (!anywhere && d > 55) continue;
        int score = st.population / 10 + st.defense + d;
        if (score < best_score) { best_score = score; best = s; }
      }
      story_target = best;
      break;
  }
}

std::string Game::island_ref(int id)
{
  History &h = worldmap->history;
  Hist_island* isl = h.get_island(id);
  if (!isl) return "an island";
  Point home = h.settlements[home_settlement].pos;
  return isl->name + ", " + num(rl_dist(home, isl->center)) + " leagues " +
         direction_to(home, isl->center);
}

std::string Game::harbor_ref(int s)
{
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size()) return "a harbor";
  Point home = h.settlements[home_settlement].pos;
  return h.settlements[s].name + " on " + h.islands[h.settlements[s].island].name +
         ", " + num(rl_dist(home, h.settlements[s].pos)) + " leagues " +
         direction_to(home, h.settlements[s].pos);
}

// A harbor between lo and hi leagues from home that isn't a lair (for letters)
int Game::story_harbor(int lo, int hi)
{
  History &h = worldmap->history;
  Point home = h.settlements[home_settlement].pos;
  std::vector<int> c;
  for (int s = 0; s < h.settlements.size(); s++) {
    Hist_settlement &st = h.settlements[s];
    if (st.state != SETTLEMENT_ALIVE || s == home_settlement ||
        h.factions[st.faction].type == FACTION_BANDITS) continue;
    int d = rl_dist(home, st.pos);
    if (d >= lo && d <= hi) c.push_back(s);
  }
  return c.empty() ? -1 : c[rng(0, c.size() - 1)];
}

// The chapter's quest.  title gets the chapter's name.  False if the world
// has nothing this chapter needs (the arc then skips ahead).
bool Game::make_story_quest(int chapter, Quest &q, std::string &title)
{
  History &h = worldmap->history;
  int kind = home_kind();
  q = Quest();
  q.giver = home_settlement;
  q.faction = home_faction;
  q.giver_name = leader_name();
  q.story = chapter;
  q.deadline = 0;
  q.standing = 8;
  q.cash = 60 + 40 * chapter;
  q.xp = 60 + 40 * chapter;
  int T = story_target, T2 = story_target2;
  bool finale = (chapter == 5);
  if (finale) {
    q.cash = 500;
    q.xp = 300;
    q.standing = 30;
  }
  switch (kind) {
    case FACTION_SETTLERS:
      if (T < 0) return false;
      switch (chapter) {
        case 1: title = "Seed"; q.type = QUEST_FETCH; q.target = "crate of seed stock"; q.need = 3;
          q.pitch = "There are too many mouths here and not enough ground. If we're to "
                    "plant somewhere new we'll need seed. Bring me 3 crates of seed stock.";
          break;
        case 2: title = "A place to grow"; q.type = QUEST_REACH; q.target_place = T; q.need = 1;
          q.pitch = "The old fishermen talk about " + island_ref(T) + ". " +
                    (h.island_state(T) == ISLAND_RUINS ? "Nobody's lived there since the "
                     "dead came through." : "Nobody's ever lived there.") +
                    " Sail out and look it over.";
          break;
        case 3: title = "Clearing the ground"; q.type = QUEST_CULL; q.target = "zombie"; q.need = 8;
          q.pitch = "Nobody will go out there while the dead walk it. Put down 8 of "
                    "them - there, or anywhere you find them.";
          break;
        case 4: title = "Timber"; q.type = QUEST_FETCH; q.target = "wood plank"; q.need = 6;
          q.pitch = "The first families are packing. They'll need roofs. Bring me 6 "
                    "planks for the first houses.";
          break;
        default: title = "New Ground"; q.type = QUEST_REACH; q.target_place = T; q.need = 1;
          q.pitch = "They're ready. Sail ahead of the boats to " + island_ref(T) +
                    " and see that the landing's clear, then come back and tell me.";
      }
      return true;
    case FACTION_MILITARY:
      if (T < 0) return false;
      switch (chapter) {
        case 1: title = "Blooded"; q.type = QUEST_BOUNTY; q.target = "bandit"; q.need = 3;
          q.target_place = T;
          q.pitch = "The bandits think the sea is theirs. Kill 3 of them, any gang, and "
                    "come back to me.";
          break;
        case 2: title = "Eyes on the nest"; q.type = QUEST_REACH;
          q.target_place = h.settlements[T].island; q.need = 1;
          q.pitch = h.factions[h.settlements[T].faction].name + " hold " + harbor_ref(T) +
                    ". Get close enough to count their boats, then report.";
          break;
        case 3: title = "Drowned patrol"; q.type = QUEST_CULL; q.target = "drowned"; q.need = 6;
          q.pitch = "The drowned are thick on the way there. Thin them out: kill 6.";
          break;
        case 4: title = "Field dressings"; q.type = QUEST_FETCH; q.target = "bandages"; q.need = 10;
          q.pitch = "We'll have wounded. Bring me 10 bandages before we go.";
          break;
        default: title = "Clear the Sea"; q.type = QUEST_BOUNTY; q.target = "bandit"; q.need = 6;
          q.target_place = T;
          q.pitch = "Now. Go in at " + harbor_ref(T) + " and kill 6 of them. When you "
                    "report back, we'll burn what's left.";
      }
      return true;
    case FACTION_FAITH:
      if (T < 0) return false;
      switch (chapter) {
        case 1: title = "The first pyre"; q.type = QUEST_CULL; q.target = "zombie"; q.need = 6;
          q.pitch = "The dead deserve rest, and fire is the only rest left. Put down 6 "
                    "of them.";
          break;
        case 2: title = "Rags for torches"; q.type = QUEST_FETCH; q.target = "rag"; q.need = 12;
          q.pitch = "We'll need torches, and many. Bring me 12 rags.";
          break;
        case 3: title = "The drowned"; q.type = QUEST_CULL; q.target = "drowned"; q.need = 5;
          q.pitch = "The sea gives up its dead too. Kill 5 of the drowned.";
          break;
        case 4: title = "Walk the island"; q.type = QUEST_REACH; q.target_place = T; q.need = 1;
          q.pitch = island_ref(T) + " is crawling with them. Go there and see it with "
                    "your own eyes.";
          break;
        default: title = "Burn the Dead"; q.type = QUEST_CULL; q.target = "zombie"; q.need = 12;
          q.pitch = "Burn them all. Put down 12 of the dead, and when you come back "
                    "we'll carry the fire to " + island_ref(T) + ".";
      }
      return true;
    case FACTION_TRADERS:
      if (T < 0 || T2 < 0) return false;
      switch (chapter) {
        case 1: {
          int s = story_harbor(20, 45);
          if (s < 0) s = T;
          title = "First leg"; q.type = QUEST_COURIER; q.target_place = s; q.need = 1;
          q.pitch = "I'm opening a road to " + harbor_ref(T) + ". Start small: carry our "
                    "terms to " + harbor_ref(s) + ".";
        } break;
        case 2: title = "Samples"; q.type = QUEST_FETCH; q.target = "crate of salvage"; q.need = 2;
          q.pitch = "They'll want to see what we sell. Bring me 2 crates of salvage.";
          break;
        case 3: title = "The far harbor"; q.type = QUEST_COURIER; q.target_place = T; q.need = 1;
          q.pitch = "Take our offer to " + harbor_ref(T) + ". It's a long way. Go "
                    "well armed.";
          break;
        case 4: title = "Halfway"; q.type = QUEST_REACH; q.target_place = T2; q.need = 1;
          q.pitch = "The road needs a stop halfway. " + island_ref(T2) + " looks "
                    "right. Go and look at it.";
          break;
        default: title = "The Sea-Road"; q.type = QUEST_FETCH; q.target = "wood plank"; q.need = 6;
          q.pitch = "Bring me 6 planks for the post on " + island_ref(T2) +
                    " and the road is open.";
      }
      return true;
    case FACTION_NOMADS:
      if (T < 0) return false;
      switch (chapter) {
        case 1: title = "Rough water"; q.type = QUEST_REACH; q.target_place = -3; q.need = 1;
          q.pitch = "The old songs say there's land past the storms where nobody can "
                    "follow. Sail into the storm belt and come back alive.";
          break;
        case 2: title = "Flotsam"; q.type = QUEST_SALVAGE; q.need = 3;
          q.pitch = "We'll need stores for the crossing. Haul in 3 floating crates.";
          break;
        case 3: title = "Lines"; q.type = QUEST_FETCH; q.target = "rope"; q.need = 5;
          q.pitch = "And rope. Always rope. Bring me 5.";
          break;
        case 4: title = "Clear water"; q.type = QUEST_CULL; q.target = "drowned"; q.need = 6;
          q.pitch = "The drowned follow the rafts. Kill 6 of them.";
          break;
        default: title = "The Far Water"; q.type = QUEST_REACH; q.target_place = T; q.need = 1;
          q.pitch = "There it is in the songs: " + island_ref(T) + ". Find it, come "
                    "back, and we'll follow you.";
      }
      return true;
    case FACTION_MEDICS:
      if (T < 0) return false;
      switch (chapter) {
        case 1: title = "Supplies"; q.type = QUEST_FETCH; q.target = "bandages"; q.need = 10;
          q.pitch = "Every day there are more wounded than we can treat. Bring me 10 "
                    "bandages while we work on something better.";
          break;
        case 2: {
          int L = (T2 >= 0) ? T2 : T;
          Hist_island* li = h.get_island(worldmap->landmarks[L].island);
          title = "Old records"; q.type = QUEST_RETRIEVE; q.target = "medicine case";
          q.target_place = -10 - L; q.need = 1;
          q.pitch = "Before the Fall someone kept notes at the " + worldmap->landmark_name(L) +
                    " on " + (li ? li->name : std::string("an island")) + ". Bring back "
                    "the medicine case they left.";
        } break;
        case 3: title = "Samples"; q.type = QUEST_CULL; q.target = "drowned"; q.need = 5;
          q.pitch = "I need to know how the sea changes them. Kill 5 drowned and tell me "
                    "what you saw.";
          break;
        case 4: {
          int s = story_harbor(30, 70);
          if (s < 0) return false;
          title = "A second opinion"; q.type = QUEST_COURIER; q.target_place = s; q.need = 1;
          q.pitch = "Carry my notes to the doctors at " + harbor_ref(s) + ".";
        } break;
        default: {
          Hist_island* li = h.get_island(worldmap->landmarks[T].island);
          title = "The Cure"; q.type = QUEST_RETRIEVE; q.target = "medicine case";
          q.target_place = -10 - T; q.need = 1;
          q.pitch = "The last of it is in the " + worldmap->landmark_name(T) + " on " +
                    (li ? li->name : std::string("an island")) + ". Nobody who's gone "
                    "has come back. Bring it to me.";
        }
      }
      return true;
    case FACTION_MACHINISTS:
      if (T < 0) return false;
      switch (chapter) {
        case 1: title = "Cold iron"; q.type = QUEST_FETCH; q.target = "scrap metal"; q.need = 12;
          q.pitch = "Every engine afloat is older than the people running it. We're going to "
                    "build a new one, from nothing. Start with iron: 12 pieces of scrap metal.";
          break;
        case 2: {
          if (T2 < 0) return false;
          Hist_island* li = h.get_island(worldmap->landmarks[T2].island);
          title = "The drawings"; q.type = QUEST_RETRIEVE; q.target = "engine drawings";
          q.target_place = -10 - T2; q.need = 1;
          q.pitch = "The last engineer who knew how took the drawings to the " +
                    worldmap->landmark_name(T2) + " on " +
                    (li ? li->name : std::string("an island")) + ". Bring them home.";
        } break;
        case 3: title = "Cast and forged"; q.type = QUEST_FETCH; q.target = "steel bar"; q.need = 5;
          q.pitch = "The block came out of the sand whole. Now the crank and the rods. Bring me 5 "
                    "steel bars, good ones.";
          break;
        case 4: title = "Word gets round"; q.type = QUEST_BOUNTY; q.target = "bandit"; q.need = 4;
          q.pitch = "Somebody's been selling what they saw through our door. Boats with no lights, "
                    "two nights running. Kill 4 bandits and the rest will think again.";
          break;
        default: title = "The Great Engine"; q.type = QUEST_REACH; q.target_place = T; q.need = 1;
          q.pitch = "She runs. She shakes the windows out, but she runs. A thing like that wants a "
                    "yard of its own. Look over " + island_ref(T) + " and tell me there's a landing.";
      }
      return true;
    case FACTION_BANDITS:
      if (T < 0) return false;
      switch (chapter) {
        case 1: title = "Make a name"; q.type = QUEST_RAID; q.need = 2;
          q.pitch = "Nobody's heard of you. Rob or sink 2 luggers and they will.";
          break;
        case 2: title = "Pay up"; q.type = QUEST_EXTORT; q.target_place = T; q.need = 1;
          q.pitch = harbor_ref(T) + " is soft. Go and take their money.";
          break;
        case 3: title = "Thin the guard"; q.type = QUEST_HIT;
          q.faction_target = h.settlements[T].faction;
          q.target = "islander:" + num(q.faction_target); q.need = 3;
          q.pitch = "Kill 3 of " + h.factions[q.faction_target].name + "'s people.";
          break;
        case 4: title = "Guns"; q.type = QUEST_FETCH; q.target = "7.62 NATO"; q.need = 60;
          q.pitch = "We go in shooting. Bring me 60 rounds of 7.62.";
          break;
        default: title = "King of the Sea"; q.type = QUEST_HIT;
          q.faction_target = h.settlements[T].faction;
          q.target = "islander:" + num(q.faction_target); q.need = 5;
          q.pitch = "Take " + harbor_ref(T) + ". Kill 5 of their people and they'll "
                    "fold. Then come back and we'll move in.";
      }
      return true;
  }
  return false;
}

bool Game::story_available(int s)
{
  if (!worldmap || home_faction < 0 || !boat.exists) return false;
  History &h = worldmap->history;
  if (s < 0 || s >= h.settlements.size() || h.settlements[s].faction != home_faction) return false;
  if (story_chapter < 1 || story_chapter > 5) return false;
  for (int i = 0; i < quests.size(); i++) {
    if (quests[i].story) return false;
  }
  return true;
}

void Game::story_offer(int s)
{
  if (story_chapter == 1 && story_target == -1 && story_target2 == -1) {
    story_pick_targets();
  }
  Quest q;
  std::string title;
  while (story_chapter <= 5 && !make_story_quest(story_chapter, q, title)) {
    story_chapter++;            // nothing in this world for that chapter
  }
  if (story_chapter > 5) {
    add_msg("\"There's nothing more I can ask of you.\"");
    return;
  }
  std::stringstream ss;
  ss << story_title() << " - chapter " << story_chapter << ": " << title << "\n\n" <<
        q.giver_name << ":\n\n" << quest_wrap("\"" + q.pitch + "\"", 60) << "\n\nPays $" <<
        q.cash << ", " << q.xp << " experience.\n\nTake it on? (y/n)";
  draw_all();
  long ch = popup_getkey("%s", ss.str().c_str());
  if (ch != 'y' && ch != 'Y') {
    add_msg("\"When you're ready, then.\"");
    return;
  }
  quests.push_back(q);
  History &h = worldmap->history;
  if (q.target_place >= 0 && (q.type == QUEST_COURIER || q.type == QUEST_EXTORT)) {
    know_harbor(q.target_place);
    reveal_chart(h.settlements[q.target_place].pos, 2, true);
  }
  if (q.type == QUEST_REACH && q.target_place >= 0) {
    Hist_island* isl = h.get_island(q.target_place);
    if (isl) reveal_chart(isl->center, 2, true);
  }
  if (q.type == QUEST_BOUNTY && q.target_place >= 0) {
    know_harbor(q.target_place);
    reveal_chart(h.settlements[q.target_place].pos, 2, true);
  }
  if (quest_landmark(q) >= 0) {
    reveal_chart(worldmap->landmarks[quest_landmark(q)].pos, 1, true);
  }
  add_msg("<c=ltcyan>%s, chapter %d: %s.<c=/>", story_title().c_str(), story_chapter,
          quest_text(q).c_str());
}

// Every turn: reach-a-place chapters
void Game::track_story()
{
  if (!worldmap) return;
  Point wt = player_world_tile();
  for (int i = 0; i < quests.size(); i++) {
    Quest &q = quests[i];
    if (q.type != QUEST_REACH || q.done) continue;
    bool there = false;
    if (q.target_place == -3) {
      there = aboard && worldmap->roughness(wt.x, wt.y) >= 2;
    } else {
      for (int dx = -2; dx <= 2 && !there; dx++) {
        for (int dy = -2; dy <= 2 && !there; dy++) {
          there = (worldmap->get_island_id(wt.x + dx, wt.y + dy) == q.target_place);
        }
      }
    }
    if (!there) continue;
    q.done = true;
    q.have = 1;
    add_msg("<c=ltcyan>%s. Go back and tell %s.<c=/>", quest_text(q).c_str(),
            q.giver_name.c_str());
  }
}

// A chapter's been handed in (pay_quest): on to the next, or the finale
void Game::story_chapter_done(const Quest &q)
{
  if (q.story >= 5) {
    story_finale();
    story_chapter = 6;
    return;
  }
  story_chapter = q.story + 1;
  add_msg("<c=ltcyan>%s has more for you when you're ready.<c=/>", q.giver_name.c_str());
}

void Game::story_finale()
{
  History &h = worldmap->history;
  int kind = home_kind();
  std::vector<int> changed;
  std::string you = player->name;
  switch (kind) {
    case FACTION_SETTLERS:
    case FACTION_NOMADS:
    case FACTION_MACHINISTS:
    case FACTION_TRADERS: {
      int isl = (kind == FACTION_TRADERS) ? story_target2 : story_target;
      if (isl < 0 || (h.island_state(isl) != ISLAND_WILD &&
                      !((kind == FACTION_SETTLERS || kind == FACTION_MACHINISTS) &&
                        h.island_state(isl) == ISLAND_RUINS))) break;
      std::string what = kind == FACTION_SETTLERS ? "found a colony on" :
                         kind == FACTION_TRADERS ? "open a trading post on" :
                         kind == FACTION_MACHINISTS ? "raise an engine yard on" :
                         "make a haven on";
      int s = h.colonize(home_faction, isl, kind == FACTION_TRADERS ? 60 : 90,
                         h.factions[home_faction].name + " " + what + " " +
                         h.islands[isl].name + ", led there by " + you + ".");
      changed.push_back(s);
      know_harbor(s);
      reveal_chart(h.settlements[s].pos, 3, true);
      add_msg("<c=ltgreen>Boats follow your wake. Within the month %s stands on %s.<c=/>",
              h.settlements[s].name.c_str(), h.islands[isl].name.c_str());
      if (kind == FACTION_MACHINISTS) {
        add_msg("<c=ltgreen>The great engine turns over there at first light. \"Bring your boat to any "
                "yard of ours,\" says %s. \"You pay half, from now on.\"<c=/>", leader_name().c_str());
      }
      if (kind == FACTION_TRADERS) {
        for (int f = 0; f < h.factions.size(); f++) {
          if (h.factions[f].ended == -1 && h.factions[f].type != FACTION_BANDITS) {
            change_standing(f, 10, false);
          }
        }
      }
    } break;
    case FACTION_MILITARY: {
      int s = story_target;
      if (s < 0 || h.settlements[s].state != SETTLEMENT_ALIVE) break;
      h.fall(s, SETTLEMENT_RAZED, h.factions[home_faction].name + " burn out " +
             h.settlements[s].name + ", the lair of " +
             h.factions[h.settlements[s].faction].name + ". " + you + " led the attack.");
      changed.push_back(s);
      add_msg("<c=ltgreen>The boats go in at dawn. By noon %s is burning.<c=/>",
              h.settlements[s].name.c_str());
    } break;
    case FACTION_FAITH: {
      int isl = story_target;
      if (isl < 0) break;
      h.cleansed.insert(isl);
      worldmap->clear_island_dead(isl);
      SUBMAP_POOL.refresh_tiles(worldmap->get_island_points(isl));
      add_msg("<c=ltgreen>For three nights the fires burn on %s. When they're out, "
              "nothing walks there.<c=/>", h.islands[isl].name.c_str());
    } break;
    case FACTION_MEDICS:
      h.threat_relief = 1;
      for (int f = 0; f < h.factions.size(); f++) {
        if (h.factions[f].ended == -1 && h.factions[f].type != FACTION_BANDITS) {
          change_standing(f, 15, false);
        }
      }
      add_msg("<c=ltgreen>The doctors work through the winter. In the spring, fewer "
              "of the bitten turn. Every island breathes easier.<c=/>");
      break;
    case FACTION_BANDITS: {
      int s = story_target;
      if (s < 0 || h.settlements[s].state != SETTLEMENT_ALIVE) break;
      int old = h.settlements[s].faction;
      h.change_hands(s, home_faction, h.factions[home_faction].name + " take " +
                     h.settlements[s].name + " from " + h.factions[old].name + ". " +
                     you + " leads them in.");
      changed.push_back(s);
      add_msg("<c=ltgreen>The gang moves in. %s flies your colours now.<c=/>",
              h.settlements[s].name.c_str());
    } break;
  }
  if (!changed.empty()) {
    SUBMAP_POOL.refresh_tiles(worldmap->history_changed(changed));
  }
  add_msg("<c=yellow>%s is done.<c=/>", story_title().c_str());
}
