#if (defined __MINGW32__ || defined _WIN32 || defined WINDOWS)
#include "catacurse.h"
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

WINDOW *mainwin;
const WCHAR *szWindowClass = (L"CataCurseWindow");    //Class name :D
HINSTANCE WindowINST;   //the instance of the window
HWND WindowHandle;      //the handle of the window
HDC WindowDC;           //Device Context of the window, used for backbuffer
int WindowX;            //X pos of the actual window, not the curses window
int WindowY;            //Y pos of the actual window, not the curses window
int WindowWidth;        //Width of the actual window, not the curses window
int WindowHeight;       //Height of the actual window, not the curses window
int lastchar;          //the last character that was pressed, resets in getch
int inputdelay;         //How long getch will wait for a character to be typed
//WINDOW *_windows;  //Probably need to change this to dynamic at some point
//int WindowCount;        //The number of curses windows currently in use
HDC backbuffer;         //an off-screen DC to prevent flickering, lower cpu
HBITMAP backbit;        //the bitmap that is used in conjunction wth the above
int fontwidth;          //the width of the font, background is always this size
int fontheight;         //the height of the font, background is always this size
int halfwidth;          //half of the font width, used for centering lines
int halfheight;          //half of the font height, used for centering lines
HFONT font;             //Handle to the font created by CreateFont
RGBQUAD *windowsPalette;  //The coor palette, 16 colors emulates a terminal
pairs *colorpairs;   //storage for pair'ed colored, should be dynamic, meh
unsigned int *dcbits;   //the bits of the screen image (32-bit), for direct access
int TERM_COLS = 80, TERM_ROWS = 25;  // Snakeskin: terminal size (FONTDATA)

int SCRIPT_MODE = 0, SCRIPT_SHOW = 0;
std::string SCRIPT_OUT = "testout";
void (*SCRIPT_END_HOOK)() = NULL;
void (*SCRIPT_CMD_HOOK)(const std::string &cmd, const std::string &arg) = NULL;
static int script_getch();
static char screen_text[100][250];   // the text grid as last drawn
char szDirectory[MAX_PATH] = "";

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
    WindowClassType.hIcon = LoadIcon(WindowINST, IDI_APPLICATION);//Default Icon
    WindowClassType.hIconSm = LoadIcon(WindowINST, IDI_APPLICATION);//Default Icon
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
        case WM_KEYDOWN:                //Here we handle non-character input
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

// Snakeskin: the back buffer is 32-bit (0x00RRGGBB) so tiles can be drawn
// into it; these take a palette index and write its colour.
inline unsigned int PaletteRGB(unsigned char color)
{
    RGBQUAD q = windowsPalette[color & 15];
    return (q.rgbRed << 16) | (q.rgbGreen << 8) | q.rgbBlue;
}
inline void FillPix(int x, int y, int w, int h, unsigned int rgb)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > WindowWidth) w = WindowWidth - x;
    if (y + h > WindowHeight) h = WindowHeight - y;
    for (int j = y; j < y + h; j++) {
        unsigned int *row = &dcbits[x + j * WindowWidth];
        for (int i = 0; i < w; i++) row[i] = rgb;
    }
}
inline void VertLineDIB(int x, int y, int y2,int thickness, unsigned char color)
{
    FillPix(x, y, thickness, y2 - y, PaletteRGB(color));
};
inline void HorzLineDIB(int x, int y, int x2,int thickness, unsigned char color)
{
    FillPix(x, y, x2 - x, thickness, PaletteRGB(color));
};
inline void FillRectDIB(int x, int y, int width, int height, unsigned char color)
{
    FillPix(x, y, width, height, PaletteRGB(color));
};

// Snakeskin: text goes out in runs - consecutive characters of one colour in
// a single ExtTextOut (cells spaced exactly), and spaces aren't drawn at all.
// Drawing a character at a time made the HUD alone cost ~5 ms a frame.
static char run_text[256];
static INT run_dx[256];
static int run_len = 0, run_x = 0, run_y = 0, run_fg = -1;

static void flush_text_run()
{
    if (run_len <= 0) return;
    int color = RGB(windowsPalette[run_fg].rgbRed, windowsPalette[run_fg].rgbGreen,
                    windowsPalette[run_fg].rgbBlue);
    SetTextColor(backbuffer, color);
    ExtTextOut(backbuffer, run_x, run_y, 0, NULL, run_text, run_len, run_dx);
    run_len = 0;
}

void DrawWindow(WINDOW *win)
{
    int i,j,drawx,drawy;
    char tmp;
    for (j=0; j<win->height; j++){
        if (win->line[j].touched) {
            for (i=0; i<win->width; i++){
                win->line[j].touched=false;
                drawx=((win->x+i)*fontwidth);
                drawy=((win->y+j)*fontheight);//-j;
                if (((drawx+fontwidth)<=WindowWidth) && ((drawy+fontheight)<=WindowHeight)){
                tmp = win->line[j].chars[i];
                if (win->y + j < 100 && win->x + i < 250)
                    screen_text[win->y + j][win->x + i] = tmp;
                int FG = win->line[j].FG[i];
                int BG = win->line[j].BG[i];
                FillRectDIB(drawx,drawy,fontwidth,fontheight,BG);

                if ( tmp > 0 && tmp != ' '){
                    if (run_len > 0 && (FG != run_fg || run_len >= 250)) flush_text_run();
                    if (run_len == 0) { run_x = drawx; run_y = drawy; run_fg = FG; }
                    run_text[run_len] = tmp;
                    run_dx[run_len] = fontwidth;
                    run_len++;
                } else if ( tmp >= 0 ) {
                    flush_text_run();             // a space (or empty cell): background only
                } else if (  tmp < 0 ) {
                    flush_text_run();
                    switch (tmp) {
                    case -60://box bottom/top side (horizontal line)
                        HorzLineDIB(drawx,drawy+halfheight,drawx+fontwidth,1,FG);
                        break;
                    case -77://box left/right side (vertical line)
                        VertLineDIB(drawx+halfwidth,drawy,drawy+fontheight,2,FG);
                        break;
                    case -38://box top left
                        HorzLineDIB(drawx+halfwidth,drawy+halfheight,drawx+fontwidth,1,FG);
                        VertLineDIB(drawx+halfwidth,drawy+halfheight,drawy+fontheight,2,FG);
                        break;
                    case -65://box top right
                        HorzLineDIB(drawx,drawy+halfheight,drawx+halfwidth,1,FG);
                        VertLineDIB(drawx+halfwidth,drawy+halfheight,drawy+fontheight,2,FG);
                        break;
                    case -39://box bottom right
                        HorzLineDIB(drawx,drawy+halfheight,drawx+halfwidth,1,FG);
                        VertLineDIB(drawx+halfwidth,drawy,drawy+halfheight+1,2,FG);
                        break;
                    case -64://box bottom left
                        HorzLineDIB(drawx+halfwidth,drawy+halfheight,drawx+fontwidth,1,FG);
                        VertLineDIB(drawx+halfwidth,drawy,drawy+halfheight+1,2,FG);
                        break;
                    case -63://box bottom north T (left, right, up)
                        HorzLineDIB(drawx,drawy+halfheight,drawx+fontwidth,1,FG);
                        VertLineDIB(drawx+halfwidth,drawy,drawy+halfheight,2,FG);
                        break;
                    case -61://box bottom east T (up, right, down)
                        VertLineDIB(drawx+halfwidth,drawy,drawy+fontheight,2,FG);
                        HorzLineDIB(drawx+halfwidth,drawy+halfheight,drawx+fontwidth,1,FG);
                        break;
                    case -62://box bottom south T (left, right, down)
                        HorzLineDIB(drawx,drawy+halfheight,drawx+fontwidth,1,FG);
                        VertLineDIB(drawx+halfwidth,drawy+halfheight,drawy+fontheight,2,FG);
                        break;
                    case -59://box X (left down up right)
                        HorzLineDIB(drawx,drawy+halfheight,drawx+fontwidth,1,FG);
                        VertLineDIB(drawx+halfwidth,drawy,drawy+fontheight,2,FG);
                        break;
                    case -76://box bottom east T (left, down, up)
                        VertLineDIB(drawx+halfwidth,drawy,drawy+fontheight,2,FG);
                        HorzLineDIB(drawx,drawy+halfheight,drawx+halfwidth,1,FG);
                        break;
                    default:
                        // SetTextColor(DC,_windows[w].line[j].chars[i].color.FG);
                        // TextOut(DC,drawx,drawy,&tmp,1);
                        break;
                    }
                    };//switch (tmp)
                }//(tmp < 0)
                else {
                    flush_text_run();             // off the edge
                }
            };//for (i=0;i<_windows[w].width;i++)
            flush_text_run();
        }
    };// for (j=0;j<_windows[w].height;j++)
    win->draw=false;                //We drew the window, mark it as so
};

//Check for any window messages (keypress, paint, mousemove, etc)
void CheckMessages()
{
    MSG msg;
    while (PeekMessage(&msg, 0 , 0, 0, PM_REMOVE)){
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
};

//***********************************
//Psuedo-Curses Functions           *
//***********************************

//Basic Init, create the font, backbuffer, etc
WINDOW *initscr(void)
{
   // _windows = new WINDOW[20];         //initialize all of our variables
    BITMAPINFO bmi;
    lastchar=-1;
    inputdelay=-1;
    std::string typeface;
char * typeface_c = NULL;
std::ifstream fin;
fin.open("data\\FONTDATA");
 if (!fin.is_open()){
     MessageBox(WindowHandle, "Failed to open FONTDATA, loading defaults.",
                NULL, NULL);
     fontheight=16;
     fontwidth=8;
 } else {
     getline(fin, typeface);
     typeface_c= new char [typeface.size()+1];
     strcpy (typeface_c, typeface.c_str());
     fin >> fontwidth;
     fin >> fontheight;
     // Snakeskin: optional terminal size (columns, rows) after the font size
     int cols, rows;
     if (fin >> cols >> rows) {
         TERM_COLS = cols < 80 ? 80 : (cols > 250 ? 250 : cols);
         TERM_ROWS = rows < 25 ? 25 : (rows > 100 ? 100 : rows);
     }
     if ((fontwidth <= 4) || (fontheight <=4)){
         MessageBox(WindowHandle, "Invalid font size specified!",
                    NULL, NULL);
        fontheight=16;
        fontwidth=8;
     }
 }
    halfwidth=fontwidth / 2;
    halfheight=fontheight / 2;
    WindowWidth=TERM_COLS*fontwidth;
    WindowHeight=TERM_ROWS*fontheight;
    WindowX=(GetSystemMetrics(SM_CXSCREEN) / 2)-WindowWidth/2;    //center this
    WindowY=(GetSystemMetrics(SM_CYSCREEN) / 2)-WindowHeight/2;   //sucker
    WinCreate();    //Create the actual window, register it, etc
    CheckMessages();    //Let the message queue handle setting up the window
    WindowDC = GetDC(WindowHandle);
    backbuffer = CreateCompatibleDC(WindowDC);
    ZeroMemory(&bmi, sizeof(BITMAPINFO));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = WindowWidth;
    bmi.bmiHeader.biHeight = -WindowHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount=32;        // Snakeskin: true colour, for tiles
    bmi.bmiHeader.biCompression = BI_RGB;   //store it in uncompressed bytes
    bmi.bmiHeader.biSizeImage = WindowWidth * WindowHeight * 4;
    bmi.bmiHeader.biClrUsed=0;
    bmi.bmiHeader.biClrImportant=0;
    backbit = CreateDIBSection(0, &bmi, DIB_RGB_COLORS, (void**)&dcbits, NULL, 0);
    DeleteObject(SelectObject(backbuffer, backbit));//load the buffer into DC

 int nResults = AddFontResourceExA("data\\termfont",FR_PRIVATE,NULL);
   if (nResults>0){
    font = CreateFont(fontheight, fontwidth, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                      ANSI_CHARSET, OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                      PROOF_QUALITY, FF_MODERN, typeface_c);   //Create our font

  } else {
      MessageBox(WindowHandle, "Failed to load default font, using FixedSys.",
                NULL, NULL);
       font = CreateFont(fontheight, fontwidth, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                      ANSI_CHARSET, OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                      PROOF_QUALITY, FF_MODERN, "FixedSys");   //Create our font
   }
    //FixedSys will be user-changable at some point in time??
    SetBkMode(backbuffer, TRANSPARENT);//Transparent font backgrounds
    SelectObject(backbuffer, font);//Load our font into the DC
//    WindowCount=0;

    delete[] typeface_c;
    mainwin = newwin(TERM_ROWS,TERM_COLS,0,0);
    return mainwin;   //create the 'stdscr' window and return its ref
};

WINDOW *newwin(int nlines, int ncols, int begin_y, int begin_x)
{
    int i,j;
    // curses semantics: 0 lines/cols means "extend to the edge of the screen"
    if (nlines <= 0) nlines = 25 - begin_y;
    if (ncols <= 0) ncols = 80 - begin_x;
    WINDOW *newwindow = new WINDOW;
    //newwindow=&_windows[WindowCount];
    newwindow->x=begin_x;
    newwindow->y=begin_y;
    newwindow->width=ncols;
    newwindow->height=nlines;
    newwindow->inuse=true;
    newwindow->draw=false;
    newwindow->BG=0;
    newwindow->FG=8;
    newwindow->cursorx=0;
    newwindow->cursory=0;
    newwindow->line = new curseline[nlines];

    for (j=0; j<nlines; j++)
    {
        newwindow->line[j].chars= new char[ncols];
        newwindow->line[j].FG= new char[ncols];
        newwindow->line[j].BG= new char[ncols];
        newwindow->line[j].touched=true;//Touch them all !?
        for (i=0; i<ncols; i++)
        {
          newwindow->line[j].chars[i]=0;
          newwindow->line[j].FG[i]=0;
          newwindow->line[j].BG[i]=0;
        }
    }
    //WindowCount++;
    return newwindow;
};


//Deletes the window and marks it as free. Clears it just in case.
int delwin(WINDOW *win)
{
    int j;
    win->inuse=false;
    win->draw=false;
    for (j=0; j<win->height; j++){
        delete[] win->line[j].chars;
        delete[] win->line[j].FG;
        delete[] win->line[j].BG;
        }
    delete[] win->line;
    delete win;
    return 1;
};

inline int newline(WINDOW *win){
    if (win->cursory < win->height - 1){
        win->cursory++;
        win->cursorx=0;
        return 1;
    }
return 0;
};

inline void addedchar(WINDOW *win){
    win->cursorx++;
    win->line[win->cursory].touched=true;
    if (win->cursorx > win->width)
        newline(win);
};


//Borders the window with fancy lines!
int wborder(WINDOW *win, chtype ls, chtype rs, chtype ts, chtype bs, chtype tl, chtype tr, chtype bl, chtype br)
{

    int i, j;
    int oldx=win->cursorx;//methods below move the cursor, save the value!
    int oldy=win->cursory;//methods below move the cursor, save the value!
    if (ls>0)
        for (j=1; j<win->height-1; j++)
            mvwaddch(win, j, 0, 179);
    if (rs>0)
        for (j=1; j<win->height-1; j++)
            mvwaddch(win, j, win->width-1, 179);
    if (ts>0)
        for (i=1; i<win->width-1; i++)
            mvwaddch(win, 0, i, 196);
    if (bs>0)
        for (i=1; i<win->width-1; i++)
            mvwaddch(win, win->height-1, i, 196);
    if (tl>0)
        mvwaddch(win,0, 0, 218);
    if (tr>0)
        mvwaddch(win,0, win->width-1, 191);
    if (bl>0)
        mvwaddch(win,win->height-1, 0, 192);
    if (br>0)
        mvwaddch(win,win->height-1, win->width-1, 217);
    //_windows[w].cursorx=oldx;//methods above move the cursor, put it back
    //_windows[w].cursory=oldy;//methods above move the cursor, put it back
    wmove(win,oldy,oldx);
    return 1;
};

//Refreshes a window, causing it to redraw on top.
int wrefresh(WINDOW *win)
{
    if (win==0) win=mainwin;
    if (win->draw)
        DrawWindow(win);
    return 1;
};

//Refreshes window 0 (stdscr), causing it to redraw on top.
int refresh(void)
{
    return wrefresh(mainwin);
};

//Not terribly sure how this function is suppose to work,
//but jday helped to figure most of it out
int getch(void)
{
 refresh();
 if (SCRIPT_MODE) return script_getch();
 InvalidateRect(WindowHandle,NULL,true);
 lastchar=ERR;//ERR=-1
    if (inputdelay < 0)
    {
        do
        {
            CheckMessages();
            if (lastchar!=ERR) break;
            MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLEVENTS);//low cpu wait!
        }
        while (lastchar==ERR);
    }
    else if (inputdelay > 0)
    {
        unsigned long starttime=GetTickCount();
        unsigned long endtime;
        do
        {
            CheckMessages();        //MsgWaitForMultipleObjects won't work very good here
            endtime=GetTickCount(); //it responds to mouse movement, and WM_PAINT, not good
            if (lastchar!=ERR) break;
            Sleep(2);
        }
        while (endtime<(starttime+inputdelay));
    }
    else
    {
        CheckMessages();
        Sleep(10);      // a polling read: don't spin (blocking reads no longer
    };                  // sleep 25 ms after every key - that was pure input lag)
    return lastchar;
};

//The core printing function, prints characters to the array, and sets colors
inline int printstring(WINDOW *win, char *fmt)
{
 int size = strlen(fmt);
 int j;
 for (j=0; j<size; j++){
  if (!(fmt[j]==10)){//check that this isnt a newline char
   if (win->cursorx <= win->width - 1 && win->cursory <= win->height - 1) {
    win->line[win->cursory].chars[win->cursorx]=fmt[j];
    win->line[win->cursory].FG[win->cursorx]=win->FG;
    win->line[win->cursory].BG[win->cursorx]=win->BG;
    win->line[win->cursory].touched=true;
    addedchar(win);
   } else
   return 0; //if we try and write anything outside the window, abort completely
} else // if the character is a newline, make sure to move down a line
  if (newline(win)==0){
      return 0;
      }
 }
 win->draw=true;
 return 1;
}

//Prints a formatted string to a window at the current cursor, base function
int wprintw(WINDOW *win, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char printbuf[2048];
    vsnprintf(printbuf, 2047, fmt, args);
    va_end(args);
    return printstring(win,printbuf);
};

//Prints a formatted string to a window, moves the cursor
int mvwprintw(WINDOW *win, int y, int x, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char printbuf[2048];
    vsnprintf(printbuf, 2047, fmt, args);
    va_end(args);
    if (wmove(win,y,x)==0) return 0;
    return printstring(win,printbuf);
};

//Prints a formatted string to window 0 (stdscr), moves the cursor
int mvprintw(int y, int x, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char printbuf[2048];
    vsnprintf(printbuf, 2047, fmt, args);
    va_end(args);
    if (move(y,x)==0) return 0;
    return printstring(mainwin,printbuf);
};

//Prints a formatted string to window 0 (stdscr) at the current cursor
int printw(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char printbuf[2078];
    vsnprintf(printbuf, 2047, fmt, args);
    va_end(args);
    return printstring(mainwin,printbuf);
};

//erases a window of all text and attributes
int werase(WINDOW *win)
{
    int j,i;
    for (j=0; j<win->height; j++)
    {
     for (i=0; i<win->width; i++)   {
     win->line[j].chars[i]=0;
     win->line[j].FG[i]=0;
     win->line[j].BG[i]=0;
     }
        win->line[j].touched=true;
    }
    win->draw=true;
    wmove(win,0,0);
    wrefresh(win);
    return 1;
};

//erases window 0 (stdscr) of all text and attributes
int erase(void)
{
    return werase(mainwin);
};

//pairs up a foreground and background color and puts it into the array of pairs
int init_pair(short pair, short f, short b)
{
    colorpairs[pair].FG=f;
    colorpairs[pair].BG=b;
    return 1;
};

//moves the cursor in a window
int wmove(WINDOW *win, int y, int x)
{
    if (x>=win->width)
     {return 0;}//FIXES MAP CRASH -> >= vs > only
    if (y>=win->height)
     {return 0;}// > crashes?
    if (y<0)
     {return 0;}
    if (x<0)
     {return 0;}
    win->cursorx=x;
    win->cursory=y;
    return 1;
};

// returns the glyph at [y,x]
long mvwinch(WINDOW *win, int y, int x)
{
  if (x < 0 || x >= win->width || y < 0 || y >= win->height) {
    return 0;
  }
  long ret;
  ret = win->line[y].chars[x] |
        win->line[y].FG[x]    |
        win->line[y].BG[x];
  return ret;
}

//Clears windows 0 (stdscr)     I'm not sure if its suppose to do this?
int clear(void)
{
    return wclear(mainwin);
};

//Ends the terminal, destroy everything
int endwin(void)
{
    DeleteObject(font);
    WinDestroy();
    RemoveFontResourceExA("data\\termfont",FR_PRIVATE,NULL);//Unload it
    return 1;
};

// Resizes win.  TODO: This is crappy and does not work!  FIXME
int wresize(WINDOW *win, int ysize, int xsize)
{
  // Resize in place so the caller's WINDOW* stays valid.
  curseline *newlines = new curseline[ysize];
  for (int j = 0; j < ysize; j++) {
    newlines[j].chars = new char[xsize];
    newlines[j].FG = new char[xsize];
    newlines[j].BG = new char[xsize];
    newlines[j].touched = true;
    for (int i = 0; i < xsize; i++) {
      bool keep = (j < win->height && i < win->width);
      newlines[j].chars[i] = keep ? win->line[j].chars[i] : 0;
      newlines[j].FG[i] = keep ? win->line[j].FG[i] : 0;
      newlines[j].BG[i] = keep ? win->line[j].BG[i] : 0;
    }
  }
  for (int j = 0; j < win->height; j++) {
    delete[] win->line[j].chars;
    delete[] win->line[j].FG;
    delete[] win->line[j].BG;
  }
  delete[] win->line;
  win->line = newlines;
  win->height = ysize;
  win->width = xsize;
  if (win->cursorx >= xsize) win->cursorx = 0;
  if (win->cursory >= ysize) win->cursory = 0;
  win->draw = true;
  return 1;
}


//adds a character to the window
int mvwaddch(WINDOW *win, int y, int x, const chtype ch)
{
   if (wmove(win,y,x)==0) return 0;
   return waddch(win, ch);
};

//clears a window
int wclear(WINDOW *win)
{
    werase(win);
    wrefresh(win);
    return 1;
};

//gets the max x of a window (the width)
int getmaxx(WINDOW *win)
{
    if (win==0) return mainwin->width;     //StdScr
    return win->width;
};

//gets the max y of a window (the height)
int getmaxy(WINDOW *win)
{
    if (win==0) return mainwin->height;     //StdScr
    return win->height;
};

inline RGBQUAD BGR(int b, int g, int r)
{
    RGBQUAD result;
    result.rgbBlue=b;    //Blue
    result.rgbGreen=g;    //Green
    result.rgbRed=r;    //Red
    result.rgbReserved=0;//The Alpha, isnt used, so just set it to 0
    return result;
};

int start_color(void)
{
 colorpairs=new pairs[512]; // COLOR_PAIR() allows up to 511; color.cpp uses 1-64
 windowsPalette=new RGBQUAD[16];     //Colors in the struct are BGR!! not RGB!!
 windowsPalette[0]= BGR(0,0,0);
 windowsPalette[1]= BGR(0, 0, 196);
 windowsPalette[2]= BGR(0,196,0);
 windowsPalette[3]= BGR(30,180,196);
 windowsPalette[4]= BGR(196, 0, 0);
 windowsPalette[5]= BGR(180, 0, 196);
 windowsPalette[6]= BGR(200, 170, 0);
 windowsPalette[7]= BGR(196, 196, 196);
 windowsPalette[8]= BGR(96, 96, 96);
 windowsPalette[9]= BGR(64, 64, 255);
 windowsPalette[10]= BGR(0, 240, 0);
 windowsPalette[11]= BGR(0, 255, 255);
 windowsPalette[12]= BGR(255, 20, 20);
 windowsPalette[13]= BGR(240, 0, 255);
 windowsPalette[14]= BGR(255, 240, 0);
 windowsPalette[15]= BGR(255, 255, 255);
 return SetDIBColorTable(backbuffer, 0, 16, windowsPalette);
};

int keypad(WINDOW *faux, bool bf)
{
return 1;
};

int noecho(void)
{
    return 1;
};
int cbreak(void)
{
    return 1;
};
int keypad(int faux, bool bf)
{
    return 1;
};
int curs_set(int visibility)
{
    return 1;
};

int mvaddch(int y, int x, const chtype ch)
{
    return mvwaddch(mainwin,y,x,ch);
};

int wattron(WINDOW *win, int attrs)
{
    bool isBold = !!(attrs & A_BOLD);
    bool isBlink = !!(attrs & A_BLINK);
    int pairNumber = (attrs & A_COLOR) >> 17;
    win->FG=colorpairs[pairNumber].FG;
    win->BG=colorpairs[pairNumber].BG;
    if (isBold) win->FG += 8;
    if (isBlink) win->BG += 8;
    return 1;
};
int wattroff(WINDOW *win, int attrs)
{
     win->FG=8;                                  //reset to white
     win->BG=0;                                  //reset to black
    return 1;
};
int attron(int attrs)
{
    return wattron(mainwin, attrs);
};
int attroff(int attrs)
{
    return wattroff(mainwin,attrs);
};
int waddch(WINDOW *win, const chtype ch)
{
    char charcode;
    charcode=ch;

    switch (ch){        //LINE_NESW  - X for on, O for off
        case 4194424:   //#define LINE_XOXO 4194424
            charcode=179;
            break;
        case 4194417:   //#define LINE_OXOX 4194417
            charcode=196;
            break;
        case 4194413:   //#define LINE_XXOO 4194413
            charcode=192;
            break;
        case 4194412:   //#define LINE_OXXO 4194412
            charcode=218;
            break;
        case 4194411:   //#define LINE_OOXX 4194411
            charcode=191;
            break;
        case 4194410:   //#define LINE_XOOX 4194410
            charcode=217;
            break;
        case 4194422:   //#define LINE_XXOX 4194422
            charcode=193;
            break;
        case 4194420:   //#define LINE_XXXO 4194420
            charcode=195;
            break;
        case 4194421:   //#define LINE_XOXX 4194421
            charcode=180;
            break;
        case 4194423:   //#define LINE_OXXX 4194423
            charcode=194;
            break;
        case 4194414:   //#define LINE_XXXX 4194414
            charcode=197;
            break;
        default:
            charcode = (char)ch;
            break;
        }


int curx=win->cursorx;
int cury=win->cursory;
if (curx < 0 || curx >= win->width || cury < 0 || cury >= win->height)
    return 0; // cursor ran off the window; don't write out of bounds

//if (win2 > -1){
   win->line[cury].chars[curx]=charcode;
   win->line[cury].FG[curx]=win->FG;
   win->line[cury].BG[curx]=win->BG;


    win->draw=true;
    addedchar(win);
    return 1;
  //  else{
  //  win2=win2+1;

};




//Move the cursor of windows 0 (stdscr)
int move(int y, int x)
{
    return wmove(mainwin,y,x);
};

//Set the amount of time getch waits for input
void timeout(int delay)
{
    inputdelay=delay;
};

#endif

//Discards any keypresses waiting in the message queue (curses flushinp)
int flushinp(void)
{
    MSG msg;
    while (PeekMessage(&msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {}
    lastchar = ERR;
    return 0;
}

// ---------------------------------------------------------------------------
// Snakeskin: tile sprites.  PNG sheets are loaded with GDI+ into ARGB arrays
// and drawn straight into the 32-bit back buffer with alpha blending.

namespace {
struct Sprite_sheet
{
    int w, h;
    std::vector<unsigned int> px;   // 0xAARRGGBB
    Sprite_sheet() : w(0), h(0) { }
};
Sprite_sheet sheets[4];
ULONG_PTR gdiplus_token = 0;
}

bool tiles_load_sheet(int which, const char* path)
{
    if (which < 0 || which >= 4) return false;
    if (!gdiplus_token) {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&gdiplus_token, &input, NULL) != Gdiplus::Ok) {
            return false;
        }
    }
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromFile(wpath);
    if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) {
        delete bmp;
        return false;
    }
    Sprite_sheet &sh = sheets[which];
    sh.w = bmp->GetWidth();
    sh.h = bmp->GetHeight();
    sh.px.assign(sh.w * sh.h, 0);
    Gdiplus::Rect r(0, 0, sh.w, sh.h);
    Gdiplus::BitmapData data;
    if (bmp->LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB,
                      &data) == Gdiplus::Ok) {
        for (int y = 0; y < sh.h; y++) {
            unsigned int *src = (unsigned int*)((char*)data.Scan0 + y * data.Stride);
            memcpy(&sh.px[y * sh.w], src, sh.w * 4);
        }
        bmp->UnlockBits(&data);
    }
    delete bmp;
    return true;
}

// Snakeskin: sheets resampled to another tile size (zoom), built on first
// use.  Each output pixel averages a 4x4 grid of source samples with
// premultiplied alpha, so shrinking stays smooth instead of dropping pixels.
std::map<long long, Sprite_sheet> scaled_sheets;

Sprite_sheet* scaled_sheet(int which, int tile_w, int tile_h, int dw, int dh)
{
    Sprite_sheet &src = sheets[which];
    long long key = ((long long)which << 40) | ((long long)dw << 20) | dh;
    std::map<long long, Sprite_sheet>::iterator it = scaled_sheets.find(key);
    if (it != scaled_sheets.end()) return &it->second;
    Sprite_sheet &dst = scaled_sheets[key];
    int per_row = src.w / tile_w, rows = src.h / tile_h;
    dst.w = per_row * dw;
    dst.h = rows * dh;
    dst.px.assign(dst.w * dst.h, 0);
    const int K = 4;
    for (int ty = 0; ty < rows; ty++) {
        for (int tx = 0; tx < per_row; tx++) {
            for (int y = 0; y < dh; y++) {
                for (int x = 0; x < dw; x++) {
                    unsigned int r = 0, g = 0, b = 0, a = 0;
                    for (int sy = 0; sy < K; sy++) {
                        int yy = ty * tile_h + ((y * K + sy) * tile_h) / (dh * K);
                        for (int sx = 0; sx < K; sx++) {
                            int xx = tx * tile_w + ((x * K + sx) * tile_w) / (dw * K);
                            unsigned int p = src.px[yy * src.w + xx];
                            unsigned int pa = p >> 24;
                            a += pa;
                            r += ((p >> 16) & 255) * pa;
                            g += ((p >> 8) & 255) * pa;
                            b += (p & 255) * pa;
                        }
                    }
                    unsigned int out = 0;
                    if (a > 0) {
                        out = ((a / (K * K)) << 24) | ((r / a) << 16) |
                              ((g / a) << 8) | (b / a);
                    }
                    dst.px[(ty * dh + y) * dst.w + tx * dw + x] = out;
                }
            }
        }
    }
    return &dst;
}

// Draw tile `index` (tile_w x tile_h cells in the sheet) from sheet `which`
// at pixel (px, py), drawn at dw x dh and turned `rot` quarter turns
// clockwise.  Tiles are square, so rotation keeps the size.
// Snakeskin: a colour multiplier (percent per channel) and a bow taper for
// boat tiles, applied by tiles_blit while set (tiles_style / tiles_unstyle).
int TILE_TINT_R = 100, TILE_TINT_G = 100, TILE_TINT_B = 100;
int TILE_TAPER = 0, TILE_TAPER_DIR = 0, TILE_TAPER_K2 = 0, TILE_TAPER_BEAM = 1;

// taper: 0 none, 1 this tile is on the bow row.  k2: the tile's offset across
// the boat from her centreline, in half tiles; beam: the boat's width.  The
// whole bow row is cut to one point.
void tiles_style(int tint_r, int tint_g, int tint_b, int taper, int taper_dir,
                 int k2, int beam)
{
    TILE_TINT_R = tint_r; TILE_TINT_G = tint_g; TILE_TINT_B = tint_b;
    TILE_TAPER = taper; TILE_TAPER_DIR = taper_dir & 3;
    TILE_TAPER_K2 = k2; TILE_TAPER_BEAM = beam < 1 ? 1 : beam;
}

void tiles_unstyle()
{
    tiles_style(100, 100, 100, 0, 0, 0, 1);
}

// Is (x, y) in a w x h tile kept by the taper?  taper 1: a point toward
// TILE_TAPER_DIR (0 E, 1 S, 2 W, 3 N); 2 / 3: the bow's side tiles, cut
// away on the negative / positive side.
static bool taper_keep(int x, int y, int w, int h)
{
    float a, c;
    switch (TILE_TAPER_DIR) {
        case 0:  a = (x + 0.5f) / w;       c = (y + 0.5f - h / 2.0f) / (h / 2.0f); break;
        case 2:  a = 1 - (x + 0.5f) / w;   c = (y + 0.5f - h / 2.0f) / (h / 2.0f); break;
        case 1:  a = (y + 0.5f) / h;       c = (x + 0.5f - w / 2.0f) / (w / 2.0f); break;
        default: a = 1 - (y + 0.5f) / h;   c = (x + 0.5f - w / 2.0f) / (w / 2.0f); break;
    }
// Across the whole boat: -1 .. 1 from one side to the other
    float g = (TILE_TAPER_K2 / 2.0f + c / 2.0f) / (TILE_TAPER_BEAM / 2.0f);
    return fabs(g) <= 1.0f - a * 0.97f;
}

void tiles_blit(int which, int index, int tile_w, int tile_h, int px, int py,
                int dw, int dh, int rot)
{
    if (which < 0 || which >= 4 || index < 0) return;
    if (sheets[which].w == 0) return;
    Sprite_sheet *sh = &sheets[which];
    int tw = tile_w, th = tile_h;
    if (dw != tile_w || dh != tile_h) {
        sh = scaled_sheet(which, tile_w, tile_h, dw, dh);
        tw = dw;
        th = dh;
    }
    int per_row = sh->w / tw;
    int sx0 = (index % per_row) * tw, sy0 = (index / per_row) * th;
    if (sy0 + th > sh->h) return;
    rot &= 3;
    for (int y = 0; y < th; y++) {
        int dy = py + y;
        if (dy < 0 || dy >= WindowHeight) continue;
        unsigned int *dst = &dcbits[dy * WindowWidth];
        for (int x = 0; x < tw; x++) {
            int dx = px + x;
            if (dx < 0 || dx >= WindowWidth) continue;
            int sx, sy;
            switch (rot) {
                case 1:  sx = y;          sy = th - 1 - x; break;
                case 2:  sx = tw - 1 - x; sy = th - 1 - y; break;
                case 3:  sx = tw - 1 - y; sy = x;          break;
                default: sx = x;          sy = y;          break;
            }
            if (TILE_TAPER && !taper_keep(x, y, tw, th)) continue;
            unsigned int s = sh->px[(sy0 + sy) * sh->w + sx0 + sx];
            unsigned int a = s >> 24;
            if (a == 0) continue;
            if (TILE_TINT_R != 100 || TILE_TINT_G != 100 || TILE_TINT_B != 100) {
                unsigned int r = std::min(255u, ((s >> 16) & 255) * TILE_TINT_R / 100);
                unsigned int g = std::min(255u, ((s >> 8) & 255) * TILE_TINT_G / 100);
                unsigned int b = std::min(255u, (s & 255) * TILE_TINT_B / 100);
                s = (a << 24) | (r << 16) | (g << 8) | b;
            }
            if (a == 255) {
                dst[dx] = s & 0xFFFFFF;
            } else {
                unsigned int d = dst[dx];
                unsigned int r = (((s >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255;
                unsigned int g = (((s >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
                unsigned int b = ((s & 255) * a + (d & 255) * (255 - a)) / 255;
                dst[dx] = (r << 16) | (g << 8) | b;
            }
        }
    }
}

// Direct access to the back buffer, for things drawn pixel by pixel
unsigned int* tiles_buffer(int &w, int &h)
{
    w = WindowWidth;
    h = WindowHeight;
    return dcbits;
}

void tiles_fill(int px, int py, int w, int h, unsigned int rgb)
{
    FillPix(px, py, w, h, rgb);
}

// Darken a rectangle (for tiles you can see but that are out of range, etc)
void tiles_dim(int px, int py, int w, int h)
{
    for (int y = py; y < py + h && y < WindowHeight; y++) {
        if (y < 0) continue;
        for (int x = px; x < px + w && x < WindowWidth; x++) {
            if (x < 0) continue;
            unsigned int d = dcbits[y * WindowWidth + x];
            dcbits[y * WindowWidth + x] = (d >> 1) & 0x7F7F7F;
        }
    }
}

void get_font_size(int &w, int &h)
{
    w = fontwidth;
    h = fontheight;
}

// Snakeskin: text straight onto the back buffer at a pixel position (map
// labels), with a one-pixel black outline so it reads over anything
void tiles_text(int px, int py, const char* s, unsigned int rgb, bool outline)
{
    int n = strlen(s);
    if (n <= 0) return;
    if (outline) {
        SetTextColor(backbuffer, RGB(0, 0, 0));
        for (int dx = -1; dx <= 1; dx++) {
            for (int dy = -1; dy <= 1; dy++) {
                if (dx || dy) ExtTextOut(backbuffer, px + dx, py + dy, 0, NULL, s, n, NULL);
            }
        }
    }
    SetTextColor(backbuffer, RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255));
    ExtTextOut(backbuffer, px, py, 0, NULL, s, n, NULL);
    GdiFlush();
}

void tiles_sync()
{
    GdiFlush();
}

// Snakeskin: show the back buffer immediately (projectile animation)
void present_screen()
{
    blit_to_window();
    GdiFlush();
}

void pause_ms(int ms)
{
    if (!SCRIPT_MODE) Sleep(ms);
}

// ---------------------------------------------------------------------------
// Scripted runs.  Key syntax: plain characters are keys; ~ is Enter; {esc}
// {tab} {bs} {up} {down} {left} {right} {enter} {lb} ({) {tilde} (~) are
// named keys; {shot:name} saves the screen as <out>/name.png, {text:name}
// writes the text grid to <out>/name.txt, {note:words} adds a line to the
// log; other {cmd:arg} go to the game (testmode.cpp: {map:name} writes the
// loaded local map as text, sight ignored); {N} (a number) is ignored, so drive.ps1 strings work unchanged.
// A blocking read with nothing queued ends the run (script_finish).  Reads
// with a timeout (animations) return ERR at once and don't use up keys.

namespace {
std::vector<std::string> script_queue;   // "k<code>" or "cmd:arg"
size_t script_pos = 0;
std::vector<std::string> script_log;
}

void script_add_keys(const std::string &keys)
{
    for (size_t i = 0; i < keys.size(); i++) {
        char c = keys[i];
        if (c == '~') { script_queue.push_back("k10"); continue; }
        if (c == '\r' || c == '\n') continue;
        if (c != '{') { script_queue.push_back("k" + std::to_string((int)(unsigned char)c)); continue; }
        size_t e = keys.find('}', i);
        if (e == std::string::npos) break;
        std::string tok = keys.substr(i + 1, e - i - 1);
        i = e;
        int code = -1;
        if (tok == "esc") code = 27;
        else if (tok == "tab") code = 9;
        else if (tok == "bs") code = 127;
        else if (tok == "enter") code = 10;
        else if (tok == "up") code = KEY_UP;
        else if (tok == "down") code = KEY_DOWN;
        else if (tok == "left") code = KEY_LEFT;
        else if (tok == "right") code = KEY_RIGHT;
        else if (tok == "lb") code = '{';
        else if (tok == "tilde") code = '~';
        if (code != -1) script_queue.push_back("k" + std::to_string(code));
        else if (tok.find(':') != std::string::npos) script_queue.push_back(tok);
        // anything else ({3} waits from drive.ps1) is ignored
    }
}

static void script_mkdir()
{
    for (size_t i = 1; i <= SCRIPT_OUT.size(); i++) {
        if (i == SCRIPT_OUT.size() || SCRIPT_OUT[i] == '/' || SCRIPT_OUT[i] == '\\') {
            CreateDirectoryA(SCRIPT_OUT.substr(0, i).c_str(), NULL);
        }
    }
}

void script_note(const std::string &line)
{
    script_log.push_back(line);
}

void script_text(const std::string &name)
{
    script_mkdir();
    std::ofstream out((SCRIPT_OUT + "/" + name + ".txt").c_str());
    for (int y = 0; y < TERM_ROWS && y < 100; y++) {
        std::string row;
        for (int x = 0; x < TERM_COLS && x < 250; x++) {
            char ch = screen_text[y][x];
            row += (ch >= 32 && ch < 127) ? ch : (ch < 0 ? '+' : ' ');
        }
        while (!row.empty() && row[row.size() - 1] == ' ') row.erase(row.size() - 1);
        out << row << "\n";
    }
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

void script_shot(const std::string &name)
{
    GdiFlush();
    if (!gdiplus_token) {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&gdiplus_token, &input, NULL) != Gdiplus::Ok) return;
    }
    CLSID clsid;
    if (!png_encoder(&clsid)) return;
    script_mkdir();
    std::string path = SCRIPT_OUT + "/" + name + ".png";
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wpath, MAX_PATH);
    Gdiplus::Bitmap bmp(WindowWidth, WindowHeight, WindowWidth * 4,
                        PixelFormat32bppRGB, (BYTE*)dcbits);
    bmp.Save(wpath, &clsid, NULL);
}

void script_finish()
{
    script_shot("final");
    script_text("final");
    if (SCRIPT_END_HOOK) SCRIPT_END_HOOK();
    script_mkdir();
    std::ofstream out((SCRIPT_OUT + "/log.txt").c_str(), std::ios::app);
    for (size_t i = 0; i < script_log.size(); i++) out << script_log[i] << "\n";
    out.close();
    exit(0);
}

static int script_getch()
{
    CheckMessages();
    if (inputdelay >= 0) return ERR;      // polls never take scripted keys
    while (script_pos < script_queue.size()) {
        std::string t = script_queue[script_pos++];
        if (t[0] == 'k' && t.size() > 1 && isdigit((unsigned char)t[1])) {
            lastchar = atoi(t.c_str() + 1);
            return lastchar;
        }
        size_t c = t.find(':');
        std::string cmd = t.substr(0, c), arg = t.substr(c + 1);
        script_mkdir();
        if (cmd == "shot") script_shot(arg);
        else if (cmd == "text") script_text(arg);
        else if (cmd == "note") script_note(arg);
        else if (SCRIPT_CMD_HOOK) SCRIPT_CMD_HOOK(cmd, arg);
    }
    script_finish();
    return ERR;
}
