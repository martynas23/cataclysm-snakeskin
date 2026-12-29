#ifndef __CATACURSE_PLAT__
#define __CATACURSE_PLAT__
// Snakeskin: what the shared curses code (catacurse_common.cpp) needs from a
// backend - catacurse.cpp (Windows GDI) or catacurse_sdl.cpp (SDL2).  Only
// the catacurse files include this.
#include "catacurse.h"
#include <string>
#include <vector>

// Shared state (catacurse_common.cpp)
extern WINDOW *mainwin;
extern int lastchar;            // the last key pressed; ERR when none
extern int inputdelay;          // getch: < 0 blocks, 0 polls, > 0 waits that many ms
extern int fontwidth, fontheight, halfwidth, halfheight;
extern int WindowWidth, WindowHeight;   // the back buffer, in pixels
extern unsigned int *dcbits;    // the back buffer, 0x00RRGGBB, row by row
extern unsigned int PAL[16];    // the 16 terminal colours as 0xRRGGBB
extern int TERM_COLS, TERM_ROWS;
// Snakeskin: the mouse (back-buffer pixels; -1 off screen).  Backends set
// them, and lastchar to KEY_MOUSE_MOVE / KEY_MOUSE_CLICK, when mouse_on.
extern int mouse_x, mouse_y;
extern bool mouse_on;
extern bool mouse_held;         // the left button is down
extern bool held_blocked;       // unhold_keys: drop auto-repeats until a fresh press

// The backend
// Make the window (unless it's a hidden scripted run) and the font, and
// return a w x h 32-bit back buffer (0x00RRGGBB) for everything to draw into.
unsigned int *plat_init(int w, int h, int font_w, int font_h, const std::string &typeface);
void plat_shutdown();
void plat_pump();                   // handle waiting window events; keys set lastchar
void plat_wait(int ms);             // block until an event or ms pass
unsigned long plat_ticks();         // milliseconds
void plat_sleep(int ms);
void plat_present();                // show the back buffer in the window, scaled
void plat_sync();                   // finish pending text drawing before touching pixels
// Text in the terminal font at pixel (x, y), n characters, colour 0xRRGGBB;
// cell_w > 0 puts each character in a cell that wide, 0 uses the font's own
// advance (map labels)
void plat_text(int x, int y, const char *s, int n, unsigned int rgb, int cell_w);
bool plat_load_png(const char *path, std::vector<unsigned int> &px, int &w, int &h);  // 0xAARRGGBB
bool plat_save_png(const char *path, const unsigned int *px, int w, int h);
void plat_mkdir(const char *path);
void plat_flush_keys();
void plat_message(const char *text);   // an error the player should see

#endif
