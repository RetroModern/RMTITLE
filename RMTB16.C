/* ==========================================================================
   RMTB16.C  -  RMTITLE 0.20k  -  16-bit gradient title bar helper DLL
   Ideas by Ron Sutton, created by Claude.  MIT licence, see LICENSE.
   Part of the RM32 / RMTHEME family (Windows 3.1x, Visual C++ 1.52, 16-bit)

   GENERAL COMMENT
   Windows 3.1 draws every title bar itself in a flat colour. This DLL is
   loaded into Windows by RMTBRUN.EXE and does three jobs:
     1. Installs a "CBT hook" so it is told whenever ANY program creates a
        window (and whenever a window is activated).
     2. "Subclasses" every window that has a title bar: it puts its own small
        window procedure (RMTB_SubProc) in front of the program's own one.
        Every message first goes to the program's normal code (so nothing
        about the program changes), and AFTER that, for the few messages that
        make Windows redraw a title bar, we paint a left-to-right colour
        gradient over the flat bar and write the title text on top.
     3. Reads the two colours for ACTIVE and INACTIVE windows from
        RMTHEME.INI (same folder as this DLL).
   It must be a 16-bit DLL because Windows 3.1 itself is 16-bit: hooks and
   window procedures that other programs run through have to be 16-bit code.

   DUMB EXPLANATION
   Imagine every window in Windows has a doorman who answers questions like
   "please redraw your title bar". We quietly hire a second doorman who stands
   in front of every first doorman. The first one does his normal job, then
   ours steps in and paints over the title bar with a nicer picture. We never
   change what the program does - we only repaint the stripe at the top.

   IMPORTANT SAFETY NOTES
   - This code runs INSIDE every program. A bug here can crash everything, so
     it is deliberately small and defensive: if anything looks odd it does
     nothing and lets the normal title bar stay.
   - NOT compiled with VC++ 1.52 and NOT run on Windows 3.11 when written.
   ========================================================================== */

#include <windows.h>
#include "RMTB.H"

static int RMTB_Light(void);                /* 0.20: TRUE when this computer is slow (or Performance=light): no glass, no full drag, no menu animation */

/* ---- Constants some older windows.h versions may not define --------------- */
#ifndef HCBT_CREATEWND
#define HCBT_CREATEWND 3
#endif
#ifndef HCBT_ACTIVATE
#define HCBT_ACTIVATE 5
#endif
#ifndef WH_CBT
#define WH_CBT 5
#endif
#ifndef HCBT_SETFOCUS
#define HCBT_SETFOCUS 9
#endif
#ifndef WM_MDIGETACTIVE
#define WM_MDIGETACTIVE 0x0229
#endif
#ifndef HFILE_ERROR
#define HFILE_ERROR (-1)
#endif

/* The structure Windows hands to a CBT hook when a window is being created.
   Defined here ourselves so we do not depend on the header's spelling.
   DUMB: "a little envelope that tells us about the window being born." */
typedef struct {
    CREATESTRUCT FAR *lpcs;
    HWND hwndInsertAfter;
} RMTB_CBTCREATE;

/* ---- How many windows we can theme at once ------------------------------ */
#define RMTB_MAX_WINDOWS 160

/* One row of our "windows we have taken over" notebook.
   hwnd   = which window (0 = row unused)
   orig   = the program's own window procedure, which we must always call
   active = does Windows currently consider this window active (focused)? */
typedef struct {
    HWND   hwnd;
    FARPROC orig;
    BOOL   active;
    BOOL   hasMin, hasMax;        /* 0.6: do we know where the min/max buttons are?  */
    RECT   rcMin, rcMax;          /* 0.6: their places (window coordinates)          */
    BOOL   hasBar;                /* 0.12: do we know where the title bar is?        */
    int    barL, barT, barW, barH;/* 0.12: the painted bar (window coordinates)      */
    HBITMAP clean;                /* 0.12: a clean copy of the bar during a bar-shimmer sweep */
    HGLOBAL gMem;                 /* 0.13: the blurred glass picture (half width, top-down, blue-green-red) */
    BYTE FAR *gBits;              /* 0.13: ... locked */
    int    gW, gH, gS;            /* 0.14: size of the glass band picture; gS = how many window pixels one picture pixel stands for */
    int    gNL, gNR, gNB, gFw;    /* 0.14: number of colour chunks along the left / right / bottom frame, and the frame thickness */
    BOOL   gValid;                /* 0.13: is it usable? */
    BOOL   gStale;                /* 0.18: a window behind this one has changed since: the picture may be out of date */
    int    gC0, gL0, gB0;         /* 0.18: the screen-aligned grid: first picture column, first left/right border chunk, first bottom chunk */
    RECT   rcSys;                 /* 0.15: the system-menu box (window coordinates) */
    BOOL   hasSys;
    int    btnW;                  /* 0.15: width of a title bar button */
    int    hov, hovIdx;           /* 0.15: what is lit by the mouse: 0 nothing, 1 system box, 2 min, 3 max, 4 menu item (hovIdx) */
} RMTB_ENTRY;

/* ---- Global data (a Windows 3.x DLL has exactly ONE copy of these, shared
        by every program - handy here, that is what we want) ---------------- */
static HINSTANCE g_hInst = 0;           /* this DLL's own instance handle     */
static HHOOK     g_hHook = 0;           /* our CBT hook, 0 = not installed    */
static BOOL      g_enabled = FALSE;     /* TRUE = paint gradients             */
static int       g_depth = 0;           /* 0.2: how many of OUR window procedures
                                           are running right now (see SubProc)  */
static RMTB_ENTRY g_tab[RMTB_MAX_WINDOWS]; /* the notebook                    */
static char      g_iniPath[144];        /* full path of RMTHEME.INI           */
static char      g_logPath[144];        /* full path of RMTITLE.LOG (debug)   */
static char      g_perfPath[144];       /* 0.16: full path of RMTBPERF.LOG (timings) */
static int       g_debug = 0;           /* 0.3: 0 off, 1 log attaches, 2 + paint skips */

/* The look of each kind of title bar: index 0 = INACTIVE window, 1 = ACTIVE.
   (0.4: replaces the separate colour variables of 0.3; see RMTB.H.)
   DUMB: "two filled-in forms: one for windows without focus, one with." */
static RMTB_LOOK g_look[2];
static int      g_probeMode = 2;        /* 0 geometry only, 1 strict, 2 smart */

/* ---- Forward declarations (the exported ones are listed in RMTB16.DEF) --- */
LRESULT CALLBACK _export RMTB_SubProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
LRESULT CALLBACK _export RMTB_CbtHook(int code, WPARAM wp, LPARAM lp);
BOOL    CALLBACK _export RMTB_EnumProc(HWND hwnd, LPARAM lp);

/* ==========================================================================
   Notebook helpers
   ========================================================================== */

/* Find the notebook row for a window, or NULL if we have not taken it over.
   DUMB: "look through the notebook for this window's name." */
static RMTB_ENTRY *RMTB_Find(HWND h)
{
    int i;
    if (!h) return NULL;
    for (i = 0; i < RMTB_MAX_WINDOWS; i++)
        if (g_tab[i].hwnd == h) return &g_tab[i];
    return NULL;
}

/* ==========================================================================
   0.3: Optional debug log (RMTITLE.LOG, same folder as the DLL)

   GENERAL COMMENT
   Switched on with Debug=1 (or 2) in RMTHEME.INI. Each line says what the
   helper decided about one window: the window handle, its class name and a
   result code. It uses only Windows' own file calls (no C library). Off by
   default, so normal use never writes a file.
   DUMB EXPLANATION
   A diary the helper can keep when we are hunting a problem. If a window does
   not get a gradient, the diary tells us whether it was never noticed, was
   noticed but refused, or was skipped on purpose - and why.
   ========================================================================== */

/* Append text to a line buffer (never past the end). */
static int RMTB_PutStr(char *buf, int pos, int cap, const char *s)
{
    while (*s && pos < cap - 1) { buf[pos] = *s; pos++; s++; }
    return pos;
}

/* Append a number in decimal (base 10) or hexadecimal (base 16). */
static int RMTB_PutNum(char *buf, int pos, int cap, unsigned long v, int base)
{
    char tmp[12]; int n = 0, d;
    if (v == 0UL) { tmp[n] = '0'; n++; }
    while (v != 0UL && n < 11) {
        d = (int)(v % (unsigned long)base);
        tmp[n] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
        n++; v /= (unsigned long)base;
    }
    while (n > 0 && pos < cap - 1) { n--; buf[pos] = tmp[n]; pos++; }
    return pos;
}

/* Write one diary line if debugging is on at this level. */
static void RMTB_Log(int level, const char *tag, HWND h, long code)
{
    char line[128], cls[24];
    int n = 0, f;
    if (g_debug < level || !g_logPath[0]) return;
    cls[0] = 0;
    if (h) GetClassName(h, cls, sizeof(cls));
    n = RMTB_PutStr(line, n, 124, tag);
    n = RMTB_PutStr(line, n, 124, " hwnd=");
    n = RMTB_PutNum(line, n, 124, (unsigned long)h, 16);
    n = RMTB_PutStr(line, n, 124, " code=");
    n = RMTB_PutNum(line, n, 124, (unsigned long)code, 10);
    n = RMTB_PutStr(line, n, 124, " class=");
    n = RMTB_PutStr(line, n, 124, cls);
    line[n] = '\r'; n++; line[n] = '\n'; n++;
    f = _lopen(g_logPath, OF_WRITE | OF_SHARE_DENY_NONE);
    if (f == HFILE_ERROR) f = _lcreat(g_logPath, 0);
    if (f == HFILE_ERROR) return;
    _llseek(f, 0L, 2);
    _lwrite(f, line, n);
    _lclose(f);
}

/* Note why the painter skipped a window (level 2 only). */
static void RMTB_Skip(HWND h, int why) { RMTB_Log(2, "skip", h, why); }

/* ==========================================================================
   Reading RMTHEME.INI
   ========================================================================== */

/* Turn text like "10,36,106" into a colour. Returns TRUE if it was valid.
   (Hand-written because we avoid the C library inside this DLL.)
   DUMB: "read three numbers separated by commas: red, green, blue." */
static BOOL RMTB_ParseRGB(const char *s, COLORREF *out)
{
    int v[3];
    int i, n;
    for (i = 0; i < 3; i++) {
        while (*s == ' ') s++;
        if (*s < '0' || *s > '9') return FALSE;
        n = 0;
        while (*s >= '0' && *s <= '9') { n = n * 10 + (*s - '0'); if (n > 255) n = 255; s++; }
        v[i] = n;
        while (*s == ' ') s++;
        if (i < 2) { if (*s != ',') return FALSE; s++; }
    }
    *out = RGB(v[0], v[1], v[2]);
    return TRUE;
}

/* Read one colour from the INI file at 'path'. Returns TRUE (and sets *dest)
   only if the key exists and is valid. */
static BOOL RMTB_ReadColourFrom(const char *path, const char *key, COLORREF *dest)
{
    char buf[32];
    COLORREF c;
    GetPrivateProfileString("TitleBar", key, "", buf, sizeof(buf), path);
    if (buf[0] && RMTB_ParseRGB(buf, &c)) { *dest = c; return TRUE; }
    return FALSE;
}

/* The colour half way between two colours. Used for the glow colour when the
   INI does not give one. DUMB: "mix two paints 50/50." */
static COLORREF RMTB_Average(COLORREF a, COLORREF b)
{
    return RGB((GetRValue(a) + GetRValue(b)) / 2,
               (GetGValue(a) + GetGValue(b)) / 2,
               (GetBValue(a) + GetBValue(b)) / 2);
}

/* Read every setting from the INI file at 'path' into two looks
   (looks[0] = inactive, looks[1] = active) and the three global switches.
   Anything missing gets the built-in default (the Windows 2000 / 0.3 look).

   GENERAL COMMENT
   Shared by the DLL (reading RMTHEME.INI itself) and by RMTBCFG.EXE (through
   RMTB_LoadLooks) so both always understand the file in exactly the same way.
   DUMB EXPLANATION
   "Read the settings file and fill in the two forms. If a box on the form was
   left empty in the file, write in a sensible standard answer."  */
static void RMTB_ParseIni(const char *path, RMTB_LOOK *looks, int *enabled, int *probe, int *debug)
{
    char buf[40], key[24];
    int st, style, steps, align, gloss, sheen, midpos, shadow, bold, render, tsize, buttons, italic, smooth, rounded, slim, shimmer, shimtime, roundtop, btnstyle, sysmatch, perfmode, noise, menuanim, animms, glasssrc, glow, aero, quiet, perflog, dragms, glassshine, barstyle, hover, hovermenu, hoverbtn, fulldrag, glass, glassop, glassblur, barshim, barshimtime, menustyle, menusize, menusmooth;
    char menufont[32];
    COLORREF mb0, mb1, mtext, mpop, mhi;
    char font[32];
    BOOL haveMid;
    RMTB_LOOK *lk;

    /* ---- settings shared by active and inactive ---- */
    GetPrivateProfileString("TitleBar", "Style", "Legacy", buf, sizeof(buf), path);
    style = (buf[0] == 'G' || buf[0] == 'g' || buf[0] == '1') ? RMTB_STYLE_GLOSSY : RMTB_STYLE_LEGACY;

    steps = GetPrivateProfileInt("TitleBar", "Steps", 64, path);
    if (steps < 2) steps = 2;
    if (steps > 256) steps = 256;
    align = GetPrivateProfileInt("TitleBar", "TextAlign", 0, path) ? 1 : 0;
    gloss = GetPrivateProfileInt("TitleBar", "Gloss", 100, path);
    if (gloss < 0) gloss = 0;
    if (gloss > 200) gloss = 200;
    sheen = GetPrivateProfileInt("TitleBar", "Sheen", 1, path) ? 1 : 0;
    midpos = GetPrivateProfileInt("TitleBar", "MidPos", 55, path);
    if (midpos < 10) midpos = 10;
    if (midpos > 90) midpos = 90;
    shadow = GetPrivateProfileInt("TitleBar", "TextShadow", style == RMTB_STYLE_GLOSSY ? 1 : 0, path) ? 1 : 0;
    bold = GetPrivateProfileInt("TitleBar", "TitleBold", style == RMTB_STYLE_GLOSSY ? 1 : 0, path) ? 1 : 0;

    /* Title font: "?" means "not in the file": glossy uses Arial, legacy uses
       the system font exactly as 0.3 did. "System" also means the system font. */
    GetPrivateProfileString("TitleBar", "TitleFont", "?", font, sizeof(font), path);
    if (font[0] == '?' ) lstrcpy(font, style == RMTB_STYLE_GLOSSY ? "Arial" : "");
    else if (lstrcmpi(font, "System") == 0) font[0] = 0;

    render = GetPrivateProfileInt("TitleBar", "GlossRender", 0, path);
    if (render < 0 || render > 3) render = 0;
    tsize = GetPrivateProfileInt("TitleBar", "TitleSize", 72, path);   /* 0.5: text height, % of bar */
    if (tsize < 40) tsize = 40;
    if (tsize > 95) tsize = 95;
    italic = GetPrivateProfileInt("TitleBar", "TitleItalic", 0, path) ? 1 : 0;   /* 0.6 */
    smooth = GetPrivateProfileInt("TitleBar", "TextSmooth", 0, path);              /* 0.6: 0 = off */
    if (smooth < 2) smooth = 0;
    if (smooth > 4) smooth = 4;
    rounded = GetPrivateProfileInt("TitleBar", "RoundCorners", 0, path);       /* 0.6: 0 = square */
    if (rounded < 0) rounded = 0;
    if (rounded > 12) rounded = 12;
    /* 0.9: FrameStyle 0 = Windows frames, 1 = slim, 2 = glass. Older files used SlimFrames=0/1. */
    slim = GetPrivateProfileInt("TitleBar", "FrameStyle", -1, path);
    if (slim < 0 || slim > 3)
        slim = GetPrivateProfileInt("TitleBar", "SlimFrames", style == RMTB_STYLE_GLOSSY ? 2 : 0, path);
    if (slim < 0) slim = 0;
    if (slim > 3) slim = 3;
    shimmer = GetPrivateProfileInt("TitleBar", "Shimmer", 0, path);            /* 0.10 */
    if (shimmer < 0) shimmer = 0;
    if (shimmer > 3) shimmer = 3;
    shimtime = GetPrivateProfileInt("TitleBar", "ShimmerTime", 2400, path);
    if (shimtime < 800) shimtime = 800;
    if (shimtime > 9000) shimtime = 9000;
    roundtop = GetPrivateProfileInt("TitleBar", "RoundTopOnly", 0, path) ? 1 : 0;       /* 0.11 */
    btnstyle = GetPrivateProfileInt("TitleBar", "ButtonStyle", 0, path);
    if (btnstyle < 0 || btnstyle > 3) btnstyle = 0;
    sysmatch = GetPrivateProfileInt("TitleBar", "MatchSysColours", 0, path) ? 1 : 0;
    fulldrag = GetPrivateProfileInt("TitleBar", "FullDrag", 0, path) ? 1 : 0;          /* 0.14 */
    glass = GetPrivateProfileInt("TitleBar", "GlassBar", 0, path) ? 1 : 0;              /* 0.13 */
    glassop = GetPrivateProfileInt("TitleBar", "GlassOpacity", 50, path);
    if (glassop < 20) glassop = 20;
    if (glassop > 100) glassop = 100;
    glassblur = GetPrivateProfileInt("TitleBar", "GlassLevel", 4, path);              /* 0.15: 1 light .. 8 heavy; 4 = Vista / 7 style */
    if (glassblur < 1) glassblur = 1;
    if (glassblur > 8) glassblur = 8;
    glasssrc = GetPrivateProfileInt("TitleBar", "GlassSource", 0, path) ? 1 : 0;       /* 0.18 */
    glow = GetPrivateProfileInt("TitleBar", "TextGlow", 0, path) ? 1 : 0;
    aero = GetPrivateProfileInt("TitleBar", "AeroFrame", 0, path) ? 1 : 0;
    perfmode = GetPrivateProfileInt("TitleBar", "Performance", 0, path);               /* 0.20 */
    if (perfmode < 0 || perfmode > 2) perfmode = 0;
    noise = GetPrivateProfileInt("TitleBar", "GlassNoise", 0, path) ? 1 : 0;
    menuanim = GetPrivateProfileInt("TitleBar", "MenuAnim", 0, path);
    if (menuanim < 0 || menuanim > 3) menuanim = 0;
    animms = GetPrivateProfileInt("TitleBar", "MenuAnimMs", 140, path);
    if (animms < 40) animms = 40;
    if (animms > 600) animms = 600;
    quiet = GetPrivateProfileInt("TitleBar", "QuietPaint", 1, path) ? 1 : 0;           /* 0.17 */
    perflog = GetPrivateProfileInt("TitleBar", "PerfLog", 0, path) ? 1 : 0;           /* 0.16 */
    dragms = GetPrivateProfileInt("TitleBar", "DragFrameMs", 16, path);
    if (dragms < 0) dragms = 0;
    if (dragms > 100) dragms = 100;
    glassshine = GetPrivateProfileInt("TitleBar", "GlassShine", 0, path) ? 1 : 0;
    barstyle = GetPrivateProfileInt("TitleBar", "BarShimmerStyle", 0, path);
    if (barstyle < 0 || barstyle > 4) barstyle = 0;
    hover = GetPrivateProfileInt("TitleBar", "HoverStyle", 1, path);
    if (hover < 0 || hover > 3) hover = 1;
    hovermenu = GetPrivateProfileInt("TitleBar", "HoverMenus", 1, path) ? 1 : 0;
    hoverbtn = GetPrivateProfileInt("TitleBar", "HoverButtons", 1, path) ? 1 : 0;
    barshim = GetPrivateProfileInt("TitleBar", "BarShimmer", 0, path);                 /* 0.12 */
    if (barshim < 0) barshim = 0;
    if (barshim > 3) barshim = 3;
    barshimtime = GetPrivateProfileInt("TitleBar", "BarShimmerTime", 2400, path);
    if (barshimtime < 800) barshimtime = 800;
    if (barshimtime > 9000) barshimtime = 9000;
    /* menus (0.12) */
    menustyle = GetPrivateProfileInt("TitleBar", "MenuStyle", 0, path);
    if (menustyle < 0 || menustyle > 2) menustyle = 0;
    mb0 = RGB(92, 100, 114); mb1 = RGB(40, 46, 58);                                     /* graphite glossy */
    mtext = RGB(240, 244, 250); mpop = RGB(36, 42, 54); mhi = RGB(64, 150, 240);
    RMTB_ReadColourFrom(path, "MenuBarTop", &mb0);     RMTB_ReadColourFrom(path, "MenuBarBottom", &mb1);
    RMTB_ReadColourFrom(path, "MenuText", &mtext);     RMTB_ReadColourFrom(path, "MenuPopup", &mpop);
    RMTB_ReadColourFrom(path, "MenuHighlight", &mhi);
    menusize = GetPrivateProfileInt("TitleBar", "MenuSize", 13, path);
    if (menusize < 9) menusize = 9;
    if (menusize > 22) menusize = 22;
    menusmooth = GetPrivateProfileInt("TitleBar", "MenuSmooth", 1, path) ? 1 : 0;
    GetPrivateProfileString("TitleBar", "MenuFont", "", menufont, sizeof(menufont), path);
    buttons = GetPrivateProfileInt("TitleBar", "GlossyButtons", style == RMTB_STYLE_GLOSSY ? 1 : 0, path) ? 1 : 0;
    *enabled = GetPrivateProfileInt("TitleBar", "Enabled", 1, path) ? 1 : 0;
    *probe   = GetPrivateProfileInt("TitleBar", "ProbeMode", 2, path);
    *debug   = GetPrivateProfileInt("TitleBar", "Debug", 0, path);

    /* ---- the two looks ---- */
    for (st = 0; st < 2; st++) {
        const char *pre = st ? "Active" : "Inactive";
        lk = &looks[st];
        if (st) { lk->left = RGB(10, 36, 106);   lk->right = RGB(166, 202, 240); lk->text = RGB(255, 255, 255); }
        else    { lk->left = RGB(128, 128, 128); lk->right = RGB(192, 192, 192); lk->text = RGB(212, 208, 200); }

        lstrcpy(key, pre); lstrcat(key, "Left");  RMTB_ReadColourFrom(path, key, &lk->left);
        lstrcpy(key, pre); lstrcat(key, "Right"); RMTB_ReadColourFrom(path, key, &lk->right);
        lstrcpy(key, pre); lstrcat(key, "Text");  RMTB_ReadColourFrom(path, key, &lk->text);
        lstrcpy(key, pre); lstrcat(key, "Mid");
        haveMid = RMTB_ReadColourFrom(path, key, &lk->mid);
        if (!haveMid) lk->mid = RMTB_Average(lk->left, lk->right);
        lk->frame = lk->left;                                      /* 0.12: flat frame colour: ActiveFrame / InactiveFrame */
        lstrcpy(key, pre); lstrcat(key, "Frame");  RMTB_ReadColourFrom(path, key, &lk->frame);

        lk->style = style;   lk->align = align;  lk->gloss = gloss;
        lk->sheen = sheen;   lk->midpos = midpos; lk->shadow = shadow;
        lk->steps = steps;   lk->bold = bold;
        lstrcpy(lk->font, font);
        lk->render = render;
        lk->tsize = tsize;
        lk->buttons = buttons;
        lk->italic = italic;
        lk->smooth = smooth;
        lk->rounded = rounded;
        lk->slim = slim;
        lk->shimmer = shimmer;
        lk->shimtime = shimtime;
        lk->roundtop = roundtop;
        lk->btnstyle = btnstyle;
        lk->sysmatch = sysmatch;
        lk->fulldrag = fulldrag;
        lk->glasssrc = glasssrc; lk->glow = glow; lk->aero = aero;
        lk->perfmode = perfmode; lk->noise = noise; lk->menuanim = menuanim; lk->animms = animms;
        lk->quiet = quiet; lk->perflog = perflog; lk->dragms = dragms;
        lk->glassshine = glassshine; lk->barstyle = barstyle; lk->hover = hover; lk->hovermenu = hovermenu; lk->hoverbtn = hoverbtn;
        lk->glass = glass;           lk->glassop = glassop;   lk->glassblur = glassblur;
        lk->barshim = barshim;       lk->barshimtime = barshimtime;
        lk->menustyle = menustyle;   lk->menubar0 = mb0;    lk->menubar1 = mb1;
        lk->menutext = mtext;        lk->menupopup = mpop;  lk->menuhi = mhi;
        lk->menusize = menusize;     lk->menusmooth = menusmooth;
        lstrcpy(lk->menufont, menufont);
    }
}

/* Load RMTHEME.INI into the DLL's own settings.
   DUMB: "read the settings file now." */
static void RMTB_ReadIni(void)
{
    int en;
    RMTB_ParseIni(g_iniPath, g_look, &en, &g_probeMode, &g_debug);
    g_enabled = en ? TRUE : FALSE;
}

/* ==========================================================================
   Painting the gradient
   ========================================================================== */

/* Work out where the flat title bar is inside the window, by LOOKING at the
   screen. Windows has just drawn the bar in the system caption colour, so we
   scan a few pixels for that colour. This copes with different frame sizes
   and refuses to touch programs that draw their own custom title bars.

   dc      = the window's drawing surface (0,0 = top-left corner of window)
   cap     = the system caption colour for this window state
   *top/*bottom/*left/*right = in: our best geometric guess, out: corrected
   Returns TRUE if the scan confirmed a normal flat caption bar.

   DUMB: "check the title bar really is where we think, by looking for its
   colour. If we find it, great, we use the real position."  */
static BOOL RMTB_Probe(HDC dc, COLORREF cap, int w, int h,
                       int *top, int *bottom, int *left, int *right)
{
    int x, y, t = -1, b = -1, yEnd, l, r;

    x = *left + 3;                       /* a column just inside the bar, left end */
    if (x >= *right) return FALSE;
    yEnd = *bottom + 6;
    if (yEnd > h) yEnd = h;
    for (y = 0; y < yEnd; y++) {
        if (GetPixel(dc, x, y) == cap) { if (t < 0) t = y; b = y; }
        else if (t >= 0) break;          /* the colour run ended */
    }
    if (t < 0) return FALSE;
    if (b - t < 8 || b - t > 40) return FALSE;     /* implausible height */
    if (t < *top - 3 || t > *top + 3) return FALSE; /* far from our guess */

    /* Horizontal extent: scan along the very first row of the bar, which has
       no text on it, from the left edge to the first caption-coloured pixel,
       and from the right edge to the last one. */
    l = -1;
    for (x = 0; x < w; x++) if (GetPixel(dc, x, t) == cap) { l = x; break; }
    r = -1;
    for (x = w - 1; x >= 0; x--) if (GetPixel(dc, x, t) == cap) { r = x + 1; break; }
    if (l < 0 || r < 0 || r <= l) return FALSE;
    if (l < *left - 3 || l > *left + 3) return FALSE;
    if (r < *right - 3 || r > *right + 3) return FALSE;

    *top = t; *bottom = b + 1; *left = l; *right = r;
    return TRUE;
}

/* ==========================================================================
   0.4: Drawing a title bar (shared by the real windows and the preview)

   GENERAL COMMENT
   Two ways to colour the bar:
     LEGACY - the 0.3 look: vertical strips of one colour each (left -> right).
     GLOSSY - the 0.4 look: a three-colour gradient (left -> glow -> right),
              lighter toward the top (gloss), darker toward the bottom, a thin
              bright line along the top edge and a darker one along the bottom,
              plus a soft white highlight around the glow position.
   Glossy is built one pixel row at a time in memory and handed to Windows with
   SetDIBitsToDevice (cheap and exact). If anything fails, or the bar is wider
   than 1280 pixels, it quietly falls back to LEGACY.

   DUMB EXPLANATION
   Legacy is like painting a plain coloured ribbon. Glossy is like painting the
   same ribbon and then adding a shiny reflection on its top half, a shadow
   underneath and a bright spot in the middle, one thin line at a time.
   ========================================================================== */

#define RMTB_MAX_W 1280                 /* widest bar we draw glossy (pixels) */

static BYTE g_row[RMTB_MAX_W * 3 + 4];  /* one row of pixels (blue,green,red) */
static BYTE g_cr[RMTB_MAX_W];           /* base colour of each column ...     */
static BYTE g_cg[RMTB_MAX_W];
static BYTE g_cb[RMTB_MAX_W];
static BITMAPINFOHEADER g_bih;          /* describes the one-row picture      */

/* a + (b-a) * t/256 : the colour a fraction of the way from a to b. */
static int RMTB_Lerp(int a, int b, long t256)
{
    return a + (int)(((long)(b - a) * t256) / 256L);
}

/* LEGACY drawing: vertical colour strips, same as 0.3. */
static void RMTB_RenderLegacy(HDC t, int ox, int oy, int bw, int bh, const RMTB_LOOK FAR *lk)
{
    int i, steps, x0, x1;
    RECT rc;
    HBRUSH hb;
    COLORREF c1 = lk->left, c2 = lk->right, col;

    steps = lk->steps;
    if (steps > bw) steps = bw;
    if (steps < 2) steps = 2;
    for (i = 0; i < steps; i++) {
        x0 = (int)((long)i * bw / steps);
        x1 = (int)((long)(i + 1) * bw / steps);
        if (x1 <= x0) continue;
        col = RGB(
            (int)(GetRValue(c1) + ((long)GetRValue(c2) - GetRValue(c1)) * i / (steps - 1)),
            (int)(GetGValue(c1) + ((long)GetGValue(c2) - GetGValue(c1)) * i / (steps - 1)),
            (int)(GetBValue(c1) + ((long)GetBValue(c2) - GetBValue(c1)) * i / (steps - 1)));
        hb = CreateSolidBrush(col);
        if (hb) {
            rc.left = ox + x0; rc.right = ox + x1; rc.top = oy; rc.bottom = oy + bh;
            FillRect(t, &rc, hb);
            DeleteObject(hb);
        }
    }
}

/* ---- GLOSSY drawing (0.4.1: two methods, chosen automatically) ----------

   GENERAL COMMENT
   0.4 drew glossy bars only by sending 24-bit pictures to the screen
   (SetDIBitsToDevice). Windows 3.1 only understands 24-bit pictures if the
   display driver does, and the common 16-colour and 256-colour drivers do not:
   they turned the picture into coloured noise. 0.4.1 therefore has two ways:
     DIB   - exact, one pixel row at a time. Used only on displays of 16-bit
             colour or more, and only after a one-pixel self-test succeeds.
     BANDS - for every display: the bar is cut into 6 horizontal bands and
             about 40 vertical strips, and each little rectangle is filled with
             its own colour using ordinary brushes (the same method the Legacy
             look uses, which works on every display). Coarser, but safe.
   RMTHEME.INI  GlossRender=0 auto (default), 1 force BANDS, 2 force DIB.

   DUMB EXPLANATION
   Method one hands Windows a finished photograph of the bar. Some screens
   cannot read that kind of photograph and show static instead. Method two is
   "paint by numbers": lots of small rectangles of colour, which every screen
   understands. The program first tries a tiny test photograph; if the screen
   reads it correctly it uses method one, otherwise method two.
   ----------------------------------------------------------------------- */

static int  g_pm, g_sw, g_midRow, g_den;   /* geometry of the bar being drawn  */
static int  g_dibState = -1;               /* rows method: -1 not tested, 0 unusable, 1 OK */
static int  g_dibBmpState = -1;            /* bitmap method: same meaning */
static int  g_bits = 0;                    /* display depth in bits (last seen) */
static int  g_method = 0;                  /* last glossy method: 1 rows, 2 bitmap, 3 bands, 4 legacy */

/* Work out, once per bar, the base colour of every column (left -> glow ->
   right) and a few measurements used by the shading.
   DUMB: "mix the paint for each column before we start." */
static void RMTB_GlossSetup(const RMTB_LOOK FAR *lk, int bw, int bh)
{
    int x;
    long tt;
    COLORREF L = lk->left, M = lk->mid, R = lk->right;

    g_pm = (int)((long)bw * lk->midpos / 100L);      /* where the glow sits (pixels) */
    if (g_pm < 1) g_pm = 1;
    if (g_pm > bw - 2) g_pm = bw - 2;
    for (x = 0; x < bw; x++) {
        if (x <= g_pm) {
            tt = (long)x * 256L / g_pm;
            g_cr[x] = (BYTE)RMTB_Lerp(GetRValue(L), GetRValue(M), tt);
            g_cg[x] = (BYTE)RMTB_Lerp(GetGValue(L), GetGValue(M), tt);
            g_cb[x] = (BYTE)RMTB_Lerp(GetBValue(L), GetBValue(M), tt);
        } else {
            tt = (long)(x - g_pm) * 256L / (long)(bw - 1 - g_pm);
            g_cr[x] = (BYTE)RMTB_Lerp(GetRValue(M), GetRValue(R), tt);
            g_cg[x] = (BYTE)RMTB_Lerp(GetGValue(M), GetGValue(R), tt);
            g_cb[x] = (BYTE)RMTB_Lerp(GetBValue(M), GetBValue(R), tt);
        }
    }
    g_midRow = (int)((long)bh * 55L / 100L);         /* gloss ends here, shade starts */
    if (g_midRow < 2) g_midRow = 2;
    g_den = bh - 1 - g_midRow;
    if (g_den < 1) g_den = 1;
    g_sw = bw / 3;                                   /* half-width of the soft highlight */
    if (g_sw < 8) g_sw = 8;
}

/* For one row: how much white to mix in (w), how much to darken (d, both out
   of 256) and how strongly the soft highlight shows (sy, out of 256).
   DUMB: "how shiny or shadowy is this particular line of the bar?" */
static void RMTB_RowParams(const RMTB_LOOK FAR *lk, int y, int bh, long *w, long *d, long *sy)
{
    long G = lk->gloss;
    if (y < g_midRow) {
        *w  = 72L - (72L - 18L) * y / g_midRow;      /* 72/256 white at the top -> 18/256 */
        *d  = 0L;
        *sy = 256L * (g_midRow - y) / g_midRow;
    } else {
        *w  = 0L;
        *d  = 64L * (y - g_midRow) / g_den;          /* 0 -> 64/256 darker toward the bottom */
        *sy = 0L;
    }
    if (y == 0)      *w += 40L;                      /* bright line along the top edge  */
    if (y == bh - 1) *d += 36L;                      /* dark line along the bottom edge */
    *w = *w * G / 100L;
    *d = *d * G / 100L;
    if (*d > 200L) *d = 200L;
}

/* The final colour of the pixel in column x of a row with parameters w,d,sy.
   DUMB: "take the paint for this spot, add the shine, add the shadow." */
static COLORREF RMTB_ShadePx(const RMTB_LOOK FAR *lk, int x, long w, long d, long sy)
{
    int r = g_cr[x], g = g_cg[x], b = g_cb[x], dx;
    long s, ww = w;

    if (lk->sheen && sy > 0L) {                      /* soft highlight around the glow */
        dx = x - g_pm; if (dx < 0) dx = -dx;
        if (dx < g_sw) {
            s = 256L - 256L * dx / g_sw;
            s = s * s / 256L;
            ww += s * sy / 256L * 60L / 256L;
        }
    }
    if (ww > 256L) ww = 256L;
    if (ww > 0L) {                                   /* mix toward white */
        r += (int)((long)(255 - r) * ww / 256L);
        g += (int)((long)(255 - g) * ww / 256L);
        b += (int)((long)(255 - b) * ww / 256L);
    }
    if (d > 0L) {                                    /* mix toward black */
        r = (int)((long)r * (256L - d) / 256L);
        g = (int)((long)g * (256L - d) / 256L);
        b = (int)((long)b * (256L - d) / 256L);
    }
    return RGB(r, g, b);
}

/* Are two colour values close enough to count as the same? */
static BOOL RMTB_Near(int a, int b)
{
    int d = a - b;
    if (d < 0) d = -d;
    return (d <= 24) ? TRUE : FALSE;
}

/* One-off self-test: does this display understand a 24-bit picture? We send a
   single known-colour pixel and read it back.
   DUMB: "show the screen one test dot and check it came out the right colour." */
static BOOL RMTB_DibWorks(HDC t, int ox, int oy)
{
    static BITMAPINFOHEADER bih;
    static BYTE px[4];
    COLORREF got;
    int depth;

    if (g_dibState >= 0) return g_dibState ? TRUE : FALSE;
    g_dibState = 0;

    depth = GetDeviceCaps(t, BITSPIXEL) * GetDeviceCaps(t, PLANES);
    if (depth < 15) { RMTB_Log(1, "dib-depth-low", 0, depth); return FALSE; }

    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = 1; bih.biHeight = 1; bih.biPlanes = 1; bih.biBitCount = 24;
    bih.biCompression = BI_RGB; bih.biSizeImage = 0;
    bih.biXPelsPerMeter = 0; bih.biYPelsPerMeter = 0; bih.biClrUsed = 0; bih.biClrImportant = 0;
    px[0] = 40; px[1] = 120; px[2] = 200; px[3] = 0;      /* blue, green, red */

    if (SetDIBitsToDevice(t, ox, oy, 1, 1, 0, 0, 0, 1, px,
                          (BITMAPINFO FAR *)&bih, DIB_RGB_COLORS) == 0) {
        RMTB_Log(1, "dib-test-failed", 0, 0);
        return FALSE;
    }
    got = GetPixel(t, ox, oy);
    if (RMTB_Near(GetRValue(got), 200) && RMTB_Near(GetGValue(got), 120) && RMTB_Near(GetBValue(got), 40))
        g_dibState = 1;
    RMTB_Log(1, "dib-test", 0, g_dibState);
    return g_dibState ? TRUE : FALSE;
}

/* ---- 0.13: glass (see the long note further down, "Glass behind the title bar") ----
   While a bar is being drawn, g_glE points at the window's glass picture (or is NULL).
   (g_glOx, g_glOy) = where the bar's top-left corner is inside the window; g_glOp = how much
   of the bar's own colour covers the glass (0..256). */
static RMTB_ENTRY *g_glE = 0;
static int g_glOx = 0, g_glOy = 0, g_glOp = 150;
static int g_glShine = 0, g_glBw = 1, g_glBh = 1, g_glNoise = 0;           /* 0.15: reflections on/off and the bar's size */

static int g_glWinX = 0, g_glWinY = 0;       /* 0.18: where the window being painted is on the SCREEN */
static BOOL g_glBack = FALSE;                /* 0.18: TRUE = the glass shows the desktop backdrop, FALSE = the window's own picture */
static HGLOBAL g_bdMem = 0;                  /* 0.18: the desktop backdrop: one small blurred picture of the whole desktop */
static BYTE FAR *g_bd = 0;
static int g_bdW = 0, g_bdH = 0, g_bdS = 12, g_bdState = 0;
static DWORD g_bdRetry = 0UL;                /* 0.20: after a failure, try again after this time */     /* size in cells, cell size in pixels, 0 = not built, 1 = ready, 2 = failed */

/* Division that rounds DOWN (also for negative numbers). */
static int RMTB_FDiv(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

/* The desktop backdrop at SCREEN position (sx, sy), smoothly blended between its cells. */
static COLORREF RMTB_BackAt(int sx, int sy)
{
    int x = sx - g_bdS / 2, y = sy - g_bdS / 2, cx, cy, cx1, cy1, fx, fy, c;
    long o00, o10, o01, o11;
    int v[3];
    cx = RMTB_FDiv(x, g_bdS); fx = (x - cx * g_bdS) * 256 / g_bdS;
    cy = RMTB_FDiv(y, g_bdS); fy = (y - cy * g_bdS) * 256 / g_bdS;
    cx1 = cx + 1; cy1 = cy + 1;
    if (cx < 0) cx = 0;   if (cx >= g_bdW) cx = g_bdW - 1;
    if (cx1 < 0) cx1 = 0; if (cx1 >= g_bdW) cx1 = g_bdW - 1;
    if (cy < 0) cy = 0;   if (cy >= g_bdH) cy = g_bdH - 1;
    if (cy1 < 0) cy1 = 0; if (cy1 >= g_bdH) cy1 = g_bdH - 1;
    o00 = ((long)cy * g_bdW + cx) * 3L;  o10 = ((long)cy * g_bdW + cx1) * 3L;
    o01 = ((long)cy1 * g_bdW + cx) * 3L; o11 = ((long)cy1 * g_bdW + cx1) * 3L;
    for (c = 0; c < 3; c++) {
        int top = RMTB_Lerp(g_bd[(unsigned)(o00 + c)], g_bd[(unsigned)(o10 + c)], (long)fx);
        int bot = RMTB_Lerp(g_bd[(unsigned)(o01 + c)], g_bd[(unsigned)(o11 + c)], (long)fx);
        v[c] = RMTB_Lerp(top, bot, (long)fy);
    }
    return RGB(v[2], v[1], v[0]);                               /* (the picture is stored blue, green, red) */
}

/* The glass colour behind the window position (wx, wy), whichever kind of glass is in use.
   Live glass: the window's own picture, which is laid out on the SCREEN's grid (so when the window moves,
   what is seen through the glass moves with the screen, not with the window) and blended smoothly
   between neighbouring cells. */
static COLORREF RMTB_GlassBase(int wx, int wy)
{
    const RMTB_ENTRY *e = g_glE;
    int sx, c, c1, f, gs;
    BYTE FAR *p;
    long o0, o1;

    if (g_glBack) return RMTB_BackAt(g_glWinX + wx, g_glWinY + wy);
    gs = e->gS;
    sx = g_glWinX + wx - gs / 2;
    c = RMTB_FDiv(sx, gs); f = (sx - c * gs) * 256 / gs;
    c -= e->gC0; c1 = c + 1;
    if (c < 0) c = 0;   if (c >= e->gW) c = e->gW - 1;
    if (c1 < 0) c1 = 0; if (c1 >= e->gW) c1 = e->gW - 1;
    if (wy < 0) wy = 0;
    if (wy >= e->gH) wy = e->gH - 1;
    p = e->gBits + (unsigned)((long)wy * e->gW * 3L);
    o0 = (long)c * 3L; o1 = (long)c1 * 3L;
    return RGB(RMTB_Lerp(p[(unsigned)(o0 + 2)], p[(unsigned)(o1 + 2)], (long)f),
               RMTB_Lerp(p[(unsigned)(o0 + 1)], p[(unsigned)(o1 + 1)], (long)f),
               RMTB_Lerp(p[(unsigned)o0], p[(unsigned)o1], (long)f));
}

/* Lay colour c over glass colour u: g_glOp/256 of c, the rest u. */
static COLORREF RMTB_GlassOver(COLORREF u, COLORREF c)
{
    return RGB(RMTB_Lerp(GetRValue(u), GetRValue(c), (long)g_glOp),
               RMTB_Lerp(GetGValue(u), GetGValue(c), (long)g_glOp),
               RMTB_Lerp(GetBValue(u), GetBValue(c), (long)g_glOp));
}

/* Aero-style reflection: two soft diagonal bands of light, strongest at the top of the bar.
   Returns how much to add to each colour channel (0..~30). */
static int RMTB_ShineAt(int x, int y)
{
    long t = (long)x * 256L / (long)g_glBw + (long)y * 5L, a, b;
    a = 22L - (t > 70L ? t - 70L : 70L - t) / 3L;   if (a < 0L) a = 0L;
    b = 12L - (t > 165L ? t - 165L : 165L - t) / 4L; if (b < 0L) b = 0L;
    return (int)((a + b) * (100L - (long)y * 55L / (long)g_glBh) / 100L);
}

/* 0.20: a fine grain, -5..+4, the same for the same screen position (so it does not shimmer as the window moves). */
static int RMTB_NoiseAt(int x, int y)
{
    unsigned h = (unsigned)(x * 25173U + y * 13849U + 11U);
    h ^= h >> 7; h = h * 9061U; h ^= h >> 5;
    return ((int)(h & 15U) - 8) * 5 / 8;
}

/* Lay the bar's colour c over the glass at bar pixel (x, y). DUMB: "tinted glass: some glass, some colour." */
static COLORREF RMTB_GlassMix(COLORREF c, int x, int y)
{
    COLORREF u = RMTB_GlassBase(g_glOx + x, g_glOy + y);
    int sh = g_glShine ? RMTB_ShineAt(x, y) : 0, rr, gg, bb;
    if (g_glNoise) sh += RMTB_NoiseAt(g_glWinX + g_glOx + x, g_glWinY + g_glOy + y);
    rr = RMTB_Lerp(GetRValue(u), GetRValue(c), (long)g_glOp) + sh;
    gg = RMTB_Lerp(GetGValue(u), GetGValue(c), (long)g_glOp) + sh;
    bb = RMTB_Lerp(GetBValue(u), GetBValue(c), (long)g_glOp) + sh;
    return RGB(rr > 255 ? 255 : rr < 0 ? 0 : rr, gg > 255 ? 255 : gg < 0 ? 0 : gg, bb > 255 ? 255 : bb < 0 ? 0 : bb);
}

/* Method 1 - DIB: build each pixel row exactly and send it to the screen. */
static BOOL RMTB_RenderGlossyDib(HDC t, int ox, int oy, int bw, int bh, const RMTB_LOOK FAR *lk)
{
    int x, y;
    long w, d, sy;
    COLORREF c;

    g_bih.biSize          = sizeof(BITMAPINFOHEADER);
    g_bih.biWidth         = bw;
    g_bih.biHeight        = 1;
    g_bih.biPlanes        = 1;
    g_bih.biBitCount      = 24;
    g_bih.biCompression   = BI_RGB;
    g_bih.biSizeImage     = 0;
    g_bih.biXPelsPerMeter = 0;
    g_bih.biYPelsPerMeter = 0;
    g_bih.biClrUsed       = 0;
    g_bih.biClrImportant  = 0;

    for (y = 0; y < bh; y++) {
        RMTB_RowParams(lk, y, bh, &w, &d, &sy);
        for (x = 0; x < bw; x++) {
            c = RMTB_ShadePx(lk, x, w, d, sy);
            if (g_glE) c = RMTB_GlassMix(c, x, y);                   /* 0.13: glass behind the bar */
            g_row[3 * x]     = GetBValue(c);          /* DIB pixels are blue, green, red */
            g_row[3 * x + 1] = GetGValue(c);
            g_row[3 * x + 2] = GetRValue(c);
        }
        if (SetDIBitsToDevice(t, ox, oy + y, bw, 1, 0, 0, 0, 1,
                              g_row, (BITMAPINFO FAR *)&g_bih, DIB_RGB_COLORS) == 0)
            return FALSE;
    }
    return TRUE;
}

/* Method 2 - BANDS: 6 horizontal groups of rows x about 40 vertical strips,
   each rectangle filled with an ordinary solid brush (works on every display).
   DUMB: "paint by numbers." */
static BOOL RMTB_RenderGlossyBands(HDC t, int ox, int oy, int bw, int bh, const RMTB_LOOK FAR *lk)
{
    int e[7], k, gi, i, strips, x0, x1, xc, y0, y1, yc;
    long w, d, sy;
    RECT rc;
    HBRUSH hb;

    if (bh < 6) return FALSE;
    e[0] = 0; e[1] = 1;                              /* group 0 = the bright top line */
    for (k = 1; k <= 4; k++) e[1 + k] = 1 + (int)((long)(bh - 2) * k / 4L);
    e[6] = bh;                                       /* group 5 = the dark bottom line */
    e[5] = bh - 1;

    strips = bw / 8;
    if (strips < 8) strips = 8;
    if (strips > 48) strips = 48;
    if (strips > bw) strips = bw;

    for (gi = 0; gi < 6; gi++) {
        y0 = e[gi]; y1 = e[gi + 1];
        if (y1 <= y0) continue;
        yc = (y0 + y1) / 2;
        if (yc >= y1) yc = y1 - 1;
        RMTB_RowParams(lk, yc, bh, &w, &d, &sy);
        for (i = 0; i < strips; i++) {
            x0 = (int)((long)i * bw / strips);
            x1 = (int)((long)(i + 1) * bw / strips);
            if (x1 <= x0) continue;
            xc = (x0 + x1) / 2;
            hb = CreateSolidBrush(RMTB_ShadePx(lk, xc, w, d, sy));
            if (hb) {
                rc.left = ox + x0; rc.right = ox + x1; rc.top = oy + y0; rc.bottom = oy + y1;
                FillRect(t, &rc, hb);
                DeleteObject(hb);
            }
        }
    }
    return TRUE;
}

/* One-off self-test for the BITMAP method: build a one-pixel bitmap from a
   24-bit picture (CreateDIBitmap), copy it to the screen and read it back.
   DUMB: "same test dot as before, but sent by a different route." */
static BOOL RMTB_DibBitmapWorks(HDC t, int ox, int oy)
{
    static BITMAPINFOHEADER bih;
    static BYTE px[4];
    HBITMAP hbm;
    HDC m2;
    HGDIOBJ old;
    COLORREF got;

    if (g_dibBmpState >= 0) return g_dibBmpState ? TRUE : FALSE;
    g_dibBmpState = 0;
    if (g_bits < 15) return FALSE;

    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = 1; bih.biHeight = 1; bih.biPlanes = 1; bih.biBitCount = 24;
    bih.biCompression = BI_RGB; bih.biSizeImage = 0;
    bih.biXPelsPerMeter = 0; bih.biYPelsPerMeter = 0; bih.biClrUsed = 0; bih.biClrImportant = 0;
    px[0] = 40; px[1] = 120; px[2] = 200; px[3] = 0;

    hbm = CreateDIBitmap(t, (BITMAPINFOHEADER FAR *)&bih, CBM_INIT, px,
                         (BITMAPINFO FAR *)&bih, DIB_RGB_COLORS);
    if (!hbm) return FALSE;
    m2 = CreateCompatibleDC(t);
    if (m2) {
        old = SelectObject(m2, hbm);
        BitBlt(t, ox, oy, 1, 1, m2, 0, 0, SRCCOPY);
        SelectObject(m2, old);
        DeleteDC(m2);
    }
    DeleteObject(hbm);
    got = GetPixel(t, ox, oy);
    if (RMTB_Near(GetRValue(got), 200) && RMTB_Near(GetGValue(got), 120) && RMTB_Near(GetBValue(got), 40))
        g_dibBmpState = 1;
    RMTB_Log(1, "dibbmp-test", 0, g_dibBmpState);
    return g_dibBmpState ? TRUE : FALSE;
}

/* Method 3 - BITMAP: build the WHOLE bar as one 24-bit picture in memory, turn
   it into a bitmap in one go and copy it over. Uses a different part of the
   display driver than the row-by-row method, so it can work where that fails.
   DUMB: "take one finished photograph of the whole bar instead of line by line." */
static BOOL RMTB_RenderGlossyBitmap(HDC t, int ox, int oy, int bw, int bh, const RMTB_LOOK FAR *lk)
{
    long pitch, total, w, d, sy;
    HGLOBAL hg;
    BYTE FAR *bits;
    BYTE FAR *row;
    HBITMAP hbm;
    HDC m2;
    HGDIOBJ old;
    COLORREF c;
    int x, y;

    pitch = (((long)bw * 3L) + 3L) & ~3L;               /* each row padded to 4 bytes */
    total = pitch * (long)bh;
    if (total > 65000L) return FALSE;                   /* keep it inside one 64K block */
    hg = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, total);
    if (!hg) return FALSE;
    bits = (BYTE FAR *)GlobalLock(hg);
    if (!bits) { GlobalFree(hg); return FALSE; }

    g_bih.biSize          = sizeof(BITMAPINFOHEADER);
    g_bih.biWidth         = bw;
    g_bih.biHeight        = bh;                         /* Windows 3.1 pictures are stored bottom row first */
    g_bih.biPlanes        = 1;
    g_bih.biBitCount      = 24;
    g_bih.biCompression   = BI_RGB;
    g_bih.biSizeImage     = 0;
    g_bih.biXPelsPerMeter = 0;
    g_bih.biYPelsPerMeter = 0;
    g_bih.biClrUsed       = 0;
    g_bih.biClrImportant  = 0;

    for (y = 0; y < bh; y++) {
        RMTB_RowParams(lk, y, bh, &w, &d, &sy);
        row = bits + (long)(bh - 1 - y) * pitch;         /* picture row for screen row y */
        for (x = 0; x < bw; x++) {
            c = RMTB_ShadePx(lk, x, w, d, sy);
            if (g_glE) c = RMTB_GlassMix(c, x, y);                   /* 0.13: glass behind the bar */
            row[3 * x]     = GetBValue(c);
            row[3 * x + 1] = GetGValue(c);
            row[3 * x + 2] = GetRValue(c);
        }
    }
    hbm = CreateDIBitmap(t, (BITMAPINFOHEADER FAR *)&g_bih, CBM_INIT, bits,
                         (BITMAPINFO FAR *)&g_bih, DIB_RGB_COLORS);
    GlobalUnlock(hg);
    GlobalFree(hg);
    if (!hbm) return FALSE;
    m2 = CreateCompatibleDC(t);
    if (!m2) { DeleteObject(hbm); return FALSE; }
    old = SelectObject(m2, hbm);
    BitBlt(t, ox, oy, bw, bh, m2, 0, 0, SRCCOPY);
    SelectObject(m2, old);
    DeleteDC(m2);
    DeleteObject(hbm);
    return TRUE;
}

/* GLOSSY drawing: choose the method. GlossRender in RMTHEME.INI:
     0 automatic (try the exact methods after a self-test, else bands)
     1 always BANDS   2 always DIB ROWS   3 always BITMAP
   Returns FALSE only if nothing could draw (caller falls back to Legacy).
   DUMB: "pick the best way of painting this screen understands." */
static BOOL RMTB_RenderGlossy(HDC t, int ox, int oy, int bw, int bh, const RMTB_LOOK FAR *lk)
{
    int method = 3;                                  /* 1 rows, 2 bitmap, 3 bands */

    if (bw < 8 || bw > RMTB_MAX_W || bh < 4) return FALSE;
    g_bits = GetDeviceCaps(t, BITSPIXEL) * GetDeviceCaps(t, PLANES);
    RMTB_GlossSetup(lk, bw, bh);

    if (lk->render == 1)      method = 3;
    else if (lk->render == 2) method = 1;
    else if (lk->render == 3) method = 2;
    else if (RMTB_DibWorks(t, ox, oy))       method = 1;
    else if (RMTB_DibBitmapWorks(t, ox, oy)) method = 2;

    if (method == 1 && RMTB_RenderGlossyDib(t, ox, oy, bw, bh, lk))        { g_method = 1; return TRUE; }
    if (method == 2 && RMTB_RenderGlossyBitmap(t, ox, oy, bw, bh, lk))     { g_method = 2; return TRUE; }
    g_method = 3;                                    /* bands: works on every display */
    return RMTB_RenderGlossyBands(t, ox, oy, bw, bh, lk);
}

/* ==========================================================================
   0.6: Smooth (anti-aliased) title text

   GENERAL COMMENT
   Windows 3.1 draws TrueType text in plain black-and-white pixels (no
   smoothing), which makes modern fonts look rough and jagged at title bar
   sizes. To get smooth edges the text is drawn 2, 3 or 4 times bigger than
   needed into a black-and-white mask, where TrueType looks accurate. Then every
   final pixel is worked out from the block of mask pixels it covers (all black
   = solid text colour, half black = half-way blend, none = untouched) and blended
   with the colour already on the title bar. The result is soft, even edges, a
   little like Windows XP's text.
   It only works with a named TrueType font (not the old System font), and falls
   back to the normal text if anything is unavailable (e.g. very long titles).

   DUMB EXPLANATION
   Imagine writing the title in huge letters on graph paper, then shrinking it
   to a tiny size by averaging each small block of squares into one grey dot.
   Where a block is half ink, the dot is half dark. That gives smooth edges
   instead of jagged stair-steps.
   ========================================================================== */

#define RMTB_MASK_MAX 26000                  /* biggest black/white mask we build (bytes) */
static BYTE g_mask[RMTB_MASK_MAX];
static int  g_maskStride = 0;                /* bytes per mask row */

/* How much of final pixel (x,y) is covered by ink: count the ink dots among
   its S x S mask dots (0 = none ... S*S = fully covered).
   DUMB: "count the black squares in this little block." */
static int RMTB_Cov(int x, int y, int S, int w3, int h3)
{
    int n = 0, sx, sy, cx, cy;
    unsigned idx;
    BYTE b;
    for (sy = 0; sy < S; sy++) {
        cy = y * S + sy;
        if (cy >= h3) break;
        for (sx = 0; sx < S; sx++) {
            cx = x * S + sx;
            if (cx >= w3) break;
            idx = (unsigned)((long)cy * g_maskStride + (cx >> 3));
            b = g_mask[idx];
            if (!((b >> (7 - (cx & 7))) & 1)) n++;         /* a 0 bit is ink (black on white) */
        }
    }
    return n;
}

/* 0.20a: get a font for the smooth text and select it into 'dc'. The old font is handed back through 'pOld'.
   GENERAL COMMENT
   Smooth text is written several times too big and then shrunk. That only looks good with a TrueType font. If
   Windows cannot use the font we asked for (for example its .TTF file has moved), it does not report an error: it
   quietly hands back an old bitmap font, which looks terrible when enlarged. So we ask Windows what it really gave
   us, and if that is not TrueType we use Arial instead, which every Windows 3.1x has.
   DUMB EXPLANATION
   Check what is on the plate before serving it. If the kitchen sent the wrong dish, serve the reliable one. */
static HFONT RMTB_SmoothFont(HDC dc, int height, int bold, int italic, LPCSTR name, HFONT FAR *pOld)
{
    HFONT f, f2;
    TEXTMETRIC tm;

    f = CreateFont(-height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, (BYTE)(italic ? 1 : 0), 0, 0,
                   ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                   DEFAULT_PITCH | FF_SWISS, name);
    if (!f) return 0;
    *pOld = SelectObject(dc, f);
    if (GetTextMetrics(dc, &tm) && !(tm.tmPitchAndFamily & TMPF_TRUETYPE)) {
        f2 = CreateFont(-height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, (BYTE)(italic ? 1 : 0), 0, 0,
                        ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                        DEFAULT_PITCH | FF_SWISS, "Arial");
        if (f2) { SelectObject(dc, f2); DeleteObject(f); f = f2; }
    }
    return f;
}

/* Draw the title with smooth edges onto 't' inside the bar rectangle
   ox,oy,bw,bh. Returns TRUE if it drew the text, FALSE if it could not (the
   caller then draws the text the normal way).
   DUMB: "write the title in huge letters, shrink it smoothly, and lay it on the bar." */
static BOOL RMTB_DrawTextSmooth(HDC t, int ox, int oy, int bw, int bh,
                                const RMTB_LOOK FAR *lk, LPCSTR title)
{
    int S, S2, fh, len, w3, h3, w3c, stride, tw, th, tx, ty, x, y, a, pass, px, py;
    long total, aa;
    HFONT font, oldF;
    HDC md;
    HBITMAP mb, oldB;
    DWORD ext;
    BOOL ok = FALSE;
    COLORREF fg, bg;

    S = lk->smooth;
    if (S < 2 || !lk->font[0]) return FALSE;
    if (S > 4) S = 4;
    S2 = S * S;
    len = lstrlen(title);
    if (len == 0) return TRUE;                       /* nothing to draw */

    fh = (int)((long)bh * lk->tsize / 100L);
    if (fh < 6) fh = 6;

    md = CreateCompatibleDC(t);
    if (!md) return FALSE;
    font = RMTB_SmoothFont(md, fh * S, lk->bold, lk->italic, lk->font, &oldF);     /* 0.20a */
    if (!font) { DeleteDC(md); return FALSE; }

    ext = GetTextExtent(md, title, len);             /* size of the HUGE text */
    w3 = LOWORD(ext); h3 = HIWORD(ext);
    w3c = w3;
    if (w3c > (bw - 4) * S) w3c = (bw - 4) * S;      /* never wider than the bar */
    stride = ((w3c + 15) / 16) * 2;                  /* mask rows are padded to 2 bytes */
    total = (long)stride * (long)h3;

    if (w3c >= S && h3 >= S && total <= (long)RMTB_MASK_MAX) {
        mb = CreateBitmap(w3c, h3, 1, 1, NULL);      /* black-and-white work area */
        if (mb) {
            oldB = SelectObject(md, mb);
            PatBlt(md, 0, 0, w3c, h3, WHITENESS);
            SetBkMode(md, TRANSPARENT);
            SetTextColor(md, RGB(0, 0, 0));
            TextOut(md, 0, 0, title, len);           /* the huge black text */
            if (GetBitmapBits(mb, total, g_mask) == total) {
                g_maskStride = stride;
                tw = (w3c + S - 1) / S;
                th = (h3 + S - 1) / S;
                ty = oy + (bh - th) / 2;
                tx = (lk->align == 1) ? ox + (bw - tw) / 2 : ox + 6;
                if (tx < ox + 2) tx = ox + 2;

                /* 0.18: a soft glow behind the text. 0.20b: made softer.
                   GENERAL COMMENT
                   The letters are copied into a small picture, which is blurred twice (each time 3 cells sideways and
                   2 up and down) and then painted behind the text. The strength is bent into a smooth curve. Before,
                   it was blurred once and simply cut off at a maximum, which gave a hard white edge round the letters
                   on darker glass.
                   DUMB EXPLANATION
                   Smudge a white copy of the words and put it behind the real ones. We now smudge it twice, so it looks
                   like mist instead of a white sticker. */
                if (lk->glow && !RMTB_Light()) {
                    int gw2 = tw + 16, gh2 = th + 10, gx, gy, k, q, r, sum;      /* 8 cells to spare left and right, 5 above and below */
                    long lum = ((long)GetRValue(lk->text) * 3L + (long)GetGValue(lk->text) * 6L + GetBValue(lk->text)) / 10L;
                    COLORREF gc = (lum > 128L) ? RGB(0, 0, 0) : RGB(255, 255, 255), pg;
                    HGLOBAL hg = ((long)gw2 * gh2 * 2L <= 60000L) ? GlobalAlloc(GMEM_MOVEABLE, (DWORD)gw2 * (DWORD)gh2 * 2UL) : 0;
                    BYTE FAR *ga = hg ? (BYTE FAR *)GlobalLock(hg) : 0;
                    if (ga) {
                        BYTE FAR *gb = ga + (unsigned)((long)gw2 * gh2);
                        for (q = 0; q < gw2 * gh2; q++) { ga[q] = 0; gb[q] = 0; }
                        for (y = 0; y < th; y++) for (x = 0; x < tw; x++)
                            ga[(y + 5) * gw2 + x + 8] = (BYTE)((long)RMTB_Cov(x, y, S, w3c, h3) * 255L / (long)S2);
                        for (r = 0; r < 2; r++) {
                            for (y = 0; y < gh2; y++) for (x = 3; x < gw2 - 3; x++) {              /* sideways, radius 3 */
                                q = y * gw2 + x;
                                for (sum = 0, k = -3; k <= 3; k++) sum += ga[q + k];
                                gb[q] = (BYTE)(sum / 7);
                            }
                            for (y = 2; y < gh2 - 2; y++) for (x = 0; x < gw2; x++) {              /* up and down, radius 2 */
                                q = y * gw2 + x;
                                sum = gb[q - 2 * gw2] + gb[q - gw2] + gb[q] + gb[q + gw2] + gb[q + 2 * gw2];
                                ga[q] = (BYTE)(sum / 5);
                            }
                        }
                        for (gy = 0; gy < gh2; gy++) for (gx = 0; gx < gw2; gx++) {
                            a = (int)ga[gy * gw2 + gx] * 4;                                   /* gain: the glow is wider than thin text */
                            if (a < 5) continue;
                            if (a > 255) a = 255;
                            a = (int)((long)a * (510L - a) / 255L * 184L / 256L);             /* a smooth curve up to about 183 */
                            px = tx - 8 + gx; py = ty - 5 + gy;
                            if (px < ox || px >= ox + bw || py < oy || py >= oy + bh) continue;
                            pg = GetPixel(t, px, py);
                            SetPixel(t, px, py, RGB(RMTB_Lerp(GetRValue(pg), GetRValue(gc), (long)a), RMTB_Lerp(GetGValue(pg), GetGValue(gc), (long)a),
                                                     RMTB_Lerp(GetBValue(pg), GetBValue(gc), (long)a)));
                        }
                    }
                    if (hg) { GlobalUnlock(hg); GlobalFree(hg); }
                }
                /* pass 0 = soft shadow (one pixel down-right), pass 1 = the text itself */
                for (pass = (lk->shadow ? 0 : 1); pass < 2; pass++) {
                    fg = pass ? lk->text : RGB(0, 0, 0);
                    for (y = 0; y < th; y++) {
                        for (x = 0; x < tw; x++) {
                            a = RMTB_Cov(x, y, S, w3c, h3);
                            if (a <= 0) continue;
                            px = tx + x + (pass ? 0 : 1);
                            py = ty + y + (pass ? 0 : 1);
                            if (px < ox || px >= ox + bw || py < oy || py >= oy + bh) continue;
                            aa = (long)a * 256L / (long)S2;      /* 0..256 */
                            aa += aa / 8;                        /* slightly bolder, reads better */
                            if (aa > 256L) aa = 256L;
                            if (!pass) aa = aa * 6L / 10L;       /* shadow is fainter */
                            bg = GetPixel(t, px, py);
                            SetPixel(t, px, py, RGB(
                                (int)(GetRValue(bg) + ((long)GetRValue(fg) - GetRValue(bg)) * aa / 256L),
                                (int)(GetGValue(bg) + ((long)GetGValue(fg) - GetGValue(bg)) * aa / 256L),
                                (int)(GetBValue(bg) + ((long)GetBValue(fg) - GetBValue(bg)) * aa / 256L)));
                        }
                    }
                }
                ok = TRUE;
            }
            SelectObject(md, oldB);
            DeleteObject(mb);
        }
    }
    SelectObject(md, oldF);
    DeleteObject(font);
    DeleteDC(md);
    return ok;
}

/* ---- A cache of already-rendered smooth text ------------------------------------
   GENERAL COMMENT
   Drawing smooth text means making the text 3 times too big, turning it into a mask and
   shrinking it, which is the slow part. The settings program draws the same few dozen
   words over and over, so each finished word (as a little table of 0..255 "how much
   ink" values) is kept and re-used. The memory is allocated as shared (owned by this
   DLL), so it survives whichever program asked for it. About 56 words are kept.
   DUMB EXPLANATION
   Like keeping a stamp for each word instead of writing the word out by hand every time.
   ----------------------------------------------------------------------- */
#define RMTB_TC_MAX 56
typedef struct { unsigned long key; int w, h; HGLOBAL hmem; } RMTB_TC;
static RMTB_TC g_tc[RMTB_TC_MAX];
static int     g_tcNext = 0;

static unsigned long RMTB_HashStr(const char FAR *s, unsigned long h)
{
    while (*s) { h = h * 33UL + (unsigned char)*s; s++; }
    return h;
}

/* Throw the whole cache away (the settings program does this when it closes). */
void FAR PASCAL _export RMTB_TextCacheFree(void)
{
    int i;
    for (i = 0; i < RMTB_TC_MAX; i++) {
        if (g_tc[i].hmem) GlobalFree(g_tc[i].hmem);
        g_tc[i].hmem = 0; g_tc[i].key = 0UL; g_tc[i].w = 0; g_tc[i].h = 0;
    }
    g_tcNext = 0;
}

/* Draw text with smooth (anti-aliased) edges at x,y (top-left of the text) on any
   drawing surface, blended over whatever is already there. 'hpx' is the text
   height in pixels, 'smooth' the quality (2..4, 0 = plain Windows text).
   If measure is non-zero nothing is drawn; either way the text width in pixels
   is returned. Exported so RMTBCFG.EXE can draw its modern-looking window.
   0.11: finished words are cached (see above).
   DUMB: "write this text here, softly, and tell me how wide it came out." */
int FAR PASCAL _export RMTB_DrawTextAt(HDC dc, int x, int y, LPCSTR text, LPCSTR fontname,
                                       int hpx, int bold, int italic, COLORREF col,
                                       int smooth, int measure)
{
    int S, S2, len, w3, h3, stride, tw, th, xx, yy, a, px, py, i, slot;
    long total, aa;
    unsigned long key;
    HFONT font, oldF;
    HDC md;
    HBITMAP mb, oldB;
    DWORD ext;
    HGLOBAL hg;
    BYTE FAR *al;
    COLORREF bg;
    int result = 0;

    len = lstrlen(text);
    if (len == 0 || !dc) return 0;
    S = smooth;
    if (S > 4) S = 4;
    if (hpx < 6) hpx = 6;

    if (S < 2) {                                      /* plain Windows text */
        font = CreateFont(-hpx, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, (BYTE)(italic ? 1 : 0), 0, 0,
                          ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                          DEFAULT_PITCH | FF_SWISS, fontname);
        oldF = font ? SelectObject(dc, font) : 0;
        ext = GetTextExtent(dc, text, len);
        if (!measure) { SetBkMode(dc, TRANSPARENT); SetTextColor(dc, col); TextOut(dc, x, y, text, len); }
        if (oldF) SelectObject(dc, oldF);
        if (font) DeleteObject(font);
        return (int)LOWORD(ext);
    }
    S2 = S * S;

    /* 1. is this word already in the cache? */
    key = RMTB_HashStr(fontname, 5381UL);
    key = key * 33UL + (unsigned long)hpx;
    key = key * 33UL + (unsigned long)(bold + 2 * italic + 4 * S);
    key = RMTB_HashStr(text, key);
    slot = -1;
    for (i = 0; i < RMTB_TC_MAX; i++)
        if (g_tc[i].hmem && g_tc[i].key == key) { slot = i; break; }

    /* 2. if not, render it (large, in black and white), shrink it and keep the result */
    if (slot < 0) {
        md = CreateCompatibleDC(dc);
        if (!md) return 0;
        font = RMTB_SmoothFont(md, hpx * S, bold, italic, fontname, &oldF);        /* 0.20a */
        if (!font) { DeleteDC(md); return 0; }
        ext = GetTextExtent(md, text, len);
        w3 = LOWORD(ext); h3 = HIWORD(ext);
        tw = (w3 + S - 1) / S;
        th = (h3 + S - 1) / S;
        result = tw;
        stride = ((w3 + 15) / 16) * 2;
        total = (long)stride * (long)h3;
        if (w3 > 0 && h3 > 0 && total <= (long)RMTB_MASK_MAX && (long)tw * th < 60000L) {
            mb = CreateBitmap(w3, h3, 1, 1, NULL);
            if (mb) {
                oldB = SelectObject(md, mb);
                PatBlt(md, 0, 0, w3, h3, WHITENESS);
                SetBkMode(md, TRANSPARENT);
                SetTextColor(md, RGB(0, 0, 0));
                TextOut(md, 0, 0, text, len);
                if (GetBitmapBits(mb, total, g_mask) == total) {
                    g_maskStride = stride;
                    hg = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, (DWORD)tw * (DWORD)th);
                    if (hg) {
                        al = (BYTE FAR *)GlobalLock(hg);
                        if (al) {
                            for (yy = 0; yy < th; yy++) {
                                for (xx = 0; xx < tw; xx++) {
                                    a = RMTB_Cov(xx, yy, S, w3, h3);
                                    aa = (long)a * 255L / (long)S2;           /* 0..255 ink */
                                    aa += aa / 8;                             /* slightly bolder, reads better */
                                    if (aa > 255L) aa = 255L;
                                    al[(unsigned)((long)yy * tw + xx)] = (BYTE)aa;
                                }
                            }
                            GlobalUnlock(hg);
                            slot = g_tcNext;
                            g_tcNext = (g_tcNext + 1) % RMTB_TC_MAX;
                            if (g_tc[slot].hmem) GlobalFree(g_tc[slot].hmem);   /* replace the oldest entry */
                            g_tc[slot].hmem = hg; g_tc[slot].key = key; g_tc[slot].w = tw; g_tc[slot].h = th;
                        } else GlobalFree(hg);
                    }
                }
                SelectObject(md, oldB);
                DeleteObject(mb);
            }
        }
        SelectObject(md, oldF);
        DeleteObject(font);
        DeleteDC(md);
        if (slot < 0) return result;                  /* could not cache: nothing drawn */
    }

    /* 3. draw (or just measure) from the cache */
    tw = g_tc[slot].w; th = g_tc[slot].h;
    if (measure) return tw;
    al = (BYTE FAR *)GlobalLock(g_tc[slot].hmem);
    if (!al) return tw;
    for (yy = 0; yy < th; yy++) {
        for (xx = 0; xx < tw; xx++) {
            aa = (long)al[(unsigned)((long)yy * tw + xx)];
            if (aa == 0L) continue;
            px = x + xx; py = y + yy;
            bg = GetPixel(dc, px, py);
            if (bg == 0xFFFFFFFFUL) continue;
            SetPixel(dc, px, py, RGB(
                (int)(GetRValue(bg) + ((long)GetRValue(col) - GetRValue(bg)) * aa / 255L),
                (int)(GetGValue(bg) + ((long)GetGValue(col) - GetGValue(bg)) * aa / 255L),
                (int)(GetBValue(bg) + ((long)GetBValue(col) - GetBValue(bg)) * aa / 255L)));
        }
    }
    GlobalUnlock(g_tc[slot].hmem);
    return tw;
}

/* Draw a complete title bar (colour + title text) into the rectangle
   x,y,bw,bh of 'dc', using the look 'lk'. Exported so RMTBCFG.EXE can draw its
   preview with exactly the same code.
   DUMB: "paint one finished title bar here, in this style, saying this."  */
void FAR PASCAL _export RMTB_DrawBar(HDC dc, int x, int y, int bw, int bh,
                                     const RMTB_LOOK FAR *lk, LPCSTR title)
{
    HDC mem = 0, target;
    HBITMAP bmp = 0, oldBmp = 0;
    HFONT font = 0, oldFont = 0;
    DWORD ext;
    int ox, oy, tx, ty, tw, th, len, fh;
    BOOL ok = FALSE;

    if (!dc || !lk || bw < 4 || bh < 4) return;

    /* Draw off-screen first and copy over in one go (no flicker). If memory is
       short, draw straight onto the destination instead. */
    mem = CreateCompatibleDC(dc);
    if (mem) bmp = CreateCompatibleBitmap(dc, bw, bh);
    if (mem && bmp) { oldBmp = SelectObject(mem, bmp); target = mem; ox = 0; oy = 0; }
    else            { target = dc; ox = x; oy = y; }

    if (lk->style == RMTB_STYLE_GLOSSY) ok = RMTB_RenderGlossy(target, ox, oy, bw, bh, lk);
    if (!ok) { RMTB_RenderLegacy(target, ox, oy, bw, bh, lk); g_method = 4; }

    /* Title text, kept inside the bar. A named font (glossy default: Arial bold)
       replaces the old system font. */
    IntersectClipRect(target, ox, oy, ox + bw, oy + bh);
    if (lk->smooth >= 2 && lk->font[0] && RMTB_DrawTextSmooth(target, ox, oy, bw, bh, lk, title)) {
        /* 0.6: smooth text was drawn - nothing more to do for the text. */
    } else {
    if (lk->font[0]) {
        fh = (int)((long)bh * lk->tsize / 100L);
        if (fh < 6) fh = 6;
        font = CreateFont(-fh, 0, 0, 0, lk->bold ? FW_BOLD : FW_NORMAL,
                          (BYTE)(lk->italic ? 1 : 0), 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, lk->font);
        if (font) oldFont = SelectObject(target, font);
    }
    SetBkMode(target, TRANSPARENT);
    len = lstrlen(title);
    ext = GetTextExtent(target, title, len);
    tw = LOWORD(ext); th = HIWORD(ext);
    ty = oy + (bh - th) / 2;
    tx = (lk->align == 1) ? ox + (bw - tw) / 2 : ox + 6;
    if (tx < ox + 2) tx = ox + 2;
    if (lk->shadow) {                        /* soft dark shadow, one pixel down-right */
        SetTextColor(target, RGB(0, 0, 0));
        TextOut(target, tx + 1, ty + 1, title, len);
    }
    SetTextColor(target, lk->text);
    TextOut(target, tx, ty, title, len);
    if (oldFont) SelectObject(target, oldFont);
    if (font) DeleteObject(font);
    }

    if (target == mem) BitBlt(dc, x, y, bw, bh, mem, 0, 0, SRCCOPY);
    if (mem && oldBmp) SelectObject(mem, oldBmp);
    if (bmp) DeleteObject(bmp);
    if (mem) DeleteDC(mem);
}

/* ==========================================================================
   0.5: Glossy title bar buttons (system-menu box, minimise, maximise/restore)

   GENERAL COMMENT
   Windows draws these three boxes itself, in flat grey. After the bar is
   painted we draw a silver "chrome" box in exactly the same place: a thin dark
   frame, a face that goes from bright at the top to darker at the bottom, and a
   dark symbol (a dash for the system menu, a down-arrow for minimise, an
   up-arrow for maximise, both arrows for restore). Clicking still works
   because Windows still owns the boxes - we only paint over them. While you
   hold the mouse button down Windows may briefly show its own grey box; it is
   replaced by ours again when you let go.
   DUMB EXPLANATION
   We put a shiny silver sticker over each of the three little grey buttons.
   The buttons underneath still do the work.
   ========================================================================== */

#define RMTB_BTN_SYS     0
#define RMTB_BTN_MIN     1
#define RMTB_BTN_MAX     2
#define RMTB_BTN_RESTORE 3

/* Draw one chrome button of size w x h with its top-left corner at x,y.
   kind is one of RMTB_BTN_xxx. Exported so RMTBCFG.EXE can draw its preview. */
static void RMTB_DrawButtonEx(HDC dc, int x, int y, int w, int h, int kind, int pressed, int bstyle, COLORREF flat)
{
    int i, gx, gy, half, th;
    int A0[3], A1[3], B0[3], B1[3];
    long t;
    RECT rc;
    HBRUSH hb, oldBr;
    HPEN pen, oldPen;
    POINT pts[3];
    COLORREF glyph, frame, c;

    if (!dc || w < 8 || h < 8) return;

    /* 0.11: three looks. The face is brightest at the top; its top half goes A0 -> A1
       and its bottom half B0 -> B1 (the step between A1 and B0 is the "gloss line").
       DUMB: "pick the paint for these little buttons: silver, XP blue or Vista glass." */
    if (bstyle == 1) {                                   /* Windows XP: white-edged blue squares, white symbol */
        frame = RGB(236, 244, 255); glyph = RGB(255, 255, 255);
        A0[0] = 140; A0[1] = 190; A0[2] = 255;  A1[0] = 80;  A1[1] = 140; A1[2] = 250;
        B0[0] = 44;  B0[1] = 104; B0[2] = 238;  B1[0] = 30;  B1[1] = 84;  B1[2] = 208;
    } else if (bstyle == 3) {                            /* Windows 8: flat white squares, dark symbol (light blue when pressed) */
        COLORREF fl;                                     /* 0.12.2: flat buttons take the bar's own colour */
        int lum;
        if (flat == 0UL) flat = RGB(255, 255, 255);
        fl = pressed ? RGB(GetRValue(flat) * 82 / 100, GetGValue(flat) * 82 / 100, GetBValue(flat) * 82 / 100) : flat;
        lum = (int)((GetRValue(flat) * 3L + GetGValue(flat) * 6L + GetBValue(flat)) / 10L);
        frame = fl; glyph = (lum > 130) ? RGB(40, 40, 40) : RGB(255, 255, 255);
        A0[0] = A1[0] = B0[0] = B1[0] = GetRValue(fl);
        A0[1] = A1[1] = B0[1] = B1[1] = GetGValue(fl);
        A0[2] = A1[2] = B0[2] = B1[2] = GetBValue(fl);
        pressed = 0;                                     /* (no upside-down shading on a flat button) */
    } else if (bstyle == 2) {                            /* Windows Vista: clear glass, dark symbol */
        frame = RGB(54, 84, 124); glyph = RGB(18, 38, 78);
        A0[0] = 255; A0[1] = 255; A0[2] = 255;  A1[0] = 226; A1[1] = 240; A1[2] = 252;
        B0[0] = 188; B0[1] = 212; B0[2] = 240;  B1[0] = 148; B1[1] = 182; B1[2] = 222;
    } else {                                             /* silver chrome (0.5 look) */
        frame = RGB(36, 44, 60); glyph = RGB(22, 30, 46);
        A0[0] = 252; A0[1] = 254; A0[2] = 255;  A1[0] = 206; A1[1] = 214; A1[2] = 226;
        B0[0] = 176; B0[1] = 186; B0[2] = 200;  B1[0] = 108; B1[1] = 120; B1[2] = 142;
    }

    /* thin frame, then the face inside it, one row at a time */
    rc.left = x; rc.top = y; rc.right = x + w; rc.bottom = y + h;
    hb = CreateSolidBrush(frame);
    if (hb) { FillRect(dc, &rc, hb); DeleteObject(hb); }
    for (i = 1; i < h - 1; i++) {
        t = 256L * (i - 1) / (long)(h - 3);              /* 0 at the top -> 256 at the bottom */
        if (pressed) t = 256L - t;                       /* pressed = shading upside down (looks pushed in) */
        if (t <= 112L)                                   /* bright top half */
            c = RGB(RMTB_Lerp(A0[0], A1[0], t * 256L / 112L),
                    RMTB_Lerp(A0[1], A1[1], t * 256L / 112L),
                    RMTB_Lerp(A0[2], A1[2], t * 256L / 112L));
        else                                             /* shaded bottom half */
            c = RGB(RMTB_Lerp(B0[0], B1[0], (t - 112L) * 256L / 144L),
                    RMTB_Lerp(B0[1], B1[1], (t - 112L) * 256L / 144L),
                    RMTB_Lerp(B0[2], B1[2], (t - 112L) * 256L / 144L));
        hb = CreateSolidBrush(c);
        if (hb) {
            rc.left = x + 1; rc.right = x + w - 1; rc.top = y + i; rc.bottom = y + i + 1;
            FillRect(dc, &rc, hb);
            DeleteObject(hb);
        }
    }

    /* the symbol */
    gx = x + w / 2;
    gy = y + h / 2;
    if (pressed) { gx++; gy++; }                         /* 0.6: the symbol sinks a pixel when pressed */
    half = w / 4; if (half < 2) half = 2;
    th = half;
    hb  = CreateSolidBrush(glyph);
    pen = CreatePen(PS_SOLID, 1, glyph);
    if (!hb || !pen) { if (hb) DeleteObject(hb); if (pen) DeleteObject(pen); return; }

    if (kind == RMTB_BTN_SYS) {                          /* a short thick dash */
        rc.left = gx - half - 1; rc.right = gx + half + 2; rc.top = gy - 1; rc.bottom = gy + 2;
        FillRect(dc, &rc, hb);
    } else {
        oldBr  = SelectObject(dc, hb);
        oldPen = SelectObject(dc, pen);
        if (kind == RMTB_BTN_MIN) {                      /* down-pointing triangle */
            pts[0].x = gx - half; pts[0].y = gy - th / 2;
            pts[1].x = gx + half; pts[1].y = gy - th / 2;
            pts[2].x = gx;        pts[2].y = gy + th / 2 + 1;
            Polygon(dc, pts, 3);
        } else if (kind == RMTB_BTN_MAX) {               /* up-pointing triangle */
            pts[0].x = gx - half; pts[0].y = gy + th / 2;
            pts[1].x = gx + half; pts[1].y = gy + th / 2;
            pts[2].x = gx;        pts[2].y = gy - th / 2 - 1;
            Polygon(dc, pts, 3);
        } else {                                         /* restore: up arrow over down arrow */
            pts[0].x = gx - half; pts[0].y = gy - 1;
            pts[1].x = gx + half; pts[1].y = gy - 1;
            pts[2].x = gx;        pts[2].y = gy - th - 1;
            Polygon(dc, pts, 3);
            pts[0].x = gx - half; pts[0].y = gy + 1;
            pts[1].x = gx + half; pts[1].y = gy + 1;
            pts[2].x = gx;        pts[2].y = gy + th + 1;
            Polygon(dc, pts, 3);
        }
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBr);
    }
    DeleteObject(pen);
    DeleteObject(hb);
}

/* The normal (not pressed) chrome button. Exported so RMTBCFG.EXE can draw its
   preview. */
void FAR PASCAL _export RMTB_DrawButton(HDC dc, int x, int y, int w, int h, int kind)
{
    RMTB_DrawButtonEx(dc, x, y, w, h, kind, 0, 0, 0UL);
}

/* 0.11: the same with a button style (0 silver, 1 XP blue, 2 Vista glass). */
void FAR PASCAL _export RMTB_DrawButton2(HDC dc, int x, int y, int w, int h, int kind, int bstyle)
{
    RMTB_DrawButtonEx(dc, x, y, w, h, kind, 0, bstyle, 0UL);
}

/* 0.12.2: the same, with the colour the flat style (3) should use. */
void FAR PASCAL _export RMTB_DrawButton3(HDC dc, int x, int y, int w, int h, int kind, int bstyle, COLORREF flat)
{
    RMTB_DrawButtonEx(dc, x, y, w, h, kind, 0, bstyle, flat);
}

/* Draw the chrome buttons for a real window, in the places Windows has them:
   system-menu box just left of the bar, minimise then maximise just right of it.
   (left/right are the bar's ends; bh is the bar height; cx the box width.)
   DUMB: "put the silver stickers on this window's three buttons." */
static void RMTB_DrawButtons(HDC dc, HWND hwnd, DWORD style, int top, int bh,
                             int left, int right, int cx, int bstyle, COLORREF flat)
{
    int sx, bx;
    if (style & WS_SYSMENU) {
        sx = left - 1 - cx;
        if (sx >= 0) RMTB_DrawButtonEx(dc, sx, top, cx, bh, RMTB_BTN_SYS, 0, bstyle, flat);
    }
    bx = right + 1;
    if (style & WS_MINIMIZEBOX) { RMTB_DrawButtonEx(dc, bx, top, cx, bh, RMTB_BTN_MIN, 0, bstyle, flat); bx += cx + 1; }
    if (style & WS_MAXIMIZEBOX)
        RMTB_DrawButtonEx(dc, bx, top, cx, bh, IsZoomed(hwnd) ? RMTB_BTN_RESTORE : RMTB_BTN_MAX, 0, bstyle, flat);
}

/* Tell RMTBCFG.EXE (or a log reader) how glossy drawing is going.
   Writes a sentence such as "Display: 24-bit colour. Glossy drawn with: exact
   rows." into buf (at most cap bytes). Only meaningful after something has been
   drawn.
   DUMB: "which painting method did the screen end up using?" */
void FAR PASCAL _export RMTB_GetRenderInfo(LPSTR buf, int cap)
{
    int n = 0;
    const char *name;
    if (!buf || cap < 8) return;
    n = RMTB_PutStr(buf, n, cap, "Display: ");
    n = RMTB_PutNum(buf, n, cap, (unsigned long)g_bits, 10);
    n = RMTB_PutStr(buf, n, cap, "-bit colour. Drawing method: ");
    name = (g_method == 1) ? "exact (rows)" : (g_method == 2) ? "exact (bitmap)"
         : (g_method == 3) ? "safe (bands)"  : (g_method == 4) ? "legacy" : "not used yet";
    n = RMTB_PutStr(buf, n, cap, name);
    buf[n] = 0;
}

/* ==========================================================================
   0.8: Slim modern window frames

   GENERAL COMMENT
   Windows 3.1 draws a dialog box with a thick frame in the active-caption colour
   (the dark blue ring around "Run" and "About" boxes) and an ordinary window with a
   thick grey sizing frame. The width of these frames is fixed by Windows (the
   Control Panel "border width" only changes sizing frames), so they cannot be made
   thinner - but they can be REPAINTED. With SlimFrames on, the ring is repainted as
   layers from the outside in: a 1-pixel dark outline, a 1-pixel accent line taken
   from the title bar colours, and then plain window-face colour for the rest, so
   what you see is a thin coloured border with a little clean padding. Resize
   handles and behaviour are unchanged.
   DUMB EXPLANATION
   The fat blue border can't be slimmed down, so we paint over it: a thin coloured
   line on the outside and then the same colour as the window inside, so the
   border looks thin and modern.
   ========================================================================== */

/* The two frame colours for a look: a mid-tone accent line, and a darker outline. */
static void RMTB_FrameColours(const RMTB_LOOK FAR *lk, COLORREF *outline, COLORREF *accent)
{
    int r, g, b;
    if (lk->slim == 3) {                                   /* flat frame: the frame colour itself */
        r = GetRValue(lk->frame); g = GetGValue(lk->frame); b = GetBValue(lk->frame);
        *accent  = lk->frame;
        *outline = RGB(r * 70 / 100, g * 70 / 100, b * 70 / 100);
        return;
    }
    r = RMTB_Lerp(GetRValue(lk->left), GetRValue(lk->mid), 90L);
    g = RMTB_Lerp(GetGValue(lk->left), GetGValue(lk->mid), 90L);
    b = RMTB_Lerp(GetBValue(lk->left), GetBValue(lk->mid), 90L);
    *accent  = RGB(r, g, b);
    *outline = RGB(r * 45 / 100, g * 45 / 100, b * 45 / 100);
}

/* Repaint the frame ring of a window w x h whose frame is fw pixels thick.
   'face' is the colour of the padding inside the thin lines.
   DUMB: "paint the border as: thin dark line, thin colour line, then padding." */
static void RMTB_DrawFrame(HDC dc, int w, int h, int fw, const RMTB_LOOK FAR *lk, COLORREF face)
{
    COLORREF O, A, col;
    HBRUSH hb;
    RECT rc;
    int k;

    RMTB_FrameColours(lk, &O, &A);
    for (k = 0; k < fw; k++) {                       /* ring k, counted from the outside in */
        col = (k == 0) ? O : (k == 1) ? A : face;
        hb = CreateSolidBrush(col);
        if (!hb) continue;
        rc.left = k;     rc.right = w - k;     rc.top = k;         rc.bottom = k + 1;      FillRect(dc, &rc, hb);   /* top    */
        rc.top = h - 1 - k; rc.bottom = h - k;                                             FillRect(dc, &rc, hb);   /* bottom */
        rc.left = k;     rc.right = k + 1;     rc.top = k + 1;     rc.bottom = h - 1 - k;  FillRect(dc, &rc, hb);   /* left   */
        rc.left = w - 1 - k; rc.right = w - k;                                             FillRect(dc, &rc, hb);   /* right  */
        DeleteObject(hb);
    }
}

/* ==========================================================================
   0.9: Glass window frames (the glossy title bar carried round the whole window)

   GENERAL COMMENT
   Like Windows 7's glass borders: the frame ring around the window is painted in
   the same material as the title bar, using the same three colours (left, glow,
   right). The top and bottom strips follow the bar's colours from left to right;
   the left and right strips use the colour at that end. Across the thickness of
   the ring: a dark outline on the outside, a bright highlight line, a body that
   goes from slightly lighter to slightly darker, and a thin lighter line on the
   inner edge. The sides darken a little towards the bottom, like glass catching
   light from above. The ring is as thick as Windows makes the frame, so a larger
   "Border Width" in the Control Panel's Desktop settings gives a thicker glass
   border (dialog boxes have a fixed, thinner one).
   DUMB EXPLANATION
   Instead of a plain grey (or blue) border, the border is painted shiny and
   coloured in the same style as the title bar, so the title bar and the border look
   like one piece of glass.
   ========================================================================== */

#define RMTB_FRAME_SEG 24                    /* 0.11: the glass border is drawn in chunks this long (fewer drawing calls) */

/* Centre of the RMTB_FRAME_SEG-pixel chunk that contains position p, on a strip that
   runs from 'start' to 'limit'. The shimmer uses it so its pieces match the border's
   own colour steps. DUMB: "which chunk of border colour does this spot belong to?" */
static int RMTB_SegCentre(int p, int start, int limit)
{
    int c, s, e;
    if (p < start) p = start;
    c = (p - start) / RMTB_FRAME_SEG;
    s = start + c * RMTB_FRAME_SEG;
    e = s + RMTB_FRAME_SEG;
    if (e > limit) e = limit;
    return (s + e) / 2;
}

/* Fill a rectangle with one flat colour, fast (no brush object needed). */
static void RMTB_FillRC(HDC dc, COLORREF col, int l, int t, int r, int b)
{
    RECT rc;
    if (r <= l || b <= t) return;
    rc.left = l; rc.top = t; rc.right = r; rc.bottom = b;
    SetBkColor(dc, col);
    ExtTextOut(dc, l, t, ETO_OPAQUE, &rc, NULL, 0, NULL);
}

/* The colour of ring number k (0 = outermost) of a ring fw pixels thick, made from
   the base colour r,g,b. 'vert' (0..256) darkens the sides a little towards the
   bottom. DUMB: "shade this strip of border: dark edge, bright line, soft body." */
static COLORREF RMTB_GlassShade(int r, int g, int b, int k, int fw, long vert)
{
    long wmix = 0L, dmix = 0L, t;

    if (k == 0)                         dmix = 150L;         /* dark outline            */
    else if (k == 1)                    wmix = 120L;         /* bright outer highlight  */
    else if (k == fw - 1 && fw >= 4)    wmix = 70L;          /* thin inner highlight    */
    else {                                                   /* body: lighter -> darker */
        t = (fw > 4) ? 256L * (k - 2) / (long)(fw - 4) : 0L;
        wmix = 36L - 56L * t / 256L;
        if (wmix < 0L) { dmix = -wmix; wmix = 0L; }
    }
    dmix += vert * 40L / 256L;
    if (wmix > 0L) {
        r += (int)((long)(255 - r) * wmix / 256L);
        g += (int)((long)(255 - g) * wmix / 256L);
        b += (int)((long)(255 - b) * wmix / 256L);
    }
    if (dmix > 0L) {
        r = (int)((long)r * (256L - dmix) / 256L);
        g = (int)((long)g * (256L - dmix) / 256L);
        b = (int)((long)b * (256L - dmix) / 256L);
    }
    return RGB(r, g, b);
}

/* Paint the glass frame ring of a window w x h whose frame is fw pixels thick.
   Returns FALSE if it cannot (very wide window, thin frame): the caller then paints
   the slim frame instead.
   DUMB: "paint the border as shiny glass." */
/* The glass colour of the frame's left (0), right (1) or bottom (2) border, near window position (wx, wy).
   Live glass: the chunk colours are laid out on the screen grid, so they are blended along the border. */
static COLORREF RMTB_GlassSidePx(int side, int wx, int wy)
{
    const RMTB_ENTRY *e = g_glE;
    long off;
    int n, g0, sc, pos, c, c1, f;
    BYTE FAR *p;

    if (g_glBack) return RMTB_BackAt(g_glWinX + wx, g_glWinY + wy);
    sc = (side == 2) ? g_glWinX + wx : g_glWinY + wy;
    n = (side == 0) ? e->gNL : (side == 1) ? e->gNR : e->gNB;
    g0 = (side == 2) ? e->gB0 : e->gL0;
    off = 2L * (long)e->gW * (long)e->gH * 3L;
    if (side >= 1) off += 3L * e->gNL;
    if (side >= 2) off += 3L * e->gNR;
    p = e->gBits + (unsigned)off;
    pos = sc - RMTB_FRAME_SEG / 2;
    c = RMTB_FDiv(pos, RMTB_FRAME_SEG); f = (pos - c * RMTB_FRAME_SEG) * 256 / RMTB_FRAME_SEG;
    c -= g0; c1 = c + 1;
    if (c < 0) c = 0;   if (c >= n) c = n - 1;
    if (c1 < 0) c1 = 0; if (c1 >= n) c1 = n - 1;
    return RGB(RMTB_Lerp(p[c * 3 + 2], p[c1 * 3 + 2], (long)f), RMTB_Lerp(p[c * 3 + 1], p[c1 * 3 + 1], (long)f), RMTB_Lerp(p[c * 3], p[c1 * 3], (long)f));
}

/* 0.18: Aero frame details: the outermost line a little darker, the line inside it a little brighter. */
static COLORREF RMTB_AeroTouch(COLORREF c, int k)
{
    if (k == 0) return RGB(RMTB_Lerp(GetRValue(c), 0, 100L), RMTB_Lerp(GetGValue(c), 0, 100L), RMTB_Lerp(GetBValue(c), 0, 100L));
    if (k == 1) return RGB(RMTB_Lerp(GetRValue(c), 255, 110L), RMTB_Lerp(GetGValue(c), 255, 110L), RMTB_Lerp(GetBValue(c), 255, 110L));
    return c;
}

static BOOL RMTB_DrawGlassFrame(HDC dc, int w, int h, int fw, const RMTB_LOOK FAR *lk)
{
    int k, x, xe, y, ye, xm, ym;
    long vert;
    COLORREF col;
    const int seg = RMTB_FRAME_SEG;           /* colour changes every RMTB_FRAME_SEG pixels along an edge */

    if (w > RMTB_MAX_W || w < 16 || h < 16 || fw < 2) return FALSE;
    RMTB_GlossSetup(lk, w, 18);               /* fills g_cr/g_cg/g_cb with the colour of every column */
    for (k = 0; k < fw; k++) {
        for (x = k; x < w - k; x += seg) {                    /* top and bottom strips */
            xe = x + seg; if (xe > w - k) xe = w - k;
            xm = (x + xe) / 2;
            col = RMTB_GlassShade(g_cr[xm], g_cg[xm], g_cb[xm], k, fw, 0L);
            if (g_glE && k > 0) col = RMTB_GlassOver(RMTB_GlassBase(xm, k), col);          /* glass behind the top of the frame */
            if (lk->aero) col = RMTB_AeroTouch(col, k);
            RMTB_FillRC(dc, col, x, k, xe, k + 1);
            col = RMTB_GlassShade(g_cr[xm], g_cg[xm], g_cb[xm], k, fw, 256L);
            if (g_glE && k > 0) col = RMTB_GlassOver(RMTB_GlassSidePx(2, xm, h - 1 - k), col);   /* glass in the bottom border */
            if (lk->aero) col = RMTB_AeroTouch(col, k);
            RMTB_FillRC(dc, col, x, h - 1 - k, xe, h - k);
        }
        for (y = k + 1; y < h - 1 - k; y += seg) {            /* left and right strips */
            ye = y + seg; if (ye > h - 1 - k) ye = h - 1 - k;
            ym = (y + ye) / 2;
            vert = 256L * (long)ym / (long)h;
            col = RMTB_GlassShade(g_cr[k], g_cg[k], g_cb[k], k, fw, vert);
            if (g_glE && k > 0) col = RMTB_GlassOver(RMTB_GlassSidePx(0, k, ym), col);       /* glass in the left border */
            if (lk->aero) col = RMTB_AeroTouch(col, k);
            RMTB_FillRC(dc, col, k, y, k + 1, ye);
            col = RMTB_GlassShade(g_cr[w - 1 - k], g_cg[w - 1 - k], g_cb[w - 1 - k], k, fw, vert);
            if (g_glE && k > 0) col = RMTB_GlassOver(RMTB_GlassSidePx(1, w - 1 - k, ym), col);  /* glass in the right border */
            if (lk->aero) col = RMTB_AeroTouch(col, k);
            RMTB_FillRC(dc, col, w - 1 - k, y, w - k, ye);
        }
    }
    return TRUE;
}

/* 0.12: the FLAT frame (Windows 8 look): the whole ring in one solid colour with a
   slightly darker 1-pixel outline. DUMB: "paint the border one flat colour." */
static void RMTB_DrawFlatFrame(HDC dc, int w, int h, int fw, const RMTB_LOOK FAR *lk)
{
    COLORREF O, A, col;
    int k;
    RMTB_FrameColours(lk, &O, &A);
    for (k = 0; k < fw; k++) {
        col = (k == 0) ? O : A;
        RMTB_FillRC(dc, col, k, k, w - k, k + 1);                 /* top    */
        RMTB_FillRC(dc, col, k, h - 1 - k, w - k, h - k);         /* bottom */
        RMTB_FillRC(dc, col, k, k + 1, k + 1, h - 1 - k);         /* left   */
        RMTB_FillRC(dc, col, w - 1 - k, k + 1, w - k, h - 1 - k); /* right  */
    }
}

/* ==========================================================================
   0.7: Rounded WINDOW corners (emulated)

   GENERAL COMMENT
   Windows 3.1x cannot give a window a round shape: it has no window regions (those
   arrived with Windows 95 / NT 3.51), so the system always treats a window as a
   rectangle. This emulates it. For each of the four outer corners we repaint the
   little r x r square so that it is cut into a quarter-circle: the part outside
   the curve is filled with the colours of the pixels just OUTSIDE the window next
   to it (read live from the screen), the curve itself gets a thin dark outline,
   and the edge is anti-aliased. It is redone whenever the window repaints and
   shortly after it moves or changes size (after the windows behind have had time
   to repaint).
   Limits: it is a painted illusion, not a real shape. Clicks on the cut-off
   corner pixels still go to this window; if what is behind a corner changes while
   this window stays still, the corner shows the old colours until the window
   repaints; busy or patterned backgrounds look slightly smeared at the corners.
   DUMB EXPLANATION
   We cannot cut the corners off the window, so we paint over them with the
   colours of whatever is next to the window, and draw a curved edge. From a
   normal distance it looks exactly like a rounded window.
   ========================================================================== */

#ifndef WM_TIMER
#define WM_TIMER 0x0113
#endif
#define RMTB_TIMER_ID 0x7B31                 /* our private "tidy the corners" timer */

/* Round one corner of a window. c: 0 top-left, 1 top-right, 2 bottom-left,
   3 bottom-right. wdc = the window's own drawing surface (coordinates start at the
   window's top-left); sdc = the whole screen (for the colours outside).
   DUMB: "cut one corner into a curve and fill the cut-off bit with what is beside it." */
static void RMTB_RoundCornerWin(HDC wdc, HDC sdc, const RECT FAR *wr, int w, int h,
                                int r, int c, int scrW, int scrH, COLORREF outline)
{
    int lx, ly, px, py, sx, sy, covO, covI, ring, nOut, XA, YA, XB, YB;
    long ex, ey, R2o, R2i;
    COLORREF cur, ca, cb, out;
    int ro, go, bo;
    BOOL left = (c == 0 || c == 2), top = (c == 0 || c == 1);

    R2o = (long)r * 8L; R2o = R2o * R2o;                   /* outer circle radius r (in 1/8 pixels, squared) */
    R2i = (long)(r - 1) * 8L; R2i = R2i * R2i;             /* inner circle radius r-1 (the outline ring) */

    for (ly = 0; ly < r; ly++) {
        for (lx = 0; lx < r; lx++) {
            covO = 0; covI = 0;
            for (sy = 0; sy < 4; sy++) {
                for (sx = 0; sx < 4; sx++) {
                    ex = (long)lx * 8L + sx * 2L + 1L - (long)r * 8L;
                    ey = (long)ly * 8L + sy * 2L + 1L - (long)r * 8L;
                    if (ex * ex + ey * ey <= R2o) covO++;
                    if (ex * ex + ey * ey <= R2i) covI++;
                }
            }
            if (covO >= 16 && covI >= 16) continue;        /* well inside the window: untouched */
            px = left ? lx : w - 1 - lx;
            py = top  ? ly : h - 1 - ly;
            cur = GetPixel(wdc, px, py);
            if (cur == 0xFFFFFFFFUL) continue;             /* hidden behind another window */

            ring = covO - covI; if (ring < 0) ring = 0;    /* how much of this pixel is the outline curve */
            ro = (int)((GetRValue(cur) * (16L - ring) + GetRValue(outline) * (long)ring) / 16L);
            go = (int)((GetGValue(cur) * (16L - ring) + GetGValue(outline) * (long)ring) / 16L);
            bo = (int)((GetBValue(cur) * (16L - ring) + GetBValue(outline) * (long)ring) / 16L);

            /* the colour just outside the window next to this pixel */
            XA = left ? wr->left - 1 : wr->right;   YA = wr->top + py;     /* beside the window  */
            XB = wr->left + px;  YB = top ? wr->top - 1 : wr->bottom;      /* above/below it     */
            nOut = 0; ca = 0; cb = 0;
            if (XA >= 0 && XA < scrW && YA >= 0 && YA < scrH) { ca = GetPixel(sdc, XA, YA); if (ca != 0xFFFFFFFFUL) nOut |= 1; }
            if (XB >= 0 && XB < scrW && YB >= 0 && YB < scrH) { cb = GetPixel(sdc, XB, YB); if (cb != 0xFFFFFFFFUL) nOut |= 2; }
            if (nOut == 3)
                out = RGB((GetRValue(ca) + GetRValue(cb)) / 2, (GetGValue(ca) + GetGValue(cb)) / 2, (GetBValue(ca) + GetBValue(cb)) / 2);
            else if (nOut == 1) out = ca;
            else if (nOut == 2) out = cb;
            else out = RGB(ro, go, bo);                    /* nothing outside to copy: leave the pixel */

            SetPixel(wdc, px, py, RGB(
                (int)((GetRValue(out) * (16L - covO) + ro * (long)covO) / 16L),
                (int)((GetGValue(out) * (16L - covO) + go * (long)covO) / 16L),
                (int)((GetBValue(out) * (16L - covO) + bo * (long)covO) / 16L)));
        }
    }
}

/* Round all four outer corners of window 'hwnd' with radius r.
   DUMB: "make this window look rounded." */
static void RMTB_RoundWindow(HWND hwnd, int r, BOOL active)
{
    HDC wdc, sdc;
    RECT wr;
    int w, h, i;
    COLORREF outline, accentUnused;

    if (r < 3 || !IsWindow(hwnd)) return;
    if (r > 12) r = 12;
    if (IsIconic(hwnd) || IsZoomed(hwnd) || !IsWindowVisible(hwnd)) return;
    GetWindowRect(hwnd, &wr);
    w = wr.right - wr.left; h = wr.bottom - wr.top;
    if (w < 8 * r || h < 8 * r) return;
    wdc = GetWindowDC(hwnd);
    if (!wdc) return;
    sdc = GetDC(NULL);                                      /* the whole screen */
    if (!sdc) { ReleaseDC(hwnd, wdc); return; }
    if (g_look[active ? 1 : 0].slim) RMTB_FrameColours(&g_look[active ? 1 : 0], &outline, &accentUnused);
    else outline = GetSysColor(COLOR_WINDOWFRAME);
    for (i = 0; i < 4; i++) {
        if (g_look[active ? 1 : 0].roundtop && i >= 2) continue;      /* 0.11: XP style - bottom corners stay square */
        RMTB_RoundCornerWin(wdc, sdc, &wr, w, h, r, i,
                            GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), outline);
    }
    ReleaseDC(NULL, sdc);
    ReleaseDC(hwnd, wdc);
}

/* ==========================================================================
   0.6: Rounded corners (of the title strip)

   GENERAL COMMENT
   Windows 3.1 windows are always rectangles - there is no way to cut a window
   into another shape. What we CAN do is round the two top outer corners of the
   title strip (the left end of the system-menu box and the right end of the
   last button) against the window frame behind them: each corner pixel is
   blended between the frame colour and the title strip colour, with smooth
   anti-aliased edges. The window outline itself stays square.
   DUMB EXPLANATION
   We can't change the shape of the window, but we can sand the two top corners
   of the coloured title strip so it looks like a rounded tab sitting in the
   frame.
   ========================================================================== */

/* Round one top corner of a strip. (cx,cy) is the top-left pixel of the r x r
   corner square. right = TRUE for a top-RIGHT corner. 'outside' is the colour
   shown beyond the curve (the frame). Each pixel's blend comes from how much of
   it lies inside the circle (4 x 4 sample points).
   DUMB: "shave the corner into a quarter-circle and soften the edge." */
static void RMTB_RoundOne(HDC dc, int cx, int cy, int r, BOOL right, COLORREF outside)
{
    int dx, dy, mx, sx, sy, cov, inside;
    long ex, ey;
    COLORREF cur;

    for (dy = 0; dy < r; dy++) {
        for (dx = 0; dx < r; dx++) {
            mx = right ? (r - 1 - dx) : dx;           /* mirror for the right-hand corner */
            cov = 0;
            for (sy = 0; sy < 4; sy++) {
                for (sx = 0; sx < 4; sx++) {
                    /* sample point position in 1/8 pixel units, circle centre at (r, r) */
                    ex = (long)mx * 8L + sx * 2L + 1L - (long)r * 8L;
                    ey = (long)dy * 8L + sy * 2L + 1L - (long)r * 8L;
                    inside = (ex * ex + ey * ey <= (long)r * 8L * (long)r * 8L) ? 1 : 0;
                    cov += inside;
                }
            }
            if (cov >= 16) continue;                  /* fully inside the curve: leave as it is */
            cur = GetPixel(dc, cx + dx, cy + dy);
            if (cur == 0xFFFFFFFFUL) continue;        /* not visible (covered): skip */
            SetPixel(dc, cx + dx, cy + dy, RGB(
                (int)((GetRValue(outside) * (16L - cov) + GetRValue(cur) * (long)cov) / 16L),
                (int)((GetGValue(outside) * (16L - cov) + GetGValue(cur) * (long)cov) / 16L),
                (int)((GetBValue(outside) * (16L - cov) + GetBValue(cur) * (long)cov) / 16L)));
        }
    }
}

/* Round the two top outer corners of a title strip that runs from x0 to x1
   (x1 = the first pixel after the strip), top edge at y0, with radius r.
   Exported so RMTBCFG.EXE can show it in its preview.
   DUMB: "round the top-left and top-right corners of the whole title strip." */
void FAR PASCAL _export RMTB_RoundEnds(HDC dc, int x0, int y0, int x1, int r)
{
    COLORREF outside;
    if (!dc || r < 2 || y0 < 1 || x1 - x0 < 4 * r) return;
    if (r > 8) r = 8;
    outside = GetPixel(dc, x0 + r + 2, y0 - 1);              /* the frame colour above the left end */
    if (outside != 0xFFFFFFFFUL) RMTB_RoundOne(dc, x0, y0, r, FALSE, outside);
    outside = GetPixel(dc, x1 - r - 3, y0 - 1);              /* ... and above the right end */
    if (outside != 0xFFFFFFFFUL) RMTB_RoundOne(dc, x1 - r, y0, r, TRUE, outside);
}

/* ==========================================================================
   0.6: Pressing the minimise / maximise buttons (our own mouse tracking)

   GENERAL COMMENT
   When you press one of these buttons Windows normally takes over and draws its
   own grey "pressed" box until you let go, which showed the old look for a
   moment. For these two buttons we now handle the mouse ourselves: we draw the
   chrome button in a pushed-in look, follow the mouse (the button pops back out
   if you slide off it and in again if you slide back on, exactly like a normal
   button), and when you let go over the button we send the usual command
   (minimise, maximise or restore) to the window. The system-menu box is left to
   Windows (its pressed look was already fine).
   DUMB EXPLANATION
   We stand in front of the button, draw our own "pressed" picture, and watch
   the mouse. If you let go while still on the button, we tell the window "OK,
   minimise (or maximise) yourself". If you slide away first, nothing happens.
   ========================================================================== */

#define RMTB_HT_MIN 8                        /* hit-test code: minimise button */
#define RMTB_HT_MAX 9                        /* hit-test code: maximise/restore button */

/* Draw one of the two buttons, pressed or not, straight onto the window.
   DUMB: "show the button pushed in, or popped out." */
static void RMTB_DrawOneButton(HWND hwnd, const RECT FAR *rb, int kind, int pressed, int bstyle, COLORREF flat)
{
    HDC dc = GetWindowDC(hwnd);
    if (!dc) return;
    RMTB_DrawButtonEx(dc, rb->left, rb->top, rb->right - rb->left, rb->bottom - rb->top, kind, pressed, bstyle, flat);
    ReleaseDC(hwnd, dc);
}

/* Handle a mouse press on the minimise (hit = 8) or maximise (hit = 9) button.
   Returns TRUE if we dealt with it (the caller must NOT pass the message on),
   FALSE if we do not know where the button is (the caller lets Windows do it). */
static BOOL RMTB_TrackButton(HWND hwnd, int hit)
{
    RMTB_ENTRY *e = RMTB_Find(hwnd);
    RECT rb, wr, sr;
    MSG msg;
    POINT pt;
    BOOL inside, wasInside, released = FALSE, zoomed;
    int kind;
    UINT cmd;

    if (!e) return FALSE;
    zoomed = IsZoomed(hwnd) ? TRUE : FALSE;
    if (hit == RMTB_HT_MIN) {
        if (!e->hasMin) return FALSE;
        rb = e->rcMin; kind = RMTB_BTN_MIN; cmd = SC_MINIMIZE;
    } else {
        if (!e->hasMax) return FALSE;
        rb = e->rcMax; kind = zoomed ? RMTB_BTN_RESTORE : RMTB_BTN_MAX;
        cmd = zoomed ? SC_RESTORE : SC_MAXIMIZE;
    }

    g_depth++;                               /* keep this DLL loaded while we track the mouse */
    GetWindowRect(hwnd, &wr);
    sr.left = wr.left + rb.left;  sr.right = wr.left + rb.right;     /* the button in screen coordinates */
    sr.top  = wr.top + rb.top;    sr.bottom = wr.top + rb.bottom;

    SetCapture(hwnd);
    inside = TRUE; wasInside = TRUE;
    RMTB_DrawOneButton(hwnd, &rb, kind, 1, g_look[e->active ? 1 : 0].btnstyle, g_look[e->active ? 1 : 0].mid);  /* pushed in */

    if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
        released = TRUE;                     /* the button was already let go: a quick click */
    }
    while (!released) {
        if (!GetMessage(&msg, NULL, 0, 0)) { PostQuitMessage((int)msg.wParam); break; }   /* the program is quitting */
        if (msg.message == WM_MOUSEMOVE || msg.message == WM_NCMOUSEMOVE) {
            GetCursorPos(&pt);
            inside = PtInRect(&sr, pt) ? TRUE : FALSE;
            if (inside != wasInside) {
                wasInside = inside;
                if (IsWindow(hwnd)) RMTB_DrawOneButton(hwnd, &rb, kind, inside ? 1 : 0, g_look[e->active ? 1 : 0].btnstyle, g_look[e->active ? 1 : 0].mid);
            }
        } else if (msg.message == WM_LBUTTONUP || msg.message == WM_NCLBUTTONUP) {
            GetCursorPos(&pt);
            inside = PtInRect(&sr, pt) ? TRUE : FALSE;
            released = TRUE;
        } else if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            inside = FALSE;                  /* Escape cancels */
            released = TRUE;
        } else {
            TranslateMessage(&msg);          /* anything else (repaints, timers) carries on as normal */
            DispatchMessage(&msg);
        }
        if (!IsWindow(hwnd)) break;
    }
    ReleaseCapture();
    if (IsWindow(hwnd)) {
        RMTB_DrawOneButton(hwnd, &rb, kind, 0, g_look[e->active ? 1 : 0].btnstyle, g_look[e->active ? 1 : 0].mid);               /* popped back out */
        if (inside && released) SendMessage(hwnd, WM_SYSCOMMAND, cmd, MAKELONG(pt.x, pt.y));
    }
    g_depth--;
    return TRUE;
}

/* Let RMTBCFG.EXE read RMTHEME.INI with the DLL's own reader, so the settings
   program and the real title bars always agree. 'out' must hold TWO looks:
   out[0] = inactive, out[1] = active.
   DUMB: "hand me the filled-in forms for this settings file." */
int FAR PASCAL _export RMTB_LoadLooks(LPCSTR path, RMTB_LOOK FAR *out, int FAR *enabled)
{
    int probe, dbg, en;
    RMTB_ParseIni(path, out, &en, &probe, &dbg);
    *enabled = en;
    return 1;
}

/* ==========================================================================
   0.16: A PRECISE CLOCK AND A TIMING LOG (PerfLog=1)

   GENERAL COMMENT
   To make things faster we first have to know where the time goes. With PerfLog=1 every Full Window
   Drag writes a short report to RMTBPERF.LOG (next to the DLL): how long a step took on average and at
   worst, split into: moving the window (which includes the glass picture being taken and blurred),
   taking the picture (reading the screen, then blurring), repainting the title bar and frame, and
   handing the processor to other programs. The clock is the 1.19 MHz counter of RMTIMER (if RMTIMER.386
   is installed - it is asked for through its protected-mode entry, INT 2Fh AX=1684h BX=0A71h, function
   000Ch) or else the 1 ms multimedia timer.
   DUMB EXPLANATION
   A stopwatch. We write down how long each part of moving a window took, so the slow part can be found.
   ========================================================================== */
static DWORD RMTB_Now(void);                 /* (defined further down: the 1 ms clock) */
static DWORD g_rmtEntry = 0;                 /* RMTIMER's API entry (selector:offset), 0 = not installed */
static int   g_rmtTried = 0;
static int   g_speed = 0;                    /* 0 = not measured yet, 1 fast, 2 medium, 3 slow */
static DWORD g_benchUs = 0UL;                /* microseconds one test blur took */

#ifdef RMTB_SYNTAXCHECK                      /* (only for checking the code on another computer) */
static DWORD RMTB_RmtCall(unsigned fn) { (void)fn; return 0UL; }
static void  RMTB_RmtFind(void) { }
#else
/* Look for RMTIMER (once). */
static void RMTB_RmtFind(void)
{
    WORD sel = 0, off = 0;
    DWORD magic = 0UL;
    if (g_rmtTried) return;
    g_rmtTried = 1;
    _asm {
        push es
        push di
        xor  di, di
        mov  es, di
        mov  ax, 1684h
        mov  bx, 0A71h
        int  2Fh
        mov  ax, es
        mov  sel, ax
        mov  off, di
        pop  di
        pop  es
    }
    if (!sel && !off) return;
    g_rmtEntry = ((DWORD)sel << 16) | (DWORD)off;
    _asm {
        push es
        push di
        mov  ax, 000Eh                       ; GET_API_INFO: EAX = "RMT1" if all is well
        call DWORD PTR g_rmtEntry
        _emit 0x66                           ; (the 16-bit assembler would not take 'eax' with a C variable: this prefix makes the next store 32 bits wide)
        mov  word ptr magic, ax
        pop  di
        pop  es
    }
    if (magic != 0x31544D52UL) g_rmtEntry = 0UL;
}

/* Low 32 bits of RMTIMER's 1,193,182 Hz counter (function 000Ch). */
static DWORD RMTB_RmtCall(unsigned fn)
{
    DWORD lo = 0UL;
    _asm {
        push es
        push di
        mov  ax, fn
        call DWORD PTR g_rmtEntry
        _emit 0x66                           ; (32-bit store, see above)
        mov  word ptr lo, ax
        pop  di
        pop  es
    }
    return lo;
}
#endif

/* Microseconds since some moment (wraps after an hour or so: only ever SUBTRACT two readings). */
static DWORD RMTB_Micro(void)
{
    RMTB_RmtFind();
    if (g_rmtEntry) {
        DWORD t = RMTB_RmtCall(0x000C);                       /* one reading: ticks of 0.838 microseconds */
        return (t / 1193UL) * 1000UL + ((t % 1193UL) * 838UL) / 1000UL;
    }
    return RMTB_Now() * 1000UL;
}

/* How many microseconds have passed since 'since'. */
static DWORD RMTB_Since(DWORD since) { return RMTB_Micro() - since; }

static DWORD g_pfN, g_pfStep, g_pfStepMax, g_pfMove, g_pfMoveMax, g_pfPaint, g_pfPaintMax, g_pfYield;
static DWORD g_pfCap, g_pfCapMax, g_pfCapN, g_pfRead, g_pfBlur, g_pfT0;
static char  g_perfLabel[48];                 /* 0.19: the name of the test now running (RMTTEST), printed in front of each log block */

static void RMTB_PerfReset(void)
{
    g_pfN = g_pfStep = g_pfStepMax = g_pfMove = g_pfMoveMax = g_pfPaint = g_pfPaintMax = g_pfYield = 0UL;
    g_pfCap = g_pfCapMax = g_pfCapN = g_pfRead = g_pfBlur = 0UL;
    g_pfT0 = RMTB_Micro();
}

/* Add "label avg X.X ms (max Y.Y ms)" to buf. */
static int RMTB_PerfItem(char *buf, int n, const char *label, DWORD total, DWORD count, DWORD mx)
{
    DWORD avg = count ? total / count : 0UL;
    n = RMTB_PutStr(buf, n, 250, label);
    n = RMTB_PutNum(buf, n, 250, avg / 1000UL, 10);  n = RMTB_PutStr(buf, n, 250, ".");
    n = RMTB_PutNum(buf, n, 250, (avg % 1000UL) / 100UL, 10);
    if (mx) {
        n = RMTB_PutStr(buf, n, 250, " ms (max ");
        n = RMTB_PutNum(buf, n, 250, mx / 1000UL, 10);  n = RMTB_PutStr(buf, n, 250, ".");
        n = RMTB_PutNum(buf, n, 250, (mx % 1000UL) / 100UL, 10);
        n = RMTB_PutStr(buf, n, 250, ")");
    } else n = RMTB_PutStr(buf, n, 250, " ms");
    return n;
}

/* Write the report of the drag that has just ended. */
static void RMTB_PerfWrite(int w, int h)
{
    char line[256];
    int n;
    HFILE f;
    DWORD span = RMTB_Since(g_pfT0), rate;

    if (!g_perfPath[0] || g_pfN == 0UL) return;
    rate = span ? (g_pfN * 1000000UL) / span : 0UL;
    n = 0;
    if (g_perfLabel[0]) { n = RMTB_PutStr(line, n, 250, "["); n = RMTB_PutStr(line, n, 250, g_perfLabel); n = RMTB_PutStr(line, n, 250, "] "); }
    n = RMTB_PutStr(line, n, 250, "drag ");  n = RMTB_PutNum(line, n, 250, (unsigned long)w, 10);
    n = RMTB_PutStr(line, n, 250, "x");      n = RMTB_PutNum(line, n, 250, (unsigned long)h, 10);
    n = RMTB_PutStr(line, n, 250, " glass level "); n = RMTB_PutNum(line, n, 250, (unsigned long)(g_look[1].glass ? g_look[1].glassblur : 0), 10);
    n = RMTB_PutStr(line, n, 250, ", clock ");    n = RMTB_PutStr(line, n, 250, g_rmtEntry ? "RMTIMER" : "1 ms timer");
    n = RMTB_PutStr(line, n, 250, ": ");     n = RMTB_PutNum(line, n, 250, g_pfN, 10);
    n = RMTB_PutStr(line, n, 250, " steps, ");  n = RMTB_PutNum(line, n, 250, rate, 10);  n = RMTB_PutStr(line, n, 250, " steps/s");
    n = RMTB_PutStr(line, n, 250, ", cpu ");     n = RMTB_PutStr(line, n, 250, (GetWinFlags() & 0x0008UL) ? "486 or better" : "386");
    n = RMTB_PutStr(line, n, 250, ", test blur "); n = RMTB_PutNum(line, n, 250, g_benchUs, 10);  n = RMTB_PutStr(line, n, 250, " us = class ");
    n = RMTB_PutNum(line, n, 250, (unsigned long)g_speed, 10);  n = RMTB_PutStr(line, n, 250, "\r\n");
    line[n] = 0;
    f = _lopen(g_perfPath, OF_WRITE | OF_SHARE_DENY_NONE);
    if (f == HFILE_ERROR) f = _lcreat(g_perfPath, 0);
    if (f == HFILE_ERROR) return;
    _llseek(f, 0L, 2);
    _lwrite(f, line, n);
    n = 0; n = RMTB_PerfItem(line, n, "  step ", g_pfStep, g_pfN, g_pfStepMax);
    n = RMTB_PerfItem(line, n, " | move (incl. picture) ", g_pfMove, g_pfN, g_pfMoveMax);
    n = RMTB_PutStr(line, n, 250, "\r\n"); line[n] = 0; _lwrite(f, line, n);
    n = 0; n = RMTB_PerfItem(line, n, "  picture ", g_pfCap, g_pfCapN, g_pfCapMax);
    n = RMTB_PerfItem(line, n, " | read ", g_pfRead, g_pfCapN, 0UL);
    n = RMTB_PerfItem(line, n, " | blur ", g_pfBlur, g_pfCapN, 0UL);
    n = RMTB_PutStr(line, n, 250, "\r\n"); line[n] = 0; _lwrite(f, line, n);
    n = 0; n = RMTB_PerfItem(line, n, "  repaint ", g_pfPaint, g_pfN, g_pfPaintMax);
    n = RMTB_PerfItem(line, n, " | yield+wait ", g_pfYield, g_pfN, 0UL);
    n = RMTB_PutStr(line, n, 250, "\r\n"); line[n] = 0; _lwrite(f, line, n);
    _lclose(f);
}

/* ==========================================================================
   0.14: Glass behind the title bar AND the frame (EXPERIMENTAL; GlassBar=1, Vista look)

   GENERAL COMMENT
   Real glass shows what is BEHIND the window, blurred. Windows 3.1x cannot show that live (a
   window hides what is behind it), so we keep a PICTURE of the strip of screen the top of the
   window covers (frame top + title bar), plus a row of colour "chunks" for the left, right and
   bottom borders, taken from the screen just before the window is shown, moved or resized, and
   we paint the glossy bar and the glass frame partly see-through over it (GlassOpacity).
   * WHEN: just before a window is shown (WM_SHOWWINDOW) and before every move or resize
     (WM_POSITIONCHANGING arrives before anything changes). With Full Window Drag that is every
     step of the drag, so the glass follows the window as it moves.
   * WHAT IS BEHIND: pixels outside the window's present rectangle are read from the screen. Pixels
     inside it are what the window itself covers, so they are taken from the PREVIOUS picture
     (moving sideways or upwards reveals real background; moving downwards slides the window over
     background we saw earlier; if the picture does not reach that far its bottom row is repeated,
     and with no picture at all the bar's own colour is used, so a window that was already open
     when RMTBRUN started "learns" its glass as it moves into new places).
   * FAST: the picture is kept at 1/2..1/8 width (so it fits one 64K block); the blur is a running-
     sum box blur (a few additions per pixel, not a loop per neighbour); the screen is read in
     4-row slices; the bar and frame are drawn from the picture with one screen copy for the bar.
   Limits: still not LIVE (a video behind a window does not show through until it moves); the
   unknown parts described above are approximations; maximised, minimised and child windows get no
   glass. Needs Frame = Glass and the "exact" bar drawing method (24-bit display).
   DUMB EXPLANATION
   Just before a window lands somewhere, photograph the screen under its title bar and edges, smudge
   the photo, and paint the bar and edges see-through over it. When the window moves a little, most of
   the new spot was under the window already, so we reuse the old photo and only look at the new
   strip that has just been uncovered.
   ========================================================================== */

typedef struct { HWND hwnd; HWND hwndInsertAfter; int x, y, cx, cy; UINT flags; } RMTB_WPOS;
#define RMTB_SWP_NOSIZE 0x0001U
#define RMTB_SWP_NOMOVE 0x0002U
#define RMTB_SWP_SHOWWINDOW 0x0040U
#ifndef WM_WINDOWPOSCHANGING
#define WM_WINDOWPOSCHANGING 0x0046
#endif
#ifndef WM_SHOWWINDOW
#define WM_SHOWWINDOW 0x0018
#endif
#ifndef SWP_NOSIZE
#define SWP_NOSIZE 0x0001
#define SWP_NOZORDER 0x0004
#define SWP_NOACTIVATE 0x0010
#endif

static void RMTB_GlassFree(RMTB_ENTRY *e)
{
    if (e->gMem) { GlobalUnlock(e->gMem); GlobalFree(e->gMem); }
    e->gMem = 0; e->gBits = 0; e->gValid = FALSE; e->gW = 0; e->gH = 0;
}

/* Box blur of the picture b (gw x gh pixels, 3 bytes each, top-down) IN PLACE, radius rh sideways and rv up and down, 'passes' times
   (2 passes of a box blur look like a soft Gaussian blur). Running sums: each output pixel costs a few
   additions however big r is. DUMB: "smudge the photo, quickly, once or twice." */
static void RMTB_GlassBlur(BYTE FAR *b, int gw, int gh, int rh, int rv, int passes)
{
    HGLOBAL ht;
    BYTE FAR *t;
    int x, y, c, lo, hi, n, ps;
    long s[3], base, o;
    BYTE col[128 * 3];

    ht = GlobalAlloc(GMEM_MOVEABLE, (DWORD)gw * 3UL);
    if (!ht) return;
    t = (BYTE FAR *)GlobalLock(ht);
    if (!t) { GlobalFree(ht); return; }
    for (ps = 0; ps < passes; ps++) {
        for (y = 0; y < gh; y++) {                               /* sideways */
            base = (long)y * gw * 3L;
            for (x = 0; x < gw * 3; x++) t[x] = b[(unsigned)(base + x)];
            s[0] = s[1] = s[2] = 0L; n = 0;
            for (x = 0; x <= rh && x < gw; x++) { for (c = 0; c < 3; c++) s[c] += t[x * 3 + c]; n++; }
            for (x = 0; x < gw; x++) {
                for (c = 0; c < 3; c++) b[(unsigned)(base + x * 3 + c)] = (BYTE)(s[c] / n);
                hi = x + rh + 1; lo = x - rh;
                if (hi < gw) { for (c = 0; c < 3; c++) s[c] += t[hi * 3 + c]; n++; }
                if (lo >= 0) { for (c = 0; c < 3; c++) s[c] -= t[lo * 3 + c]; n--; }
            }
        }
        for (x = 0; x < gw; x++) {                               /* up and down */
            for (y = 0; y < gh; y++) { o = ((long)y * gw + x) * 3L; for (c = 0; c < 3; c++) col[y * 3 + c] = b[(unsigned)(o + c)]; }
            s[0] = s[1] = s[2] = 0L; n = 0;
            for (y = 0; y <= rv && y < gh; y++) { for (c = 0; c < 3; c++) s[c] += col[y * 3 + c]; n++; }
            for (y = 0; y < gh; y++) {
                o = ((long)y * gw + x) * 3L;
                for (c = 0; c < 3; c++) b[(unsigned)(o + c)] = (BYTE)(s[c] / n);
                hi = y + rv + 1; lo = y - rv;
                if (hi < gh) { for (c = 0; c < 3; c++) s[c] += col[hi * 3 + c]; n++; }
                if (lo >= 0) { for (c = 0; c < 3; c++) s[c] -= col[lo * 3 + c]; n--; }
            }
        }
    }
    GlobalUnlock(ht); GlobalFree(ht);
}

/* ---- 0.17: HOW FAST IS THIS COMPUTER? -----------------------------------------------------
   GENERAL COMMENT
   Many people run Windows 3.1x on machines far faster than the original ones. The first time a drag
   needs it, the blur is timed on a small test picture (a few milliseconds). The result puts the
   machine in a class - 1 fast, 2 medium, 3 slow - which decides how patient the drag is before it
   starts refreshing the glass picture less often (fast machines: practically never).
   DUMB EXPLANATION
   A tiny race run once: if the computer finishes it quickly, we ask more of it; if not, we go easy.
   ----------------------------------------------------------------------------------------- */

static void RMTB_Bench(void)
{
    HGLOBAL hb;
    BYTE FAR *b;
    long i, n = 300L * 24L * 3L;
    int runs = 0;
    DWORD t0, t1 = 0UL, dt;

    g_speed = 2;                                                /* if anything goes wrong: assume a medium machine */
    hb = GlobalAlloc(GMEM_MOVEABLE, (DWORD)n);
    if (!hb) return;
    b = (BYTE FAR *)GlobalLock(hb);
    if (!b) { GlobalFree(hb); return; }
    for (i = 0; i < n; i++) b[(unsigned)i] = (BYTE)(i * 7L + (i >> 5));
    t0 = RMTB_Now();
    do { RMTB_GlassBlur(b, 300, 24, 2, 2, 2); runs++; t1 = RMTB_Now(); } while (t1 - t0 < 40UL && runs < 3000);   /* repeat until 40 ms have passed */
    dt = ((t1 - t0) * 1000UL) / (DWORD)runs;                   /* microseconds per blur */
    g_benchUs = dt;
    g_speed = (dt < 3000UL) ? 1 : (dt < 12000UL) ? 2 : 3;
    GlobalUnlock(hb); GlobalFree(hb);
}

/* TRUE if the heavy effects should be left off: Performance=2, or Performance=0 (automatic) on a slow computer. */
static int RMTB_Light(void)
{
    if (g_look[1].perfmode == 2) return 1;
    if (g_look[1].perfmode == 1) return 0;
    if (!g_speed) RMTB_Bench();
    return (g_speed == 3) ? 1 : 0;
}

/* What the OLD picture knew about the spot at SCREEN position (sx, sy), which is inside the window's old
   rectangle (ox0, oy0, ow x oh): from the band, from a border chunk, or (below the band, in the window's
   middle) the band's bottom row repeated. Returns FALSE if there is no usable old picture. */
static BOOL RMTB_OldAt(const RMTB_ENTRY *e, int sx, int sy, int ox0, int oy0, int ow, int oh, int FAR *pb, int FAR *pg, int FAR *pr)
{
    long o, off;
    int rx = sx - ox0, ry = sy - oy0, c, idx, n, side = -1;
    BYTE FAR *raw, FAR *p;

    if (!e->gValid || e->gStale || !e->gBits) return FALSE;
    raw = e->gBits + (unsigned)((long)e->gW * (long)e->gH * 3L);                 /* the un-blurred band is stored after the blurred one */
    if (ry >= e->gH) {
        if (rx < e->gFw) side = 0;
        else if (rx >= ow - e->gFw) side = 1;
        else if (ry >= oh - e->gFw) side = 2;
        else ry = e->gH - 1;                                                    /* middle of the window: repeat the band's last row */
    }
    if (side < 0) {
        c = RMTB_FDiv(sx, e->gS) - e->gC0;
        if (c < 0) c = 0;
        if (c >= e->gW) c = e->gW - 1;
        if (ry < 0) ry = 0;
        if (ry >= e->gH) ry = e->gH - 1;
        o = ((long)ry * e->gW + c) * 3L;
        *pb = raw[(unsigned)o]; *pg = raw[(unsigned)(o + 1)]; *pr = raw[(unsigned)(o + 2)];
        return TRUE;
    }
    n = (side == 0) ? e->gNL : (side == 1) ? e->gNR : e->gNB;
    idx = (side == 2) ? RMTB_FDiv(sx, RMTB_FRAME_SEG) - e->gB0 : RMTB_FDiv(sy, RMTB_FRAME_SEG) - e->gL0;
    off = 2L * (long)e->gW * (long)e->gH * 3L;
    if (side >= 1) off += 3L * e->gNL;
    if (side >= 2) off += 3L * e->gNR;
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    p = e->gBits + (unsigned)off;
    *pb = p[idx * 3]; *pg = p[idx * 3 + 1]; *pr = p[idx * 3 + 2];
    return TRUE;
}

/* ---- 0.18: THE DESKTOP BACKDROP -----------------------------------------------------------
   GENERAL COMMENT
   One small, blurred picture of the whole desktop (the wallpaper, or the desktop colour), made the first
   time it is needed from the wallpaper file named in WIN.INI ([Desktop] Wallpaper, TileWallpaper; 8-bit and
   24-bit uncompressed .BMP files). It never goes out of date because it does not contain windows, so:
     * GlassSource=1 ("desktop only", like Windows 11 Mica) uses it all the time - nothing to capture while a
       window moves, so it is very quick and the glass moves exactly with the screen;
     * live glass falls back to it when a window behind has changed (see below), instead of showing a
       picture of a window that has since gone.
   It is thrown away when RMTBRUN reloads the settings.
   DUMB EXPLANATION
   A tiny blurry photo of the empty desktop, kept so we always know what is "really" at the back.
   ----------------------------------------------------------------------------------------- */
static void RMTB_BackdropFree(void)
{
    if (g_bdMem) { GlobalUnlock(g_bdMem); GlobalFree(g_bdMem); }
    g_bdMem = 0; g_bd = 0; g_bdState = 0;
}

static long RMTB_Le32(const BYTE FAR *p) { return (long)p[0] | ((long)p[1] << 8) | ((long)p[2] << 16) | ((long)p[3] << 24); }

static BOOL RMTB_BackdropEnsure(void)
{
    static char name[144], path[160];
    int sw, sh, S = 8, cw, ch, cx, cy, si, sj, k, px, py, wx, wy, nin, lv, r, ox = 0, oy = 0, tile, bpp = 0, bw0 = 0, bh0 = 0, i;
    long stride = 0, offBits = 0, a0, a1, a2, fileRow;
    BYTE hdr[54];
    BYTE FAR *row = 0, FAR *pix;
    HGLOBAL hrow = 0;
    HFILE f = HFILE_ERROR;
    COLORREF dcol;
    BOOL bottomUp = TRUE, haveBmp = FALSE;

    if (g_bdState == 1) return TRUE;
    if (g_bdState == 2) { if (RMTB_Now() < g_bdRetry) return FALSE; g_bdState = 0; }      /* 0.20: not for ever */
    g_bdState = 2;                                                  /* (assume failure; changed below) */
    g_bdRetry = RMTB_Now() + 3000UL;
    sw = GetSystemMetrics(SM_CXSCREEN); sh = GetSystemMetrics(SM_CYSCREEN);
    while (((long)((sw + S - 1) / S) * ((sh + S - 1) / S) * 3L > 56000L) || ((sh + S - 1) / S) > 120) S += 2;
    cw = (sw + S - 1) / S; ch = (sh + S - 1) / S;
    g_bdMem = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, (DWORD)cw * (DWORD)ch * 3UL);
    if (!g_bdMem) return FALSE;
    g_bd = (BYTE FAR *)GlobalLock(g_bdMem);
    if (!g_bd) { GlobalFree(g_bdMem); g_bdMem = 0; return FALSE; }
    dcol = GetSysColor(COLOR_BACKGROUND);
    for (i = 0; i < cw * ch; i++) { g_bd[(unsigned)((long)i * 3L)] = GetBValue(dcol); g_bd[(unsigned)((long)i * 3L + 1)] = GetGValue(dcol); g_bd[(unsigned)((long)i * 3L + 2)] = GetRValue(dcol); }

    name[0] = 0;                                                    /* the wallpaper file, if any */
    GetProfileString("Desktop", "Wallpaper", "", name, sizeof(name));
    tile = GetProfileInt("Desktop", "TileWallpaper", 0);
    if (name[0] && lstrcmpi(name, "(None)") != 0) {
        for (k = 0, i = 0; name[k]; k++) if (name[k] == '\\' || name[k] == ':') i = 1;
        if (i) lstrcpy(path, name);
        else { GetWindowsDirectory(path, 120); lstrcat(path, "\\"); lstrcat(path, name); }
        f = _lopen(path, OF_READ);
    }
    if (f != HFILE_ERROR) {
        if (_lread(f, hdr, 54) == 54 && hdr[0] == 'B' && hdr[1] == 'M' && RMTB_Le32(hdr + 14) == 40L) {
            offBits = RMTB_Le32(hdr + 10); bw0 = (int)RMTB_Le32(hdr + 18); bh0 = (int)RMTB_Le32(hdr + 22);
            bpp = (int)hdr[28] | ((int)hdr[29] << 8);
            if (RMTB_Le32(hdr + 30) == 0L && (bpp == 8 || bpp == 24) && bw0 > 0 && bw0 <= 8000) {
                if (bh0 < 0) { bh0 = -bh0; bottomUp = FALSE; }
                if (bh0 > 0 && bh0 <= 8000) {
                    stride = (((long)bw0 * bpp + 31L) / 32L) * 4L;
                    hrow = GlobalAlloc(GMEM_MOVEABLE, 1024UL + (DWORD)stride);
                    if (hrow) {
                        row = (BYTE FAR *)GlobalLock(hrow);
                        if (row && (bpp == 24 || (_llseek(f, 54L, 0) >= 0 && _lread(f, row, 1024) == 1024))) haveBmp = TRUE;
                    }
                }
            }
        }
    }
    if (haveBmp) {
        ox = tile ? 0 : (sw - bw0) / 2; oy = tile ? 0 : (sh - bh0) / 2;
        for (cy = 0; cy < ch; cy++) {
            for (si = 0; si < 3; si++) {                            /* three sample rows per cell row */
                py = cy * S + (S * (2 * si + 1)) / 6;
                wy = tile ? py % bh0 : py - oy;
                if (wy >= 0 && wy < bh0) {
                    fileRow = bottomUp ? (long)(bh0 - 1 - wy) : (long)wy;
                    if (_llseek(f, offBits + fileRow * stride, 0) < 0 || _lread(f, row + 1024, (UINT)stride) != (UINT)stride) wy = -1;
                }
                for (cx = 0; cx < cw; cx++) {
                    a0 = a1 = a2 = 0L; nin = 0;
                    for (sj = 0; sj < 3; sj++) {                    /* three sample columns */
                        px = cx * S + (S * (2 * sj + 1)) / 6;
                        wx = tile ? px % bw0 : px - ox;
                        if (wy >= 0 && wx >= 0 && wx < bw0) {
                            if (bpp == 24) { pix = row + 1024 + (unsigned)((long)wx * 3L); a0 += pix[0]; a1 += pix[1]; a2 += pix[2]; }
                            else { pix = row + (unsigned)((long)row[1024 + wx] * 4L); a0 += pix[0]; a1 += pix[1]; a2 += pix[2]; }
                            nin++;
                        }
                    }
                    a0 += (long)(3 - nin) * GetBValue(dcol); a1 += (long)(3 - nin) * GetGValue(dcol); a2 += (long)(3 - nin) * GetRValue(dcol);
                    i = (int)(((long)cy * cw + cx) * 3L);
                    if (si == 0) { g_bd[i] = (BYTE)(a0 / 3L); g_bd[i + 1] = (BYTE)(a1 / 3L); g_bd[i + 2] = (BYTE)(a2 / 3L); }
                    else { g_bd[i] = (BYTE)((g_bd[i] * si + a0 / 3L) / (si + 1)); g_bd[i + 1] = (BYTE)((g_bd[i + 1] * si + a1 / 3L) / (si + 1)); g_bd[i + 2] = (BYTE)((g_bd[i + 2] * si + a2 / 3L) / (si + 1)); }
                }
            }
        }
    }
    if (hrow) { GlobalUnlock(hrow); GlobalFree(hrow); }
    if (f != HFILE_ERROR) _lclose(f);
    lv = g_look[1].glassblur;                                       /* a little extra blur for the higher levels */
    r = (lv <= 3) ? 0 : (lv <= 6) ? 1 : 2;
    if (r > 0) RMTB_GlassBlur(g_bd, cw, ch, r, r, 1);
    g_bdW = cw; g_bdH = ch; g_bdS = S; g_bdState = 1;
    return TRUE;
}

/* Take the new picture for a window that will be at (nx, ny), ncx x ncy, with a band H rows tall and
   frame thickness fw. haveOld = the window is showing now at (ox0, oy0, ow x oh): the pixels inside that
   rectangle are not real background, so they come from the old picture (or the desktop backdrop if the
   old picture is out of date). The picture sits on the SCREEN's grid of cells, so reusing old cells never
   moves or smears them. Returns TRUE if the entry now has a picture. */
static BOOL RMTB_GlassCapture(RMTB_ENTRY *e, int nx, int ny, int ncx, int ncy, int H, int fw,
                              BOOL haveOld, int ox0, int oy0, int ow, int oh)
{
    int gS, gW, c0, c1, nL, nR, nB, l0, b0, y0, r, k, j, i, rows, rowBytes, ax, ay, sxc, cnt, sw, shh, t, n, depth, wcap, lv;
    int chunk = 4, b, g, rr, sb, sg, sr;
    long band, total;
    HGLOBAL hNew, hRaw;
    BYTE FAR *nb, FAR *rawBand, FAR *raw, FAR *p, FAR *arr;
    HDC sdc, mdc;
    HBITMAP bmp, oldb;
    BITMAPINFOHEADER bih;
    BOOL ok = FALSE, ins, haveBack;
    BYTE tint[3];
    DWORD pt0 = 0UL, pt1 = 0UL, pt2 = 0UL;
    COLORREF tc = g_look[1].mid, c;
    BYTE tmp[130 * 3];
    static const int lsc[8] = { 2, 2, 3, 3, 4, 6, 8, 8 };
    static const int lrd[8] = { 1, 2, 2, 2, 3, 3, 3, 4 }, lrv[8] = { 1, 1, 2, 2, 2, 3, 3, 4 }, lps[8] = { 1, 1, 1, 2, 2, 2, 2, 2 };

    if (ncx < 60 || ncx > 2000 || ncy < 40 || ncy > 1400 || H < 8 || H > 40 || fw < 2 || fw > 20) return FALSE;
    if (g_look[1].perflog) pt0 = RMTB_Micro();
    lv = g_look[1].glassblur;
    if (lv < 1) lv = 1;
    if (lv > 8) lv = 8;
    gS = lsc[lv - 1];
    for (;;) {                                                       /* the picture's columns sit on the screen grid */
        c0 = RMTB_FDiv(nx, gS); c1 = RMTB_FDiv(nx + ncx - 1, gS); gW = c1 - c0 + 1;
        if ((long)gW * H * 3L <= 30000L || gS >= 8) break;
        gS++;
    }
    l0 = RMTB_FDiv(ny, RMTB_FRAME_SEG);  nL = nR = RMTB_FDiv(ny + ncy - 1, RMTB_FRAME_SEG) - l0 + 1;
    b0 = RMTB_FDiv(nx, RMTB_FRAME_SEG);  nB = RMTB_FDiv(nx + ncx - 1, RMTB_FRAME_SEG) - b0 + 1;
    if (nL > 120 || nB > 120) return FALSE;
    band = (long)gW * H * 3L;
    total = 2L * band + 3L * (nL + nR + nB);
    wcap = gW * gS;
    sw = GetSystemMetrics(SM_CXSCREEN); shh = GetSystemMetrics(SM_CYSCREEN);
    rowBytes = ((wcap * 3 + 3) / 4) * 4;
    tint[0] = (BYTE)GetBValue(tc); tint[1] = (BYTE)GetGValue(tc); tint[2] = (BYTE)GetRValue(tc);
    haveBack = RMTB_BackdropEnsure();
    hNew = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, (DWORD)total);
    hRaw = GlobalAlloc(GMEM_MOVEABLE, (DWORD)rowBytes * (DWORD)chunk);
    if (!hNew || !hRaw) { if (hNew) GlobalFree(hNew); if (hRaw) GlobalFree(hRaw); return FALSE; }
    nb = (BYTE FAR *)GlobalLock(hNew);
    raw = (BYTE FAR *)GlobalLock(hRaw);
    rawBand = nb + (unsigned)band;
    sdc = GetDC(NULL);
    mdc = sdc ? CreateCompatibleDC(sdc) : 0;
    bmp = mdc ? CreateCompatibleBitmap(sdc, wcap, chunk) : 0;
    if (nb && raw && sdc && mdc && bmp) {
        oldb = SelectObject(mdc, bmp);
        bih.biSize = sizeof(BITMAPINFOHEADER); bih.biWidth = wcap; bih.biHeight = chunk; bih.biPlanes = 1;
        bih.biBitCount = 24; bih.biCompression = BI_RGB; bih.biSizeImage = 0;
        bih.biXPelsPerMeter = 0; bih.biYPelsPerMeter = 0; bih.biClrUsed = 0; bih.biClrImportant = 0;
        ok = TRUE;
        /* ---- the band: read the screen in 4-row slices; inside the old window use the old picture ---- */
        for (y0 = 0; y0 < H && ok; y0 += chunk) {
            rows = (H - y0 < chunk) ? H - y0 : chunk;
            BitBlt(mdc, 0, 0, wcap, rows, sdc, c0 * gS, ny + y0, SRCCOPY);
            bih.biHeight = rows;
            if (GetDIBits(mdc, bmp, 0, rows, raw, (BITMAPINFO FAR *)&bih, DIB_RGB_COLORS) != rows) { ok = FALSE; break; }
            for (r = 0; r < rows; r++) {
                p = raw + (unsigned)((long)(rows - 1 - r) * rowBytes);              /* DIB rows run bottom-up */
                ay = ny + y0 + r;
                for (k = 0; k < gW; k++) {
                    ax = (c0 + k) * gS;                                              /* left edge of this cell (screen) */
                    sxc = ax + gS / 2;
                    ins = (haveOld && sxc >= ox0 && sxc < ox0 + ow && ay >= oy0 && ay < oy0 + oh);
                    sb = sg = sr = 0; cnt = 0;
                    if (ins) {
                        if (RMTB_OldAt(e, sxc, ay, ox0, oy0, ow, oh, &b, &g, &rr)) { sb = b; sg = g; sr = rr; cnt = 1; }
                        else if (haveBack) { c = RMTB_BackAt(sxc, ay); sb = GetBValue(c); sg = GetGValue(c); sr = GetRValue(c); cnt = 1; }
                    } else {
                        for (j = 0; j < gS; j++) {
                            if (ax + j < 0 || ax + j >= sw) continue;
                            sb += p[(k * gS + j) * 3]; sg += p[(k * gS + j) * 3 + 1]; sr += p[(k * gS + j) * 3 + 2]; cnt++;
                        }
                        if (cnt) { sb /= cnt; sg /= cnt; sr /= cnt; cnt = 1; }
                    }
                    i = (int)(((long)(y0 + r) * gW + k) * 3L);
                    if (cnt) { rawBand[i] = (BYTE)sb; rawBand[i + 1] = (BYTE)sg; rawBand[i + 2] = (BYTE)sr; }
                    else     { rawBand[i] = tint[0]; rawBand[i + 1] = tint[1]; rawBand[i + 2] = tint[2]; }     /* nothing known: the bar's own colour */
                }
            }
        }
        if (g_look[1].perflog) pt1 = RMTB_Micro();
        if (ok) {                                                                   /* blurred copy of the raw band */
            long q;
            for (q = 0L; q < band; q++) nb[(unsigned)q] = rawBand[(unsigned)q];
            RMTB_GlassBlur(nb, gW, H, lrd[lv - 1], lrv[lv - 1], lps[lv - 1]);
        }
        if (g_look[1].perflog) pt2 = RMTB_Micro();
        /* ---- the left, right and bottom borders: one averaged colour per 24-pixel chunk, on the screen grid ---- */
        for (t = 0; t < 3 && ok; t++) {
            n = (t == 2) ? nB : nL;
            arr = nb + (unsigned)(2L * band) + (unsigned)(t >= 1 ? 3L * nL : 0L) + (unsigned)(t >= 2 ? 3L * nR : 0L);
            for (i = 0; i < n; i++) {
                sb = sg = sr = cnt = 0;
                for (j = 0; j < 3; j++) {                                           /* three samples across the border's thickness */
                    depth = (j == 0) ? 1 : (j == 1) ? fw / 2 : fw - 1;
                    if (t == 0)      { ax = nx + depth;                ay = (l0 + i) * RMTB_FRAME_SEG + RMTB_FRAME_SEG / 2; }
                    else if (t == 1) { ax = nx + ncx - 1 - depth;      ay = (l0 + i) * RMTB_FRAME_SEG + RMTB_FRAME_SEG / 2; }
                    else             { ax = (b0 + i) * RMTB_FRAME_SEG + RMTB_FRAME_SEG / 2; ay = ny + ncy - 1 - depth; }
                    ins = (haveOld && ax >= ox0 && ax < ox0 + ow && ay >= oy0 && ay < oy0 + oh);
                    if (ins) {
                        if (RMTB_OldAt(e, ax, ay, ox0, oy0, ow, oh, &b, &g, &rr)) { sb += b; sg += g; sr += rr; cnt++; }
                        else if (haveBack) { c = RMTB_BackAt(ax, ay); sb += GetBValue(c); sg += GetGValue(c); sr += GetRValue(c); cnt++; }
                    } else if (ax >= 0 && ax < sw && ay >= 0 && ay < shh) {
                        c = GetPixel(sdc, ax, ay);
                        if (c != 0xFFFFFFFFUL) { sb += GetBValue(c); sg += GetGValue(c); sr += GetRValue(c); cnt++; }
                    }
                }
                if (cnt) { tmp[i * 3] = (BYTE)(sb / cnt); tmp[i * 3 + 1] = (BYTE)(sg / cnt); tmp[i * 3 + 2] = (BYTE)(sr / cnt); }
                else     { tmp[i * 3] = tint[0]; tmp[i * 3 + 1] = tint[1]; tmp[i * 3 + 2] = tint[2]; }
            }
            for (i = 0; i < n; i++) {                                               /* smooth neighbours (radius 1) */
                int a = (i > 0) ? i - 1 : i, z = (i < n - 1) ? i + 1 : i;
                for (j = 0; j < 3; j++) arr[i * 3 + j] = (BYTE)((tmp[a * 3 + j] + tmp[i * 3 + j] * 2 + tmp[z * 3 + j]) / 4);
            }
        }
        SelectObject(mdc, oldb);
    }
    if (bmp) DeleteObject(bmp);
    if (mdc) DeleteDC(mdc);
    if (sdc) ReleaseDC(NULL, sdc);
    GlobalUnlock(hRaw); GlobalFree(hRaw);
    if (ok && g_look[1].perflog) {                                                    /* timings */
        DWORD tt = pt2 - pt0;
        g_pfCapN++; g_pfCap += tt; if (tt > g_pfCapMax) g_pfCapMax = tt;
        g_pfRead += pt1 - pt0; g_pfBlur += pt2 - pt1;
    }
    if (ok) {                                                                        /* keep the new picture, drop the old one */
        RMTB_GlassFree(e);
        e->gMem = hNew; e->gBits = nb; e->gW = gW; e->gH = H; e->gS = gS;
        e->gNL = nL; e->gNR = nR; e->gNB = nB; e->gFw = fw; e->gC0 = c0; e->gL0 = l0; e->gB0 = b0;
        e->gValid = TRUE; e->gStale = FALSE;
        return TRUE;
    }
    GlobalUnlock(hNew); GlobalFree(hNew);
    return FALSE;
}

/* How tall the band should be and how thick the frame is (from what we know of the window). */
static void RMTB_GlassGeom(const RMTB_ENTRY *e, int FAR *H, int FAR *fw)
{
    *fw = e->hasBar ? e->barT : GetSystemMetrics(SM_CXFRAME);
    if (*fw < 2) *fw = 2;
    *H = e->hasBar ? e->barT + e->barH + 3 : *fw + 22;
    if (*H > 40) *H = 40;
}

#define RMTB_REPAINT_TIMER 0x7E56            /* 0.18: "paint this window's bar again in a moment" */

/* ---- 0.18: WHAT IS BEHIND A GLASS BAR HAS CHANGED -----------------------------------------------
   When a window is moved, hidden, minimised or closed, every glass bar of a window ABOVE it that overlaps
   the old or the new place now has a picture that may be out of date, and we cannot look underneath those
   windows to take a new one. They are marked "stale": they show the desktop backdrop instead (until they
   are moved or shown again and a fresh picture is taken), and are repainted in a moment.
   DUMB EXPLANATION
   Something behind the glass moved away, so what we remembered is wrong; show the plain desktop instead. */
static void RMTB_GlassStaleFor(HWND w, const RECT FAR *r1, const RECT FAR *r2)
{
    RECT gr;
    int i;
    HWND h;

    if (GetWindowLong(w, GWL_STYLE) & WS_CHILD) return;
    for (i = 0; i < RMTB_MAX_WINDOWS; i++) {
        RMTB_ENTRY *g = &g_tab[i];
        BOOL hit;
        if (!g->hwnd || g->hwnd == w || !g->gValid || g->gStale) continue;
        if (!IsWindowVisible(g->hwnd) || IsIconic(g->hwnd)) continue;
        GetWindowRect(g->hwnd, &gr);
        gr.bottom = gr.top + g->gH;                                          /* only the glass strip at the top matters */
        hit = !(r1->left >= gr.right || r1->right <= gr.left || r1->top >= gr.bottom || r1->bottom <= gr.top);
        if (!hit && r2) hit = !(r2->left >= gr.right || r2->right <= gr.left || r2->top >= gr.bottom || r2->bottom <= gr.top);
        if (!hit) continue;
        for (h = GetWindow(g->hwnd, GW_HWNDNEXT); h && h != w; h = GetWindow(h, GW_HWNDNEXT)) ;   /* is w below g in the stack? */
        if (h != w) continue;
        g->gStale = TRUE;
        SetTimer(g->hwnd, RMTB_REPAINT_TIMER, 60, NULL);
    }
}

/* A window is about to be shown (WM_SHOWWINDOW): everything under it is still real background. */
static void RMTB_GlassShow(HWND hwnd, RMTB_ENTRY *e)
{
    RECT wr;
    int H, fw;
    DWORD st = GetWindowLong(hwnd, GWL_STYLE);
    if ((st & WS_CHILD) || IsIconic(hwnd) || IsZoomed(hwnd)) return;
    GetWindowRect(hwnd, &wr);
    RMTB_GlassGeom(e, &H, &fw);
    RMTB_GlassCapture(e, wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top, H, fw, FALSE, 0, 0, 0, 0);
}

static int g_glSkip = 0;                      /* when steps are slow, reuse the last picture for this many steps */

/* A window is about to be moved or resized (WM_WINDOWPOSCHANGING, before anything changes).
   DUMB: "photograph the spot where the window is about to land." */
static void RMTB_GlassPrepare(HWND hwnd, RMTB_ENTRY *e, RMTB_WPOS FAR *wp)
{
    RECT wr, nr;
    BOOL vis = IsWindowVisible(hwnd) ? TRUE : FALSE, show = (wp->flags & RMTB_SWP_SHOWWINDOW) ? TRUE : FALSE;
    int nx, ny, ncx, ncy, H, fw;
    DWORD st = GetWindowLong(hwnd, GWL_STYLE);

    GetWindowRect(hwnd, &wr);
    nx  = (wp->flags & RMTB_SWP_NOMOVE) ? wr.left : wp->x;
    ny  = (wp->flags & RMTB_SWP_NOMOVE) ? wr.top  : wp->y;
    ncx = (wp->flags & RMTB_SWP_NOSIZE) ? wr.right - wr.left : wp->cx;
    ncy = (wp->flags & RMTB_SWP_NOSIZE) ? wr.bottom - wr.top : wp->cy;
    nr.left = nx; nr.top = ny; nr.right = nx + ncx; nr.bottom = ny + ncy;
    if (vis && !show && (nx != wr.left || ny != wr.top || ncx != wr.right - wr.left || ncy != wr.bottom - wr.top))
        RMTB_GlassStaleFor(hwnd, &wr, &nr);                  /* windows above this one now have a doubtful picture */
    if ((st & WS_CHILD) || IsIconic(hwnd) || IsZoomed(hwnd)) return;
    if (vis && !show && nx == wr.left && ny == wr.top && ncx == wr.right - wr.left && ncy == wr.bottom - wr.top) return;   /* nothing moves */
    if (g_glSkip > 0 && vis && !show && e->gValid) { g_glSkip--; return; }                 /* slow step: skip the picture this time */
    RMTB_GlassGeom(e, &H, &fw);
    RMTB_GlassCapture(e, nx, ny, ncx, ncy, H, fw, (BOOL)(vis && !show), wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top);
}

/* ==========================================================================
   0.12: Modern menus (MenuStyle=2) - an EXPERIMENTAL feature

   GENERAL COMMENT
   Windows draws menu bars and drop-down menus itself, in flat system colours with the
   old system font. To change that, every menu item is turned into an "owner-drawn" item:
   Windows then asks the window (here: our code, which sits in front of every window's
   procedure) to measure and draw each item, and we paint it ourselves - a glossy
   gradient menu bar, a coloured drop-down, a highlight bar for the selected item, smooth
   text in the font and size you choose, tick marks, arrows for sub-menus and underlined
   shortcut letters.
   How it works in practice:
     * When a window is activated (menu bar) or a drop-down is about to open
       (WM_INITMENUPOPUP, after the program has updated its items), every text item of
       that menu is replaced by an owner-drawn one. The item's text, number and flags are
       remembered in a table so they can be drawn, and put back later.
     * WM_MEASUREITEM / WM_DRAWITEM for these items are answered here and never reach the
       program. WM_MENUCHAR (Alt+letter shortcuts) is answered from the table too.
     * Switching the option off, or closing RMTBRUN, puts every item back as ordinary text.
   Limits: not every program is happy about its menu items changing; programs that read
   their own menu text back (GetMenuString) see nothing for converted items; the system
   menu (the box at the left of the title bar) is left alone. If a program misbehaves, set
   MenuStyle=0 (or 1 = colours only) and restart it.
   DUMB EXPLANATION
   Normally Windows paints each menu entry. With this switched on, we tell Windows "don't
   bother, we'll paint them", and then paint each entry in a nicer style ourselves.
   ========================================================================== */

#define RMTB_MENU_MAGIC 0x524DU              /* "RM": marks items that are ours (high word of the item data) */
#define RMTB_MI_MAX 360
#define RMTB_MK_POPUP 0                      /* kinds of menu item for the painter */
#define RMTB_MK_BAR   1
#define RMTB_MK_SEP   2

typedef struct {
    HMENU owner;                             /* the menu the item lives in (0 = this table slot is free) */
    HMENU sub;                               /* the sub-menu it opens (0 = none) */
    HWND  win;                               /* the window whose menu bar it belongs to (bar items only) */
    WORD  mflags;                            /* the item's original flags (grayed, checked, ...) */
    int   pos;                               /* its position in the menu */
    int   id;                                /* its command number */
    int   kind;                              /* RMTB_MK_xxx */
    int   bar;                               /* 1 = an item of a menu bar */
    char  text[44];                          /* its original text, e.g. "&Open...\tCtrl+O" */
    int   xl, xr, yt, yb;                    /* 0.15: where a bar item was last drawn (window coordinates) */
} RMTB_MI;
#define RMTB_ODS_HOVER 0x4000U               /* 0.15: our own extra item state: the mouse is over it */

static HGLOBAL g_miMem = 0;
static RMTB_MI FAR *g_mi = 0;

static COLORREF RMTB_LerpCol(COLORREF a, COLORREF b, long t256)
{
    return RGB(RMTB_Lerp(GetRValue(a), GetRValue(b), t256), RMTB_Lerp(GetGValue(a), GetGValue(b), t256),
               RMTB_Lerp(GetBValue(a), GetBValue(b), t256));
}

/* Split "&File\tCtrl+F" into the label (without the &) and the shortcut text; returns the
   position of the underlined letter in the label (-1 if none).
   DUMB: "separate the words, the shortcut and the underlined letter." */
static int RMTB_MenuSplit(const char FAR *src, char *label, int lcap, char *accel, int acap)
{
    int i = 0, o = 0, mn = -1, a = 0;
    BOOL inAccel = FALSE;
    accel[0] = 0;
    while (src[i]) {
        if (src[i] == '\t') { inAccel = TRUE; i++; continue; }
        if (!inAccel) {
            if (src[i] == '&' && src[i + 1] == '&') { if (o < lcap - 1) label[o++] = '&'; i += 2; continue; }
            if (src[i] == '&' && src[i + 1]) { mn = o; i++; continue; }
            if (o < lcap - 1) label[o++] = src[i];
        } else {
            if (a < acap - 1) accel[a++] = src[i];
        }
        i++;
    }
    label[o] = 0; accel[a] = 0;
    return mn;
}

/* The font a look uses for menus: its own menu font, else the title bar font, else Arial. */
static const char FAR *RMTB_MenuFontName(const RMTB_LOOK FAR *lk)
{
    if (lk->menufont[0]) return lk->menufont;
    if (lk->font[0]) return lk->font;
    return "Arial";
}

/* Width and height an item needs. DUMB: "how big must this menu entry be?" */
static void RMTB_MiSize(const RMTB_LOOK FAR *lk, const char FAR *text, int kind, int hasSub, UINT FAR *wd, UINT FAR *ht)
{
    char label[44], accel[24];
    int tw, aw = 0, sz = lk->menusize, sm = lk->menusmooth ? 3 : 0;
    HDC dc;

    if (kind == RMTB_MK_SEP) { *wd = 20; *ht = 9; return; }
    RMTB_MenuSplit(text, label, sizeof(label), accel, sizeof(accel));
    dc = GetDC(NULL);
    tw = dc ? RMTB_DrawTextAt(dc, 0, 0, label, RMTB_MenuFontName(lk), sz, 0, 0, 0L, sm, 1) : lstrlen(label) * 7;
    if (accel[0] && dc) aw = RMTB_DrawTextAt(dc, 0, 0, accel, RMTB_MenuFontName(lk), sz, 0, 0, 0L, sm, 1);
    if (dc) ReleaseDC(NULL, dc);
    if (kind == RMTB_MK_BAR) { *wd = (UINT)(tw + 22); *ht = (UINT)(sz + 9); return; }
    *wd = (UINT)(28 + tw + (aw ? 28 + aw : 0) + 26);
    *ht = (UINT)(sz + 9);
    (void)hasSub;
}

/* Paint one menu item (or one bar item, or a separator) into the rectangle rc of dc,
   using the menu colours and font of look lk. state = ODS_xxx flags (selected, grayed,
   checked). Used for real menus and for the settings program's sample.
   DUMB: "paint one menu entry: background, tick, words, shortcut, arrow." */
static void RMTB_PaintMenuItem(HDC dc, const RECT FAR *rc, const char FAR *src, int kind, int hasSub,
                               UINT state, const RMTB_LOOK FAR *lk)
{
    int w = rc->right - rc->left, h = rc->bottom - rc->top, row, mn, tx, ty, aw, sz = lk->menusize, sm = lk->menusmooth ? 3 : 0;
    char label[44], accel[24], pre[44];
    HDC md = 0;
    HBITMAP mb = 0, ob = 0;
    HDC t;
    int ox, oy;
    COLORREF bg, fg, hiTop, hiBot, col;
    BOOL hov = ((state & RMTB_ODS_HOVER) && lk->hover) ? TRUE : FALSE;
    BOOL sel = (state & ODS_SELECTED) ? TRUE : FALSE, gray = (state & (ODS_GRAYED | ODS_DISABLED)) ? TRUE : FALSE;
    const char FAR *fn = RMTB_MenuFontName(lk);
    POINT pt[3];
    HPEN pen, op;
    HBRUSH hb, obr;

    if (w < 4 || h < 4) return;
    md = CreateCompatibleDC(dc);
    if (md) mb = CreateCompatibleBitmap(dc, w, h);
    if (md && mb) { ob = SelectObject(md, mb); t = md; ox = 0; oy = 0; }
    else          { t = dc; ox = rc->left; oy = rc->top; }

    hiTop = RMTB_LerpCol(lk->menuhi, RGB(255, 255, 255), 70L);
    hiBot = RMTB_LerpCol(lk->menuhi, RGB(0, 0, 0), 80L);
    /* background: the bar is a vertical gradient, a drop-down is flat, the selected item is highlighted */
    for (row = 0; row < h; row++) {
        long tt = (h > 1) ? 256L * row / (long)(h - 1) : 0L;
        if (sel && kind != RMTB_MK_SEP) {
            col = RMTB_LerpCol(hiTop, hiBot, tt);
            if (lk->hover & 1)                                                                       /* 0.20: a clear glass glow on the lit item: bright top half, softer bottom half */
                col = RMTB_LerpCol(col, RGB(255, 255, 255), (row < h / 2) ? 92L : 30L);
        } else if (kind == RMTB_MK_BAR) {
            col = RMTB_LerpCol(lk->menubar0, lk->menubar1, tt);
            if (hov && (lk->hover & 1)) col = RMTB_LerpCol(col, RGB(255, 255, 255), 62L);     /* 0.15: hover glow */
        } else col = lk->menupopup;
        RMTB_FillRC(t, col, ox, oy + row, ox + w, oy + row + 1);
    }
    if ((hov && (lk->hover & 2)) || (sel && kind != RMTB_MK_SEP && lk->hover)) {   /* outline (0.20: always round the lit item of an open menu) */   /* hover outline (0.19: also round the item the mouse is on in an open menu) */
        col = RMTB_LerpCol(lk->menuhi, RGB(255, 255, 255), 90L);
        RMTB_FillRC(t, col, ox, oy, ox + w, oy + 1);        RMTB_FillRC(t, col, ox, oy + h - 1, ox + w, oy + h);
        RMTB_FillRC(t, col, ox, oy, ox + 1, oy + h);        RMTB_FillRC(t, col, ox + w - 1, oy, ox + w, oy + h);
    }
    bg = (kind == RMTB_MK_BAR) ? RMTB_LerpCol(lk->menubar0, lk->menubar1, 128L) : lk->menupopup;
    fg = lk->menutext;
    if (sel && kind != RMTB_MK_SEP) { fg = RGB(255, 255, 255); bg = RMTB_LerpCol(hiTop, hiBot, 128L); }
    if (gray) fg = RMTB_LerpCol(fg, bg, 150L);

    if (kind == RMTB_MK_SEP) {                                   /* a thin line across the middle */
        RMTB_FillRC(t, RMTB_LerpCol(lk->menupopup, lk->menutext, 60L), ox + 8, oy + h / 2, ox + w - 8, oy + h / 2 + 1);
    } else {
        mn = RMTB_MenuSplit(src, label, sizeof(label), accel, sizeof(accel));
        tx = (kind == RMTB_MK_BAR) ? 11 : 28;
        ty = (h - (sz + sz / 5)) / 2;
        RMTB_DrawTextAt(t, ox + tx, oy + ty, label, fn, sz, 0, 0, fg, sm, 0);
        if (mn >= 0 && mn < (int)sizeof(pre)) {                  /* underline the shortcut letter */
            int pw, cw;
            lstrcpy(pre, label); pre[mn] = 0;
            pw = mn ? RMTB_DrawTextAt(t, 0, 0, pre, fn, sz, 0, 0, 0L, sm, 1) : 0;
            pre[0] = label[mn]; pre[1] = 0;
            cw = RMTB_DrawTextAt(t, 0, 0, pre, fn, sz, 0, 0, 0L, sm, 1);
            RMTB_FillRC(t, fg, ox + tx + pw, oy + ty + sz + 1, ox + tx + pw + cw, oy + ty + sz + 2);
        }
        if (kind == RMTB_MK_POPUP) {
            if (accel[0]) {                                      /* shortcut text, right-aligned */
                aw = RMTB_DrawTextAt(t, 0, 0, accel, fn, sz, 0, 0, 0L, sm, 1);
                RMTB_DrawTextAt(t, ox + w - 26 - aw, oy + ty, accel, fn, sz, 0, 0, RMTB_LerpCol(fg, bg, 70L), sm, 0);
            }
            if (state & ODS_CHECKED) {                           /* tick mark */
                pt[0].x = ox + 7;  pt[0].y = oy + h / 2;
                pt[1].x = ox + 10; pt[1].y = oy + h / 2 + 3;
                pt[2].x = ox + 16; pt[2].y = oy + h / 2 - 4;
                pen = CreatePen(PS_SOLID, 2, fg);
                if (pen) { op = SelectObject(t, pen); Polyline(t, pt, 3); SelectObject(t, op); DeleteObject(pen); }
            }
            if (hasSub) {                                        /* arrow for a sub-menu */
                pt[0].x = ox + w - 14; pt[0].y = oy + h / 2 - 4;
                pt[1].x = ox + w - 14; pt[1].y = oy + h / 2 + 4;
                pt[2].x = ox + w - 9;  pt[2].y = oy + h / 2;
                hb = CreateSolidBrush(fg); pen = CreatePen(PS_SOLID, 1, fg);
                if (hb && pen) { obr = SelectObject(t, hb); op = SelectObject(t, pen); Polygon(t, pt, 3); SelectObject(t, op); SelectObject(t, obr); }
                if (hb) DeleteObject(hb);
                if (pen) DeleteObject(pen);
            }
        }
    }
    if (t == md) BitBlt(dc, rc->left, rc->top, w, h, md, 0, 0, SRCCOPY);
    if (md && ob) SelectObject(md, ob);
    if (mb) DeleteObject(mb);
    if (md) DeleteDC(md);
}

/* A little sample menu bar with an open drop-down, for the settings program's preview.
   x,y = top-left corner, w = width of the bar. */
void FAR PASCAL _export RMTB_DrawMenuSample(HDC dc, int x, int y, int w, const RMTB_LOOK FAR *lk)
{
    static const char *bar[4] = { "&File", "&Edit", "&View", "&Help" };
    static const char *item[6] = { "&New\tCtrl+N", "&Open...\tCtrl+O", "Recent files", "-", "&Print...", "E&xit\tAlt+F4" };
    RECT rc;
    UINT wd, ht;
    int i, xx = x, yy, bh = lk->menusize + 9, ph;

    for (i = 0; i < 4; i++) {                                  /* the bar */
        RMTB_MiSize(lk, bar[i], RMTB_MK_BAR, 0, &wd, &ht);
        rc.left = xx; rc.top = y; rc.right = xx + (int)wd; rc.bottom = y + bh;
        RMTB_PaintMenuItem(dc, &rc, bar[i], RMTB_MK_BAR, 0, i == 0 ? ODS_SELECTED : 0, lk);
        xx += (int)wd;
    }
    for (rc.top = y, i = 0; i < 1; i++) {                      /* the rest of the bar */
        long tt;
        int row;
        for (row = 0; row < bh; row++) {
            tt = 256L * row / (long)(bh - 1);
            if (xx < x + w) RMTB_FillRC(dc, RMTB_LerpCol(lk->menubar0, lk->menubar1, tt), xx, y + row, x + w, y + row + 1);
        }
    }
    yy = y + bh;                                               /* the drop-down under "File" */
    ph = 0;
    for (i = 0; i < 6; i++) {
        int kind = (item[i][0] == '-') ? RMTB_MK_SEP : RMTB_MK_POPUP;
        UINT st = (i == 1) ? ODS_SELECTED : (i == 4) ? ODS_GRAYED : (i == 0) ? ODS_CHECKED : 0;
        rc.left = x; rc.right = x + 180; rc.top = yy; rc.bottom = yy + ((kind == RMTB_MK_SEP) ? 9 : lk->menusize + 9);
        RMTB_PaintMenuItem(dc, &rc, item[i], kind, i == 2, st, lk);
        yy = rc.bottom;
        ph++;
    }
    RMTB_FillRC(dc, RMTB_LerpCol(lk->menupopup, lk->menutext, 90L), x, yy, x + 180, yy + 1);   /* bottom edge */
}

static BOOL RMTB_MiInit(void)
{
    if (g_mi) return TRUE;
    g_miMem = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, (DWORD)sizeof(RMTB_MI) * RMTB_MI_MAX);
    if (!g_miMem) return FALSE;
    g_mi = (RMTB_MI FAR *)GlobalLock(g_miMem);
    if (!g_mi) { GlobalFree(g_miMem); g_miMem = 0; return FALSE; }
    return TRUE;
}

/* A free slot in the item table (slots of menus that no longer exist are reused). */
static int RMTB_MiAlloc(void)
{
    int i;
    for (i = 0; i < RMTB_MI_MAX; i++) if (!g_mi[i].owner) return i;
    for (i = 0; i < RMTB_MI_MAX; i++) if (!IsMenu(g_mi[i].owner)) g_mi[i].owner = 0;
    for (i = 0; i < RMTB_MI_MAX; i++) if (!g_mi[i].owner) return i;
    return -1;
}

/* Turn every text item of menu hm into an owner-drawn item (see the notes above).
   bar = TRUE for a window's menu bar (hwnd = that window).
   DUMB: "tell Windows we will paint these entries; remember what each one said." */
static void RMTB_ConvertMenu(HMENU hm, HWND hwnd, BOOL bar)
{
    int n, pos, idx, len;
    UINT st, id;
    HMENU sub;
    char buf[44];
    DWORD data;
    WORD mf;
    BOOL sep;

    if (!hm || !IsMenu(hm) || !RMTB_MiInit()) return;
    n = GetMenuItemCount(hm);
    if (n <= 0 || n > 80) return;
    for (pos = 0; pos < n; pos++) {
        st = GetMenuState(hm, pos, MF_BYPOSITION);
        if (st == (UINT)-1 || (st & MF_BITMAP)) continue;
        sep = (!(st & MF_POPUP) && (st & MF_SEPARATOR)) ? TRUE : FALSE;
        len = GetMenuString(hm, pos, buf, sizeof(buf), MF_BYPOSITION);
        if (len <= 0 && !sep) continue;                          /* already ours, or something we leave alone */
        idx = RMTB_MiAlloc();
        if (idx < 0) break;
        mf = (WORD)(st & (MF_GRAYED | MF_DISABLED | MF_CHECKED | MF_MENUBREAK | MF_MENUBARBREAK));
        sub = (st & MF_POPUP) ? GetSubMenu(hm, pos) : 0;
        id = (UINT)GetMenuItemID(hm, pos);
        g_mi[idx].owner = hm;  g_mi[idx].sub = sub;  g_mi[idx].win = bar ? hwnd : 0;
        g_mi[idx].mflags = mf; g_mi[idx].pos = pos;  g_mi[idx].id = (int)id;
        g_mi[idx].kind = sep ? RMTB_MK_SEP : RMTB_MK_POPUP;
        g_mi[idx].bar = bar ? 1 : 0;
        g_mi[idx].xl = g_mi[idx].xr = g_mi[idx].yt = g_mi[idx].yb = 0;
        if (sep) g_mi[idx].text[0] = 0; else { buf[43] = 0; lstrcpy(g_mi[idx].text, buf); }
        data = ((DWORD)RMTB_MENU_MAGIC << 16) | (DWORD)idx;
        if (sep)
            ModifyMenu(hm, pos, MF_BYPOSITION | MF_OWNERDRAW | MF_GRAYED | MF_DISABLED, 0, (LPSTR)data);
        else
            ModifyMenu(hm, pos, MF_BYPOSITION | MF_OWNERDRAW | mf | (sub ? MF_POPUP : 0), sub ? (UINT)sub : id, (LPSTR)data);
    }
    if (bar && hwnd) DrawMenuBar(hwnd);
}

/* WM_MEASUREITEM for one of our items. Returns TRUE if it was ours. */
static BOOL RMTB_MenuMeasureMsg(MEASUREITEMSTRUCT FAR *mi)
{
    int idx;
    if (mi->CtlType != ODT_MENU || HIWORD(mi->itemData) != RMTB_MENU_MAGIC || !g_mi) return FALSE;
    idx = (int)LOWORD(mi->itemData);
    if (idx < 0 || idx >= RMTB_MI_MAX) return FALSE;
    RMTB_MiSize(&g_look[1], g_mi[idx].text, g_mi[idx].bar ? RMTB_MK_BAR : g_mi[idx].kind, g_mi[idx].sub != 0,
                &mi->itemWidth, &mi->itemHeight);
    return TRUE;
}

/* ==========================================================================
   0.20: MENU ANIMATION (MenuAnim: 1 slide down, 2 fade in, 3 both)  -  EXPERIMENTAL

   GENERAL COMMENT
   Windows 3.1x puts a drop-down on the screen all at once. To animate it we need to know what was
   under it, so when a drop-down is about to open (WM_INITMENUPOPUP) a picture of the whole screen is taken.
   When the first item of that menu is then drawn we work out where the menu is on the screen (the origin of
   the drawing surface plus the item's rectangle), put the saved background back over the menu's items,
   draw a picture of the whole menu in memory (with the same painting routine as the items themselves),
   and then reveal that picture over about 140 ms: from the top downwards (slide), through an ordered-dither
   pattern that gets denser (fade), or both. Then the normal drawing carries on over the finished picture.
   If anything is not as expected (an item we do not own, a strange size) the menu simply opens normally.
   DUMB EXPLANATION
   Before the menu opens, take a photo of the screen. When it opens, cover it with the photo, then slowly
   uncover a picture of the menu - sliding down, or fading in.
   ========================================================================== */
static HMENU   g_anHm = 0;                   /* the drop-down that has just been opened and may be animated (0 = none) */
static BOOL    g_anBusy = FALSE;
static HBITMAP g_anBg = 0;                   /* a picture of the whole screen taken just before it opened */
static int     g_anBgW = 0, g_anBgH = 0, g_anTried = 0;
static DWORD (FAR PASCAL *g_pGetDCOrg)(HDC) = 0;
static const BYTE g_bayer[64] = {
     0, 32,  8, 40,  2, 34, 10, 42,   48, 16, 56, 24, 50, 18, 58, 26,   12, 44,  4, 36, 14, 46,  6, 38,   60, 28, 52, 20, 62, 30, 54, 22,
     3, 35, 11, 43,  1, 33,  9, 41,   51, 19, 59, 27, 49, 17, 57, 25,   15, 47,  7, 39, 13, 45,  5, 37,   63, 31, 55, 23, 61, 29, 53, 21 };

static void RMTB_AnimFree(void)
{
    if (g_anBg) { DeleteObject(g_anBg); g_anBg = 0; }
    g_anHm = 0;
}

/* A drop-down is about to open: take the picture of the screen. */
static void RMTB_AnimArm(HMENU hm)
{
    HDC sdc, mdc;
    HBITMAP old;
    int sw, sh;
    HINSTANCE hg;

    if (g_anBusy) return;
    if (!g_anTried) {
        g_anTried = 1;
        hg = GetModuleHandle("GDI");
        if ((UINT)hg >= 32) {
            g_pGetDCOrg = (DWORD (FAR PASCAL *)(HDC))GetProcAddress(hg, "GetDCOrg");
            if (!g_pGetDCOrg) g_pGetDCOrg = (DWORD (FAR PASCAL *)(HDC))GetProcAddress(hg, "GETDCORG");
        }
    }
    if (!g_pGetDCOrg) return;
    sw = GetSystemMetrics(SM_CXSCREEN); sh = GetSystemMetrics(SM_CYSCREEN);
    sdc = GetDC(NULL);
    if (!sdc) return;
    mdc = CreateCompatibleDC(sdc);
    if (mdc) {
        if (!g_anBg || g_anBgW != sw || g_anBgH != sh) {
            if (g_anBg) DeleteObject(g_anBg);
            g_anBg = CreateCompatibleBitmap(sdc, sw, sh);
            g_anBgW = sw; g_anBgH = sh;
        }
        if (g_anBg) {
            old = SelectObject(mdc, g_anBg);
            BitBlt(mdc, 0, 0, sw, sh, sdc, 0, 0, SRCCOPY);
            SelectObject(mdc, old);
            g_anHm = hm;
        }
        DeleteDC(mdc);
    }
    ReleaseDC(NULL, sdc);
}

/* The first item of the armed menu is being drawn: play the animation. hdc / rc / myPos describe that item. */
/* 0.20i: where the last animated drop-down was painted, so that it can be cleaned up when the menu closes.
   GENERAL: the animation paints straight onto the screen, behind Windows' back. Windows normally restores what was
   under a menu by itself, but after such painting it can leave a picture of the closed menu behind. So a moment
   after the menu has closed, every window under that spot is asked to repaint itself.
   DUMB: "we drew on the wall ourselves, so we also wipe the wall ourselves." */
#define RMTB_GHOST_TIMER 0x5247
static RECT g_ghost;
static BOOL g_ghostSet = FALSE;

static void RMTB_GhostClean(void)
{
    if (!g_ghostSet) return;
    g_ghostSet = FALSE;
    RedrawWindow(GetDesktopWindow(), &g_ghost, 0, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static void RMTB_AnimRun(HDC hdc, const RECT FAR *rc, int myPos, HMENU hm)
{
    int order[80], hs[80], n = 0, p, i, H = 0, W, x0, y0, vis, top, kk, x, y, style = g_look[1].menuanim, st;
    UINT iw, ih;
    DWORD org, t0, el, T;
    long lvl;
    HDC sdc, mdc, bdc;
    HBITMAP mbmp, bm, o1 = 0, o2 = 0;
    HBRUSH br[9], ob;
    BYTE bits[8], b;
    RECT r;
    BOOL ok;

    for (p = 0; p < 80; p++) order[p] = -1;
    for (i = 0; i < RMTB_MI_MAX; i++)
        if (g_mi[i].owner == hm && !g_mi[i].bar && g_mi[i].pos >= 0 && g_mi[i].pos < 80) {
            order[g_mi[i].pos] = i;
            if (g_mi[i].pos + 1 > n) n = g_mi[i].pos + 1;
        }
    if (n < 1 || myPos >= n) return;
    for (p = 0; p < n; p++) {
        if (order[p] < 0) return;                                  /* an item we do not own: this menu opens normally */
        RMTB_MiSize(&g_look[1], g_mi[order[p]].text, g_mi[order[p]].kind, g_mi[order[p]].sub != 0, &iw, &ih);
        hs[p] = (int)ih; H += (int)ih;
    }
    W = rc->right - rc->left;
    if (W < 20 || W > 700 || H < 10 || H > 900) return;
    org = g_pGetDCOrg(hdc);
    top = 0;
    for (p = 0; p < myPos; p++) top += hs[p];
    x0 = (int)(short)LOWORD(org) + rc->left;  y0 = (int)(short)HIWORD(org) + rc->top - top;
    if (x0 < 0 || y0 < 0 || x0 + W > g_anBgW || y0 + H > g_anBgH) return;

    g_anBusy = TRUE;
    sdc = GetDC(NULL);
    mdc = sdc ? CreateCompatibleDC(sdc) : 0;
    bdc = sdc ? CreateCompatibleDC(sdc) : 0;
    mbmp = sdc ? CreateCompatibleBitmap(sdc, W, H) : 0;
    for (kk = 0; kk < 9; kk++) br[kk] = 0;
    ok = (sdc && mdc && bdc && mbmp) ? TRUE : FALSE;
    if (ok) {
        o1 = SelectObject(mdc, mbmp);
        o2 = SelectObject(bdc, g_anBg);
        top = 0;                                                    /* a picture of the whole menu, item by item */
        for (p = 0; p < n; p++) {
            r.left = 0; r.right = W; r.top = top; r.bottom = top + hs[p];
            st = 0;
            if (g_mi[order[p]].mflags & (MF_GRAYED | MF_DISABLED)) st |= ODS_GRAYED | ODS_DISABLED;
            if (g_mi[order[p]].mflags & MF_CHECKED) st |= ODS_CHECKED;
            RMTB_PaintMenuItem(mdc, &r, g_mi[order[p]].text, g_mi[order[p]].kind, g_mi[order[p]].sub != 0, (UINT)st, &g_look[1]);
            top += hs[p];
        }
        if (style & 2) {                                            /* the nine dither patterns, each a superset of the one before */
            for (kk = 0; kk < 9; kk++) {
                for (y = 0; y < 8; y++) {
                    b = 0;
                    for (x = 0; x < 8; x++) if (g_bayer[y * 8 + x] < kk * 8) b |= (BYTE)(0x80 >> x);
                    bits[y] = b;
                }
                bm = CreateBitmap(8, 8, 1, 1, bits);
                if (bm) { br[kk] = CreatePatternBrush(bm); DeleteObject(bm); }
                if (!br[kk]) ok = FALSE;
            }
        }
    }
    if (ok) {
        SetRect(&r, x0 - 2, y0 - 2, x0 + W + 2, y0 + H + 2);        /* 0.20i: remember the spot (sub-menus are added to it) */
        if (g_ghostSet) { RECT old = g_ghost; UnionRect(&g_ghost, &old, &r); } else g_ghost = r;
        g_ghostSet = TRUE;
        BitBlt(sdc, x0, y0, W, H, bdc, x0, y0, SRCCOPY);            /* cover the menu with the background that was there */
        T = (DWORD)g_look[1].animms;
        if (T < 40UL) T = 40UL;
        t0 = RMTB_Now();
        for (;;) {
            el = RMTB_Now() - t0;
            if (el >= T) break;
            lvl = (long)((el * 256UL) / T);
            lvl = 256L - ((256L - lvl) * (256L - lvl)) / 256L;      /* quick at first, slowing down */
            vis = (style & 1) ? (int)((long)H * lvl / 256L) : H;
            if (vis > H) vis = H;
            if (vis >= 1) {
                if (style & 2) {
                    kk = (int)(lvl * 8L / 256L);
                    SetBkColor(sdc, RGB(255, 255, 255)); SetTextColor(sdc, RGB(0, 0, 0));
                    ob = SelectObject(sdc, br[kk]);
                    BitBlt(sdc, x0, y0, W, vis, mdc, 0, 0, 0x00CA0749L);      /* where the pattern has a 1: the menu, else what is there */
                    SelectObject(sdc, ob);
                } else BitBlt(sdc, x0, y0, W, vis, mdc, 0, 0, SRCCOPY);
            }
            Yield();
        }
        BitBlt(sdc, x0, y0, W, H, mdc, 0, 0, SRCCOPY);              /* the finished picture */
    }
    for (kk = 0; kk < 9; kk++) if (br[kk]) DeleteObject(br[kk]);
    if (mdc && o1) SelectObject(mdc, o1);
    if (bdc && o2) SelectObject(bdc, o2);
    if (mbmp) DeleteObject(mbmp);
    if (mdc) DeleteDC(mdc);
    if (bdc) DeleteDC(bdc);
    if (sdc) ReleaseDC(NULL, sdc);
    g_anBusy = FALSE;
}

/* WM_DRAWITEM for one of our items. Returns TRUE if it was ours. */
static BOOL RMTB_MenuDrawMsg(DRAWITEMSTRUCT FAR *di)
{
    int idx;
    if (di->CtlType != ODT_MENU || HIWORD(di->itemData) != RMTB_MENU_MAGIC || !g_mi) return FALSE;
    idx = (int)LOWORD(di->itemData);
    if (idx < 0 || idx >= RMTB_MI_MAX) return FALSE;
    if (g_mi[idx].bar) {                                          /* 0.15: remember the real place of this bar item */
        g_mi[idx].xl = di->rcItem.left;  g_mi[idx].xr = di->rcItem.right;
        g_mi[idx].yt = di->rcItem.top;   g_mi[idx].yb = di->rcItem.bottom;
    }
    if (g_anHm && !g_anBusy && !g_mi[idx].bar && g_mi[idx].owner == g_anHm) {          /* 0.20: the first item of an armed drop-down: animate it */
        HMENU ahm = g_anHm;
        g_anHm = 0;
        RMTB_AnimRun(di->hDC, &di->rcItem, g_mi[idx].pos, ahm);
    }
    RMTB_PaintMenuItem(di->hDC, &di->rcItem, g_mi[idx].text, g_mi[idx].bar ? RMTB_MK_BAR : g_mi[idx].kind,
                       g_mi[idx].sub != 0, di->itemState, &g_look[1]);
    return TRUE;
}

/* WM_MENUCHAR: the user pressed a letter in menu hm. Find the item whose underlined
   letter it is. Returns what WM_MENUCHAR expects (0 = not ours). */
static LONG RMTB_MenuChar(UINT ch, HMENU hm)
{
    int i, k;
    char c = (char)ch;
    if (!g_mi) return 0L;
    if (c >= 'a' && c <= 'z') c -= 32;
    for (i = 0; i < RMTB_MI_MAX; i++) {
        if (g_mi[i].owner != hm) continue;
        for (k = 0; g_mi[i].text[k]; k++) {
            if (g_mi[i].text[k] == '&' && g_mi[i].text[k + 1] != '&') {
                char m = g_mi[i].text[k + 1];
                if (m >= 'a' && m <= 'z') m -= 32;
                if (m == c) return MAKELONG(g_mi[i].pos, 2);
                break;
            }
        }
    }
    return 0L;
}

/* Put every converted item back as an ordinary text item. */
static void RMTB_MenusRestore(void)
{
    int i;
    HWND wins[24];
    int nw = 0, j;

    if (!g_mi) return;
    for (i = 0; i < RMTB_MI_MAX; i++) {
        RMTB_MI FAR *m = &g_mi[i];
        if (!m->owner) continue;
        if (IsMenu(m->owner) && m->pos < GetMenuItemCount(m->owner)) {
            if (m->kind == RMTB_MK_SEP)
                ModifyMenu(m->owner, m->pos, MF_BYPOSITION | MF_SEPARATOR, 0, NULL);
            else
                ModifyMenu(m->owner, m->pos, MF_BYPOSITION | MF_STRING | m->mflags | (m->sub ? MF_POPUP : 0),
                           m->sub ? (UINT)m->sub : (UINT)m->id, (LPSTR)m->text);
            if (m->win && nw < 24) {
                for (j = 0; j < nw; j++) if (wins[j] == m->win) break;
                if (j == nw) wins[nw++] = m->win;
            }
        }
        m->owner = 0;
    }
    for (j = 0; j < nw; j++) if (IsWindow(wins[j])) DrawMenuBar(wins[j]);
}

/* Convert the menu bar of window hwnd (if it has one). */
static void RMTB_ConvertBarOf(HWND hwnd)
{
    DWORD st;
    HMENU hm;
    if (!g_enabled || g_look[1].menustyle != 2) return;
    st = GetWindowLong(hwnd, GWL_STYLE);
    if (st & WS_CHILD) return;
    hm = GetMenu(hwnd);
    if (hm) RMTB_ConvertMenu(hm, hwnd, TRUE);
}

/* Bring every window's menus in line with the setting (convert, or restore everything). */
static void RMTB_MenusSync(void)
{
    int i;
    if (g_enabled && g_look[1].menustyle == 2) {
        for (i = 0; i < RMTB_MAX_WINDOWS; i++)
            if (g_tab[i].hwnd && IsWindow(g_tab[i].hwnd)) RMTB_ConvertBarOf(g_tab[i].hwnd);
    } else {
        RMTB_MenusRestore();
    }
}

/* After a window's title bar is painted: paint the empty end of its menu bar (to the right
   of the last item) with the same gradient, so the bar looks continuous.
   DUMB: "fill the leftover strip of the menu bar with the matching colour." */
static void RMTB_MenuBarTrail(HDC dc, HWND hwnd, int fw, int w, int y0, int menuH)
{
    HMENU hm;
    int i, x = 0, row;
    long tt;
    COLORREF line;

    if (!g_mi || g_look[1].menustyle != 2 || menuH < 6 || menuH > 60) return;
    hm = GetMenu(hwnd);
    if (!hm) return;
    for (i = 0; i < RMTB_MI_MAX; i++)                            /* 0.15: the right-hand end of the LAST item as really drawn */
        if (g_mi[i].owner == hm && g_mi[i].bar && g_mi[i].xr > x) x = g_mi[i].xr;
    if (x <= 0) return;                                          /* the items have not been drawn yet: leave the bar alone */
    if (x >= w - fw) return;
    line = GetPixel(dc, x - 3, y0 + menuH - 1);                  /* 0.18: the dark line under the menu bar: copy it across the empty end too */
    if (line == 0xFFFFFFFFUL) line = GetSysColor(COLOR_WINDOWFRAME);
    for (row = 0; row < menuH - 1; row++) {
        tt = (menuH > 2) ? 256L * row / (long)(menuH - 2) : 0L;
        RMTB_FillRC(dc, RMTB_LerpCol(g_look[1].menubar0, g_look[1].menubar1, tt), x, y0 + row, w - fw, y0 + row + 1);
    }
    RMTB_FillRC(dc, line, x, y0 + menuH - 1, w - fw, y0 + menuH);
}

/* Paint the gradient + title text for one window.
   DUMB: "draw the colourful stripe, then write the window's name on it." */
static void RMTB_Paint(HWND hwnd, BOOL active)
{
    DWORD style;
    RECT wr;
    POINT pt;
    HDC dc, mem = 0, target;
    HBITMAP bmp = 0, oldBmp = 0;
    HBRUSH hb;
    RECT rc;
    COLORREF cap, c1, c2, col;
    DWORD ext;
    char title[96];
    int w, h, fw, cx, cy, bdr, nbtn;
    int top, bottom, left, right, bw, bh, i, steps, x0, x1, ox, oy, tx, ty, tw, th, st;
    BOOL probed;

    if (!g_enabled) return;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) { RMTB_Skip(hwnd, 1); return; }
    style = GetWindowLong(hwnd, GWL_STYLE);
    if ((style & WS_CAPTION) != WS_CAPTION) { RMTB_Skip(hwnd, 2); return; }
    if ((style & WS_CHILD) && (style & WS_MAXIMIZE)) { RMTB_Skip(hwnd, 3); return; } /* MDI: bar is merged into menu */

    GetWindowRect(hwnd, &wr);
    w = wr.right - wr.left;
    h = wr.bottom - wr.top;
    pt.x = 0; pt.y = 0;
    ClientToScreen(hwnd, &pt);
    fw = pt.x - wr.left;                 /* thickness of the frame on the left */
    if (fw < 1 || fw > 20 || w < 40) { RMTB_Skip(hwnd, 4); return; }

    cx  = GetSystemMetrics(SM_CXSIZE);   /* width of a title-bar button        */
    cy  = GetSystemMetrics(SM_CYCAPTION);
    bdr = GetSystemMetrics(SM_CYBORDER);

    /* Geometric guess of the bar: below the frame, to the right of the system
       menu box and to the left of the minimise/maximise buttons. */
    nbtn = ((style & WS_MAXIMIZEBOX) ? 1 : 0) + ((style & WS_MINIMIZEBOX) ? 1 : 0);
    top    = fw;
    bottom = fw + cy - 2 * bdr;
    left   = fw + ((style & WS_SYSMENU) ? (cx + 1) : 0);
    right  = (w - fw) - nbtn * (cx + 1);
    if (right - left < 8) { RMTB_Skip(hwnd, 5); return; }

    dc = GetWindowDC(hwnd);
    if (!dc) return;

    cap = GetSysColor(active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION);
    probed = (g_probeMode != 0) ? RMTB_Probe(dc, cap, w, h, &top, &bottom, &left, &right) : FALSE;
    if (g_probeMode == 1 && !probed) { RMTB_Skip(hwnd, 6); ReleaseDC(hwnd, dc); return; }

    bw = right - left;
    if (nbtn > 0) bw++;                  /* 0.18: also cover the one column between the bar and the first button */
    bh = bottom - top;
    if (bw < 8 || bh < 6) { RMTB_Skip(hwnd, 7); ReleaseDC(hwnd, dc); return; }

    /* 0.13/0.18: glass behind the top of the frame and the title bar: the window's own picture, or the desktop backdrop. */
    g_glE = 0; g_glBack = FALSE;
    {
        RMTB_ENTRY *ge = RMTB_Find(hwnd);
        const RMTB_LOOK FAR *gl = &g_look[active ? 1 : 0];
        if (ge && gl->glass && !IsZoomed(hwnd) && !RMTB_Light()) {
            if ((gl->glasssrc == 1 || ge->gStale || !ge->gValid) && RMTB_BackdropEnsure()) { g_glE = ge; g_glBack = TRUE; }
            else if (ge->gValid && (long)ge->gW * ge->gS + 2L * ge->gS >= w) g_glE = ge;
            if (g_glE) {
                g_glOx = left; g_glOy = top; g_glWinX = wr.left; g_glWinY = wr.top;
                g_glOp = (int)((long)gl->glassop * 256L / 100L);
                g_glShine = gl->glassshine; g_glBw = (bw > 0) ? bw : 1; g_glBh = (bh > 0) ? bh : 1; g_glNoise = gl->noise;
            }
        }
    }

    /* 0.8: slim modern frame (repaints Windows' thick frame ring). The padding colour is the
       window face: grey for ordinary windows, or whatever colour the client area has just
       inside the frame for dialog boxes (white ones stay white). */
    if (g_look[active ? 1 : 0].slim && !IsZoomed(hwnd)) {
        BOOL done = FALSE;
        if (g_look[active ? 1 : 0].slim == 2)                      /* 0.9: glass frame */
            done = RMTB_DrawGlassFrame(dc, w, h, fw, &g_look[active ? 1 : 0]);
        else if (g_look[active ? 1 : 0].slim == 3) {               /* 0.12: flat frame (Windows 8) */
            RMTB_DrawFlatFrame(dc, w, h, fw, &g_look[active ? 1 : 0]);
            done = TRUE;
        }
        if (!done) {                                                /* 0.8: slim frame (also the fallback) */
            COLORREF face = GetSysColor(COLOR_BTNFACE);
            if (!(style & WS_THICKFRAME)) {
                COLORREF sample = GetPixel(dc, fw + 3, h / 2);
                if (sample != 0xFFFFFFFFUL) face = sample;
            }
            RMTB_DrawFrame(dc, w, h, fw, &g_look[active ? 1 : 0], face);
        }
    }

    /* Draw the finished bar (colour + title text) over the flat one. */
    GetWindowText(hwnd, title, sizeof(title));
    RMTB_DrawBar(dc, left, top, bw, bh, &g_look[active ? 1 : 0], title);
    g_glE = 0;                                          /* 0.13: glass context off again */
    {                                                    /* 0.6: remember where the min/max buttons are */
        RMTB_ENTRY *pe = RMTB_Find(hwnd);
        int bx = right + 1;
        if (pe) {
            pe->hasMin = FALSE; pe->hasMax = FALSE;
            pe->barL = left; pe->barT = top; pe->barW = bw; pe->barH = bh; pe->hasBar = TRUE;   /* 0.12 */
            pe->btnW = cx;
            pe->hasSys = (style & WS_SYSMENU) ? TRUE : FALSE;                                   /* 0.15 */
            pe->rcSys.left = left - 1 - cx; pe->rcSys.top = top; pe->rcSys.right = left - 1; pe->rcSys.bottom = top + bh;
            if (style & WS_MINIMIZEBOX) {
                pe->rcMin.left = bx; pe->rcMin.top = top; pe->rcMin.right = bx + cx; pe->rcMin.bottom = top + bh;
                pe->hasMin = TRUE; bx += cx + 1;
            }
            if (style & WS_MAXIMIZEBOX) {
                pe->rcMax.left = bx; pe->rcMax.top = top; pe->rcMax.right = bx + cx; pe->rcMax.bottom = top + bh;
                pe->hasMax = TRUE;
            }
        }
    }
    if (g_look[active ? 1 : 0].buttons)                 /* 0.5: chrome buttons */
        RMTB_DrawButtons(dc, hwnd, style, top, bh, left, right, cx, g_look[active ? 1 : 0].btnstyle, g_look[active ? 1 : 0].mid);
    if (g_look[1].menustyle == 2)                       /* 0.12: paint the empty end of the menu bar */
        RMTB_MenuBarTrail(dc, hwnd, fw, w, top + bh + 1, (pt.y - wr.top) - (top + bh + 1));
    ReleaseDC(hwnd, dc);                                /* (the corner code takes its own surfaces) */
    dc = 0;
    if (g_look[active ? 1 : 0].rounded > 0)             /* 0.7: rounded window corners (emulated) */
        RMTB_RoundWindow(hwnd, g_look[active ? 1 : 0].rounded, active);
}

/* ==========================================================================
   0.11: System colours that match the theme (optional, MatchSysColours=1)

   GENERAL COMMENT
   When a window is maximised or restored, Windows first draws its OWN flat title bar
   and border and our code then paints over them; for a few milliseconds the flat one
   can be seen. With this option Windows' own caption / border colours are set to
   colours taken from the theme, so that brief flat bar is in the same family of
   colours as the real one and hardly shows. The original colours are saved and put
   back when RMTITLE is closed (they are never written to disk).
   DUMB EXPLANATION
   Windows paints a plain bar first and we paint the nice one over it. If the plain
   bar is already nearly the right colour, you cannot see the swap.
   ========================================================================== */

#define RMTB_NSC 10
static int       g_scIdx[RMTB_NSC] = { COLOR_ACTIVECAPTION, COLOR_INACTIVECAPTION, COLOR_CAPTIONTEXT,
                                       COLOR_INACTIVECAPTIONTEXT, COLOR_ACTIVEBORDER, COLOR_INACTIVEBORDER,
                                       COLOR_MENU, COLOR_MENUTEXT, COLOR_HIGHLIGHT, COLOR_HIGHLIGHTTEXT };
static COLORREF  g_scSaved[RMTB_NSC];
static COLORREF  g_scApplied[RMTB_NSC];
static BOOL      g_scHave = FALSE;

/* Put Windows' own colours back. */
static void RMTB_SysColoursRestore(void)
{
    if (g_scHave) {
        SetSysColors(RMTB_NSC, g_scIdx, g_scSaved);
        g_scHave = FALSE;
    }
}

/* Set Windows' own colours from the theme: the caption/border ones if MatchSysColours is on,
   the menu ones (bar colour, text, highlight) if the menu style is 1 or 2. Anything that is
   not wanted keeps the colour it had. Restores everything if neither is wanted. */
static void RMTB_SysColoursApply(void)
{
    COLORREF v[RMTB_NSC], o, a0, a1;
    int i, same = 1, caps = g_look[1].sysmatch, menus = g_look[1].menustyle >= 1;

    if (!g_enabled || (!caps && !menus)) { RMTB_SysColoursRestore(); return; }
    if (!g_scHave) {
        for (i = 0; i < RMTB_NSC; i++) g_scSaved[i] = GetSysColor(g_scIdx[i]);
        g_scHave = TRUE;
        g_scApplied[0] = 0xFFFFFFFFUL;                       /* nothing applied yet */
    }
    for (i = 0; i < RMTB_NSC; i++) v[i] = g_scSaved[i];
    if (caps) {
        v[0] = RGB(RMTB_Lerp(GetRValue(g_look[1].left), GetRValue(g_look[1].mid), 100L),
                   RMTB_Lerp(GetGValue(g_look[1].left), GetGValue(g_look[1].mid), 100L),
                   RMTB_Lerp(GetBValue(g_look[1].left), GetBValue(g_look[1].mid), 100L));
        v[1] = RGB(RMTB_Lerp(GetRValue(g_look[0].left), GetRValue(g_look[0].mid), 100L),
                   RMTB_Lerp(GetGValue(g_look[0].left), GetGValue(g_look[0].mid), 100L),
                   RMTB_Lerp(GetBValue(g_look[0].left), GetBValue(g_look[0].mid), 100L));
        v[2] = g_look[1].text;
        v[3] = g_look[0].text;
        RMTB_FrameColours(&g_look[1], &o, &a1);  v[4] = a1;
        RMTB_FrameColours(&g_look[0], &o, &a0);  v[5] = a0;
    }
    if (menus) {
        v[6] = RMTB_LerpCol(g_look[1].menubar0, g_look[1].menubar1, 128L);   /* menu bar (and, in colours-only mode, drop-downs) */
        v[7] = g_look[1].menutext;
        v[8] = g_look[1].menuhi;
        v[9] = RGB(255, 255, 255);
    }
    for (i = 0; i < RMTB_NSC; i++) if (v[i] != g_scApplied[i]) same = 0;
    if (same) return;                                        /* nothing changed: do not disturb every window */
    for (i = 0; i < RMTB_NSC; i++) g_scApplied[i] = v[i];
    SetSysColors(RMTB_NSC, g_scIdx, v);
}

/* ==========================================================================
   0.11: Glass frame SHIMMER (an animated highlight running round the border)

   GENERAL COMMENT
   With the glass frame switched on, a soft bright "comet" can travel round the
   border of the ACTIVE window: a short bright head and a long fading tail. It is
   drawn by repainting just the stretch of border the comet covers (the part it has
   just left gets its normal glass colours back).
   0.11 makes it smoother: the old Windows timer only ticks about every 55 ms (18
   times a second). While a trip is under way a multimedia timer (1 ms resolution)
   now wakes RMTBRUN about 60 times a second, and the comet's place comes from the
   real elapsed time, so its speed is steady however fast the drawing is. (If the
   multimedia timer is missing, the old Windows timer is used instead.)
   Modes (RMTHEME.INI  Shimmer=):  0 off,  1 sometimes (a trip every 5 to 15 s),
   2 on activate (a trip when a window becomes active and after it is moved or
   resized - Windows only drags an OUTLINE, so it plays when you let go),  3 always.
   ShimmerTime = milliseconds for one trip round the border (800 to 9000, default 2400).
   DUMB EXPLANATION
   A little shining spot runs around the edge of the window you are using, leaving a
   fading trail, like light catching glass. A fast clock wakes the program many times a
   second, it looks at the real time to see how far the spot should have travelled,
   repaints the few pixels it just left and the few it now covers, and that's all.
   ========================================================================== */

#define RMTB_SHIM_POLL_MS 100                /* how often we check whether a trip should start */
#define RMTB_SHIM_FALLBACK_MS 40             /* animation tick when there is no multimedia timer */
#define WM_RMTB_TICK (WM_USER + 2)           /* the message the fast clock posts to RMTBRUN */

static UINT  g_shimTimer = 0;                /* the slow "should a trip start?" clock (0 = off) */
static BOOL  g_shimRunning = FALSE;          /* a trip round the border is in progress */
static BOOL  g_shimRequest = FALSE;          /* set by window code: please start a trip (mode 2) */
static DWORD g_shimStart = 0;                /* clock time (ms) when this trip began */
static DWORD g_shimNext = 0;                 /* mode 1: clock time when the next random trip starts */
static int   g_shimLastPhase = 0;            /* how much of the trip has been drawn (0..1000) */
static unsigned long g_shimRnd = 24681UL;    /* a simple random number source */
static HWND  g_tickWnd = 0;                  /* RMTBRUN's window: where the fast clock posts its message */
static UINT  g_mmTimer = 0;                  /* the multimedia timer (0 = not running) */
static int   g_tickPending = 0;              /* a tick message is already waiting (do not flood the queue) */
static BOOL  g_mmTried = FALSE;
static FARPROC g_pTimeSetEvent = 0, g_pTimeKillEvent = 0, g_pTimeGetTime = 0;

/* A random whole number from lo to hi. DUMB: "roll a dice for the waiting time." */
static int RMTB_ShimRand(int lo, int hi)
{
    g_shimRnd = g_shimRnd * 1103515245UL + 12345UL;
    return lo + (int)(((g_shimRnd >> 16) & 0x7FFFUL) % (unsigned long)(hi - lo + 1));
}

/* Brightness (0..256) of the comet at distance d from its centre: a long fading tail
   behind it (d below 0) and a short head in front (d above 0). */
static long RMTB_ShimI(long d, long tail, long head)
{
    long t;
    if (d <= 0L) { if (-d >= tail) return 0L; t = 256L * (tail + d) / tail; }
    else         { if (d >= head) return 0L; t = 256L * (head - d) / head; }
    return t * t / 256L;
}

/* Find the multimedia timer functions at run time (so no extra library is needed). */
static FARPROC RMTB_MMProc(HINSTANCE hm, const char *mixed, const char *upper)
{
    FARPROC f = GetProcAddress(hm, mixed);
    if (!f) f = GetProcAddress(hm, upper);
    return f;
}

static void RMTB_MMLoad(void)
{
    HINSTANCE hm;
    if (g_mmTried) return;
    g_mmTried = TRUE;
    hm = GetModuleHandle("MMSYSTEM");
    if ((UINT)hm < 32) {
        hm = LoadLibrary("MMSYSTEM.DLL");
        if ((UINT)hm < HINSTANCE_ERROR) return;
    }
    g_pTimeSetEvent = RMTB_MMProc(hm, "timeSetEvent", "TIMESETEVENT");
    g_pTimeKillEvent = RMTB_MMProc(hm, "timeKillEvent", "TIMEKILLEVENT");
    g_pTimeGetTime = RMTB_MMProc(hm, "timeGetTime", "TIMEGETTIME");
    if (!g_pTimeSetEvent || !g_pTimeKillEvent) { g_pTimeSetEvent = 0; g_pTimeKillEvent = 0; }
}

/* The time in milliseconds (precise if the multimedia clock is there). */
static DWORD RMTB_Now(void)
{
    RMTB_MMLoad();                                   /* 0.20: before, only the shimmer loaded the 1 ms clock, so a test got the 55 ms one */
    if (g_pTimeGetTime) return ((DWORD (FAR PASCAL *)(void))g_pTimeGetTime)();
    return GetTickCount();
}

/* The fast clock. It runs at interrupt level, where almost nothing is allowed - all it
   does is post one message to RMTBRUN (if one is not already waiting).
   DUMB: "ring the bell: time to move the shining spot." */
void CALLBACK _export RMTB_MMTick(UINT id, UINT msg, DWORD user, DWORD d1, DWORD d2)
{
    if (!g_tickPending && g_tickWnd) {
        g_tickPending = 1;
        PostMessage(g_tickWnd, WM_RMTB_TICK, 0, 0L);
    }
}

static void RMTB_MMStart(void)
{
    if (g_mmTimer || !g_pTimeSetEvent || !g_tickWnd) return;
    g_tickPending = 0;
    g_mmTimer = ((UINT (FAR PASCAL *)(UINT, UINT, FARPROC, DWORD, UINT))g_pTimeSetEvent)(
                    16, 2, (FARPROC)RMTB_MMTick, 0L, 1 /* TIME_PERIODIC */);
}

static void RMTB_MMStop(void)
{
    if (g_mmTimer && g_pTimeKillEvent) ((UINT (FAR PASCAL *)(UINT))g_pTimeKillEvent)(g_mmTimer);
    g_mmTimer = 0;
    g_tickPending = 0;
}

/* RMTBRUN tells us which window should receive the fast clock's message. */
void FAR PASCAL _export RMTB_SetTickWindow(HWND h)
{
    g_tickWnd = h;
}

/* Repaint one little piece of the border: ring k, along edge e (0 top, 1 right,
   2 bottom, 3 left, going clockwise), from u0 to u1 along that edge, with 'wmix'/256
   white added for the shine. Uses the same colours as the normal glass frame (same
   24-pixel colour steps). */
static void RMTB_ShimSeg(HDC dc, int w, int h, int fw, int e, int k, int u0, int u1, long wmix)
{
    int x0, x1, y0, y1, xm, r, g, b;
    long vert = 0L;
    COLORREF col;

    switch (e) {
    case 0:  x0 = u0; x1 = u1; y0 = k; y1 = k + 1; xm = RMTB_SegCentre(u0, k, w - k); break;
    case 1:  x0 = w - 1 - k; x1 = w - k; y0 = u0; y1 = u1; xm = w - 1 - k;
             vert = 256L * (long)RMTB_SegCentre(u0, k + 1, h - 1 - k) / (long)h; break;
    case 2:  x0 = w - u1; x1 = w - u0; y0 = h - 1 - k; y1 = h - k; xm = RMTB_SegCentre(x0, k, w - k); vert = 256L; break;
    default: x0 = k; x1 = k + 1; y0 = h - u1; y1 = h - u0; xm = k;
             vert = 256L * (long)RMTB_SegCentre(y0, k + 1, h - 1 - k) / (long)h; break;
    }
    if (e == 0 || e == 2) { if (x0 < k) x0 = k; if (x1 > w - k) x1 = w - k; }          /* keep to this ring's straight part */
    else                  { if (y0 < k + 1) y0 = k + 1; if (y1 > h - 1 - k) y1 = h - 1 - k; }
    if (x1 <= x0 || y1 <= y0) return;
    if (xm < 0) xm = 0;
    if (xm >= w) xm = w - 1;
    col = RMTB_GlassShade(g_cr[xm], g_cg[xm], g_cb[xm], k, fw, vert);
    if (wmix > 0L) {
        r = GetRValue(col); g = GetGValue(col); b = GetBValue(col);
        r += (int)((long)(255 - r) * wmix / 256L);
        g += (int)((long)(255 - g) * wmix / 256L);
        b += (int)((long)(255 - b) * wmix / 256L);
        col = RGB(r, g, b);
    }
    RMTB_FillRC(dc, col, x0, y0, x1, y1);
}

/* Repaint the stretch of border of window hwnd between where the comet WAS
   (lastPhase) and where it is now (phase), both 0..1000 of a whole trip. visible =
   FALSE repaints with no comet at all (clean-up after a trip).
   DUMB: "move the shining spot along this window's border and tidy behind it." */
static void RMTB_ShimWindow(HWND hwnd, BOOL visible, int phase, int lastPhase)
{
    RECT wr;
    POINT pt;
    HDC dc;
    int w, h, fw, e, k, u0, u1, i, rr;
    long P, pos, lastPos, lo, hi, tail, head, a, b, t, d, wmix, shift, E0[4], Le[4], cp, cps[5];
    BOOL nearCorner = FALSE;

    GetWindowRect(hwnd, &wr);
    w = wr.right - wr.left; h = wr.bottom - wr.top;
    pt.x = 0; pt.y = 0;
    ClientToScreen(hwnd, &pt);
    fw = pt.x - wr.left;                                     /* thickness of the border */
    if (fw < 2 || fw > 16 || w < 48 || h < 48 || w > RMTB_MAX_W) return;
    dc = GetWindowDC(hwnd);
    if (!dc) return;
    RMTB_GlossSetup(&g_look[1], w, 18);                      /* colour of every column of the border */

    P = 2L * ((long)w + (long)h);                            /* length of the whole border */
    pos = P * (long)phase / 1000L;                           /* where the comet is now */
    lastPos = P * (long)lastPhase / 1000L;                   /* where it was at the last drawing */
    if (lastPos > pos) lastPos -= P;
    tail = P / 6L; if (tail > 150L) tail = 150L;
    head = 22L;
    lo = lastPos - tail - 4L;
    hi = pos + head + 4L;
    E0[0] = 0L;            Le[0] = w;                        /* the four edges: where each starts, how long */
    E0[1] = w;             Le[1] = h;
    E0[2] = (long)w + h;   Le[2] = w;
    E0[3] = 2L * w + h;    Le[3] = h;

    for (shift = -P; shift <= P; shift += P) {               /* (the border is a loop: also look one lap either side) */
        for (e = 0; e < 4; e++) {
            a = lo + shift; if (a < E0[e]) a = E0[e];
            b = hi + shift; if (b > E0[e] + Le[e]) b = E0[e] + Le[e];
            if (a >= b) continue;
            for (t = a; t < b; t += 4L) {                    /* pieces 4 pixels long */
                u0 = (int)(t - E0[e]);
                u1 = (int)(t + 4L - E0[e]); if ((long)u1 > Le[e]) u1 = (int)Le[e];
                d = (t + 2L) - shift - pos;
                wmix = visible ? RMTB_ShimI(d, tail, head) * 150L / 256L : 0L;
                for (k = 0; k < fw; k++) RMTB_ShimSeg(dc, w, h, fw, e, k, u0, u1, wmix);
            }
        }
    }
    ReleaseDC(hwnd, dc);

    /* Where the comet passes a rounded corner, put the curve back. */
    rr = g_look[1].rounded;
    if (rr > 0) {
        cps[0] = 0L; cps[1] = w; cps[2] = (long)w + h; cps[3] = 2L * w + h; cps[4] = P;
        for (i = 0; i < 5; i++) {
            cp = cps[i];
            for (shift = -P; shift <= P; shift += P)
                if (lo + shift <= cp + rr + 4L && hi + shift >= cp - rr - 4L) nearCorner = TRUE;
        }
        if (nearCorner) RMTB_RoundWindow(hwnd, rr, TRUE);
    }
}

/* One animation step for every active, glass-framed window. */
static void RMTB_ShimStep(BOOL visible, int phase, int lastPhase)
{
    int i;
    if (g_look[1].slim != 2) return;                         /* shimmer is for the glass frame only */
    for (i = 0; i < RMTB_MAX_WINDOWS; i++) {
        HWND hh = g_tab[i].hwnd;
        if (!hh || !g_tab[i].active) continue;
        if (!IsWindow(hh) || !IsWindowVisible(hh) || IsIconic(hh) || IsZoomed(hh)) continue;
        RMTB_ShimWindow(hh, visible, phase, lastPhase);
    }
}

/* ==========================================================================
   0.12: Title BAR shimmer (a slow streak of light across the title bar)

   GENERAL COMMENT
   Besides the border comet, the title bar itself can have a slow, soft streak of light
   that sweeps from left to right across it every now and then (BarShimmer in
   RMTHEME.INI: 0 off, 1 sometimes, 2 on activate, 3 always; BarShimmerTime = ms per
   sweep, default 2400). It is cheap: when a sweep starts, a copy of the bar as it looks
   is kept in memory; each picture then (1) copies the clean bar back over the part the
   streak has just left and (2) lays the streak (a small picture of a soft slanted band
   of light, brightened onto the bar with the "OR" drawing mode) at its new place. That is
   only two screen copies per picture, however fancy the bar is.
   DUMB EXPLANATION
   Take a photo of the bar. Slide a glowing strip across it; behind the strip put the
   untouched photo back. The strip is just a picture of light that gets added on top.
   ========================================================================== */

#define RMTB_STREAK_W 64                     /* width of the normal streak picture (including its slant) */
#define RMTB_STREAK_SLANT 12                 /* how far the top is shifted from the bottom */
#define RMTB_WIDE_W 160                      /* width of the wide, faint glow picture */
#ifndef SRCPAINT
#define SRCPAINT 0x00EE0086L
#endif

static BOOL  g_barRunning = FALSE;
static BOOL  g_barRequest = FALSE;
static DWORD g_barStart = 0, g_barNext = 0;
static int   g_barLastPhase = 0;
static HBITMAP g_streak[3] = { 0, 0, 0 };    /* the light pictures: 0 soft white, 1 wide faint glow, 2 rainbow (made in RMTBRUN's task) */
static int   g_streakH = 0;
static HBITMAP g_barWork = 0;                /* a work bitmap: each picture is put together here, then copied to the screen once */
static int   g_barWorkW = 0, g_barWorkH = 0;

static int RMTB_StreakWidth(int kind) { return (kind == 1) ? RMTB_WIDE_W : RMTB_STREAK_W; }

/* Make (or remake) the light pictures for a bar of height bh: black everywhere except a soft slanted
   band whose brightness peaks in the middle (kind 2 is coloured like a rainbow). */
static void RMTB_StreakMake(HDC dc, int bh)
{
    static const BYTE rb[6][3] = { {255, 64, 64}, {255, 200, 64}, {96, 255, 96}, {64, 255, 230}, {96, 128, 255}, {255, 96, 255} };
    HDC md;
    HBITMAP old;
    int k, r, c, shift, bw, sw, slant, lv, peak, i0, i1;
    long t, u, pos, f;
    COLORREF col;

    if (g_streak[0] && g_streakH == bh) return;
    for (k = 0; k < 3; k++) if (g_streak[k]) { DeleteObject(g_streak[k]); g_streak[k] = 0; }
    md = CreateCompatibleDC(dc);
    if (!md) return;
    for (k = 0; k < 3; k++) {
        sw = RMTB_StreakWidth(k);
        slant = (k == 1) ? 20 : RMTB_STREAK_SLANT;
        bw = sw - slant;
        peak = (k == 1) ? 34 : 78;
        g_streak[k] = CreateCompatibleBitmap(dc, sw, bh);
        if (!g_streak[k]) continue;
        old = SelectObject(md, g_streak[k]);
        PatBlt(md, 0, 0, sw, bh, BLACKNESS);
        for (r = 0; r < bh; r++) {
            shift = (slant * (bh - 1 - r)) / (bh > 1 ? bh - 1 : 1);
            for (c = 0; c < bw; c++) {
                u = 256L * (long)c / (long)(bw - 1);                  /* 0..256 across the band */
                t = (u <= 128L) ? u * 2L : (256L - u) * 2L;           /* 0..256..0 : a triangle */
                t = t * t / 256L;                                     /* softened into a bell */
                lv = (int)(t * (long)peak / 256L);
                if (lv <= 0) continue;
                if (k == 2) {                                         /* rainbow: colour changes along the band */
                    pos = 5L * 256L * (long)c / (long)(bw - 1);
                    i0 = (int)(pos / 256L); i1 = (i0 < 5) ? i0 + 1 : 5; f = pos % 256L;
                    col = RGB((int)((RMTB_Lerp(rb[i0][0], rb[i1][0], f)) * lv / 255), (int)((RMTB_Lerp(rb[i0][1], rb[i1][1], f)) * lv / 255),
                              (int)((RMTB_Lerp(rb[i0][2], rb[i1][2], f)) * lv / 255));
                } else col = RGB(lv, lv, lv);
                RMTB_FillRC(md, col, shift + c, r, shift + c + 1, r + 1);
            }
        }
        SelectObject(md, old);
    }
    DeleteDC(md);
    g_streakH = bh;
}

/* Make sure the work bitmap is at least w x h. */
static BOOL RMTB_BarWorkEnsure(HDC dc, int w, int h)
{
    if (g_barWork && g_barWorkW >= w && g_barWorkH >= h) return TRUE;
    if (g_barWork) { DeleteObject(g_barWork); g_barWork = 0; }
    g_barWork = CreateCompatibleBitmap(dc, w > 640 ? w : 640, h > 40 ? h : 40);
    if (!g_barWork) return FALSE;
    g_barWorkW = w > 640 ? w : 640; g_barWorkH = h > 40 ? h : 40;
    return TRUE;
}

/* Start a sweep: keep a clean copy of the bar of every active window. */
static void RMTB_BarBegin(void)
{
    int i;
    HDC wdc, cdc;
    HBITMAP old;
    for (i = 0; i < RMTB_MAX_WINDOWS; i++) {
        RMTB_ENTRY *e = &g_tab[i];
        if (!e->hwnd || !e->active || !e->hasBar || e->clean) continue;
        if (!IsWindow(e->hwnd) || !IsWindowVisible(e->hwnd) || IsIconic(e->hwnd)) continue;
        wdc = GetWindowDC(e->hwnd);
        if (!wdc) continue;
        RMTB_StreakMake(wdc, e->barH);
        cdc = CreateCompatibleDC(wdc);
        if (cdc) {
            e->clean = CreateCompatibleBitmap(wdc, e->barW, e->barH);
            if (e->clean) {
                old = SelectObject(cdc, e->clean);
                BitBlt(cdc, 0, 0, e->barW, e->barH, wdc, e->barL, e->barT, SRCCOPY);   /* the photo */
                SelectObject(cdc, old);
            }
            DeleteDC(cdc);
        }
        ReleaseDC(e->hwnd, wdc);
    }
}

/* Draw one picture of the title bar shimmer. 0.15: the picture is put together in a work bitmap (the clean
   bar + the light) and copied to the screen ONCE, so there is no flicker whatever the style. Styles:
   0 sweep, 1 twin sweep, 2 scanner (bounces), 3 rainbow sweep, 4 wide glow.
   visible = FALSE puts the whole clean bar back and forgets the photos. */
static void RMTB_BarStep(BOOL visible, int phase, int lastPhase)
{
    int i, n, kind, sw, total, p2, pos[2], k, bwid, style;
    HDC wdc, cdc, mdc, sdc;
    HBITMAP oldc, oldw, olds;

    (void)lastPhase;
    for (i = 0; i < RMTB_MAX_WINDOWS; i++) {
        RMTB_ENTRY *e = &g_tab[i];
        if (!e->hwnd || !e->clean) continue;
        if (!IsWindow(e->hwnd) || !IsWindowVisible(e->hwnd) || IsIconic(e->hwnd)) {
            if (!visible) { DeleteObject(e->clean); e->clean = 0; }
            continue;
        }
        wdc = GetWindowDC(e->hwnd);
        if (!wdc) continue;
        cdc = CreateCompatibleDC(wdc);
        if (cdc) {
            oldc = SelectObject(cdc, e->clean);
            IntersectClipRect(wdc, e->barL, e->barT, e->barL + e->barW, e->barT + e->barH);
            bwid = e->barW;
            if (!visible) {
                BitBlt(wdc, e->barL, e->barT, bwid, e->barH, cdc, 0, 0, SRCCOPY);       /* whole bar back */
            } else {
                style = g_look[1].barstyle;
                kind = (style == 4) ? 1 : (style == 3) ? 2 : 0;
                sw = RMTB_StreakWidth(kind);
                total = bwid + sw;
                n = 1; pos[0] = pos[1] = 0;
                if (style == 2) {                                                        /* scanner: there and back */
                    p2 = (phase < 500) ? phase * 2 : (1000 - phase) * 2;
                    pos[0] = (int)((long)(bwid - sw) * (long)p2 / 1000L);
                } else {
                    pos[0] = (int)((long)total * (long)phase / 1000L) - sw;
                    if (style == 1) { pos[1] = pos[0] - bwid / 4 - 24; n = 2; }          /* twin: a second streak behind */
                }
                mdc = CreateCompatibleDC(wdc);
                if (mdc && RMTB_BarWorkEnsure(wdc, bwid, e->barH)) {
                    oldw = SelectObject(mdc, g_barWork);
                    BitBlt(mdc, 0, 0, bwid, e->barH, cdc, 0, 0, SRCCOPY);               /* the clean bar */
                    if (g_streak[kind]) {
                        sdc = CreateCompatibleDC(wdc);
                        if (sdc) {
                            olds = SelectObject(sdc, g_streak[kind]);
                            for (k = 0; k < n; k++) BitBlt(mdc, pos[k], 0, sw, e->barH, sdc, 0, 0, SRCPAINT);   /* lay the light on */
                            SelectObject(sdc, olds);
                            DeleteDC(sdc);
                        }
                    }
                    BitBlt(wdc, e->barL, e->barT, bwid, e->barH, mdc, 0, 0, SRCCOPY);   /* one copy to the screen */
                    SelectObject(mdc, oldw);
                }
                if (mdc) DeleteDC(mdc);
            }
            SelectObject(cdc, oldc);
            DeleteDC(cdc);
        }
        ReleaseDC(e->hwnd, wdc);
        if (!visible) { DeleteObject(e->clean); e->clean = 0; }
    }
}

/* Stop the fast clock when nothing is animating any more. */
static void RMTB_MMMaybeStop(void)
{
    if (!g_shimRunning && !g_barRunning) RMTB_MMStop();
}

/* Work out how far along the border trip we are (from the real clock) and draw that. */
static void RMTB_ShimAdvance(void)
{
    DWORD now = RMTB_Now(), lap = (DWORD)g_look[1].shimtime, el;
    int phase;

    el = now - g_shimStart;
    if (el >= lap) {                                         /* the trip is finished */
        RMTB_ShimStep(FALSE, 1000, g_shimLastPhase);         /* clean up behind it */
        g_shimLastPhase = 0;
        if (g_look[1].shimmer == 3) g_shimStart = now;       /* "always": start the next trip at once */
        else { g_shimRunning = FALSE; RMTB_MMMaybeStop(); }
        return;
    }
    phase = (int)(el * 1000UL / lap);
    if (phase == g_shimLastPhase) return;
    RMTB_ShimStep(TRUE, phase, g_shimLastPhase);
    g_shimLastPhase = phase;
}

/* The same for the title bar streak. */
static void RMTB_BarAdvance(void)
{
    DWORD now = RMTB_Now(), lap = (DWORD)g_look[1].barshimtime, el;
    int phase;

    el = now - g_barStart;
    if (el >= lap) {
        RMTB_BarStep(FALSE, 1000, g_barLastPhase);           /* put the whole bar back */
        g_barLastPhase = 0;
        if (g_look[1].barshim == 3) { g_barStart = now; RMTB_BarBegin(); }
        else { g_barRunning = FALSE; RMTB_MMMaybeStop(); }
        return;
    }
    phase = (int)(el * 1000UL / lap);
    if (phase == g_barLastPhase) return;
    RMTB_BarStep(TRUE, phase, g_barLastPhase);
    g_barLastPhase = phase;
}

/* The fast clock's message arrived at RMTBRUN: draw the next picture(s).
   DUMB: "bell rang: move the shining spot and the light streak." */
void FAR PASCAL _export RMTB_ShimmerFrame(void)
{
    g_tickPending = 0;
    if (!g_enabled) return;
    if (g_shimRunning && g_look[1].shimmer != 0) RMTB_ShimAdvance();
    if (g_barRunning && g_look[1].barshim != 0) RMTB_BarAdvance();
}

static void RMTB_ShimStart(void)
{
    g_shimRunning = TRUE;
    g_shimStart = RMTB_Now();
    g_shimLastPhase = 0;
    RMTB_MMStart();
}

static void RMTB_BarStart(void)
{
    g_barRunning = TRUE;
    g_barStart = RMTB_Now();
    g_barLastPhase = 0;
    RMTB_BarBegin();
    RMTB_MMStart();
}

/* The slow clock: every 100 ms decide whether a trip / sweep should start (and, when there
   is no multimedia timer, also draw the animation from here).
   DUMB: "is it time to start the shimmer?" */
void CALLBACK _export RMTB_ShimmerTimer(HWND hwnd, UINT msg, UINT id, DWORD tm)
{
    int mode = g_look[1].shimmer, bmode = g_look[1].barshim;
    DWORD now;

    if (!g_enabled || (mode == 0 && bmode == 0)) return;
    now = RMTB_Now();
    if (mode != 0 && !g_shimRunning) {
        if (mode == 1 && now >= g_shimNext) {
            RMTB_ShimStart();
            g_shimNext = now + (DWORD)RMTB_ShimRand(5000, 15000) + (DWORD)g_look[1].shimtime;
        } else if (mode == 2 && g_shimRequest) {
            g_shimRequest = FALSE;
            RMTB_ShimStart();
        }
    }
    if (bmode != 0 && !g_barRunning) {
        if (bmode == 1 && now >= g_barNext) {
            RMTB_BarStart();
            g_barNext = now + (DWORD)RMTB_ShimRand(8000, 22000) + (DWORD)g_look[1].barshimtime;
        } else if (bmode == 2 && g_barRequest) {
            g_barRequest = FALSE;
            RMTB_BarStart();
        }
    }
    if (!g_mmTimer) {                                        /* no fast clock: animate from here */
        if (g_shimRunning && mode != 0) RMTB_ShimAdvance();
        if (g_barRunning && bmode != 0) RMTB_BarAdvance();
    }
}

/* Start or stop the clocks to match the settings (call after reading the INI).
   Must be called from RMTBRUN's task (Install and Reload are). */
static void RMTB_ShimSetup(void)
{
    int mode = g_look[1].shimmer, bmode = g_look[1].barshim;
    if (g_shimTimer) { KillTimer(NULL, g_shimTimer); g_shimTimer = 0; }
    RMTB_MMStop();
    if (g_barRunning) RMTB_BarStep(FALSE, 1000, g_barLastPhase);        /* put any bar back */
    g_shimRunning = FALSE; g_shimRequest = FALSE; g_shimLastPhase = 0;
    g_barRunning = FALSE;  g_barRequest = FALSE;  g_barLastPhase = 0;
    if ((mode > 0 || bmode > 0) && g_enabled) {
        RMTB_MMLoad();
        g_shimNext = RMTB_Now() + (DWORD)RMTB_ShimRand(3000, 8000);       /* first random trip after 3..8 seconds */
        g_barNext  = RMTB_Now() + (DWORD)RMTB_ShimRand(5000, 12000);
        g_shimTimer = SetTimer(NULL, 0, g_pTimeSetEvent ? RMTB_SHIM_POLL_MS : RMTB_SHIM_FALLBACK_MS,
                               (TIMERPROC)RMTB_ShimmerTimer);
        if (mode == 3) RMTB_ShimStart();
        if (bmode == 3) RMTB_BarStart();
    }
}

/* ---- 0.17: NO FLASH OF THE OLD TITLE BAR ----------------------------------------------------
   GENERAL COMMENT
   When a window is activated or its title changes, Windows draws its own plain title bar first and only
   THEN do we paint ours over it - for a moment you could see the old one. Windows only draws the caption
   of a window that is VISIBLE, so for the length of that one call the window's visible flag is switched
   off, the call is made (the window still does all its book-keeping), the flag is put back, and we paint
   our bar. (QuietPaint=0 turns this off. Only used with the slim / glass / flat frames, because with
   Windows' own frame it is Windows that must redraw the border colours.)
   DUMB EXPLANATION
   We put a "do not draw" sign on the window while Windows does its paperwork, then take it down and
   draw the window ourselves - so the old look never appears.
   ----------------------------------------------------------------------------------------- */
static LONG RMTB_CallQuiet(FARPROC orig, HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    DWORD st = GetWindowLong(hwnd, GWL_STYLE);
    LONG r;
    if (!(st & WS_VISIBLE)) return CallWindowProc(orig, hwnd, msg, wp, lp);
    SetWindowLong(hwnd, GWL_STYLE, st & ~(DWORD)WS_VISIBLE);
    r = CallWindowProc(orig, hwnd, msg, wp, lp);
    if (IsWindow(hwnd)) SetWindowLong(hwnd, GWL_STYLE, GetWindowLong(hwnd, GWL_STYLE) | WS_VISIBLE);
    return r;
}

/* ==========================================================================
   0.15: HOVER EFFECTS on the menu bar and the title bar buttons (HoverStyle, HoverMenus, HoverButtons)

   GENERAL COMMENT
   Windows only reacts to the mouse over these things when you press. With this, when the mouse is over a
   menu bar item, the system-menu box or the minimise / maximise button, it lights up (glow = lighter,
   outline = a thin light frame, or both). We hear about the mouse over these parts as WM_NCMOUSEMOVE with
   the hit-test code of the part (3 system box, 5 menu bar, 8 minimise, 9 maximise); a short timer notices
   when the mouse has left, and the part is drawn normally again.
   DUMB EXPLANATION
   We watch where the mouse is. When it is over a button or menu word we paint it a bit brighter (or with a
   thin frame); when the mouse goes away we paint it normally again.
   ========================================================================== */
#define RMTB_HOVER_TIMER 0x7E55
#ifndef WM_NCHITTEST
#define WM_NCHITTEST 0x0084
#endif

/* Glow (lighter) and / or outline on a button that has just been drawn at (x, y, w, h). */
static void RMTB_HoverFx(HDC dc, int x, int y, int w, int h, int style)
{
    int i, j;
    COLORREF c, o = RGB(236, 244, 255);
    if (style & 1) {
        for (j = 1; j < h - 1; j++)
            for (i = 1; i < w - 1; i++) {
                c = GetPixel(dc, x + i, y + j);
                if (c == 0xFFFFFFFFUL) continue;
                SetPixel(dc, x + i, y + j, RGB(RMTB_Lerp(GetRValue(c), 255, 70L), RMTB_Lerp(GetGValue(c), 255, 70L), RMTB_Lerp(GetBValue(c), 255, 70L)));
            }
    }
    if (style & 2) {
        RMTB_FillRC(dc, o, x, y, x + w, y + 1);        RMTB_FillRC(dc, o, x, y + h - 1, x + w, y + h);
        RMTB_FillRC(dc, o, x, y, x + 1, y + h);        RMTB_FillRC(dc, o, x + w - 1, y, x + w, y + h);
    }
}

/* Draw title bar button 'which' (1 system box, 2 minimise, 3 maximise / restore), lit or normal. */
static void RMTB_HoverButton(HWND hwnd, RMTB_ENTRY *e, int which, int on)
{
    RECT rb;
    int kind, st = e->active ? 1 : 0;
    HDC dc;

    if (!g_look[st].buttons) return;
    if (which == 1)      { if (!e->hasSys) return; rb = e->rcSys; kind = RMTB_BTN_SYS; }
    else if (which == 2) { if (!e->hasMin) return; rb = e->rcMin; kind = RMTB_BTN_MIN; }
    else                 { if (!e->hasMax) return; rb = e->rcMax; kind = IsZoomed(hwnd) ? RMTB_BTN_RESTORE : RMTB_BTN_MAX; }
    dc = GetWindowDC(hwnd);
    if (!dc) return;
    RMTB_DrawButtonEx(dc, rb.left, rb.top, rb.right - rb.left, rb.bottom - rb.top, kind, 0, g_look[st].btnstyle, g_look[st].mid);
    if (on) RMTB_HoverFx(dc, rb.left, rb.top, rb.right - rb.left, rb.bottom - rb.top, g_look[1].hover);
    ReleaseDC(hwnd, dc);
}

/* Draw menu bar item idx (a slot of the item table), lit or normal. */
static void RMTB_HoverMenu(HWND hwnd, int idx, int on)
{
    RECT rc;
    HDC dc;
    if (!g_mi || idx < 0 || idx >= RMTB_MI_MAX || !g_mi[idx].owner || g_mi[idx].xr <= g_mi[idx].xl) return;
    rc.left = g_mi[idx].xl; rc.right = g_mi[idx].xr; rc.top = g_mi[idx].yt; rc.bottom = g_mi[idx].yb;
    dc = GetWindowDC(hwnd);
    if (!dc) return;
    RMTB_PaintMenuItem(dc, &rc, g_mi[idx].text, RMTB_MK_BAR, g_mi[idx].sub != 0, on ? RMTB_ODS_HOVER : 0, &g_look[1]);
    ReleaseDC(hwnd, dc);
}

/* Nothing is lit any more: draw what was lit normally. */
static void RMTB_HoverClear(HWND hwnd, RMTB_ENTRY *e)
{
    int was = e->hov, wi = e->hovIdx;
    if (!was) return;
    e->hov = 0; e->hovIdx = -1;
    KillTimer(hwnd, RMTB_HOVER_TIMER);
    if (!IsWindow(hwnd) || IsIconic(hwnd)) return;
    if (was == 4) RMTB_HoverMenu(hwnd, wi, 0); else RMTB_HoverButton(hwnd, e, was, 0);
}

/* Light part 'kind' (item idx), un-lighting the previous one. */
static void RMTB_HoverSet(HWND hwnd, RMTB_ENTRY *e, int kind, int idx)
{
    int was = e->hov, wi = e->hovIdx;
    if (was == kind && wi == idx) return;
    e->hov = kind; e->hovIdx = idx;
    if (was) { if (was == 4) RMTB_HoverMenu(hwnd, wi, 0); else RMTB_HoverButton(hwnd, e, was, 0); }
    SetTimer(hwnd, RMTB_HOVER_TIMER, 70, NULL);
    if (kind == 4) RMTB_HoverMenu(hwnd, idx, 1); else RMTB_HoverButton(hwnd, e, kind, 1);
}

/* WM_NCMOUSEMOVE with hit-test code 'hit' at screen position lp. */
static void RMTB_HoverMove(HWND hwnd, RMTB_ENTRY *e, int hit, LPARAM lp)
{
    RECT wr;
    int px, py, i, k = 0, idx = -1;
    HMENU hm;

    if (IsIconic(hwnd) || !e->hasBar) { RMTB_HoverClear(hwnd, e); return; }
    if (hit == 3 && g_look[1].hoverbtn) k = 1;
    else if (hit == RMTB_HT_MIN && g_look[1].hoverbtn) k = 2;
    else if (hit == RMTB_HT_MAX && g_look[1].hoverbtn) k = 3;
    else if (hit == 5 && g_look[1].hovermenu && g_look[1].menustyle == 2 && g_mi) {
        GetWindowRect(hwnd, &wr);
        px = (int)(short)LOWORD(lp) - wr.left; py = (int)(short)HIWORD(lp) - wr.top;
        hm = GetMenu(hwnd);
        for (i = 0; i < RMTB_MI_MAX; i++)
            if (g_mi[i].owner == hm && g_mi[i].bar && g_mi[i].xr > g_mi[i].xl &&
                px >= g_mi[i].xl && px < g_mi[i].xr && py >= g_mi[i].yt && py < g_mi[i].yb) { idx = i; break; }
        if (idx >= 0) k = 4;
    }
    if (k == 0) RMTB_HoverClear(hwnd, e); else RMTB_HoverSet(hwnd, e, k, idx);
}

/* The hover timer: has the mouse left the lit part? */
static void RMTB_HoverTimer(HWND hwnd, RMTB_ENTRY *e)
{
    POINT pt;
    RECT wr;
    LONG hit;
    int px, py;

    if (!e->hov) { KillTimer(hwnd, RMTB_HOVER_TIMER); return; }
    GetCursorPos(&pt);
    hit = SendMessage(hwnd, WM_NCHITTEST, 0, MAKELONG(pt.x, pt.y));
    if ((e->hov == 1 && hit == 3) || (e->hov == 2 && hit == RMTB_HT_MIN) || (e->hov == 3 && hit == RMTB_HT_MAX)) return;
    if (e->hov == 4 && hit == 5 && g_mi && e->hovIdx >= 0) {
        GetWindowRect(hwnd, &wr); px = pt.x - wr.left; py = pt.y - wr.top;
        if (px >= g_mi[e->hovIdx].xl && px < g_mi[e->hovIdx].xr && py >= g_mi[e->hovIdx].yt && py < g_mi[e->hovIdx].yb) return;
    }
    RMTB_HoverClear(hwnd, e);
}

/* ==========================================================================
   0.14/0.15: FULL WINDOW DRAG (FullDrag=1)

   GENERAL COMMENT
   Windows 3.1x drags only an OUTLINE while you hold the title bar. With this option the real
   window follows the mouse. We take over the mouse when you press on the title bar (hit-test
   code 2): the mouse is captured, and each time we have caught up with the mouse the window is
   moved with SetWindowPos and its title bar repainted at once, so the glass follows.
   0.15: Windows 3.1x is "cooperative": other programs only run when we hand over the processor.
   While the mouse kept moving we never did, so the programs behind could not repaint the area the
   window had uncovered (the grey patch you saw until you let go). Now every step ends with Yield(),
   and several mouse moves that arrive together are combined into one step.
   Esc cancels (the window jumps back), letting go ends it. Double-click on the title bar and the
   system menu are unaffected.
   DUMB EXPLANATION
   Instead of dragging a dotted rectangle, we move the actual window each time the mouse has moved,
   redraw its title bar, and then let the other programs have a go at repainting what we uncovered.
   ========================================================================== */
static BOOL RMTB_DragWindow(HWND hwnd, LPARAM lp)
{
    RECT wr, pc;
    POINT pt, tl;
    MSG msg;
    int sx, sy, bx, by, nx, ny, cx0, cy0, scrW, scrH, w, h;
    BOOL moved = FALSE, done = FALSE, cancel = FALSE, pending = FALSE, perf = g_look[1].perflog ? TRUE : FALSE, child;
    DWORD tStep = 0UL, tA = 0UL, tB = 0UL, dStep, slot = (DWORD)g_look[1].dragms * 1000UL, slowUs;
    HWND par = 0;
    RMTB_ENTRY *e;

    if (IsZoomed(hwnd) || IsIconic(hwnd)) return FALSE;
    child = (GetWindowLong(hwnd, GWL_STYLE) & WS_CHILD) ? TRUE : FALSE;      /* 0.18: also windows inside another (Program Manager groups ...) */
    if (child) { par = GetParent(hwnd); if (!par) return FALSE; }
    GetWindowRect(hwnd, &wr);
    w = wr.right - wr.left; h = wr.bottom - wr.top;
    tl.x = wr.left; tl.y = wr.top;
    if (child) { ScreenToClient(par, &tl); GetClientRect(par, &pc); scrW = pc.right; scrH = pc.bottom; }
    else { scrW = GetSystemMetrics(SM_CXSCREEN); scrH = GetSystemMetrics(SM_CYSCREEN); }
    bx = tl.x; by = tl.y;                                                   /* where the window is, in the coordinates SetWindowPos uses */
    sx = (int)(short)LOWORD(lp); sy = (int)(short)HIWORD(lp);               /* where the mouse went down (screen coordinates) */
    cx0 = bx; cy0 = by;
    g_depth++;                                                              /* keep this DLL loaded while we drag */
    e = RMTB_Find(hwnd);
    if (e) RMTB_HoverClear(hwnd, e);
    if (!g_speed) RMTB_Bench();
    slowUs = (g_speed == 1) ? 60000UL : (g_speed == 2) ? 28000UL : 20000UL;     /* how long a step may take before the glass is refreshed less often */
    if (perf) RMTB_PerfReset();
    g_glSkip = 0;
    SetCapture(hwnd);
    for (;;) {
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {                  /* empty the queue first */
            if (msg.message == WM_QUIT) { PostQuitMessage((int)msg.wParam); done = TRUE; break; }
            if (msg.message == WM_MOUSEMOVE || msg.message == WM_NCMOUSEMOVE) pending = TRUE;      /* many moves = one step */
            else if (msg.message == WM_LBUTTONUP || msg.message == WM_NCLBUTTONUP) { done = TRUE; break; }
            else if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { cancel = TRUE; done = TRUE; break; }
            else { TranslateMessage(&msg); DispatchMessage(&msg); }
        }
        if (done || !IsWindow(hwnd)) break;
        if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) break;                /* let go without us seeing the message */
        if (pending) {
            pending = FALSE;
            GetCursorPos(&pt);
            nx = bx + pt.x - sx; ny = by + pt.y - sy;
            if (ny < 0) ny = 0;                                              /* keep the title bar on screen (or inside the parent) */
            if (ny > scrH - 22) ny = scrH - 22;
            if (nx < 60 - w) nx = 60 - w;
            if (nx > scrW - 60) nx = scrW - 60;
            if (nx != cx0 || ny != cy0) {
                tStep = RMTB_Micro();
                SetWindowPos(hwnd, 0, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                tA = RMTB_Micro();
                cx0 = nx; cy0 = ny; moved = TRUE;
                e = RMTB_Find(hwnd);
                if (e) RMTB_Paint(hwnd, e->active);                          /* the glass bar follows at once */
                tB = RMTB_Micro();
                dStep = tB - tStep;
                if (perf) {                                                  /* write the times down */
                    g_pfN++; g_pfStep += dStep; if (dStep > g_pfStepMax) g_pfStepMax = dStep;
                    g_pfMove += tA - tStep; if (tA - tStep > g_pfMoveMax) g_pfMoveMax = tA - tStep;
                    g_pfPaint += tB - tA;   if (tB - tA > g_pfPaintMax) g_pfPaintMax = tB - tA;
                }
                g_glSkip = (dStep > slowUs + slowUs / 2UL) ? 2 : (dStep > slowUs) ? 1 : 0;   /* a slow step: refresh the glass picture less often */
                if (slot) {                                                  /* keep to one step per slot (default 16 ms = 60 a second) */
                    while (RMTB_Since(tStep) < slot) Yield();                /* ... handing the processor over while we wait */
                }
            }
        }
        tA = perf ? RMTB_Micro() : 0UL;
        Yield();                                                            /* let the other programs repaint what was uncovered */
        if (!pending) WaitMessage();                                        /* nothing to do until the next message */
        if (perf) g_pfYield += RMTB_Micro() - tA;
    }
    ReleaseCapture();
    if (cancel && moved && IsWindow(hwnd)) SetWindowPos(hwnd, 0, bx, by, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    g_glSkip = 0;
    if (perf && moved) RMTB_PerfWrite(w, h);
    g_depth--;
    return TRUE;
}

/* ---- 0.19: AUTOMATIC DRAG FOR THE SPEED TEST (used by RMTTEST.EXE) -----------------------
   Moves the window hwnd back and forth (and a little up and down) for 'ms' milliseconds using exactly the
   steps of a Full Window Drag (move, repaint the glass bar, pace, hand the processor over), so that the
   timing report written afterwards describes what a real drag costs. Returns the number of steps, or -1 if
   it could not run. ESC stops it early.
   DUMB EXPLANATION: the same as dragging a window with the mouse, but done by the computer, for a stopwatch. */
long FAR PASCAL _export RMTB_AutoDrag(HWND hwnd, int ms)
{
    RECT wr;
    MSG msg;
    int w, h, scrW, scrH, span, yspan, nx, ny, cx0, cy0;
    DWORD t0, tStep, tA, tB, dStep, slowUs, slot = (DWORD)g_look[1].dragms * 1000UL, el, ph, q;
    RMTB_ENTRY *e = RMTB_Find(hwnd);

    if (!e || IsIconic(hwnd) || IsZoomed(hwnd)) return -1L;
    GetWindowRect(hwnd, &wr);
    w = wr.right - wr.left; h = wr.bottom - wr.top;
    scrW = GetSystemMetrics(SM_CXSCREEN); scrH = GetSystemMetrics(SM_CYSCREEN);
    span = scrW - w - 40; if (span < 50) span = 50;
    yspan = scrH - h - 60; if (yspan > 120) yspan = 120; if (yspan < 0) yspan = 0;
    if (!g_speed) RMTB_Bench();
    slowUs = (g_speed == 1) ? 60000UL : (g_speed == 2) ? 28000UL : 20000UL;
    RMTB_PerfReset();
    g_glSkip = 0;
    cx0 = wr.left; cy0 = wr.top;
    t0 = RMTB_Micro();
    g_depth++;
    for (;;) {
        el = RMTB_Since(t0) / 1000UL;
        if (el >= (DWORD)ms) break;
        if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) break;
        ph = el % 3000UL; q = (ph < 1500UL) ? ph : 3000UL - ph;                 /* sideways: there and back every 3 seconds */
        nx = 20 + (int)((long)span * (long)q / 1500L);
        ph = (el * 2UL) % 2000UL; q = (ph < 1000UL) ? ph : 2000UL - ph;         /* up and down a little */
        ny = 30 + (int)((long)yspan * (long)q / 1000L);
        if (nx != cx0 || ny != cy0) {
            tStep = RMTB_Micro();
            SetWindowPos(hwnd, 0, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            tA = RMTB_Micro();
            cx0 = nx; cy0 = ny;
            e = RMTB_Find(hwnd);
            if (e) RMTB_Paint(hwnd, e->active);
            tB = RMTB_Micro();
            dStep = tB - tStep;
            g_pfN++; g_pfStep += dStep; if (dStep > g_pfStepMax) g_pfStepMax = dStep;
            g_pfMove += tA - tStep; if (tA - tStep > g_pfMoveMax) g_pfMoveMax = tA - tStep;
            g_pfPaint += tB - tA;   if (tB - tA > g_pfPaintMax) g_pfPaintMax = tB - tA;
            g_glSkip = (dStep > slowUs + slowUs / 2UL) ? 2 : (dStep > slowUs) ? 1 : 0;
            if (slot) { while (RMTB_Since(tStep) < slot) Yield(); }
        }
        tA = RMTB_Micro();
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
        Yield();
        g_pfYield += RMTB_Micro() - tA;
    }
    g_glSkip = 0;
    g_depth--;
    RMTB_PerfWrite(w, h);
    return (long)g_pfN;
}

/* 0.20: the speed class of this computer (1 fast, 2 medium, 3 slow) and how many microseconds the test blur took. */
int FAR PASCAL _export RMTB_GetSpeed(long FAR *us)
{
    if (!g_speed) RMTB_Bench();
    if (us) *us = (long)g_benchUs;
    return g_speed;
}

/* The name of the test now running, to be printed in front of its log lines ("" = none). */
void FAR PASCAL _export RMTB_PerfLabel(LPSTR name)
{
    int i = 0;
    while (name && name[i] && i < 46) { g_perfLabel[i] = name[i]; i++; }
    g_perfLabel[i] = 0;
}

/* ==========================================================================
   Taking over / releasing windows
   ========================================================================== */

/* Put our procedure in front of the window's own one.
   Returns a result code (also written to the debug log):
     0 attached   1 bad window   2 window procedure not ready yet
     3 already ours   4 launcher's own window   5 notebook full
     6 Windows refused the change
   DUMB: "hire our doorman for this window, remember who the old one was." */
static int RMTB_AttachCore(HWND hwnd, BOOL active)
{
    RMTB_ENTRY *e;
    FARPROC orig, mine;
    LONG prev;
    int i;

    if (!hwnd || !IsWindow(hwnd)) return 1;
    mine = (FARPROC)RMTB_SubProc;
    orig = (FARPROC)GetWindowLong(hwnd, GWL_WNDPROC);
    if (!orig) return 2;                     /* not ready yet - try later  */
    if (orig == mine) return 3;              /* already ours               */

    /* 0.2 FIX: never take over the launcher's own window.
       GENERAL: in 0.1 the launcher's window was subclassed too. When you closed
       RMTITLE, the launcher's own close code ran INSIDE our procedure, unloaded
       this DLL, and then Windows tried to return into the (now deleted) DLL -
       a General Protection Fault in USER.EXE.
       DUMB: we had hired a doorman for the caretaker's own front door, and then
       the caretaker demolished the doorman's office while the doorman was still
       standing in the doorway. Now the caretaker's door is simply left alone. */
    {
        char cls[24];
        if (GetClassName(hwnd, cls, sizeof(cls)) > 0 && lstrcmp(cls, "RMTBRunClass") == 0)
            return 4;
    }

    e = RMTB_Find(hwnd);                     /* stale row from a dead window with same handle? */
    if (!e) {
        for (i = 0; i < RMTB_MAX_WINDOWS; i++)
            if (!g_tab[i].hwnd) { e = &g_tab[i]; break; }
    }
    if (!e) return 5;                        /* notebook full - skip this window */

    e->hwnd = hwnd; e->orig = orig; e->active = active;
    e->hasMin = FALSE; e->hasMax = FALSE; e->hasBar = FALSE; e->clean = 0;
    e->gMem = 0; e->gBits = 0; e->gW = 0; e->gH = 0; e->gValid = FALSE;
    e->hasSys = FALSE; e->btnW = 0; e->hov = 0; e->hovIdx = -1;
    e->gStale = FALSE; e->gC0 = 0; e->gL0 = 0; e->gB0 = 0;
    prev = SetWindowLong(hwnd, GWL_WNDPROC, (LONG)mine);
    if (prev != (LONG)orig) {                /* did not take - undo the row */
        if (prev) SetWindowLong(hwnd, GWL_WNDPROC, prev);
        e->hwnd = 0;
        return 6;
    }
    return 0;
}

/* Same as above, plus a line in the debug diary. */
static int RMTB_Attach(HWND hwnd, BOOL active)
{
    int res = RMTB_AttachCore(hwnd, active);
    RMTB_Log(1, "attach", hwnd, res);
    return res;
}

/* The window's own procedure replacement. EVERY message passes through here.
   DUMB: "the second doorman: pass everything to the first, then, for the few
   'redraw your title' messages, paint our gradient afterwards." */
LRESULT CALLBACK _export RMTB_SubProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    RMTB_ENTRY *e;
    FARPROC orig;
    LRESULT r;

    e = RMTB_Find(hwnd);
    if (!e) return DefWindowProc(hwnd, msg, wp, lp);   /* should never happen */
    orig = e->orig;

    /* 0.6: a press on the minimise / maximise button - track it ourselves so the
       pressed look is the chrome one. (Hit-test code 8 = minimise, 9 = maximise.) */
    if (msg == WM_NCLBUTTONDOWN && g_enabled && (wp == RMTB_HT_MIN || wp == RMTB_HT_MAX) &&
        g_look[e->active ? 1 : 0].buttons && RMTB_TrackButton(hwnd, (int)wp))
        return 0L;

    /* 0.15: hover effects on the menu bar and the title bar buttons. */
    if (g_enabled && g_look[1].hover != 0) {
        if (msg == WM_NCMOUSEMOVE) RMTB_HoverMove(hwnd, e, (int)wp, lp);
        else if (msg == WM_TIMER && wp == RMTB_HOVER_TIMER) { RMTB_HoverTimer(hwnd, e); return 0L; }
        else if (msg == WM_INITMENU || msg == WM_NCLBUTTONDOWN || msg == WM_MOUSEMOVE) RMTB_HoverClear(hwnd, e);
    }

    /* 0.14: full window drag: a press on the title bar (hit-test code 2) is handled by us. */
    if (msg == WM_NCLBUTTONDOWN && wp == 2 && g_enabled && g_look[1].fulldrag && !RMTB_Light() && RMTB_DragWindow(hwnd, lp))
        return 0L;

    /* 0.13/0.14: a window is about to be shown, moved or resized: photograph what it will cover (glass). */
    if (g_enabled && g_look[1].glass && g_look[1].slim == 2 && !RMTB_Light()) {
        if (msg == WM_TIMER && wp == RMTB_REPAINT_TIMER) { KillTimer(hwnd, RMTB_REPAINT_TIMER); RMTB_Paint(hwnd, e->active); return 0L; }
        if (g_look[1].glasssrc == 0) {                                     /* (desktop-only glass needs no pictures) */
            if (msg == WM_WINDOWPOSCHANGING && lp) RMTB_GlassPrepare(hwnd, e, (RMTB_WPOS FAR *)lp);
            else if (msg == WM_SHOWWINDOW && wp) RMTB_GlassShow(hwnd, e);
            else if (msg == WM_SHOWWINDOW && !wp && IsWindowVisible(hwnd)) { RECT hr; GetWindowRect(hwnd, &hr); RMTB_GlassStaleFor(hwnd, &hr, NULL); }
        }
    }

    /* 0.12: menu items we converted to owner-drawn: measure and draw them ourselves (always, even
       if the feature has just been switched off, so no entry is ever left blank). */
    if (g_mi) {
        if (msg == WM_MEASUREITEM && lp && RMTB_MenuMeasureMsg((MEASUREITEMSTRUCT FAR *)lp)) return 1L;
        if (msg == WM_DRAWITEM    && lp && RMTB_MenuDrawMsg((DRAWITEMSTRUCT FAR *)lp))       return 1L;
        if (msg == WM_MENUCHAR) {
            LONG mc = RMTB_MenuChar((UINT)LOWORD(wp), (HMENU)HIWORD(lp));
            if (mc) return mc;
        }
    }

    /* 0.20i: a menu has just closed (Windows says so with item number -1 and no menu): wipe the spot shortly after. */
    if (msg == WM_MENUSELECT && g_ghostSet && LOWORD(lp) == 0xFFFF && HIWORD(lp) == 0) {
        if (!SetTimer(hwnd, RMTB_GHOST_TIMER, 60, NULL)) RMTB_GhostClean();
    }
    if (msg == WM_TIMER && wp == RMTB_GHOST_TIMER) { KillTimer(hwnd, RMTB_GHOST_TIMER); RMTB_GhostClean(); return 0L; }

    /* 0.7: our private "tidy the rounded corners" timer fired (it is not for the program). */
    if (msg == WM_TIMER && wp == RMTB_TIMER_ID) {
        KillTimer(hwnd, RMTB_TIMER_ID);
        g_shimRequest = TRUE; g_barRequest = TRUE;    /* shimmer after a move or resize */
        if (g_enabled && g_look[e->active ? 1 : 0].rounded > 0)
            RMTB_RoundWindow(hwnd, g_look[e->active ? 1 : 0].rounded, e->active);
        return 0L;
    }

    /* 0.2: g_depth counts how many calls are currently 'inside' our code, so
       RMTB_Uninstall can tell when it is NOT yet safe to unload the DLL (for
       example a program showing a message box from inside its own window code).
       DUMB: a sign-in sheet - 'is anyone still in the building?' */
    if (msg == WM_NCDESTROY) {               /* window is dying: forget it */
        if (g_enabled && g_look[1].glass && g_look[1].glasssrc == 0 && IsWindowVisible(hwnd)) { RECT dr; GetWindowRect(hwnd, &dr); RMTB_GlassStaleFor(hwnd, &dr, NULL); }
        RMTB_GlassFree(e);
        e->hwnd = 0;
        g_depth++;
        r = CallWindowProc(orig, hwnd, msg, wp, lp);
        g_depth--;
        return r;
    }

    g_depth++;
    if (g_enabled && g_look[1].quiet && g_look[1].slim != 0 && (msg == WM_NCACTIVATE || msg == WM_SETTEXT) && !IsIconic(hwnd))
        r = RMTB_CallQuiet(orig, hwnd, msg, wp, lp);          /* 0.17: with Windows' own caption drawing switched off for this call */
    else
        r = CallWindowProc(orig, hwnd, msg, wp, lp);   /* the program does its normal thing */
    g_depth--;

    switch (msg) {
    case WM_NCACTIVATE:                      /* window gained/lost focus  */
        e = RMTB_Find(hwnd);                 /* (re-find: window may be gone) */
        if (e) { e->active = (wp != 0); RMTB_Paint(hwnd, e->active); if (wp != 0) { g_shimRequest = TRUE; g_barRequest = TRUE; RMTB_ConvertBarOf(hwnd); } }   /* shimmer on activate; 0.12: menus */
        break;
    case WM_INITMENUPOPUP:                   /* 0.12: a drop-down is about to open - make its items ours */
        if (g_enabled && g_look[1].menustyle == 2 && HIWORD(lp) == 0) {
            RMTB_ConvertMenu((HMENU)wp, 0, FALSE);
            if (g_look[1].menuanim && !RMTB_Light()) RMTB_AnimArm((HMENU)wp);     /* 0.20: photograph the screen before it opens */
        }
        break;
    case WM_INITMENU:                        /* 0.12: a menu bar is about to be used */
        RMTB_ConvertBarOf(hwnd);
        break;
    case WM_MOVE:                            /* 0.7: after a move or resize, tidy the rounded */
    case WM_SIZE:                            /*      corners once the windows behind have repainted */
        e = RMTB_Find(hwnd);
        if (e && g_enabled && g_look[e->active ? 1 : 0].rounded > 0)
            SetTimer(hwnd, RMTB_TIMER_ID, 90, NULL);
        break;
    case WM_NCLBUTTONDOWN:                   /* 0.5: a click on the bar/buttons has finished */
    case WM_NCPAINT:                         /* frame/title needs redrawing */
    case WM_SETTEXT:                         /* title text changed          */
        e = RMTB_Find(hwnd);
        if (e) RMTB_Paint(hwnd, e->active);
        break;
    }
    return r;
}

/* Is this window one we want (has a real title bar)? */
static BOOL RMTB_WantStyle(DWORD style)
{
    return ((style & WS_CAPTION) == WS_CAPTION) ? TRUE : FALSE;
}

/* ---- 0.3: MDI child windows -------------------------------------------
   GENERAL COMMENT
   Programs like File Manager keep their document windows ("children") inside
   a special parent called an MDI client. Windows adds the title bar to those
   children itself, AFTER our creation hook looks at them, so the 0.2 check
   ("has a title bar style?") missed them. 0.3 recognises them by their
   parent instead (class name MDICLIENT), and also catches any that were
   missed when focus moves into them.
   DUMB EXPLANATION
   Instead of asking "does this window have a title bar yet?" - Windows hasn't
   finished building it - we ask "does it live inside a document area?" If it
   does, it's a document window and it gets the gradient.
   ----------------------------------------------------------------------- */

/* Is 'p' an MDI client (the document area of a program)? */
static BOOL RMTB_IsMdiClient(HWND p)
{
    char cls[16];
    if (!p) return FALSE;
    if (GetClassName(p, cls, sizeof(cls)) <= 0) return FALSE;
    return (lstrcmpi(cls, "MDICLIENT") == 0) ? TRUE : FALSE;
}

/* Is 'h' a document window inside an MDI client? */
static BOOL RMTB_IsMdiChild(HWND h)
{
    return h ? RMTB_IsMdiClient(GetParent(h)) : FALSE;
}

/* Is this document window the active one (in an active program)? */
static BOOL RMTB_MdiActive(HWND h)
{
    HWND client = GetParent(h);
    HWND frame;
    if (!client) return FALSE;
    if ((HWND)LOWORD(SendMessage(client, WM_MDIGETACTIVE, 0, 0L)) != h) return FALSE;
    frame = GetParent(client);
    return (frame && frame == GetActiveWindow()) ? TRUE : FALSE;
}

/* Starting at 'h', look up through its parents for a document window that we
   have not taken over yet, and take it over now.
   DUMB: "someone just clicked inside a document; make sure that document's
   title bar has our doorman too." */
static void RMTB_AttachMdiAncestor(HWND h)
{
    int depth;
    BOOL act;
    for (depth = 0; h && depth < 6; depth++) {
        if (RMTB_IsMdiChild(h)) {
            if (!RMTB_Find(h)) {
                act = RMTB_MdiActive(h);
                if (RMTB_Attach(h, act) == 0) RMTB_Paint(h, act);
            }
            return;
        }
        h = GetParent(h);
    }
}

/* Windows tells us about every window being created / activated.
   IMPORTANT: for HCBT_CREATEWND a non-zero return would CANCEL the window, so
   we always return whatever the next hook returns (normally 0).
   DUMB: "a doorbell that rings whenever a new window appears." */
LRESULT CALLBACK _export RMTB_CbtHook(int code, WPARAM wp, LPARAM lp)
{
    if (g_enabled) {
        if (code == HCBT_CREATEWND) {
            RMTB_CBTCREATE FAR *cw = (RMTB_CBTCREATE FAR *)lp;
            if (cw && cw->lpcs &&
                (RMTB_WantStyle(cw->lpcs->style) || RMTB_IsMdiClient(cw->lpcs->hwndParent)))
                RMTB_Attach((HWND)wp, FALSE);
        } else if (code == HCBT_ACTIVATE) {
            /* Safety net: if a window was missed at creation, catch it now. */
            if (!RMTB_Find((HWND)wp) &&
                RMTB_WantStyle(GetWindowLong((HWND)wp, GWL_STYLE)))
                RMTB_Attach((HWND)wp, TRUE);
        } else if (code == HCBT_SETFOCUS) {
            /* Safety net for document windows (see the 0.3 note above). */
            RMTB_AttachMdiAncestor((HWND)wp);
        }
    }
    return CallNextHookEx(g_hHook, code, wp, lp);
}

/* Used once at start-up to take over windows that already exist.
   DUMB: "walk round the room and hire a doorman for everyone already here." */
BOOL CALLBACK _export RMTB_EnumProc(HWND hwnd, LPARAM lp)
{
    BOOL mdi = RMTB_IsMdiChild(hwnd);
    if (!RMTB_Find(hwnd) && (mdi || RMTB_WantStyle(GetWindowLong(hwnd, GWL_STYLE))))     /* 0.20g: never take a window over twice */
        RMTB_Attach(hwnd, mdi ? RMTB_MdiActive(hwnd) : (hwnd == GetActiveWindow()));
    EnumChildWindows(hwnd, (WNDENUMPROC)RMTB_EnumProc, 0L); /* document windows etc. */
    return TRUE;
}

/* Ask every window we manage to redraw its frame (so a change shows at once). */
static void RMTB_RedrawAll(void)
{
    int i;
    for (i = 0; i < RMTB_MAX_WINDOWS; i++)
        if (g_tab[i].hwnd && IsWindow(g_tab[i].hwnd))
            SendMessage(g_tab[i].hwnd, WM_NCPAINT, 1, 0L);
}

/* ==========================================================================
   Functions called by RMTBRUN.EXE (see the EXPORTS list in RMTB16.DEF)
   ========================================================================== */

/* Switch the gradient title bars ON. Returns 1 if OK, 0 on failure.
   DUMB: "open for business." */
int FAR PASCAL _export RMTB_Install(void)
{
    if (g_hHook) return 1;
    RMTB_ReadIni();
    g_hHook = SetWindowsHookEx(WH_CBT, (HOOKPROC)RMTB_CbtHook, g_hInst, (HTASK)0);
    if (!g_hHook) return 0;
    EnumWindows((WNDENUMPROC)RMTB_EnumProc, 0L);
    RMTB_RedrawAll();
    RMTB_SysColoursApply();                   /* 0.11: match Windows' colours if wanted */
    RMTB_MenusSync();                         /* 0.12: modern menus if wanted */
    RMTB_ShimSetup();                         /* start the shimmer clock if wanted */
    return 1;
}

/* Re-read RMTHEME.INI and redraw everything with the new colours.
   DUMB: "the colours were changed in the INI file - pick them up now." */
void FAR PASCAL _export RMTB_Reload(void)
{
    BOOL wasOn = g_enabled;
    RMTB_BackdropFree();                      /* 0.18: rebuilt on demand (wallpaper or glass level may have changed) */
    RMTB_AnimFree();
    if (!g_speed) RMTB_Bench();               /* 0.20: measure this computer once, here in RMTBRUN, not inside some program's menu */
    RMTB_ReadIni();
    /* 0.20g: the title bars have just been switched back on.
       GENERAL: while they are off, the hook ignores new windows, so a program opened in that time kept its plain
       title bar until it was clicked. Walk round all the windows once and take over the ones that were missed.
       DUMB: "the doorman was on his break when Notepad walked in; now he goes round and signs everybody in." */
    if (g_enabled && !wasOn) EnumWindows((WNDENUMPROC)RMTB_EnumProc, 0L);
    RMTB_SysColoursApply();                   /* 0.11 */
    RMTB_MenusSync();                         /* 0.12 */
    RMTB_RedrawAll();
    RMTB_ShimSetup();                         /* 0.10 */
}

/* Switch OFF and hand every window back to its own procedure.
   Returns how many windows could NOT be handed back (because some other
   program put its own procedure on top of ours). If that number is above 0
   the DLL MUST stay loaded or those windows would crash - RMTBRUN checks.
   DUMB: "go home, but tell everyone's first doorman he's in charge again.
   If a third doorman has stepped in front of ours we cannot leave yet." */
int FAR PASCAL _export RMTB_Uninstall(void)
{
    int i, left = 0;
    FARPROC mine = (FARPROC)RMTB_SubProc;

    g_enabled = FALSE;                        /* stop painting immediately */
    if (g_shimTimer) { KillTimer(NULL, g_shimTimer); g_shimTimer = 0; }   /* stop the shimmer clocks */
    if (g_barRunning) RMTB_BarStep(FALSE, 1000, g_barLastPhase);
    RMTB_MMStop();
    g_shimRunning = FALSE; g_barRunning = FALSE;
    { int sk; for (sk = 0; sk < 3; sk++) if (g_streak[sk]) { DeleteObject(g_streak[sk]); g_streak[sk] = 0; } }
    if (g_barWork) { DeleteObject(g_barWork); g_barWork = 0; }
    for (i = 0; i < RMTB_MAX_WINDOWS; i++) RMTB_GlassFree(&g_tab[i]);          /* 0.13: free the glass pictures */
    RMTB_BackdropFree();
    RMTB_AnimFree();
    RMTB_MenusRestore();                      /* 0.12: put every menu entry back */
    RMTB_SysColoursRestore();                 /* 0.11: give Windows its own colours back */
    if (g_hHook) { UnhookWindowsHookEx(g_hHook); g_hHook = 0; }

    for (i = 0; i < RMTB_MAX_WINDOWS; i++) {
        HWND h = g_tab[i].hwnd;
        if (!h) continue;
        if (!IsWindow(h)) { g_tab[i].hwnd = 0; continue; }
        if ((FARPROC)GetWindowLong(h, GWL_WNDPROC) == mine) {
            SetWindowLong(h, GWL_WNDPROC, (LONG)g_tab[i].orig);
            g_tab[i].hwnd = 0;
            SendMessage(h, WM_NCPAINT, 1, 0L);   /* back to the flat bar */
        } else {
            left++;                           /* someone sits on top of us */
        }
    }
    if (g_depth > 0) left++;                  /* 0.2: code of ours is still running */
    return left;
}

/* ==========================================================================
   DLL start-up / shut-down (standard Windows 3.x boilerplate)
   ========================================================================== */

int FAR PASCAL WEP(int bSystemExit)
{
    bSystemExit = bSystemExit;
    return 1;
}

int FAR PASCAL LibMain(HINSTANCE hInst, WORD wDataSeg, WORD cbHeapSize, LPSTR lpCmd)
{
    int n, i;
    wDataSeg = wDataSeg; lpCmd = lpCmd;
    if (cbHeapSize != 0) UnlockData(0);
    g_hInst = hInst;

    /* Build the path to RMTHEME.INI: same folder as this DLL.
       DUMB: "find our own folder and add the INI file name on the end." */
    n = GetModuleFileName(hInst, g_iniPath, sizeof(g_iniPath) - 16);
    if (n > 0) {
        for (i = n - 1; i >= 0; i--)
            if (g_iniPath[i] == '\\' || g_iniPath[i] == ':') break;
        g_iniPath[i + 1] = 0;
    } else {
        g_iniPath[0] = 0;
    }
    lstrcpy(g_logPath, g_iniPath);
    lstrcat(g_logPath, "RMTITLE.LOG");
    lstrcpy(g_perfPath, g_logPath);                         /* 0.16: RMTBPERF.LOG lives next to it */
    g_perfPath[lstrlen(g_perfPath) - 11] = 0;
    lstrcat(g_perfPath, "RMTBPERF.LOG");
    lstrcat(g_iniPath, "RMTHEME.INI");
    RMTB_ReadIni();
    g_enabled = FALSE;                        /* off until RMTB_Install      */
    return 1;
}
