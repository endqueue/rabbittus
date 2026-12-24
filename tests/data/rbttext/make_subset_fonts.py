"""Writes the fonts tests/rbttext_tests.c's subset tests read beside the fonts
it builds itself (card A112), 1,000 units an em, each from outlines this
script makes itself (no other font's data in them), the same bytes each run:

  rbttext_subset_cid.otf: a CID-keyed CFF (Adobe-Identity-0): 12 glyphs whose
    CIDs aren't their ids (0, 3, 5, 6, 10, 11, 20, 21, 22, 40, 41, 50), two
    Font DICTs chosen by FDSelect in runs, each with its own Private DICT and
    widths (defaultWidthX, nominalWidthX), and in Font DICT 1 two markers no
    subset may keep: Notice, and an operator TN 5176 doesn't define (12 63,
    patched over its Weight's bytes). Glyph 3 carries its width on an hstem,
    glyph 4 on the first of two movetos, glyph 5 on a moveto before endchar,
    glyph 7 has a hintmask, glyph 9 a flex.
  rbttext_subset_cff.otf: a name-keyed CFF: .notdef (a square), A (a
    square), e (two contours of cubics), acute, eacute (a seac of e and
    acute), frac (fractional operands), flexes (flex, hflex, flex1,
    hflex1), moves (two movetos before its segments, its width on the
    first), RbtGapNameMarker (a name no subset that skips it may lose), and
    uni4E00 (a CJK square, for OS/2's Unicode ranges). Its cmap maps A, e,
    acute, eacute and U+4E00.
  rbttext_subset_cff_ops.otf: a name-keyed CFF whose Top DICT holds a
    PostScript (12 21) string, and an operator TN 5176 doesn't define with
    a marked operand in its Top DICT (12 63, over UnderlinePosition's bytes)
    and its Private DICT (22, over defaultWidthX's).
  rbttext_subset_cff_bombs.otf: a name-keyed CFF: glyph 1 the moveto bomb
    (64,000 movetos through a tree of global subroutines, each 200 units
    out and back so their sum is 0, within HB_CFF_MAX_OPS, then a square),
    glyph 2 past HB_CFF_MAX_OPS (302,000 operators), glyph 3 failing to
    draw (a call to a subroutine that isn't there), glyphs 4 to 1003 the
    subroutine bomb (each 54,000 lines through a tree, within
    HB_CFF_MAX_OPS).
  rbttext_subset_cff_bound.otf: a name-keyed CFF whose outputs come close to
    the estimate a subset is refused by: glyph 1 ("far") 9,600 lines of a
    65,536th of a unit at 20,000 units, lost in a drawn float; glyph 2
    ("left") 4,000 rrcurvetos of five operands, which draw nothing; glyph 3
    ("mark") a seac of space and acute, both empty but for a fractional
    width, 1,500 empty glyphs after it.
  rbttext_subset_cff_seac.otf: a name-keyed CFF whose glyphs 1 to 3 are each
    a seac of e and acute, both above them: "called" by an endchar inside a
    global subroutine, "after" by one a byte follows, "plain" by one that
    ends its charstring.
  rbttext_subset_cff2_var.otf: a variable CFF2 (a wght axis, no deltas).
  rbttext_subset_glyf.ttf: glyf outlines: .notdef (a square), A (a square
    with instructions), B (a composite of A with instructions, then marker
    bytes inside its loca range), C (a composite of A, no instructions, then
    marker bytes), W (wide2: 100 composite components, each of 2 leaves),
    Z (a composite of glyph 0 and A), X (a composite naming an id past the
    glyph count, patched), and every table a subset drops: fpgm, prep, cvt,
    gasp, cmap, name, GSUB, GPOS, GDEF, COLR, CPAL, kern, an unknown 'zzzz'.
  rbttext_subset_glyf_cff.ttf: rbttext_subset_glyf.ttf's first glyphs with
    a CFF table beside their glyf.

Run with fontTools 4.61.1, in its own virtual environment (NOTICE.md has the
wheel's name and SHA-256):
  python -I make_subset_fonts.py <folder>
"""

import array
import os
import struct
import sys

from fontTools.cffLib import FDArrayIndex, FDSelect, FontDict, PrivateDict
from fontTools.fontBuilder import FontBuilder
from fontTools.misc.psCharStrings import T2CharString
from fontTools.pens.t2CharStringPen import T2CharStringPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import newTable
from fontTools.ttLib.tables._g_l_y_f import Glyph as GlyfGlyph
from fontTools.ttLib import TTFont

UPEM = 1000


def finish(fb, order, family, widths):
    fb.setupHorizontalMetrics({name: (widths[name], 0) for name in order})
    fb.setupHorizontalHeader(ascent=800, descent=-200)
    if "name" not in fb.font:
        fb.setupNameTable({"familyName": family, "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
    fb.setupPost()
    fb.updateHead(created=0, modified=0)  # not the clock, so each run writes the same bytes


# ---- A CID-keyed CFF ---------------------------------------------------------

CIDS = [0, 3, 5, 6, 10, 11, 20, 21, 22, 40, 41, 50]
FD_OF_GLYPH = [0, 0, 1, 1, 1, 0, 0, 1, 1, 0, 1, 1]
# Each Font DICT's Private: (defaultWidthX, nominalWidthX).
FD_WIDTHS = [(600, 500), (250, 0)]
WIDTHS = [600, 520, 250, 300, 410, 777, 600, 250, 333, 640, 905, 250]


def cid_programs():
    """Each glyph's Type 2 program, its width first where it isn't its Font
    DICT's default."""
    programs = []
    for gid, width in enumerate(WIDTHS):
        default, nominal = FD_WIDTHS[FD_OF_GLYPH[gid]]
        lead = [] if width == default else [width - nominal]
        size = 100 + 20 * gid
        body = [50 + gid, 10, "rmoveto", size, "hlineto", size, "vlineto", 0 - size, "hlineto", "endchar"]
        if gid == 0:
            program = lead + body
        elif gid == 3:  # the width on an hstem, dropped as a hint
            program = lead + [0, 50, "hstem"] + body
        elif gid == 4:  # the width on the first of two movetos
            program = lead + [7, 9, "rmoveto"] + [43 + gid, 1] + body[2:]
        elif gid == 5:  # a moveto before endchar, carrying the width; then nothing drawn
            program = lead + [30, 40, "rmoveto", "endchar"]
        elif gid == 7:  # a hintmask between a moveto and its segments
            program = lead + [0, 50, 100, 60, "hstemhm", 50 + gid, 10, "rmoveto", "hintmask", b"\xc0",
                              size, "hlineto", size, "vlineto", 0 - size, "hlineto", "endchar"]
        elif gid == 9:  # a flex
            program = lead + [50, 10, "rmoveto", 100, 20, 100, 20, 100, 0, 100, -20, 100, -20, 100, 0, 50,
                              "flex", 0, 300, "rlineto", "endchar"]
        else:
            program = lead + body
        programs.append(program)
    return programs


def write_cid(path):
    order = [".notdef"] + ["cid%05d" % cid for cid in CIDS[1:]]
    fb = FontBuilder(UPEM, isTTF=False)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({0x41 + i: name for i, name in enumerate(order[1:])})
    char_strings = {name: T2CharString(program=[0, "endchar"]) for name in order}
    fb.setupCFF("RbtTextCID", {"FullName": "RbtText CID"}, char_strings, {})
    cff = fb.font["CFF "].cff
    top = cff.topDictIndex[0]
    top.ROS = ("Adobe", "Identity", 0)
    top.CIDCount = CIDS[-1] + 1
    fd_array = FDArrayIndex()
    for fd, (default, nominal) in enumerate(FD_WIDTHS):
        font_dict = FontDict()
        font_dict.setCFF2(False)
        font_dict.FontName = "RbtTextCID-FD%d" % fd
        font_dict.FontMatrix = [0.001, 0, 0, 0.001, 0, 0]
        private = PrivateDict()
        private.defaultWidthX = default
        private.nominalWidthX = nominal
        private.BlueValues = [-10, 0, 500, 510]
        font_dict.Private = private
        if fd == 1:
            font_dict.order = ["FontName", "FontMatrix", "Weight", "Notice", "Private"]
            font_dict.Weight = "RbtTextMarkerWeight"
            font_dict.Notice = "RbtTextMarkerNotice"
        fd_array.append(font_dict)
    top.FDArray = fd_array
    top.FDSelect = FDSelect()
    top.FDSelect.format = 3
    top.FDSelect.gidArray = list(FD_OF_GLYPH)
    del top.Private
    programs = cid_programs()
    for gid, name in enumerate(order):
        charstring = top.CharStrings[name]
        charstring.program = programs[gid]
        charstring.private = fd_array[FD_OF_GLYPH[gid]].Private
    finish(fb, order, "RbtText CID", dict(zip(order, WIDTHS)))
    fb.save(path)
    # The unknown operator: Font DICT 1's Weight, an SID of two bytes and its
    # operator 4, becomes the same length of a one-byte number and 12 63.
    weight_sid = TTFont(path)["CFF "].cff.strings.getSID("RbtTextMarkerWeight")
    with open(path, "rb") as f:
        data = bytearray(f.read())
    sid = weight_sid - 108
    assert 0 <= sid < 1024
    pattern = bytes([247 + (sid >> 8), sid & 0xFF, 4])
    assert data.count(pattern) == 1, "Font DICT 1's Weight not found once"
    at = data.index(pattern)
    data[at : at + 3] = bytes([139 + 7, 12, 63])
    with open(path, "wb") as f:
        f.write(data)
    fix_checksums(path)


def fix_checksums(path):
    """Writes the patched font's table checksums and head's adjustment again."""
    with open(path, "rb") as f:
        data = bytearray(f.read())
    count = struct.unpack_from(">H", data, 4)[0]
    head_at = None

    def checksum(chunk):
        chunk = bytes(chunk) + b"\0" * (-len(chunk) % 4)
        return sum(struct.unpack(">%dI" % (len(chunk) // 4), chunk)) & 0xFFFFFFFF

    for i in range(count):
        entry = 12 + 16 * i
        tag, _, offset, length = struct.unpack_from(">4sIII", data, entry)
        if tag == b"head":
            head_at = offset
            struct.pack_into(">I", data, offset + 8, 0)
        struct.pack_into(">I", data, entry + 4, checksum(data[offset : offset + length]))
    if head_at is not None:
        struct.pack_into(">I", data, head_at + 8, (0xB1B0AFBA - checksum(data)) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(data)


def patch(path, pattern, replacement):
    """Replaces [pattern], found once, by [replacement] of its length."""
    with open(path, "rb") as f:
        data = bytearray(f.read())
    assert len(pattern) == len(replacement)
    assert data.count(pattern) == 1, "pattern %r not found once" % (pattern,)
    at = data.index(pattern)
    data[at : at + len(pattern)] = replacement
    with open(path, "wb") as f:
        f.write(data)


def encode_sid(sid):
    """A DICT operand of [sid], as fontTools writes one of 108 to 1131."""
    v = sid - 108
    assert 0 <= v < 1024
    return bytes([247 + (v >> 8), v & 0xFF])


# ---- A name-keyed CFF ---------------------------------------------------------


def square_program(x, y, size, lead=()):
    return list(lead) + [x, y, "rmoveto", size, "hlineto", size, "vlineto", -size, "hlineto", "endchar"]


def cff_glyphs():
    """Each glyph's Type 2 program, its width (nominalWidthX 0, defaultWidthX
    500) first where it isn't 500."""
    pen = T2CharStringPen(600, None)
    pen.moveTo((256, 0))
    pen.curveTo((400, 0), (448, 100), (448, 192))
    pen.curveTo((448, 300), (400, 384), (256, 384))
    pen.curveTo((100, 384), (64, 300), (64, 192))
    pen.curveTo((64, 100), (100, 0), (256, 0))
    pen.closePath()
    pen.moveTo((256, 64))
    pen.curveTo((150, 64), (128, 120), (128, 192))
    pen.curveTo((128, 260), (150, 320), (256, 320))
    pen.curveTo((360, 320), (384, 260), (384, 192))
    pen.curveTo((384, 120), (360, 64), (256, 64))
    pen.closePath()
    e = pen.getCharString().program
    return {
        ".notdef": square_program(50, 0, 400),
        "A": square_program(100, 0, 500, [700]),
        "e": e,
        "acute": [200, 500, "rmoveto", 100, 100, "rlineto", -50, 0, "rlineto", "endchar"],
        # seac: width, adx, ady, bchar ('e', 101), achar ('acute', 194 in StandardEncoding).
        "eacute": [600, 0, 0, 101, 194, "endchar"],
        "frac": [450, 10.5, 20.25, "rmoveto", 100.75, 0, "rlineto", 0, 99.5, "rlineto", -0.125, -3, "rlineto",
                 "endchar"],
        "flexes": [800, 10, 100, "rmoveto",
                   50, 20, 50, 20, 50, 0, 50, -20, 50, -20, 50, 0, 50, "flex",
                   40, 30, 40, -30, 40, 40, 40, "hflex",
                   20, 20, 20, 20, 20, 20, 20, -20, 20, -20, 20, "flex1",
                   -30, -20, -30, -30, -30, -30, -30, -20, -30, "hflex1",
                   0, -100, "rlineto", "endchar"],
        "moves": [530, 7, 9, "rmoveto", 40, 1, "rmoveto", 100, "hlineto", 100, "vlineto", -100, "hlineto", "endchar"],
        "RbtGapNameMarker": square_program(60, 0, 300),
        "uni4E00": square_program(40, 300, 900, [1000]),
    }


CFF_WIDTHS = {".notdef": 500, "A": 700, "e": 600, "acute": 500, "eacute": 600, "frac": 450, "flexes": 800,
              "moves": 530, "RbtGapNameMarker": 500, "uni4E00": 1000}


def write_cff(path, family, glyphs, widths, cmap, top=None, gsubrs=None, bounds=True):
    order = list(glyphs)
    fb = FontBuilder(UPEM, isTTF=False)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap(cmap)
    char_strings = {name: T2CharString(program=[0, "endchar"]) for name in order}
    fb.setupCFF(family.replace(" ", ""), dict({"FullName": family}, **(top or {})), char_strings,
                {"defaultWidthX": 500, "nominalWidthX": 0, "BlueValues": [-10, 0, 500, 510], "StdVW": 80})
    cff_top = fb.font["CFF "].cff.topDictIndex[0]
    for name in order:
        cff_top.CharStrings[name].program = glyphs[name]
    if gsubrs:
        for program in gsubrs:
            cff_top.GlobalSubrs.append(T2CharString(program=program))
    finish(fb, order, family, widths)
    fb.font.recalcBBoxes = bounds  # the bombs' glyphs aren't drawn here: one fails to
    fb.save(path)


def write_cff_ops(path):
    glyphs = {".notdef": square_program(50, 0, 400), "A": square_program(100, 0, 500, [700])}
    write_cff(path, "RbtText CFF Ops", glyphs, {".notdef": 500, "A": 700}, {0x41: "A"},
              top={"PostScript": "/RbtTextPostScriptMarker true def", "UnderlinePosition": -1200})
    # UnderlinePosition (-1200: 28 FB 50, then 12 3) becomes a marked operand
    # (28 5A A5) of 12 63, and defaultWidthX (500: 248 136, then 20) the
    # marked operand 501 (248 137) of 22, each the same length. With no
    # defaultWidthX, .notdef's width reads 0; A carries its 700.
    patch(path, bytes([28, 0xFB, 0x50, 12, 3]), bytes([28, 0x5A, 0xA5, 12, 63]))
    patch(path, bytes([248, 136, 20]), bytes([248, 137, 22]))
    fix_checksums(path)


def bias(count):
    return 107 if count < 1240 else (1131 if count < 33900 else 32768)


def write_cff_bombs(path):
    # Global subroutines: 0 the moves' leaf (40 movetos), 1 the moves' middle
    # (40 calls of 0), 2 the long leaf (100 zero lines), 3 the long middle (100
    # calls of 2), 4 the lines' leaf (60 lines), 5 the lines' middle (30 calls
    # of 4), 6 the lines' top (30 calls of 5), so each lines glyph is 5 bytes.
    b = bias(7)
    gsubrs = [
        [200, 200, "rmoveto", -200, -200, "rmoveto"] * 20 + ["return"],
        [0 - b, "callgsubr"] * 40 + ["return"],
        [0, 0, "rlineto"] * 100 + ["return"],
        [2 - b, "callgsubr"] * 100 + ["return"],
        [1, 1, "rlineto"] * 60 + ["return"],
        [4 - b, "callgsubr"] * 30 + ["return"],
        [5 - b, "callgsubr"] * 30 + ["return"],
    ]
    glyphs = {
        ".notdef": square_program(50, 0, 400),
        "moves": [1 - b, "callgsubr"] * 40 + [10, 10, "rmoveto", 100, "hlineto", 100, "vlineto", -100, "hlineto",
                                               "endchar"],
        "long": [0, 0, "rmoveto"] + [3 - b, "callgsubr"] * 10 + ["endchar"],
        "broken": [0, 0, "rmoveto", 99 - b, "callgsubr", "endchar"],
    }
    for i in range(1000):
        glyphs["lines%04d" % i] = [0, 0, "rmoveto", 6 - b, "callgsubr", "endchar"]
    widths = {name: 500 for name in glyphs}
    write_cff(path, "RbtText CFF Bombs", glyphs, widths, {0x41: "moves"}, gsubrs=gsubrs, bounds=False)


def write_cff_bound(path):
    # Global subroutines: 0 far's leaf (240 lines), 1 left's leaf (100 curves).
    b = bias(2)
    tiny = 1 / 65536
    gsubrs = [
        ([tiny] * 48 + ["rlineto"]) * 10 + ["return"],
        [1, 1, 1, 1, 1, "rrcurveto"] * 100 + ["return"],
    ]
    glyphs = {
        ".notdef": square_program(50, 0, 400),
        "far": [20000, 20000, "rmoveto"] + [0 - b, "callgsubr"] * 40 + ["endchar"],
        "left": [10, 10, "rmoveto", 100, "hlineto"] + [1 - b, "callgsubr"] * 40 + ["endchar"],
        # seac: adx, ady, bchar (space, 32), achar (acute, 194 in StandardEncoding).
        "mark": [0, 0, 32, 194, "endchar"],
    }
    for i in range(1500):
        glyphs["g%04d" % i] = ["endchar"]
    glyphs["space"] = [20.5, "endchar"]
    glyphs["acute"] = [20.5, "endchar"]
    widths = {name: 500 for name in glyphs}
    write_cff(path, "RbtText CFF Bound", glyphs, widths, {0x41: "far"}, gsubrs=gsubrs, bounds=False)


def write_cff_seac(path):
    # seac: adx, ady, bchar (e, 101), achar (acute, 194 in StandardEncoding).
    seac = [0, 0, 101, 194, "endchar"]
    outlines = cff_glyphs()
    glyphs = {
        ".notdef": square_program(50, 0, 400),
        "called": [0 - bias(1), "callgsubr"],
        "after": seac + ["rlineto"],
        "plain": list(seac),
        "e": outlines["e"],
        "acute": outlines["acute"],
    }
    widths = {name: CFF_WIDTHS.get(name, 500) for name in glyphs}
    write_cff(path, "RbtText CFF Seac", glyphs, widths, {0x41: "called", 0x65: "e", 0xB4: "acute"}, gsubrs=[seac],
              bounds=False)


def write_cff2_var(path):
    order = [".notdef", "A"]
    fb = FontBuilder(UPEM, isTTF=False)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({0x41: "A"})
    char_strings = {}
    for name in order:
        pen = T2CharStringPen(None, None, CFF2=True)
        pen.moveTo((100, 0))
        pen.lineTo((500, 0))
        pen.lineTo((500, 400))
        pen.closePath()
        char_strings[name] = pen.getCharString()
    fb.setupCFF2(char_strings)
    fb.setupNameTable({"familyName": "RbtText CFF2 Var", "styleName": "Regular"})  # fvar names its axis here
    fb.setupFvar([("wght", 100, 400, 900, "Weight")], [])
    finish(fb, order, "RbtText CFF2 Var", {name: 600 for name in order})
    fb.save(path)


# ---- glyf --------------------------------------------------------------------------

GLYF_MARKER = b"RbtTrailingMarker"


def glyf_square(x, y, size):
    pen = TTGlyphPen(None)
    pen.moveTo((x, y))
    pen.lineTo((x, y + size))
    pen.lineTo((x + size, y + size))
    pen.lineTo((x + size, y))
    pen.closePath()
    return pen.glyph()


class AnyName:
    """A glyph set holding every name: the composites are built before the glyphs they name."""

    def __contains__(self, name):
        return True


def glyf_composite(components):
    pen = TTGlyphPen(AnyName(), handleOverflowingTransforms=False)
    for name, dx, dy in components:
        pen.addComponent(name, (1, 0, 0, 1, dx, dy))
    return pen.glyph()


def glyf_glyphs():
    glyphs = {".notdef": glyf_square(50, 0, 400), "A": glyf_square(100, 0, 500), "B": None, "C": None, "W": None,
              "Z": None, "X": None}
    glyphs["B"] = glyf_composite([("A", 10, 20)])
    glyphs["C"] = glyf_composite([("A", 30, 40)])
    glyphs["W"] = glyf_composite([("w%03d" % i, i, 0) for i in range(100)])
    glyphs["Z"] = glyf_composite([(".notdef", 0, 0), ("A", 600, 0)])
    glyphs["X"] = glyf_composite([("A", 0, 0)])
    for i in range(100):
        glyphs["w%03d" % i] = glyf_composite([("leaf0", 0, i), ("leaf1", i, 0)])
    glyphs["leaf0"] = glyf_square(0, 0, 10)
    glyphs["leaf1"] = glyf_square(20, 0, 10)
    return glyphs


def write_glyf(path, with_cff=False):
    from fontTools.ttLib.tables import ttProgram

    glyphs = glyf_glyphs()
    order = list(glyphs)
    if with_cff:
        order = [".notdef", "A"]
        glyphs = {name: glyphs[name] for name in order}
    fb = FontBuilder(UPEM, isTTF=True)
    fb.setupGlyphOrder(order)
    cmap = {0x41: "A", 0x42: "B", 0x43: "C", 0x57: "W", 0x5A: "Z", 0x58: "X"} if not with_cff else {0x41: "A"}
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(glyphs)
    glyf = fb.font["glyf"]
    program = ttProgram.Program()
    program.fromBytecode(b"\xb0\x01\x1d")  # PUSHB[0] 1, then a no-op's worth: POP
    glyf["A"].program = program
    if not with_cff:
        glyf["B"].program = program
        glyf["B"].components[-1].flags |= 0x0100
        for table in ("fpgm", "prep"):
            t = newTable(table)
            t.program = ttProgram.Program()
            t.program.fromBytecode(b"\xb0\x01\x1d")
            fb.font[table] = t
        cvt = newTable("cvt ")
        cvt.values = array.array("h", [0, 100])
        fb.font["cvt "] = cvt
        gasp = newTable("gasp")
        gasp.gaspRange = {0xFFFF: 15}
        fb.font["gasp"] = gasp
        from fontTools.feaLib.builder import addOpenTypeFeaturesFromString

        addOpenTypeFeaturesFromString(fb.font, "feature liga { sub A B by C; } liga; feature kern { pos A B -50; } kern; "
                                       "table GDEF { GlyphClassDef [A B C], , , ; } GDEF;")
        from fontTools.colorLib.builder import buildCOLR, buildCPAL

        fb.font["COLR"] = buildCOLR({"Z": [("A", 0)]})
        fb.font["CPAL"] = buildCPAL([[(1.0, 0.0, 0.0, 1.0)]])
        kern = newTable("kern")
        from fontTools.ttLib.tables._k_e_r_n import KernTable_format_0

        sub = KernTable_format_0()
        sub.version, sub.coverage, sub.format = 0, 1, 0
        sub.kernTable = {("A", "B"): -40}
        kern.version = 0
        kern.kernTables = [sub]
        fb.font["kern"] = kern
        zzzz = newTable("zzzz")
        zzzz.data = b"RbtUnknownTableMarker\0\0\0"
        fb.font["zzzz"] = zzzz
    widths = {name: 600 for name in order}
    finish(fb, order, "RbtText Glyf CFF" if with_cff else "RbtText Glyf", widths)
    fb.font["maxp"].maxStackElements = 8
    fb.font["maxp"].maxSizeOfInstructions = 3
    fb.font["maxp"].maxFunctionDefs = 1
    if with_cff:
        cff_order = order
        cb = FontBuilder(UPEM, isTTF=False)
        cb.setupGlyphOrder(cff_order)
        cb.setupCFF("RbtTextGlyfCFF", {}, {name: T2CharString(program=square_program(100, 0, 500)) for name in cff_order},
                    {})
        fb.font["CFF "] = cb.font["CFF "]
    fb.font.recalcBBoxes = False
    fb.save(path)
    if with_cff:
        return
    # The marker bytes inside B's and C's loca ranges, after their records
    # (and B's instructions), and X's component made past the glyph count.
    font = TTFont(path, recalcTimestamp=False)
    glyf = font["glyf"]
    count = len(font.getGlyphOrder())
    data_b = glyf["B"].compile(glyf) + GLYF_MARKER
    data_c = glyf["C"].compile(glyf) + GLYF_MARKER
    data_x = bytearray(glyf["X"].compile(glyf))
    struct.pack_into(">H", data_x, 12, count + 5)  # the first record's glyph id
    for name, data in (("B", data_b), ("C", data_c), ("X", bytes(data_x))):
        raw = GlyfGlyph(data + b"\0" * (-len(data) % 4))
        glyf.glyphs[name] = raw
    font.recalcBBoxes = False
    font["head"].indexToLocFormat = 1
    font.save(path)


def main():
    folder = sys.argv[1]
    write_cid(os.path.join(folder, "rbttext_subset_cid.otf"))
    write_cff(os.path.join(folder, "rbttext_subset_cff.otf"), "RbtText CFF Subset", cff_glyphs(), CFF_WIDTHS,
              {0x41: "A", 0x65: "e", 0xB4: "acute", 0xE9: "eacute", 0x4E00: "uni4E00"})
    write_cff_ops(os.path.join(folder, "rbttext_subset_cff_ops.otf"))
    write_cff_bombs(os.path.join(folder, "rbttext_subset_cff_bombs.otf"))
    write_cff_bound(os.path.join(folder, "rbttext_subset_cff_bound.otf"))
    write_cff_seac(os.path.join(folder, "rbttext_subset_cff_seac.otf"))
    write_cff2_var(os.path.join(folder, "rbttext_subset_cff2_var.otf"))
    write_glyf(os.path.join(folder, "rbttext_subset_glyf.ttf"))
    write_glyf(os.path.join(folder, "rbttext_subset_glyf_cff.ttf"), with_cff=True)


if __name__ == "__main__":
    main()
