/* ===========================================================================
   RMTTEST.C  -  RMTITLE 0.20k  -  AUTOMATIC SPEED TEST
   Ideas by Ron Sutton, created by Claude.  MIT licence, see LICENSE.

   GENERAL COMMENT
   Runs the speed tests for the glass title bars by itself, so nobody has to drag windows by hand
   and change settings between the tests. It
     1. makes a safety copy of RMTHEME.INI (RMTHEME.BAK) and starts RMTBRUN if it is not running;
     2. opens its own window ("RMTITLE speed test") - the title bar themer decorates it like any other;
     3. for each test: writes the glass settings of that test into RMTHEME.INI, tells RMTBRUN to re-read
        them, and then MOVES THE TEST WINDOW back and forth across the screen for 5 seconds. It does that
        with the same code that a Full Window Drag uses (an export of RMTB16.DLL), and RMTB16.DLL writes
        the timing report for each test into RMTBPERF.LOG, with the name of the test in front;
     4. puts your own RMTHEME.INI back and shows a message when everything is done.
   Press ESC while it runs to stop early. Total time: a little under a minute.
   The results are in RMTBPERF.LOG (in the same folder).

   DUMB EXPLANATION
   A robot that turns the settings knobs, shakes a window about while a stopwatch runs, writes the stopwatch
   numbers into a file, puts the knobs back where you had them, and tells you when it has finished.
   =========================================================================== */
#include <windows.h>

static char szCls[] = "RMTestWnd";               /* the test window's class name */
static char szRun[] = "RMTBRunClass";            /* the launcher's window class, to find it */

static HINSTANCE g_hInst;
static HWND  g_wnd;
static BOOL  g_busy = FALSE;
static char  g_dir[144], g_ini[160], g_bak[160], g_log[160];
static char  g_line1[100], g_line2[100];         /* what the test window shows */

/* The tests: a name for the log, glass on/off, blur level (1-8), opacity (%), reflections, and
   where the glass looks (0 = live behind the window, 1 = the desktop wallpaper only). */
typedef struct { char *name; int glass, level, opacity, shine, source; } TEST;
static TEST g_tests[] = {
    { "Glass off",           0, 4, 46, 1, 0 },
    { "Aero live",           1, 4, 46, 1, 0 },
    { "Aero desktop only",   1, 4, 46, 1, 1 },
    { "Crystal live",        1, 1, 34, 1, 0 },
    { "Frosted live",        1, 6, 60, 0, 0 },
    { "Mica desktop only",   1, 8, 85, 0, 1 },
    { "Mica live",           1, 8, 85, 0, 0 }
};
#define NTESTS  7
#define TEST_MS 5000                              /* how long each test moves the window */

typedef long (FAR PASCAL *PFN_AUTODRAG)(HWND, int);
typedef void (FAR PASCAL *PFN_LABEL)(LPSTR);

long FAR PASCAL _export TestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* ---- small helpers -------------------------------------------------------------------- */

/* Write number n as text into buf (no sprintf needed). */
static void NumStr(char *buf, long n)
{
    char tmp[16];
    int i = 0, j = 0;
    if (n < 0) { buf[j++] = '-'; n = -n; }
    if (n == 0) tmp[i++] = '0';
    while (n > 0 && i < 15) { tmp[i++] = (char)('0' + (int)(n % 10L)); n /= 10L; }
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = 0;
}

/* Set one number in the [TitleBar] part of RMTHEME.INI. */
static void PutInt(const char *key, int val)
{
    char b[16];
    NumStr(b, (long)val);
    WritePrivateProfileString("TitleBar", key, b, g_ini);
}

/* Wait ms milliseconds but keep Windows going (other programs, including RMTBRUN, get their turn). */
static void Wait(DWORD ms)
{
    MSG msg;
    DWORD t0 = GetTickCount();
    while (GetTickCount() - t0 < ms) {
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
        Yield();
    }
}

/* Copy a file (used for the safety copy of the settings). */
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
    _lclose(hs); _lclose(hd);
    return ok;
}

/* Add one line of text to the end of RMTBPERF.LOG. */
static void LogLine(const char *text)
{
    HFILE f = _lopen(g_log, OF_WRITE | OF_SHARE_DENY_NONE);
    if (f == HFILE_ERROR) f = _lcreat(g_log, 0);
    if (f == HFILE_ERROR) return;
    _llseek(f, 0L, 2);
    _lwrite(f, text, lstrlen(text));
    _lwrite(f, "\r\n", 2);
    _lclose(f);
}

/* Show two lines of text inside the test window. */
static void Say(const char *a, const char *b)
{
    lstrcpy(g_line1, a); lstrcpy(g_line2, b);
    if (g_wnd) { InvalidateRect(g_wnd, NULL, TRUE); UpdateWindow(g_wnd); }
}

/* Ask RMTBRUN to read RMTHEME.INI again, and give it a moment. */
static void Reload(void)
{
    HWND run = FindWindow(szRun, NULL);
    if (run) PostMessage(run, WM_USER + 1, 0, 0L);
    Wait(800);
}

/* ---- the test window ------------------------------------------------------------------- */
long FAR PASCAL _export TestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;
    switch (msg) {
    case WM_PAINT:
        BeginPaint(hwnd, &ps);
        TextOut(ps.hdc, 16, 20, g_line1, lstrlen(g_line1));
        TextOut(ps.hdc, 16, 48, g_line2, lstrlen(g_line2));
        TextOut(ps.hdc, 16, 100, "Please leave the computer alone (ESC stops the test).", 53);
        EndPaint(hwnd, &ps);
        return 0L;
    case WM_CLOSE:
        if (g_busy) return 0L;                      /* not while a test is running */
        break;
    case WM_DESTROY:
        return 0L;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

/* ---- the program ------------------------------------------------------------------------- */
int PASCAL WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow)
{
    WNDCLASS wc;
    int n, i, done = 0, sx, sy, bits;
    HINSTANCE hDll;
    PFN_AUTODRAG pAuto;
    PFN_LABEL pLabel;
    char head[200], num[16];
    HDC dc;
    long r;
    BOOL stopped = FALSE;

    g_hInst = hInst;
    n = GetModuleFileName(hInst, g_dir, sizeof(g_dir) - 16);          /* our own folder: everything lives there */
    while (n > 0 && g_dir[n - 1] != '\\') n--;
    g_dir[n] = 0;
    lstrcpy(g_ini, g_dir); lstrcat(g_ini, "RMTHEME.INI");
    lstrcpy(g_bak, g_dir); lstrcat(g_bak, "RMTHEME.BAK");
    lstrcpy(g_log, g_dir); lstrcat(g_log, "RMTBPERF.LOG");

    hDll = LoadLibrary("RMTB16.DLL");                                  /* the title bar engine (RMTBRUN has it loaded too) */
    pAuto = hDll >= HINSTANCE_ERROR ? (PFN_AUTODRAG)GetProcAddress(hDll, "RMTB_AutoDrag") : 0;
    pLabel = hDll >= HINSTANCE_ERROR ? (PFN_LABEL)GetProcAddress(hDll, "RMTB_PerfLabel") : 0;
    if (!pAuto || !pLabel) {
        MessageBox(NULL, "RMTB16.DLL (version 0.19 or newer) was not found next to RMTTEST.EXE.", "RMTITLE speed test", MB_OK | MB_ICONSTOP);
        return 1;
    }
    if (!FindWindow(szRun, NULL)) {                                    /* start RMTBRUN if it is not running */
        char path[170];
        lstrcpy(path, g_dir); lstrcat(path, "RMTBRUN.EXE");
        WinExec(path, SW_SHOWMINNOACTIVE);
        Wait(2000);
        if (!FindWindow(szRun, NULL)) {
            MessageBox(NULL, "Could not start RMTBRUN.EXE. Start it first, then run RMTTEST again.", "RMTITLE speed test", MB_OK | MB_ICONSTOP);
            return 1;
        }
    }
    if (MessageBox(NULL, "This tests how fast the glass title bars are by moving a window around for about a minute.\n\n"
                         "Your settings are saved first and put back afterwards. Press ESC to stop early.\n\nStart the test?",
                   "RMTITLE speed test", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;

    CopyIt(g_ini, g_bak);                                              /* safety copy of the user's settings */

    wc.style = CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = TestWndProc; wc.cbClsExtra = 0; wc.cbWndExtra = 0;
    wc.hInstance = hInst; wc.hIcon = LoadIcon(NULL, IDI_APPLICATION); wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1); wc.lpszMenuName = NULL; wc.lpszClassName = szCls;
    if (!hPrev && !RegisterClass(&wc)) return 1;
    g_wnd = CreateWindow(szCls, "RMTITLE speed test", WS_OVERLAPPEDWINDOW, 20, 30, 440, 200, NULL, NULL, hInst, NULL);
    if (!g_wnd) return 1;
    g_busy = TRUE;

    /* a header line in the log: what machine and screen this was run on */
    sx = GetSystemMetrics(SM_CXSCREEN); sy = GetSystemMetrics(SM_CYSCREEN);
    dc = GetDC(NULL); bits = GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES); ReleaseDC(NULL, dc);
    lstrcpy(head, "=== RMTTEST: screen ");
    NumStr(num, sx); lstrcat(head, num); lstrcat(head, "x");
    NumStr(num, sy); lstrcat(head, num); lstrcat(head, ", ");
    NumStr(num, bits); lstrcat(head, num); lstrcat(head, " bit colour, Windows ");
    NumStr(num, (long)(GetVersion() & 0xFF)); lstrcat(head, num); lstrcat(head, ".");
    NumStr(num, (long)((GetVersion() >> 8) & 0xFF)); lstrcat(head, num);
    lstrcat(head, (GetWinFlags() & WF_CPU486) ? ", CPU 486 or better ===" : ", CPU 386 ===");
    LogLine(head);

    /* settings every test needs: the logging on, the glass frame, full drag, a paced drag */
    PutInt("PerfLog", 1);  PutInt("DragFrameMs", 16);  PutInt("FullDrag", 1);
    PutInt("FrameStyle", 2);  PutInt("Enabled", 1);  PutInt("TextGlow", 1);  PutInt("AeroFrame", 1);
    WritePrivateProfileString("TitleBar", "Style", "Glossy", g_ini);   /* the glass is only drawn on the GLOSSY style (not the plain Windows 2000 gradient) */
    PutInt("GlossyButtons", 1);  PutInt("RoundCorners", 8);  PutInt("TextSmooth", 3);
    PutInt("Performance", 1);                                           /* full effects even if this computer would normally switch them off */
    PutInt("GlassNoise", 0);  PutInt("MenuAnim", 0);

    ShowWindow(g_wnd, SW_SHOW); UpdateWindow(g_wnd);
    Say("Getting ready ...", "");
    Reload();

    for (i = 0; i < NTESTS && !stopped; i++) {
        char t1[100], t2[100];
        lstrcpy(t1, "Test "); NumStr(num, (long)(i + 1)); lstrcat(t1, num); lstrcat(t1, " of "); NumStr(num, (long)NTESTS); lstrcat(t1, num);
        lstrcpy(t2, g_tests[i].name);
        Say(t1, t2);
        PutInt("GlassBar", g_tests[i].glass);   PutInt("GlassLevel", g_tests[i].level);   PutInt("GlassOpacity", g_tests[i].opacity);
        PutInt("GlassShine", g_tests[i].shine); PutInt("GlassSource", g_tests[i].source);
        Reload();                                                        /* RMTBRUN reads the new settings */
        ShowWindow(g_wnd, SW_HIDE); ShowWindow(g_wnd, SW_SHOW);          /* shown again so it gets its glass picture */
        Wait(500);
        pLabel(g_tests[i].name);                                         /* the log lines of this test start with the name */
        r = pAuto(g_wnd, TEST_MS);                                       /* move the window about for 5 seconds */
        if (r < 0L || (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) stopped = TRUE;
        else done++;
    }

    g_busy = FALSE;
    pLabel("");
    CopyIt(g_bak, g_ini);                                              /* the user's own settings back */
    Reload();
    DestroyWindow(g_wnd);

    if (stopped) MessageBox(NULL, "The test was stopped early. Your settings have been put back.\n\nThe tests that finished are in RMTBPERF.LOG.",
                            "RMTITLE speed test", MB_OK | MB_ICONEXCLAMATION);
    else         MessageBox(NULL, "The speed test finished successfully. Your settings have been put back.\n\n"
                                  "The timings are in RMTBPERF.LOG in the RMTITLE folder.",
                            "RMTITLE speed test", MB_OK | MB_ICONINFORMATION);
    return 0;
}
