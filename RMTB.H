/* ==========================================================================
   RMTB.H  -  RMTITLE 0.20k  -  shared definitions (RMTB16.DLL and RMTBCFG.EXE)
   Ideas by Ron Sutton, created by Claude.  MIT licence, see LICENSE.

   GENERAL COMMENT
   Describes the "look" of one kind of title bar (active or inactive): which
   style, which colours, how the text is placed. The helper DLL fills one of
   these from RMTHEME.INI, and the settings program asks the DLL to draw a
   sample bar from one, so the preview is drawn by exactly the same code that
   draws the real title bars.

   DUMB EXPLANATION
   A small form with all the choices for one title bar written on it: "glossy,
   blue on the left, light blue in the middle, white text". Both programs
   read and fill in the same form so they always agree.
   ========================================================================== */
#ifndef RMTB_H
#define RMTB_H

#define RMTB_STYLE_LEGACY 0     /* 0.3 look: plain left-to-right gradient     */
#define RMTB_STYLE_GLOSSY 1     /* 0.4 look: gloss, glow and soft highlight   */

typedef struct tagRMTB_LOOK {
    int      style;             /* RMTB_STYLE_LEGACY or RMTB_STYLE_GLOSSY     */
    COLORREF left;              /* colour at the left end                     */
    COLORREF mid;               /* colour of the glow in the middle (glossy)  */
    COLORREF right;             /* colour at the right end                    */
    COLORREF text;              /* title text colour                          */
    int      align;             /* 0 = text on the left, 1 = centred          */
    int      gloss;             /* gloss strength in percent (100 = normal)   */
    int      sheen;             /* 1 = extra soft highlight on the glow       */
    int      midpos;            /* where the glow sits, percent from the left */
    int      shadow;            /* 1 = soft dark shadow behind the text       */
    int      steps;             /* colour bands for the legacy gradient       */
    int      bold;              /* 1 = bold title text (when font is named)   */
    char     font[32];          /* title font name, "" = the system font      */
    int      render;            /* glossy drawing: 0 auto, 1 bands, 2 DIB rows, 3 DIB bitmap */
    int      tsize;             /* 0.5: title text height, percent of the bar height */
    int      buttons;           /* 0.5: 1 = glossy system-menu / minimise / maximise buttons */
    int      italic;            /* 0.6: 1 = italic title text (when font is named) */
    int      smooth;            /* 0.6: smooth (anti-aliased) title text: 0 off, 2..4 = quality */
    int      shimmer;           /* 0.10: glass-frame shimmer: 0 off, 1 sometimes, 2 on activate/move, 3 always */
    int      shimtime;          /* 0.10: milliseconds for one trip of the shimmer round the border */
    int      roundtop;          /* 0.11: 1 = round only the two TOP corners (like Windows XP) */
    int      btnstyle;          /* 0.11: title bar button style: 0 silver chrome, 1 XP blue, 2 Vista glass */
    int      sysmatch;          /* 0.11: 1 = also set Windows' own caption/border colours to match */
    COLORREF frame;             /* 0.12: colour of the flat window frame (FrameStyle 3, the Windows 8 look) */
    int      perfmode;          /* 0.20: 0 = automatic (by a speed test), 1 = always full effects, 2 = light (no glass, no full drag, no menu animation) */
    int      noise;             /* 0.20: 1 = acrylic grain: a fine noise over the glass */
    int      menuanim;          /* 0.20: drop-down menu animation: 0 off, 1 slide down, 2 fade in, 3 both (experimental) */
    int      animms;            /* 0.20: how long the menu animation takes, milliseconds */
    int      glasssrc;          /* 0.18: where the glass gets its picture: 0 = live (what is behind the window), 1 = desktop only (wallpaper, always up to date) */
    int      glow;              /* 0.18: 1 = soft glow behind the title text (needs smooth text) */
    int      aero;              /* 0.18: 1 = Aero frame details: dark outer line and bright inner line on the glass frame */
    int      quiet;             /* 0.17: 1 = switch Windows' own caption drawing off while it handles activation / title changes (no flash of the old bar) */
    int      perflog;           /* 0.16: 1 = write RMTBPERF.LOG (how long each part of a drag step took) */
    int      dragms;            /* 0.16: full window drag: shortest time per step in milliseconds (16 = 60 steps a second, 0 = no limit) */
    int      glassshine;        /* 0.15: 1 = Aero-style diagonal reflections on the glass */
    int      barstyle;          /* 0.15: bar shimmer style: 0 sweep, 1 twin, 2 scanner, 3 rainbow, 4 wide glow */
    int      hover;             /* 0.15: hover effect: 0 off, 1 glow, 2 outline, 3 both */
    int      hovermenu;         /* 0.15: hover effect on menu bar items */
    int      hoverbtn;          /* 0.15: hover effect on the title bar buttons */
    int      fulldrag;          /* 0.14: 1 = FULL WINDOW DRAG: the whole window moves while you drag its title bar */
    int      glass;             /* 0.13: 1 = glass behind the title bar (blurred picture of what was behind the window) */
    int      glassop;           /* 0.13: how much of the bar colour covers the glass, percent (default 60) */
    int      glassblur;         /* 0.13: blur strength 1..4 (default 2) */
    int      barshim;           /* 0.12: title BAR shimmer (a slow streak across the bar): 0 off, 1 sometimes, 2 on activate, 3 always */
    int      barshimtime;       /* 0.12: milliseconds for one sweep across the title bar */
    /* 0.12: menus. These settings are shared by all windows (kept in look[1]). */
    int      menustyle;         /* 0 = Windows' own, 1 = colours only, 2 = modern (owner-drawn, smooth text) */
    COLORREF menubar0;          /* menu bar colour at the top    */
    COLORREF menubar1;          /* menu bar colour at the bottom */
    COLORREF menutext;          /* menu text colour              */
    COLORREF menupopup;         /* drop-down menu background     */
    COLORREF menuhi;            /* highlight (selected item) colour */
    int      menusize;          /* menu text height in pixels    */
    int      menusmooth;        /* 1 = smooth menu text          */
    char     menufont[32];      /* menu font ("" = the title bar font) */
    int      rounded;           /* corner radius in pixels for the window corners (0 = square) */
    int      slim;              /* window frame style: 0 = Windows' own, 1 = slim (0.8), 2 = glass (0.9), 3 = flat (0.12) */
} RMTB_LOOK;

#endif
