#include "settings.h"
#include "window.h"
#include "globals.h"
#include "files.h"
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

Settings SETTINGS;
extern int TILE_ZOOM;                // tiles.cpp

const int VIEW_SIZES[VIEW_SIZE_N] = { 12, 16, 24, 32, 48 };
const int CHART_ZOOMS[CHART_ZOOM_N] = { 3, 6, 12, 24 };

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

const int MOST = 5;                  // choices an option can have
struct Option_row { const char* key; const char* text; int def; const char* choices[MOST]; };
const Option_row OPTIONS[OPT_MAX] = {
  { "lapse",        "Waiting, sleeping and long work",  0, { "normal", "slow", "quick", "not shown" } },
  { "shots",        "Bullets and arrows in flight",     0, { "normal", "quick", "not shown" } },
  { "ashore",       "Ask before going ashore",          1, { "no", "yes" } },
  { "autosave",     "Save by itself",                   0, { "never", "at each harbor", "every day" } },
  { "view",         "Size of everything in view",       2, { "tiny", "small", "normal", "large", "huge" } },
  { "clock",        "Clock",                            0, { "12 hours", "24 hours" } },
  { "temperature",  "Temperature",                      0, { "Celsius", "Fahrenheit" } },
  { "fall",         "Rain and snow on the screen",      0, { "full", "light", "none" } },
  { "flash",        "Lightning lights up the screen",   1, { "no", "yes" } },
  { "minimap",      "Minimap ashore",                   0, { "close", "normal", "wide" } },
  { "chart_zoom",   "Opens at",                         1, { "wide", "normal", "close", "closest" } },
  { "chart_names",  "Names",                            1, { "off", "on" } },
  { "chart_waters", "Mark out the waters you point at", 1, { "no", "yes" } },
};
struct Section { int first; const char* title; };
const Section SECTIONS[] = { { OPT_LAPSE, "Playing" }, { OPT_VIEW, "Screen" },
                             { OPT_CHART_ZOOM, "Sea chart" } };
const int SECTION_N = sizeof(SECTIONS) / sizeof(SECTIONS[0]);

int choices(int o)
{
  int n = 0;
  while (n < MOST && OPTIONS[o].choices[n]) n++;
  return n;
}

std::string settings_path()
{
  return (SCRIPT_MODE && SAVE_DIR == "./save" ? SCRIPT_OUT : SAVE_DIR) + "/settings.cfg";
}

} // namespace

Settings::Settings()
{
  reset();
}

void Settings::reset()
{
  for (int i = 0; i < ALERT_MAX; i++) stops[i] = ALERTS[i].on;
  for (int i = 0; i < OPT_MAX; i++) opt[i] = OPTIONS[i].def;
}

void Settings::apply()
{
  TILE_ZOOM = VIEW_SIZES[opt[OPT_VIEW]];
}

// By name, so one from another version still reads
void Settings::load()
{
  std::ifstream in(settings_path().c_str());
  std::string line;
  while (std::getline(in, line)) {
    std::stringstream ss(line);
    std::string key;
    int v;
    if (!(ss >> key >> v)) continue;
    for (int i = 0; i < ALERT_MAX; i++) {
      if (key == std::string("stop_") + ALERTS[i].key) stops[i] = (v != 0);
    }
    for (int i = 0; i < OPT_MAX; i++) {
      if (key == OPTIONS[i].key && v >= 0 && v < choices(i)) opt[i] = v;
    }
  }
  apply();
}

void Settings::save()
{
  std::ofstream out(settings_path().c_str());
  for (int i = 0; i < ALERT_MAX; i++) {
    out << "stop_" << ALERTS[i].key << " " << (stops[i] ? 1 : 0) << "\n";
  }
  for (int i = 0; i < OPT_MAX; i++) out << OPTIONS[i].key << " " << opt[i] << "\n";
}

std::string temperature_text(float celsius)
{
  bool f = SETTINGS.opt[OPT_TEMP] == 1;
  std::stringstream ss;
  ss << (int)floorf((f ? celsius * 9 / 5 + 32 : celsius) + 0.5f) << (f ? " F" : " C");
  return ss.str();
}

void settings_screen()
{
  extern int TERM_COLS, TERM_ROWS;
  Row_picker pick;
  int fw, fh;
  get_font_size(fw, fh);
  mouse_events(true);
  const int W = 64, VALUE = 42;                     // a row's width; where its choice stands
  while (true) {
    Window w(0, 0, TERM_COLS, TERM_ROWS);
    w.clear();
    pick.begin();
    std::vector<int> at;                            // each row's line on the screen
    w.putstr_raw(1, 0, c_ltblue, c_black, "SETTINGS");
    int y = 2;
    w.putstr_raw(1, y++, c_yellow, c_black, "Stop a held key at sea or swimming when");
    for (int i = 0; i < ALERT_MAX; i++, y++) {
      std::string row = std::string("[") + (SETTINGS.stops[i] ? "x" : " ") + "] " + ALERTS[i].text;
      w.putstr_raw(1, y, SETTINGS.stops[i] ? c_white : c_dkgray, c_black, row);
      pick.add(1, y, W, 1000 + i, row);
      at.push_back(y);
    }
    for (int o = 0; o < OPT_MAX; o++, y++) {
      for (int s = 0; s < SECTION_N; s++) {
        if (SECTIONS[s].first != o) continue;
        y++;
        w.putstr_raw(1, y++, c_yellow, c_black, SECTIONS[s].title);
      }
      std::string row = OPTIONS[o].text, pad(VALUE - row.size(), ' ');
      std::string value = OPTIONS[o].choices[SETTINGS.opt[o]];
      w.putstr_raw(1, y, c_ltgray, c_black, row);
      w.putstr_raw(1 + VALUE, y, c_white, c_black, value);
      pick.add(1, y, W, 1000 + ALERT_MAX + o, row + pad + "< " + value + " >");
      at.push_back(y);
    }
    w.putstr_raw(1, TERM_ROWS - 1, c_dkgray, c_black,
                 "up/down: pick   left/right, Enter or click: change   R: all back to normal   Esc: done");
    pick.draw(w);
    w.refresh();
    long ch = input();
    int step = 0;
    if (ch == KEY_MOUSE_CLICK) {
      int mx, my;
      if (!mouse_pixel(mx, my) || mx / fw > W) continue;
      for (int i = 0; i < at.size(); i++) {
        if (at[i] != my / fh) continue;
        pick.sel = i;
        step = 1;
      }
    } else if (ch == KEY_ESC || ch == 'q' || ch == 'Q' || ch == 'O') {
      break;
    } else if (ch == 'R') {
      SETTINGS.reset();
      SETTINGS.apply();
      SETTINGS.save();
      continue;
    } else if (ch == KEY_LEFT || ch == KEY_RIGHT) {
      step = ch == KEY_LEFT ? -1 : 1;
    } else if (pick.key(ch == ' ' ? '\n' : ch) >= 1000) {
      step = 1;
    }
    if (step == 0) continue;
    if (pick.sel < ALERT_MAX) {
      SETTINGS.stops[pick.sel] = !SETTINGS.stops[pick.sel];
    } else {
      int o = pick.sel - ALERT_MAX, n = choices(o);
      SETTINGS.opt[o] = (SETTINGS.opt[o] + step + n) % n;
    }
    SETTINGS.apply();
    SETTINGS.save();
  }
  mouse_events(false);
  erase();
}
