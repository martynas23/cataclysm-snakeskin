// Snakeskin: the SDL2 backend for the curses emulation (Linux; on Windows
// only when built with SNAKESKIN_SDL).  A resizable window showing the back
// buffer scaled to fit, the keyboard, the terminal font read straight from
// data/termfont (a Windows .fon bitmap font: the same pixels as the Windows
// build, no FreeType), and PNGs through SDL_image.  Scripted runs (--keys)
// open no window at all, so they run headless.
//
// In the browser (Emscripten, Makefile.emscripten) the window is a fixed
// 960x640 canvas that the page scales, waits and sleeps hand control back to
// the browser through Asyncify, and nothing is written beside the game but
// the save folder (web/shell.html keeps it in IndexedDB).
#include "catacurse_plat.h"
#ifdef SNAKESKIN_SDL
#define SDL_MAIN_HANDLED          // main() stays in main.cpp
#include <SDL.h>
#include <SDL_image.h>
#include <vector>
#include <string>
#include <fstream>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace {
SDL_Window *sdl_window = NULL;
SDL_Renderer *sdl_renderer = NULL;
SDL_Texture *sdl_texture = NULL;
bool sdl_video = false;               // a window (not a hidden scripted run)
std::vector<unsigned int> back;       // the back buffer
int buf_w = 0, buf_h = 0;
int saved_w = 0, saved_h = 0;         // the window's last size not maximised

// ---- The terminal font: a Windows .fon file (an NE executable holding FNT
// bitmap fonts).  We take the size closest to the cell height.
struct Glyph
{
    int w;
    std::vector<unsigned char> rows;   // 1 per pixel, w x font_h
};
Glyph glyphs[256];
int font_h = 0;
int font_first = 0, font_last = -1, font_default = '?';

unsigned int rd16(const std::vector<unsigned char> &d, size_t o)
{
    return (o + 1 < d.size()) ? (d[o] | (d[o + 1] << 8)) : 0;
}
unsigned int rd32(const std::vector<unsigned char> &d, size_t o)
{
    return (o + 3 < d.size()) ? (rd16(d, o) | (rd16(d, o + 2) << 16)) : 0;
}

// One FNT resource (versions 2 and 3) into `glyphs`
bool load_fnt(const std::vector<unsigned char> &d, size_t base, size_t len)
{
    if (base + 118 > d.size()) return false;
    std::vector<unsigned char> f(d.begin() + base, d.begin() + std::min(d.size(), base + len));
    unsigned int version = rd16(f, 0);
    if (version != 0x200 && version != 0x300) return false;
    int pix_h = rd16(f, 88);
    int first = f[95], last = f[96], deflt = f[97];
    size_t table = (version == 0x300) ? 148 : 118;
    int entry = (version == 0x300) ? 6 : 4;
    font_h = pix_h;
    font_first = first;
    font_last = last;
    font_default = first + deflt;
    for (int c = first; c <= last; c++) {
        size_t e = table + (size_t)(c - first) * entry;
        int w = rd16(f, e);
        size_t off = (version == 0x300) ? rd32(f, e + 2) : rd16(f, e + 2);
        Glyph &g = glyphs[c & 255];
        g.w = w;
        g.rows.assign((size_t)w * pix_h, 0);
// Columns of 8 pixels, each column's bytes top to bottom
        int cols = (w + 7) / 8;
        for (int col = 0; col < cols; col++) {
            for (int y = 0; y < pix_h; y++) {
                size_t at = off + (size_t)col * pix_h + y;
                unsigned char byte = at < f.size() ? f[at] : 0;
                for (int b = 0; b < 8; b++) {
                    int x = col * 8 + b;
                    if (x < w && (byte & (0x80 >> b))) g.rows[(size_t)y * w + x] = 1;
                }
            }
        }
    }
    return true;
}

bool load_fon(const char *path, int want_h)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::vector<unsigned char> d((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
    if (d.size() < 0x40 || d[0] != 'M' || d[1] != 'Z') return false;
    size_t ne = rd32(d, 0x3C);
    if (ne + 0x40 > d.size() || d[ne] != 'N' || d[ne + 1] != 'E') return false;
    size_t rsrc = ne + rd16(d, ne + 0x24);
    unsigned int shift = rd16(d, rsrc);
    size_t p = rsrc + 2;
// Every font resource; keep the one closest to the height we want
    size_t best_off = 0, best_len = 0;
    int best_diff = 1 << 30;
    while (p + 8 <= d.size()) {
        unsigned int type = rd16(d, p);
        if (type == 0) break;
        unsigned int count = rd16(d, p + 2);
        p += 8;
        for (unsigned int i = 0; i < count && p + 12 <= d.size(); i++, p += 12) {
            if (type != 0x8008) continue;          // RT_FONT
            size_t off = (size_t)rd16(d, p) << shift, len = (size_t)rd16(d, p + 2) << shift;
            if (off + 118 > d.size()) continue;
            int h = rd16(d, off + 88);
            int diff = std::abs(h - want_h);
            if (diff < best_diff) { best_diff = diff; best_off = off; best_len = len; }
        }
    }
    if (!best_len) return false;
    return load_fnt(d, best_off, best_len);
}

void blend_px(unsigned int *dst, unsigned int rgb)
{
    *dst = rgb;
}

// ---- The window
void save_window_cfg()
{
#ifdef __EMSCRIPTEN__
    return;                            // the page sizes the canvas
#endif
    if (!sdl_window || SCRIPT_MODE) return;
    bool maxed = (SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_MAXIMIZED) != 0;
    int w = saved_w, h = saved_h;
    if (!maxed) SDL_GetWindowSize(sdl_window, &w, &h);
    if (w < 320 || h < 200) return;
    std::ofstream cfg("window.cfg");
    cfg << w << " " << h << " " << (maxed ? 1 : 0) << "\n";
}

int keypad_digit(SDL_Keycode k)
{
    switch (k) {
        case SDLK_KP_1: return '1'; case SDLK_KP_2: return '2'; case SDLK_KP_3: return '3';
        case SDLK_KP_4: return '4'; case SDLK_KP_5: return '5'; case SDLK_KP_6: return '6';
        case SDLK_KP_7: return '7'; case SDLK_KP_8: return '8'; case SDLK_KP_9: return '9';
        case SDLK_KP_0: return '0';
    }
    return 0;
}
}  // namespace

unsigned int *plat_init(int w, int h, int font_w, int font_h_want, const std::string &typeface)
{
    buf_w = w;
    buf_h = h;
    back.assign((size_t)w * h, 0);
    SDL_SetMainReady();
    if (!load_fon("data/termfont", font_h_want)) {
        fprintf(stderr, "Snakeskin: couldn't read the font data/termfont\n");
    }
    if (SDL_Init(0) != 0) {
        fprintf(stderr, "Snakeskin: SDL_Init failed: %s\n", SDL_GetError());
    }
    IMG_Init(IMG_INIT_PNG);
    if (SCRIPT_MODE && !SCRIPT_SHOW) {
        return back.data();                // headless: no window at all
    }
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "Snakeskin: no video: %s\n", SDL_GetError());
        return back.data();
    }
#ifdef __EMSCRIPTEN__
// The canvas is the back buffer, 1:1; the page scales it with CSS and SDL
// maps the mouse back through that scale
    int cw = w, ch = h, maxed = 0;
    Uint32 win_flags = 0;
#else
// The last size and whether it was maximised (window.cfg), else 1:1
    int cw = w, ch = h, maxed = 0;
    Uint32 win_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    {
        std::ifstream cfg("window.cfg");
        int a = 0, b = 0, m = 0;
        if (cfg >> a >> b >> m && a >= 320 && b >= 200) { cw = a; ch = b; maxed = m; }
    }
    SDL_DisplayMode dm;
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0) {
        cw = std::min(cw, dm.w);
        ch = std::min(ch, dm.h - 60);
    }
#endif
    saved_w = cw;
    saved_h = ch;
    sdl_window = SDL_CreateWindow("Snakeskin", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  cw, ch, win_flags);
    if (!sdl_window) {
        fprintf(stderr, "Snakeskin: couldn't open a window: %s\n", SDL_GetError());
        return back.data();
    }
    SDL_SetWindowMinimumSize(sdl_window, w / 2, h / 2);
    sdl_renderer = SDL_CreateRenderer(sdl_window, -1, SDL_RENDERER_ACCELERATED);
    if (!sdl_renderer) sdl_renderer = SDL_CreateRenderer(sdl_window, -1, SDL_RENDERER_SOFTWARE);
    if (sdl_renderer) {
        sdl_texture = SDL_CreateTexture(sdl_renderer, SDL_PIXELFORMAT_RGB888,
                                        SDL_TEXTUREACCESS_STREAMING, w, h);
    }
    if (maxed) SDL_MaximizeWindow(sdl_window);
    SDL_StartTextInput();
    sdl_video = (sdl_renderer && sdl_texture);
    return back.data();
}

void plat_shutdown()
{
    save_window_cfg();
    if (sdl_texture) SDL_DestroyTexture(sdl_texture);
    if (sdl_renderer) SDL_DestroyRenderer(sdl_renderer);
    if (sdl_window) SDL_DestroyWindow(sdl_window);
    sdl_texture = NULL;
    sdl_renderer = NULL;
    sdl_window = NULL;
    IMG_Quit();
    SDL_Quit();
}

// The back buffer into the window: scaled to fit, aspect kept, black bars;
// whole-number scales crisp, others smoothed
void plat_present()
{
    if (!sdl_video) return;
    SDL_UpdateTexture(sdl_texture, NULL, back.data(), buf_w * 4);
    int ow = 0, oh = 0;
    SDL_GetRendererOutputSize(sdl_renderer, &ow, &oh);
    if (ow <= 0 || oh <= 0) return;
    double s = std::min((double)ow / buf_w, (double)oh / buf_h);
    SDL_Rect r;
    r.w = (int)(buf_w * s + 0.5);
    r.h = (int)(buf_h * s + 0.5);
    r.x = (ow - r.w) / 2;
    r.y = (oh - r.h) / 2;
    bool whole = std::fabs(s - std::floor(s + 0.5)) < 0.001;
    SDL_SetTextureScaleMode(sdl_texture, whole ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
    SDL_SetRenderDrawColor(sdl_renderer, 0, 0, 0, 255);
    SDL_RenderClear(sdl_renderer);
    SDL_RenderCopy(sdl_renderer, sdl_texture, NULL, &r);
    SDL_RenderPresent(sdl_renderer);
}

void plat_sync()
{
}

// Window events and keys.  Printable keys come as text (so the keyboard
// layout and Shift work); Enter, Esc, Tab, Backspace, the arrows and the
// keypad without Num Lock come as key presses.
void plat_pump()
{
    if (SDL_WasInit(SDL_INIT_VIDEO) == 0) return;   // headless scripted run
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
#ifdef __EMSCRIPTEN__
                break;                 // the page is going away; nothing to close
#else
                save_window_cfg();
                exit(0);
#endif
            case SDL_WINDOWEVENT:
                if (ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                    ev.window.event == SDL_WINDOWEVENT_RESIZED) {
                    if (!(SDL_GetWindowFlags(sdl_window) & SDL_WINDOW_MAXIMIZED)) {
                        SDL_GetWindowSize(sdl_window, &saved_w, &saved_h);
                    }
                    save_window_cfg();
                    plat_present();
                } else if (ev.window.event == SDL_WINDOWEVENT_EXPOSED ||
                           ev.window.event == SDL_WINDOWEVENT_MAXIMIZED ||
                           ev.window.event == SDL_WINDOWEVENT_RESTORED) {
                    save_window_cfg();
                    plat_present();
                }
                break;
            case SDL_MOUSEMOTION:          // Snakeskin: the mouse, when a screen wants it
            case SDL_MOUSEBUTTONDOWN: {
                mouse_held = ev.type == SDL_MOUSEMOTION ? (ev.motion.state & SDL_BUTTON_LMASK) != 0 :
                                                          ev.button.button == SDL_BUTTON_LEFT;
                if (!mouse_on || !sdl_window) break;
                if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button != SDL_BUTTON_LEFT) break;
                int wx = ev.type == SDL_MOUSEMOTION ? ev.motion.x : ev.button.x;
                int wy = ev.type == SDL_MOUSEMOTION ? ev.motion.y : ev.button.y;
                int ww = 0, wh = 0, ow = 0, oh = 0;
                SDL_GetWindowSize(sdl_window, &ww, &wh);
                SDL_GetRendererOutputSize(sdl_renderer, &ow, &oh);
                if (ww <= 0 || wh <= 0 || ow <= 0 || oh <= 0) break;
                double px = (double)wx * ow / ww, py = (double)wy * oh / wh;   // HiDPI
                double sc = std::min((double)ow / buf_w, (double)oh / buf_h);
                int rw = (int)(buf_w * sc + 0.5), rh = (int)(buf_h * sc + 0.5);
                int rx = (ow - rw) / 2, ry = (oh - rh) / 2;
                mouse_x = (int)((px - rx) / sc);
                mouse_y = (int)((py - ry) / sc);
                lastchar = ev.type == SDL_MOUSEBUTTONDOWN ? KEY_MOUSE_CLICK : KEY_MOUSE_MOVE;
            } break;
            case SDL_MOUSEBUTTONUP:
                if (ev.button.button == SDL_BUTTON_LEFT) mouse_held = false;
                break;
            case SDL_MOUSEWHEEL:
                if (mouse_on && ev.wheel.y != 0) {
                    lastchar = ev.wheel.y > 0 ? KEY_MOUSE_WHEEL_UP : KEY_MOUSE_WHEEL_DOWN;
                }
                break;
            case SDL_TEXTINPUT: {
                if (held_blocked) break;       // the repeat of a key still held (unhold_keys)
                unsigned char c = (unsigned char)ev.text.text[0];
                if (c >= 32 && c < 127) lastchar = c;
            } break;
            case SDL_KEYDOWN: {
                if (held_blocked && ev.key.repeat) break;
                held_blocked = false;
                SDL_Keycode k = ev.key.keysym.sym;
                bool numlock = (ev.key.keysym.mod & KMOD_NUM) != 0;
                if (k == SDLK_RETURN || k == SDLK_KP_ENTER) lastchar = 10;
                else if (k == SDLK_ESCAPE) lastchar = 27;
                else if (k == SDLK_TAB) lastchar = 9;
                else if (k == SDLK_BACKSPACE) lastchar = 127;
                else if (k == SDLK_UP) lastchar = KEY_UP;
                else if (k == SDLK_DOWN) lastchar = KEY_DOWN;
                else if (k == SDLK_LEFT) lastchar = KEY_LEFT;
                else if (k == SDLK_RIGHT) lastchar = KEY_RIGHT;
                else if (!numlock && keypad_digit(k)) lastchar = keypad_digit(k);
                else if ((ev.key.keysym.mod & KMOD_CTRL) && k >= SDLK_a && k <= SDLK_z) {
                    lastchar = k - SDLK_a + 1;            // Ctrl+letter, as a terminal sends it
                }
            } break;
        }
    }
}

void plat_wait(int ms)
{
#ifdef __EMSCRIPTEN__
    emscripten_sleep(ms);              // let the browser deliver the events
    return;
#endif
    if (sdl_video) SDL_WaitEventTimeout(NULL, ms);
    else SDL_Delay(ms);
}

unsigned long plat_ticks()
{
    return SDL_GetTicks();
}

void plat_sleep(int ms)
{
#ifdef __EMSCRIPTEN__
    emscripten_sleep(ms);
    return;
#endif
    SDL_Delay(ms);
}

// The font's glyphs straight into the back buffer
void plat_text(int x, int y, const char *s, int n, unsigned int rgb, int cell_w)
{
    if (font_h <= 0) return;
    int pen = x;
    for (int i = 0; i < n; i++) {
        int c = (unsigned char)s[i];
        if (c < font_first || c > font_last || glyphs[c].w <= 0) c = font_default & 255;
        const Glyph &g = glyphs[c];
        int top = y + (fontheight - font_h) / 2;
        for (int gy = 0; gy < font_h; gy++) {
            int py = top + gy;
            if (py < 0 || py >= buf_h) continue;
            unsigned int *row = &back[(size_t)py * buf_w];
            for (int gx = 0; gx < g.w; gx++) {
                if (!g.rows[(size_t)gy * g.w + gx]) continue;
                int px = pen + gx;
                if (px >= 0 && px < buf_w) blend_px(&row[px], rgb);
            }
        }
        pen += (cell_w > 0) ? cell_w : g.w;
    }
}

bool plat_load_png(const char *path, std::vector<unsigned int> &px, int &w, int &h)
{
    SDL_Surface *s = IMG_Load(path);
    if (!s) return false;
    SDL_Surface *c = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(s);
    if (!c) return false;
    w = c->w;
    h = c->h;
    px.assign((size_t)w * h, 0);
    SDL_LockSurface(c);
    for (int y = 0; y < h; y++) {
        memcpy(&px[(size_t)y * w], (char*)c->pixels + (size_t)y * c->pitch, (size_t)w * 4);
    }
    SDL_UnlockSurface(c);
    SDL_FreeSurface(c);
    return true;
}

bool plat_save_png(const char *path, const unsigned int *px, int w, int h)
{
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom((void*)px, w, h, 32, w * 4,
                                                        SDL_PIXELFORMAT_RGB888);
    if (!s) return false;
    bool ok = IMG_SavePNG(s, path) == 0;
    SDL_FreeSurface(s);
    return ok;
}

void plat_mkdir(const char *path)
{
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0777);
#endif
}

void plat_flush_keys()
{
    if (SDL_WasInit(SDL_INIT_VIDEO) == 0) return;
    SDL_PumpEvents();
    SDL_FlushEvents(SDL_KEYDOWN, SDL_TEXTINPUT);
}

void plat_message(const char *text)
{
    fprintf(stderr, "Snakeskin: %s\n", text);
#ifdef __EMSCRIPTEN__
    return;                            // the console has it; no alert() over the game
#endif
    if (sdl_window) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Snakeskin", text, sdl_window);
}

#endif  // SNAKESKIN_SDL
