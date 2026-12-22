#include "rbttext_internal.hpp"
#include <algorithm>
#include <math.h>
#include <string.h>
#include <utility>

// The CAD single-stroke formats (RBTTEXT_TODO.md item 4, card A20): LFF,
// LibreCAD's text format, and SHX, AutoCAD's compiled shapes. Each reader
// fills an rbttext_stroke_font (em units, y up) that rbttext.cpp turns into a
// stroke face as it does a Hershey font's.
//
// What they compute must be the same bits everywhere (as the rest of a
// stroke face is): arcs are cut by halving, with square roots only, which
// IEEE rounds exactly; the one place a sine is needed (an SHX fractional
// arc's ends) uses a series here, not the platform's library; numbers are
// parsed here, not by strtod, which follows the locale.

static const int MAX_ARC_DEPTH = 16; // halvings of one arc, a design bound

// ---- Building polylines -----------------------------------------------------------

namespace
{
// Where the SHX reader is, for its caps' messages: the shape whose glyph
// runs, and the subshape running in it when nesting is above 0.
struct shx_where_t
{
    uint32_t glyph = 0;
    uint32_t shape = 0;
    int nesting = 0;
};

struct pen_t
{
    rbttext_stroke_font *font;
    double to_em;         // file units to em
    double tolerance;     // in file units
    uint32_t line_start;  // the open polyline's first point, or UINT32_MAX
    RBTTEXT_ERROR *error;
    uint64_t max_points;  // the caller's cap on the font's points
    // For the cap's message (RBT_RESULT_LIMIT): LFF's line read, or SHX's
    // place; one of them set.
    const uint32_t *line;
    const shx_where_t *shx;
    RBT_RESULT failed = RBT_RESULT_OK;
};
} // namespace

// Whether one more point may be stored; sets the failure if not.
static bool pen_room(pen_t &pen)
{
    if (pen.font->points.count < pen.max_points)
        return true;
    if (pen.shx && pen.shx->nesting > 0)
        pen.failed = rbttext_fail(pen.error, RBT_RESULT_LIMIT,
                                 "shape %u: the font holds more than its max_points of %u points, in subshape %u",
                                 pen.shx->glyph, (unsigned)pen.max_points, pen.shx->shape);
    else if (pen.shx)
        pen.failed = rbttext_fail(pen.error, RBT_RESULT_LIMIT, "shape %u: the font holds more than its max_points of %u points",
                                 pen.shx->glyph, (unsigned)pen.max_points);
    else
        pen.failed = rbttext_fail(pen.error, RBT_RESULT_LIMIT, "line %u: the font holds more than its max_points of %u points",
                                 *pen.line, (unsigned)pen.max_points);
    return false;
}

static bool pen_point(pen_t &pen, double x, double y)
{
    if (pen.failed)
        return false;
    if (!pen_room(pen))
        return false;
    RbtVec2 p;
    p.x = (float)(x * pen.to_em);
    p.y = (float)(y * pen.to_em);
    if (pen.font->points.push(p) != EQ_SUCCESS)
    {
        pen.failed = rbttext_out_of_memory(pen.error, "reading the font");
        return false;
    }
    return true;
}

// Ends the open polyline; one of a single point becomes a zero-length line,
// so a dot still draws (as Hershey's).
static bool pen_end(pen_t &pen)
{
    if (pen.line_start == UINT32_MAX || pen.failed)
    {
        pen.line_start = UINT32_MAX;
        return !pen.failed;
    }
    uint32_t count = (uint32_t)pen.font->points.count - pen.line_start;
    if (count == 1)
    {
        if (!pen_room(pen))
            return false;
        RbtVec2 dot = pen.font->points[pen.line_start];
        if (pen.font->points.push(dot) != EQ_SUCCESS)
        {
            pen.failed = rbttext_out_of_memory(pen.error, "reading the font");
            return false;
        }
        count = 2;
    }
    RBTTEXT_STROKE_POLYLINE line = {pen.line_start, count};
    pen.line_start = UINT32_MAX;
    if (pen.font->polylines.push(line) != EQ_SUCCESS)
    {
        pen.failed = rbttext_out_of_memory(pen.error, "reading the font");
        return false;
    }
    return true;
}

// Starts a polyline at (x, y) unless one is open.
static bool pen_start(pen_t &pen, double x, double y)
{
    if (pen.line_start != UINT32_MAX)
        return true;
    pen.line_start = (uint32_t)pen.font->points.count;
    return pen_point(pen, x, y);
}

// The arc from (ax, ay) to (bx, by) of bulge k (the tangent of a quarter of
// its angle, positive anticlockwise), as points past the first: halved
// until its sagitta is within the tolerance. The arc's midpoint is the
// chord's, moved out by the sagitta k c / 2 to the chord's right; each half
// has bulge k / (1 + sqrt(1 + k^2)).
static bool pen_arc(pen_t &pen, double ax, double ay, double bx, double by, double k, int depth)
{
    const double dx = bx - ax, dy = by - ay;
    const double chord = sqrt(dx * dx + dy * dy);
    const double sagitta = k * chord / 2.0;
    if (depth >= MAX_ARC_DEPTH || chord == 0.0 || fabs(sagitta) <= pen.tolerance)
        return pen_point(pen, bx, by);
    const double mx = (ax + bx) / 2.0 + dy / chord * sagitta;
    const double my = (ay + by) / 2.0 - dx / chord * sagitta;
    const double half = k / (1.0 + sqrt(1.0 + k * k));
    return pen_arc(pen, ax, ay, mx, my, half, depth + 1) && pen_arc(pen, mx, my, bx, by, half, depth + 1);
}

// ---- Numbers ----------------------------------------------------------------------

// A decimal number at [*at], [+-]digits[.digits][e[+-]digits], moving [*at]
// past it: the mantissa's first 19 digits times a power of ten, each step
// one IEEE operation, so the same bits everywhere. False if there is none.
static bool parse_number(const char *text, size_t size, size_t *at, double *out)
{
    static const double powers[23] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                       1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    size_t i = *at;
    while (i < size && (text[i] == ' ' || text[i] == '\t'))
        i++;
    bool negative = false;
    if (i < size && (text[i] == '-' || text[i] == '+'))
        negative = text[i++] == '-';
    uint64_t mantissa = 0;
    int digits = 0, exponent = 0;
    bool any = false;
    while (i < size && text[i] >= '0' && text[i] <= '9')
    {
        if (digits < 19)
            mantissa = mantissa * 10 + (uint64_t)(text[i] - '0'), digits += mantissa != 0;
        else
            exponent++;
        any = true;
        i++;
    }
    if (i < size && text[i] == '.')
    {
        i++;
        while (i < size && text[i] >= '0' && text[i] <= '9')
        {
            if (digits < 19)
            {
                mantissa = mantissa * 10 + (uint64_t)(text[i] - '0');
                digits += mantissa != 0;
                exponent--;
            }
            any = true;
            i++;
        }
    }
    if (!any)
        return false;
    if (i < size && (text[i] == 'e' || text[i] == 'E'))
    {
        size_t e = i + 1;
        bool e_negative = false;
        if (e < size && (text[e] == '-' || text[e] == '+'))
            e_negative = text[e++] == '-';
        int value = 0;
        bool e_any = false;
        while (e < size && text[e] >= '0' && text[e] <= '9')
        {
            if (value < 10000)
                value = value * 10 + (text[e] - '0');
            e_any = true;
            e++;
        }
        if (e_any)
        {
            exponent += e_negative ? -value : value;
            i = e;
        }
    }
    double v = (double)mantissa;
    while (exponent > 22)
        v *= 1e22, exponent -= 22;
    while (exponent < -22)
        v /= 1e22, exponent += 22;
    v = exponent >= 0 ? v * powers[exponent] : v / powers[-exponent];
    *out = negative ? -v : v;
    *at = i;
    return true;
}

static bool parse_hex(const char *text, size_t size, size_t *at, uint32_t *out)
{
    size_t i = *at;
    uint32_t value = 0;
    bool any = false;
    while (i < size)
    {
        char c = text[i];
        uint32_t digit;
        if (c >= '0' && c <= '9')
            digit = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
            digit = (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            digit = (uint32_t)(c - 'A' + 10);
        else
            break;
        if (value > 0x10FFFFu)
            return false;
        value = value * 16 + digit;
        any = true;
        i++;
    }
    if (!any || value > 0x10FFFFu)
        return false;
    *out = value;
    *at = i;
    return true;
}

// ---- LFF ------------------------------------------------------------------------

// A header line's value for [key] ("# Key: value"), if it is that key's.
static bool header_value(const char *line, size_t size, const char *key, double *out)
{
    size_t i = 1;
    while (i < size && (line[i] == ' ' || line[i] == '\t'))
        i++;
    const size_t key_size = strlen(key);
    if (size - i < key_size || memcmp(line + i, key, key_size) != 0)
        return false;
    i += key_size;
    while (i < size && (line[i] == ' ' || line[i] == '\t'))
        i++;
    if (i >= size || line[i] != ':')
        return false;
    i++;
    double v;
    if (!parse_number(line, size, &i, &v) || !isfinite(v))
        return false;
    *out = v;
    return true;
}

// The widest advance an LFF glyph may have, in ems: TrueType's widest (a
// 16-bit advance at one unit per em). Past it a layout's positions overflow
// a float at an ordinary em size, so a font that asks for more is refused.
static const float RBTTEXT_LFF_MAX_ADVANCE_EMS = 65536.0f;

namespace
{
// What a read LFF glyph keeps for the glyphs that refer to it, beside the
// font's glyphs, one for one.
struct lff_glyph_t
{
    double right;    // its rightmost x, in file units
    uint32_t points; // its points, every reference's copies included
};

// The glyphs read so far by codepoint, for a duplicate and a reference's
// lookup: open addressing over glyph indices + 1 (0 an empty slot), grown by
// doubling with the glyphs read so it is never more than half full, so
// memory follows the file's glyphs, never the cap.
struct lff_index_t
{
    eq::array<uint32_t> slots; // a power of two long, or empty
    uint32_t count = 0;
};
} // namespace

static uint32_t lff_home(uint32_t codepoint, size_t slot_count)
{
    return (uint32_t)(((uint64_t)codepoint * 0x9E3779B97F4A7C15ull) >> 32) & (uint32_t)(slot_count - 1);
}

// The glyph of [codepoint] in [font], or UINT32_MAX.
static uint32_t lff_find(const lff_index_t &index, const rbttext_stroke_font &font, uint32_t codepoint)
{
    if (index.count == 0)
        return UINT32_MAX;
    const size_t mask = index.slots.count - 1;
    for (size_t i = lff_home(codepoint, index.slots.count);; i = (i + 1) & mask)
    {
        const uint32_t slot = index.slots[i];
        if (slot == 0)
            return UINT32_MAX;
        if (font.glyphs[slot - 1].codepoint == codepoint)
            return slot - 1;
    }
}

static void lff_place(lff_index_t &index, const rbttext_stroke_font &font, uint32_t glyph)
{
    const size_t mask = index.slots.count - 1;
    size_t i = lff_home(font.glyphs[glyph].codepoint, index.slots.count);
    while (index.slots[i] != 0)
        i = (i + 1) & mask;
    index.slots[i] = glyph + 1;
}

// Adds [font]'s glyph [glyph], not in the index yet; false if out of memory.
static bool lff_add(lff_index_t &index, const rbttext_stroke_font &font, uint32_t glyph)
{
    if (((size_t)index.count + 1) * 2 > index.slots.count)
    {
        const size_t grown = index.slots.count ? index.slots.count * 2 : 16;
        eq::array<uint32_t> old = std::move(index.slots);
        index.slots = eq::array<uint32_t>();
        if (index.slots.resize(grown) != EQ_SUCCESS)
        {
            index.slots = std::move(old);
            return false;
        }
        for (uint32_t slot : old)
            if (slot != 0)
                lff_place(index, font, slot - 1);
    }
    lff_place(index, font, glyph);
    index.count++;
    return true;
}

RBT_RESULT rbttext_read_lff(const RBTTEXT_LFF_FACE_DESC &d, rbttext_stroke_font &font, RBTTEXT_ERROR *error)
{
    const char *text = (const char *)d.data;
    const size_t size = (size_t)d.data_size;
    // The format's own defaults, LibreCAD's, where a header leaves them out.
    double letter_spacing = 3.0, word_spacing = 6.75;
    uint32_t line_number = 0;
    pen_t pen{&font,       1.0 / (double)d.units_per_em, (double)d.arc_tolerance * (double)d.units_per_em,
              UINT32_MAX,  error,                        d.max_points,
              &line_number, nullptr};
    bool in_glyph = false;
    bool have_space = false;
    RBTTEXT_STROKE_GLYPH glyph = {};
    double right = 0.0; // the open glyph's rightmost x, in file units
    bool any_point = false;
    uint64_t glyph_first_point = 0; // the open glyph's first point
    eq::array<lff_glyph_t> read;    // each glyph's, for references
    lff_index_t index;

    auto close_glyph = [&]() -> RBT_RESULT {
        if (!in_glyph)
            return RBT_RESULT_OK;
        in_glyph = false;
        glyph.polyline_count = (uint32_t)font.polylines.count - glyph.first_polyline;
        double advance = glyph.codepoint == 0x20 ? word_spacing : (any_point ? right : 0.0) + letter_spacing;
        if (advance < 0.0)
            advance = 0.0;
        glyph.advance = (float)(advance / (double)d.units_per_em);
        if (!(glyph.advance <= RBTTEXT_LFF_MAX_ADVANCE_EMS))
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a glyph's advance is out of range", line_number);
        const lff_glyph_t kept = {any_point ? right : 0.0, (uint32_t)(font.points.count - glyph_first_point)};
        if (font.glyphs.push(glyph) != EQ_SUCCESS || read.push(kept) != EQ_SUCCESS)
            return rbttext_out_of_memory(error, "reading the LFF font");
        if (!lff_add(index, font, (uint32_t)font.glyphs.count - 1))
            return rbttext_out_of_memory(error, "reading the LFF font");
        return RBT_RESULT_OK;
    };

    size_t at = 0;
    while (at < size)
    {
        size_t end = at;
        while (end < size && text[end] != '\n')
            end++;
        size_t line_end = end;
        if (line_end > at && text[line_end - 1] == '\r')
            line_end--;
        const char *line = text + at;
        const size_t length = line_end - at;
        at = end < size ? end + 1 : end;
        line_number++;

        size_t first = 0;
        while (first < length && (line[first] == ' ' || line[first] == '\t'))
            first++;
        if (first == length)
        {
            if (RBT_RESULT result = close_glyph())
                return result;
            continue;
        }
        if (line[first] == '#')
        {
            if (!in_glyph)
            {
                double v;
                if (header_value(line + first, length - first, "LetterSpacing", &v))
                    letter_spacing = v;
                else if (header_value(line + first, length - first, "WordSpacing", &v))
                    word_spacing = v;
            }
            continue;
        }
        if (line[first] == '[')
        {
            if (RBT_RESULT result = close_glyph())
                return result;
            size_t i = first + 1;
            if (i < length && line[i] == '#')
                i++;
            uint32_t codepoint;
            if (!parse_hex(line, length, &i, &codepoint) || i >= length || line[i] != ']')
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a glyph's codepoint isn't [hhhh]",
                                   line_number);
            if (!rbttext_is_valid_codepoint(codepoint))
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: 0x%X is not a codepoint", line_number,
                                   codepoint);
            if (font.glyphs.count >= d.max_glyphs)
                return rbttext_fail(error, RBT_RESULT_LIMIT, "line %u: glyph U+%04X is over its max_glyphs of %u",
                                   line_number, codepoint, d.max_glyphs);
            if (lff_find(index, font, codepoint) != UINT32_MAX)
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: U+%04X is in the font twice",
                                   line_number, codepoint);
            have_space = have_space || codepoint == 0x20;
            glyph = {};
            glyph.codepoint = codepoint;
            glyph.first_polyline = (uint32_t)font.polylines.count;
            glyph_first_point = font.points.count;
            right = 0.0;
            any_point = false;
            in_glyph = true;
            continue;
        }
        if (!in_glyph)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: strokes outside a glyph", line_number);
        if (line[first] == 'C' || line[first] == 'c')
        {
            size_t i = first + 1;
            uint32_t codepoint;
            if (!parse_hex(line, length, &i, &codepoint))
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a reference isn't Chhhh", line_number);
            const uint32_t found = lff_find(index, font, codepoint);
            if (found == UINT32_MAX)
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT,
                                   "line %u: U+%04X is referred to before it is read", line_number, codepoint);
            // Every point the reference copies, counted before any is.
            if ((uint64_t)font.points.count + read[found].points > d.max_points)
                return rbttext_fail(error, RBT_RESULT_LIMIT, "line %u: the font holds more than its max_points of %u points",
                                   line_number, d.max_points);
            // Its polylines, copied: they index points of their own.
            const RBTTEXT_STROKE_GLYPH source = font.glyphs[found];
            for (uint32_t p = 0; p < source.polyline_count; p++)
            {
                const RBTTEXT_STROKE_POLYLINE from = font.polylines[source.first_polyline + p];
                RBTTEXT_STROKE_POLYLINE copy = {(uint32_t)font.points.count, from.point_count};
                for (uint32_t q = 0; q < from.point_count; q++)
                {
                    RbtVec2 point = font.points[from.first_point + q];
                    if (font.points.push(point) != EQ_SUCCESS)
                        return rbttext_out_of_memory(error, "reading the LFF font");
                }
                if (font.polylines.push(copy) != EQ_SUCCESS)
                    return rbttext_out_of_memory(error, "reading the LFF font");
            }
            if (source.polyline_count && (!any_point || read[found].right > right))
                right = read[found].right;
            any_point = any_point || source.polyline_count;
            continue;
        }
        // A polyline: vertices "x,y" or "x,y,Ab", separated by ';'.
        size_t i = first;
        bool have_last = false;
        double last_x = 0.0, last_y = 0.0;
        while (i < length)
        {
            double x, y, bulge = 0.0;
            bool arc = false;
            if (!parse_number(line, length, &i, &x))
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a vertex isn't x,y", line_number);
            while (i < length && line[i] == ' ')
                i++;
            if (i >= length || line[i] != ',')
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a vertex isn't x,y", line_number);
            i++;
            if (!parse_number(line, length, &i, &y))
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a vertex isn't x,y", line_number);
            while (i < length && line[i] == ' ')
                i++;
            if (i < length && line[i] == ',')
            {
                i++;
                while (i < length && line[i] == ' ')
                    i++;
                if (i >= length || (line[i] != 'A' && line[i] != 'a'))
                    return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a vertex's third field isn't Ab",
                                       line_number);
                i++;
                if (!parse_number(line, length, &i, &bulge))
                    return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: an arc's bulge isn't a number",
                                       line_number);
                arc = true;
            }
            const double limit = 1e6;
            if (!(fabs(x) <= limit) || !(fabs(y) <= limit) || !(fabs(bulge) <= limit))
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: a value is out of range", line_number);
            if (!have_last)
            {
                if (!pen_start(pen, x, y))
                    return pen.failed;
            }
            else if (arc && bulge != 0.0)
            {
                if (!pen_arc(pen, last_x, last_y, x, y, bulge, 0))
                    return pen.failed;
            }
            else if (!pen_point(pen, x, y))
                return pen.failed;
            if (!any_point || x > right)
                right = x;
            any_point = true;
            have_last = true;
            last_x = x;
            last_y = y;
            while (i < length && line[i] == ' ')
                i++;
            if (i < length && line[i] == ';')
                i++;
            else if (i < length)
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "line %u: vertices aren't separated by ';'",
                                   line_number);
        }
        if (!pen_end(pen))
            return pen.failed;
    }
    if (RBT_RESULT result = close_glyph())
        return result;
    if (font.glyphs.count == 0)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the text holds no LFF glyph");
    // LibreCAD's fonts leave the space out: it advances by the word spacing.
    if (!have_space)
    {
        RBTTEXT_STROKE_GLYPH space = {};
        space.codepoint = 0x20;
        space.first_polyline = (uint32_t)font.polylines.count;
        space.advance = (float)((word_spacing < 0.0 ? 0.0 : word_spacing) / (double)d.units_per_em);
        if (!(space.advance <= RBTTEXT_LFF_MAX_ADVANCE_EMS))
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the word spacing is out of range");
        if (font.glyphs.push(space) != EQ_SUCCESS)
            return rbttext_out_of_memory(error, "reading the LFF font");
    }
    return RBT_RESULT_OK;
}

// ---- SHX ---------------------------------------------------------------------------

// The format's own bounds: shape numbers are 16 bits, and subshapes nest
// and the position stack holds only so far. What a file may cost beyond
// them is the caller's caps (the desc's max_glyphs, max_points and
// max_steps; card A105).
static const uint32_t SHX_MAX_SHAPES = 65536;
static const int SHX_MAX_NESTING = 8;
static const int SHX_STACK_SIZE = 16;

namespace
{
// A shape's definition: where its commands are in the file.
struct shape_t
{
    uint32_t number;
    uint32_t offset; // its commands, past its name
    uint32_t size;
};

struct shx_t
{
    const uint8_t *data;
    uint32_t size;
    bool unifont = false;
    uint32_t max_steps = 0;    // the caller's, a glyph's; UINT32_MAX never compared
    eq::array<shape_t> shapes;
    eq::array<uint32_t> index; // shape number to shapes' index, or UINT32_MAX
};

// A shape that draws a codepoint: one of the face's glyphs, in file order.
struct glyph_shape_t
{
    uint32_t codepoint;
    uint32_t order; // among the glyphs
    uint32_t number;
};

struct turtle_t
{
    double x = 0.0, y = 0.0;
    double scale = 1.0;
    bool down = true;
    double stack_x[SHX_STACK_SIZE];
    double stack_y[SHX_STACK_SIZE];
    int depth = 0;       // pushed
    uint64_t steps = 0;  // the glyph's, so no count wraps
    shx_where_t where;
};
} // namespace

// sin and cos of [r] radians, |r| up to a little past pi/4, by series:
// error far under a float's, the same on every platform.
static void sin_cos(double r, double *s, double *c)
{
    const double r2 = r * r;
    double sine = 0.0, cosine = 0.0, term_s = r, term_c = 1.0;
    for (int n = 0; n < 12; n++)
    {
        sine += term_s;
        cosine += term_c;
        term_s *= -r2 / (double)((2 * n + 2) * (2 * n + 3));
        term_c *= -r2 / (double)((2 * n + 1) * (2 * n + 2));
    }
    *s = sine;
    *c = cosine;
}

// The point at [degrees] on a unit circle: its octant's corner turned by
// the rest, so the series sees under 45 degrees.
static void unit_point(double degrees, double *x, double *y)
{
    const double h = sqrt(0.5);
    double octant = floor(degrees / 45.0);
    double rest = degrees - octant * 45.0;
    int k = (int)fmod(fmod(octant, 8.0) + 8.0, 8.0);
    const double base_c[8] = {1.0, h, 0.0, -h, -1.0, -h, 0.0, h};
    const double base_s[8] = {0.0, h, 1.0, h, 0.0, -h, -1.0, -h};
    double s, c;
    sin_cos(rest * (3.14159265358979323846 / 180.0), &s, &c);
    *x = base_c[k] * c - base_s[k] * s;
    *y = base_s[k] * c + base_c[k] * s;
}

// The 16 directions of a vector byte's low nibble.
static const double s_directions[16][2] = {{1, 0},  {1, 0.5},   {1, 1},   {0.5, 1},  {0, 1},  {-0.5, 1},
                                            {-1, 1}, {-1, 0.5},  {-1, 0},  {-1, -0.5}, {-1, -1}, {-0.5, -1},
                                            {0, -1}, {0.5, -1},  {1, -1},  {1, -0.5}};

static bool shx_move(pen_t &pen, turtle_t &t, double dx, double dy)
{
    const double x = t.x + dx, y = t.y + dy;
    if (t.down)
    {
        if (!pen_start(pen, t.x, t.y) || !pen_point(pen, x, y))
            return false;
    }
    t.x = x;
    t.y = y;
    return true;
}

// An arc of bulge [k] from the turtle to (dx, dy) from it.
static bool shx_arc(pen_t &pen, turtle_t &t, double dx, double dy, double k)
{
    const double x = t.x + dx, y = t.y + dy;
    if (t.down)
    {
        if (!pen_start(pen, t.x, t.y) || !pen_arc(pen, t.x, t.y, x, y, k, 0))
            return false;
    }
    t.x = x;
    t.y = y;
    return true;
}

// An arc round the circle of [radius] through the turtle from [start] to
// [end] degrees (the turtle is at start), in steps under a half turn, each
// an arc of bulge tan(step / 4).
static bool shx_circle_arc(pen_t &pen, turtle_t &t, double radius, double start, double end)
{
    double sx, sy;
    unit_point(start, &sx, &sy);
    const double cx = t.x - radius * sx, cy = t.y - radius * sy;
    const double sweep = end - start;
    const int steps = fabs(sweep) > 180.0 ? 4 : 1;
    for (int i = 1; i <= steps; i++)
    {
        const double a = start + sweep * (double)i / (double)steps;
        double ex, ey, qs, qc;
        unit_point(a, &ex, &ey);
        sin_cos(sweep / (double)steps / 4.0 * (3.14159265358979323846 / 180.0), &qs, &qc);
        if (!shx_arc(pen, t, cx + radius * ex - t.x, cy + radius * ey - t.y, qs / qc))
            return false;
        // Land exactly on the circle, not on the sum of the steps.
        t.x = cx + radius * ex;
        t.y = cy + radius * ey;
    }
    return true;
}

static int8_t s8(uint8_t b)
{
    return (int8_t)b;
}

static RBT_RESULT shx_run(const shx_t &shx, uint32_t number, int nesting, turtle_t &t, pen_t &pen, RBTTEXT_ERROR *error);

// One step of the glyph's (the desc's max_steps says what one is), refused
// when the glyph has already taken max_steps.
static RBT_RESULT shx_step(const shx_t &shx, turtle_t &t, RBTTEXT_ERROR *error)
{
    if (shx.max_steps != UINT32_MAX && t.steps >= shx.max_steps)
    {
        if (t.where.nesting > 0)
            return rbttext_fail(error, RBT_RESULT_LIMIT, "shape %u takes more than its max_steps of %u steps, in subshape %u",
                               t.where.glyph, shx.max_steps, t.where.shape);
        return rbttext_fail(error, RBT_RESULT_LIMIT, "shape %u takes more than its max_steps of %u steps", t.where.glyph,
                           shx.max_steps);
    }
    t.steps++;
    return RBT_RESULT_OK;
}

// How many bytes the command at [at] takes, for code 14's skip, into
// [out_size]: 0 if it runs past [end]. The command is a step as if it ran,
// and each entry of a code 9 or 13 list one more (its 0,0 not), counted as
// the list is walked.
static RBT_RESULT shx_skip_size(const shx_t &shx, uint32_t at, uint32_t end, turtle_t &t, uint32_t *out_size,
                                RBTTEXT_ERROR *error)
{
    *out_size = 0;
    if (RBT_RESULT result = shx_step(shx, t, error))
        return result;
    const uint8_t *d = shx.data;
    const uint8_t code = d[at];
    uint32_t size;
    switch (code)
    {
    case 3:
    case 4:
        size = 2;
        break;
    case 7:
        size = shx.unifont ? 3 : 2;
        break;
    case 8:
        size = 3;
        break;
    case 10:
        size = 3;
        break;
    case 11:
        size = 6;
        break;
    case 12:
        size = 4;
        break;
    case 9:
    case 13:
    {
        uint32_t i = at + 1;
        for (;;)
        {
            if (end - i < 2)
                return RBT_RESULT_OK;
            if (d[i] == 0 && d[i + 1] == 0)
            {
                *out_size = i + 2 - at;
                return RBT_RESULT_OK;
            }
            if (RBT_RESULT result = shx_step(shx, t, error))
                return result;
            i += code == 9 ? 2 : 3;
            if (i > end)
                return RBT_RESULT_OK;
        }
    }
    default:
        size = 1;
        break;
    }
    *out_size = end - at >= size ? size : 0;
    return RBT_RESULT_OK;
}

static RBT_RESULT shx_run(const shx_t &shx, uint32_t number, int nesting, turtle_t &t, pen_t &pen, RBTTEXT_ERROR *error)
{
    if (nesting > SHX_MAX_NESTING)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "subshapes nest past %d deep", SHX_MAX_NESTING);
    if (number >= shx.index.count || shx.index[number] == UINT32_MAX)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "a shape draws shape %u, which the file hasn't", number);
    const shape_t &shape = shx.shapes[shx.index[number]];
    const uint8_t *d = shx.data;
    uint32_t at = shape.offset;
    const uint32_t end = shape.offset + shape.size;
    auto cut = [&]() { return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u is cut short", number); };
    t.where.shape = number;
    t.where.nesting = nesting;
    while (at < end)
    {
        if (RBT_RESULT result = shx_step(shx, t, error))
            return result;
        const uint8_t code = d[at];
        if (code >= 16)
        {
            const double length = (double)(code >> 4) * t.scale;
            if (!shx_move(pen, t, s_directions[code & 15][0] * length, s_directions[code & 15][1] * length))
                return pen.failed;
            at++;
            continue;
        }
        switch (code)
        {
        case 0:
            return RBT_RESULT_OK;
        case 1:
            t.down = true;
            at++;
            break;
        case 2:
            t.down = false;
            if (!pen_end(pen))
                return pen.failed;
            at++;
            break;
        case 3:
        case 4:
            if (end - at < 2)
                return cut();
            if (d[at + 1] == 0)
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u scales by 0", number);
            t.scale = code == 3 ? t.scale / (double)d[at + 1] : t.scale * (double)d[at + 1];
            if (!(t.scale < 1e6) || !(t.scale > 1e-6))
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u scales out of range", number);
            at += 2;
            break;
        case 5:
            if (t.depth >= SHX_STACK_SIZE)
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u pushes past %d", number, SHX_STACK_SIZE);
            t.stack_x[t.depth] = t.x;
            t.stack_y[t.depth] = t.y;
            t.depth++;
            at++;
            break;
        case 6:
            if (t.depth == 0)
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u pops an empty stack", number);
            t.depth--;
            // The pen jumps: a new polyline starts where it lands.
            if (!pen_end(pen))
                return pen.failed;
            t.x = t.stack_x[t.depth];
            t.y = t.stack_y[t.depth];
            at++;
            break;
        case 7:
        {
            const uint32_t size = shx.unifont ? 3 : 2;
            if (end - at < size)
                return cut();
            const uint32_t sub = shx.unifont ? (uint32_t)d[at + 1] << 8 | d[at + 2] : d[at + 1];
            if (RBT_RESULT result = shx_run(shx, sub, nesting + 1, t, pen, error))
                return result;
            t.where.shape = number;
            t.where.nesting = nesting;
            at += size;
            break;
        }
        case 8:
            if (end - at < 3)
                return cut();
            if (!shx_move(pen, t, s8(d[at + 1]) * t.scale, s8(d[at + 2]) * t.scale))
                return pen.failed;
            at += 3;
            break;
        case 9:
            at++;
            for (;;)
            {
                if (end - at < 2)
                    return cut();
                const uint8_t dx = d[at], dy = d[at + 1];
                at += 2;
                if (dx == 0 && dy == 0)
                    break;
                if (RBT_RESULT result = shx_step(shx, t, error))
                    return result;
                if (!shx_move(pen, t, s8(dx) * t.scale, s8(dy) * t.scale))
                    return pen.failed;
            }
            break;
        case 10:
        {
            // Octant arc: a radius, then direction (bit 7, clockwise),
            // starting octant (bits 4-6) and count (bits 0-2, 0 for 8).
            if (end - at < 3)
                return cut();
            const double radius = (double)d[at + 1] * t.scale;
            const uint8_t o = d[at + 2];
            const int start = (o >> 4) & 7;
            const int count = (o & 7) ? (o & 7) : 8;
            const bool clockwise = (o & 0x80) != 0;
            const double from = start * 45.0;
            if (!shx_circle_arc(pen, t, radius, from, from + (clockwise ? -45.0 : 45.0) * count))
                return pen.failed;
            at += 3;
            break;
        }
        case 11:
        {
            // Fractional arc: start offset, end offset (each 45/256 of a
            // degree past an octant boundary), the radius's high and low
            // bytes, then the octant byte as code 10's. It runs from the
            // start octant plus its offset to the last octant it spans plus
            // the end offset.
            if (end - at < 6)
                return cut();
            const double start_offset = d[at + 1] * (45.0 / 256.0);
            const double end_offset = d[at + 2] * (45.0 / 256.0);
            const double radius = (double)((uint32_t)d[at + 3] << 8 | d[at + 4]) * t.scale;
            const uint8_t o = d[at + 5];
            const int start = (o >> 4) & 7;
            const int count = (o & 7) ? (o & 7) : 8;
            const bool clockwise = (o & 0x80) != 0;
            const double from = start * 45.0 + start_offset;
            const int last = clockwise ? start - (count - 1) : start + (count - 1);
            const double to = last * 45.0 + end_offset;
            if (!shx_circle_arc(pen, t, radius, from, to))
                return pen.failed;
            at += 6;
            break;
        }
        case 12:
            if (end - at < 4)
                return cut();
            if (!shx_arc(pen, t, s8(d[at + 1]) * t.scale, s8(d[at + 2]) * t.scale, s8(d[at + 3]) / 127.0))
                return pen.failed;
            at += 4;
            break;
        case 13:
            at++;
            for (;;)
            {
                if (end - at < 2)
                    return cut();
                if (d[at] == 0 && d[at + 1] == 0)
                {
                    at += 2;
                    break;
                }
                if (end - at < 3)
                    return cut();
                if (RBT_RESULT result = shx_step(shx, t, error))
                    return result;
                if (!shx_arc(pen, t, s8(d[at]) * t.scale, s8(d[at + 1]) * t.scale, s8(d[at + 2]) / 127.0))
                    return pen.failed;
                at += 3;
            }
            break;
        case 14:
        {
            // The next command is for vertical text only: skipped.
            at++;
            if (at >= end)
                return cut();
            uint32_t size = 0;
            if (RBT_RESULT result = shx_skip_size(shx, at, end, t, &size, error))
                return result;
            if (size == 0)
                return cut();
            at += size;
            break;
        }
        default:
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u has command %u, which isn't SHX", number,
                               code);
        }
    }
    return cut();
}

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// Adds a shape whose definition is [size] bytes at [at]: a name ending in
// NUL, then its commands.
static RBT_RESULT add_shape(shx_t &shx, uint32_t number, uint32_t at, uint32_t size, RBTTEXT_ERROR *error)
{
    if (at > shx.size || size > shx.size - at)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u runs past the file", number);
    const void *nul = memchr(shx.data + at, 0, size);
    if (!nul)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u's name doesn't end", number);
    const uint32_t name = (uint32_t)((const uint8_t *)nul - (shx.data + at)) + 1;
    if (number < shx.index.count && shx.index[number] != UINT32_MAX)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u is in the file twice", number);
    shape_t shape = {number, at + name, size - name};
    if (shx.shapes.push(shape) != EQ_SUCCESS)
        return rbttext_out_of_memory(error, "reading the SHX font");
    shx.index[number] = (uint32_t)shx.shapes.count - 1;
    return RBT_RESULT_OK;
}

RBT_RESULT rbttext_read_shx(const RBTTEXT_SHX_FACE_DESC &d, rbttext_stroke_font &font, float *out_descender,
                         RBTTEXT_ERROR *error)
{
    if (d.data_size > 0xFFFFFFFFull)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the file is over 4 GiB, more than SHX addresses");
    shx_t shx;
    shx.data = (const uint8_t *)d.data;
    shx.size = (uint32_t)d.data_size;
    shx.max_steps = d.max_steps;
    if (shx.index.resize(SHX_MAX_SHAPES) != EQ_SUCCESS)
        return rbttext_out_of_memory(error, "reading the SHX font");
    for (uint32_t &i : shx.index)
        i = UINT32_MAX;
    static const char shapes_10[] = "AutoCAD-86 shapes 1.0\r\n\x1a";
    static const char shapes_11[] = "AutoCAD-86 shapes 1.1\r\n\x1a";
    static const char unifont[] = "AutoCAD-86 unifont 1.0\r\n\x1a";
    static const char bigfont[] = "AutoCAD-86 bigfont";
    const uint8_t *p = shx.data;
    uint32_t above = 0, below = 0;
    if (shx.size >= sizeof(bigfont) - 1 && memcmp(p, bigfont, sizeof(bigfont) - 1) == 0)
        return rbttext_fail(error, RBT_RESULT_UNSUPPORTED, "the file is an SHX big font, which isn't read");
    if (shx.size >= sizeof(unifont) - 1 && memcmp(p, unifont, sizeof(unifont) - 1) == 0)
    {
        shx.unifont = true;
        uint32_t at = sizeof(unifont) - 1;
        if (shx.size - at < 6)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the unifont's header is cut short");
        const uint32_t count = le32(p + at);
        const uint32_t info_size = le16(p + at + 4);
        at += 6;
        if (info_size > shx.size - at)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the unifont's information runs past the file");
        const void *nul = memchr(p + at, 0, info_size);
        const uint32_t name = nul ? (uint32_t)((const uint8_t *)nul - (p + at)) + 1 : info_size;
        if (info_size - name < 2)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the unifont's information is cut short");
        above = p[at + name];
        below = p[at + name + 1];
        at += info_size;
        // The count is the shapes', the information's included.
        for (uint32_t i = 1; i < count && at < shx.size; i++)
        {
            if (shx.size - at < 4)
                return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "a shape's header is cut short");
            const uint32_t number = le16(p + at), size = le16(p + at + 2);
            if (RBT_RESULT result = add_shape(shx, number, at + 4, size, error))
                return result;
            at += 4 + size;
        }
    }
    else if (shx.size >= sizeof(shapes_10) - 1 &&
             (memcmp(p, shapes_10, sizeof(shapes_10) - 1) == 0 || memcmp(p, shapes_11, sizeof(shapes_11) - 1) == 0))
    {
        uint32_t at = sizeof(shapes_10) - 1;
        if (shx.size - at < 6)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the shapes' header is cut short");
        const uint32_t count = le16(p + at + 4);
        at += 6;
        if ((uint64_t)count * 4 > shx.size - at)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the shapes' index runs past the file");
        uint32_t def = at + count * 4;
        for (uint32_t i = 0; i < count; i++)
        {
            const uint32_t number = le16(p + at + 4 * i), size = le16(p + at + 4 * i + 2);
            if (RBT_RESULT result = add_shape(shx, number, def, size, error))
                return result;
            def += size;
        }
        if (shx.index[0] == UINT32_MAX)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the file has no shape 0, its font information");
        const shape_t &info = shx.shapes[shx.index[0]];
        if (info.size < 2)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the font information is cut short");
        above = p[info.offset];
        below = p[info.offset + 1];
    }
    else
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the bytes are not an SHX font");
    if (above == 0)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "the font's above height is 0");
    *out_descender = -(float)below / (float)above;

    // The glyphs: each shape that draws a codepoint, in file order, the one
    // past max_glyphs refused before any shape runs. Controls (and the line
    // feed shape) are subshapes only.
    eq::array<glyph_shape_t> glyph_shapes;
    if (glyph_shapes.reserve(shx.shapes.count) != EQ_SUCCESS)
        return rbttext_out_of_memory(error, "reading the SHX font");
    bool past_cap = false;
    uint32_t past_number = 0;
    for (const shape_t &shape : shx.shapes)
    {
        if (shape.number < 32)
            continue;
        uint32_t codepoint;
        if (shx.unifont)
            codepoint = shape.number;
        else if (shape.number < 128)
            codepoint = shape.number;
        else if (shape.number - 128 < d.high_codepoint_count)
            codepoint = d.high_codepoints[shape.number - 128];
        else
            continue;
        if (!rbttext_is_valid_codepoint(codepoint))
            continue;
        if (glyph_shapes.count == d.max_glyphs)
        {
            past_cap = true;
            past_number = shape.number;
            break;
        }
        const glyph_shape_t g = {codepoint, (uint32_t)glyph_shapes.count, shape.number};
        if (glyph_shapes.push(g) != EQ_SUCCESS)
            return rbttext_out_of_memory(error, "reading the SHX font");
    }
    // A codepoint two of them draw, found by sorting a copy (only a shapes
    // 1.0 or 1.1 file can repeat one, by high_codepoints: a unifont's is its
    // shape number, which add_shape() refuses twice). The repeat refused is
    // the first in file order whose codepoint an earlier glyph drew; it comes
    // before the shape past the cap, which isn't among them.
    {
        eq::array<glyph_shape_t> sorted;
        if (sorted.reserve(glyph_shapes.count) != EQ_SUCCESS)
            return rbttext_out_of_memory(error, "reading the SHX font");
        for (const glyph_shape_t &g : glyph_shapes)
        {
            if (sorted.push(g) != EQ_SUCCESS)
                return rbttext_out_of_memory(error, "reading the SHX font");
        }
        std::sort(sorted.begin(), sorted.end(), [](const glyph_shape_t &a, const glyph_shape_t &b) {
            if (a.codepoint != b.codepoint)
                return a.codepoint < b.codepoint;
            return a.order < b.order;
        });
        size_t repeat = 0; // in sorted; 0 for none (the first can't be one)
        for (size_t i = 1; i < sorted.count; i++)
        {
            if (sorted[i].codepoint == sorted[i - 1].codepoint && (repeat == 0 || sorted[i].order < sorted[repeat].order))
                repeat = i;
        }
        // The earliest repeat is its codepoint's second glyph, so the one
        // before it in sorted is the first to draw it.
        if (repeat != 0)
            return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "shape %u draws U+%04X, which shape %u drew",
                               sorted[repeat].number, sorted[repeat].codepoint, sorted[repeat - 1].number);
    }
    if (past_cap)
        return rbttext_fail(error, RBT_RESULT_LIMIT, "shape %u: the file holds more than its max_glyphs of %u glyphs",
                           past_number, d.max_glyphs);
    if (glyph_shapes.count == 0)
        return rbttext_fail(error, RBT_RESULT_TEXT_NOT_A_FONT, "no shape of the file draws a codepoint");
    if (font.glyphs.reserve(glyph_shapes.count) != EQ_SUCCESS)
        return rbttext_out_of_memory(error, "reading the SHX font");

    pen_t pen{&font, 1.0 / (double)above, (double)d.arc_tolerance * (double)above, UINT32_MAX, error, d.max_points,
              nullptr, nullptr};
    for (const glyph_shape_t &shape : glyph_shapes)
    {
        RBTTEXT_STROKE_GLYPH glyph = {};
        glyph.codepoint = shape.codepoint;
        glyph.first_polyline = (uint32_t)font.polylines.count;
        turtle_t t;
        t.where.glyph = shape.number;
        pen.shx = &t.where;
        if (RBT_RESULT result = shx_run(shx, shape.number, 0, t, pen, error))
            return result;
        if (!pen_end(pen))
            return pen.failed;
        glyph.polyline_count = (uint32_t)font.polylines.count - glyph.first_polyline;
        // Where the pen ends is where the next glyph starts.
        glyph.advance = t.x > 0.0 ? (float)(t.x / (double)above) : 0.0f;
        if (font.glyphs.push(glyph) != EQ_SUCCESS)
            return rbttext_out_of_memory(error, "reading the SHX font");
    }
    return RBT_RESULT_OK;
}
