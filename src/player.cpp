#include "player.h"
#include "cuss.h"
#include "window.h"
#include "game.h"
#include "files.h"  // For CUSS_DIR
#include "rng.h"
#include "item_type.h"
#include "globals.h"
#include <algorithm>
#include "help.h"   // For help_skill_desc()
#include <sstream>

void populate_item_lists(Player* p, int offset_size,
                         std::vector<int>  item_indices[ITEM_CLASS_MAX],
                         std::vector<char> item_letters[ITEM_CLASS_MAX],
                         std::vector<bool> include_item,
                         std::vector<std::string> &item_name,
                         std::vector<std::string> &item_weight,
                         std::vector<std::string> &item_volume);

Player::Player()
{
  pos.x = 15;
  pos.y = 15;
  action_points = 100;
  name = "Whales";
  male = true;
  profession = NULL;
  for (int i = 0; i < HP_PART_MAX; i++) {
    current_hp[i] = 100;
    max_hp[i] = 100;
    mend[i] = 0;
    splinted[i] = false;
  }
  killed = false;
}

Player::~Player()
{
}

std::string Player::get_name()
{
  return name;
}

std::string Player::get_name_to_player()
{
  return "you";
}

std::string Player::get_possessive()
{
  return "your";
}

glyph Player::get_glyph()
{
// TODO: Better
  return glyph('@', c_white, c_black);
}

int Player::get_genus_uid()
{
  return -3;
}

void Player::prep_new_character()
{
  Item_group* clothes_group = ITEM_GROUPS.lookup_name("items_starting_clothes");
  std::vector<Item_type*> clothes = clothes_group->get_all_item_types();
  for (int i = 0; i < clothes.size(); i++) {
    Item tmp( clothes[i] );
    items_worn.push_back(tmp);
  }
// Snakeskin: a day's food and water to start with
  const char* kit[] = { "water", "water", "beef jerky" };
  for (int i = 0; i < 3; i++) {
    Item_type* t = ITEM_TYPES.lookup_name(kit[i]);
    if (t) {
      Item it(t);
      it.prep_for_generation();
      inventory.push_back(it);
    }
  }
}

void Player::set_profession(Profession* prof)
{
  profession = prof;
}

Profession* Player::get_profession()
{
  return profession;
}

bool Player::has_sense(Sense_type sense)
{
// TODO: Turn off senses if we're blinded, deafened, etc.
  switch (sense) {
    case SENSE_SIGHT:
    case SENSE_SOUND:
      return true;
    default:
      return false;
  }
  return false;
}

int Player::get_movement_cost()
{
// TODO: If we have the "Fleet-Footed" perk, then start ret at 90
  int ret = 100;

// Add delay if we're over our weight limit
  int wgt = current_weight(), wgt_max = maximum_weight();
  if (wgt > wgt_max) {
    int diff = wgt - wgt_max;
    ret += (diff * 2) / stats.strength;
  }

// Add delay for dragging furniture
  int furniture_weight = 0;
  for (int i = 0; i < dragged.size(); i++) {
    furniture_weight += dragged[i].furniture.get_weight();
  }

// We can drag 2 pounds per unit of strength, without penalty
  int min_drag = stats.strength * 20;
  if (furniture_weight > min_drag) {
// Every (strength^2 / 100) pounds above that results in an extra point of delay
    furniture_weight -= min_drag;
    ret += (10 * furniture_weight) / (stats.strength * stats.strength);
  }

// TODO: Other stuff that slows down our run speed?
  return ret;
}

// This function handles messages and yes/no prompts, too!
bool Player::add_item(Item item)
{
// TODO: Weight isn't a hard limit
  if (current_weight() + item.get_weight() > maximum_weight()) {
    GAME.add_msg("You cannot carry that much weight.");
    return false;
  }
/* TODO: add_item() gets called when taking off an item.  If there's no room in
 *       our inventory for the item... we'll ask the player if they want to put
 *       it on.  Not great!
 */
  if (current_volume() + item.get_volume() > maximum_volume()) {
    if (item.get_item_class() == ITEM_CLASS_CLOTHING) {
      if (query_yn("No room for that %s.  Put on now?",
                   item.get_name().c_str())) {
        inventory.push_back(item);
        wear_item_uid(item.get_uid());
        GAME.add_msg( wear_item_message(item) );
        return true;
      } else {
        return false;
      }
    } else {
// If it's not clothing, our only option is to wield it...
      std::stringstream wield_prompt;
      bool sheath_weap = false;
      if (weapon.is_real()) {
        if (current_volume() + weapon.get_volume() <= maximum_volume()) {
          sheath_weap = true;
        }
        wield_prompt << (sheath_weap ? "Put away " : "Drop ") << "your " <<
                        weapon.get_name() << " and w";
      } else {
        wield_prompt << "W";
      }
      wield_prompt << "ield that " << item.get_name() << "?";
      if (query_yn(wield_prompt.str().c_str())) {
        if (sheath_weap) {
          GAME.add_msg( sheath_weapon_message() );
          sheath_weapon();
        } else if (weapon.is_real()) {
          GAME.add_msg( drop_item_message(weapon) );
          GAME.map->add_item( weapon, pos );
          remove_item_uid( weapon.get_uid() );
        }
        inventory.push_back(item);
        GAME.add_msg( wield_item_message(item) );
        wield_item_uid( item.get_uid() );
        return true;
      } else {
        return false;
      }
    } // End of non-clothing handling block
  } // End of "too much volume" block
  if (!(weapon.is_real() && item.get_uid() == weapon.get_uid())) {   // not sheathing it
    GAME.add_msg("You pick up %s.", item.get_name_indefinite().c_str());
  }
// Snakeskin: any stack it goes with, else its own (see Entity::add_item)
  if (item.combines()) {
    for (int i = 0; i < inventory.size(); i++) {
      if (inventory[i].get_type() == item.get_type() && inventory[i].combine_with(item)) {
        return true;
      }
    }
  }
  inventory.push_back(item);
  return true;
}

int Player::current_weight()
{
  int ret = 0;
  ret += weapon.get_weight();
  for (int i = 0; i < inventory.size(); i++) {
    ret += inventory[i].get_weight();
  }
  for (int i = 0; i < items_worn.size(); i++) {
    ret += items_worn[i].get_weight();
  }
  return ret;
}

int Player::maximum_weight()
{
// 25 pounds, plus 10 per point of strength; 10 strength = 125 lbs
  int ret = 250 + 100 * stats.strength;
  if (has_trait(TRAIT_BAD_BACK)) {
    ret = ret * .8;
  }
  return ret;
}

int Player::current_volume()
{
  int ret = 0;
  for (int i = 0; i < inventory.size(); i++) {
    ret += inventory[i].get_volume();
  }
  return ret;
}

int Player::maximum_volume()
{
  int ret = 0;
  for (int i = 0; i < items_worn.size(); i++) {
    ret += items_worn[i].get_volume_capacity();
  }
  if (has_trait(TRAIT_PACKMULE)) {
    ret *= 1.2;
  }
  return ret;
}

Item Player::inventory_single(const std::string &title)
{
  std::vector<Item> items = inventory_ui(true, false, title);
  if (items.empty()) {
    return Item();
  }
  return items[0];
}

std::vector<Item> Player::drop_items()
{
  std::vector<Item> ret = inventory_ui(false, true, "Drop what?");
  return ret;
}

// Snakeskin: the inventory, laid out for the whole window - what you carry on
// the left, grouped by kind; what you wield and wear on the right; weight and
// volume in their own columns; long names cut to fit.  Letters run down the
// screen in order.  single: pick one item.  remove: take the picked items
// out of your inventory (dropping).
namespace {
void next_letter(char &l)
{
  if (l == 'z') l = 'A';
  else if (l == 'Z') l = '!';
  else l++;
// These do something else here: counts, all of them, pages, nothing
  while ((l >= '0' && l <= '9') || l == '*' || l == '-' || l == '<' || l == '>') l++;
}
std::string fit_name(const std::string &s, int w)
{
  if (w <= 1) return "";
// Colour tags (<c=yellow>...<c=/>) take no room on screen
  std::string plain;
  for (size_t i = 0; i < s.size(); i++) {
    if (s.compare(i, 3, "<c=") == 0) {
      size_t e = s.find('>', i);
      if (e != std::string::npos) { i = e; continue; }
    }
    plain += s[i];
  }
  if (plain.size() <= w) return s;
  return plain.substr(0, w - 1) + "~";
}
}

std::vector<Item> Player::inventory_ui(bool single, bool remove,
                                       const std::string &title)
{
  extern int TERM_COLS, TERM_ROWS;
  int W = TERM_COLS, H = TERM_ROWS;
  Window w(0, 0, W, H);
  struct Row { int kind; int index; char letter; std::vector<int> same; };  // 0 heading, 1 carried
  std::vector<Row> left;
  char letter = 'a';
  char weapon_letter = 0;
  if (weapon.is_real()) {
    weapon_letter = letter;
    next_letter(letter);
  }
  std::vector<char> worn_letter(items_worn.size(), 0);
  for (int i = 0; i < items_worn.size(); i++) {
    worn_letter[i] = letter;
    next_letter(letter);
  }
// Things alike in every way share a line and a letter ("rock x5")
  for (int n = 0; n < ITEM_CLASS_MAX; n++) {
    bool any = false;
    for (int i = 0; i < inventory.size(); i++) {
      if (inventory[i].get_item_class() != n) continue;
      if (!any) {
        Row r = { 0, n, 0, std::vector<int>() };
        left.push_back(r);
        any = true;
      }
      bool stacked = false;
      for (int k = (int)left.size() - 1; k >= 0 && left[k].kind == 1 && !stacked; k--) {
        if (inventory[left[k].index].same_as(inventory[i])) {
          left[k].same.push_back(i);
          stacked = true;
        }
      }
      if (stacked) continue;
      Row r = { 1, i, letter, std::vector<int>(1, i) };
      left.push_back(r);
      next_letter(letter);
    }
  }
  std::vector<bool> inc_item(inventory.size(), false);
  std::vector<bool> inc_worn(items_worn.size(), false);
  bool inc_weapon = false;
  int LW = W * 3 / 5, RX = LW + 2, RW = W - RX - 1;
  int top = 4, rows = std::max(4, H - top - 2);
  int pages = std::max(1, ((int)left.size() + rows - 1) / rows), page = 0;
  int typed = 0;                // how many of a stack: a number, then its letter
  bool all = false;             // or * for the lot
  bool stacks = false;
  for (int k = 0; k < left.size(); k++) stacks = stacks || left[k].same.size() > 1;
  bool done = false;
  while (!done) {
    w.clear();
    std::string head = title.empty() ? (single ? "Your things" : "Pick items") :
                                       title;
    w.putstr_n(1, 0, c_yellow, c_black, W - 2, "%s", head.c_str());
// What you're carrying, and what you would be after dropping these
    int wt = current_weight(), vol = current_volume();
    int wt_max = maximum_weight(), vol_max = maximum_volume();
    std::stringstream cs;
    cs << "Carrying  <c=" << (wt > wt_max ? "ltred" : "white") << ">" << wt <<
          "<c=/>/" << wt_max << " weight    <c=" <<
          (vol > vol_max ? "ltred" : "white") << ">" << vol << "<c=/>/" <<
          vol_max << " volume";
    if (!single && remove) {
      int dw = 0, dv = 0;
      if (inc_weapon) { dw += weapon.get_weight(); dv += weapon.get_volume(); }
      for (int i = 0; i < inventory.size(); i++) {
        if (inc_item[i]) { dw += inventory[i].get_weight(); dv += inventory[i].get_volume(); }
      }
      for (int i = 0; i < items_worn.size(); i++) {
        if (inc_worn[i]) dw += items_worn[i].get_weight();
      }
      cs << "      after: <c=ltgreen>" << wt - dw << "<c=/> / <c=ltgreen>" <<
            vol - dv << "<c=/>";
    }
    w.putstr(1, 1, c_ltgray, c_black, cs.str());
// Column heads
    w.putstr_n(1, 3, c_white, c_black, LW, "CARRIED");
    w.putstr_n(LW - 11, 3, c_dkgray, c_black, 5, "%5s", "wgt");
    w.putstr_n(LW - 5, 3, c_dkgray, c_black, 5, "%5s", "vol");
    w.putstr_n(RX, 3, c_white, c_black, RW, "WIELDED AND WORN");
    w.putstr_n(RX + RW - 12, 3, c_dkgray, c_black, 5, "%5s", "wgt");
    w.putstr_n(RX + RW - 6, 3, c_dkgray, c_black, 6, "%6s", "holds");
    for (int y = 3; y < H - 1; y++) w.putch(LW + 1, y, c_dkgray, c_black, LINE_XOXO);
// Carried
    if (left.empty()) {
      w.putstr_n(3, top, c_dkgray, c_black, LW - 4, "Nothing in your pack.");
    }
    for (int k = 0; k < rows && page * rows + k < left.size(); k++) {
      Row &r = left[page * rows + k];
      int y = top + k;
      if (r.kind == 0) {
        w.putstr_n(1, y, c_ltblue, c_black, LW - 2, "%s",
                   item_class_name_plural(Item_class(r.index)).c_str());
        continue;
      }
      Item &it = inventory[r.index];
      int n = r.same.size(), marked = 0;
      for (int i = 0; i < n; i++) marked += inc_item[r.same[i]];
      bool sel = marked > 0;
      nc_color c = sel ? c_ltgreen : c_ltgray;
      w.putch(3, y, sel ? c_ltgreen : c_yellow, c_black, r.letter);
      w.putch(5, y, c, c_black, sel ? '+' : '-');
      std::string many;
      if (n > 1) many = " x" + itos(n);
      if (n > 1 && marked > 0) many += " (" + itos(marked) + " picked)";
      std::string nm = fit_name(it.get_name_full(), LW - 20 - many.size());
      if (n > 1) nm += (sel ? many : " <c=ltblue>" + many.substr(1) + "<c=/>");
      w.putstr_n(7, y, c, c_black, LW - 20, "%s", nm.c_str());
      w.putstr_n(LW - 11, y, c, c_black, 5, "%5d", it.get_weight() * n);
      w.putstr_n(LW - 5, y, c, c_black, 5, "%5d", it.get_volume() * n);
    }
// Wielded and worn
    int y = top;
    w.putstr_n(RX, y++, c_ltblue, c_black, RW, "Wielded");
    if (weapon.is_real()) {
      nc_color c = inc_weapon ? c_ltgreen : c_ltgray;
      w.putch(RX + 2, y, inc_weapon ? c_ltgreen : c_yellow, c_black, weapon_letter);
      w.putch(RX + 4, y, c, c_black, inc_weapon ? '+' : '-');
      w.putstr_n(RX + 6, y, c, c_black, RW - 20, "%s",
                 fit_name(weapon.get_name_full(), RW - 20).c_str());
      w.putstr_n(RX + RW - 12, y++, c, c_black, 5, "%5d", weapon.get_weight());
    } else {
      w.putstr_n(RX + 2, y++, c_dkgray, c_black, RW - 2, "nothing");
    }
    y++;
    w.putstr_n(RX, y++, c_ltblue, c_black, RW, "Worn");
    if (items_worn.empty()) {
      w.putstr_n(RX + 2, y++, c_dkgray, c_black, RW - 2, "nothing");
    }
    for (int i = 0; i < items_worn.size() && y < H - 2; i++) {
      bool sel = inc_worn[i];
      nc_color c = sel ? c_ltgreen : c_ltgray;
      w.putch(RX + 2, y, sel ? c_ltgreen : c_yellow, c_black, worn_letter[i]);
      w.putch(RX + 4, y, c, c_black, sel ? '+' : '-');
      w.putstr_n(RX + 6, y, c, c_black, RW - 20, "%s",
                 fit_name(items_worn[i].get_name_full(), RW - 20).c_str());
      w.putstr_n(RX + RW - 12, y, c, c_black, 5, "%5d", items_worn[i].get_weight());
      int cap = items_worn[i].get_volume_capacity();
      if (cap > 0) {
        w.putstr_n(RX + RW - 6, y, c_green, c_black, 6, "%6s",
                   ("+" + itos(cap)).c_str());
      }
      y++;
    }
// Keys
    std::string keys = single ? "letter: choose   -: nothing   Esc: cancel" :
                                "letters: mark   Enter: done   Esc: cancel";
    if (!single && stacks) {
      keys += typed > 0 ? "   how many: " + itos(typed) : all ? "   all of: " :
                          "   3 a: three of a   * a: all of a";
    }
    if (pages > 1) {
      keys += "   < >: page " + itos(page + 1) + "/" + itos(pages);
    }
    w.putstr_n(1, H - 1, c_dkgray, c_black, W - 2, "%s", keys.c_str());
    w.refresh();

    long ch = input();
    if (ch == KEY_ESC) {
      return std::vector<Item>();
    }
    if (single && ch == '-') {
      std::vector<Item> ret;
      ret.push_back(Item());
      return ret;
    }
    if (ch == '<') { if (page > 0) page--; continue; }
    if (ch == '>') { if (page < pages - 1) page++; continue; }
    if (ch == '\n') {
      if (!single) done = true;
      continue;
    }
    if (!single && ch >= '0' && ch <= '9') {
      typed = std::min(999, typed * 10 + (int)(ch - '0'));
      all = false;
      continue;
    }
    if (!single && ch == '*') { all = !all; typed = 0; continue; }
    bool found = false;
    if (weapon_letter && ch == weapon_letter) {
      inc_weapon = !inc_weapon;
      found = true;
    }
    for (int i = 0; !found && i < items_worn.size(); i++) {
      if (ch == worn_letter[i]) { inc_worn[i] = !inc_worn[i]; found = true; }
    }
    for (int k = 0; !found && k < left.size(); k++) {
      if (left[k].kind != 1 || ch != left[k].letter) continue;
// One more of a stack each press, and round to none; a number picks that many
      std::vector<int> &same = left[k].same;
      int n = same.size(), marked = 0;
      for (int i = 0; i < n; i++) marked += inc_item[same[i]];
      int want = all ? n : typed > 0 ? std::min(typed, n) : (marked + 1) % (n + 1);
      for (int i = 0; i < n; i++) inc_item[same[i]] = i < want;
      found = true;
    }
    typed = 0;
    all = false;
    if (found && single) {
      done = true;
    }
  }

  std::vector<Item> ret;
  if (inc_weapon) {
    ret.push_back(weapon);
  }
  for (int i = 0; i < inventory.size(); i++) {
    if (inc_item[i]) ret.push_back(inventory[i]);
  }
  for (int i = 0; i < items_worn.size(); i++) {
    if (inc_worn[i]) ret.push_back(items_worn[i]);
  }
  if (remove) {
    if (inc_weapon) {
      weapon = Item();
    }
    for (int i = inventory.size() - 1; i >= 0; i--) {
      if (inc_item[i]) inventory.erase(inventory.begin() + i);
    }
    for (int i = items_worn.size() - 1; i >= 0; i--) {
      if (inc_worn[i]) items_worn.erase(items_worn.begin() + i);
    }
  }
  return ret;
}


Item Player::pick_ammo_for(Item *it)
{
  if (!it || !it->can_reload()) {
    return Item();
  } 
  if (it->charges == it->get_max_charges()) {
    return Item();
  }
  if (it->get_item_class() != ITEM_CLASS_LAUNCHER) {
    GAME.add_msg("You cannot reload %s.", it->get_name_indefinite().c_str());
    return Item();
  }
  if (it->charges > 0 && it->ammo) {
    return get_item_of_type(it->ammo);
  }
// TODO: Limit this to valid ammo slots
  Item ret = inventory_single("Load it with what?");
  if (!ret.is_real()) {
    GAME.add_msg("Never mind.");
    return Item();
  }
  if (ret.get_item_class() != ITEM_CLASS_AMMO) {
    GAME.add_msg("That %s is not ammo.", ret.get_name().c_str());
    return Item();
  }
  Item_type_ammo* ammo = static_cast<Item_type_ammo*>(ret.get_type());
  Item_type_launcher* launcher =
    static_cast<Item_type_launcher*>(it->get_type());
  if (ammo->ammo_type != launcher->ammo_type) {
    GAME.add_msg("You picked %s ammo, but your %s needs %s.",
                 ammo->ammo_type.c_str(), it->get_name().c_str(),
                 launcher->ammo_type.c_str());
    return Item();
  }
  return ret;
}

Tripoint Player::pick_target_for(Item* it)
{
  if (!it || it->get_item_class() != ITEM_CLASS_TOOL) {
    return Tripoint(-1, -1, -1);
  }

  Item_type_tool* tool = static_cast<Item_type_tool*>(it->get_type());
  Tool_action* action = &(tool->applied_action);
  std::string verb = action->signal;

  Tripoint ret = pos;

  switch (action->target) {

    case TOOL_TARGET_NULL:
// No need to do anything
      break;

    case TOOL_TARGET_ADJACENT: {
      GAME.add_msg("<c=ltgreen>%s where? (Press direction key)<c=/>",
                   verb.c_str());
      GAME.draw_all();
      Point dir = input_direction(input());
      if (dir.x == -2) {  // We canceled
        return Tripoint(-1, -1, -1);
      }
      ret.x += dir.x;
      ret.y += dir.y;
     } break;

    case TOOL_TARGET_RANGED: {
      int range = action->range;
      if (range <= 0) {
        range = -1; // -1 means "No range limit" for Game::target_selector()
      }
      ret = GAME.target_selector(pos.x, pos.y, range);
      if (ret.x == -1) { // We canceled
        return Tripoint(-1, -1, -1);
      }
    } break;

    default:
      debugmsg("Don't know how to handle Tool_target %s",
               tool_target_name(action->target).c_str());
      return Tripoint(-1, -1, -1);
  }

  return ret;
}

void Player::take_damage(Damage_type damtype, int damage, std::string reason,
                         Body_part part)
{
  if (damage <= 0) {
    return;
  }
  absorb_damage(damtype, damage, part);
  take_damage_no_armor(damtype, damage, reason, part);
}


namespace {
std::string limb_word(HP_part part)
{
  std::string n = HP_part_name(part);
  for (int i = 0; i < n.size(); i++) {
    if (n[i] >= 'A' && n[i] <= 'Z') n[i] = n[i] - 'A' + 'a';
  }
  return n;
}
}

void Player::take_damage_no_armor(Damage_type damtype, int damage,
                                  std::string reason, Body_part part)
{
  if (damage <= 0) {
    return;
  }
  HP_part hp = convert_to_HP(part);
  if (hp == HP_PART_NULL) {     // no part given: somewhere, mostly the body
    int r = rng(1, 100);
    hp = (r <= 10) ? HP_PART_HEAD : (r <= 50) ? HP_PART_TORSO :
         (r <= 62) ? HP_PART_LEFT_ARM : (r <= 74) ? HP_PART_RIGHT_ARM :
         (r <= 87) ? HP_PART_LEFT_LEG : HP_PART_RIGHT_LEG;
  }
  int before = current_hp[hp];
  current_hp[hp] -= damage;
  if (hp != HP_PART_HEAD && hp != HP_PART_TORSO && current_hp[hp] < 0) {
// A limb can't go below broken; the rest is shock and blood loss
    int over = -current_hp[hp];
    current_hp[hp] = 0;
    current_hp[HP_PART_TORSO] -= (over + 1) / 2;
  }
  if (before > 0 && current_hp[hp] <= 0 && hp != HP_PART_HEAD &&
      hp != HP_PART_TORSO) {
    GAME.add_msg("<c=ltred>Your %s is broken!<c=/>", limb_word(hp).c_str());
    mend[hp] = 0;
  }
  if (!killed && (current_hp[HP_PART_HEAD] <= 0 ||
                  current_hp[HP_PART_TORSO] <= 0)) {
    killed = true;
    killed_by = reason;
  }
  int min_pain = damage / 2, max_pain = damage;
  if (has_trait(TRAIT_PAIN_RESISTANT)) {
    min_pain /= 2;
    max_pain = max_pain * .75;
  }
  pain += rng(min_pain, max_pain);
}

void Player::take_damage_everywhere(Damage_set damage, std::string reason)
{
  for (int i = 0; i < DAMAGE_MAX; i++) {
    Damage_type type = Damage_type(i);
    int dam = damage.get_damage(type);
    take_damage_everywhere(type, dam, reason);
  }
}

void Player::take_damage_everywhere(Damage_type type, int damage,
                                    std::string reason)
{
  take_damage(type, (damage * 3) / 6, reason, BODY_PART_HEAD);
  take_damage(type, (damage * 1) / 6, reason, BODY_PART_EYES);
  take_damage(type, (damage * 2) / 6, reason, BODY_PART_MOUTH);

  take_damage(type, damage          , reason, BODY_PART_TORSO);

  take_damage(type, (damage * 1) / 6, reason, BODY_PART_LEFT_HAND);
  take_damage(type, (damage * 1) / 6, reason, BODY_PART_RIGHT_HAND);
  take_damage(type, (damage * 2) / 6, reason, BODY_PART_LEFT_ARM);
  take_damage(type, (damage * 2) / 6, reason, BODY_PART_RIGHT_ARM);

  take_damage(type, (damage * 1) / 8, reason, BODY_PART_LEFT_FOOT);
  take_damage(type, (damage * 1) / 8, reason, BODY_PART_RIGHT_FOOT);
  take_damage(type, (damage * 3) / 8, reason, BODY_PART_LEFT_LEG);
  take_damage(type, (damage * 3) / 8, reason, BODY_PART_RIGHT_LEG);
}

bool Player::limb_broken(HP_part part)
{
  return part > HP_PART_TORSO && part < HP_PART_MAX && current_hp[part] <= 0;
}

int Player::get_speed()
{
  int ret = Entity::get_speed();
  int legs = limb_broken(HP_PART_LEFT_LEG) + limb_broken(HP_PART_RIGHT_LEG);
  if (legs == 1) ret -= 25;
  if (legs == 2) ret -= 60;
  return ret < 10 ? 10 : ret;
}

int Player::hit_roll(int bonus)
{
  int arms = limb_broken(HP_PART_LEFT_ARM) + limb_broken(HP_PART_RIGHT_ARM);
  return Entity::hit_roll(bonus - 3 * arms);
}

// Snakeskin: the Dodge skill and nimbleness get you out of the way of a blow.
// Everyone else rolls 1-10; you add up to (Dodge + (Dex - 10) / 2), max 8,
// less when you're overloaded, on a broken leg, swimming or asleep.
int Player::dodge_roll()
{
  int base = rng(1, 10);
  if (has_activity() && activity.type == PLAYER_ACTIVITY_SLEEP) return 0;
  int bonus = skills.get_level(SKILL_DODGE) + (stats.dexterity - 10) / 2;
  if (current_weight() > maximum_weight()) bonus -= 3;
  if (limb_broken(HP_PART_LEFT_LEG) || limb_broken(HP_PART_RIGHT_LEG)) bonus -= 3;
  if (GAME.swimming()) bonus = std::min(bonus, 0);
  bonus = std::max(-4, std::min(8, bonus));
  if (bonus > 0) base += rng(0, bonus);
  else base += bonus;
  return std::max(0, base);
}

// Wounds mend slowly if you're fed and watered; broken limbs mend slower.
// Starving or dying of thirst wears the body down instead.
void Player::natural_healing()
{
  if (thirst >= 360 && GAME.minute_timer(30)) {
    current_hp[HP_PART_TORSO] -= 1;
    GAME.add_msg("<c=red>You're dying of thirst.<c=/>");
  }
  if (hunger >= 960 && GAME.minute_timer(60)) {
    current_hp[HP_PART_TORSO] -= 1;
    GAME.add_msg("<c=red>You're starving.<c=/>");
  }
  if (!killed && current_hp[HP_PART_TORSO] <= 0) {
    killed = true;
    killed_by = (thirst >= 360) ? "thirst" : "starvation";
    return;
  }
  mend_limbs();
  int interval = (GAME.aboard && GAME.boat_part_count("bunk") > 0) ? 25 : 45;
  if (activity.type == PLAYER_ACTIVITY_SLEEP) {
    interval = interval * 2 / 3;            // you mend faster asleep
  }
  if (thirst >= 240 || hunger >= 480 || !GAME.minute_timer(interval)) {
    return;
  }
  for (int i = HP_PART_HEAD; i < HP_PART_MAX; i++) {
    if (current_hp[i] >= max_hp[i]) continue;
    if (current_hp[i] <= 0 && i > HP_PART_TORSO) continue;   // bones: mend_limbs
    current_hp[i]++;
  }
}

// Snakeskin: a broken bone knits by the minute - in a splint in about two days
// (less with first aid, faster asleep), left alone in about ten
int Player::mend_needed(HP_part part)
{
  int need = 2880 - 240 * std::min(5, skills.get_level(SKILL_FIRST_AID));
  return splinted[part] ? need : need * 5;
}

void Player::mend_limbs()
{
  if (!GAME.minute_timer(1) || thirst >= 240 || hunger >= 480) return;
  for (int i = HP_PART_TORSO + 1; i < HP_PART_MAX; i++) {
    if (current_hp[i] > 0) {
      if (splinted[i]) splinted[i] = false;
      continue;
    }
    mend[i] += (activity.type == PLAYER_ACTIVITY_SLEEP) ? 2 : 1;
    if (mend[i] < mend_needed(HP_part(i))) continue;
    mend[i] = 0;
    current_hp[i] = max_hp[i] / 4;
    if (splinted[i]) {
      splinted[i] = false;
      Item_type* t = ITEM_TYPES.lookup_name("splint");
      if (t) {
        Item it(t);
        if (!add_item(it)) GAME.map->add_item(it, pos);
      }
      GAME.add_msg("<c=ltgreen>Your %s has knit. You take off the splint.<c=/>",
                   limb_word(HP_part(i)).c_str());
    } else {
      GAME.add_msg("<c=ltgreen>Your %s has knit, crooked but whole.<c=/>",
                   limb_word(HP_part(i)).c_str());
    }
  }
}

void Player::heal_damage(int damage, HP_part part)
{
  if (part > HP_PART_TORSO && part < HP_PART_MAX && current_hp[part] <= 0) {
    GAME.add_msg("Bandages won't set a broken bone.");
    return;
  }
  current_hp[part] += damage;
  if (current_hp[part] > max_hp[part]) {
    current_hp[part] = max_hp[part];
  }
}

int Player::get_armor(Damage_type damtype, Body_part part)
{
  int ret = 0;
  for (int i = 0; i < items_worn.size(); i++) {
    if (items_worn[i].covers(part)) {
      Item_type* type = items_worn[i].get_type();
      Item_type_clothing* clothing = static_cast<Item_type_clothing*>(type);
      //debugmsg("%s covers %s and provides %d:%d:%d", items_worn[i].get_name().c_str(), body_part_name(part).c_str(), clothing->armor_bash, clothing->armor_cut, clothing->armor_pierce);
      int a = 0;
      switch (damtype) {
        case DAMAGE_BASH:
          a = clothing->armor_bash;
          break;
        case DAMAGE_CUT:
          a = clothing->armor_cut;
          break;
        case DAMAGE_PIERCE:
          a = clothing->armor_pierce;
          break;
      }
      if (a > 0) {
        float m = items_worn[i].wear_armor();
        ret += std::max(m > 1.0f ? a + 1 : 0, (int)(a * m + 0.5f));
      }
    }
  }
  return ret;
}

// Snakeskin: worn armour takes the edge off a hit (it never did - the old
// Item::absorb_damage skipped clothing), and the outermost thing over the spot
// wears for it: scratched, ripped, torn, shredded, gone.  A sewing kit mends
// it, and reinforces it (++) past new.
void Player::absorb_damage(Damage_type damtype, int &damage, Body_part part)
{
  if (damage <= 0 || part == BODY_PART_NULL) {
    return;
  }
  int armor = get_armor(damtype, part) * 10 / std::max(1, GAME.hit_armor_divisor);
  if (armor <= 0) {
    return;
  }
  int before = damage;
  damage -= rng(armor / 2, armor);
// However good the armour, a quarter of a real blow gets through
  if (damage < before / 4) damage = before / 4;
  if (damage < 0) damage = 0;
// The outermost piece over that spot takes the wear
  int pick = -1, best_layer = -1;
  for (int i = 0; i < items_worn.size(); i++) {
    if (!items_worn[i].covers(part) ||
        items_worn[i].get_item_class() != ITEM_CLASS_CLOTHING) continue;
    int layer = static_cast<Item_type_clothing*>(items_worn[i].get_type())->layer;
    if (layer > best_layer) {
      best_layer = layer;
      pick = i;
    }
  }
  if (pick < 0) {
    return;
  }
  int chance = std::min(45, (damtype == DAMAGE_BASH ? 1 : 3) * (before - damage + 1));
  if (rng(1, 100) > chance) {
    return;
  }
  Item &it = items_worn[pick];
  if (it.wear == -1) {
    it.wear = 0;                              // the reinforcing takes it first
    GAME.add_msg("<c=yellow>The reinforcing on your %s gives way.<c=/>", it.display_name().c_str());
  } else if (it.wear >= 4) {
    GAME.add_msg("<c=ltred>Your %s falls apart.<c=/>", it.display_name().c_str());
    items_worn.erase(items_worn.begin() + pick);
  } else {
    it.wear++;
    GAME.add_msg("<c=yellow>Your %s %s %s.<c=/>", it.display_name().c_str(),
                 it.has_flag(ITEM_FLAG_PLURAL) ? "are" : "is", it.wear_word().c_str());
  }
}

int Player::get_protection(Body_part part)
{
  int ret = 0;
  for (int i = 0; i < items_worn.size(); i++) {
    if (items_worn[i].covers(part)) {
      Item_type* type = items_worn[i].get_type();
      Item_type_clothing* clothing = static_cast<Item_type_clothing*>(type);
      ret += clothing->protection;
    }
  }
  return ret;
}

std::string Player::hp_text(Body_part part)
{
  return hp_text( convert_to_HP(part) );
}

std::string Player::hp_text(HP_part part)
{
// Sanity check
  if (part == HP_PART_MAX) {
    return "BP_MAX???";
  }
  std::stringstream ret;
  if (current_hp[part] == max_hp[part]) {
    ret << "<c=green>";
  } else {
    int percent = (100 * current_hp[part]) / max_hp[part];
    if (percent >= 75) {
      ret << "<c=ltgreen>";
    } else if (percent >= 50) {
      ret << "<c=yellow>";
    } else if (percent >= 25) {
      ret << "<c=ltred>";
    } else {
      ret << "<c=red>";
    }
  }
  if (part > HP_PART_TORSO && current_hp[part] <= 0 && splinted[part]) {
    return "<c=ltred>splint<c=/>";
  }
  ret << current_hp[part] << "<c=/>";
  return ret.str();
}

void Player::status_interface()
{
  cuss::interface i_status;
  std::string iface_file = CUSS_DIR + "/i_char_status.cuss";
  if (!i_status.load_from_file(iface_file)) {
    return;
  }

  Window w_status(0, 0, 80, 24);

  i_status.set_data("num_str_cur", stats.strength        );
  i_status.set_data("num_str_max", stats.strength_max    );
  i_status.set_data("num_str_max", c_white);
  if (stats.strength < stats.strength_max) {
    i_status.set_data("num_str_cur", c_ltred);
  } else if (stats.strength > stats.strength_max) {
    i_status.set_data("num_str_cur", c_ltgreen);
  }

  i_status.set_data("num_dex_cur", stats.dexterity       );
  i_status.set_data("num_dex_max", stats.dexterity_max   );
  i_status.set_data("num_dex_max", c_white);
  if (stats.dexterity < stats.dexterity_max) {
    i_status.set_data("num_dex_cur", c_ltred);
  } else if (stats.dexterity > stats.dexterity_max) {
    i_status.set_data("num_dex_cur", c_ltgreen);
  }

  i_status.set_data("num_per_cur", stats.perception      );
  i_status.set_data("num_per_max", stats.perception_max  );
  i_status.set_data("num_per_max", c_white);
  if (stats.perception < stats.perception_max) {
    i_status.set_data("num_per_cur", c_ltred);
  } else if (stats.perception > stats.perception_max) {
    i_status.set_data("num_per_cur", c_ltgreen);
  }

  i_status.set_data("num_int_cur", stats.intelligence    );
  i_status.set_data("num_int_max", stats.intelligence_max);
  i_status.set_data("num_int_max", c_white);
  if (stats.intelligence < stats.intelligence_max) {
    i_status.set_data("num_int_cur", c_ltred);
  } else if (stats.intelligence > stats.intelligence_max) {
    i_status.set_data("num_int_cur", c_ltgreen);
  }

  i_status.set_data("num_morale", get_morale());

  i_status.set_data("num_speed",   get_speed()           );

  std::map<std::string,int> speed_mods = get_speed_modifiers();
  for (std::map<std::string,int>::iterator it = speed_mods.begin();
       it != speed_mods.end();
       it++) {
    std::stringstream mod_name, mod_amount;
    if (it->second < 0) {
      mod_name   << "<c=ltred>";
      mod_amount << "<c=ltred>";
    } else {
      mod_name   << "<c=ltgreen>";
      mod_amount << "<c=ltgreen>+";
    }
    mod_name   << it->first  << "<c=/>";
    mod_amount << it->second << "<c=/>";
    i_status.add_data("list_speed_mod_names",   mod_name.str()  );
    i_status.add_data("list_speed_mod_amounts", mod_amount.str());
  }

  for (int i = 0; i < effects.size(); i++) {
    i_status.add_data("list_status_effects", effects[i].get_display_name());
  }

  std::vector<Trait_id> trait_list;
  for (int i = 0; i < TRAIT_MAX; i++) {
    Trait_id id = Trait_id(i);
    if (has_trait(id)) {
      trait_list.push_back(id);
      std::stringstream ss_trait_name;
      if (id < TRAIT_MAX_GOOD) {
        ss_trait_name << "<c=ltgreen>";
      } else if (id < TRAIT_MAX_NEUTRAL) {
        ss_trait_name << "<c=yellow>";
      } else if (id < TRAIT_MAX_BAD) {
        ss_trait_name << "<c=ltred>";
      }
      ss_trait_name << trait_id_name(id) << "<c=/>";
      i_status.add_data("list_traits", ss_trait_name.str());
    }
  }

  i_status.select("list_status_effects");
  if (!effects.empty()) {
    i_status.set_data("text_description", effects[0].get_description());
  }

// Okay!  All done filling out the interface.
  while (true) {
    i_status.draw(&w_status);
    w_status.refresh();

    std::string selected_name = i_status.selected()->name;
    int last_selected = i_status.selected()->get_int();

    long ch = input();

    if (ch == KEY_ESC || ch == 'q' || ch == 'Q') {
      return;

    } else if (ch == '2') {
      skills_interface();
      return;

    } else if (ch == '3') {
      clothing_interface();
      return;

    } else if (ch == '4') {
      missions_interface();
      return;

    } else {
      i_status.handle_action(ch);
      if (i_status.selected()->name != selected_name ||
          i_status.selected()->get_int() != last_selected) {
        if (i_status.selected()->name == "list_status_effects") {
          int sel = i_status.selected()->get_int();
          if (!effects.empty() && sel < effects.size()) {
            i_status.set_data("text_description",
                              effects[sel].get_description());
          }
        } else {
          int sel = i_status.selected()->get_int();
          if (!trait_list.empty() && sel < trait_list.size()) {
            i_status.set_data("text_description",
                             trait_description(trait_list[sel]));
          }
        }
      }
    }
  } // while (true)
}

void Player::skills_interface()
{
  cuss::interface i_skills;
  std::string iface_file = CUSS_DIR + "/i_char_skills.cuss";
  if (!i_skills.load_from_file(iface_file)) {
    return;
  }

  Window w_skills(0, 0, 80, 24);

  setup_skills_interface(i_skills);

  i_skills.draw(&w_skills);
  w_skills.refresh();

  bool help_mode = false;

  while (true) {
    long ch = input();

    if (ch == KEY_ESC) {
      return;

    } else if (ch == '1') {
      status_interface();
      return;

    } else if (ch == '3') {
      clothing_interface();
      return;

    } else if (ch == '4') {
      missions_interface();
      return;

    } else if (ch == '?') {
      if (help_mode) {
        help_screen("skills.txt");
      }
      help_mode = !help_mode;

      if (help_mode) {
        i_skills.set_data("text_help", "\
<c=yellow>Press the letter attached to a skill for information on that skill.\
\n\n\
Press <c=pink>?<c=yellow> again for general help on skills.<c=/>");
      } else {
        i_skills.set_data("text_help", "\
<c=yellow>Press the letter attached to a skill to improve it.  You cannot \
improve a skill beyond its cap.\n\n\
Press <c=pink>?<c=yellow> and then a letter for skill description.<c=/>");
      }
      i_skills.draw(&w_skills);
      w_skills.refresh();


    } else if ( (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ) {
// We picked a skill!
      int sk_num = ch;
      if (sk_num >= 'a' && sk_num <= 'z') {
        sk_num = sk_num - 'a' + 1;
      } else {
        sk_num = sk_num - 'A' + 27;
      }
      if (sk_num >= SKILL_MAX) continue;   // no skill has that letter
      Skill_type sk = Skill_type(sk_num);

      if (help_mode) {
        help_mode = false;
        help_skill_desc(sk);
      } else {
        int cost = skills.improve_cost(sk);
        if (skills.maxed_out(sk) && has_trait(TRAIT_AUTODIDACT)) {
          cost *= 2;
        }
        if (skills.maxed_out(sk) && !has_trait(TRAIT_AUTODIDACT)) {
          popup("That skill has hit its cap!");
        } else if (experience >= cost) {
          if (query_yn("Spend %d XP to increase %s to %d?", cost,
                       skill_type_user_name(sk).c_str(),
                       skills.get_level(sk) + 1)) {
            experience -= cost;
            skills.increase_level(sk);
          }
        } else {
          popup("You do not have enough XP! (You: %d; %d required)",
                experience, cost);
        }
      }

      setup_skills_interface(i_skills);
      i_skills.draw(&w_skills);
      w_skills.refresh();

    } // End of "ch is a letter"

  } // while (true)
}

void Player::setup_skills_interface(cuss::interface& i_skills)
{
  std::string cur_name  = "list_name_1",
              cur_level = "list_level_1",
              cur_max   = "list_max_1",
              cur_cost  = "list_cost_1";

  i_skills.clear_data("list_name_1");
  i_skills.clear_data("list_level_1");
  i_skills.clear_data("list_max_1");
  i_skills.clear_data("list_cost_1");
  i_skills.clear_data("list_name_2");
  i_skills.clear_data("list_level_2");
  i_skills.clear_data("list_max_2");
  i_skills.clear_data("list_cost_2");

  int list_size = i_skills.element_height(cur_name);
  if (list_size == -1) {
    debugmsg("i_char_skills.cuss is missing element 'list_name_1'!");
    return;
  }

// Set up the lists.
  for (int i = 1; i < SKILL_MAX; i++) {

    Skill_type sk = Skill_type(i);
    int cost = skills.improve_cost(sk);
    if (skills.maxed_out(sk) && has_trait(TRAIT_AUTODIDACT)) {
      cost *= 2;
    }
    bool maxed = (skills.maxed_out(sk) && !has_trait(TRAIT_AUTODIDACT));

    std::stringstream sk_name, sk_level, sk_max, sk_cost;
    sk_name << "<c=pink>";
    if (i <= 26) {
      sk_name << char( i - 1 + 'a' );
    } else {
      sk_name << char( i - 27 + 'A' );
    }
    sk_name << "<c=/>: ";
    if (!maxed && experience >= cost) {
      sk_name << "<c=white>";
    }
    sk_name << skill_type_user_name(sk) << "<c=/>";
    i_skills.add_data(cur_name, sk_name.str());

    if (skills.get_level(sk) == 0) {
      sk_level << "<c=dkgray>";
    } else if (maxed) {
      sk_level << "<c=red>";
      sk_max   << "<c=red>";
    }
    sk_level << skills.get_level(sk) << "<c=/> /";
    i_skills.add_data(cur_level, sk_level.str());

    if (skills.is_unlocked(sk)) {
      sk_max << "<c=dkgray>--<c=/>";
    } else {
      sk_max << skills.get_max_level(sk) << "<c=/>";
    }
    i_skills.add_data(cur_max, sk_max.str());

    if (experience >= cost) {
      sk_cost << "<c=white>";
    } else {
      sk_cost << "<c=dkgray>";
    }
    sk_cost << cost << "<c=/>";
    i_skills.add_data(cur_cost, sk_cost.str());

// Switch to the next list if needed
    if (i == list_size) {
      cur_name  = "list_name_2";
      cur_level = "list_level_2";
      cur_max   = "list_max_2";
      cur_cost  = "list_cost_2";
    }
  }

  i_skills.set_data("num_experience", experience);

  i_skills.set_data("text_help", "\
<c=yellow>Press the letter attached to a skill to improve it.  You cannot \
improve a skill beyond its cap.\n\n\
Press <c=pink>?<c=yellow> and then a letter for skill description.<c=/>");

}

void Player::clothing_interface()
{
  cuss::interface i_clothing;
  std::string iface_file = CUSS_DIR + "/i_char_clothing.cuss";
  if (!i_clothing.load_from_file(iface_file)) {
    return;
  }

  Window w_clothing(0, 0, 80, 24);

// Init the lists.
  for (int i = 1; i < BODY_PART_MAX; i++) {
    Body_part bp = Body_part(i);
    i_clothing.add_data("list_part_name", body_part_name(bp));
    std::stringstream ss_bash, ss_cut, ss_pierce, ss_protection;
    int armor_bash   = get_armor(DAMAGE_BASH,   bp);
    int armor_cut    = get_armor(DAMAGE_CUT,    bp);
    int armor_pierce = get_armor(DAMAGE_PIERCE, bp);
    if (armor_bash == 0) {
      ss_bash << "<c=dkgray>";
    } else if (armor_bash >= 8) {
      ss_bash << "<c=white>";
    }
    ss_bash << armor_bash << "<c=/>";
    if (armor_cut == 0) {
      ss_cut << "<c=dkgray>";
    } else if (armor_cut >= 8) {
      ss_cut << "<c=white>";
    }
    ss_cut << armor_cut << "<c=/>";
    if (armor_pierce == 0) {
      ss_pierce << "<c=dkgray>";
    } else if (armor_pierce >= 8) {
      ss_pierce << "<c=white>";
    }
    ss_pierce << armor_pierce << "<c=/>";
    int prot = get_protection(bp);
    if (prot == 0) {
      ss_protection << "<c=dkgray>";
    } else if (prot >= 5) {
      ss_protection << "<c=white>";
    }
    ss_protection << prot << "<c=/>";
    i_clothing.add_data("list_armor_bash",   ss_bash.str()      );
    i_clothing.add_data("list_armor_cut",    ss_cut.str()       );
    i_clothing.add_data("list_armor_pierce", ss_pierce.str()    );
    i_clothing.add_data("list_protection",   ss_protection.str());
  }

  i_clothing.select("list_part_name");

  while (true) {
    Body_part bp = Body_part( i_clothing.get_int("list_part_name") + 1 );
    i_clothing.set_data("text_protection_description",
                        get_protection_meaning(bp));
    i_clothing.draw(&w_clothing);
    w_clothing.refresh();
    long ch = input();
    if (ch == KEY_ESC || ch == 'q' || ch == 'Q') {
      return;

    } else if (ch == '1') {
      status_interface();
      return;

    } else if (ch == '2') {
      skills_interface();
      return;

    } else if (ch == '4') {
      missions_interface();
      return;

    } else {
      i_clothing.handle_keypress(ch);
    }
  }
}

void Player::missions_interface()
{
  cuss::interface i_missions;
  std::string iface_file = CUSS_DIR + "/i_char_missions.cuss";
  if (!i_missions.load_from_file(iface_file)) {
    return;
  }

  Window w_missions(0, 0, 80, 24);

// Init the lists.
  for (int i = 0; i < missions.size(); i++) {
    Mission* miss = &(missions[i]);
    i_missions.add_data("list_mission_description", miss->get_description());
    i_missions.add_data("list_deadline", miss->get_deadline_text());
    //i_missions.add_data("list_time_left", miss->get_time_left_text());
    i_missions.add_data("list_experience", miss->get_experience_text());
  }

  i_missions.draw(&w_missions);
  w_missions.refresh();

  while (true) {
    long ch = input();
    if (ch == KEY_ESC || ch == 'q' || ch == 'Q') {
      return;

    } else if (ch == '1') {
      status_interface();
      return;

    } else if (ch == '2') {
      skills_interface();
      return;

    } else if (ch == '3') {
      clothing_interface();
      return;
    }
  }
}

void populate_item_lists(Player* p, int offset_size,
                         std::vector<int>  item_indices[ITEM_CLASS_MAX],
                         std::vector<char> item_letters[ITEM_CLASS_MAX],
                         std::vector<bool> include_item,
                         std::vector<std::string> &item_name,
                         std::vector<std::string> &item_weight,
                         std::vector<std::string> &item_volume)
{
  item_name.clear();
  item_weight.clear();
  item_volume.clear();
  for (int n = 0; n < ITEM_CLASS_MAX; n++) {
    if (!item_indices[n].empty()) {
      std::string class_name = "<c=ltblue>" +
                               item_class_name_plural(Item_class(n)) +
                               "<c=/>";
      item_name.push_back( class_name );
      item_weight.push_back("");
      item_volume.push_back("");
      for (int i = 0; i < item_indices[n].size(); i++) {
// Check to see if we're starting a new page.  If so, repeat the category header
        if (item_name.size() % offset_size == 0) {
          item_name.push_back( class_name + "(cont)" );
          item_weight.push_back("");
          item_volume.push_back("");
        }
        int index = item_indices[n][i];
        Item* item = &( p->inventory[ index ] );
        bool inc = include_item[index];
        std::stringstream item_ss, weight_ss, volume_ss;
        item_ss << (inc ? "<c=green>" : "<c=ltgray>") << item_letters[n][i] <<
                   (inc ? " + " : " - ") << item->get_name_full() << "<c=/>";
        item_name.push_back( item_ss.str() );
        weight_ss << (inc ? "<c=green>" : "<c=ltgray>") << item->get_weight() <<
                     "<c=/>";
        item_weight.push_back( weight_ss.str() );
        volume_ss << (inc ? "<c=green>" : "<c=ltgray>") << item->get_volume() <<
                     "<c=/>";
        item_volume.push_back( volume_ss.str() );
      }
    }
  }
}
