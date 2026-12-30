#include <algorithm>
#include <vector>
#include <string>
#include <list>
#include <cstring>
#include <sstream>
#include <chrono>
#include "window.h"
#include "cuss.h"

bool parse_color_tags(std::string text, std::vector<std::string> &segments,
                      std::vector<long> &color_pairs, nc_color fg = c_white,
                      nc_color bg = c_black);

std::string strip_tags(std::string text);

std::list<Window*> WINDOWLIST;

Window::Window()
{
 w = newwin(0, 0, 0, 0);
 outlined = false;
 xdim = 0;
 ydim = 0;
 type = WINDOW_TYPE_GENERAL;
 WINDOWLIST.push_back(this);
}

extern int TERM_COLS, TERM_ROWS;   // catacurse.cpp

Window::Window(int posx, int posy, int sizex, int sizey, Window_type ntype)
{
// Snakeskin: the terminal can be bigger than 80x25 (FONTDATA).  A full-screen
// menu written for 80x25 gets a window over the whole terminal, so the map
// and HUD don't show through around it; it still reports 80x25 to its code.
 if (posx == 0 && posy == 0 && sizex == 80 && (sizey == 24 || sizey == 25) &&
     (TERM_COLS > 80 || TERM_ROWS > 25)) {
  w = newwin(TERM_ROWS, TERM_COLS, 0, 0);
 } else {
  w = newwin(sizey, sizex, posy, posx);
 }
 outlined = false;
 xdim = sizex;
 ydim = sizey;
 type = ntype;
 WINDOWLIST.push_back(this);
}

Window::~Window()
{
 delwin(w);
 //WINDOWLIST.remove(this);
}

void Window::init(int posx, int posy, int sizex, int sizey, Window_type ntype)
{
 delwin(w);
 w = newwin(sizey, sizex, posy, posx);
 xdim = sizex;
 ydim = sizey;
 type = ntype;
}

void Window::close()
{
 delwin(w);
 WINDOWLIST.remove(this);
 refresh_all(true);
}

void Window::resize(int sizex, int sizey)
{
  wresize(w, sizey, sizex);
}

void Window::outline()
{
 outlined = true;
 long col = get_color_pair(c_white, c_black);
 wattron(w, col);
 wborder(w, LINE_XOXO, LINE_XOXO, LINE_OXOX, LINE_OXOX,
            LINE_OXXO, LINE_OOXX, LINE_XXOO, LINE_XOOX );
 wattroff(w, col);
}

glyph Window::glyphat(int x, int y)
{
 glyph ret;
 if (type == WINDOW_TYPE_TEXT || type == WINDOW_TYPE_OTHER ||
     x < 0 || x >= xdim || y < 0 || y >= ydim)
  return ret; // Whatever a default glyph is

 long wi = mvwinch(w, y, x);
 //ret.symbol = wi - ((wi & A_COLOR) + (wi & A_ATTRIBUTES));
 ret.symbol = wi & A_CHARTEXT;
 extract_colors(wi & A_COLOR, wi & A_ATTRIBUTES, ret.fg, ret.bg);
 return ret;
}
 
void Window::putch(int x, int y, nc_color fg, nc_color bg, long sym)
{
/*
 if (outlined) {
  x++;
  y++;
 }
*/
 long col = get_color_pair(fg, bg);
 wattron(w, col);
 mvwaddch(w, y, x, sym);
 wattroff(w, col);
}

void Window::putglyph(int x, int y, glyph gl)
{
 if (type == WINDOW_TYPE_TEXT || type == WINDOW_TYPE_OTHER)
  return;
 putch(x, y, gl.fg, gl.bg, gl.symbol);
}

void Window::putstr(int x, int y, nc_color fg, nc_color bg, std::string str,
                    ...)
{
 if (type == WINDOW_TYPE_GLYPHS)
  return;
 va_list ap;
 va_start(ap, str);
 char buff[8192];
 vsprintf(buff, str.c_str(), ap);
 va_end(ap);

 std::string prepped = buff;
 long col = get_color_pair(fg, bg);

 if (prepped.find("<c=") == std::string::npos) {
// No need to do color segments, so just print!
  wattron(w, col);
  mvwprintw(w, y, x, "%s", buff);
  wattroff(w, col);
 } else { // We need to do color segments!
  wmove(w, y, x);
  std::vector<std::string> segments;
  std::vector<long> color_pairs;
  parse_color_tags(prepped, segments, color_pairs, fg, bg);
  for (int i = 0; i < segments.size(); i++) {
   wattron( w, color_pairs[i] );
   wprintw(w, "%s", segments[i].c_str());
   wattroff( w, color_pairs[i] );
  }
 }        // We need to do color segments!

}

void Window::putstr_raw(int x, int y, nc_color fg, nc_color bg, std::string str,
                        ...)
{
 if (type == WINDOW_TYPE_GLYPHS)
  return;
 va_list ap;
 va_start(ap, str);
 char buff[8192];
 vsprintf(buff, str.c_str(), ap);
 va_end(ap);

 std::string prepped = buff;
 long col = get_color_pair(fg, bg);

 wattron(w, col);
 mvwprintw(w, y, x, "%s", buff);
 wattroff(w, col);
}
 
void Window::putstr_n(int x, int y, nc_color fg, nc_color bg, int maxlength,
                      std::string str, ...)
{
 if (type == WINDOW_TYPE_GLYPHS)
  return;
 va_list ap;
 va_start(ap, str);
 char buff[8192];
 vsprintf(buff, str.c_str(), ap);
 va_end(ap);

 std::string prepped = buff;
 long col = get_color_pair(fg, bg);

 if (prepped.find("<c=") == std::string::npos) {
// No need to do color segments, so just print!
  wattron(w, col);
  mvwprintw(w, y, x, "%s", prepped.substr(0, maxlength).c_str());
  wattroff(w, col);
 } else { // We need to do color segments!
  wmove(w, y, x);
  std::vector<std::string> segments;
  std::vector<long> color_pairs;
  parse_color_tags(prepped, segments, color_pairs, fg, bg);
  for (int i = 0; i < segments.size(); i++) {
   wattron( w, color_pairs[i] );
   if (segments[i].length() > maxlength) {
    wprintw(w, "%s", segments[i].substr(0, maxlength).c_str());
    wattroff( w, color_pairs[i] );
    return; // Stop; we've run out of space.
   } else {
    wprintw(w, "%s", segments[i].c_str());
    maxlength -= segments[i].length();
    wattroff( w, color_pairs[i] );
   }
  }
 } // We need to do color segments!

}

void Window::putstr_r(int x, int y, nc_color fg, nc_color bg, int maxlength,
                      std::string str, ...)
{
 if (type == WINDOW_TYPE_GLYPHS)
  return;
 va_list ap;
 va_start(ap, str);
 char buff[8192];
 vsprintf(buff, str.c_str(), ap);
 va_end(ap);

 std::string prepped = buff;
 std::string tagless = strip_tags(prepped);
  //std::string tagless = prepped;
 if (tagless.length() < maxlength) {
  x += maxlength - tagless.length();
 }
 long col = get_color_pair(fg, bg);

 if (prepped.find("<c=") == std::string::npos) {
// No need to do color segments, so just print!
  wattron(w, col);
  mvwprintw(w, y, x, "%s", prepped.substr(0, maxlength).c_str());
  wattroff(w, col);
 } else { // We need to do color segments!
  wmove(w, y, x);
  std::vector<std::string> segments;
  std::vector<long> color_pairs;
  parse_color_tags(prepped, segments, color_pairs, fg, bg);
  for (int i = 0; i < segments.size(); i++) {
   wattron( w, color_pairs[i] );
   if (segments[i].length() > maxlength) {
    wprintw(w, "%s", segments[i].substr(0, maxlength).c_str());
    wattroff( w, color_pairs[i] );
    return; // Stop; we've run out of space.
   } else {
    wprintw(w, "%s", segments[i].c_str());
    maxlength -= segments[i].length();
    wattroff( w, color_pairs[i] );
   }
  }
 } // We need to do color segments!
}

void Window::putstr_c(int x, int y, nc_color fg, nc_color bg, int maxlength,
                      std::string str, ...)
{
 if (type == WINDOW_TYPE_GLYPHS)
  return;
 va_list ap;
 va_start(ap, str);
 char buff[8192];
 vsprintf(buff, str.c_str(), ap);
 va_end(ap);

 std::string prepped = buff;
 std::string tagless = strip_tags(prepped);
  //std::string tagless = prepped;
 if (tagless.length() < maxlength) {
  x += (maxlength - tagless.length()) / 2;
 }
 long col = get_color_pair(fg, bg);

 if (prepped.find("<c=") == std::string::npos) {
// No need to do color segments, so just print!
  wattron(w, col);
  mvwprintw(w, y, x, "%s", prepped.substr(0, maxlength).c_str());
  wattroff(w, col);
 } else { // We need to do color segments!
  wmove(w, y, x);
  std::vector<std::string> segments;
  std::vector<long> color_pairs;
  parse_color_tags(prepped, segments, color_pairs, fg, bg);
  for (int i = 0; i < segments.size(); i++) {
   wattron( w, color_pairs[i] );
   if (segments[i].length() > maxlength) {
    wprintw(w, "%s", segments[i].substr(0, maxlength).c_str());
    wattroff( w, color_pairs[i] );
    return; // Stop; we've run out of space.
   } else {
    wprintw(w, "%s", segments[i].c_str());
    maxlength -= segments[i].length();
    wattroff( w, color_pairs[i] );
   }
  }
 } // We need to do color segments!
}

void Window::clear_area(int x1, int y1, int x2, int y2)
{
 if (type == WINDOW_TYPE_OTHER)
  return;
 for (int x = x1; x <= x2; x++) {
  for (int y = y1; y <= y2; y++)
   putch(x, y, c_black, c_black, 'x');
 }
}

void Window::line_v(int x, nc_color fg, nc_color bg)
{
 if (type != WINDOW_TYPE_GENERAL) // Only general (read: non-graphic) windows!
  return;
 for (int y = (outlined ? 1 : 0); y < (outlined ? ydim - 1 : ydim); y++)
  putch(x, y, fg, bg, LINE_XOXO);

 if (outlined) { // Alter the outline so it attaches to our line
  putch(x, 0, fg, bg, LINE_OXXX);
  putch(x, ydim - 1, fg, bg, LINE_XXOX);
 }
}

void Window::line_h(int y, nc_color fg, nc_color bg)
{
 if (type != WINDOW_TYPE_GENERAL) // Only general (read: non-graphic) windows!
  return;
 for (int x = (outlined ? 1 : 0); x < (outlined ? xdim - 1 : xdim); x++)
  putch(x, y, fg, bg, LINE_OXOX);

 if (outlined) { // Alter the outline so it attaches to our line
  putch(0, y, fg, bg, LINE_XXXO);
  putch(xdim - 1, y, fg, bg, LINE_XOXX);
 }
}

void Window::clear()
{
 werase(w);
}

void Window::refresh()
{
 wrefresh(w);
}

void init_display()
{
 initscr();
 noecho();
 cbreak();
 keypad(stdscr, true);
 init_colors();
 curs_set(0);
 timeout(1);
 getch();
 timeout(-1);
}

void end_display()
{
  erase();
  endwin();
}

long input()
{
 flushinp();
 return getch();
}

// Snakeskin: a key the player meant for this prompt.  Someone holding . to
// sail on would otherwise answer (and dismiss) a prompt the moment it
// opened: keys in the first 0.4 s are dropped, and so is a key that keeps
// auto-repeating from being held down.  Test scripts feed keys instantly,
// so they skip this.
long deliberate_key()
{
 flushinp();
 if (SCRIPT_MODE) return getch();
 typedef std::chrono::steady_clock clk;
 clk::time_point shown = clk::now(), last = shown;
 long held = -1;
 while (true) {
  long ch = getch();
  if (ch == ERR) continue;                          // a timed-out wait
  clk::time_point t = clk::now();
  long since_shown = std::chrono::duration_cast<std::chrono::milliseconds>(t - shown).count();
  long since_last = std::chrono::duration_cast<std::chrono::milliseconds>(t - last).count();
  last = t;
  if (since_shown < 400) {
   held = ch;
   continue;
  }
  if (ch == held && since_last < 200) continue;     // still held down
  return ch;
 }
}

void debugmsg(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char buff[2048];
 vsprintf(buff, mes, ap);
 va_end(ap);
 if (SCRIPT_MODE) {
  script_note(std::string("DEBUGMSG: ") + buff);
  return;
 }
 attron(COLOR_PAIR(3));
 mvprintw(0, 0, "DEBUG: %s      \n  Press spacebar...", buff);
 while(getch() != ' ');
 attroff(COLOR_PAIR(3));
}

void refresh_all(bool erase) // erase defaults to false
{
 if (erase)
  clear();

 for (std::list<Window*>::iterator it = WINDOWLIST.begin();
      it != WINDOWLIST.end(); it++)
  (*it)->refresh();
}

void get_screen_dims(int &xdim, int &ydim)
{
  getmaxyx(stdscr, ydim, xdim);
}

std::string key_name(long ch)
{
 switch (ch) {
  case KEY_UP:        return "UP";
  case KEY_RIGHT:     return "RIGHT";
  case KEY_LEFT:      return "LEFT";
  case KEY_DOWN:      return "DOWN";
  case '\n':          return "ENTER";
  case '\t':          return "TAB";
  case KEY_ESC:       return "ESC";
  case KEY_BACKSPACE:
  case 127:
  case 8:             return "BACKSPACE";
  default:
   if (ch < 256) {
    std::stringstream ret;
    ret << char(ch);
    return ret.str();
   } else {
    std::stringstream ret;
    ret << "[" << int(ch) << "]";
    return ret.str();
   }
 }
 return "???";
}

bool is_backspace(long ch)
{
  return (ch == KEY_BACKSPACE || ch == 127 || ch == 8);
}

/*
std::string file_selector(std::string start)
{
 #if (defined _WIN32 || defined __WIN32__)
  debugmsg("Sorry, file_selector() not yet coded for Windows.");
  return;
 #endif
 int winx, winy;
 getmaxyx(stdscr, winx, winy); // Get window size

 Window w_select(0, 0, winx, winy);
 w_select.outline();
 
*/

std::string string_input_popup(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char buff[1024];
 vsprintf(buff, mes, ap);
 va_end(ap);
 return string_edit_popup("", buff);
}

std::string string_edit_popup(std::string orig, const char *mes, ...)
{
 std::string ret = orig;
 va_list ap;
 va_start(ap, mes);
 char buff[1024];
 vsprintf(buff, mes, ap);
 va_end(ap);
 int startx = strlen(buff) + 2;
 Window w(0, 11, 80, 3);
 w.outline();
 w.putstr(1, 1, c_ltred, c_black, buff);
 w.putstr(startx, 1, c_magenta, c_black, ret);
 for (int i = startx + ret.length() + 1; i < 79; i++)
  w.putch(i, 1, c_ltgray, c_black, '_');
 int posx = startx + ret.length();
 w.putch(posx, 1, c_ltgray, c_blue, '_');
 do {
  w.refresh();
  long ch = getch();
  if (ch == 27) {	// Escape
   return orig;
  } else if (ch == '\n') {
   return ret;
  } else if (ch == KEY_BACKSPACE || ch == 127) {
   if (posx > startx) {
// Move the cursor back and re-draw it
    ret = ret.substr(0, ret.size() - 1);
    w.putch(posx, 1, c_ltgray, c_black, '_');
    posx--;
    w.putch(posx, 1, c_ltgray, c_blue, '_');
   }
  } else {
   ret += ch;
   w.putch(posx, 1, c_magenta, c_black, ch);
   posx++;
   w.putch(posx, 1, c_ltgray, c_blue, '_');
  }
 } while (true);
}

std::vector<std::string> popup_lines(const std::string &text);
std::string strip_colour_tags(const std::string &s);

// Snakeskin: how much of something.  Opens on all you can have (offer), so Enter
// takes the lot; the first digit typed starts the number afresh.  Down from one
// comes round to the most, and up from the most to one.
int amount_popup(const std::string &what, const std::string &unit, int full, int offer,
                 std::function<int(int)> cost, int start, const std::string &over)
{
  extern int TERM_COLS, TERM_ROWS;
  if (offer <= 1) return std::max(0, offer);
  const std::string title = strip_colour_tags(what);
  const std::string keys = "Up/down or type   Enter: done   Esc: never mind";
  int wide = std::max((int)title.size(), (int)keys.size()) + 4;
  int high = 7;
  if (!over.empty()) {                     // no edges of the last popup left round it
    std::vector<std::string> under = popup_lines(over);
    for (int i = 0; i < under.size(); i++) {
      wide = std::max(wide, (int)strip_colour_tags(under[i]).size() + 2);
    }
    high = std::max(high, std::min(25, (int)under.size() + 1) + 1);
  }
  Window w((TERM_COLS - wide) / 2, (TERM_ROWS - high + 1) / 2, wide, high);
  int n = start > 0 ? std::min(start, offer) : offer;
  bool fresh = true, first = true;
  while (true) {
    w.clear();
    w.outline();
    std::string num = n > 0 ? std::to_string(n) : "";
    w.putstr_raw(2, 1, c_white, c_black, title);
    w.putstr_raw(2, 3, c_black, fresh ? c_ltgray : c_white, " " + num + " ");
    std::string of = "of " + std::to_string(full) + " " + unit;
    w.putstr_raw(5 + num.size(), 3, c_ltgray, c_black, of);
    if (cost) {
      w.putstr_raw(8 + num.size() + of.size(), 3, c_yellow, c_black,
                   "$" + std::to_string(n > 0 ? cost(n) : 0));
    }
    w.putstr_raw(2, high - 2, c_dkgray, c_black, keys);
    w.refresh();
    long ch = first ? deliberate_key() : getch();
    first = false;
    if (ch == 27) return 0;
    if (ch == '\n') return n;
    if (ch >= '0' && ch <= '9') {
      n = std::min(offer, (fresh ? 0 : n) * 10 + (int)(ch - '0'));
      fresh = false;
    } else if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
      n = fresh ? 0 : n / 10;
      fresh = false;
    } else if (ch == KEY_UP || ch == 'k' || ch == '+') {
      n = n >= offer ? 1 : n + 1;
      fresh = true;
    } else if (ch == KEY_DOWN || ch == 'j' || ch == '-') {
      n = n <= 1 ? offer : n - 1;
      fresh = true;
    }
  }
}

int int_input_popup(const char *mes, ...)
{
 std::string ret;
 bool negative = false;
 va_list ap;
 va_start(ap, mes);
 char buff[1024];
 vsprintf(buff, mes, ap);
 va_end(ap);
 int startx = strlen(buff) + 3;
 Window w(0, 11, 80, 3);
 w.outline();
 w.putstr(1, 1, c_ltred, c_black, buff);
 w.putstr(startx, 1, c_magenta, c_black, ret);
 for (int i = startx + ret.length() + 1; i < 79; i++)
  w.putch(i, 1, c_ltgray, c_black, '_');
 int posx = startx + ret.length();
 w.putch(posx, 1, c_ltgray, c_blue, '_');
 bool done = false;
 while (!done) {
  w.refresh();
  long ch = getch();
  if (ch == 27) {	// Escape
   return 0;
  } else if (ch == '\n') {
   done = true;
  } else if (ch == KEY_BACKSPACE || ch == 127) {
   if (posx > startx) {
// Move the cursor back and re-draw it
    ret = ret.substr(0, ret.size() - 1);
    w.putch(posx, 1, c_ltgray, c_black, '_');
    posx--;
    w.putch(posx, 1, c_ltgray, c_blue, '_');
   }
  } else if (ch >= '0' && ch <= '9') {
   ret += ch;
   w.putch(posx, 1, c_magenta, c_black, ch);
   posx++;
   w.putch(posx, 1, c_ltgray, c_blue, '_');
  } else if (ch == '-') {
   negative = !negative;
   if (negative)
    w.putch(startx - 1, 1, c_magenta, c_black, '-');
   else
    w.putch(startx - 1, 1, c_black, c_black, 'x');
  }
 }

 int retnum = 0;
 for (int i = 0; i < ret.length(); i++) {
  int val = ret[i] - '0';
  for (int n = 0; n < (ret.length() - 1 - i); n++)
   val *= 10;
  retnum += val;
 }
 if (negative)
  retnum *= -1;
 return retnum;
}

// Snakeskin: lines shaped "  a) something" are choices: up/down moves a
// highlight over them and Enter picks it (the key is returned as if typed).
// Letters still answer straight away; a popup without such lines is as it was.
std::string strip_colour_tags(const std::string &s)
{
 std::string out;
 for (size_t i = 0; i < s.size(); i++) {
  if (s[i] == '<' && i + 2 < s.size() && s[i + 1] == 'c' && s[i + 2] == '=') {
   size_t e = s.find('>', i);
   if (e != std::string::npos) { i = e; continue; }
  }
  out += s[i];
 }
 return out;
}

// Snakeskin: a popup's text in lines; one too long for the screen is wrapped at
// its spaces (it ran off both edges before), a colour carried over the break.
std::vector<std::string> popup_lines(const std::string &text)
{
 const size_t WRAP = 76;
 std::vector<std::string> ret;
 size_t start = 0;
 while (true) {
  size_t nl = text.find('\n', start);
  std::string line = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
  if ((int)strip_colour_tags(line).size() > TERM_COLS - 4) {
   std::string cur, tag;
   size_t seen = 0, space = std::string::npos;      // seen: letters in cur; space: last in cur
   for (size_t i = 0; i < line.size(); i++) {
    if (line.compare(i, 3, "<c=") == 0 && line.find('>', i) != std::string::npos) {
     size_t e = line.find('>', i);
     tag = line.substr(i, e - i + 1);
     cur += tag;
     i = e;
     if (tag == "<c=/>") tag = "";
     continue;
    }
    if (line[i] == ' ') space = cur.size();
    cur += line[i];
    if (++seen > WRAP) {
     bool at_space = space != std::string::npos && space > 0;
     std::string rest = at_space ? cur.substr(space + 1) : "";
     ret.push_back(at_space ? cur.substr(0, space) : cur);
     cur = tag + rest;
     seen = strip_colour_tags(rest).size();
     space = std::string::npos;
    }
   }
   ret.push_back(cur);
  } else {
   ret.push_back(line);
  }
  if (nl == std::string::npos) break;
  start = nl + 1;
 }
 return ret;
}

static void draw_popup(const std::string &text)
{
 std::vector<std::string> lines = popup_lines(text);
 int width = 0, height = std::min((int)lines.size() + 2, TERM_ROWS);
 for (size_t i = 0; i < lines.size(); i++) {
  width = std::max(width, (int)strip_colour_tags(lines[i]).size() + 2);
 }
 Window w((TERM_COLS - width) / 2, (TERM_ROWS - height) / 2, width, height);
 w.outline();
 for (int i = 0; i < (int)lines.size() && i < height - 2; i++) {
  w.putstr(1, 1 + i, c_ltgray, c_black, lines[i].c_str());
 }
 w.refresh();
}

static long option_key(const std::string &line)
{
 std::string t = strip_colour_tags(line);
 size_t k = t.find_first_not_of(' ');
 if (k == std::string::npos || k + 2 >= t.size()) return 0;
 unsigned char c = t[k];
 if (c <= ' ' || c == '(' || t[k + 1] != ')' || t[k + 2] != ' ') return 0;
 return c;
}

long popup_getkey(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char buff[8192];
 vsprintf(buff, mes, ap);
 va_end(ap);
 std::string tmp = buff;
 if (SCRIPT_MODE) script_note("[popup_getkey] " + tmp);
 std::vector<std::string> lines = popup_lines(tmp);
 int width = 0;
 for (int i = 0; i < lines.size(); i++) {
  width = std::max(width, (int)strip_colour_tags(lines[i]).size());
 }
 width += 2;
 int height = std::min(25, (int)lines.size() + 1);
 int shown = height - 1;
 std::vector<int> opt_line;
 std::vector<long> opt_key;
 for (int i = 0; i < lines.size() && i < shown; i++) {
  long k = option_key(lines[i]);
  if (k) { opt_line.push_back(i); opt_key.push_back(k); }
 }
 Window w(int((TERM_COLS - width) / 2), int((TERM_ROWS - height) / 2), width, height + 1);
 int sel = 0;
 bool first = true;
 while (true) {
  w.clear();
  w.outline();
  for (int i = 0; i < lines.size() && i < shown; i++) {
   bool hi = !opt_line.empty() && opt_line[sel] == i;
   if (hi) {
    std::string t = strip_colour_tags(lines[i]);
    t.resize(std::max(0, width - 2), ' ');
    w.putstr_raw(1, 1 + i, c_black, c_ltgray, t);
   } else {
    w.putstr(1, 1 + i, c_white, c_black, lines[i]);
   }
  }
  w.refresh();
  long ch = first ? deliberate_key() : getch();
  first = false;
  if (ch == ERR) continue;
  if (opt_line.empty()) return ch;
  if (ch == KEY_UP) { sel = (sel + opt_line.size() - 1) % opt_line.size(); continue; }
  if (ch == KEY_DOWN) { sel = (sel + 1) % opt_line.size(); continue; }
  if (ch == '\n' || ch == '\r') return opt_key[sel];
  return ch;
 }
}

// Snakeskin: a yes/no question with Yes and No to choose between (left/right
// or Tab, Enter), y or n straight away; Esc or any other key is no.
// deliberate: drop held-down keys first (see deliberate_key).
bool yn_select(const std::string &text, bool deliberate)
{
 if (SCRIPT_MODE) script_note("[query_yn] " + text);
 std::vector<std::string> lines = popup_lines(text);
 if (lines.size() > 30) lines.resize(30);
 int width = 24;
 for (int i = 0; i < lines.size(); i++) {
  width = std::max(width, (int)lines[i].size() + 4);
 }
 width = std::min(width, TERM_COLS);
 int height = lines.size() + 4;
 Window w(int((TERM_COLS - width) / 2), int((TERM_ROWS - height) / 2), width, height);
 bool yes = false;
 bool first = true;
 while (true) {
  w.clear();
  w.outline();
  for (int i = 0; i < lines.size(); i++) {
   w.putstr_raw(2, 1 + i, c_white, c_black, lines[i]);
  }
  int bx = (width - 16) / 2, by = height - 2;
  w.putstr_raw(bx, by, yes ? c_black : c_ltgray, yes ? c_ltgreen : c_black, " Yes ");
  w.putstr_raw(bx + 10, by, !yes ? c_black : c_ltgray, !yes ? c_ltred : c_black, " No ");
  w.refresh();
  long ch = (first && deliberate) ? deliberate_key() : getch();
  first = false;
  if (ch == ERR) continue;
  if (ch == 'y' || ch == 'Y') return true;
  if (ch == '\n' || ch == '\r') return yes;
  if (ch == KEY_LEFT || ch == KEY_RIGHT || ch == '\t' || ch == KEY_UP || ch == KEY_DOWN) {
   yes = !yes;
   continue;
  }
  return false;               // n, Esc, anything else
 }
}

// Snakeskin: name a new world before play starts.  Type a name, or skip; the
// highlight sits on "Skip" until there is a name.  `error`: why the last one
// wouldn't do.
bool world_name_popup(std::string &name, const std::string &error)
{
 const int WIDTH = 46, MAX_NAME = 24;
 if (SCRIPT_MODE) script_note("[world name] " + name + (error.empty() ? "" : " - " + error));
 Window w((TERM_COLS - WIDTH) / 2, (TERM_ROWS - 8) / 2, WIDTH, 8);
 bool use = !name.empty(), first = true;
 while (true) {
  w.clear();
  w.outline();
  w.putstr_raw(2, 1, c_white, c_black, "Name this world");
  w.putstr_raw(2, 3, c_yellow, c_black, name);
  w.putch(2 + name.size(), 3, c_ltgray, c_blue, '_');
  if (!error.empty()) w.putstr_raw(2, 4, c_ltred, c_black, error);
  w.putstr_raw(2, 6, use ? c_black : c_ltgray, use ? c_ltgreen : c_black, " Use this name ");
  w.putstr_raw(20, 6, !use ? c_black : c_ltgray, !use ? c_yellow : c_black,
               " Skip (random name) ");
  w.refresh();
  long ch = first ? deliberate_key() : getch();
  first = false;
  if (ch == ERR) continue;
  if (ch == KEY_ESC) return false;
  if (ch == '\n' || ch == '\r') return use && !name.empty();
  if (ch == KEY_LEFT || ch == KEY_RIGHT || ch == '\t' || ch == KEY_UP || ch == KEY_DOWN) {
   use = !use && !name.empty();
  } else if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
   if (!name.empty()) name.erase(name.size() - 1);
   use = !name.empty();
  } else if (((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == ' ' || ch == '-' || ch == '\'') &&
             name.size() < MAX_NAME && !(ch == ' ' && name.empty())) {
   name += (char)ch;              // only what a folder name can hold
   use = true;
  }
 }
}

bool query_yn(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char buff[8192];
 vsprintf(buff, mes, ap);
 va_end(ap);
 return yn_select(buff, true);
 std::string tmp = buff;
 int width = 0;
 int height = 2;
 size_t pos = tmp.find('\n');
 while (pos != std::string::npos) {
  height++;
  if (pos > width)
   width = pos;
  tmp = tmp.substr(pos + 1);
  pos = tmp.find('\n');
 }
 if (width == 0 || tmp.length() > width)
  width = tmp.length();
 width += 2;
 if (height > 25)
  height = 25;
 Window w(int((TERM_COLS - width) / 2), int((TERM_ROWS - height) / 2), width, height + 1);
 w.outline();
 tmp = buff;
 pos = tmp.find('\n');
 int line_num = 0;
 while (pos != std::string::npos) {
  std::string line = tmp.substr(0, pos);
  line_num++;
  w.putstr(1, line_num, c_ltgray, c_black, line);
  tmp = tmp.substr(pos + 1);
  pos = tmp.find('\n');
 }
 line_num++;
 w.putstr(1, line_num, c_ltgray, c_black, std::string(tmp));
 
 w.refresh();
 long ch = deliberate_key();
 return (ch == 'y' || ch == 'Y');
}

int menu_vec(const char *mes, std::vector<std::string> options)
{
 if (options.size() == 0) {
  debugmsg("0-length menu (\"%s\")", mes);
  return -1;
 }
 // Snakeskin: a title of several lines ("\n"), the first in white
 std::vector<std::string> title;
 std::string all = mes;
 size_t a = 0;
 while (true) {
  size_t b = all.find('\n', a);
  title.push_back(all.substr(a, b == std::string::npos ? std::string::npos : b - a));
  if (b == std::string::npos) break;
  a = b + 1;
 }
 int th = title.size();
 int height = 2 + th + options.size(), width = 0;
 for (int i = 0; i < th; i++) width = std::max(width, (int)title[i].length() + 2);
 for (int i = 0; i < options.size(); i++) {
  if (options[i].length() + 6 > width)
   width = options[i].length() + 6;
 }
 Window w(10, 6, width, height);
 w.outline();
// putstr_raw goes through printf: a "%" must be "%%"
 auto esc = [](const std::string &s) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) o += (s[i] == '%') ? std::string("%%") : std::string(1, s[i]);
  return o;
 };
 for (int i = 0; i < th; i++) {
  w.putstr_raw(1, 1 + i, i == 0 ? c_white : c_ltgray, c_black, esc(title[i]));
 }
 
 int sel = 0;              // Snakeskin: up/down and Enter as well as the letters
 while (true) {
  for (int i = 0; i < options.size(); i++) {
   std::string line = std::string(1, char('a' + i)) + ": " + options[i];
   line.resize(std::max(0, width - 2), ' ');
   w.putstr_raw(1, i + 1 + th, i == sel ? c_black : c_white, i == sel ? c_ltgray : c_black, esc(line));
  }
  w.refresh();
  long ch = getch();
  if (ch == KEY_UP) { sel = (sel + options.size() - 1) % options.size(); continue; }
  if (ch == KEY_DOWN) { sel = (sel + 1) % options.size(); continue; }
  if (ch == '\n' || ch == '\r') return sel;
  if (ch >= 'a' && ch < 'a' + (long)options.size()) return (ch - 'a');
 }
}

int menu(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char* tmp;
 std::vector<std::string> options;
 bool done = false;
 while (!done) {
  tmp = va_arg(ap, char*);
  if (tmp != NULL) {
   std::string strtmp = tmp;
   options.push_back(strtmp);
  } else
   done = true;
 }
 return (menu_vec(mes, options));
}

void popup(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char buff[8192];
 vsprintf(buff, mes, ap);
 va_end(ap);
 std::string tmp = buff;
 if (SCRIPT_MODE) script_note("[popup] " + tmp);
 draw_popup(tmp);
 long ch;
 do
  ch = getch();
 while(ch != ' ' && ch != '\n' && ch != KEY_ESC);
}

void popup_nowait(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char buff[8192];
 vsprintf(buff, mes, ap);
 va_end(ap);
 std::string tmp = buff;
 if (SCRIPT_MODE) script_note("[popup_nowait] " + tmp);
 draw_popup(tmp);
}

void popup_fullscreen(const char *mes, ...)
{
 va_list ap;
 va_start(ap, mes);
 char buff[8192];
 vsprintf(buff, mes, ap);
 va_end(ap);
 std::string tmp = buff;
 int width = 80;
 int height = 24;
 Window w(0, 0, width, height);
 tmp = buff;
 int pos = tmp.find('\n');
 int line_num = 0;
 while (pos != std::string::npos) {
  std::string line = tmp.substr(0, pos);
  line_num++;
  w.putstr(1, line_num, c_ltgray, c_black, line.c_str());
  tmp = tmp.substr(pos + 1);
  pos = tmp.find('\n');
 }
 line_num++;
 w.putstr(1, line_num, c_ltgray, c_black, tmp.c_str());
 
 w.refresh();
 long ch;
 do
  ch = getch();
 while(ch != ' ' && ch != '\n' && ch != KEY_ESC);
}

void popup_scrollable(const char *mes, ...)
{
  va_list ap;
  va_start(ap, mes);
  char buff[65536];
  vsprintf(buff, mes, ap);
  va_end(ap);
  std::string tmp = buff;
  int width = 80;
  int height = 24;
  Window w(0, 0, width, height);
  cuss::interface i_popup;
  i_popup.add_element(cuss::ELE_TEXTBOX, "text", 0, 0, 80, 24, false);
  i_popup.set_data("text", tmp);
  i_popup.set_data("text", c_ltgray);
/*
  int pos = tmp.find('\n');
  int line_num = 0;
  while (pos != std::string::npos) {
    std::string line = tmp.substr(0, pos);
    line_num++;
    w.putstr(1, line_num, c_ltgray, c_black, line.c_str());
    tmp = tmp.substr(pos + 1);
    pos = tmp.find('\n');
  }
  line_num++;
  w.putstr(1, line_num, c_ltgray, c_black, tmp.c_str());
*/
  
  long ch;
  do {
    i_popup.draw(&w);
    ch = getch();
    if (ch == 'k' || ch == 'K' || ch == KEY_UP) {
      i_popup.add_data("text", -1);
    } else if (ch == 'j' || ch == 'J' || ch == KEY_DOWN) {
      i_popup.add_data("text", 1);
    } else if (ch == ' ') {
      i_popup.add_data("text", 10);
    } else if (ch == 'b' || ch == 'B') {
      i_popup.add_data("text", -10);
    }
  } while (ch != '\n' && ch != KEY_ESC);
}

bool parse_color_tags(std::string text, std::vector<std::string> &segments,
                      std::vector<long> &color_pairs, nc_color fg, nc_color bg)
{
 size_t tag;
 nc_color cur_fg = fg, cur_bg = bg;

 while ( (tag = text.find("<c=")) != std::string::npos ) {
// Everything before the tag is a segment, with the current colors
  segments.push_back( text.substr(0, tag) );
  color_pairs.push_back( get_color_pair(cur_fg, cur_bg) );
// Strip off everything up to and including "<c="
  text = text.substr(tag + 3);
// Find the end of the tag
  size_t tagend = text.find(">");
  if (tagend == std::string::npos) {
   debugmsg("Unterminated color tag! %d:%s:",
            int(tag), text.c_str());
   return false;
  }
  std::string tag = text.substr(0, tagend);
// Strip out the tag
  text = text.substr(tagend + 1);

  if (tag == "reset" || tag == "/") { // Reset the colors
   cur_fg = fg;
   cur_bg = bg;
  } else { // We're looking for the color!
   size_t comma = tag.find(",");
   if (comma == std::string::npos) { // No comma - just setting fg
    cur_fg = color_string(tag);
    if (cur_fg == c_null) {
     debugmsg("Malformed color tag: %s", tag.c_str());
     return false;
    }
   } else {
    nc_color new_fg = color_string( tag.substr(0, comma) ),
             new_bg = color_string( tag.substr(comma + 1) );
    if (new_fg == c_null && new_bg == c_null) {
     debugmsg("Malformed color tag: %s", tag.c_str());
     return false;
    }
    if (new_fg != c_null)
     cur_fg = new_fg;
    if (new_bg != c_null)
     cur_bg = new_bg;
   } // if comma was found
  } // color needed to be found
 } // while (tag != std::string::npos)
// There's a little string left over; push it into our vectors!
 segments.push_back(text);
 color_pairs.push_back( get_color_pair(cur_fg, cur_bg) );

 if (segments.size() != color_pairs.size()) {
  debugmsg("Segments.size() = %d, color_pairs.size() = %d",
           segments.size(), color_pairs.size());
  return false;
 }

 return true;
}

std::string strip_tags(std::string text)
{
  size_t tag;
  std::string ret;
  while ( (tag = text.find("<c=")) != std::string::npos ) {
    ret += text.substr(0, tag);
// Strip off everything up to and including "<c="
    text = text.substr(tag + 3);
// Find the end of the tag
    size_t tagend = text.find(">");
    if (tagend == std::string::npos) {
// Couldn't find the end of the tag, so just return
      ret += text;
      return ret;
    }
    text = text.substr(tagend + 1);
  }
  ret += text;
  return ret;
}

void Row_picker::add(int x, int y, int w, long key, const std::string &text)
{
  Row r = { x, y, w, key, strip_colour_tags(text) };
  rows.push_back(r);
}

void Row_picker::draw(Window &win)
{
  if (rows.empty()) return;
  if (sel >= (int)rows.size()) sel = rows.size() - 1;
  if (sel < 0) sel = 0;
  Row &r = rows[sel];
  std::string t = r.text;
  t.resize(std::max(0, r.w), ' ');
  win.putstr_raw(r.x, r.y, c_black, c_ltgray, t);
}

long Row_picker::key(long ch)
{
  if (rows.empty()) return ch;
  if (ch == KEY_UP || ch == KEY_DOWN) {
    int n = rows.size();
    sel = (sel + (ch == KEY_UP ? n - 1 : 1)) % n;
    return 0;
  }
  if (ch == KEY_LEFT || ch == KEY_RIGHT) {     // the nearest row in the next column over
    Row &cur = rows[sel];
    int best = -1, bd = 1 << 30;
    for (int i = 0; i < rows.size(); i++) {
      int dx = rows[i].x - cur.x;
      if (ch == KEY_LEFT ? dx >= 0 : dx <= 0) continue;
      int d = abs(dx) * 4 + abs(rows[i].y - cur.y) * 100;
      if (d < bd) { bd = d; best = i; }
    }
    if (best >= 0) sel = best;
    return 0;
  }
  if (ch == '\n' || ch == '\r') return rows[sel].key;
  return ch;
}
