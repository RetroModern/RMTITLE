/* ==========================================================================
   RMTBRUN.C  -  RMTITLE 0.20k  -  launcher / keeper for RMTB16.DLL
   Ideas by Ron Sutton, created by Claude.  MIT licence, see LICENSE.
   16-bit Windows program (Visual C++ 1.52, small model)

   GENERAL COMMENT
   RMTB16.DLL needs a program to load it and keep it alive. That is this
   program. It shows up as a small minimised icon ("RMTITLE") at the bottom
   of the screen. While it runs, title bars have gradients. Close it (icon ->
   Close, or run  RMTBRUN /QUIT ) to put the normal flat title bars back.

   Command line switches (File > Run in Program Manager):
     RMTBRUN            start (does nothing if already running)
     RMTBRUN /QUIT      stop the running copy and restore normal title bars
     RMTBRUN /RELOAD    re-read RMTHEME.INI in the running copy (new colours)
     RMTBRUN /SILENT    start without the "now running" message box

   DUMB EXPLANATION
   The DLL is the clever part, but a DLL cannot run by itself. This little
   program is like the caretaker: it switches the DLL on, sits quietly as an
   icon, and switches it off again when you close it.
   ========================================================================== */

#include <windows.h>

static char szClass[] = "RMTBRunClass";
static char szTitle[] = "RMTITLE";

static HINSTANCE g_hInst;
static HINSTANCE g_hDll = 0;                 /* the loaded RMTB16.DLL        */
static int (FAR PASCAL *g_pInstall)(void);   /* RMTB_Install                 */
static int (FAR PASCAL *g_pUninstall)(void); /* RMTB_Uninstall               */
static void (FAR PASCAL *g_pReload)(void);   /* RMTB_Reload                  */
static void (FAR PASCAL *g_pSetTick)(HWND);  /* RMTB_SetTickWindow (0.11)    */
static void (FAR PASCAL *g_pFrame)(void);    /* RMTB_ShimmerFrame  (0.11)    */

#define WM_RMTB_RELOAD (WM_USER + 1)

/* ---- 0.12: the bundled modern fonts -------------------------------------------------
   GENERAL COMMENT
   The FONTS folder next to this program holds four modern font families (RM Clear, RM Round,
   RM Wide, RM Serif - see docs\FONT_LICENCES). When RMTBRUN starts it makes each font known
   to Windows for the session (CreateScalableFontResource builds a small .FOT file,
   AddFontResource loads it) so every program - including RMTBCFG's font list - can
   use them. They are removed again when RMTBRUN closes; nothing is installed permanently.
   Switch off with LoadFonts=0 in RMTHEME.INI.
   DUMB EXPLANATION
   Like lending Windows a box of extra fonts while RMTITLE is running, and taking it back
   when RMTITLE stops. */
static char *g_fontFiles[12] = { "RMCLEAR", "RMCLEARB", "RMCLEARI", "RMCLEARZ", "RMROUND", "RMROUNDB",
                                 "RMWIDE", "RMWIDEB", "RMSERIF", "RMSERIFB", "RMSERIFI", "RMSERIFZ" };
static int   g_fontLoaded[12];
static char  g_exeDir[160];                  /* folder this program lives in (ends with a backslash) */

static void FontPath(char *out, int i, const char *ext)   /* e.g. C:\RMTITLE\FONTS\RMCLEAR.FOT */
{
    lstrcpy(out, g_exeDir); lstrcat(out, "FONTS\\"); lstrcat(out, g_fontFiles[i]); lstrcat(out, ext);
}

static void LoadBundledFonts(HINSTANCE hInst)
{
    char ini[180], ttf[200], fot[200];
    OFSTRUCT of;
    int n, i, any = 0;

    n = GetModuleFileName(hInst, g_exeDir, sizeof(g_exeDir) - 12);
    for (i = n - 1; i >= 0; i--) if (g_exeDir[i] == '\\' || g_exeDir[i] == ':') break;
    g_exeDir[i + 1] = 0;
    lstrcpy(ini, g_exeDir); lstrcat(ini, "RMTHEME.INI");
    if (!GetPrivateProfileInt("TitleBar", "LoadFonts", 1, ini)) return;
    for (i = 0; i < 12; i++) {
        FontPath(ttf, i, ".TTF");
        FontPath(fot, i, ".FOT");
        if (OpenFile(ttf, &of, OF_EXIST) == HFILE_ERROR) continue;          /* font file missing: skip */
        /* 0.20a: always make a fresh .FOT. It has this folder's name written inside it, so an old one goes wrong if
           the RMTITLE folder was copied or renamed: Windows lists the font but cannot find it.
           DUMB: the .FOT is a note saying where the font lives. Write a new note each time, in case we moved house. */
        RemoveFontResource(fot);                                            /* left over if RMTBRUN crashed */
        if (OpenFile(fot, &of, OF_EXIST) != HFILE_ERROR) OpenFile(fot, &of, OF_DELETE);
        /* 0.20d: THE FIX FOR THE BLOCKY FONTS. Give the WHOLE path of the .TTF here, and no separate folder. Before, we
           gave the bare name and the folder separately. Windows then writes only the bare name into the .FOT and looks
           for the font in WINDOWS\SYSTEM, where it is not - so the font was listed but could not be drawn.
           DUMB: we wrote "it's at number 5" on the note but forgot the street. Now the whole address is on it. */
        CreateScalableFontResource(0, fot, ttf, NULL);
        if (AddFontResource(fot)) { g_fontLoaded[i] = 1; any = 1; }
    }
    if (any) SendMessage((HWND)0xFFFF, WM_FONTCHANGE, 0, 0L);                /* tell every program */
}

static void UnloadBundledFonts(void)
{
    char fot[200];
    int i, any = 0;
    for (i = 0; i < 12; i++)
        if (g_fontLoaded[i]) {
            FontPath(fot, i, ".FOT");
            RemoveFontResource(fot);
            g_fontLoaded[i] = 0; any = 1;
        }
    if (any) SendMessage((HWND)0xFFFF, WM_FONTCHANGE, 0, 0L);
}
#define WM_RMTB_TICK   (WM_USER + 2)   /* 0.11: the DLL's fast clock: time for the next shimmer picture */

long FAR PASCAL _export RunWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* Case-insensitive "does the command line contain this switch?" check.
   DUMB: "look for the word /QUIT anywhere in what the user typed." */
static BOOL HasSwitch(LPSTR cmd, LPSTR sw)
{
    int i, j;
    char a, b;
    for (i = 0; cmd[i]; i++) {
        for (j = 0; sw[j]; j++) {
            a = cmd[i + j]; b = sw[j];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) break;
        }
        if (!sw[j]) return TRUE;
    }
    return FALSE;
}

/* The little window's message handler. */
long FAR PASCAL _export RunWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;
    HDC dc;
    int left;

    switch (msg) {
    case WM_PAINT:                            /* only seen if the icon is restored */
        dc = BeginPaint(hwnd, &ps);
        TextOut(dc, 8, 8, "Gradient title bars are active.", 31);
        TextOut(dc, 8, 28, "Close this window to switch them off.", 37);
        EndPaint(hwnd, &ps);
        return 0L;

    case WM_RMTB_RELOAD:                      /* /RELOAD from a second copy */
        if (g_pReload) g_pReload();
        return 0L;

    case WM_RMTB_TICK:                        /* 0.11: draw the next picture of the border shimmer */
        if (g_pFrame) g_pFrame();
        return 0L;

    case WM_CLOSE:
        /* Hand every window back to its own title bar code. If some program
           put its own hook on top of ours we cannot safely unload yet. */
        left = g_pUninstall ? g_pUninstall() : 0;
        if (left > 0) {
            MessageBox(hwnd,
                "Some programs have changed their windows on top of RMTITLE, "
                "so it cannot be switched off safely.\n\n"
                "Close those programs (or restart Windows) and try again.",
                szTitle, MB_OK | MB_ICONEXCLAMATION);
            return 0L;                        /* stay running, gradients now off */
        }
        DestroyWindow(hwnd);
        return 0L;

    case WM_DESTROY:
        /* 0.2 FIX: do NOT unload the DLL here. We are still inside a chain of
           calls that can pass through the DLL's code; removing it now made
           Windows return into deleted code (General Protection Fault).
           The DLL is unloaded in WinMain, after the message loop has ended.
           DUMB: don't demolish the building while someone is still walking
           out of it - wait until everyone has left, then lock up. */
        PostQuitMessage(0);
        return 0L;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

int PASCAL WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow)
{
    WNDCLASS wc;
    HWND hwnd, other;
    MSG msg;

    nShow = nShow; g_hInst = hInst;

    /* Is a copy already running? */
    other = FindWindow(szClass, NULL);
    if (HasSwitch(lpCmd, "/QUIT")) {
        if (other) PostMessage(other, WM_CLOSE, 0, 0L);
        return 0;
    }
    if (HasSwitch(lpCmd, "/RELOAD")) {
        if (other) PostMessage(other, WM_RMTB_RELOAD, 0, 0L);
        return 0;
    }
    if (other) {
        MessageBox(NULL, "RMTITLE is already running.\n\nUse RMTBRUN /QUIT to stop it.",
                   szTitle, MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    if (!hPrev) {
        wc.style         = 0;
        wc.lpfnWndProc   = RunWndProc;
        wc.cbClsExtra    = 0;
        wc.cbWndExtra    = 0;
        wc.hInstance     = hInst;
        wc.hIcon         = LoadIcon(NULL, IDI_APPLICATION);
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszMenuName  = NULL;
        wc.lpszClassName = szClass;
        if (!RegisterClass(&wc)) return 0;
    }

    /* Load the helper DLL and look up its three functions. */
    g_hDll = LoadLibrary("RMTB16.DLL");
    if ((UINT)g_hDll < HINSTANCE_ERROR) {
        g_hDll = 0;
        MessageBox(NULL, "Could not load RMTB16.DLL.\n\nIt must be in the same folder "
                   "as RMTBRUN.EXE (or on the PATH).", szTitle, MB_OK | MB_ICONSTOP);
        return 0;
    }
    g_pInstall   = (int (FAR PASCAL *)(void))  GetProcAddress(g_hDll, "RMTB_Install");
    g_pUninstall = (int (FAR PASCAL *)(void))  GetProcAddress(g_hDll, "RMTB_Uninstall");
    g_pReload    = (void (FAR PASCAL *)(void)) GetProcAddress(g_hDll, "RMTB_Reload");
    g_pSetTick   = (void (FAR PASCAL *)(HWND)) GetProcAddress(g_hDll, "RMTB_SetTickWindow");   /* optional */
    g_pFrame     = (void (FAR PASCAL *)(void)) GetProcAddress(g_hDll, "RMTB_ShimmerFrame");     /* optional */
    if (!g_pInstall || !g_pUninstall || !g_pReload) {
        MessageBox(NULL, "RMTB16.DLL is the wrong version (missing functions).",
                   szTitle, MB_OK | MB_ICONSTOP);
        FreeLibrary(g_hDll);
        return 0;
    }

    /* The caretaker window, shown only as a minimised icon. */
    hwnd = CreateWindow(szClass, szTitle, WS_OVERLAPPEDWINDOW,
                        CW_USEDEFAULT, 0, 300, 100, NULL, NULL, hInst, NULL);
    if (!hwnd) { FreeLibrary(g_hDll); return 0; }
    ShowWindow(hwnd, SW_SHOWMINNOACTIVE);
    UpdateWindow(hwnd);

    if (g_pSetTick) g_pSetTick(hwnd);        /* tell the DLL where to send its fast-clock messages */
    LoadBundledFonts(hInst);                 /* 0.12: lend Windows the bundled modern fonts */
    if (!g_pInstall()) {
        MessageBox(NULL, "Could not install the title bar hook.", szTitle, MB_OK | MB_ICONSTOP);
        DestroyWindow(hwnd);
        FreeLibrary(g_hDll);
        return 0;
    }

    if (!HasSwitch(lpCmd, "/SILENT"))
        MessageBox(NULL, "Gradient title bars are now ON.\n\n"
                   "To switch them off, close the RMTITLE icon or run RMTBRUN /QUIT.",
                   szTitle, MB_OK | MB_ICONINFORMATION);

    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    UnloadBundledFonts();                    /* 0.12: take the bundled fonts back */

    /* Everything has finished running - now it is safe to unload the DLL. */
    if (g_hDll) { FreeLibrary(g_hDll); g_hDll = 0; }
    return msg.wParam;
}
