#include "settings.h"
#include "window.h"
#include "globals.h"
#include "files.h"
#include <fstream>
#include <string>

Settings SETTINGS;

namespace {

struct Alert_row { const char* key; const char* text; bool on; };
const Alert_row ALERTS[ALERT_MAX] = {
  { "enemy_shore", "An enemy comes into sight on land",                      true },
  { "enemy_sea",   "An enemy comes into sight in the water or on a ship",    true },
  { "wound",       "You're hurt",                                            true },
  { "boat",        "Your boat takes a knock, damage or runs aground",        true },
  { "sea",         "Storms, fog, things adrift, someone's waters",           true },
  { "ship",        "Other ships: hails, chases, sinkings",                   true },
  { "weather",     "The weather turns",                                      false },
  { "body",        "Cold, wet, hunger and the like",                         false }
};

std::string settings_path()
{
  return (SCRIPT_MODE ? SCRIPT_OUT : SAVE_DIR) + "/settings.cfg";
}

} // namespace

Settings::Settings()
{
  for (int i = 0; i < ALERT_MAX; i++) stops[i] = ALERTS[i].on;
}

// By name, so one from another version still reads
void Settings::load()
{
  std::ifstream in(settings_path().c_str());
  std::string key;
  int on;
  while (in >> key >> on) {
    for (int i = 0; i < ALERT_MAX; i++) {
      if (key == std::string("stop_") + ALERTS[i].key) stops[i] = (on != 0);
    }
  }
}

void Settings::save()
{
  std::ofstream out(settings_path().c_str());
  for (int i = 0; i < ALERT_MAX; i++) {
    out << "stop_" << ALERTS[i].key << " " << (stops[i] ? 1 : 0) << "\n";
  }
}

void settings_screen()
{
  extern int TERM_COLS, TERM_ROWS;
  Row_picker pick;
  int fw, fh;
  get_font_size(fw, fh);
  mouse_events(true);
  while (true) {
    Window w(0, 0, TERM_COLS, TERM_ROWS);
    w.clear();
    pick.begin();
    w.putstr_raw(1, 0, c_ltblue, c_black, "SETTINGS");
    w.putstr_raw(1, 2, c_yellow, c_black, "Stop a held key at sea or swimming when:");
    for (int i = 0; i < ALERT_MAX; i++) {
      std::string row = std::string(1, char('a' + i)) + ") [" + (SETTINGS.stops[i] ? "x" : " ") +
                        "] " + ALERTS[i].text;
      w.putstr_raw(1, 4 + i, SETTINGS.stops[i] ? c_white : c_dkgray, c_black, row);
      pick.add(1, 4 + i, 64, 'a' + i, row);
    }
    w.putstr_raw(1, TERM_ROWS - 1, c_dkgray, c_black,
                 "a-h, Enter, space or click: on/off   up/down: pick   Esc: done");
    pick.draw(w);
    w.refresh();
    long ch = input();
    int hit = -1;
    if (ch == KEY_MOUSE_CLICK) {
      int mx, my;
      if (!mouse_pixel(mx, my)) continue;
      hit = my / fh - 4;
      if (mx / fw > 64 || hit < 0 || hit >= ALERT_MAX) continue;
      pick.sel = hit;
    } else {
      ch = pick.key(ch == ' ' ? '\n' : ch);
      if (ch == KEY_ESC || ch == 'q' || ch == 'O') break;
      if (ch >= 'a' && ch < 'a' + ALERT_MAX) hit = pick.sel = ch - 'a';
    }
    if (hit >= 0) {
      SETTINGS.stops[hit] = !SETTINGS.stops[hit];
      SETTINGS.save();
    }
  }
  mouse_events(false);
  erase();
}
