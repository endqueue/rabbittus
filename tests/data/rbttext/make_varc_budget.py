"""Writes the three VARC fonts the outline tests read (card A111,
tests/rbttext_tests.c and rbttext_allocfail_tests.c), 1,024 units an em:

  rbttext_varc_budget.ttf: 'a' draws 'm' 64 times, 'm' the leaf 'b' 64
    times: 4,096 leaves, under HarfBuzz's 16,384 component visits. The leaf
    is a glyf composite of 300 empty components, each about 20 units of
    HarfBuzz's budget and nothing drawn, then a square: about 24 million units
    in all, over its 2^24 a glyph, so the budget runs out after about 17,000
    segments. (One-point contours, the first idea, each draw a line of no
    length: 9,006 segments a leaf.)
  rbttext_varc_huge.ttf: 'a' draws 60 nested components, each scaling the
    next by 8, over a square of 30,000 units: points past a float's range.
  rbttext_varc_leaves.ttf: 'a' draws two leaves of different sizes, a
    square, then through 'm' a bar of 40 points, drawn only where axis
    LATE_AXIS is set, as 'a' sets it for 'm'. HarfBuzz keeps the first axes
    of a component on its stack and allocates for one this far on each draw,
    so an allocation failing in one draw leaves the bar out of that one, the
    square drawn. The square's axes are the bar's too, so HarfBuzz's kept
    lists of them are made before anything is drawn. No fvar: the axis exists
    only here.

Run with fontTools 4.61.1, in its own virtual environment (NOTICE.md has the
wheel's name and SHA-256):
  python -I make_varc_budget.py <folder>
"""

import os
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import newTable
from fontTools.ttLib.tables import otTables
from fontTools.ttLib.tables.otTables import VarComponentFlags

UPEM = 1024
EMPTY_COMPONENTS = 300
REFERENCES = 64
NESTED = 60
SCALE = 8.0
HUGE_SIDE = 30000
BAR_POINTS = 40
LATE_AXIS = 80  # past the 64 HarfBuzz holds on its stack


def empty():
    return TTGlyphPen(None).glyph()


def budget_leaf():
    pen = TTGlyphPen({"empty": empty(), "square": None})
    for _ in range(EMPTY_COMPONENTS):
        pen.addComponent("empty", (1, 0, 0, 1, 0, 0))
    pen.addComponent("square", (1, 0, 0, 1, 0, 0))
    return pen.glyph()


def leaf(points):
    pen = TTGlyphPen(None)
    pen.moveTo(points[0])
    for point in points[1:]:
        pen.lineTo(point)
    pen.closePath()
    return pen.glyph()


def component(name, scale=None):
    made = otTables.VarComponent()
    made.glyphName = name
    if scale is not None:
        made.flags = VarComponentFlags.HAVE_SCALE_X | VarComponentFlags.HAVE_SCALE_Y
        made.transform.scaleX = scale
        made.transform.scaleY = scale
    return made


def at_axis(made, value):
    made.flags |= VarComponentFlags.HAVE_AXES
    made.axisIndicesIndex = 0
    made.axisValues = (value,)
    return made


def write(path, family, glyphs, metrics, composites, axis=False):
    """[composites]: each VARC glyph's components, in glyph order; [axis]:
    axis list 0 is LATE_AXIS, and condition 0 that it is set."""
    order = list(glyphs)
    fb = FontBuilder(UPEM, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({0x61: "a"})
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics({name: metrics for name in order})
    fb.setupHorizontalHeader(ascent=768, descent=-256)
    fb.setupNameTable({"familyName": family, "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=768, sTypoDescender=-256, usWinAscent=768, usWinDescent=256)
    fb.setupPost()
    fb.updateHead(created=0, modified=0)  # not the clock, so each run writes the same bytes

    varc = otTables.VARC()
    varc.Version = 0x00010000
    varc.Coverage = otTables.Coverage()
    varc.Coverage.glyphs = list(composites)
    varc.MultiVarStore = None
    varc.ConditionList = None
    varc.AxisIndicesList = None
    if axis:
        condition = otTables.ConditionTable()
        condition.Format = 1
        condition.AxisIndex = LATE_AXIS
        condition.FilterRangeMinValue = 0.5
        condition.FilterRangeMaxValue = 1.0
        varc.ConditionList = otTables.ConditionList()
        varc.ConditionList.ConditionTable = [condition]
        varc.ConditionList.ConditionCount = 1
        varc.AxisIndicesList = otTables.AxisIndicesList()
        varc.AxisIndicesList.Item = [(LATE_AXIS,)]
    varc.VarCompositeGlyphs = otTables.VarCompositeGlyphs()
    varc.VarCompositeGlyphs.VarCompositeGlyph = []
    for components in composites.values():
        composite = otTables.VarCompositeGlyph()
        composite.components.extend(components)
        varc.VarCompositeGlyphs.VarCompositeGlyph.append(composite)
    table = newTable("VARC")
    table.table = varc
    fb.font["VARC"] = table
    fb.save(path)


def main(folder):
    square = leaf([(64, 0), (64, 384), (448, 384), (448, 0)])
    write(
        os.path.join(folder, "rbttext_varc_budget.ttf"),
        "RbtText VARC budget",
        {".notdef": empty(), "a": empty(), "m": empty(), "b": budget_leaf(), "empty": empty(), "square": square},
        (512, 64),
        {
            "a": [component("m") for _ in range(REFERENCES)],
            "m": [component("b") for _ in range(REFERENCES)],
        },
    )
    glyphs = {".notdef": empty(), "a": empty()}
    composites = {"a": [component("n%d" % (NESTED - 1), SCALE)]}
    for i in range(NESTED - 1, 0, -1):
        glyphs["n%d" % i] = empty()
        composites["n%d" % i] = [component("n%d" % (i - 1), SCALE)]
    glyphs["n0"] = leaf([(0, 0), (0, HUGE_SIDE), (HUGE_SIDE, HUGE_SIDE), (HUGE_SIDE, 0)])
    write(os.path.join(folder, "rbttext_varc_huge.ttf"), "RbtText VARC huge", glyphs, (512, 0), composites)
    top = [(64 + 10 * i, 500 + 20 * (i % 2)) for i in range(BAR_POINTS - 2)]
    bar = leaf([(64, 450)] + top + [(top[-1][0], 450)])
    first = at_axis(component("square"), 0.0)
    second = at_axis(component("m"), 1.0)
    where_set = component("bar")
    where_set.flags |= VarComponentFlags.HAVE_CONDITION
    where_set.conditionIndex = 0
    write(
        os.path.join(folder, "rbttext_varc_leaves.ttf"),
        "RbtText VARC leaves",
        {".notdef": empty(), "a": empty(), "m": empty(), "square": square, "bar": bar},
        (512, 64),
        {"a": [first, second], "m": [where_set]},
        axis=True,
    )


if __name__ == "__main__":
    main(sys.argv[1])
