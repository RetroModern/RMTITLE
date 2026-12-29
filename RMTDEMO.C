/* ===========================================================================
   RMTDEMO.C  -  RMTITLE 0.20k  -  AUTOMATIC DEMO (for recording a GIF or video)
   Ideas by Ron Sutton, created by Claude.  MIT licence, see LICENSE.

   GENERAL COMMENT
   Shows RMTITLE off by itself. It
     1. makes a safety copy of RMTHEME.INI (RMTHEME.DMO), notes your wallpaper (RMTWALL.DMO) and remembers where
        your windows were;
     2. opens Program Manager, Notepad, Calculator, Clock and the RMTITLE settings program;
     3. goes through the styles by pressing the REAL buttons of the settings program (it sends the same
        messages that a mouse click would), with a caption at the bottom of the screen saying what is shown;
     4. ends with a marquee of glass letters;
     5. closes what it opened, and puts your settings, wallpaper and windows back.
   Hold ESC to stop early: everything is still put back. If the computer crashes in the middle, the safety
   copy is put back the next time the demo is started.

   DUMB EXPLANATION
   A robot shop assistant. It opens a few programs, tries on all the outfits one after the other while
   holding up a sign that says which one it is, then puts your own clothes back exactly as they were.
   =========================================================================== */
#include <windows.h>

static char szCls[]   = "RMDemoWnd";             /* the caption strip's class name */
static char szRun[]   = "RMTBRunClass";          /* the launcher's window class */
static char szTitle[] = "RMTITLE demo";

/* The settings program's button numbers (the same numbers as in RMTBCFG.C). */
#define ID_WIN2000   120
#define ID_XP        122
#define ID_VISTA     123
#define ID_WIN8      125
#define ID_GLOSSY    128
#define ID_WIN98     129
#define ID_WIN10     132
#define ID_WIN11     133
#define ID_PRESET    180                         /* 180..191 = colour presets */
#define ID_MODERN    222
#define ID_MOCEAN    241
#define ID_MTITLE    244
#define ID_BARALWAYS 263
#define ID_SWEEP     330
#define ID_RAINBOW   333
#define ID_THEME     313

static HINSTANCE g_hInst;
static void PaintMarquee(HWND hwnd);             /* (further down) */
static HWND  g_cap = 0, g_cfg = 0, g_prog = 0, g_note = 0, g_calc = 0, g_clock = 0;
static BOOL  g_stop = FALSE, g_short = FALSE;
static char  g_dir[144], g_ini[160], g_bak[160], g_wsave[160];
static BOOL  g_wall = FALSE;                     /* TRUE = the demo has changed the wallpaper */
static char  g_line1[80], g_line2[100];          /* the two lines of the caption */
static int   g_sw, g_sh;                         /* screen size */

/* Windows that were open before the demo, so they can be put back. */
#define MAXWIN 24
static HWND            g_old[MAXWIN];
static WINDOWPLACEMENT g_oldPl[MAXWIN];
static int             g_nOld = 0;

typedef int  (FAR PASCAL *PFN_TEXT)(HDC, int, int, LPCSTR, LPCSTR, int, int, int, COLORREF, int, int);
typedef long (FAR PASCAL *PFN_AUTODRAG)(HWND, int);
typedef void (FAR PASCAL *PFN_VOID)(void);
static PFN_TEXT     g_pText = 0;
static PFN_AUTODRAG g_pDrag = 0;
static PFN_VOID     g_pFree = 0;

long FAR PASCAL _export DemoWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* ---- small helpers -------------------------------------------------------------------- */

/* Wait ms milliseconds while the other programs carry on. Notices when ESC is held down.
   DUMB: "count to three, but let everybody else keep working." */
static void Wait(DWORD ms)
{
    MSG msg;
    DWORD t0 = GetTickCount();
    do {
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
        if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) g_stop = TRUE;
        Yield();
    } while (GetTickCount() - t0 < ms);
}

/* A pause between two scenes: skipped once the demo has been stopped. */
static void Pause(DWORD ms)
{
    DWORD t0 = GetTickCount();
    while (!g_stop && GetTickCount() - t0 < ms) Wait(30);
}

/* Copy a file (for the safety copy of the settings). */
static BOOL CopyIt(const char *src, const char *dst)
{
    HFILE hs, hd;
    char buf[512];
    int n;
    BOOL ok = TRUE;
    hs = _lopen(src, OF_READ);
    if (hs == HFILE_ERROR) return FALSE;
    hd = _lcreat(dst, 0);
    if (hd == HFILE_ERROR) { _lclose(hs); return FALSE; }
    while ((n = _lread(hs, buf, sizeof(buf))) > 0)
        if ((int)_lwrite(hd, buf, n) != n) { ok = FALSE; break; }
    if (n < 0) ok = FALSE;
    _lclose(hs);
    if (_lclose(hd) == HFILE_ERROR) ok = FALSE;
    return ok;
}

static BOOL Exists(const char *path)
{
    OFSTRUCT of;
    return OpenFile(path, &of, OF_EXIST) != HFILE_ERROR;
}

/* Windows keeps a copy of the last INI file in memory. This makes it write that to disk and forget it, so
   copying the file underneath is safe. DUMB: "finish writing in the notebook before I photocopy it." */
static void FlushIni(void)
{
    WritePrivateProfileString(NULL, NULL, NULL, g_ini);
}

static void Put(const char *key, const char *val)
{
    WritePrivateProfileString("TitleBar", key, val, g_ini);
}

/* Ask RMTBRUN to read RMTHEME.INI again. */
static void Reload(void)
{
    HWND run = FindWindow(szRun, NULL);
    if (run) PostMessage(run, WM_USER + 1, 0, 0L);
    Wait(700);
}

/* Put the user's settings back from the safety copy, and delete the copy only if that worked. */
static BOOL RestoreSettings(void)
{
    OFSTRUCT of;
    FlushIni();
    if (!CopyIt(g_bak, g_ini)) return FALSE;
    FlushIni();
    OpenFile(g_bak, &of, OF_DELETE);
    return TRUE;
}

/* ---- the wallpaper --------------------------------------------------------------------------
   GENERAL COMMENT
   The desktop glass (Windows 10 and 11 looks) finds the wallpaper through WIN.INI, so the demo has to change
   the setting there, not just the picture on the screen. Your own setting is first written to RMTWALL.DMO.
   That file is only deleted after your wallpaper is back, so it survives a crash.
   DUMB EXPLANATION
   Before hanging up our poster we write down which one was yours, and keep the note until yours is back up. */

/* Tell Windows to use the wallpaper that WIN.INI names. */
static void UseWall(void)
{
    char name[144];
    WriteProfileString(NULL, NULL, NULL);                               /* make sure WIN.INI is written */
    GetProfileString("Desktop", "Wallpaper", "(None)", name, sizeof(name));
    SystemParametersInfo(SPI_SETDESKWALLPAPER, 0, name, 0);
    Wait(300);
}

/* Write down the user's own wallpaper. "?" means the line was not in WIN.INI at all. */
static BOOL SaveWall(void)
{
    char v[144];
    GetProfileString("Desktop", "Wallpaper", "?", v, sizeof(v));
    if (!WritePrivateProfileString("Saved", "Wallpaper", v[0] ? v : "(None)", g_wsave)) return FALSE;
    GetProfileString("Desktop", "TileWallpaper", "?", v, sizeof(v));
    if (!WritePrivateProfileString("Saved", "Tile", v[0] ? v : "?", g_wsave)) return FALSE;
    WritePrivateProfileString(NULL, NULL, NULL, g_wsave);
    return Exists(g_wsave);
}

/* Put the user's own wallpaper back, then throw the note away. */
static void RestoreWall(void)
{
    char v[144];
    OFSTRUCT of;
    if (!Exists(g_wsave)) return;
    GetPrivateProfileString("Saved", "Wallpaper", "", v, sizeof(v), g_wsave);
    if (v[0]) {                                                         /* (a half-written note is ignored) */
        WriteProfileString("Desktop", "Wallpaper", v[0] == '?' ? NULL : v);
        GetPrivateProfileString("Saved", "Tile", "?", v, sizeof(v), g_wsave);
        WriteProfileString("Desktop", "TileWallpaper", v[0] == '?' ? NULL : v);
        UseWall();
    }
    WritePrivateProfileString(NULL, NULL, NULL, g_wsave);
    OpenFile(g_wsave, &of, OF_DELETE);
    g_wall = FALSE;
}

/* Show one of the wallpapers from the WALLPAPR folder. Does nothing if the picture is missing or the screen has
   too few colours: the demo then simply keeps the user's own wallpaper. */
static void SetWall(const char *file)
{
    char path[190];
    HDC dc;
    int bits;

    if (g_stop) return;
    lstrcpy(path, g_dir); lstrcat(path, "WALLPAPR\\"); lstrcat(path, file);
    if (!Exists(path)) return;
    dc = GetDC(NULL); bits = GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES); ReleaseDC(NULL, dc);
    if (bits < 15) return;
    if (!g_wall) {
        if (!SaveWall()) return;                                       /* no note, no poster */
        g_wall = TRUE;
    }
    WriteProfileString("Desktop", "Wallpaper", path);
    WriteProfileString("Desktop", "TileWallpaper", "0");
    UseWall();
}

/* ---- the caption strip ------------------------------------------------------------------ */

/* Change the words on the caption strip. */
static void Say(const char *a, const char *b)
{
    lstrcpy(g_line1, a); lstrcpy(g_line2, b);
    if (g_cap) {
        SetWindowPos(g_cap, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        InvalidateRect(g_cap, NULL, FALSE);
        UpdateWindow(g_cap);
    }
}

/* Paint the strip: a dark card with a blue edge and two centred lines. It is drawn off-screen first and then
   copied over in one go, so it does not flicker in the recording. */
static void PaintCap(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc, md;
    HBITMAP mb, ob;
    HBRUSH br;
    RECT r, e;
    int w;

    dc = BeginPaint(hwnd, &ps);
    GetClientRect(hwnd, &r);
    md = CreateCompatibleDC(dc);
    mb = CreateCompatibleBitmap(dc, r.right, r.bottom);
    if (md && mb) {
        ob = SelectObject(md, mb);
        br = CreateSolidBrush(RGB(20, 24, 34));  FillRect(md, &r, br); DeleteObject(br);
        e = r; e.bottom = 4;
        br = CreateSolidBrush(RGB(64, 160, 240)); FillRect(md, &e, br); DeleteObject(br);
        w = g_pText(md, 0, 0, g_line1, "Arial", 24, 1, 0, RGB(255, 255, 255), 3, 1);
        g_pText(md, (r.right - w) / 2, 12, g_line1, "Arial", 24, 1, 0, RGB(255, 255, 255), 3, 0);
        w = g_pText(md, 0, 0, g_line2, "Arial", 15, 0, 0, RGB(170, 184, 210), 3, 1);
        g_pText(md, (r.right - w) / 2, 43, g_line2, "Arial", 15, 0, 0, RGB(170, 184, 210), 3, 0);
        BitBlt(dc, 0, 0, r.right, r.bottom, md, 0, 0, SRCCOPY);
        SelectObject(md, ob);
    }
    if (mb) DeleteObject(mb);
    if (md) DeleteDC(md);
    EndPaint(hwnd, &ps);
}

long FAR PASCAL _export DemoWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND: return 1L;
    case WM_PAINT:      if (hwnd == g_cap) PaintCap(hwnd); else PaintMarquee(hwnd); return 0L;
    case WM_CLOSE:      g_stop = TRUE; return 0L;           /* finish tidily instead of vanishing */
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* ---- other programs ---------------------------------------------------------------------- */

/* Start a program and find its window. Returns 0 if it could not be started (the demo then goes on without it).
   GENERAL: notes every window that is open before the start; the first new main window must be the new program.
   DUMB: "count who is in the room, open the door, and see who is new." */
#define MAXTOP 60
static HWND g_top[MAXTOP];

static HWND Start(const char *cmd)
{
    HWND h;
    int n = 0, i;
    DWORD t0;

    for (h = GetWindow(GetDesktopWindow(), GW_CHILD); h && n < MAXTOP; h = GetWindow(h, GW_HWNDNEXT)) g_top[n++] = h;
    if (WinExec(cmd, SW_SHOWNOACTIVATE) < 32) return 0;
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 4000UL) {
        Wait(60);
        for (h = GetWindow(GetDesktopWindow(), GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) {
            if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) continue;
            if ((GetWindowLong(h, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) continue;
            for (i = 0; i < n; i++) if (g_top[i] == h) break;
            if (i == n) return h;
        }
    }
    return 0;
}

static void Place(HWND h, int x, int y, int w, int ht)
{
    if (!h || !IsWindow(h)) return;
    if (IsIconic(h) || IsZoomed(h)) ShowWindow(h, SW_SHOWNOACTIVATE);
    if (w > 0) SetWindowPos(h, 0, x, y, w, ht, SWP_NOZORDER | SWP_NOACTIVATE);
    else       SetWindowPos(h, 0, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Front(HWND h)
{
    if (h && IsWindow(h)) { BringWindowToTop(h); SetActiveWindow(h); Wait(120); }
}

/* Close a program that WE opened, and wait until it has gone. */
static void CloseApp(HWND h)
{
    DWORD t0 = GetTickCount();
    if (!h || !IsWindow(h)) return;
    PostMessage(h, WM_CLOSE, 0, 0L);
    while (IsWindow(h) && GetTickCount() - t0 < 3000UL) Wait(50);
}

/* Remember every open window and shrink it to an icon, so the recording starts with a clean desktop. */
static void TidyDesktop(void)
{
    HWND h, next;
    char cls[24];
    for (h = GetWindow(GetDesktopWindow(), GW_CHILD); h; h = next) {
        next = GetWindow(h, GW_HWNDNEXT);
        if (g_nOld >= MAXWIN) break;
        if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || h == g_cap) continue;
        if ((GetWindowLong(h, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) continue;
        GetClassName(h, cls, sizeof(cls));
        if (lstrcmpi(cls, szRun) == 0) continue;
        g_oldPl[g_nOld].length = sizeof(WINDOWPLACEMENT);
        if (!GetWindowPlacement(h, &g_oldPl[g_nOld])) continue;
        g_old[g_nOld++] = h;
    }
    {
        int i;
        for (i = 0; i < g_nOld; i++)
            if (!IsIconic(g_old[i]) && (GetWindowLong(g_old[i], GWL_STYLE) & WS_MINIMIZEBOX)) ShowWindow(g_old[i], SW_SHOWMINNOACTIVE);
    }
}

/* Put the windows back. The last one in the list was at the back, so it goes first. */
static void PutWindowsBack(void)
{
    int i;
    for (i = g_nOld - 1; i >= 0; i--)
        if (IsWindow(g_old[i])) { SetWindowPlacement(g_old[i], &g_oldPl[i]); Wait(40); }
}

/* ---- pressing the settings program's buttons --------------------------------------------- */

/* Glide the mouse pointer to a place on the screen. DUMB: "so it looks as if somebody is doing it." */
static void Glide(int x, int y)
{
    POINT p;
    int i;
    GetCursorPos(&p);
    for (i = 1; i <= 12 && !g_stop; i++) {
        SetCursorPos(p.x + (int)((long)(x - p.x) * i / 12L), p.y + (int)((long)(y - p.y) * i / 12L));
        Wait(18);
    }
}

/* Press one button of the settings program, then let it be admired for 'ms'. */
static void Press(int id, DWORD ms)
{
    HWND b;
    RECT r;
    if (g_stop || !g_cfg || !IsWindow(g_cfg)) return;
    b = GetDlgItem(g_cfg, id);
    if (b && IsWindowVisible(b)) {
        GetWindowRect(b, &r);
        Glide((r.left + r.right) / 2, (r.top + r.bottom) / 2);
        if (g_stop) return;
        SendMessage(b, BM_SETSTATE, TRUE, 0L);  Wait(90);
        SendMessage(b, BM_SETSTATE, FALSE, 0L);
    }
    PostMessage(g_cfg, WM_COMMAND, id, MAKELPARAM(b, BN_CLICKED));
    Pause(ms);
}

/* Press a button and change the caption at the moment the new look appears, so the two always match. */
static void Wear(int id, const char *a, const char *b, DWORD ms)
{
    Press(id, 0);
    if (g_stop) return;
    Wait(60);
    Say(a, b);
    Pause(ms);
}

/* Go to a page of the settings program: 0 Look, 1 Text, 2 Window, 3 Menus, 4 Effects. */
static void Tab(int t)
{
    POINT p;
    if (g_stop || !g_cfg || !IsWindow(g_cfg)) return;
    p.x = 12 + t * 100 + 48; p.y = 62;
    ClientToScreen(g_cfg, &p);
    Glide(p.x, p.y);
    if (g_stop) return;
    PostMessage(g_cfg, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(12 + t * 100 + 48, 62));
    PostMessage(g_cfg, WM_LBUTTONUP, 0, MAKELPARAM(12 + t * 100 + 48, 62));
    Pause(500);
}

/* Drop down a menu of Program Manager for a moment, then close it again. */
static void ShowMenu(char letter, DWORD ms)
{
    if (g_stop || !g_prog || !IsWindow(g_prog)) return;
    Front(g_prog);
    PostMessage(g_prog, WM_SYSCOMMAND, SC_KEYMENU, (LPARAM)(BYTE)letter);
    Pause(ms);
    PostMessage(g_prog, WM_KEYDOWN, VK_ESCAPE, 0x00010001L);  Wait(150);
    PostMessage(g_prog, WM_KEYDOWN, VK_ESCAPE, 0x00010001L);  Wait(150);
    SendMessage(g_prog, WM_CANCELMODE, 0, 0L);
    Wait(150);
    /* make sure nothing of the closed menu is left on the screen */
    RedrawWindow(g_prog, NULL, 0, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    Wait(200);
}

/* Slide a window around with the same code that Full window drag uses. */
static void DragShow(HWND h, int ms)
{
    RECT r;
    if (g_stop || !h || !IsWindow(h) || !g_pDrag) return;
    GetWindowRect(h, &r);
    Front(h);
    ShowWindow(h, SW_HIDE); ShowWindow(h, SW_SHOW);           /* shown again so that the glass looks behind it */
    Wait(200);
    g_pDrag(h, ms);
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) g_stop = TRUE;
    Place(h, r.left, r.top, 0, 0);
}

/* ---- the show ------------------------------------------------------------------------------ */
static void Show(void)
{
    int i;
    static int col[6]       = { 2, 3, 6, 8, 9, 10 };           /* Purple, Teal, Ruby, Sunshine, Emerald, Rose */
    static char *colName[6] = { "Purple", "Teal", "Ruby", "Sunshine", "Emerald", "Rose" };

    Say("Plain Windows 3.1", "This is how the title bars have looked since 1992");
    Pause(2600);

    Put("Enabled", "1"); Reload();
    Say("RMTITLE", "Modern title bars for the programs you already have");
    Pause(1400);
    {
        char path[170];
        lstrcpy(path, g_dir); lstrcat(path, "RMTBCFG.EXE");
        g_cfg = g_stop ? 0 : Start(path);
        if (!g_cfg) g_cfg = FindWindow(NULL, "RMTITLE Settings");
    }
    if (!g_cfg) return;
    {
        RECT r;
        GetWindowRect(g_cfg, &r);
        Place(g_cfg, g_sw - (r.right - r.left) - 10, 10, 0, 0);
    }
    Front(g_cfg);
    Pause(900);

    Say("Pick a colour", "Twelve ready-made colours, or choose your own");
    Press(ID_GLOSSY, 900);
    for (i = 0; i < 6 && !g_stop; i++) {
        if (g_short && (i & 1)) continue;
        Wear(ID_PRESET + col[i], colName[i], "Twelve ready-made colours, or choose your own", 650);
    }

    if (!g_short) {
        Wear(ID_WIN98, "Windows 98 look", "One click sets colours, text, frame and buttons", 1500);
        Wear(ID_WIN2000, "Windows 2000 look", "One click sets colours, text, frame and buttons", 1500);
    }
    Wear(ID_XP, "Windows XP look", "One click sets colours, text, frame and buttons", 1600);

    Wear(ID_VISTA, "Windows Vista look", "Blurred glass, with a soft glow behind the title", 1600);
    ShowWindow(g_cfg, SW_HIDE);
    Wait(400);
    Say("Live glass", "The title bar and frame blur whatever is behind them");
    DragShow(g_calc ? g_calc : g_clock, g_short ? 3000 : 6000);
    if (IsWindow(g_cfg)) ShowWindow(g_cfg, SW_SHOW);
    Front(g_cfg);
    Pause(300);

    Say("Looks for every taste", "Next: Windows 8, 10 and 11");
    SetWall("SUNSET.BMP");
    if (!g_short) {
        Wear(ID_WIN8, "Windows 8 look", "Flat colour that runs into the window frame", 1500);
        Wear(ID_WIN10, "Windows 10 look", "Acrylic: frosted glass with a fine grain", 1500);
    }
    Wear(ID_WIN11, "Windows 11 look", "Mica: a gentle tint taken from the wallpaper", 1600);

    Say("Modern menus", "Smooth text and coloured drop-downs (experimental)");
    if (!g_short) SetWall("BUBBLES.BMP");
    Press(ID_GLOSSY, 300);
    Tab(3);
    Press(ID_MODERN, 700);
    ShowMenu('F', 1700);
    if (!g_short) {
        Front(g_cfg);
        Press(ID_MOCEAN, 500);
        ShowMenu('W', 1500);
    }

    if (!g_short) {
        Say("Shimmer", "An optional streak of light that crosses the title bar");
        Front(g_cfg);
        Tab(2);
        Press(ID_BARALWAYS, 3200);
        Tab(4);
        Say("Rainbow shimmer", "Five shimmer styles to choose from");
        Press(ID_RAINBOW, 3200);
        Say("Light or dark", "The settings program has a light mode too");
        Press(ID_THEME, 1800);
    }
}

/* ---- the glass marquee ---------------------------------------------------------------------
   GENERAL COMMENT
   A strip of frosted glass at the bottom of the screen with big glass letters sliding past. Everything slow is done
   once, before anything moves:
     1. photograph the part of the screen that the strip will cover, shrink it to a quarter and blur it;
     2. from that blurred photo make six finished strips: the dark glass, a shadow, and the bright letter glass
        in four strengths (the weak ones are only used on the edges of letters, to make them smooth);
     3. draw the words once, at double size, and count how much of each dot is covered. That gives four black and
        white stencils, one for each strength.
   Each step of the movement then only lays the strips through the stencils, a little further to the left. The
   strips themselves stay still, so the colours of the wallpaper flow through the letters.
   If anything is missing (memory, colours), the marquee is left out and the demo just carries on.

   DUMB EXPLANATION
   Cut the words out of cardboard and slide the cardboard over a sheet of bright, coloured glass. The glass does not
   move, only the holes do, so it looks as if the letters themselves are made of glass. */
#define MQ_H      128                            /* height of the strip */
#define MQ_LAYERS 6                              /* 0 dark glass, 1 shadow, 2..5 letter glass (25 to 100%) */
#define MQ_TILE   256                            /* the words are prepared in pieces this wide */
#define MQ_SPEED  300L                           /* how fast the words move, in dots per second */

/* NOTE FOR ANYBODY CHANGING THIS: Visual C++ 1.52 stopped with "internal compiler error" (grammar.c, line 192) on an
   earlier version, because too much was worked out in one line. So the sums below are deliberately in small steps, and
   the optimiser is off for this part. Nothing here needs it: the slow work is done once, before anything moves.
   DUMB: "one mouthful at a time, or the old compiler chokes." */
#pragma optimize("", off)

static char szMarquee[] = "RetroModern      Spruce up your Windows!      New looks for old Windows";

static HWND    g_mq = 0;                         /* the marquee's window */
static HDC     g_mqMem = 0, g_mqSrc = 0, g_mqMask = 0;
static HBITMAP g_mqPic = 0, g_mqStrip[MQ_LAYERS], g_mqCov[4], g_mqOld1 = 0, g_mqOld2 = 0, g_mqOld3 = 0;
static int     g_mqW = 0;                        /* how wide the words are */
static DWORD (FAR PASCAL *g_pClock)(void) = 0;   /* the 1 ms clock; the normal one only ticks 18 times a second */

static DWORD Clock(void) { return g_pClock ? g_pClock() : GetTickCount(); }

/* Part of the way from a to b: p = 0 is all a, p = 64 is all b. */
static int Mix(int a, int b, int p)
{
    int d;
    d = b - a;
    d = d * p;
    d = d >> 6;
    return a + d;
}

/* The same idea in eighths, for two neighbouring dots of the small photo: f = 0 is all u, f = 8 is all v. */
static int Eighths(int u, int v, int f)
{
    int e;
    e = 8 - f;
    u = u * e;
    v = v * f;
    u = u + v;
    return u >> 3;
}

/* Fetch and store one byte (kept apart so that the old compiler has little to juggle at once). */
static int  Peek(BYTE FAR *p, UINT at) { p += at; return (int)*p; }
static void Poke(BYTE FAR *p, UINT at, int v) { p += at; *p = (BYTE)v; }

/* Blur one line of dots (every 'step' bytes) by averaging each with its neighbours. */
static void BlurLine(BYTE FAR *p, int n, UINT step, int rad)
{
    static BYTE t[520];
    BYTE FAR *q;
    int i, k, s, d;
    if (n > 520) return;
    d = rad * 2 + 1;
    q = p;
    for (i = 0; i < n; i++) { t[i] = *q; q += step; }
    s = 0;
    for (i = -rad; i <= rad; i++) {
        k = i;
        if (k < 0) k = 0;
        if (k >= n) k = n - 1;
        s += t[k];
    }
    q = p;
    for (i = 0; i < n; i++) {
        k = s / d;
        *q = (BYTE)k;
        q += step;
        k = i + rad + 1;
        if (k >= n) k = n - 1;
        s += t[k];
        k = i - rad;
        if (k < 0) k = 0;
        s -= t[k];
    }
}

/* What MqDot needs to know about the line it is on. */
static BYTE FAR *g_mqRow;                        /* room for one line of every strip, one after the other */
static UINT g_mqLine;                            /* bytes in one line */
static int  g_mqY, g_mqDk, g_mqLt;               /* the line, how much colour the dark glass keeps, how white the letters are */

/* Work out one colour of one dot for all the strips. v = the blurred colour, m = how light the dot is altogether. */
static void MqDot(UINT at, int c, int v, int m)
{
    int g, e, k;
    g = 14;
    if (c == 0) g = 34;
    g = Mix(g, v, g_mqDk);                                             /* the dark glass, slightly blue */
    if (g_mqY == 1) g = Mix(v, 255, 16);
    if (g_mqY == 0 || g_mqY == MQ_H - 1) g = Mix(v, 255, 40);          /* a bright line along the edges */
    Poke(g_mqRow, at, g);
    at += g_mqLine;
    Poke(g_mqRow, at, g / 4);                                          /* the shadow */
    e = v - m;                                                         /* the letters: the same colour, but stronger */
    e = e * 2;
    e = e + m + 24;
    if (e < 0) e = 0;
    if (e > 255) e = 255;
    e = Mix(e, 255, g_mqLt);
    for (k = 16; k <= 64; k += 16) {
        at += g_mqLine;
        Poke(g_mqRow, at, Mix(g, e, k));
    }
}

/* Work out one line of all the strips. a and b = the lines of the small photo above and below it, f2 = how far between
   them we are, w and sw = the width of the screen and of the small photo. */
static void MqLine(BYTE FAR *a, BYTE FAR *b, int f2, int w, int sw)
{
    int x, i, i2, f, c, u, v, m, pv[3];
    UINT at = 0;
    for (x = 0; x < w; x++) {
        i = x * 2 - 3;
        if (i < 0) i = 0;
        f = i & 7;
        i = i >> 3;
        i2 = i + 1;
        if (i2 >= sw) i2 = i;
        i = i * 3;
        i2 = i2 * 3;
        for (c = 0; c < 3; c++) {
            u = Peek(a, i);  v = Peek(a, i2);  m = Eighths(u, v, f);
            u = Peek(b, i);  v = Peek(b, i2);  v = Eighths(u, v, f);
            pv[c] = Eighths(m, v, f2);                                 /* the blurred colour here */
            i++; i2++;
        }
        m = pv[0] + pv[1];
        m = m + pv[1];
        m = m + pv[2];
        m = m >> 2;                                                    /* how light it is altogether */
        for (c = 0; c < 3; c++) { MqDot(at, c, pv[c], m); at++; }
    }
}

/* Step 1 and 2: the photo, the blur and the six strips. y0 = where on the screen the strip will be. */
static BOOL MqStrips(HDC sdc, int y0)
{
    BITMAPINFOHEADER bi;
    HGLOBAL hs, hr;
    BYTE FAR *sm, FAR *row, FAR *a, FAR *b;
    int w = g_sw, sw = (g_sw + 3) / 4, sh = MQ_H / 4, x, y, c, k, i, j, j2, f2;
    UINT line = (UINT)((w * 3 + 3) & ~3), sl = (UINT)sw * 3, at;
    BOOL ok = TRUE;

    hs = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, (DWORD)sl * sh);
    hr = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, (DWORD)line * (MQ_LAYERS + 1));
    if (!hs || !hr) { if (hs) GlobalFree(hs); if (hr) GlobalFree(hr); return FALSE; }
    sm = (BYTE FAR *)GlobalLock(hs); row = (BYTE FAR *)GlobalLock(hr);

    bi.biSize = sizeof(bi); bi.biWidth = w; bi.biHeight = MQ_H; bi.biPlanes = 1; bi.biBitCount = 24;
    bi.biCompression = BI_RGB; bi.biSizeImage = 0; bi.biXPelsPerMeter = bi.biYPelsPerMeter = 0;
    bi.biClrUsed = bi.biClrImportant = 0;

    /* the photo (g_mqPic is not in use by a DC yet, as Windows wants for these calls) */
    SelectObject(g_mqMem, g_mqPic);
    BitBlt(g_mqMem, 0, 0, w, MQ_H, sdc, 0, y0, SRCCOPY);
    SelectObject(g_mqMem, g_mqOld1);
    for (y = 0; y < sh && ok; y++) {                                    /* every 4th line and dot is plenty for a blur */
        k = MQ_H - 3 - y * 4;
        if (!GetDIBits(sdc, g_mqPic, k, 1, row, (BITMAPINFO FAR *)&bi, DIB_RGB_COLORS)) ok = FALSE;
        at = (UINT)y * sl;
        for (x = 0; x < sw; x++) {
            i = x * 4 + 1;
            if (i >= w) i = w - 1;
            i = i * 3;
            for (c = 0; c < 3; c++) { k = Peek(row, i); Poke(sm, at, k); i++; at++; }
        }
    }
    for (k = 0; k < 2 && ok; k++)
        for (c = 0; c < 3; c++) {
            a = sm + c;
            for (y = 0; y < sh; y++) { BlurLine(a, sw, 3, 3); a += sl; }
            a = sm + c;
            for (x = 0; x < sw; x++) { BlurLine(a, sh, sl, 3); a += 3; }
        }

    for (y = 0; y < MQ_H && ok; y++) {
        j = y * 2 - 3;
        if (j < 0) j = 0;
        f2 = j & 7;
        j = j >> 3;
        j2 = j + 1;
        if (j2 >= sh) j2 = j;
        at = (UINT)j * sl;   a = sm + at;
        at = (UINT)j2 * sl;  b = sm + at;
        g_mqY = y; g_mqRow = row + line; g_mqLine = line;
        i = MQ_H / 2;
        k = y;
        if (k >= i) k -= i;                                            /* k = how far down in its half (the glass has a line across the middle) */
        if (y < i) { g_mqDk = 34 - k * 12 / i; g_mqLt = 58 - k * 22 / i; }
        else       { g_mqDk = 15 + k * 9 / i;  g_mqLt = 20 + k * 50 / i; }
        MqLine(a, b, f2, w, sw);
        j = MQ_H - 1 - y;
        a = row;
        for (k = 0; k < MQ_LAYERS; k++) {
            a += line;
            if (!SetDIBits(sdc, g_mqStrip[k], j, 1, a, (BITMAPINFO FAR *)&bi, DIB_RGB_COLORS)) ok = FALSE;
        }
    }
    GlobalUnlock(hs); GlobalFree(hs); GlobalUnlock(hr); GlobalFree(hr);
    return ok;
}

/* How many black dots there are in two neighbouring bits of a byte. at = which pair (0 = the left one). */
static int Pair(BYTE FAR *p, int at)
{
    static int black[4] = { 2, 1, 1, 0 };
    int v;
    v = (int)*p;
    at = 3 - at;
    at = at * 2;
    v = v >> at;
    v = v & 3;
    return black[v];
}

/* Turn one double-size piece of the words into its four stencils. */
static void MqCount(BYTE FAR *in, BYTE FAR *out)
{
    BYTE FAR *r1, FAR *r2, FAR *q;
    int x, y, k, n, at, bit, v;
    UINT ib = MQ_TILE / 4, one = (UINT)MQ_H * (MQ_TILE / 8);

    q = out;
    for (k = 0; k < 4; k++) for (x = 0; x < (int)one; x++) { *q = 0xFF; q++; }
    r1 = in;
    for (y = 0; y < MQ_H; y++) {
        r2 = r1 + ib;
        bit = 0x80;
        for (x = 0; x < MQ_TILE; x++) {
            at = x & 3;
            n = Pair(r1, at);
            n += Pair(r2, at);                                         /* 0..4 quarters of this dot are covered */
            q = out;
            for (k = 0; k < n; k++) { v = (int)*q; v = v & ~bit; *q = (BYTE)v; q += one; }
            if (at == 3) { r1++; r2++; }
            bit = bit >> 1;
            if (bit == 0) { bit = 0x80; out++; }
        }
        r1 = r2;                                                       /* r2 has walked to the start of the next pair of lines */
    }
}

/* Step 3: the words, as four stencils. Black (0) = letter, white (1) = nothing. */
static BOOL MqWords(HDC sdc)
{
    static char *face[2] = { "RM Round", "Arial" };                   /* RMTITLE's own round font, else Arial */
    char got[LF_FACESIZE];
    HGLOBAL hb, ho;
    BYTE FAR *in, FAR *out, FAR *q;
    HFONT fn = 0, of;
    HBITMAP big, small, ob;
    HDC dc, md;
    TEXTMETRIC tm;
    RECT r;
    int i, x, k, n, ty;
    DWORD ext;
    UINT ib = MQ_TILE * 2 / 8, obt = MQ_TILE / 8;
    BOOL ok = TRUE;

    dc = CreateCompatibleDC(sdc); md = CreateCompatibleDC(sdc);
    big = CreateBitmap(MQ_TILE * 2, MQ_H * 2, 1, 1, NULL);
    hb = GlobalAlloc(GMEM_MOVEABLE, (DWORD)ib * MQ_H * 2);
    ho = GlobalAlloc(GMEM_MOVEABLE, (DWORD)obt * MQ_H * 4);
    if (!dc || !md || !big || !hb || !ho) ok = FALSE;
    if (ok) {
        in = (BYTE FAR *)GlobalLock(hb); out = (BYTE FAR *)GlobalLock(ho);
        for (i = 0; i < 2; i++) {
            fn = CreateFont(-(MQ_H * 2 * 62 / 100), 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                            PROOF_QUALITY, VARIABLE_PITCH | FF_SWISS, face[i]);
            if (!fn) continue;
            of = SelectObject(dc, fn);
            GetTextFace(dc, sizeof(got), got);
            if (i == 1 || lstrcmpi(got, face[i]) == 0) break;
            SelectObject(dc, of); DeleteObject(fn); fn = 0;
        }
        if (!fn) ok = FALSE;
    }
    if (ok) {
        n = lstrlen(szMarquee);
        ext = GetTextExtent(dc, szMarquee, n);
        GetTextMetrics(dc, &tm);
        g_mqW = (int)LOWORD(ext) / 2 + 8;
        /* centre the capital letters (the part between the baseline and the top of a capital) */
        ty = MQ_H + (int)((long)MQ_H * 2L * 62L * 34L / 10000L) - tm.tmAscent;
        for (k = 0; k < 4; k++) if ((g_mqCov[k] = CreateBitmap(g_mqW, MQ_H, 1, 1, NULL)) == 0) ok = FALSE;
        ob = SelectObject(dc, big);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(0, 0, 0));
        for (x = 0; x < g_mqW && ok; x += MQ_TILE) {
            r.left = r.top = 0; r.right = MQ_TILE * 2; r.bottom = MQ_H * 2;
            FillRect(dc, &r, GetStockObject(WHITE_BRUSH));
            TextOut(dc, 8 - x * 2, ty, szMarquee, n);
            SelectObject(dc, ob);
            GetBitmapBits(big, (DWORD)ib * MQ_H * 2, in);
            SelectObject(dc, big);
            MqCount(in, out);
            q = out;
            for (k = 0; k < 4; k++) {
                HBITMAP o1, o2;
                small = CreateBitmap(MQ_TILE, MQ_H, 1, 1, q);
                q += (UINT)MQ_H * obt;
                if (!small) { ok = FALSE; break; }
                o1 = SelectObject(md, small); o2 = SelectObject(g_mqMask, g_mqCov[k]);
                BitBlt(g_mqMask, x, 0, MQ_TILE, MQ_H, md, 0, 0, SRCCOPY);
                SelectObject(g_mqMask, o2); SelectObject(md, o1);
                DeleteObject(small);
            }
        }
        SelectObject(dc, ob);
        SelectObject(dc, of); DeleteObject(fn);
    }
    if (hb) { GlobalUnlock(hb); GlobalFree(hb); }
    if (ho) { GlobalUnlock(ho); GlobalFree(ho); }
    if (big) DeleteObject(big);
    if (dc) DeleteDC(dc);
    if (md) DeleteDC(md);
    return ok;
}

/* Lay one strip through one stencil. x = where the words start; d = moved this much right and down.
   GENERAL: the old "XOR, AND, XOR" trick: only the letter-shaped part of the picture changes.
   DUMB: "spray paint through the cardboard." */
static void MqLay(int strip, int cov, int x, int d)
{
    int x0, x1, h;
    h = MQ_H - d;                                                      /* (d is never negative) */
    x += d;
    x0 = x;
    if (x0 < 0) x0 = 0;
    x1 = x + g_mqW;
    if (x1 > g_sw) x1 = g_sw;
    if (x1 <= x0) return;
    SelectObject(g_mqSrc, g_mqStrip[strip]);
    SelectObject(g_mqMask, g_mqCov[cov]);
    BitBlt(g_mqMem, x0, d, x1 - x0, h, g_mqSrc, x0, d, SRCINVERT);
    BitBlt(g_mqMem, x0, d, x1 - x0, h, g_mqMask, x0 - x, 0, SRCAND);
    BitBlt(g_mqMem, x0, d, x1 - x0, h, g_mqSrc, x0, d, SRCINVERT);
}

/* Put the whole picture together with the words at x. */
static void MqFrame(int x)
{
    int k;
    SelectObject(g_mqSrc, g_mqStrip[0]);
    BitBlt(g_mqMem, 0, 0, g_sw, MQ_H, g_mqSrc, 0, 0, SRCCOPY);
    MqLay(1, 1, x, 3);                                                 /* the shadow */
    for (k = 0; k < 4; k++) MqLay(2 + k, k, x, 0);                     /* the letters, from soft edge to solid */
}

/* The window only has to copy the picture that is ready. */
static void PaintMarquee(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    if (g_mqMem) BitBlt(dc, 0, 0, g_sw, MQ_H, g_mqMem, 0, 0, SRCCOPY);
    EndPaint(hwnd, &ps);
}

/* Run the marquee once, from the right edge to the left. */
static void Marquee(void)
{
    HDC sdc, dc;
    HINSTANCE mm = 0;
    UINT em;
    int y0 = g_sh - MQ_H - 14, k, x, last = 32000;
    DWORD t0, gone;
    BOOL ok = TRUE;

    if (g_stop || g_sw > 2000 || g_sh < 400) return;
    if (g_cap) ShowWindow(g_cap, SW_HIDE);                             /* the marquee takes the place of the caption */
    Wait(500);

    em = SetErrorMode(SEM_NOOPENFILEERRORBOX);
    mm = LoadLibrary("MMSYSTEM.DLL");
    SetErrorMode(em);
    if ((UINT)mm >= 32) g_pClock = (DWORD (FAR PASCAL *)(void))GetProcAddress(mm, "timeGetTime");

    for (k = 0; k < MQ_LAYERS; k++) g_mqStrip[k] = 0;
    for (k = 0; k < 4; k++) g_mqCov[k] = 0;
    sdc = GetDC(NULL);
    if (GetDeviceCaps(sdc, BITSPIXEL) * GetDeviceCaps(sdc, PLANES) < 15) ok = FALSE;
    g_mqMem = CreateCompatibleDC(sdc); g_mqSrc = CreateCompatibleDC(sdc); g_mqMask = CreateCompatibleDC(sdc);
    if (!g_mqMem || !g_mqSrc || !g_mqMask) ok = FALSE;
    if (ok) {
        g_mqPic = CreateCompatibleBitmap(sdc, g_sw, MQ_H);
        if (!g_mqPic) ok = FALSE;
        for (k = 0; k < MQ_LAYERS; k++) if ((g_mqStrip[k] = CreateCompatibleBitmap(sdc, g_sw, MQ_H)) == 0) ok = FALSE;
    }
    if (ok) {
        g_mqOld1 = SelectObject(g_mqMem, g_mqPic); SelectObject(g_mqMem, g_mqOld1);     /* (just to learn the old ones) */
        g_mqOld2 = SelectObject(g_mqSrc, g_mqPic); SelectObject(g_mqSrc, g_mqOld2);
        ok = MqStrips(sdc, y0) && MqWords(sdc);
    }
    ReleaseDC(NULL, sdc);

    if (ok) {
        SelectObject(g_mqMem, g_mqPic);
        g_mqOld3 = SelectObject(g_mqMask, g_mqCov[0]);
        SetTextColor(g_mqMem, RGB(0, 0, 0)); SetBkColor(g_mqMem, RGB(255, 255, 255));   /* a stencil's 0 = black, 1 = white */
        MqFrame(g_sw);
        g_mq = CreateWindow(szCls, "RMTITLE marquee", WS_POPUP, 0, y0, g_sw, MQ_H, NULL, NULL, g_hInst, NULL);
        if (g_mq) {
            SetWindowPos(g_mq, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            UpdateWindow(g_mq);
            Pause(300);
            t0 = Clock();
            while (!g_stop) {
                gone = Clock() - t0;
                gone = gone * (DWORD)MQ_SPEED;
                gone = gone / 1000UL;
                x = g_sw - (int)gone;
                if (x < -g_mqW) break;
                if (last - x >= 6) {                                   /* about 50 pictures a second at most */
                    last = x;
                    MqFrame(x);
                    dc = GetDC(g_mq);
                    BitBlt(dc, 0, 0, g_sw, MQ_H, g_mqMem, 0, 0, SRCCOPY);
                    ReleaseDC(g_mq, dc);
                }
                Wait(0);                                               /* let the other programs have a turn, and look for ESC */
            }
            DestroyWindow(g_mq); g_mq = 0;
        }
        SelectObject(g_mqMask, g_mqOld3);
    }
    /* tidy up: first let go of the pictures, then throw them away */
    if (g_mqOld1) SelectObject(g_mqMem, g_mqOld1);
    if (g_mqOld2) SelectObject(g_mqSrc, g_mqOld2);
    if (g_mqMem) DeleteDC(g_mqMem);
    if (g_mqSrc) DeleteDC(g_mqSrc);
    if (g_mqMask) DeleteDC(g_mqMask);
    g_mqMem = g_mqSrc = g_mqMask = 0;
    if (g_mqPic) { DeleteObject(g_mqPic); g_mqPic = 0; }
    for (k = 0; k < MQ_LAYERS; k++) if (g_mqStrip[k]) DeleteObject(g_mqStrip[k]);
    for (k = 0; k < 4; k++) if (g_mqCov[k]) DeleteObject(g_mqCov[k]);
    g_pClock = 0;
    if ((UINT)mm >= 32) FreeLibrary(mm);
    if (g_cap) ShowWindow(g_cap, SW_SHOWNOACTIVATE);
}
#pragma optimize("", on)                         /* the optimiser may join in again */

/* The closing picture: the glass look over the best wallpaper, without the settings program in the way.
   DUMB: "everybody smile for the last photo." */
static void Ending(void)
{
    if (g_stop || !g_cfg || !IsWindow(g_cfg)) return;
    SetWall("RIBBONS.BMP");
    Tab(0);
    Press(ID_VISTA, 300);
    ShowWindow(g_cfg, SW_HIDE);
    Front(g_note); Front(g_clock); Front(g_calc);
    Say("RMTITLE", "Modern title bars for Windows 3.1x");
    Pause(1500);
    Marquee();
    Say("RMTITLE", "github.com/RetroModern/RMTITLE");
    Pause(3000);
}

/* Put everything back the way it was. This always runs, also after ESC. */
static BOOL Finish(BOOL weStartedRun)
{
    BOOL ok;
    HWND run;

    Say("Putting everything back", "Your own settings, wallpaper and windows");
    if (g_cfg && IsWindow(g_cfg)) ShowWindow(g_cfg, SW_SHOW);
    CloseApp(g_cfg);
    ok = RestoreSettings();
    RestoreWall();
    Reload();
    CloseApp(g_note); CloseApp(g_calc); CloseApp(g_clock);
    PutWindowsBack();
    if (weStartedRun && (run = FindWindow(szRun, NULL)) != 0) { PostMessage(run, WM_CLOSE, 0, 0L); Wait(800); }
    return ok;
}

/* ---- the program ----------------------------------------------------------------------------- */
int PASCAL WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow)
{
    WNDCLASS wc;
    HINSTANCE hDll;
    HWND h;
    int n, answer, cw;
    BOOL weStartedRun = FALSE, progOurs = FALSE, ok;
    char path[190];

    lpCmd = lpCmd; nShow = nShow;
    if (hPrev) return 0;                                               /* one demo at a time */
    g_hInst = hInst;
    n = GetModuleFileName(hInst, g_dir, sizeof(g_dir) - 16);          /* our own folder: everything lives there */
    while (n > 0 && g_dir[n - 1] != '\\') n--;
    g_dir[n] = 0;
    lstrcpy(g_ini, g_dir); lstrcat(g_ini, "RMTHEME.INI");
    lstrcpy(g_bak, g_dir); lstrcat(g_bak, "RMTHEME.DMO");
    lstrcpy(g_wsave, g_dir); lstrcat(g_wsave, "RMTWALL.DMO");
    g_sw = GetSystemMetrics(SM_CXSCREEN); g_sh = GetSystemMetrics(SM_CYSCREEN);

    lstrcpy(path, g_dir); lstrcat(path, "RMTB16.DLL");
    hDll = LoadLibrary(path);
    if ((UINT)hDll >= 32) {
        g_pText = (PFN_TEXT)GetProcAddress(hDll, "RMTB_DrawTextAt");
        g_pDrag = (PFN_AUTODRAG)GetProcAddress(hDll, "RMTB_AutoDrag");
        g_pFree = (PFN_VOID)GetProcAddress(hDll, "RMTB_TextCacheFree");
    }
    if (!g_pText || !g_pDrag) {
        if ((UINT)hDll >= 32) FreeLibrary(hDll);
        MessageBox(NULL, "RMTB16.DLL was not found next to RMTDEMO.EXE, or it is too old.", szTitle, MB_OK | MB_ICONSTOP);
        return 1;
    }

    RestoreWall();
    if (Exists(g_bak)) RestoreSettings();                              /* an earlier demo was cut off: put those settings back first */

    answer = MessageBox(NULL, "This shows off RMTITLE by itself, ready for you to record.\n\n"
                        "Yes = the full demo (about a minute and a half)\n"
                        "No = a short one (just under a minute)\n\n"
                        "It starts 3 seconds after you choose. Hold ESC to stop.\n"
                        "Your settings, wallpaper and windows are put back at the end.",
                        szTitle, MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDCANCEL) { FreeLibrary(hDll); return 0; }
    g_short = (answer == IDNO);

    h = FindWindow(NULL, "RMTITLE Settings");                          /* an open settings window would get in the way */
    if (h) CloseApp(h);
    FlushIni();
    if (!CopyIt(g_ini, g_bak)) {
        FreeLibrary(hDll);
        MessageBox(NULL, "Could not make a safety copy of RMTHEME.INI, so the demo was not started.\n\n"
                   "Is this folder on a full or read-only disk?", szTitle, MB_OK | MB_ICONSTOP);
        return 1;
    }

    wc.style = 0; wc.lpfnWndProc = DemoWndProc; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
    wc.hInstance = hInst; wc.hIcon = LoadIcon(NULL, IDI_APPLICATION); wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL; wc.lpszMenuName = NULL; wc.lpszClassName = szCls;
    RegisterClass(&wc);

    TidyDesktop();
    SetWall("RIBBONS.BMP");

    /* a known starting point: forget every setting, title bars off, smooth text on */
    WritePrivateProfileString("TitleBar", NULL, NULL, g_ini);
    Put("Enabled", "0"); Put("Style", "Glossy"); Put("TitleFont", "Arial"); Put("TitleBold", "1"); Put("TextSmooth", "3"); Put("Performance", "1");
    FlushIni();
    if (!FindWindow(szRun, NULL)) {
        lstrcpy(path, g_dir); lstrcat(path, "RMTBRUN.EXE /SILENT");
        WinExec(path, SW_SHOWMINNOACTIVE);
        Wait(1800);
        weStartedRun = (FindWindow(szRun, NULL) != 0);
    }
    Reload();

    /* open the programs that will wear the title bars */
    g_prog = FindWindow("Progman", NULL);
    if (!g_prog) { g_prog = Start("PROGMAN.EXE"); progOurs = (g_prog != 0); }
    lstrcpy(path, "NOTEPAD.EXE "); lstrcat(path, g_dir); lstrcat(path, "README.TXT");
    g_note  = Start(path);
    g_clock = Start("CLOCK.EXE");
    g_calc  = Start("CALC.EXE");
    Place(g_prog,  10, 10, (int)((long)g_sw * 56L / 100L), (int)((long)g_sh * 48L / 100L));
    Place(g_note,  50, (int)((long)g_sh * 38L / 100L), (int)((long)g_sw * 50L / 100L), (int)((long)g_sh * 40L / 100L));
    Place(g_clock, (int)((long)g_sw * 66L / 100L), 40, (int)((long)g_sw * 22L / 100L), (int)((long)g_sh * 28L / 100L));
    Place(g_calc,  (int)((long)g_sw * 62L / 100L), (int)((long)g_sh * 40L / 100L), 0, 0);
    Front(g_prog); Front(g_clock); Front(g_calc); Front(g_note);

    cw = g_sw - 40; if (cw > 620) cw = 620;
    g_cap = CreateWindow(szCls, szTitle, WS_POPUP, (g_sw - cw) / 2, g_sh - 78, cw, 70, NULL, NULL, hInst, NULL);
    Pause(3000);                                                       /* time to start the recorder */
    if (g_cap) ShowWindow(g_cap, SW_SHOWNOACTIVATE);

    Show();
    Ending();
    ok = Finish(weStartedRun);
    if (progOurs) CloseApp(g_prog);
    if (g_cap) DestroyWindow(g_cap);
    if (g_pFree) g_pFree();
    FreeLibrary(hDll);
    if (!ok) MessageBox(NULL, "Your settings could not be put back automatically.\n\nThey are safe in RMTHEME.DMO. "
                        "Start RMTDEMO again to retry, or copy that file over RMTHEME.INI.", szTitle, MB_OK | MB_ICONEXCLAMATION);
    return 0;
}
