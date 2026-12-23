"""Writes the fonts tests/rbttext_tests.c's outline tests read beside the
fonts it builds itself (card A111), 1,024 units an em:

  rbttext_test_cff.otf, rbttext_test_cff2.otf: CFF and CFF2 outlines, each
    a space, 'a' (a square of lines) and 'o' (two contours of cubics), the
    outer contours counter-clockwise, as CFF's are.
  rbttext_test_color.ttf: glyf outlines beside colour and bitmaps:
    'a' empty, with a COLR version 0 layer;
    'b' the square, with a COLR version 0 layer too;
    'c' empty, with a PNG in CBDT;
    'd' empty, with a COLR version 1 paint;
    'e' empty, with a PNG in sbix;
    'f' empty, with an sbix 'jpg ' (its bytes no JPEG: nothing decodes it).
  rbttext_test_cbdt.ttf: a space and 'c', a PNG in CBDT, and no outline
    table.

Run with fontTools 4.61.1, in its own virtual environment (NOTICE.md has the
wheel's name and SHA-256):
  python -I make_outline_fonts.py <folder>
"""

import io
import os
import struct
import sys
import zlib

from fontTools.colorLib.builder import buildCOLR, buildCPAL
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.t2CharStringPen import T2CharStringPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import newTable
from fontTools.ttLib.tables.sbixGlyph import Glyph as SbixGlyph
from fontTools.ttLib.tables.sbixStrike import Strike

UPEM = 1024


def finish(fb, order, family):
    fb.setupHorizontalMetrics({name: (512, 64) for name in order})
    fb.setupHorizontalHeader(ascent=768, descent=-256)
    fb.setupNameTable({"familyName": family, "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=768, sTypoDescender=-256, usWinAscent=768, usWinDescent=256)
    fb.setupPost()
    fb.updateHead(created=0, modified=0)  # not the clock, so each run writes the same bytes


# ---- CFF and CFF2 ------------------------------------------------------------


def draw_nothing(pen):
    pass


def draw_square(pen):
    pen.moveTo((64, 0))
    pen.lineTo((448, 0))
    pen.lineTo((448, 384))
    pen.lineTo((64, 384))
    pen.closePath()


def draw_o(pen):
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


CFF_GLYPHS = {".notdef": draw_nothing, "space": draw_nothing, "a": draw_square, "o": draw_o}


def write_cff(path, cff2):
    order = list(CFF_GLYPHS)
    fb = FontBuilder(UPEM, isTTF=False)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({0x20: "space", 0x61: "a", 0x6F: "o"})
    char_strings = {}
    for name, draw in CFF_GLYPHS.items():
        pen = T2CharStringPen(None if cff2 else 512, None, CFF2=cff2)
        draw(pen)
        char_strings[name] = pen.getCharString()
    if cff2:
        fb.setupCFF2(char_strings)
    else:
        fb.setupCFF("RbtTextCFF", {"FullName": "RbtText CFF"}, char_strings, {})
    finish(fb, order, "RbtText CFF2" if cff2 else "RbtText CFF")
    fb.save(path)


# ---- Colour and bitmaps ------------------------------------------------------


def png():
    """A 1 by 1 green RGBA PNG, its data stored, so no compressor's version
    changes the bytes."""

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    header = struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0)
    pixels = zlib.compress(b"\x00\x00\xff\x00\xff", 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", pixels) + chunk(b"IEND", b"")


# fontTools has no builder for CBDT and CBLC, so they are read from its XML.
LINE_METRICS = """<sbitLineMetrics direction="%s"><ascender value="1"/><descender value="0"/>
<widthMax value="1"/><caretSlopeNumerator value="0"/><caretSlopeDenominator value="0"/>
<caretOffset value="0"/><minOriginSB value="0"/><minAdvanceSB value="0"/><maxBeforeBL value="0"/>
<minAfterBL value="0"/><pad1 value="0"/><pad2 value="0"/></sbitLineMetrics>"""
CBDT_XML = """<?xml version="1.0" encoding="UTF-8"?>
<ttFont sfntVersion="\\x00\\x01\\x00\\x00" ttLibVersion="4.61">
<CBDT><header version="3.0"/><strikedata index="0"><cbdt_bitmap_format_17 name="{name}">
<SmallGlyphMetrics><height value="1"/><width value="1"/><BearingX value="0"/><BearingY value="1"/>
<Advance value="1"/></SmallGlyphMetrics><rawimagedata>{png}</rawimagedata>
</cbdt_bitmap_format_17></strikedata></CBDT>
<CBLC><header version="3.0"/><strike index="0"><bitmapSizeTable>{hori}{vert}<colorRef value="0"/>
<startGlyphIndex value="{glyph}"/><endGlyphIndex value="{glyph}"/><ppemX value="16"/>
<ppemY value="16"/><bitDepth value="32"/><flags value="1"/></bitmapSizeTable>
<eblc_index_sub_table_1 imageFormat="17" firstGlyphIndex="{glyph}" lastGlyphIndex="{glyph}">
<glyphLoc name="{name}"/></eblc_index_sub_table_1></strike></CBLC></ttFont>"""


def add_cbdt(fb, name):
    xml = CBDT_XML.format(
        name=name,
        glyph=fb.font.getGlyphID(name),
        png=png().hex(),
        hori=LINE_METRICS % "hori",
        vert=LINE_METRICS % "vert",
    )
    fb.font.importXML(io.StringIO(xml))


def tt_square():
    """The CFF square's points, clockwise, as TrueType's outer contours are."""
    pen = TTGlyphPen(None)
    pen.moveTo((64, 0))
    pen.lineTo((64, 384))
    pen.lineTo((448, 384))
    pen.lineTo((448, 0))
    pen.closePath()
    return pen.glyph()


def write_color(path):
    order = [".notdef", "a", "b", "c", "d", "e", "f", "layer"]
    fb = FontBuilder(UPEM, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({0x61 + i: name for i, name in enumerate("abcdef")})
    glyphs = {name: TTGlyphPen(None).glyph() for name in order}
    glyphs["b"] = tt_square()
    glyphs["layer"] = tt_square()
    fb.setupGlyf(glyphs)
    finish(fb, order, "RbtText colour")
    fb.font["CPAL"] = buildCPAL([[(0.0, 1.0, 0.0, 1.0)]])
    solid = {"Format": 2, "PaletteIndex": 0, "Alpha": 1.0}
    fb.font["COLR"] = buildCOLR(
        {
            "a": [("layer", 0)],
            "b": [("layer", 0)],
            "d": {"Format": 10, "Glyph": "layer", "Paint": solid},
        }
    )
    add_cbdt(fb, "c")
    sbix = newTable("sbix")
    strike = Strike(ppem=16, resolution=72)
    strike.glyphs["e"] = SbixGlyph(glyphName="e", graphicType="png ", imageData=png())
    strike.glyphs["f"] = SbixGlyph(glyphName="f", graphicType="jpg ", imageData=b"\xff\xd8\xff\xd9")
    sbix.strikes[16] = strike
    fb.font["sbix"] = sbix
    fb.save(path)


def write_cbdt(path):
    order = [".notdef", "space", "c"]
    fb = FontBuilder(UPEM, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({0x20: "space", 0x63: "c"})
    finish(fb, order, "RbtText CBDT")
    fb.setupMaxp()
    add_cbdt(fb, "c")
    fb.save(path)


def main(folder):
    write_cff(os.path.join(folder, "rbttext_test_cff.otf"), False)
    write_cff(os.path.join(folder, "rbttext_test_cff2.otf"), True)
    write_color(os.path.join(folder, "rbttext_test_color.ttf"))
    write_cbdt(os.path.join(folder, "rbttext_test_cbdt.ttf"))


if __name__ == "__main__":
    main(sys.argv[1])
