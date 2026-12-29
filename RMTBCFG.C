/* ==========================================================================
   RMTBCFG.C  -  RMTITLE 0.20k  -  settings program (tabs: Look / Text / Window / Menus)
   Ideas by Ron Sutton, created by Claude.  MIT licence, see LICENSE.
   16-bit Windows program (Visual C++ 1.52, small model, uses COMMDLG)

   GENERAL COMMENT
   The settings window for RMTITLE. 0.7 gives it a completely new look instead of
   the stock Windows 3.1 controls: a dark theme with rounded "cards", smooth
   (anti-aliased) text, rounded owner-drawn buttons, round tick boxes and radio
   buttons, colour chips, a font list that shows every font in its own typeface,
   and an accent colour that follows your chosen title bar colour. All of the
   drawing is done by this program (and by RMTB16.DLL, for the text and the
   sample title bars); the old square white-boxed Windows controls are gone.
   What you can set is unchanged from 0.6: style and presets, the colours of the
   active and inactive title bars, font / size / bold / italic / shadow / smooth
   text / text position, glossy buttons, rounded corners, drawing method. Every
   change is saved straight to RMTHEME.INI (same folder as this program) and, if
   RMTBRUN is running, applied to all windows at once.

   DUMB EXPLANATION
   Windows 3.1's standard buttons and tick boxes are plain grey with square corners
   and white label boxes. Here we paint every button, tick box and label ourselves
   so the window looks like a modern program. Underneath, a click still does the
   same job as before: it changes a setting, saves it and tells RMTITLE.
   ========================================================================== */

#include <windows.h>
#include <commdlg.h>
#include <direct.h>
#include "RMTB.H"

static char szCls[]    = "RMTBCfgClass";
static char szTitle[]  = "RMTITLE Settings";
static char szRunCls[] = "RMTBRunClass";   /* the running launcher's window class */

static HINSTANCE g_hInst;
static HINSTANCE g_hDll = 0;               /* RMTB16.DLL (used to draw + read INI) */
static char      g_ini[160];               /* full path of RMTHEME.INI */
static char      g_status[100] = "";       /* "Saved and applied." line */
static char      g_info[120]  = "";        /* "Display: 24-bit colour..." line */
static char      g_uiFont[32] = "Arial";   /* the typeface used for this window's own text */

/* Entry points we call in RMTB16.DLL. */
typedef void (FAR PASCAL *PFN_DRAWBAR)(HDC, int, int, int, int, const RMTB_LOOK FAR *, LPCSTR);
typedef int  (FAR PASCAL *PFN_LOADLOOKS)(LPCSTR, RMTB_LOOK FAR *, int FAR *);
typedef void (FAR PASCAL *PFN_BUTTON)(HDC, int, int, int, int, int);
typedef void (FAR PASCAL *PFN_BUTTON2)(HDC, int, int, int, int, int, int);
typedef void (FAR PASCAL *PFN_BUTTON3)(HDC, int, int, int, int, int, int, COLORREF);
static PFN_BUTTON3 g_pButton3 = 0;
typedef int (FAR PASCAL *PFN_GETSPEED)(long FAR *);
static PFN_GETSPEED g_pGetSpeed = 0;
typedef void (FAR PASCAL *PFN_TCFREE)(void);
typedef void (FAR PASCAL *PFN_MENUSAMPLE)(HDC, int, int, int, const RMTB_LOOK FAR *);
static PFN_MENUSAMPLE g_pMenuSample = 0;
/* ---- 0.12.1: one level of UNDO ----------------------------------------------------
   Before every change a copy of all the settings is kept; the Undo button puts the last
   copy back (and saves it), so any unwanted side effect is one click from being reversed.
   DUMB: "a photo of the settings before each click; Undo puts the photo back." */
static RMTB_LOOK g_tmp[2], g_undo[2];
static int g_tmpEnabled, g_tmpLoad, g_tmpValid = 0;
static int g_undoEnabled, g_undoLoad, g_haveUndo = 0, g_inUndo = 0;
static int g_page = 0;                      /* the tab showing: 0 Look, 1 Text, 2 Window, 3 Menus */
static int g_loadFonts = 1;                 /* LoadFonts in RMTHEME.INI */
typedef void (FAR PASCAL *PFN_INFO)(LPSTR, int);
typedef void (FAR PASCAL *PFN_ROUND)(HDC, int, int, int, int);
typedef int  (FAR PASCAL *PFN_TEXT)(HDC, int, int, LPCSTR, LPCSTR, int, int, int, COLORREF, int, int);
static PFN_DRAWBAR   g_pDraw = 0;
static PFN_LOADLOOKS g_pLoad = 0;
static PFN_BUTTON    g_pButton = 0;
static PFN_BUTTON2   g_pButton2 = 0;
static PFN_TCFREE    g_pTcFree = 0;
static PFN_INFO      g_pInfo = 0;
static PFN_ROUND     g_pRound = 0;
static PFN_TEXT      g_pText = 0;

/* The two looks: [0] = INACTIVE window, [1] = ACTIVE window. */
static RMTB_LOOK g_look[2];
static int       g_enabled = 1;
static COLORREF  g_custom[16];             /* the colour chooser's custom boxes */

/* ---- Control numbers --------------------------------------------------------
   101..104 = ACTIVE   Left, Mid, Right, Text      105..108 = INACTIVE (same order) */
#define IDC_FIRST_COLOUR 101
#define IDC_ENABLED      110
#define IDC_ALIGN_LEFT   111
#define IDC_ALIGN_CENTRE 112
#define IDC_BOLD         113
#define IDC_SHADOW       114
#define IDC_BUTTONS      115
#define IDC_ITALIC       116
#define IDC_SMOOTH       117
#define IDC_ROUND        118
#define IDC_SHIMMER_FIRST 210              /* 210..213 = shimmer: Off, Sometimes, On activate, Always */
#define IDC_FRAME_FIRST  200               /* 200..202 = frame style: Windows, Slim, Glass (0.9.1: was 190..192, which clashed with the Rose and Bronze presets) */
#define IDC_RADIUS_DOWN  163
#define IDC_RADIUS_UP    164
#define IDC_DEFAULTS     120
#define IDC_CLOSE        121
#define IDC_STYLE_GLOSSY 130
#define IDC_STYLE_LEGACY 131
#define IDC_PRESET_FIRST 180               /* 180..191 = the twelve colour presets */
#define NPRESETS 12
#define IDC_RENDER_FIRST 150               /* 150..153 = drawing method: auto, safe, rows, bitmap */
#define IDC_SIZE_DOWN    161
#define IDC_SYSMATCH     119
#define IDC_LOADFONTS    124
#define IDC_LOOK_WIN8    125
#define IDC_LOOK_GLOSSY  128
#define IDC_LOOK_WIN98   129
#define IDC_UNDO         126
#define IDC_GLASS        270
#define IDC_FULLDRAG     271
#define IDC_GLEVEL       280               /* glass blur level slider */
#define IDC_GPRESET_FIRST 281              /* 281..284 = Aero (Vista/7), Aero lite, Frosted, Mica */
#define IDC_GOP_DOWN     285
#define IDC_GOP_UP       286
#define IDC_GSHINE       287
#define IDC_HOVER_FIRST  290               /* 290..293 = hover: Off, Glow, Outline, Both */
#define IDC_HOVERMENU    294
#define IDC_HOVERBTN     295
#define IDC_PROFILES     300
#define IDC_AERO         296
#define IDC_GLOW         297
#define IDC_NOISE        298
#define IDC_LOOK_WIN10   132
#define IDC_LOOK_WIN11   133
#define IDC_PF_THEME     313
#define IDC_MANIM_FIRST  350               /* 350..353 = menu animation: Off, Slide, Fade, Both */
#define IDC_PERF_FIRST   360               /* 360..362 = Automatic, Full effects, Light */
#define IDC_GSRC_FIRST   340               /* 340 = glass sees live, 341 = desktop only */
#define IDC_PF_SAVE      310
#define IDC_PF_LOAD      311
#define IDC_PF_RESET     312
#define IDC_BSTYLE_FIRST 330               /* 330..334 = bar shimmer style: Sweep, Twin, Scanner, Rainbow, Glow */
#define IDC_BARSPEED_DOWN 167
#define IDC_BARSPEED_UP   168
#define IDC_BAR_FIRST    260               /* 260..263 = title bar shimmer: Off, Sometimes, On activate, Always */
#define IDC_MENU_FIRST   220               /* 220..222 = menu style: Off, Colours, Modern */
#define IDC_MCHIP_FIRST  230               /* 230..234 = menu colours: bar top, bar bottom, text, popup, highlight */
#define IDC_MPRESET_FIRST 240              /* 240..245 = menu colour presets */
#define IDC_MSMOOTH      250
#define IDC_MSIZE_DOWN   251
#define IDC_MSIZE_UP     252
#define IDC_FLAT_FRAME   203
#define IDC_LOOK_XP      122
#define IDC_LOOK_VISTA   123
#define IDC_SPEED_DOWN   165
#define IDC_SPEED_UP     166
#define IDC_SIZE_UP      162
#define IDC_FONT_UP      170
#define IDC_FONT_DOWN    171

/* ---- The look of this window ------------------------------------------------ */
#define CLIENT_W 640
#define CLIENT_H 560
/* The colours of the settings window: two sets, dark (the default) and light (Profiles... > Light mode). */
static COLORREF g_pal[9];
static int g_light = 0;
#define C_BG      g_pal[0]                 /* window background            */
#define C_CARD    g_pal[1]                 /* a "card" (panel)             */
#define C_CARD2   g_pal[2]                 /* tick box / list background   */
#define C_LINE    g_pal[3]                 /* thin outlines                */
#define C_TEXT    g_pal[4]                 /* normal text                  */
#define C_DIM     g_pal[5]                 /* quiet text                   */
#define C_BTNTOP  g_pal[6]                 /* push button: top colour      */
#define C_BTNBOT  g_pal[7]                 /* push button: bottom colour   */
#define C_BTNLINE g_pal[8]                 /* push button: outline         */
static void SetPalette(int light)
{
    static const COLORREF dark[9]  = { RGB(20, 24, 34), RGB(32, 38, 52), RGB(24, 28, 40), RGB(62, 72, 98), RGB(232, 237, 246), RGB(138, 150, 176), RGB(66, 78, 106), RGB(46, 56, 80), RGB(92, 106, 142) };
    static const COLORREF paler[9] = { RGB(236, 240, 247), RGB(255, 255, 255), RGB(232, 237, 246), RGB(190, 198, 214), RGB(24, 30, 44), RGB(96, 108, 132), RGB(250, 252, 255), RGB(222, 230, 244), RGB(160, 172, 198) };
    int i;
    for (i = 0; i < 9; i++) g_pal[i] = light ? paler[i] : dark[i];
}

/* Where the two sample title bars are drawn. The height (18) is the real height
   of a title bar so the text looks the way it will. */
#define PV_X 24
#define PV_W 300
#define PV_H 18
#define PV_Y_ACTIVE   126
#define PV_Y_INACTIVE 166
#define BTN_W 18

/* The font list on the "Title text" card. */
#define FL_X 24
#define FL_Y 238
#define FL_W 300
#define FL_ROWS 5
#define FL_ROW_H 24

long FAR PASCAL _export CfgWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* ---- The colour presets (glossy style) ----------------------------------------
   Each is a left colour, a "glow" colour for the middle and a right colour for the
   active title bar, plus the colour of its title text (dark on the bright yellow).
   The first four match the original mockup; the other eight are new in 0.7.1.
   Inactive windows always get the same quiet grey.
   DUMB: "ready-made colour schemes you can click." */
typedef struct { const char *name; COLORREF l, m, r, t; } PRESET;
static PRESET g_presets[NPRESETS] = {
    { "Ocean Blue", RGB( 16,  64, 152), RGB( 64, 176, 248), RGB( 12,  52, 132), RGB(255, 255, 255) },
    { "Graphite",   RGB( 34,  42,  52), RGB(112, 128, 144), RGB( 28,  34,  42), RGB(255, 255, 255) },
    { "Purple",     RGB( 72,  36, 150), RGB(150, 104, 232), RGB( 66,  40, 136), RGB(255, 255, 255) },
    { "Teal",       RGB(  8, 104, 100), RGB( 40, 190, 172), RGB(  8,  84,  84), RGB(255, 255, 255) },
    { "Sky",        RGB(  0, 104, 160), RGB( 96, 214, 252), RGB(  0,  88, 140), RGB(255, 255, 255) },
    { "Midnight",   RGB( 10,  14,  44), RGB( 52,  76, 160), RGB(  8,  10,  34), RGB(255, 255, 255) },
    { "Ruby",       RGB(124,  14,  28), RGB(240,  74,  86), RGB(104,  10,  22), RGB(255, 255, 255) },
    { "Tangerine",  RGB(168,  58,   0), RGB(255, 152,  40), RGB(148,  48,   0), RGB(255, 255, 255) },
    { "Sunshine",   RGB(176, 128,   0), RGB(255, 220,  70), RGB(160, 112,   0), RGB( 48,  30,   0) },
    { "Emerald",    RGB( 14,  98,  46), RGB( 64, 212, 114), RGB( 10,  82,  38), RGB(255, 255, 255) },
    { "Rose",       RGB(148,  26,  90), RGB(255, 112, 182), RGB(128,  22,  78), RGB(255, 255, 255) },
    { "Bronze",     RGB(100,  50,  20), RGB(214, 142,  88), RGB( 88,  42,  16), RGB(255, 255, 255) }
};

/* ---- The controls: one table describes every button ------------------------------
   kind: 0 = push button, 1 = tick box, 2 = radio button.   onCard: 1 = sits on a
   card (card-coloured background), 0 = sits on the window background. */
typedef struct { int id, kind, x, y, w, h; const char *text; int onCard; int page; } CTLDEF;   /* page: -1 all, -2 Look/Text/Window, 0..3 one tab */
static CTLDEF g_ctls[] = {
    { 101, 0, 340, 124, 62, 22, "Left", 1, -2 },
    { 105, 0, 340, 164, 62, 22, "Left", 1, -2 },
    { 102, 0, 410, 124, 62, 22, "Mid", 1, -2 },
    { 106, 0, 410, 164, 62, 22, "Mid", 1, -2 },
    { 103, 0, 480, 124, 62, 22, "Right", 1, -2 },
    { 107, 0, 480, 164, 62, 22, "Right", 1, -2 },
    { 104, 0, 550, 124, 62, 22, "Text", 1, -2 },
    { 108, 0, 550, 164, 62, 22, "Text", 1, -2 },
    { 130, 2, 96, 236, 120, 22, "Glossy", 1, 0 },
    { 131, 2, 224, 236, 200, 22, "Legacy (0.3)", 1, 0 },
    { 180, 0, 24, 264, 92, 26, "Ocean Blue", 1, 0 },
    { 181, 0, 124, 264, 92, 26, "Graphite", 1, 0 },
    { 182, 0, 224, 264, 92, 26, "Purple", 1, 0 },
    { 183, 0, 324, 264, 92, 26, "Teal", 1, 0 },
    { 184, 0, 424, 264, 92, 26, "Sky", 1, 0 },
    { 185, 0, 524, 264, 92, 26, "Midnight", 1, 0 },
    { 186, 0, 24, 296, 92, 26, "Ruby", 1, 0 },
    { 187, 0, 124, 296, 92, 26, "Tangerine", 1, 0 },
    { 188, 0, 224, 296, 92, 26, "Sunshine", 1, 0 },
    { 189, 0, 324, 296, 92, 26, "Emerald", 1, 0 },
    { 190, 0, 424, 296, 92, 26, "Rose", 1, 0 },
    { 191, 0, 524, 296, 92, 26, "Bronze", 1, 0 },
    { 120, 0, 320, 366, 140, 30, "Windows 2000", 1, 0 },
    { 122, 0, 468, 366, 140, 30, "Windows XP", 1, 0 },
    { 123, 0, 24, 404, 140, 30, "Windows Vista", 1, 0 },
    { 125, 0, 172, 404, 140, 30, "Windows 8", 1, 0 },
    { 132, 0, 320, 404, 140, 30, "Windows 10 Acrylic", 1, 0 },
    { 133, 0, 468, 404, 140, 30, "Windows 11 Mica", 1, 0 },
    { 128, 0, 24, 366, 140, 30, "Glossy look", 1, 0 },
    { 129, 0, 172, 366, 140, 30, "Windows 98", 1, 0 },
    { 360, 2, 80, 482, 130, 22, "Automatic", 1, 0 },
    { 361, 2, 220, 482, 190, 22, "Full effects always", 1, 0 },
    { 362, 2, 420, 482, 190, 22, "Light (no glass)", 1, 0 },
    { 350, 2, 120, 482, 70, 22, "Off", 1, 3 },
    { 351, 2, 196, 482, 130, 22, "Slide down", 1, 3 },
    { 352, 2, 332, 482, 110, 22, "Fade in", 1, 3 },
    { 353, 2, 448, 482, 160, 22, "Slide and fade", 1, 3 },
    { 170, 0, 332, 238, 28, 26, "", 1, 1 },
    { 171, 0, 332, 332, 28, 26, "", 1, 1 },
    { 161, 0, 432, 238, 26, 24, "-", 1, 1 },
    { 162, 0, 462, 238, 26, 24, "+", 1, 1 },
    { 113, 1, 384, 270, 112, 22, "Bold", 1, 1 },
    { 116, 1, 504, 270, 112, 22, "Italic", 1, 1 },
    { 114, 1, 384, 296, 112, 22, "Shadow", 1, 1 },
    { 117, 1, 504, 296, 112, 22, "Smooth text", 1, 1 },
    { 111, 2, 384, 324, 112, 22, "Text left", 1, 1 },
    { 112, 2, 504, 324, 112, 22, "Centred", 1, 1 },
    { 124, 1, 24, 404, 580, 22, "Load the bundled fonts (RM Clear, RM Round, RM Wide, RM Serif)", 1, 1 },
    { 110, 1, 24, 236, 124, 22, "Title bars on", 1, 2 },
    { 115, 1, 156, 236, 140, 22, "Glossy buttons", 1, 2 },
    { 118, 1, 304, 236, 148, 22, "Rounded corners", 1, 2 },
    { 163, 0, 460, 236, 26, 22, "-", 1, 2 },
    { 164, 0, 490, 236, 26, 22, "+", 1, 2 },
    { 200, 2, 96, 262, 96, 22, "Windows", 1, 2 },
    { 201, 2, 200, 262, 76, 22, "Slim", 1, 2 },
    { 202, 2, 284, 262, 80, 22, "Glass", 1, 2 },
    { 203, 2, 372, 262, 80, 22, "Flat", 1, 2 },
    { 119, 1, 24, 288, 230, 22, "Match Windows colours", 1, 2 },
    { 270, 1, 262, 288, 246, 22, "Glass behind the title bar", 1, 2 },
    { 271, 1, 472, 262, 148, 22, "Full window drag", 1, 2 },
    { 150, 2, 96, 314, 70, 22, "Auto", 1, 2 },
    { 151, 2, 174, 314, 70, 22, "Safe", 1, 2 },
    { 152, 2, 252, 314, 74, 22, "Rows", 1, 2 },
    { 153, 2, 334, 314, 90, 22, "Bitmap", 1, 2 },
    { 210, 2, 96, 374, 64, 22, "Off", 1, 2 },
    { 211, 2, 168, 374, 108, 22, "Sometimes", 1, 2 },
    { 212, 2, 284, 374, 132, 22, "On activate", 1, 2 },
    { 213, 2, 424, 374, 96, 22, "Always", 1, 2 },
    { 165, 0, 96, 400, 26, 22, "-", 1, 2 },
    { 166, 0, 126, 400, 26, 22, "+", 1, 2 },
    { 260, 2, 96, 426, 64, 22, "Off", 1, 2 },
    { 261, 2, 168, 426, 108, 22, "Sometimes", 1, 2 },
    { 262, 2, 284, 426, 132, 22, "On activate", 1, 2 },
    { 263, 2, 424, 426, 96, 22, "Always", 1, 2 },
    { 167, 0, 96, 452, 26, 22, "-", 1, 2 },
    { 168, 0, 126, 452, 26, 22, "+", 1, 2 },
    { 220, 2, 96, 308, 64, 22, "Off", 1, 3 },
    { 221, 2, 168, 308, 96, 22, "Colours", 1, 3 },
    { 222, 2, 272, 308, 100, 22, "Modern", 1, 3 },
    { 230, 0, 24, 336, 110, 22, "Bar top", 1, 3 },
    { 231, 0, 142, 336, 120, 22, "Bar bottom", 1, 3 },
    { 232, 0, 270, 336, 80, 22, "Text", 1, 3 },
    { 233, 0, 358, 336, 90, 22, "Popup", 1, 3 },
    { 234, 0, 456, 336, 110, 22, "Highlight", 1, 3 },
    { 240, 0, 24, 368, 92, 26, "Graphite", 1, 3 },
    { 241, 0, 124, 368, 92, 26, "Ocean", 1, 3 },
    { 242, 0, 224, 368, 92, 26, "Silver", 1, 3 },
    { 243, 0, 324, 368, 92, 26, "Midnight", 1, 3 },
    { 244, 0, 424, 368, 92, 26, "Title bar", 1, 3 },
    { 245, 0, 524, 368, 92, 26, "Windows", 1, 3 },
    { 250, 1, 24, 404, 190, 22, "Smooth menu text", 1, 3 },
    { 251, 0, 270, 404, 26, 22, "-", 1, 3 },
    { 252, 0, 300, 404, 26, 22, "+", 1, 3 },
    { 300, 0, 516, 48, 112, 28, "Profiles...", 0, -1 },
    { 281, 0, 96, 106, 132, 26, "Aero (Vista/7)", 1, 4 },
    { 282, 0, 234, 106, 104, 26, "Aero lite", 1, 4 },
    { 283, 0, 344, 106, 96, 26, "Frosted", 1, 4 },
    { 284, 0, 446, 106, 84, 26, "Mica", 1, 4 },
    { 288, 0, 536, 106, 84, 26, "Crystal", 1, 4 },
    { 296, 1, 24, 214, 232, 22, "Aero frame outline", 1, 4 },
    { 297, 1, 262, 214, 124, 22, "Text glow", 1, 4 },
    { 298, 1, 392, 214, 200, 22, "Acrylic grain", 1, 4 },
    { 340, 2, 110, 244, 200, 22, "Live (behind windows)", 1, 4 },
    { 341, 2, 316, 244, 210, 22, "Desktop only (steady)", 1, 4 },
    { 280, 4, 96, 144, 300, 26, "Blur", 1, 4 },
    { 285, 0, 96, 182, 26, 24, "-", 1, 4 },
    { 286, 0, 176, 182, 26, 24, "+", 1, 4 },
    { 287, 1, 240, 182, 280, 24, "Aero reflections (diagonal shine)", 1, 4 },
    { 290, 2, 96, 330, 64, 22, "Off", 1, 4 },
    { 291, 2, 166, 330, 76, 22, "Glow", 1, 4 },
    { 292, 2, 248, 330, 96, 22, "Outline", 1, 4 },
    { 293, 2, 350, 330, 76, 22, "Both", 1, 4 },
    { 294, 1, 24, 362, 190, 22, "Menu bar items", 1, 4 },
    { 295, 1, 224, 362, 300, 22, "Title bar buttons and system box", 1, 4 },
    { 330, 2, 96, 434, 84, 22, "Sweep", 1, 4 },
    { 331, 2, 186, 434, 72, 22, "Twin", 1, 4 },
    { 332, 2, 264, 434, 94, 22, "Scanner", 1, 4 },
    { 333, 2, 364, 434, 98, 22, "Rainbow", 1, 4 },
    { 334, 2, 468, 434, 72, 22, "Glow", 1, 4 },
    { 126, 0, 402, 512, 96, 28, "Undo", 0, -1 },
    { 121, 0, 506, 512, 122, 28, "Close", 0, -1 }
};
#define NCTLS (sizeof(g_ctls) / sizeof(g_ctls[0]))

/* ---- The font list ----------------------------------------------------------------
   GENERAL COMMENT
   Every TrueType font installed in Windows is asked for with EnumFonts and
   listed. Entry 0 is always "System (old look)" - the original Windows font,
   i.e. the previous text look. A font named in RMTHEME.INI but not installed is
   added at the end so it is not lost.
   DUMB EXPLANATION
   "Ask Windows which fonts it has, and write them in a list."  */
#define MAXFONTS 80
static char g_fontList[MAXFONTS][32];
static int  g_nFonts = 0;
static int  g_fontTop = 0;                 /* first font showing in the list */
static int  g_fontSel = 0;                 /* index of the font in use */

#ifndef TRUETYPE_FONTTYPE
#define TRUETYPE_FONTTYPE 4
#endif
#ifndef SYMBOL_CHARSET
#define SYMBOL_CHARSET 2
#endif

/* Windows calls this once per font. Keep TrueType text fonts, once each. (Listed in RMTBCFG.DEF.) */
int FAR PASCAL _export FontEnumProc(LOGFONT FAR *lf, TEXTMETRIC FAR *tm, int type, LPARAM lp)
{
    int i;
    if (!(type & TRUETYPE_FONTTYPE)) return 1;
    if (lf->lfCharSet == SYMBOL_CHARSET) return 1;
    if (lf->lfFaceName[0] == '@') return 1;
    if (g_nFonts >= MAXFONTS) return 0;
    for (i = 1; i < g_nFonts; i++)
        if (lstrcmpi(g_fontList[i], lf->lfFaceName) == 0) return 1;
    lstrcpy(g_fontList[g_nFonts], lf->lfFaceName);
    g_nFonts++;
    return 1;
}

/* 0.20a: 1 = a bundled RM font was listed by Windows but could not really be used. */
static int g_badRM = 0;

/* 0.20a: can Windows really draw with this font?
   GENERAL COMMENT
   Windows can list a font by name and still fail to open its file. It then quietly uses an old bitmap font. So we
   select the font at a large size and ask Windows what it really chose: it must be TrueType and have the same name.
   DUMB EXPLANATION
   A name on the guest list does not prove the guest turned up. This looks in the room. */
static int FontWorks(HDC dc, const char *name)
{
    HFONT f, old;
    TEXTMETRIC tm;
    char face[40];
    int ok = 0;

    f = CreateFont(-42, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                   DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, name);
    if (!f) return 0;
    old = SelectObject(dc, f);
    face[0] = 0;
    if (GetTextMetrics(dc, &tm) && (tm.tmPitchAndFamily & TMPF_TRUETYPE)
        && GetTextFace(dc, sizeof(face), face) && lstrcmpi(face, name) == 0) ok = 1;
    SelectObject(dc, old);
    DeleteObject(f);
    return ok;
}

/* Build g_fontList: "System (old look)" first, then the installed fonts A-Z. */
static void CollectFonts(HWND hwnd)
{
    HDC dc;
    FARPROC lpProc;
    int i, j;
    char tmp[32];

    lstrcpy(g_fontList[0], "System (old look)");
    g_nFonts = 1;
    dc = GetDC(hwnd);
    if (dc) {
        lpProc = MakeProcInstance((FARPROC)FontEnumProc, g_hInst);
        if (lpProc) {
            EnumFonts(dc, NULL, (FARPROC)lpProc, 0L);
            FreeProcInstance(lpProc);
        }
        /* 0.20a: leave out any bundled font ("RM ...") that Windows cannot really use */
        g_badRM = 0;
        for (i = 1; i < g_nFonts; ) {
            if (g_fontList[i][0] == 'R' && g_fontList[i][1] == 'M' && g_fontList[i][2] == ' '
                && !FontWorks(dc, g_fontList[i])) {
                g_badRM = 1;
                for (j = i; j < g_nFonts - 1; j++) lstrcpy(g_fontList[j], g_fontList[j + 1]);
                g_nFonts--;
            } else i++;
        }
        ReleaseDC(hwnd, dc);
    }
    if (g_nFonts == 1) {                               /* Windows reported nothing: the usual three */
        lstrcpy(g_fontList[1], "Arial");
        lstrcpy(g_fontList[2], "Times New Roman");
        lstrcpy(g_fontList[3], "Courier New");
        g_nFonts = 4;
    }
    for (i = 2; i < g_nFonts; i++) {                   /* alphabetical sort of entries 1.. */
        lstrcpy(tmp, g_fontList[i]);
        j = i - 1;
        while (j >= 1 && lstrcmpi(g_fontList[j], tmp) > 0) {
            lstrcpy(g_fontList[j + 1], g_fontList[j]);
            j--;
        }
        lstrcpy(g_fontList[j + 1], tmp);
    }
    /* the typeface for this window's own text: the first of these that is installed */
    lstrcpy(g_uiFont, "Arial");
    {
        static char *prefer[3] = { "Segoe UI", "Tahoma", "Trebuchet MS" };
        for (j = 0; j < 3; j++)
            for (i = 1; i < g_nFonts; i++)
                if (lstrcmpi(g_fontList[i], prefer[j]) == 0) { lstrcpy(g_uiFont, prefer[j]); j = 3; break; }
    }
}

/* Work out which list entry matches the font in the settings (adding a font that
   is named in the INI but not installed), and scroll the list so it is visible. */
static void SyncFontSel(void)
{
    int i, sel = 0;
    if (g_look[1].font[0]) {
        sel = -1;
        for (i = 1; i < g_nFonts; i++)
            if (lstrcmpi(g_look[1].font, g_fontList[i]) == 0) { sel = i; break; }
        if (sel < 0 && g_nFonts < MAXFONTS) {
            lstrcpy(g_fontList[g_nFonts], g_look[1].font);
            sel = g_nFonts;
            g_nFonts++;
        }
        if (sel < 0) sel = 0;
    }
    g_fontSel = sel;
    if (sel < g_fontTop) g_fontTop = sel;
    if (sel >= g_fontTop + FL_ROWS) g_fontTop = sel - FL_ROWS + 1;
    if (g_fontTop > g_nFonts - FL_ROWS) g_fontTop = g_nFonts - FL_ROWS;
    if (g_fontTop < 0) g_fontTop = 0;
}

/* ---- Small helpers (no C library) ------------------------------------------------- */

static int PutByte(char *buf, int pos, int v)         /* append a number 0..255 as text */
{
    if (v >= 100) { buf[pos++] = (char)('0' + v / 100); v %= 100; buf[pos++] = (char)('0' + v / 10); buf[pos++] = (char)('0' + v % 10); }
    else if (v >= 10) { buf[pos++] = (char)('0' + v / 10); buf[pos++] = (char)('0' + v % 10); }
    else buf[pos++] = (char)('0' + v);
    return pos;
}

static void FormatRGB(char *buf, COLORREF c)          /* "R,G,B" text for the INI file */
{
    int p = 0;
    p = PutByte(buf, p, GetRValue(c)); buf[p++] = ',';
    p = PutByte(buf, p, GetGValue(c)); buf[p++] = ',';
    p = PutByte(buf, p, GetBValue(c)); buf[p] = 0;
}

static COLORREF Average(COLORREF a, COLORREF b)
{
    return RGB((GetRValue(a) + GetRValue(b)) / 2, (GetGValue(a) + GetGValue(b)) / 2,
               (GetBValue(a) + GetBValue(b)) / 2);
}

static int Lerp(int a, int b, long t256)              /* a, then b as t256 goes 0..256 */
{
    return a + (int)(((long)(b - a) * t256) / 256L);
}

static COLORREF LerpCol(COLORREF a, COLORREF b, long t256)
{
    return RGB(Lerp(GetRValue(a), GetRValue(b), t256), Lerp(GetGValue(a), GetGValue(b), t256),
               Lerp(GetBValue(a), GetBValue(b), t256));
}

/* The accent colour of this window: the glow colour of the active title bar (or a
   plain blue if that colour is too dark to see). */
static COLORREF Accent(void)
{
    COLORREF c = g_look[1].mid;
    long luma = GetRValue(c) * 3L + GetGValue(c) * 6L + GetBValue(c);
    if (luma < 1100L) return RGB(60, 140, 240);
    return c;
}

/* 0.20g: the colour of words written ON the accent colour: white normally, nearly black when the accent is pale
   (Windows 8, 10 and 11 looks), where white words could not be read. DUMB: "dark pen on light paper." */
static COLORREF OnAccent(void)
{
    COLORREF c = Accent();
    long luma = GetRValue(c) * 3L + GetGValue(c) * 6L + GetBValue(c);
    return (luma > 1750L) ? RGB(24, 30, 44) : RGB(255, 255, 255);
}

static void SaveColour(const char *key, COLORREF c)
{
    char buf[32];
    FormatRGB(buf, c);
    WritePrivateProfileString("TitleBar", key, buf, g_ini);
}

static void SaveInt(const char *key, long v)          /* write a whole number (any size up to 9 digits) */
{
    char buf[14], tmp[12];
    int n = 0, p = 0;
    if (v < 0L) v = 0L;
    if (v == 0L) tmp[n++] = '0';
    while (v > 0L && n < 11) { tmp[n++] = (char)('0' + (int)(v % 10L)); v /= 10L; }
    while (n > 0) buf[p++] = tmp[--n];
    buf[p] = 0;
    WritePrivateProfileString("TitleBar", key, buf, g_ini);
}

/* Re-read RMTHEME.INI through the DLL so what we show is what the DLL will use. */
static void Reload(void)
{
    if (g_pLoad) g_pLoad(g_ini, g_look, &g_enabled);
}

/* ---- Settings: reading the current state of every control -------------------------- */

/* Is this tick box / radio button switched on?
   DUMB: "look up whether this switch is on." */
static int IsOn(int id)
{
    switch (id) {
    case IDC_ENABLED:      return g_enabled;
    case IDC_BOLD:         return g_look[1].bold;
    case IDC_SHADOW:       return g_look[1].shadow;
    case IDC_BUTTONS:      return g_look[1].buttons;
    case IDC_ITALIC:       return g_look[1].italic;
    case IDC_SMOOTH:       return g_look[1].smooth >= 2;
    case IDC_ROUND:        return g_look[1].rounded > 0;
    case IDC_SYSMATCH:     return g_look[1].sysmatch;
    case IDC_LOADFONTS:    return g_loadFonts;
    case IDC_GLASS:        return g_look[1].glass;
    case IDC_FULLDRAG:     return g_look[1].fulldrag;
    case IDC_GSHINE:       return g_look[1].glassshine;
    case IDC_AERO:         return g_look[1].aero;
    case IDC_NOISE:        return g_look[1].noise;
    case IDC_GLOW:         return g_look[1].glow;
    case IDC_HOVERMENU:    return g_look[1].hovermenu;
    case IDC_HOVERBTN:     return g_look[1].hoverbtn;
    case IDC_MSMOOTH:      return g_look[1].menusmooth;
    case IDC_STYLE_GLOSSY: return g_look[1].style == RMTB_STYLE_GLOSSY;
    case IDC_STYLE_LEGACY: return g_look[1].style != RMTB_STYLE_GLOSSY;
    case IDC_ALIGN_LEFT:   return g_look[1].align == 0;
    case IDC_ALIGN_CENTRE: return g_look[1].align != 0;
    }
    if (id >= IDC_RENDER_FIRST && id <= IDC_RENDER_FIRST + 3) return g_look[1].render == id - IDC_RENDER_FIRST;
    if (id >= IDC_FRAME_FIRST && id <= IDC_FRAME_FIRST + 3) return g_look[1].slim == id - IDC_FRAME_FIRST;
    if (id >= IDC_BAR_FIRST && id <= IDC_BAR_FIRST + 3) return g_look[1].barshim == id - IDC_BAR_FIRST;
    if (id >= IDC_HOVER_FIRST && id <= IDC_HOVER_FIRST + 3) return g_look[1].hover == id - IDC_HOVER_FIRST;
    if (id >= IDC_GSRC_FIRST && id <= IDC_GSRC_FIRST + 1) return g_look[1].glasssrc == id - IDC_GSRC_FIRST;
    if (id >= IDC_MANIM_FIRST && id <= IDC_MANIM_FIRST + 3) return g_look[1].menuanim == id - IDC_MANIM_FIRST;
    if (id >= IDC_PERF_FIRST && id <= IDC_PERF_FIRST + 2) return g_look[1].perfmode == id - IDC_PERF_FIRST;
    if (id >= IDC_BSTYLE_FIRST && id <= IDC_BSTYLE_FIRST + 4) return g_look[1].barstyle == id - IDC_BSTYLE_FIRST;
    if (id >= IDC_MENU_FIRST && id <= IDC_MENU_FIRST + 2) return g_look[1].menustyle == id - IDC_MENU_FIRST;
    if (id >= IDC_SHIMMER_FIRST && id <= IDC_SHIMMER_FIRST + 3) return g_look[1].shimmer == id - IDC_SHIMMER_FIRST;
    return 0;
}

/* Change a setting for BOTH looks (active and inactive share these). */
static void SetBoth(int which, int value)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (which == 0) g_look[i].style   = value;
        if (which == 1) g_look[i].align   = value;
        if (which == 2) g_look[i].bold    = value;
        if (which == 3) g_look[i].shadow  = value;
        if (which == 4) g_look[i].buttons = value;
        if (which == 5) g_look[i].render  = value;
        if (which == 6) g_look[i].tsize   = value;
        if (which == 7) g_look[i].italic  = value;
        if (which == 8) g_look[i].smooth  = value;
        if (which == 9) g_look[i].rounded = value;
        if (which == 10) g_look[i].slim   = value;
        if (which == 11) g_look[i].shimmer = value;
        if (which == 12) g_look[i].sysmatch = value;
        if (which == 13) g_look[i].btnstyle = value;
        if (which == 14) g_look[i].roundtop = value;
        if (which == 15) g_look[i].gloss = value;
        if (which == 16) g_look[i].sheen = value;
        if (which == 17) g_look[i].midpos = value;
        if (which == 18) g_look[i].shimtime = value;
        if (which == 19) g_look[i].barshim = value;
        if (which == 20) g_look[i].barshimtime = value;
        if (which == 21) g_look[i].menustyle = value;
        if (which == 22) g_look[i].glass = value;
        if (which == 23) g_look[i].glassop = value;
        if (which == 24) g_look[i].fulldrag = value;
        if (which == 25) g_look[i].glassblur = value;
        if (which == 26) g_look[i].glassshine = value;
        if (which == 27) g_look[i].barstyle = value;
        if (which == 28) g_look[i].hover = value;
        if (which == 29) g_look[i].hovermenu = value;
        if (which == 30) g_look[i].hoverbtn = value;
        if (which == 31) g_look[i].glasssrc = value;
        if (which == 32) g_look[i].glow = value;
        if (which == 33) g_look[i].aero = value;
        if (which == 34) g_look[i].menuanim = value;
        if (which == 35) g_look[i].noise = value;
        if (which == 36) g_look[i].perfmode = value;
    }
}

/* Which groups of settings a change touches (so only those are written to the INI file,
   which is much quicker than writing all of them every time):
   G_STYLE style and gloss tuning   G_COLOURS the eight colours
   G_TEXT  font, size, bold, ...     G_WINDOW  frame, corners, shimmer, buttons, ... */
#define G_STYLE   1
#define G_COLOURS 2
#define G_TEXT    4
#define G_WINDOW  8
#define G_MENU    16
#define G_ALL     31

/* Redraw the window and the controls that may have changed. DUMB: "repaint what could look different." */
static void Refresh(HWND hwnd, int groups)
{
    int i;
    HWND hc;
    InvalidateRect(hwnd, NULL, FALSE);
    for (i = 0; i < (int)NCTLS; i++) {
        if (g_ctls[i].kind == 0 && !(groups & (G_COLOURS | G_STYLE | G_MENU))) continue;   /* push buttons only change with colours */
        hc = GetDlgItem(hwnd, g_ctls[i].id);
        if (hc) InvalidateRect(hc, NULL, FALSE);
    }
}

/* Write the settings in the given groups to RMTHEME.INI, tell the running launcher to
   reload, and refresh the window.
   DUMB: "save only what changed, shout 'reload!' at RMTITLE, redraw." */
static void SaveAndApply(HWND hwnd, int groups)
{
    HWND run;

    if (g_tmpValid && !g_inUndo) {                      /* keep the settings from before this change for Undo */
        g_undo[0] = g_tmp[0]; g_undo[1] = g_tmp[1];
        g_undoEnabled = g_tmpEnabled; g_undoLoad = g_tmpLoad;
        g_haveUndo = 1; g_tmpValid = 0;
    }

    if (groups & G_STYLE) {
        WritePrivateProfileString("TitleBar", "Style", g_look[1].style == RMTB_STYLE_GLOSSY ? "Glossy" : "Legacy", g_ini);
        SaveInt("Gloss", g_look[1].gloss);  SaveInt("Sheen", g_look[1].sheen);  SaveInt("MidPos", g_look[1].midpos);
    }
    if (groups & G_COLOURS) {
        SaveColour("ActiveLeft",  g_look[1].left);   SaveColour("ActiveMid",  g_look[1].mid);
        SaveColour("ActiveRight", g_look[1].right);  SaveColour("ActiveText", g_look[1].text);
        SaveColour("InactiveLeft",  g_look[0].left); SaveColour("InactiveMid",  g_look[0].mid);
        SaveColour("InactiveRight", g_look[0].right);SaveColour("InactiveText", g_look[0].text);
        SaveColour("ActiveFrame", g_look[1].frame);  SaveColour("InactiveFrame", g_look[0].frame);
    }
    if (groups & G_MENU) {
        SaveInt("MenuStyle", g_look[1].menustyle);
        SaveColour("MenuBarTop", g_look[1].menubar0);   SaveColour("MenuBarBottom", g_look[1].menubar1);
        SaveColour("MenuText", g_look[1].menutext);     SaveColour("MenuPopup", g_look[1].menupopup);
        SaveColour("MenuHighlight", g_look[1].menuhi);
        SaveInt("MenuSize", g_look[1].menusize);        SaveInt("MenuSmooth", g_look[1].menusmooth);
        SaveInt("MenuAnim", g_look[1].menuanim);
    }
    if (groups & G_TEXT) {
        WritePrivateProfileString("TitleBar", "TextAlign", g_look[1].align ? "1" : "0", g_ini);
        WritePrivateProfileString("TitleBar", "TitleFont", g_look[1].font[0] ? g_look[1].font : "System", g_ini);
        SaveInt("TitleBold", g_look[1].bold);     SaveInt("TitleItalic", g_look[1].italic);
        SaveInt("TextSmooth", g_look[1].smooth);  SaveInt("TitleSize", g_look[1].tsize);
        SaveInt("TextShadow", g_look[1].shadow);
    }
    if (groups & G_WINDOW) {
        WritePrivateProfileString("TitleBar", "Enabled", g_enabled ? "1" : "0", g_ini);
        SaveInt("GlossyButtons", g_look[1].buttons);   SaveInt("ButtonStyle", g_look[1].btnstyle);
        SaveInt("GlossRender", g_look[1].render);
        SaveInt("RoundCorners", g_look[1].rounded);    SaveInt("RoundTopOnly", g_look[1].roundtop);
        SaveInt("FrameStyle", g_look[1].slim);         SaveInt("MatchSysColours", g_look[1].sysmatch);
        SaveInt("Shimmer", g_look[1].shimmer);         SaveInt("ShimmerTime", g_look[1].shimtime);
        SaveInt("BarShimmer", g_look[1].barshim);      SaveInt("BarShimmerTime", g_look[1].barshimtime);
        SaveInt("LoadFonts", g_loadFonts);
        SaveInt("GlassBar", g_look[1].glass);          SaveInt("GlassOpacity", g_look[1].glassop);
        SaveInt("FullDrag", g_look[1].fulldrag);
        SaveInt("GlassSource", g_look[1].glasssrc);    SaveInt("TextGlow", g_look[1].glow);    SaveInt("GlassNoise", g_look[1].noise);    SaveInt("Performance", g_look[1].perfmode);          SaveInt("AeroFrame", g_look[1].aero);
        SaveInt("GlassLevel", g_look[1].glassblur);    SaveInt("GlassShine", g_look[1].glassshine);
        SaveInt("BarShimmerStyle", g_look[1].barstyle);
        SaveInt("HoverStyle", g_look[1].hover);        SaveInt("HoverMenus", g_look[1].hovermenu);   SaveInt("HoverButtons", g_look[1].hoverbtn);
    }

    run = FindWindow(szRunCls, NULL);
    if (run) {
        PostMessage(run, WM_USER + 1, 0, 0L);       /* RMTBRUN: reload settings (windows update at once) */
        lstrcpy(g_status, "Saved and applied.");
    } else {
        lstrcpy(g_status, "Saved. RMTITLE is not running - start RMTBRUN to see it.");
    }
    Reload();                                       /* what we show = what the DLL will use */
    SyncFontSel();
    Refresh(hwnd, groups);
}

/* Show the colour chooser for one of the eight colours. */
static void PickColour(HWND hwnd, int idx)
{
    CHOOSECOLOR cc;
    COLORREF *p;
    char *q;
    int i, st = (idx < 4) ? 1 : 0, part = idx % 4;

    p = (part == 0) ? &g_look[st].left : (part == 1) ? &g_look[st].mid
      : (part == 2) ? &g_look[st].right : &g_look[st].text;
    q = (char *)&cc;
    for (i = 0; i < (int)sizeof(cc); i++) q[i] = 0;
    cc.lStructSize  = sizeof(cc);
    cc.hwndOwner    = hwnd;
    cc.rgbResult    = *p;
    cc.lpCustColors = g_custom;
    cc.Flags        = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColor(&cc)) {
        *p = cc.rgbResult;
        SaveAndApply(hwnd, G_COLOURS);
    }
}

static void ApplyPreset(HWND hwnd, int n)             /* one of the twelve colour schemes */
{
    g_look[1].style = g_look[0].style = RMTB_STYLE_GLOSSY;
    g_look[1].left = g_presets[n].l;  g_look[1].mid = g_presets[n].m;
    g_look[1].right = g_presets[n].r; g_look[1].text = g_presets[n].t;
    g_look[0].left = RGB(84, 90, 98); g_look[0].mid = RGB(150, 156, 164);
    g_look[0].right = RGB(90, 96, 104); g_look[0].text = RGB(236, 238, 240);
    SetBoth(15, 100); SetBoth(16, 1); SetBoth(17, 55);      /* standard gloss, highlight and glow position */
    g_look[1].frame = g_look[1].left;  g_look[0].frame = g_look[0].left;
    SaveAndApply(hwnd, G_STYLE | G_COLOURS);
}

static int HasFont(const char *name);                 /* (defined further down) */

/* The two "classic" looks: the original flat gradient bar, system font, square corners, Windows' own frame and
   buttons. Windows 2000: dark navy to pale blue. Windows 98: navy to a brighter sky blue, bold MS Sans Serif text.
   (Shimmer, menus and bundled fonts are left alone.) */
static void ApplyClassic(HWND hwnd, int is98)
{
    int i;
    for (i = 0; i < 2; i++) {
        g_look[i].style = RMTB_STYLE_LEGACY;
        g_look[i].font[0] = 0;  g_look[i].bold = 0;  g_look[i].shadow = 0;
        g_look[i].buttons = 0;  g_look[i].tsize = 72; g_look[i].align = 0;
        g_look[i].italic = 0;   g_look[i].smooth = 0;   g_look[i].rounded = 0;   g_look[i].slim = 0;   g_look[i].glass = 0;   g_look[i].aero = 0;   g_look[i].glow = 0;
        g_look[i].btnstyle = 0; g_look[i].roundtop = 0;
    }
    SetBoth(15, 100); SetBoth(16, 1); SetBoth(17, 55);
    if (is98) {
        g_look[1].left = RGB(0, 0, 128);     g_look[1].right = RGB(16, 132, 208);
        g_look[0].left = RGB(128, 128, 128); g_look[0].right = RGB(181, 181, 181);
        g_look[0].text = RGB(192, 192, 192);
        SetBoth(2, 1);                                                    /* Windows 98 captions are bold */
        SetBoth(34, 1);                                                   /* ... and its menus slide open */
    } else {
        g_look[1].left = RGB(10, 36, 106);   g_look[1].right = RGB(166, 202, 240);
        g_look[0].left = RGB(128, 128, 128); g_look[0].right = RGB(192, 192, 192);
        g_look[0].text = RGB(212, 208, 200);
    }
    g_look[1].text = RGB(255, 255, 255); g_look[1].mid = Average(g_look[1].left, g_look[1].right);
    g_look[0].mid = Average(g_look[0].left, g_look[0].right);
    g_look[1].frame = g_look[1].left;  g_look[0].frame = g_look[0].left;
    SaveAndApply(hwnd, G_ALL);
}

static void ApplyWin2000(HWND hwnd)                   /* back to the original look */
{
    ApplyClassic(hwnd, 0);
}

/* The two "modern" looks: Windows 10 ACRYLIC (a light tint over blurred wallpaper with a fine grain) and Windows 11 MICA
   (a very soft, nearly solid tint of the wallpaper, rounded corners). Both use the glass frame and bar with the glass
   looking at the desktop wallpaper only ("Desktop only"), flat caption buttons and dark text. */
static void ApplyModern(HWND hwnd, int mica)
{
    int i;
    for (i = 0; i < 2; i++) {
        g_look[i].style = RMTB_STYLE_GLOSSY;  g_look[i].italic = 0;  g_look[i].smooth = 3;  g_look[i].buttons = 1;  g_look[i].btnstyle = 3;
        g_look[i].slim = 2;  g_look[i].rounded = mica ? 8 : 0;  g_look[i].roundtop = 0;  g_look[i].align = 0;
        g_look[i].bold = 0;  g_look[i].shadow = 0;  g_look[i].tsize = 72;
        g_look[i].glass = 1;  g_look[i].aero = 0;  g_look[i].glow = 0;  g_look[i].glassshine = 0;  g_look[i].glasssrc = 1;  g_look[i].noise = mica ? 0 : 1;
        lstrcpy(g_look[i].font, HasFont("Segoe UI") ? "Segoe UI" : HasFont("RM Clear") ? "RM Clear" : "Arial");
        if (lstrcmp(g_look[i].font, "RM Clear") == 0) g_look[i].tsize = 80;      /* 0.20g: its letters are smaller than Arial's at the same size */
    }
    SetBoth(25, mica ? 8 : 6);                                        /* blur level */
    SetBoth(23, mica ? 86 : 62);                                      /* how much tint */
    SetBoth(15, 0); SetBoth(16, 0); SetBoth(17, 50);                  /* no gloss: flat tinted glass */
    if (mica) {
        g_look[1].left = g_look[1].mid = g_look[1].right = RGB(243, 243, 243);  g_look[1].text = RGB(28, 28, 28);
        g_look[0].left = g_look[0].mid = g_look[0].right = RGB(249, 249, 249);  g_look[0].text = RGB(110, 110, 110);
    } else {
        g_look[1].left = g_look[1].mid = g_look[1].right = RGB(238, 244, 252);  g_look[1].text = RGB(20, 24, 32);
        g_look[0].left = g_look[0].mid = g_look[0].right = RGB(246, 248, 252);  g_look[0].text = RGB(100, 108, 122);
    }
    g_look[1].frame = g_look[1].left;  g_look[0].frame = g_look[0].left;
    SaveAndApply(hwnd, G_ALL);
}

/* The "Glossy look": the glossy style with the first colour scheme, the standard gloss, silver chrome buttons,
   rounded corners and bold shadowed text - what the glossy colour presets above are made for. */
static void ApplyGlossyLook(HWND hwnd)
{
    int i;
    for (i = 0; i < 2; i++) {
        g_look[i].style = RMTB_STYLE_GLOSSY;  g_look[i].italic = 0;  g_look[i].smooth = 3;  g_look[i].buttons = 1;
        g_look[i].slim = 0;  g_look[i].rounded = 8;  g_look[i].align = 0;  g_look[i].btnstyle = 0;  g_look[i].roundtop = 0;
        g_look[i].glass = 0;  g_look[i].aero = 0;  g_look[i].glow = 0;
        g_look[i].bold = 1;  g_look[i].shadow = 1;  g_look[i].tsize = 72;
        lstrcpy(g_look[i].font, HasFont("Arial") ? "Arial" : HasFont("RM Clear") ? "RM Clear" : "");
    }
    g_look[1].left = g_presets[0].l;  g_look[1].mid = g_presets[0].m;  g_look[1].right = g_presets[0].r;  g_look[1].text = g_presets[0].t;
    g_look[0].left = RGB(84, 90, 98); g_look[0].mid = RGB(150, 156, 164); g_look[0].right = RGB(90, 96, 104); g_look[0].text = RGB(236, 238, 240);
    SetBoth(15, 100); SetBoth(16, 1); SetBoth(17, 55);
    g_look[1].frame = g_look[1].left;  g_look[0].frame = g_look[0].left;
    SaveAndApply(hwnd, G_ALL);
}

/* Is a font installed? (g_fontList[0] is "System (old look)", so start at 1.) */
static int HasFont(const char *name)
{
    int i;
    for (i = 1; i < g_nFonts; i++)
        if (lstrcmpi(g_fontList[i], name) == 0) return 1;
    return 0;
}

/* The "Windows XP" and "Windows Vista" looks: a whole bundle of settings - colours, font,
   corner shape, button style, glass frame - that gives a good impression of each system.
   Only an approximation of the real thing. The font is the one Windows itself used if it
   is installed (Trebuchet MS for XP, Segoe UI for Vista) and Arial or Tahoma otherwise.
   DUMB: "set everything at once so the windows resemble XP (or Vista)." */
static void ApplyLook(HWND hwnd, int which)
{
    int i;
    char font[32];

    for (i = 0; i < 2; i++) {
        g_look[i].style = RMTB_STYLE_GLOSSY;  g_look[i].italic = 0;  g_look[i].smooth = 3;
        g_look[i].buttons = 1;  g_look[i].slim = 2;  g_look[i].rounded = 8;  g_look[i].align = 0;
        g_look[i].glass = 0;                           /* (only the Vista look turns glass on) */
        g_look[i].aero = 0;  g_look[i].glow = 0;
        g_look[i].noise = 0;                           /* 0.20d: no grain left over from the Windows 10 look */
    }
    if (which == IDC_LOOK_XP) {
        /* Luna blue, white-edged blue buttons, only the top corners rounded, bold Trebuchet text with a shadow */
        g_look[1].left = RGB(0, 70, 208);     g_look[1].mid = RGB(66, 144, 255);   g_look[1].right = RGB(0, 58, 196);
        g_look[1].text = RGB(255, 255, 255);
        g_look[0].left = RGB(112, 140, 214);  g_look[0].mid = RGB(188, 206, 244);  g_look[0].right = RGB(106, 134, 210);
        g_look[0].text = RGB(232, 238, 252);
        lstrcpy(font, HasFont("Trebuchet MS") ? "Trebuchet MS" : "Arial");
        SetBoth(2, 1);  SetBoth(3, 1);  SetBoth(6, 76);  SetBoth(13, 1);  SetBoth(14, 1);
        SetBoth(15, 85); SetBoth(16, 0); SetBoth(17, 50);
        g_look[1].frame = g_look[1].left;  g_look[0].frame = g_look[0].left;
    } else if (which == IDC_LOOK_VISTA) {
        /* Vista Aero: pale glass blue, dark text with no shadow, glass buttons, all four corners rounded */
        g_look[1].left = RGB(88, 136, 194);   g_look[1].mid = RGB(198, 226, 250);  g_look[1].right = RGB(84, 130, 186);
        g_look[1].text = RGB(8, 24, 50);
        g_look[0].left = RGB(146, 166, 194);  g_look[0].mid = RGB(214, 224, 238);  g_look[0].right = RGB(142, 162, 190);
        g_look[0].text = RGB(58, 68, 88);
        lstrcpy(font, HasFont("Segoe UI") ? "Segoe UI" : HasFont("Tahoma") ? "Tahoma" : "Arial");      /* 0.20b: Arial, not RM Clear */
        SetBoth(2, 0);  SetBoth(3, 0);  SetBoth(6, 74);  SetBoth(13, 2);  SetBoth(14, 0);
        SetBoth(15, 125); SetBoth(16, 1); SetBoth(17, 50);
        SetBoth(22, 1);  SetBoth(23, 46);  SetBoth(25, 4);  SetBoth(26, 1);   /* glass behind the title bar: Aero (level 4, 46%, reflections) */
        SetBoth(31, 0);  SetBoth(32, 1);  SetBoth(33, 1);   /* sees what is behind the window, glow behind the text, Aero frame outline */
        g_look[1].frame = g_look[1].left;  g_look[0].frame = g_look[0].left;
    } else {
        /* Windows 8: ONE flat colour for the title bar AND the whole frame, so the coloured bar seems to
           run round the window's edges; dark text centred; the Windows 3.1x title bar controls drawn flat
           in the same colour (no gloss, no gradient, square corners). */
        for (i = 0; i < 2; i++) { g_look[i].slim = 3; g_look[i].rounded = 0; g_look[i].align = 1; }
        g_look[1].left = g_look[1].mid = g_look[1].right = g_look[1].frame = RGB(176, 204, 236);
        g_look[1].text = RGB(28, 28, 28);
        g_look[0].left = g_look[0].mid = g_look[0].right = g_look[0].frame = RGB(214, 224, 238);
        g_look[0].text = RGB(110, 120, 136);
        lstrcpy(font, HasFont("Segoe UI") ? "Segoe UI" : HasFont("RM Clear") ? "RM Clear" : "Arial");
        SetBoth(2, 0);  SetBoth(3, 0);  SetBoth(6, lstrcmp(font, "RM Clear") == 0 ? 80 : 72);  SetBoth(13, 3);  SetBoth(14, 0);
        SetBoth(15, 0); SetBoth(16, 0); SetBoth(17, 50);
    }
    for (i = 0; i < 2; i++) lstrcpy(g_look[i].font, font);
    SaveAndApply(hwnd, G_ALL);
}

/* Menu colour presets: bar top, bar bottom, text, drop-down background, highlight. */
static void ApplyMenuPreset(HWND hwnd, int n)
{
    COLORREF b0, b1, tx, po, hi;
    switch (n) {
    case 0:  b0 = RGB(92, 100, 114);  b1 = RGB(40, 46, 58);   tx = RGB(240, 244, 250); po = RGB(36, 42, 54);   hi = RGB(64, 150, 240);  break;  /* Graphite */
    case 1:  b0 = RGB(70, 130, 200);  b1 = RGB(20, 60, 130);  tx = RGB(255, 255, 255); po = RGB(22, 50, 100);   hi = RGB(90, 180, 255);  break;  /* Ocean */
    case 2:  b0 = RGB(248, 250, 253); b1 = RGB(196, 204, 216);tx = RGB(20, 28, 40);    po = RGB(250, 251, 253); hi = RGB(64, 128, 220);  break;  /* Silver */
    case 3:  b0 = RGB(50, 56, 96);    b1 = RGB(14, 16, 40);   tx = RGB(230, 234, 255); po = RGB(18, 20, 46);    hi = RGB(110, 100, 240); break;  /* Midnight */
    case 4:  b0 = Average(g_look[1].left, g_look[1].mid); b1 = LerpCol(g_look[1].left, RGB(0, 0, 0), 90L);
             tx = g_look[1].text; po = LerpCol(g_look[1].left, RGB(0, 0, 0), 120L); hi = g_look[1].mid;  break;                       /* like the title bar */
    default: b0 = b1 = RGB(192, 192, 192); tx = RGB(0, 0, 0); po = RGB(255, 255, 255); hi = RGB(0, 0, 128);  break;                    /* Windows */
    }
    g_look[1].menubar0 = g_look[0].menubar0 = b0;   g_look[1].menubar1 = g_look[0].menubar1 = b1;
    g_look[1].menutext = g_look[0].menutext = tx;   g_look[1].menupopup = g_look[0].menupopup = po;
    g_look[1].menuhi = g_look[0].menuhi = hi;
    SaveAndApply(hwnd, G_MENU);
}

/* Pick one of the five menu colours with the colour chooser. */
static void PickMenuColour(HWND hwnd, int id)
{
    CHOOSECOLOR cc;
    COLORREF *p;
    char *q;
    int i, k = id - IDC_MCHIP_FIRST;

    p = (k == 0) ? &g_look[1].menubar0 : (k == 1) ? &g_look[1].menubar1 : (k == 2) ? &g_look[1].menutext
      : (k == 3) ? &g_look[1].menupopup : &g_look[1].menuhi;
    q = (char *)&cc;
    for (i = 0; i < (int)sizeof(cc); i++) q[i] = 0;
    cc.lStructSize = sizeof(cc); cc.hwndOwner = hwnd; cc.rgbResult = *p; cc.lpCustColors = g_custom;
    cc.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColor(&cc)) {
        *p = cc.rgbResult;
        g_look[0].menubar0 = g_look[1].menubar0; g_look[0].menubar1 = g_look[1].menubar1;
        g_look[0].menutext = g_look[1].menutext; g_look[0].menupopup = g_look[1].menupopup; g_look[0].menuhi = g_look[1].menuhi;
        SaveAndApply(hwnd, G_MENU);
    }
}

/* ==========================================================================
   Drawing helpers
   ========================================================================== */

/* Fill a rounded rectangle with a top-to-bottom colour gradient, with smooth
   (anti-aliased) corners blended over what is already there.
   DUMB: "paint a rounded box with soft corners, shaded from top to bottom." */
static void AAShape(HDC dc, int x, int y, int w, int h, int rad, COLORREF colTop, COLORREF colBot)
{
    int row, i, sx, sy, cov, dy;
    long ex, ey, R8, t;
    COLORREF col, cur;
    RECT r;
    HBRUSH hb;

    if (w < 2 || h < 2) return;
    if (rad > w / 2) rad = w / 2;
    if (rad > h / 2) rad = h / 2;
    R8 = (long)rad * 8L;
    for (row = 0; row < h; row++) {
        t = (h > 1) ? 256L * row / (long)(h - 1) : 0L;
        col = LerpCol(colTop, colBot, t);
        r.top = y + row; r.bottom = y + row + 1;
        if (row >= rad && row < h - rad) {            /* straight rows: one rectangle */
            r.left = x; r.right = x + w;
        } else {                                      /* corner rows: middle part solid ... */
            r.left = x + rad; r.right = x + w - rad;
        }
        hb = CreateSolidBrush(col);
        if (hb) { if (r.right > r.left) FillRect(dc, &r, hb); DeleteObject(hb); }
        if (row >= rad && row < h - rad) continue;
        dy = (row < rad) ? row : (h - 1 - row);       /* ... and soft corner pixels at both ends */
        for (i = 0; i < rad; i++) {
            cov = 0;
            for (sy = 0; sy < 4; sy++)
                for (sx = 0; sx < 4; sx++) {
                    ex = (long)i * 8L + sx * 2L + 1L - R8;
                    ey = (long)dy * 8L + sy * 2L + 1L - R8;
                    if (ex * ex + ey * ey <= R8 * R8) cov++;
                }
            if (cov == 0) continue;
            if (cov >= 16) {
                SetPixel(dc, x + i, y + row, col);
                SetPixel(dc, x + w - 1 - i, y + row, col);
            } else {
                cur = GetPixel(dc, x + i, y + row);
                SetPixel(dc, x + i, y + row, LerpCol(cur, col, cov * 16L));
                cur = GetPixel(dc, x + w - 1 - i, y + row);
                SetPixel(dc, x + w - 1 - i, y + row, LerpCol(cur, col, cov * 16L));
            }
        }
    }
}

/* A rounded box with a 1-pixel outline of colour 'line' and gradient fill. */
static void Box(HDC dc, int x, int y, int w, int h, int rad, COLORREF line, COLORREF top, COLORREF bot)
{
    AAShape(dc, x, y, w, h, rad, line, line);
    AAShape(dc, x + 1, y + 1, w - 2, h - 2, rad > 1 ? rad - 1 : 1, top, bot);
}

/* Smooth text through the DLL (or plain text if the DLL function is missing).
   Returns the text width. DUMB: "write soft, modern-looking text." */
static int Txt(HDC dc, int x, int y, const char *s, int hpx, int bold, COLORREF col)
{
    if (g_pText) return g_pText(dc, x, y, s, g_uiFont, hpx, bold, 0, col, 3, 0);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, col);
    TextOut(dc, x, y, s, lstrlen(s));
    return 0;
}

static int TxtWidth(HDC dc, const char *s, int hpx, int bold)
{
    if (g_pText) return g_pText(dc, 0, 0, s, g_uiFont, hpx, bold, 0, 0L, 3, 1);
    return lstrlen(s) * 7;
}

/* A rounded "card" panel with a small heading. */
static void Card(HDC dc, int x, int y, int w, int h, const char *heading)
{
    Box(dc, x, y, w, h, 10, C_LINE, C_CARD, C_CARD);
    Txt(dc, x + 12, y + 7, heading, 11, 1, C_DIM);
}

/* ==========================================================================
   Drawing one control (called when Windows asks the control to draw itself)
   ========================================================================== */

static void Tick(HDC dc, int bx, int by)                /* a white tick mark in a 16-pixel box */
{
    POINT pt[3];
    HPEN pen, old;
    pt[0].x = bx + 4;  pt[0].y = by + 8;
    pt[1].x = bx + 7;  pt[1].y = by + 11;
    pt[2].x = bx + 12; pt[2].y = by + 5;
    pen = CreatePen(PS_SOLID, 2, OnAccent());
    if (pen) { old = SelectObject(dc, pen); Polyline(dc, pt, 3); SelectObject(dc, old); DeleteObject(pen); }
}

static void Arrow(HDC dc, int cx, int cy, int up)       /* a small up or down triangle */
{
    POINT pt[3];
    HBRUSH hb, ob;
    HPEN pen, op;
    pt[0].x = cx - 5; pt[1].x = cx + 5; pt[2].x = cx;
    if (up) { pt[0].y = cy + 3; pt[1].y = cy + 3; pt[2].y = cy - 3; }
    else    { pt[0].y = cy - 3; pt[1].y = cy - 3; pt[2].y = cy + 3; }
    hb = CreateSolidBrush(C_TEXT);
    pen = CreatePen(PS_SOLID, 1, C_TEXT);
    if (hb && pen) {
        ob = SelectObject(dc, hb); op = SelectObject(dc, pen);
        Polygon(dc, pt, 3);
        SelectObject(dc, op); SelectObject(dc, ob);
    }
    if (hb) DeleteObject(hb);
    if (pen) DeleteObject(pen);
}

/* The colour a colour-chip button (101..108) is showing. */
static COLORREF ChipColour(int id)
{
    int idx, st, part;                     /* (declared first: the 16-bit compiler needs that) */
    if (id >= IDC_MCHIP_FIRST && id < IDC_MCHIP_FIRST + 5) {          /* menu colour chips */
        id -= IDC_MCHIP_FIRST;
        return id == 0 ? g_look[1].menubar0 : id == 1 ? g_look[1].menubar1 : id == 2 ? g_look[1].menutext
             : id == 3 ? g_look[1].menupopup : g_look[1].menuhi;
    }
    idx = id - IDC_FIRST_COLOUR; st = (idx < 4) ? 1 : 0; part = idx % 4;
    return (part == 0) ? g_look[st].left : (part == 1) ? g_look[st].mid
         : (part == 2) ? g_look[st].right : g_look[st].text;
}

/* Draw control 'd' (size w x h) onto 'dc' at 0,0. pressed = mouse button is down on it.
   DUMB: "paint this one button, tick box or radio button in the modern style." */
static void PaintControl(HDC dc, const CTLDEF *d, int w, int h, int pressed)
{
    RECT r;
    HBRUSH hb;
    COLORREF acc = Accent(), top, bot, line, txtc;
    int tw, ty, bx, by, on, id = d->id, hpx = 13;

    r.left = 0; r.top = 0; r.right = w; r.bottom = h;
    hb = CreateSolidBrush(d->onCard ? C_CARD : C_BG);
    if (hb) { FillRect(dc, &r, hb); DeleteObject(hb); }

    if (d->kind == 0) {                                    /* ---- push button ---- */
        top = C_BTNTOP;  bot = C_BTNBOT;  line = C_BTNLINE;  txtc = C_TEXT;
        if (id >= IDC_PRESET_FIRST && id < IDC_PRESET_FIRST + NPRESETS) {   /* preset: its own colours */
            top = g_presets[id - IDC_PRESET_FIRST].m;  bot = g_presets[id - IDC_PRESET_FIRST].l;
            line = LerpCol(top, RGB(255, 255, 255), 90L);  txtc = g_presets[id - IDC_PRESET_FIRST].t;
        } else if (id == IDC_CLOSE) {
            top = LerpCol(acc, RGB(255, 255, 255), 40L); bot = LerpCol(acc, RGB(0, 0, 0), 70L);
            line = LerpCol(acc, RGB(255, 255, 255), 110L); txtc = OnAccent();
        }
        if (id == IDC_UNDO && !g_haveUndo) txtc = C_DIM;           /* nothing to undo yet */
        if (pressed) { COLORREF t2 = top; top = bot; bot = t2; }
        Box(dc, 0, 0, w, h, 6, line, top, bot);
        if (id == IDC_FONT_UP || id == IDC_FONT_DOWN) {
            Arrow(dc, w / 2, h / 2, id == IDC_FONT_UP);
        } else {
            tw = TxtWidth(dc, d->text, 12, 1);
            ty = (h - 15) / 2;
            if ((id >= IDC_FIRST_COLOUR && id < IDC_FIRST_COLOUR + 8) || (id >= IDC_MCHIP_FIRST && id < IDC_MCHIP_FIRST + 5)) {   /* colour chip on the left */
                Box(dc, 6, (h - 12) / 2, 12, 12, 6, RGB(255, 255, 255), ChipColour(id), ChipColour(id));
                Txt(dc, 24, ty, d->text, 12, 1, txtc);
            } else {
                Txt(dc, (w - tw) / 2, ty, d->text, 12, 1, txtc);
            }
        }
        return;
    }

    if (d->kind == 4) {                                    /* ---- slider: 8 levels, click to set ---- */
        int lv = g_look[1].glassblur, k, kx;
        Box(dc, 4, h / 2 - 3, w - 8, 6, 3, C_LINE, C_CARD2, C_CARD2);
        for (k = 0; k < 8; k++) {
            kx = 8 + k * (w - 16) / 7;
            Box(dc, kx - 1, h / 2 - 8, 2, 4, 0, C_LINE, C_LINE, C_LINE);
            if (k < lv) Box(dc, kx - 1, h / 2 - 1, 3, 2, 0, acc, acc, acc);
        }
        kx = 8 + (lv - 1) * (w - 16) / 7;
        AAShape(dc, kx - 8, h / 2 - 8, 16, 16, 8, LerpCol(acc, RGB(255, 255, 255), 50L), LerpCol(acc, RGB(0, 0, 0), 40L));
        return;
    }

    on = IsOn(id);                                         /* ---- tick box or radio button ---- */
    bx = 0; by = (h - 16) / 2;
    line = on ? acc : C_LINE;
    if (d->kind == 1) {                                    /* tick box: rounded square */
        Box(dc, bx, by, 16, 16, 4, line, on ? acc : C_CARD2, on ? LerpCol(acc, RGB(0, 0, 0), 60L) : C_CARD2);
        if (on) Tick(dc, bx, by);
    } else {                                               /* radio button: circle with a dot */
        Box(dc, bx, by, 16, 16, 8, line, C_CARD2, C_CARD2);
        if (on) AAShape(dc, bx + 4, by + 4, 8, 8, 4, acc, LerpCol(acc, RGB(0, 0, 0), 40L));
    }
    Txt(dc, 24, (h - 16) / 2, d->text, hpx, 0, C_TEXT);
}

/* Windows asks one of our owner-drawn buttons to draw itself. We draw into a
   memory bitmap first, then copy it over in one go (no flicker). */
static void OnDrawItem(const DRAWITEMSTRUCT FAR *di)
{
    int i, w, h;
    HDC md;
    HBITMAP mb, ob;

    for (i = 0; i < (int)NCTLS; i++)
        if (g_ctls[i].id == (int)di->CtlID) break;
    if (i >= (int)NCTLS) return;
    w = di->rcItem.right - di->rcItem.left;
    h = di->rcItem.bottom - di->rcItem.top;
    md = CreateCompatibleDC(di->hDC);
    mb = md ? CreateCompatibleBitmap(di->hDC, w, h) : 0;
    if (md && mb) {
        ob = SelectObject(md, mb);
        PaintControl(md, &g_ctls[i], w, h, (di->itemState & ODS_SELECTED) ? 1 : 0);
        BitBlt(di->hDC, di->rcItem.left, di->rcItem.top, w, h, md, 0, 0, SRCCOPY);
        SelectObject(md, ob);
    }
    if (mb) DeleteObject(mb);
    if (md) DeleteDC(md);
}

/* ==========================================================================
   The window's own painting (header, cards, labels, previews, font list)
   ========================================================================== */

/* A sample title bar: system-menu box, bar, minimise and maximise boxes, laid out
   as Windows lays out a real one. DUMB: "a tiny pretend window top." */
static void DrawMockBar(HDC dc, int y, int st, const char *title)
{
    int left = PV_X + BTN_W + 1;
    int right = PV_X + PV_W - 2 * (BTN_W + 1);
    RECT rc;
    HBRUSH hb;

    hb = CreateSolidBrush(RGB(0, 0, 0));
    if (hb) {
        rc.top = y; rc.bottom = y + PV_H;
        rc.left = left - 1;  rc.right = left;       FillRect(dc, &rc, hb);
        rc.left = right;     rc.right = right + 1;  FillRect(dc, &rc, hb);
        rc.left = right + BTN_W + 1; rc.right = right + BTN_W + 2; FillRect(dc, &rc, hb);
        DeleteObject(hb);
    }
    g_pDraw(dc, left, y, right - left, PV_H, &g_look[st], title);
    if (g_look[st].buttons && g_pButton3) {
        g_pButton3(dc, PV_X, y, BTN_W, PV_H, 0, g_look[st].btnstyle, g_look[st].mid);
        g_pButton3(dc, right + 1, y, BTN_W, PV_H, 1, g_look[st].btnstyle, g_look[st].mid);
        g_pButton3(dc, right + BTN_W + 2, y, BTN_W, PV_H, 2, g_look[st].btnstyle, g_look[st].mid);
    } else {
        COLORREF g = RGB(192, 192, 192);
        Box(dc, PV_X, y, BTN_W, PV_H, 1, RGB(0, 0, 0), g, g);
        Box(dc, right + 1, y, BTN_W, PV_H, 1, RGB(0, 0, 0), g, g);
        Box(dc, right + BTN_W + 2, y, BTN_W, PV_H, 1, RGB(0, 0, 0), g, g);
    }
    if (g_look[st].rounded > 0 && g_pRound)
        g_pRound(dc, PV_X, y, PV_X + PV_W, g_look[st].rounded);
}

/* Text such as "2.4 s per lap" for a time in milliseconds. */
static void SpeedText(char *buf, long ms)
{
    int i = PutByte(buf, 0, (int)(ms / 1000L));
    buf[i++] = '.'; buf[i++] = (char)('0' + (int)((ms % 1000L) / 100L));
    lstrcpy(buf + i, " s per lap");
}

/* The tab strip: where each tab is. */
#define TAB_Y 48
#define TAB_H 28
#define TAB_W 96
#define TAB_X(i) (12 + (i) * 100)

/* Paint the whole window into 'dc' (a memory bitmap CLIENT_W x CLIENT_H): header, tabs and
   the cards of the tab that is showing.
   DUMB: "paint the title, the four tabs, and the page you are looking at." */
static void PaintWindow(HDC dc)
{
    RECT r;
    HBRUSH hb;
    COLORREF acc = Accent();
    int y, i, idx, ry, tw, x;
    char num[32];
    static char *tabs[5] = { "Look", "Text", "Window", "Menus", "Effects" };

    r.left = 0; r.top = 0; r.right = CLIENT_W; r.bottom = CLIENT_H;
    hb = CreateSolidBrush(C_BG);
    if (hb) { FillRect(dc, &r, hb); DeleteObject(hb); }
    for (y = 0; y < 44; y++) {                             /* header band, fading into the background */
        hb = CreateSolidBrush(LerpCol(LerpCol(acc, g_light ? RGB(255, 255, 255) : RGB(0, 0, 0), g_light ? 200L : 150L), C_BG, 256L * y / 43L));
        r.top = y; r.bottom = y + 1;
        if (hb) { FillRect(dc, &r, hb); DeleteObject(hb); }
    }
    Txt(dc, 20, 3, "RMTITLE", 22, 1, g_light ? C_TEXT : RGB(255, 255, 255));
    Txt(dc, 20, 28, "Title bar designer for Windows 3.1x", 11, 0, LerpCol(C_DIM, RGB(255, 255, 255), 80L));

    for (i = 0; i < 5; i++) {                              /* tabs */
        int sel = (i == g_page);
        x = TAB_X(i);
        Box(dc, x, TAB_Y, TAB_W, TAB_H, 8, sel ? acc : C_LINE, sel ? LerpCol(acc, RGB(255, 255, 255), 30L) : C_CARD,
            sel ? LerpCol(acc, RGB(0, 0, 0), 60L) : C_CARD2);
        tw = TxtWidth(dc, tabs[i], 13, 1);
        Txt(dc, x + (TAB_W - tw) / 2, TAB_Y + 6, tabs[i], 13, 1, sel ? OnAccent() : C_DIM);
    }

    if (g_page <= 2) {                                     /* the preview is on the first three tabs */
        Card(dc, 12, 84, 616, 118, "PREVIEW");
        Txt(dc, 24, 108, "Active window (has the focus)", 11, 0, C_DIM);
        Txt(dc, 24, 148, "Inactive window", 11, 0, C_DIM);
        if (g_pDraw) {
            DrawMockBar(dc, PV_Y_ACTIVE,   1, "Active Window");
            DrawMockBar(dc, PV_Y_INACTIVE, 0, "Inactive Window");
        }
    }

    if (g_page == 0) {
        long speedUs = 0L;
        int speedCls = g_pGetSpeed ? g_pGetSpeed(&speedUs) : 0;
        char perfTitle[80];
        Card(dc, 12, 210, 616, 120, "STYLE AND COLOURS");
        Txt(dc, 24, 238, "Style", 13, 0, C_DIM);
        Card(dc, 12, 338, 616, 112, "LOOKS (sets colours, font, frame, buttons and corners together)");
        lstrcpy(perfTitle, "PERFORMANCE  (this computer: ");
        lstrcat(perfTitle, speedCls == 1 ? "fast" : speedCls == 2 ? "medium" : speedCls == 3 ? "slow" : "not measured");
        lstrcat(perfTitle, ")");
        Card(dc, 12, 458, 616, 50, perfTitle);
        Txt(dc, 24, 486, "Effects", 13, 0, C_DIM);
    } else if (g_page == 1) {
        Card(dc, 12, 210, 616, 160, "TITLE TEXT");
        Txt(dc, 384, 242, "Size", 13, 0, C_DIM);
        i = PutByte(num, 0, g_look[1].tsize); num[i++] = '%'; num[i] = 0;
        Txt(dc, 496, 242, num, 13, 1, C_TEXT);
        Box(dc, FL_X, FL_Y, FL_W, FL_ROWS * FL_ROW_H, 6, C_LINE, C_CARD2, C_CARD2);        /* the font list */
        for (i = 0; i < FL_ROWS; i++) {
            idx = g_fontTop + i;
            if (idx >= g_nFonts) break;
            ry = FL_Y + i * FL_ROW_H;
            if (idx == g_fontSel) Box(dc, FL_X + 3, ry + 2, FL_W - 6, FL_ROW_H - 4, 4, acc, acc, LerpCol(acc, RGB(0, 0, 0), 60L));
            if (g_pText) {
                if (idx == 0)
                    g_pText(dc, FL_X + 10, ry + 4, g_fontList[idx], g_uiFont, 14, 0, 0, idx == g_fontSel ? RGB(255, 255, 255) : C_DIM, 3, 0);
                else
                    g_pText(dc, FL_X + 10, ry + 4, g_fontList[idx], g_fontList[idx], 14, 0, 0, idx == g_fontSel ? RGB(255, 255, 255) : C_TEXT, 3, 0);
            }
        }
        Card(dc, 12, 378, 616, 100, "FONTS");
        Txt(dc, 24, 434, g_badRM ? "Windows could not open some of these fonts, so they are not listed. Arial is used instead."
                                 : "These modern fonts are lent to Windows while RMTBRUN is running and appear in the list above.", 11, 0, C_DIM);
        Txt(dc, 24, 450, "Segoe UI, Tahoma and Trebuchet MS cannot be bundled: install your own copies (see docs\\FONTS.TXT).", 11, 0, C_DIM);
    } else if (g_page == 2) {
        Card(dc, 12, 210, 616, 130, "WINDOW");
        Txt(dc, 24, 264, "Frame", 13, 0, C_DIM);
        Txt(dc, 24, 316, "Drawing", 13, 0, C_DIM);
        if (g_look[1].rounded > 0) {                       /* corner size, e.g. "8 px" */
            i = PutByte(num, 0, g_look[1].rounded); num[i++] = ' '; num[i++] = 'p'; num[i++] = 'x'; num[i] = 0;
            Txt(dc, 522, 239, num, 11, 0, C_DIM);
        }
        Card(dc, 12, 348, 616, 140, "SHIMMER");
        Txt(dc, 24, 376, "Border", 13, 0, C_DIM);
        Txt(dc, 24, 402, "Speed", 13, 0, C_DIM);
        SpeedText(num, g_look[1].shimtime);     Txt(dc, 160, 404, num, 12, 0, C_TEXT);
        Txt(dc, 24, 428, "Title bar", 13, 0, C_DIM);
        Txt(dc, 24, 454, "Speed", 13, 0, C_DIM);
        SpeedText(num, g_look[1].barshimtime);  Txt(dc, 160, 456, num, 12, 0, C_TEXT);
    } else if (g_page == 3) {
        Card(dc, 12, 84, 616, 190, "SAMPLE");
        if (g_pMenuSample) g_pMenuSample(dc, 24, 112, 592, &g_look[1]);
        Card(dc, 12, 282, 616, 170, "MENU STYLE AND COLOURS");
        Txt(dc, 24, 310, "Style", 13, 0, C_DIM);
        Txt(dc, 384, 312, "Modern is experimental - see the notes.", 11, 0, C_DIM);
        i = PutByte(num, 0, g_look[1].menusize); num[i++] = ' '; num[i++] = 'p'; num[i++] = 'x'; num[i] = 0;
        Txt(dc, 336, 408, num, 12, 0, C_TEXT);
        Card(dc, 12, 458, 616, 50, "MENU ANIMATION  (experimental - opening drop-downs)");
        Txt(dc, 24, 486, "Drop-downs", 13, 0, C_DIM);
    }
    else {                                                 /* ---- Effects tab ---- */
        Card(dc, 12, 84, 616, 214, "GLASS  (needs Frame = Glass: the Vista look sets it up)");
        Txt(dc, 24, 112, "Style", 13, 0, C_DIM);
        Txt(dc, 24, 150, "Blur", 13, 0, C_DIM);
        lstrcpy(num, "Level "); i = 6; i = PutByte(num, i, g_look[1].glassblur); num[i] = 0;
        Txt(dc, 414, 150, num, 12, 1, C_TEXT);
        Txt(dc, 470, 150, g_look[1].glassblur == 4 ? "(Vista / 7)" : g_look[1].glassblur >= 7 ? "(Mica-like)" : "", 11, 0, C_DIM);
        Txt(dc, 24, 186, "Opacity", 13, 0, C_DIM);
        i = PutByte(num, 0, g_look[1].glassop); num[i++] = '%'; num[i] = 0;
        Txt(dc, 130, 187, num, 12, 1, C_TEXT);
        Txt(dc, 24, 250, "Glass sees", 13, 0, C_DIM);
        Txt(dc, 24, 276, "Live = what was behind the window when it was shown or moved. Desktop = wallpaper only, never out of date.", 11, 0, C_DIM);
        Card(dc, 12, 306, 616, 96, "HOVER EFFECTS  (menu bar items and title bar buttons light up under the mouse)");
        Txt(dc, 24, 336, "Effect", 13, 0, C_DIM);
        Card(dc, 12, 410, 616, 80, "TITLE BAR SHIMMER STYLE");
        Txt(dc, 24, 438, "Style", 13, 0, C_DIM);
        Txt(dc, 24, 466, "Switch the shimmer on at Window > Shimmer > Title bar.", 11, 0, C_DIM);
    }
    Txt(dc, 12, 516, g_status, 11, 0, C_DIM);
    Txt(dc, 12, 532, g_info, 11, 0, C_DIM);
}

/* Show only the controls that belong to the tab that is showing. */
static void ShowPage(HWND hwnd)
{
    int i, vis;
    HWND hc;
    for (i = 0; i < (int)NCTLS; i++) {
        int p = g_ctls[i].page;
        vis = (p == -1) || (p == -2 && g_page <= 2) || (p == g_page);
        hc = GetDlgItem(hwnd, g_ctls[i].id);
        if (hc) ShowWindow(hc, vis ? SW_SHOWNA : SW_HIDE);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void OnPaint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc, md;
    HBITMAP mb, ob;

    dc = BeginPaint(hwnd, &ps);
    md = CreateCompatibleDC(dc);
    mb = md ? CreateCompatibleBitmap(dc, CLIENT_W, CLIENT_H) : 0;
    if (md && mb) {
        ob = SelectObject(md, mb);
        PaintWindow(md);
        if (g_pInfo) g_pInfo(g_info, sizeof(g_info));
        BitBlt(dc, 0, 0, CLIENT_W, CLIENT_H, md, 0, 0, SRCCOPY);
        SelectObject(md, ob);
    }
    if (mb) DeleteObject(mb);
    if (md) DeleteDC(md);
    EndPaint(hwnd, &ps);
}

/* ==========================================================================
   Creating the controls, and reacting to clicks
   ========================================================================== */

static void BuildControls(HWND hwnd)
{
    int i, tw, need;
    HDC mdc;
    CollectFonts(hwnd);                                    /* ask Windows which fonts are installed */
    SyncFontSel();

    /* 0.9: make sure every label fits. Measure each label and widen its control if the
       text is wider than the room allowed (so nothing is ever cut off).
       DUMB: "measure each word and make the box big enough for it." */
    mdc = GetDC(hwnd);
    if (mdc) {
        for (i = 0; i < (int)NCTLS; i++) {
            if (!g_ctls[i].text[0]) continue;
            if (g_ctls[i].kind == 0) {
                tw = TxtWidth(mdc, g_ctls[i].text, 12, 1);
                need = tw + (((g_ctls[i].id >= IDC_FIRST_COLOUR && g_ctls[i].id < IDC_FIRST_COLOUR + 8) || (g_ctls[i].id >= IDC_MCHIP_FIRST && g_ctls[i].id < IDC_MCHIP_FIRST + 5)) ? 36 : 18);
            } else {
                tw = TxtWidth(mdc, g_ctls[i].text, 13, 0);
                need = 24 + tw + 8;
            }
            if (need > g_ctls[i].w) g_ctls[i].w = need;
        }
        ReleaseDC(hwnd, mdc);
    }
    for (i = 0; i < (int)NCTLS; i++)
        CreateWindow("BUTTON", g_ctls[i].text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                     g_ctls[i].x, g_ctls[i].y, g_ctls[i].w, g_ctls[i].h,
                     hwnd, (HMENU)g_ctls[i].id, g_hInst, NULL);
    ShowPage(hwnd);                                        /* only the first tab's controls show */
}

/* Something was clicked. DUMB: "work out which button it was and do its job." */
/* ---- 0.15: PROFILES -------------------------------------------------------------------
   A profile is just a copy of RMTHEME.INI under another name (in the PROFILES folder next to this
   program). Save = copy the settings file to the name you choose; Load = copy the chosen file over
   the settings file and apply it. DUMB: "photocopy the settings; later, put a photocopy back." */
static BOOL CopyFileSimple(const char *src, const char *dst)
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

/* After the settings file was replaced: re-read everything, tell RMTBRUN, redraw. */
static void AfterProfileChange(HWND hwnd)
{
    HWND run;
    Reload();
    g_loadFonts = GetPrivateProfileInt("TitleBar", "LoadFonts", 1, g_ini);
    SyncFontSel();
    SaveAndApply(hwnd, G_ALL);                              /* writes everything back (also keeps Undo working) */
    run = FindWindow(szRunCls, NULL);
    if (run) PostMessage(run, WM_USER + 1, 0, 0L);
    ShowPage(hwnd);
}

static void ProfileDialog(HWND hwnd, int save)
{
    OPENFILENAME ofn;
    char file[144], dir[144], filt[64];
    int n, k;
    static const char flt[] = "RMTITLE profiles (*.RMP)|*.RMP|All files (*.*)|*.*|";

    lstrcpy(dir, g_ini);
    n = lstrlen(dir);
    while (n > 0 && dir[n - 1] != '\\') n--;
    dir[n] = 0;
    lstrcat(dir, "PROFILES");
    _mkdir(dir);                                            /* (fine if it already exists) */
    for (k = 0; flt[k]; k++) filt[k] = (flt[k] == '|') ? 0 : flt[k];   /* the dialog wants NUL-separated text */
    filt[k] = 0; filt[k + 1] = 0;
    file[0] = 0;
    for (k = 0; k < (int)sizeof(ofn); k++) ((char *)&ofn)[k] = 0;
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filt;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof(file);
    ofn.lpstrInitialDir = dir;
    ofn.lpstrDefExt = "RMP";
    ofn.lpstrTitle = save ? "Save profile as" : "Load profile";
    if (save) {
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST;
        if (GetSaveFileName(&ofn)) {
            SaveAndApply(hwnd, G_ALL);                       /* make sure the settings file is up to date */
            lstrcpy(g_status, CopyFileSimple(g_ini, file) ? "Profile saved." : "Could not save the profile.");
        }
    } else {
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        if (GetOpenFileName(&ofn)) {
            if (CopyFileSimple(file, g_ini)) { AfterProfileChange(hwnd); lstrcpy(g_status, "Profile loaded."); }
            else lstrcpy(g_status, "Could not load the profile.");
        }
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void OnCommand(HWND hwnd, int id)
{
    int i, sel;

    if (id != IDC_UNDO && id != IDC_CLOSE && id != IDC_FONT_UP && id != IDC_FONT_DOWN) {
        g_tmp[0] = g_look[0]; g_tmp[1] = g_look[1];        /* a photo of the settings before the change */
        g_tmpEnabled = g_enabled; g_tmpLoad = g_loadFonts; g_tmpValid = 1;
    }

    if (id >= IDC_MCHIP_FIRST && id < IDC_MCHIP_FIRST + 5) {
        PickMenuColour(hwnd, id);
    } else if (id >= IDC_MPRESET_FIRST && id < IDC_MPRESET_FIRST + 6) {
        ApplyMenuPreset(hwnd, id - IDC_MPRESET_FIRST);
    } else if (id >= IDC_MENU_FIRST && id <= IDC_MENU_FIRST + 2) {
        SetBoth(21, id - IDC_MENU_FIRST);
        SaveAndApply(hwnd, G_MENU);
    } else if (id == IDC_MSMOOTH) {
        g_look[1].menusmooth = g_look[0].menusmooth = g_look[1].menusmooth ? 0 : 1;
        SaveAndApply(hwnd, G_MENU);
    } else if (id == IDC_MSIZE_DOWN || id == IDC_MSIZE_UP) {
        sel = g_look[1].menusize + ((id == IDC_MSIZE_UP) ? 1 : -1);
        if (sel < 9) sel = 9;
        if (sel > 22) sel = 22;
        g_look[1].menusize = g_look[0].menusize = sel;
        SaveAndApply(hwnd, G_MENU);
    } else if (id == IDC_GLEVEL) {                                         /* slider: where was it clicked? */
        POINT cp;
        RECT cr;
        HWND hs = GetDlgItem(hwnd, IDC_GLEVEL);
        GetCursorPos(&cp);
        GetWindowRect(hs, &cr);
        sel = 1 + (int)(((long)(cp.x - cr.left - 8) * 7L + (long)(cr.right - cr.left - 16) / 2L) / (long)(cr.right - cr.left - 16));
        if (sel < 1) sel = 1;
        if (sel > 8) sel = 8;
        SetBoth(25, sel);
        SaveAndApply(hwnd, G_WINDOW);
    } else if ((id >= IDC_GPRESET_FIRST && id <= IDC_GPRESET_FIRST + 3) || id == 288) {  /* glass presets: level, opacity, reflections (and glass on) */
        static const int plv[5] = { 4, 2, 6, 8, 1 }, pop[5] = { 46, 56, 60, 85, 34 }, psh[5] = { 1, 1, 0, 0, 1 };   /* Aero, Aero lite, Frosted, Mica, Crystal */
        int pi = (id == 288) ? 4 : id - IDC_GPRESET_FIRST;
        SetBoth(25, plv[pi]);  SetBoth(23, pop[pi]);
        SetBoth(26, psh[pi]);  SetBoth(22, 1);
        SetBoth(31, (pi == 3) ? 1 : 0);                      /* Mica = desktop only; the others look at what is behind the window */
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_GOP_DOWN || id == IDC_GOP_UP) {
        sel = g_look[1].glassop + ((id == IDC_GOP_UP) ? 5 : -5);
        if (sel < 20) sel = 20;
        if (sel > 100) sel = 100;
        SetBoth(23, sel);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_PERF_FIRST && id <= IDC_PERF_FIRST + 2) {
        SetBoth(36, id - IDC_PERF_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_MANIM_FIRST && id <= IDC_MANIM_FIRST + 3) {
        SetBoth(34, id - IDC_MANIM_FIRST);
        SaveAndApply(hwnd, G_MENU);
    } else if (id == IDC_NOISE) {
        SetBoth(35, g_look[1].noise ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_PF_THEME) {                                       /* light / dark settings window */
        int k;
        g_light = g_light ? 0 : 1;
        SetPalette(g_light);
        WritePrivateProfileString("RMTBCFG", "Light", g_light ? "1" : "0", g_ini);
        InvalidateRect(hwnd, NULL, TRUE);
        for (k = 0; k < (int)NCTLS; k++) InvalidateRect(GetDlgItem(hwnd, g_ctls[k].id), NULL, TRUE);
    } else if (id == IDC_AERO) {
        SetBoth(33, g_look[1].aero ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_GLOW) {
        SetBoth(32, g_look[1].glow ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_GSRC_FIRST && id <= IDC_GSRC_FIRST + 1) {
        SetBoth(31, id - IDC_GSRC_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_GSHINE) {
        SetBoth(26, g_look[1].glassshine ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_HOVER_FIRST && id <= IDC_HOVER_FIRST + 3) {
        SetBoth(28, id - IDC_HOVER_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_HOVERMENU) {
        SetBoth(29, g_look[1].hovermenu ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_HOVERBTN) {
        SetBoth(30, g_look[1].hoverbtn ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_BSTYLE_FIRST && id <= IDC_BSTYLE_FIRST + 4) {
        SetBoth(27, id - IDC_BSTYLE_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_PROFILES) {                                       /* the Profiles... menu */
        HMENU pm = CreatePopupMenu();
        RECT br;
        if (pm) {
            AppendMenu(pm, MF_STRING, IDC_PF_SAVE, "&Save profile...");
            AppendMenu(pm, MF_STRING, IDC_PF_LOAD, "&Load profile...");
            AppendMenu(pm, MF_SEPARATOR, 0, NULL);
            AppendMenu(pm, MF_STRING, IDC_PF_RESET, "&Reset to defaults");
            AppendMenu(pm, MF_SEPARATOR, 0, NULL);
            AppendMenu(pm, MF_STRING, IDC_PF_THEME, g_light ? "&Dark mode" : "&Light mode");
            GetWindowRect(GetDlgItem(hwnd, IDC_PROFILES), &br);
            TrackPopupMenu(pm, TPM_LEFTALIGN, br.left, br.bottom, 0, hwnd, NULL);
            DestroyMenu(pm);
        }
    } else if (id == IDC_PF_SAVE || id == IDC_PF_LOAD) {
        ProfileDialog(hwnd, id == IDC_PF_SAVE);
    } else if (id == IDC_PF_RESET) {
        WritePrivateProfileString("TitleBar", NULL, NULL, g_ini);          /* forget every setting: the built-in defaults apply */
        AfterProfileChange(hwnd);
        lstrcpy(g_status, "Settings reset to the defaults.");
    } else if (id == IDC_FULLDRAG) {
        SetBoth(24, g_look[1].fulldrag ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_GLASS) {
        SetBoth(22, g_look[1].glass ? 0 : 1);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_LOADFONTS) {
        g_loadFonts = g_loadFonts ? 0 : 1;
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_BAR_FIRST && id <= IDC_BAR_FIRST + 3) {
        SetBoth(19, id - IDC_BAR_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_BARSPEED_DOWN || id == IDC_BARSPEED_UP) {
        sel = g_look[1].barshimtime + ((id == IDC_BARSPEED_DOWN) ? 200 : -200);
        if (sel < 600) sel = 600;
        if (sel > 8000) sel = 8000;
        SetBoth(20, sel);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_UNDO) {
        if (g_haveUndo) {
            g_look[0] = g_undo[0]; g_look[1] = g_undo[1];
            g_enabled = g_undoEnabled; g_loadFonts = g_undoLoad;
            g_haveUndo = 0; g_inUndo = 1;
            SaveAndApply(hwnd, G_ALL);
            g_inUndo = 0;
            lstrcpy(g_status, "Last change undone.");
        }
    } else if (id == IDC_LOOK_WIN10 || id == IDC_LOOK_WIN11) {
        ApplyModern(hwnd, id == IDC_LOOK_WIN11);
    } else if (id == IDC_LOOK_GLOSSY) {
        ApplyGlossyLook(hwnd);
    } else if (id == IDC_LOOK_WIN98) {
        ApplyClassic(hwnd, 1);
    } else if (id == IDC_LOOK_WIN8) {
        ApplyLook(hwnd, id);
    } else if (id >= 101 && id <= 108) {
        PickColour(hwnd, id - IDC_FIRST_COLOUR);
    } else if (id >= IDC_PRESET_FIRST && id < IDC_PRESET_FIRST + NPRESETS) {
        ApplyPreset(hwnd, id - IDC_PRESET_FIRST);
    } else if (id == IDC_STYLE_GLOSSY || id == IDC_STYLE_LEGACY) {
        /* 0.12.1: this changes ONLY the style of the title bar (glossy or the plain 0.3 gradient).
           (Before, it also switched the font, bold, shadow, glossy buttons and frame - which looked
           like other settings resetting themselves.) */
        SetBoth(0, (id == IDC_STYLE_GLOSSY) ? RMTB_STYLE_GLOSSY : RMTB_STYLE_LEGACY);
        SaveAndApply(hwnd, G_STYLE);
    } else if (id == IDC_ENABLED) {
        g_enabled = g_enabled ? 0 : 1;
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_ALIGN_LEFT || id == IDC_ALIGN_CENTRE) {
        SetBoth(1, (id == IDC_ALIGN_CENTRE) ? 1 : 0);
        SaveAndApply(hwnd, G_TEXT);
    } else if (id == IDC_BOLD)    { SetBoth(2, g_look[1].bold ? 0 : 1);    SaveAndApply(hwnd, G_TEXT);
    } else if (id == IDC_SHADOW)  { SetBoth(3, g_look[1].shadow ? 0 : 1);  SaveAndApply(hwnd, G_TEXT);
    } else if (id == IDC_ITALIC)  { SetBoth(7, g_look[1].italic ? 0 : 1);  SaveAndApply(hwnd, G_TEXT);
    } else if (id == IDC_SMOOTH)  { SetBoth(8, g_look[1].smooth >= 2 ? 0 : 3); SaveAndApply(hwnd, G_TEXT);
    } else if (id == IDC_BUTTONS) { SetBoth(4, g_look[1].buttons ? 0 : 1); SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_ROUND)   { SetBoth(9, g_look[1].rounded > 0 ? 0 : 8);  SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_SYSMATCH){ SetBoth(12, g_look[1].sysmatch ? 0 : 1);    SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_SHIMMER_FIRST && id <= IDC_SHIMMER_FIRST + 3) {
        SetBoth(11, id - IDC_SHIMMER_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_SPEED_DOWN || id == IDC_SPEED_UP) {          /* shimmer speed: time for one lap, 0.6 to 8 seconds */
        sel = g_look[1].shimtime + ((id == IDC_SPEED_DOWN) ? 200 : -200);   /* "-" = slower (longer lap) */
        if (sel < 600) sel = 600;
        if (sel > 8000) sel = 8000;
        SetBoth(18, sel);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id >= IDC_FRAME_FIRST && id <= IDC_FRAME_FIRST + 3) {
        SetBoth(10, id - IDC_FRAME_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_RADIUS_DOWN || id == IDC_RADIUS_UP) {        /* corner size 3..12 pixels */
        if (g_look[1].rounded > 0) {
            sel = g_look[1].rounded + ((id == IDC_RADIUS_UP) ? 1 : -1);
            if (sel < 3) sel = 3;
            if (sel > 12) sel = 12;
            SetBoth(9, sel);
            SaveAndApply(hwnd, G_WINDOW);
        }
    } else if (id >= IDC_RENDER_FIRST && id <= IDC_RENDER_FIRST + 3) {
        SetBoth(5, id - IDC_RENDER_FIRST);
        SaveAndApply(hwnd, G_WINDOW);
    } else if (id == IDC_SIZE_DOWN || id == IDC_SIZE_UP) {
        sel = g_look[1].tsize + ((id == IDC_SIZE_UP) ? 5 : -5);
        if (sel < 40) sel = 40;
        if (sel > 95) sel = 95;
        SetBoth(6, sel);
        SaveAndApply(hwnd, G_TEXT);
    } else if (id == IDC_FONT_UP || id == IDC_FONT_DOWN) {
        g_fontTop += (id == IDC_FONT_DOWN) ? FL_ROWS - 1 : -(FL_ROWS - 1);   /* a page at a time */
        if (g_fontTop > g_nFonts - FL_ROWS) g_fontTop = g_nFonts - FL_ROWS;
        if (g_fontTop < 0) g_fontTop = 0;
        Refresh(hwnd, 0);
    } else if (id == IDC_DEFAULTS) {
        ApplyWin2000(hwnd);
    } else if (id == IDC_LOOK_XP || id == IDC_LOOK_VISTA) {
        ApplyLook(hwnd, id);
    } else if (id == IDC_CLOSE) {
        DestroyWindow(hwnd);
    }
}

/* A click on the window itself: used for the font list. */
static void OnClick(HWND hwnd, int x, int y)
{
    int idx, t;
    if (y >= TAB_Y && y < TAB_Y + TAB_H) {                 /* a click on one of the four tabs */
        for (t = 0; t < 5; t++)
            if (x >= TAB_X(t) && x < TAB_X(t) + TAB_W) {
                if (g_page != t) { g_page = t; ShowPage(hwnd); }
                return;
            }
        return;
    }
    if (g_page != 1) return;                               /* the font list lives on the Text tab */
    if (x < FL_X || x >= FL_X + FL_W || y < FL_Y || y >= FL_Y + FL_ROWS * FL_ROW_H) return;
    idx = g_fontTop + (y - FL_Y) / FL_ROW_H;
    if (idx >= g_nFonts) return;
    {
        int i;
        for (i = 0; i < 2; i++) {
            if (idx == 0) g_look[i].font[0] = 0;
            else lstrcpy(g_look[i].font, g_fontList[idx]);
        }
    }
    SaveAndApply(hwnd, G_TEXT);
}

long FAR PASCAL _export CfgWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        BuildControls(hwnd);
        return 0L;
    case WM_ERASEBKGND:
        return 1L;                                 /* we paint every pixel ourselves */
    case WM_DRAWITEM:
        OnDrawItem((const DRAWITEMSTRUCT FAR *)lp);
        return 1L;
    case WM_COMMAND:
        OnCommand(hwnd, (int)wp);
        return 0L;
    case WM_LBUTTONDOWN:
        OnClick(hwnd, (int)LOWORD(lp), (int)HIWORD(lp));
        return 0L;
    case WM_PAINT:
        OnPaint(hwnd);
        return 0L;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0L;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

int PASCAL WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow)
{
    WNDCLASS wc;
    HWND hwnd;
    MSG msg;
    RECT r;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    char dllPath[160];
    int n, i, w, h;

    lpCmd = lpCmd; g_hInst = hInst;

    /* If a settings window is already open, just bring it forward. */
    hwnd = FindWindow(szCls, NULL);
    if (hwnd) { ShowWindow(hwnd, SW_SHOWNORMAL); SetActiveWindow(hwnd); return 0; }

    /* RMTHEME.INI and RMTB16.DLL live in the same folder as this program. */
    n = GetModuleFileName(hInst, g_ini, sizeof(g_ini) - 16);
    for (i = n - 1; i >= 0; i--) if (g_ini[i] == '\\' || g_ini[i] == ':') break;
    g_ini[i + 1] = 0;
    lstrcpy(dllPath, g_ini);
    lstrcat(dllPath, "RMTB16.DLL");
    lstrcat(g_ini, "RMTHEME.INI");

    g_hDll = LoadLibrary(dllPath);
    if ((UINT)g_hDll < HINSTANCE_ERROR) {
        g_hDll = 0;
        MessageBox(NULL, "Could not load RMTB16.DLL.\n\nKeep RMTBCFG.EXE in the same "
                   "folder as RMTB16.DLL and RMTBRUN.EXE.", szTitle, MB_OK | MB_ICONSTOP);
        return 0;
    }
    g_pDraw   = (PFN_DRAWBAR)   GetProcAddress(g_hDll, "RMTB_DrawBar");
    g_pLoad   = (PFN_LOADLOOKS) GetProcAddress(g_hDll, "RMTB_LoadLooks");
    g_pButton = (PFN_BUTTON)    GetProcAddress(g_hDll, "RMTB_DrawButton");
    g_pButton2 = (PFN_BUTTON2)  GetProcAddress(g_hDll, "RMTB_DrawButton2");
    g_pButton3 = (PFN_BUTTON3)  GetProcAddress(g_hDll, "RMTB_DrawButton3");
    g_pGetSpeed = (PFN_GETSPEED) GetProcAddress(g_hDll, "RMTB_GetSpeed");
    g_pTcFree = (PFN_TCFREE)    GetProcAddress(g_hDll, "RMTB_TextCacheFree");
    g_pMenuSample = (PFN_MENUSAMPLE) GetProcAddress(g_hDll, "RMTB_DrawMenuSample");
    g_pInfo   = (PFN_INFO)      GetProcAddress(g_hDll, "RMTB_GetRenderInfo");
    g_pRound  = (PFN_ROUND)     GetProcAddress(g_hDll, "RMTB_RoundEnds");
    g_pText   = (PFN_TEXT)      GetProcAddress(g_hDll, "RMTB_DrawTextAt");
    if (!g_pDraw || !g_pLoad || !g_pButton2 || !g_pButton3 || !g_pTcFree || !g_pInfo || !g_pRound || !g_pText || !g_pMenuSample) {
        MessageBox(NULL, "RMTB16.DLL is an older version.\n\n"
                   "Copy the 0.20k RMTB16.DLL next to this program.", szTitle, MB_OK | MB_ICONSTOP);
        FreeLibrary(g_hDll);
        return 0;
    }
    g_light = GetPrivateProfileInt("RMTBCFG", "Light", 0, g_ini) ? 1 : 0;      /* 0.20: light mode, remembered */
    SetPalette(g_light);
    g_loadFonts = GetPrivateProfileInt("TitleBar", "LoadFonts", 1, g_ini);
    Reload();
    for (i = 0; i < 16; i++) g_custom[i] = RGB(255, 255, 255);

    if (!hPrev) {
        wc.style         = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc   = CfgWndProc;
        wc.cbClsExtra    = 0;
        wc.cbWndExtra    = 0;
        wc.hInstance     = hInst;
        wc.hIcon         = LoadIcon(NULL, IDI_APPLICATION);
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = NULL;                           /* we paint the background ourselves */
        wc.lpszMenuName  = NULL;
        wc.lpszClassName = szCls;
        if (!RegisterClass(&wc)) { FreeLibrary(g_hDll); return 0; }
    }

    r.left = 0; r.top = 0; r.right = CLIENT_W; r.bottom = CLIENT_H;
    AdjustWindowRect(&r, style, FALSE);
    w = r.right - r.left; h = r.bottom - r.top;
    hwnd = CreateWindow(szCls, szTitle, style,
                        (GetSystemMetrics(SM_CXSCREEN) - w) / 2,
                        (GetSystemMetrics(SM_CYSCREEN) - h) / 2,
                        w, h, NULL, NULL, hInst, NULL);
    if (!hwnd) { FreeLibrary(g_hDll); return 0; }
    ShowWindow(hwnd, nShow);
    UpdateWindow(hwnd);

    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    if (g_pTcFree) g_pTcFree();               /* 0.11: free the cached text */
    if (g_hDll) FreeLibrary(g_hDll);          /* after the loop: nothing left running */
    return msg.wParam;
}
