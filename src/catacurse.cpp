// Snakeskin: the Windows backend for the curses emulation - a GDI window, the
// 32-bit DIB back buffer, the terminal font (GDI) and PNGs (GDI+).  The shared
// part is catacurse_common.cpp; catacurse_sdl.cpp is the SDL2 backend.
#include "catacurse_plat.h"
#ifdef CATACURSE_WIN32
#include <vector>
#include <map>
#include <cmath>
#include <algorithm>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdlib>
#include <fstream>
//***********************************
//Globals                           *
//***********************************

const WCHAR *szWindowClass = (L"CataCurseWindow");    //Class name :D
HINSTANCE WindowINST;   //the instance of the window
HWND WindowHandle;      //the handle of the window
HDC WindowDC;           //Device Context of the window, used for backbuffer
HDC backbuffer;         //an off-screen DC to prevent flickering, lower cpu
HBITMAP backbit;        //the bitmap that is used in conjunction wth the above
HFONT font;             //Handle to the font created by CreateFont
static ULONG_PTR gdiplus_token = 0;
//***********************************
//Non-curses, Window functions      *
//***********************************

//Registers, creates, and shows the Window!!
bool WinCreate()
{
    int success;
    WNDCLASSEXW WindowClassType;
    int WinBorderHeight;
    int WinBorderWidth;
    int WinTitleSize;
    unsigned int WindowStyle;
    const WCHAR *szTitle=  (L"Snakeskin");
    WinTitleSize = GetSystemMetrics(SM_CYCAPTION);      //These lines ensure
    WinBorderWidth = GetSystemMetrics(SM_CXDLGFRAME) * 2;  //that our window will
    WinBorderHeight = GetSystemMetrics(SM_CYDLGFRAME) * 2; // be a perfect size
    WindowClassType.cbSize = sizeof(WNDCLASSEXW);
    WindowClassType.style = 0;//No point in having a custom style, no mouse, etc
    WindowClassType.lpfnWndProc = ProcessMessages;//the procedure that gets msgs
    WindowClassType.cbClsExtra = 0;
    WindowClassType.cbWndExtra = 0;
    WindowClassType.hInstance = WindowINST;// hInstance
    WindowClassType.hIcon = LoadIcon(WindowINST, MAKEINTRESOURCE(1));   // snakeskin.rc
    WindowClassType.hIconSm = LoadIcon(WindowINST, MAKEINTRESOURCE(1));
    WindowClassType.hCursor = LoadCursor(NULL, IDC_ARROW);//Default Pointer
    WindowClassType.lpszMenuName = NULL;
    WindowClassType.hbrBackground = 0;//Thanks jday! Remove background brush
    WindowClassType.lpszClassName = szWindowClass;
    success = RegisterClassExW(&WindowClassType);
    if ( success== 0){
        return false;
    }
// Snakeskin: a window you can resize or maximise; the screen scales to fit
// (blit_to_window).  The last size is kept in window.cfg.
    WindowStyle = WS_OVERLAPPEDWINDOW;
    int cw = WindowWidth, ch = WindowHeight, maxed = 0;
    {
        std::ifstream cfg("window.cfg");
        int w = 0, h = 0, m = 0;
        if (cfg >> w >> h >> m && w >= 320 && h >= 200) { cw = w; ch = h; maxed = m; }
    }
    RECT work;
    SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
    RECT r = { 0, 0, cw, ch };
    AdjustWindowRectEx(&r, WindowStyle, FALSE, WS_EX_APPWINDOW);
    int ow = std::min((int)(r.right - r.left), (int)(work.right - work.left));
    int oh = std::min((int)(r.bottom - r.top), (int)(work.bottom - work.top));
    int ox = work.left + ((work.right - work.left) - ow) / 2;
    int oy = work.top + ((work.bottom - work.top) - oh) / 2;
    WindowHandle = CreateWindowExW(WS_EX_APPWINDOW, szWindowClass, szTitle,
                                   WindowStyle, ox, oy, ow, oh, 0, 0, WindowINST, NULL);
    if (WindowHandle == 0){
        return false;
    }
    if (!SCRIPT_MODE || SCRIPT_SHOW) ShowWindow(WindowHandle, maxed ? SW_MAXIMIZE : SW_SHOWNORMAL);
    return true;
};

//Unregisters, releases the DC if needed, and destroys the window.
void WinDestroy()
{
    if ((WindowDC != NULL) && (ReleaseDC(WindowHandle, WindowDC) == 0)){
        WindowDC = 0;
    }
    if ((!WindowHandle == 0) && (!(DestroyWindow(WindowHandle)))){
        WindowHandle = 0;
    }
    if (!(UnregisterClassW(szWindowClass, WindowINST))){
        WindowINST = 0;
    }
};

// Snakeskin: the back buffer onto the window, scaled to fit with black bars;
// whole-number scales stay crisp, others are smoothed
void blit_to_window()
{
    if (!WindowHandle || !WindowDC || !backbuffer) return;
    RECT rc;
    GetClientRect(WindowHandle, &rc);
    int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return;
    if (cw == WindowWidth && ch == WindowHeight) {
        BitBlt(WindowDC, 0, 0, WindowWidth, WindowHeight, backbuffer, 0, 0, SRCCOPY);
        return;
    }
    double s = std::min((double)cw / WindowWidth, (double)ch / WindowHeight);
    int dw = (int)(WindowWidth * s + 0.5), dh = (int)(WindowHeight * s + 0.5);
    int dx = (cw - dw) / 2, dy = (ch - dh) / 2;
    if (dx > 0) {
        PatBlt(WindowDC, 0, 0, dx, ch, BLACKNESS);
        PatBlt(WindowDC, dx + dw, 0, cw - dx - dw, ch, BLACKNESS);
    }
    if (dy > 0) {
        PatBlt(WindowDC, 0, 0, cw, dy, BLACKNESS);
        PatBlt(WindowDC, 0, dy + dh, cw, ch - dy - dh, BLACKNESS);
    }
    bool whole = std::fabs(s - std::floor(s + 0.5)) < 0.001;
    SetStretchBltMode(WindowDC, whole ? COLORONCOLOR : HALFTONE);
    if (!whole) SetBrushOrgEx(WindowDC, 0, 0, NULL);
    StretchBlt(WindowDC, dx, dy, dw, dh, backbuffer, 0, 0, WindowWidth, WindowHeight, SRCCOPY);
}

// Snakeskin: remember the window's size for next time
void save_window_size()
{
    if (!WindowHandle || SCRIPT_MODE) return;
    WINDOWPLACEMENT wp;
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(WindowHandle, &wp)) return;
    RECT r = wp.rcNormalPosition, adj = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&adj, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_APPWINDOW);
    int w = (r.right - r.left) - (adj.right - adj.left);
    int h = (r.bottom - r.top) - (adj.bottom - adj.top);
    if (w < 320 || h < 200) return;
    std::ofstream cfg("window.cfg");
    cfg << w << " " << h << " " << (wp.showCmd == SW_SHOWMAXIMIZED ? 1 : 0) << "\n";
}

//This function processes any Windows messages we get. Keyboard, OnClose, etc
LRESULT CALLBACK ProcessMessages(HWND__ *hWnd,unsigned int Msg,
                                 WPARAM wParam, LPARAM lParam)
{
    switch (Msg){
        case WM_CHAR:               //This handles most key presses
            if (held_blocked && (lParam & (1 << 30))) return 0;   // still held (unhold_keys)
            held_blocked = false;
            lastchar=(int)wParam;
            switch (lastchar){
                case 13:            //Reroute ENTER key for compatilbity purposes
                    lastchar=10;
                    break;
                case 8:             //Reroute BACKSPACE key for compatilbity purposes
                    lastchar=127;
                    break;
            };
            break;
        case WM_MOUSEMOVE:          // Snakeskin: the mouse, when a screen wants it
        case WM_LBUTTONDOWN: {
            mouse_held = (wParam & MK_LBUTTON) != 0;
            if (!mouse_on) return DefWindowProcW(hWnd, Msg, wParam, lParam);
            RECT rc;
            GetClientRect(hWnd, &rc);
            int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
            int mx = (short)LOWORD(lParam), my = (short)HIWORD(lParam);
            if (cw > 0 && ch > 0) {
                double s = std::min((double)cw / WindowWidth, (double)ch / WindowHeight);
                int dw = (int)(WindowWidth * s + 0.5), dh = (int)(WindowHeight * s + 0.5);
                int dx = (cw - dw) / 2, dy = (ch - dh) / 2;
                if (cw == WindowWidth && ch == WindowHeight) { s = 1; dx = dy = 0; }
                mouse_x = (int)((mx - dx) / s);
                mouse_y = (int)((my - dy) / s);
                lastchar = (Msg == WM_LBUTTONDOWN) ? KEY_MOUSE_CLICK : KEY_MOUSE_MOVE;
            }
            return 0;
        }
        case WM_LBUTTONUP:
            mouse_held = false;
            return 0;
        case WM_MOUSEWHEEL:
            if (!mouse_on) return DefWindowProcW(hWnd, Msg, wParam, lParam);
            lastchar = (short)HIWORD(wParam) > 0 ? KEY_MOUSE_WHEEL_UP : KEY_MOUSE_WHEEL_DOWN;
            return 0;
        case WM_KEYDOWN:                //Here we handle non-character input
            if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN) {
                if (held_blocked && (lParam & (1 << 30))) return 0;
                held_blocked = false;
            }
            switch (wParam){
                case VK_LEFT:
                    lastchar = KEY_LEFT;
                    break;
                case VK_RIGHT:
                    lastchar = KEY_RIGHT;
                    break;
                case VK_UP:
                    lastchar = KEY_UP;
                    break;
                case VK_DOWN:
                    lastchar = KEY_DOWN;
                    break;
                default:
                    break;
            };
        case WM_ERASEBKGND:
            return 1;               //We don't want to erase our background
        case WM_PAINT:              //Pull from our backbuffer, onto the screen
            blit_to_window();
            ValidateRect(WindowHandle,NULL);
            break;
        case WM_SIZE:               // Snakeskin: rescale to the new size
            InvalidateRect(hWnd, NULL, FALSE);
            if (wParam == SIZE_MAXIMIZED || wParam == SIZE_RESTORED) save_window_size();
            break;
        case WM_EXITSIZEMOVE:
            save_window_size();
            break;
        case WM_GETMINMAXINFO: {    // no smaller than half size
            MINMAXINFO* mm = (MINMAXINFO*)lParam;
            RECT r = { 0, 0, WindowWidth / 2, WindowHeight / 2 };
            AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, WS_EX_APPWINDOW);
            mm->ptMinTrackSize.x = r.right - r.left;
            mm->ptMinTrackSize.y = r.bottom - r.top;
            return 0;
        }
        case WM_DESTROY:
            exit(0);//A messy exit, but easy way to escape game loop
        default://If we didnt process a message, return the default value for it
            return DefWindowProcW(hWnd, Msg, wParam, lParam);
    };
    return 0;
};

//Check for any window messages (keypress, paint, mousemove, etc)
void plat_pump()
{
    MSG msg;
    while (PeekMessage(&msg, 0 , 0, 0, PM_REMOVE)){
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

void plat_wait(int ms)
{
    MsgWaitForMultipleObjects(0, NULL, FALSE, ms, QS_ALLEVENTS);
}

unsigned long plat_ticks()
{
    return GetTickCount();
}

void plat_sleep(int ms)
{
    Sleep(ms);
}

void plat_present()
{
    blit_to_window();
}

void plat_sync()
{
    GdiFlush();
}

void plat_message(const char *text)
{
    MessageBoxA(WindowHandle, text, "Snakeskin", 0);
}

//The window, the DIB back buffer and the font
unsigned int *plat_init(int w, int h, int font_w, int font_h, const std::string &typeface)
{
    BITMAPINFO bmi;
    unsigned int *bits = NULL;
    WinCreate();        //Create the actual window, register it, etc
    plat_pump();        //Let the message queue handle setting up the window
    WindowDC = GetDC(WindowHandle);
    backbuffer = CreateCompatibleDC(WindowDC);
    ZeroMemory(&bmi, sizeof(BITMAPINFO));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount=32;        // Snakeskin: true colour, for tiles
    bmi.bmiHeader.biCompression = BI_RGB;   //store it in uncompressed bytes
    bmi.bmiHeader.biSizeImage = w * h * 4;
    bmi.bmiHeader.biClrUsed=0;
    bmi.bmiHeader.biClrImportant=0;
    backbit = CreateDIBSection(0, &bmi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
    DeleteObject(SelectObject(backbuffer, backbit));//load the buffer into DC

// Snakeskin: by its full path, so it doesn't matter how the game was started
    static char fontpath[MAX_PATH];
    if (!GetFullPathNameA("data\\termfont", MAX_PATH, fontpath, NULL)) strcpy(fontpath, "data\\termfont");
    int nResults = AddFontResourceExA(fontpath,FR_PRIVATE,NULL);
    if (nResults>0){
        font = CreateFont(font_h, font_w, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          ANSI_CHARSET, OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                          PROOF_QUALITY, FF_MODERN, typeface.c_str());   //Create our font
    } else {
        plat_message("Failed to load default font, using FixedSys.");
        font = CreateFont(font_h, font_w, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          ANSI_CHARSET, OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                          PROOF_QUALITY, FF_MODERN, "FixedSys");   //Create our font
    }
    SetBkMode(backbuffer, TRANSPARENT);//Transparent font backgrounds
    SelectObject(backbuffer, font);//Load our font into the DC
    return bits;
}

void plat_shutdown()
{
    DeleteObject(font);
    WinDestroy();
    char fontpath[MAX_PATH];
    if (GetFullPathNameA("data\\termfont", MAX_PATH, fontpath, NULL)) {
        RemoveFontResourceExA(fontpath,FR_PRIVATE,NULL);//Unload it
    }
}

// Text: one ExtTextOut, each character in its own cell when cell_w > 0
void plat_text(int x, int y, const char *s, int n, unsigned int rgb, int cell_w)
{
    if (n <= 0) return;
    SetTextColor(backbuffer, RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255));
    if (cell_w > 0) {
        static INT dx[256];
        if (n > 256) n = 256;
        for (int i = 0; i < n; i++) dx[i] = cell_w;
        ExtTextOut(backbuffer, x, y, 0, NULL, s, n, dx);
    } else {
        ExtTextOut(backbuffer, x, y, 0, NULL, s, n, NULL);
    }
}

//Discards any keypresses waiting in the message queue
void plat_flush_keys()
{
    MSG msg;
    while (PeekMessage(&msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {}
}

void plat_mkdir(const char *path)
{
    CreateDirectoryA(path, NULL);
}

static bool gdiplus_up()
{
    if (gdiplus_token) return true;
    Gdiplus::GdiplusStartupInput input;
    return Gdiplus::GdiplusStartup(&gdiplus_token, &input, NULL) == Gdiplus::Ok;
}

// A PNG into 0xAARRGGBB pixels (GDI+)
bool plat_load_png(const char *path, std::vector<unsigned int> &px, int &w, int &h)
{
    if (!gdiplus_up()) return false;
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromFile(wpath);
    if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) {
        delete bmp;
        return false;
    }
    w = bmp->GetWidth();
    h = bmp->GetHeight();
    px.assign(w * h, 0);
    Gdiplus::Rect r(0, 0, w, h);
    Gdiplus::BitmapData data;
    if (bmp->LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB,
                      &data) == Gdiplus::Ok) {
        for (int y = 0; y < h; y++) {
            unsigned int *src = (unsigned int*)((char*)data.Scan0 + y * data.Stride);
            memcpy(&px[y * w], src, w * 4);
        }
        bmp->UnlockBits(&data);
    }
    delete bmp;
    return true;
}

static bool png_encoder(CLSID *clsid)
{
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<char> buf(size);
    Gdiplus::ImageCodecInfo *info = (Gdiplus::ImageCodecInfo*)&buf[0];
    Gdiplus::GetImageEncoders(num, size, info);
    for (UINT i = 0; i < num; i++) {
        if (wcscmp(info[i].MimeType, L"image/png") == 0) {
            *clsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

bool plat_save_png(const char *path, const unsigned int *px, int w, int h)
{
    if (!gdiplus_up()) return false;
    CLSID clsid;
    if (!png_encoder(&clsid)) return false;
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppRGB, (BYTE*)px);
    return bmp.Save(wpath, &clsid, NULL) == Gdiplus::Ok;
}

#endif  // CATACURSE_WIN32
