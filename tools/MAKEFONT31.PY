#!/usr/bin/env python3
# ============================================================================
# MAKEFONT31.PY  -  RMTITLE 0.6 helper: make a modern TrueType font that
#                   Windows 3.1x will accept.
#
# GENERAL COMMENT
# Windows 3.1x has a small, strict TrueType engine from 1992. Modern fonts often
# fail to install ("not a valid font") or install but misbehave, because they
# contain things that did not exist then: thousands of glyphs, OpenType layout
# tables, newer OS/2 and name table versions, glyph-name tables, big Unicode
# maps, variable-font data, and so on. This script rewrites a font into the
# plain shape a 1992 engine expects while keeping the outlines:
#
#   * keeps only the Western European characters (Windows ANSI / Latin-1 plus the
#     usual punctuation: about 220 glyphs)
#   * removes OpenType layout/kerning/digital-signature tables
#   * rebuilds the character map as the two classic ones (Windows Unicode
#     (3,1) format 4, and Macintosh Roman (1,0) format 0)
#   * drops the glyph-name table (post format 3), downgrades OS/2 to version 1,
#     and keeps only the basic name entries
#   * clears modern 'head' flags
#   * 0.20e: REMOVES THE HINTING, joins composite letters into plain ones and uses
#     the classic 2048-unit grid. Modern hinting is a program inside the font that
#     uses divisions and instructions newer than Windows 3.1, and it can crash the
#     program that draws the text. RMTITLE draws letters several times too big and
#     shrinks them, so it does not need hinting.
#
# DUMB EXPLANATION
# A modern font is like a huge suitcase packed with things an old machine has
# never seen. This tool unpacks it and re-packs only the plain clothes the old
# machine knows how to carry, then closes it the old-fashioned way.
#
# REQUIREMENTS: Python 3 and the fontTools package (pip install fonttools).
# Works on static TrueType (.ttf) fonts. It cannot convert OpenType/CFF (.otf)
# fonts or variable fonts - convert those to static TrueType first.
#
# USAGE:
#   python makefont31.py INPUT.ttf [OUTPUT.ttf] [--family "New Family Name"]
# Examples:
#   python makefont31.py Carlito-Regular.ttf CARLITO.TTF
#   python makefont31.py Carlito-Bold.ttf CARLITOB.TTF
#   python makefont31.py Poppins-Medium.ttf POPMED.TTF --family "Poppins Medium"
#
# Use the 4 usual styles of a family (Regular, Bold, Italic, Bold Italic) as 4
# separate files. For other weights (Light, Medium, SemiBold ...) give each its
# own --family name; the font then installs as a separate "Regular" family.
#
# LICENCE NOTE (0.12: this tool now keeps the font's copyright and licence entries): converting a font changes it. Many open fonts (SIL Open Font
# License) forbid distributing a changed version under the original name; use
# --family to rename if you ever share the result. For your own PC it is fine.
#
# STATUS: written and tested for producing valid files with fontTools; NOT
# tested on a real Windows 3.1x install (no access to one when written).
# ============================================================================

import sys
import os

try:
    from fontTools.ttLib import TTFont, newTable
    from fontTools import subset
    from fontTools.ttLib.tables._c_m_a_p import cmap_format_4, cmap_format_0
    from fontTools.ttLib.scaleUpem import scale_upem
    from fontTools.ttLib.tables.ttProgram import Program
    from fontTools.pens.recordingPen import DecomposingRecordingPen
    from fontTools.pens.ttGlyphPen import TTGlyphPen
except ImportError:
    sys.exit("This tool needs the fontTools package:  pip install fonttools")

# The characters kept: Basic Latin, Latin-1 Supplement and the extra characters
# of the Windows ANSI code page (curly quotes, dashes, euro, trademark, ...).
KEEP = list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) + [
    0x20AC, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030,
    0x0160, 0x2039, 0x0152, 0x017D, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x017E, 0x0178]

STANDARD_STYLES = ("Regular", "Bold", "Italic", "Bold Italic")


def get_name(font, name_id):
    """Read a name entry (Windows English first, then anything)."""
    rec = font["name"].getName(name_id, 3, 1, 0x409) or font["name"].getName(name_id, 1, 0, 0)
    if rec is None:
        for r in font["name"].names:
            if r.nameID == name_id:
                rec = r
                break
    return rec.toUnicode() if rec else ""


def simplify(font):
    """0.20e: plain outlines only.
    GENERAL COMMENT: every letter is redrawn as a simple outline (an accented letter is normally "e" plus an accent,
    looked up separately), all the hinting programs are dropped, and the smallest harmless set is put in their place,
    because classic fonts always had these tables.
    DUMB EXPLANATION: take out the little computer program hidden inside the font and leave just the drawings."""
    if font["head"].unitsPerEm != 2048:
        scale_upem(font, 2048)
    gs = font.getGlyphSet()
    glyf = font["glyf"]
    new = {}
    for name in font.getGlyphOrder():
        rec = DecomposingRecordingPen(gs)
        gs[name].draw(rec)
        pen = TTGlyphPen(None)
        rec.replay(pen)
        new[name] = pen.glyph()
    for name, g in new.items():
        glyf[name] = g
        if g.numberOfContours > 0:
            g.flags = bytearray(f & 1 for f in g.flags)     # keep only "on the curve"; drop newer flag bits
    for tag in ("cvt ", "fpgm", "prep"):
        if tag in font:
            del font[tag]
    from array import array
    font["cvt "] = newTable("cvt ")
    font["cvt "].values = array("h", [0, 0])
    for tag, code in (("fpgm", ["PUSHB[ ]", "0", "FDEF[ ]", "ENDF[ ]"]), ("prep", ["PUSHB[ ]", "0", "POP[ ]"])):
        font[tag] = newTable(tag)
        font[tag].program = Program()
        font[tag].program.fromAssembly(code)
    m = font["maxp"]
    m.maxZones, m.maxTwilightPoints, m.maxStorage, m.maxFunctionDefs = 2, 4, 1, 1
    m.maxInstructionDefs, m.maxStackElements, m.maxSizeOfInstructions = 0, 256, 0


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    family_override = None
    if "--family" in argv:
        i = argv.index("--family")
        if i + 1 >= len(argv):
            sys.exit("--family needs a name")
        family_override = argv[i + 1]
        args = [a for a in args if a != family_override]
    if not args:
        sys.exit(__doc__.split("USAGE:")[1].split("LICENCE")[0] if "USAGE:" in __doc__ else "usage: makefont31.py INPUT.ttf [OUTPUT.ttf]")
    src = args[0]
    dst = args[1] if len(args) > 1 else os.path.splitext(os.path.basename(src))[0].upper()[:8] + ".TTF"

    font = TTFont(src, recalcBBoxes=True)
    if "fvar" in font:
        sys.exit("This is a VARIABLE font. Make a static instance first, e.g.:\n"
                 "  fonttools varLib.instancer INPUT.ttf wght=400 -o STATIC.ttf")
    if "glyf" not in font:
        sys.exit("This font has PostScript (CFF) outlines (.otf). Windows 3.1x needs TrueType outlines.\n"
                 "Convert it to TrueType first (for example with FontForge or otf2ttf).")

    family = family_override or get_name(font, 16) or get_name(font, 1)
    style = get_name(font, 17) or get_name(font, 2)
    style = {"Oblique": "Italic", "Bold Oblique": "Bold Italic", "Book": "Regular", "Normal": "Regular"}.get(style, style)
    if not family_override and style not in STANDARD_STYLES and style:
        # e.g. "Medium" / "Light": make it its own family so Windows 3.1 sees a Regular
        family = (get_name(font, 16) or get_name(font, 1)) + " " + style if get_name(font, 16) else family
        style = "Regular"
    if style not in STANDARD_STYLES:
        style = "Regular" if not style else style

    # ---- 1. keep only the Western characters, drop layout tables ------------
    opts = subset.Options()
    opts.layout_features = []
    opts.hinting = False
    opts.glyph_names = False
    opts.notdef_outline = True
    opts.notdef_glyph = True
    opts.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]     # 0.12: also keep the copyright (0), licence (13) and licence URL (14) entries
    opts.name_legacy = True
    opts.name_languages = [0x409]
    opts.legacy_kern = False
    opts.drop_tables += ["GSUB", "GPOS", "GDEF", "kern", "DSIG", "gasp", "MATH", "BASE", "JSTF",
                         "hdmx", "LTSH", "VDMX", "PCLT", "vhea", "vmtx", "meta", "STAT", "avar", "fvar",
                         "gvar", "HVAR", "MVAR", "cvar", "prop", "morx", "mort", "kerx", "feat", "trak",
                         "Zapf", "SVG ", "COLR", "CPAL", "sbix", "CBDT", "CBLC"]
    sub = subset.Subsetter(opts)
    sub.populate(unicodes=KEEP)
    sub.subset(font)

    simplify(font)                                     # 0.20e: plain outlines, no hinting

    # ---- 2. rebuild the character maps the old way -------------------------
    best = font.getBestCmap()
    uni = {u: g for u, g in best.items() if u <= 0xFFFF}
    t4 = cmap_format_4(4)
    t4.platformID, t4.platEncID, t4.language, t4.cmap = 3, 1, 0, dict(uni)
    mac = {}
    for code in range(32, 256):
        try:
            ch = bytes([code]).decode("mac_roman")
        except UnicodeDecodeError:
            continue
        g = uni.get(ord(ch))
        if g:
            mac[code] = g
    t0 = cmap_format_0(0)
    t0.platformID, t0.platEncID, t0.language, t0.cmap = 1, 0, 0, mac
    cm = newTable("cmap")
    cm.tableVersion = 0
    cm.tables = [t0, t4]
    font["cmap"] = cm

    # ---- 3. plain glyph names, old-style OS/2 and head --------------------
    post = font["post"]
    post.formatType = 3.0
    post.extraNames = []
    post.mapping = {}
    post.glyphOrder = None

    if "OS/2" in font:
        os2 = font["OS/2"]
        os2.version = 1
        os2.usFirstCharIndex = 0x20
        os2.usLastCharIndex = max([u for u in uni] + [0x20])
        os2.ulUnicodeRange1 = 0x00000003        # Basic Latin + Latin-1
        os2.ulUnicodeRange2 = os2.ulUnicodeRange3 = os2.ulUnicodeRange4 = 0
        os2.ulCodePageRange1 = 0x00000001       # Latin 1 (Windows ANSI)
        os2.ulCodePageRange2 = 0
    font["head"].flags &= 0x07FF                # clear the modern flag bits (11-15)

    # ---- 4. names (and optional family rename) ----------------------------
    nm = font["name"]
    full = family if style == "Regular" else family + " " + style
    psname = (family.replace(" ", "") + "-" + style.replace(" ", "")).strip("-")
    entries = {1: family, 2: style, 3: psname + ";RMTITLE31", 4: full, 5: "Version 1.0", 6: psname}
    nm.names = [n for n in nm.names if n.nameID not in (1, 2, 3, 4, 6, 16, 17, 21, 22)]
    for nid, text in entries.items():
        nm.setName(text, nid, 3, 1, 0x409)
        nm.setName(text, nid, 1, 0, 0)
    # style bits so Windows pairs Bold / Italic with the family
    bold = style in ("Bold", "Bold Italic")
    ital = style in ("Italic", "Bold Italic")
    font["head"].macStyle = (1 if bold else 0) | (2 if ital else 0)
    if "OS/2" in font:
        sel = 0x40 if style == "Regular" else 0
        sel |= (0x20 if bold else 0) | (0x01 if ital else 0)
        font["OS/2"].fsSelection = sel
        font["OS/2"].usWeightClass = 700 if bold else 400

    font.save(dst)

    # ---- report -----------------------------------------------------------
    chk = TTFont(dst)
    print("Wrote %s  (%d bytes, %d glyphs)" % (dst, os.path.getsize(dst), len(chk.getGlyphOrder())))
    print("  Family: %s   Style: %s" % (family, style))
    print("  Tables: " + " ".join(sorted(chk.keys())))
    print("Install: Control Panel > Fonts > Add... > pick the folder > select the font > TrueType > OK.")


if __name__ == "__main__":
    main(sys.argv)
