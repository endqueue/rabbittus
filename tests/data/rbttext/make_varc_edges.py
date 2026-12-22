"""Writes rbttext_varc_edges.ttf: a font whose one VARC glyph draws a glyf
leaf of 1,000 edges 4,000 times (card A106's test of HarfBuzz's live
budget, tests/rbttext_tests.c's test_edges_varc).

  'b' (U+0062): the leaf, one contour of 1,000 points, each edge a line
               (a sawtooth along the top of a bar): 1,000 edges.
  'a' (U+0061): an empty glyf glyph that VARC draws as 4,000 components,
               each the leaf untransformed: 4,000,000 edges.

Run with fontTools 4.61.1, in its own virtual environment:
  python3 -m venv /tmp/venv && /tmp/venv/bin/pip install fonttools==4.61.1
  /tmp/venv/bin/python -I make_varc_edges.py rbttext_varc_edges.ttf
"""

import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import newTable
from fontTools.ttLib.tables import otTables

LEAF_POINTS = 1000  # one contour: as many edges as points
COMPONENTS = 4000


def leaf_glyph():
    pen = TTGlyphPen(None)
    teeth = LEAF_POINTS - 2
    pen.moveTo((0, 0))
    for i in range(1, teeth):
        pen.lineTo((i, 400 + (i % 2) * 20))
    pen.lineTo((teeth, 0))
    pen.lineTo((teeth // 2, -50))
    pen.closePath()
    return pen.glyph()


def main(path):
    order = [".notdef", "a", "b"]
    fb = FontBuilder(1000, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({0x61: "a", 0x62: "b"})
    empty = TTGlyphPen(None).glyph()
    fb.setupGlyf({".notdef": empty, "a": TTGlyphPen(None).glyph(), "b": leaf_glyph()})
    fb.setupHorizontalMetrics({name: (1000, 0) for name in order})
    fb.setupHorizontalHeader(ascent=800, descent=-200)
    fb.setupNameTable({"familyName": "RbtText VARC edges", "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
    fb.setupPost()

    varc = otTables.VARC()
    varc.Version = 0x00010000
    coverage = otTables.Coverage()
    coverage.glyphs = ["a"]
    varc.Coverage = coverage
    varc.MultiVarStore = None
    varc.ConditionList = None
    varc.AxisIndicesList = None
    composite = otTables.VarCompositeGlyph()
    for _ in range(COMPONENTS):
        component = otTables.VarComponent()
        component.glyphName = "b"
        composite.components.append(component)
    glyphs = otTables.VarCompositeGlyphs()
    glyphs.VarCompositeGlyph = [composite]
    varc.VarCompositeGlyphs = glyphs
    table = newTable("VARC")
    table.table = varc
    fb.font["VARC"] = table
    fb.save(path)


if __name__ == "__main__":
    main(sys.argv[1])
