#include "rbttext_internal.hpp"
#include "../rbtstructbase.hpp"
#include <libdeflate.h>
#include <math.h>
#include <core/ShapeDistanceFinder.h>
#include <msdfgen.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include "../rbtoverlap.hpp"

// Rabbittus Text's glyph generation and atlases (RBTTEXT_TODO.md, item 3). A glyph's
// outline comes from HarfBuzz's draw callbacks into an msdfgen shape, in em
// units; msdfgen makes its MTSDF, which is quantised to RGBA8. An atlas packs
// the images into pages with a skyline packer, keeps a rectangle per page of
// what changed, and saves to and loads from bytes. A glyph's outline as a path
// comes from the same draw callbacks, into the caller's array.

// ---- Outlines -------------------------------------------------------------------

#ifndef RBTTEXT_HB_BUDGET_GLYPH
#error "RBTTEXT_HB_BUDGET_GLYPH is set by CMakeLists.txt, with HarfBuzz's HB_BUDGET_GLYPH"
#endif

// HarfBuzz's own per-glyph work budget, which CMakeLists.txt sets on
// rbttext_harfbuzz from the same value: the live budget handed to HarfBuzz
// starts there, so a glyph within its cap is drawn as HarfBuzz's own budget
// draws it. Never started lower: a budget run out cuts an outline silently.
static const int64_t GLYPH_BUDGET = (int64_t)RBTTEXT_HB_BUDGET_GLYPH;

// A glyph's outline as a path (rbttext_face_get_glyph_outline()): its segments
// counted and checked as they are drawn and, on the writing pass, stored.
struct outline_path
{
    RBTTEXT_OUTLINE_SEGMENT *segments; // null on the counting pass
    uint64_t room;                     // of [segments]: past it, counted and not stored
    uint64_t max_segments;             // the caller's cap, below UINT32_MAX
    uint64_t count;                    // every segment so far, MOVE and CLOSE included
    float start_x;                     // the open contour's start
    float start_y;
    bool drawn;      // the open contour has a segment, so its MOVE is written
    bool not_finite; // a coordinate drawn is not finite
    // The subset's bound (rbttext_draw_bound(), card A112): each segment
    // summed at its Type 2 size in [bytes] from [pen], the last point
    // summed, nothing stored.
    bool bound;
    uint64_t bytes;
    double pen_x;
    double pen_y;
};

// The bound's sizes (rbttext_subset.cpp, step 2a): a Type 2 operand of an
// integer within 107, 1131 or 32767 takes 1, 2 or 3 bytes, any other 5
// (Adobe TN 5177, "Charstring Number Encoding"); a segment or a contour's
// move 4 for its operator (an escape, a flex's fd), a move's coordinates 5
// each: the flattened move's delta is from Type 2's pen, the last point the
// charstring named, which the draw, closing back to the contour's start,
// doesn't show.
static const uint64_t BOUND_OPERATOR_BYTES = 4;
static const uint64_t BOUND_FRACTION_BYTES = 5;
// A charstring's numbers are 16.16, and a float holds 24 bits: from 256 on,
// a point's fraction may be rounded away, and an operand to or from it look
// like the integer it isn't (card BOT1-1).
static const double BOUND_EXACT_BELOW = 256.0;
// One interpreted operation, each of which HarfBuzz's budget counts, writes a
// number of 5 bytes at most, or an operator of 2 (a call or a hint, nothing).
static const uint64_t BOUND_OPERATION_BYTES = 5;

// The size of the operand from [from] to [to], one axis of two points drawn.
static uint64_t operand_bytes(double from, double to)
{
    if (!(fabs(from) < BOUND_EXACT_BELOW) || !(fabs(to) < BOUND_EXACT_BELOW))
        return BOUND_FRACTION_BYTES;
    const double delta = to - from;
    if (delta != floor(delta) || !(fabs(delta) <= 32767.0))
        return BOUND_FRACTION_BYTES;
    const double size = fabs(delta);
    return size <= 107.0 ? 1 : size <= 1131.0 ? 2 : 3;
}

// The bytes [segment] adds to the bound, the pen moved to its end.
static uint64_t bound_bytes(outline_path *path, const RBTTEXT_OUTLINE_SEGMENT &segment)
{
    uint64_t bytes = BOUND_OPERATOR_BYTES;
    double x = path->pen_x, y = path->pen_y;
    switch (segment.kind)
    {
    case RBTTEXT_OUTLINE_SEGMENT_KIND_MOVE:
        bytes += 2 * BOUND_FRACTION_BYTES;
        break;
    case RBTTEXT_OUTLINE_SEGMENT_KIND_LINE:
        bytes += operand_bytes(x, segment.x) + operand_bytes(y, segment.y);
        break;
    case RBTTEXT_OUTLINE_SEGMENT_KIND_QUADRATIC:
        bytes += operand_bytes(x, segment.x1) + operand_bytes(y, segment.y1);
        bytes += operand_bytes(segment.x1, segment.x) + operand_bytes(segment.y1, segment.y);
        break;
    case RBTTEXT_OUTLINE_SEGMENT_KIND_CUBIC:
        bytes += operand_bytes(x, segment.x1) + operand_bytes(y, segment.y1);
        bytes += operand_bytes(segment.x1, segment.x2) + operand_bytes(segment.y1, segment.y2);
        bytes += operand_bytes(segment.x2, segment.x) + operand_bytes(segment.y2, segment.y);
        break;
    default: // CLOSE: Type 2 closes a contour by the next move, or endchar
        return 0;
    }
    path->pen_x = segment.x;
    path->pen_y = segment.y;
    return bytes;
}

// What the draw callbacks build: with [path], the outline as a path, the
// shape's fields unused; else a shape in em units, y up, its edges
// counted against the cap as they are built (rbttext.h, "Edges"). A
// contour is added to the shape at its first edge, not at its move_to, so a
// contour with no edge never reaches msdfgen, whose overlapping contour
// combiner walks every contour at every pixel: with this, contours are at
// most the edges. An empty contour has winding 0 and no distance, and
// edgeColoringSimple() skips it, so no pixel changes.
struct outline_builder
{
    outline_path *path; // null for a shape
    msdfgen::Shape *shape;
    msdfgen::Contour *contour; // the open contour, once it has an edge
    msdfgen::Point2 last;
    double scale;       // em per font unit
    uint64_t max_edges; // the desc's cap
    uint64_t edges;     // counted so far, in 64 bits so UINT32_MAX is never passed
    uint32_t segments;  // the open contour's
    bool open;          // a contour is open: a move_to and no close yet
    bool failed;        // out of memory in a callback, which can't throw through HarfBuzz
    bool refused;       // past the shape's or the path's cap: nothing more is built
    int64_t budget;     // HarfBuzz's live work budget, 0 once refused
};

// Marks the glyph refused: nothing more is built, and HarfBuzz is told its
// budget is spent, so a VARC glyph skips its other components.
static void refuse(outline_builder *b)
{
    b->refused = true;
    b->budget = 0;
}

// Counts one edge about to be built; false, the glyph refused, if it would
// take the count past the cap.
static bool count_edge(outline_builder *b)
{
    if (b->edges + 1 > b->max_edges)
    {
        refuse(b);
        return false;
    }
    b->edges++;
    b->segments++;
    return true;
}

// Ends the open contour: one of one or two segments counts 3 a segment,
// since msdfgen splits each in thirds (one segment in Shape::normalize(),
// two in edgeColoringSimple()), so it adds 2 a segment more.
static void close_contour(outline_builder *b)
{
    const uint32_t segments = b->segments;
    b->open = false;
    b->contour = nullptr;
    b->segments = 0;
    if (b->failed || b->refused)
        return;
    if (segments == 1 || segments == 2)
    {
        const uint64_t more = 2 * (uint64_t)segments;
        if (b->edges + more > b->max_edges)
            refuse(b);
        else
            b->edges += more;
    }
}

static msdfgen::Point2 em_point(const outline_builder *b, float x, float y)
{
    return msdfgen::Point2((double)x * b->scale, (double)y * b->scale);
}

// Adds [edge] to the open contour, the contour to the shape first if it
// has none yet. Throws std::bad_alloc.
static void add_edge(outline_builder *b, const msdfgen::EdgeHolder &edge)
{
    if (!b->contour)
        b->contour = &b->shape->addContour();
    b->contour->addEdge(edge);
}

// Counts [segment] and, on the writing pass, stores it; the glyph refused if
// it would take the count past the cap.
static void path_add(outline_builder *b, const RBTTEXT_OUTLINE_SEGMENT &segment)
{
    outline_path *path = b->path;
    if (path->count + 1 > path->max_segments)
    {
        refuse(b);
        return;
    }
    if (path->segments && path->count < path->room)
        path->segments[path->count] = segment;
    if (path->bound)
        path->bytes += bound_bytes(path, segment);
    path->count++;
}

// Adds a LINE, QUADRATIC or CUBIC segment, the contour's MOVE first if it is
// its first. A contour with no segment is never written.
static void path_draw(outline_builder *b, const RBTTEXT_OUTLINE_SEGMENT &segment)
{
    outline_path *path = b->path;
    if (b->refused || !b->open)
        return;
    if (!path->drawn)
    {
        if (!isfinite(path->start_x) || !isfinite(path->start_y))
            path->not_finite = true;
        RBTTEXT_OUTLINE_SEGMENT move = {};
        move.kind = RBTTEXT_OUTLINE_SEGMENT_KIND_MOVE;
        move.x = path->start_x;
        move.y = path->start_y;
        path_add(b, move);
        if (b->refused)
            return;
        path->drawn = true;
    }
    if (!isfinite(segment.x1) || !isfinite(segment.y1) || !isfinite(segment.x2) || !isfinite(segment.y2) ||
        !isfinite(segment.x) || !isfinite(segment.y))
        path->not_finite = true;
    path_add(b, segment);
}

static void path_close(outline_builder *b)
{
    const bool drawn = b->path->drawn;
    b->open = false;
    b->path->drawn = false;
    if (b->refused || !drawn)
        return;
    RBTTEXT_OUTLINE_SEGMENT close = {};
    close.kind = RBTTEXT_OUTLINE_SEGMENT_KIND_CLOSE;
    path_add(b, close);
}

// HarfBuzz closes every path itself, so an open contour here is defensive.
static void path_move(outline_builder *b, float x, float y)
{
    if (b->refused)
        return;
    if (b->open)
        path_close(b);
    b->open = true;
    b->path->start_x = x + 0.0f; // + 0.0f: -0 is written +0, here and below
    b->path->start_y = y + 0.0f;
}

static bool stopped(const outline_builder *b)
{
    return b->failed || b->refused || !b->open;
}

static void move_to(hb_draw_funcs_t *, void *data, hb_draw_state_t *, float x, float y, void *)
{
    outline_builder *b = (outline_builder *)data;
    if (b->path)
    {
        path_move(b, x, y);
        return;
    }
    if (b->failed || b->refused)
        return;
    if (b->open)
        close_contour(b); // HarfBuzz closes every path itself; this is defensive
    b->open = true;
    b->last = em_point(b, x, y);
}

static void line_to(hb_draw_funcs_t *, void *data, hb_draw_state_t *, float x, float y, void *)
{
    outline_builder *b = (outline_builder *)data;
    if (b->path)
    {
        RBTTEXT_OUTLINE_SEGMENT segment = {};
        segment.kind = RBTTEXT_OUTLINE_SEGMENT_KIND_LINE;
        segment.x = x + 0.0f;
        segment.y = y + 0.0f;
        path_draw(b, segment);
        return;
    }
    if (stopped(b))
        return;
    msdfgen::Point2 to = em_point(b, x, y);
    if (to == b->last)
        return; // a zero-length edge has no direction
    if (!count_edge(b))
        return;
    try
    {
        add_edge(b, msdfgen::EdgeHolder(b->last, to));
        b->last = to;
    }
    catch (const std::bad_alloc &)
    {
        b->failed = true;
    }
}

static void quadratic_to(hb_draw_funcs_t *, void *data, hb_draw_state_t *, float cx, float cy, float x, float y,
                         void *)
{
    outline_builder *b = (outline_builder *)data;
    if (b->path)
    {
        RBTTEXT_OUTLINE_SEGMENT segment = {};
        segment.kind = RBTTEXT_OUTLINE_SEGMENT_KIND_QUADRATIC;
        segment.x1 = cx + 0.0f;
        segment.y1 = cy + 0.0f;
        segment.x = x + 0.0f;
        segment.y = y + 0.0f;
        path_draw(b, segment);
        return;
    }
    if (stopped(b))
        return;
    msdfgen::Point2 control = em_point(b, cx, cy);
    msdfgen::Point2 to = em_point(b, x, y);
    if (to == b->last && control == b->last)
        return;
    if (!count_edge(b))
        return;
    try
    {
        add_edge(b, msdfgen::EdgeHolder(b->last, control, to));
        b->last = to;
    }
    catch (const std::bad_alloc &)
    {
        b->failed = true;
    }
}

static void cubic_to(hb_draw_funcs_t *, void *data, hb_draw_state_t *, float c1x, float c1y, float c2x, float c2y,
                     float x, float y, void *)
{
    outline_builder *b = (outline_builder *)data;
    if (b->path)
    {
        RBTTEXT_OUTLINE_SEGMENT segment = {};
        segment.kind = RBTTEXT_OUTLINE_SEGMENT_KIND_CUBIC;
        segment.x1 = c1x + 0.0f;
        segment.y1 = c1y + 0.0f;
        segment.x2 = c2x + 0.0f;
        segment.y2 = c2y + 0.0f;
        segment.x = x + 0.0f;
        segment.y = y + 0.0f;
        path_draw(b, segment);
        return;
    }
    if (stopped(b))
        return;
    msdfgen::Point2 c1 = em_point(b, c1x, c1y);
    msdfgen::Point2 c2 = em_point(b, c2x, c2y);
    msdfgen::Point2 to = em_point(b, x, y);
    if (to == b->last && c1 == b->last && c2 == b->last)
        return;
    if (!count_edge(b))
        return;
    try
    {
        add_edge(b, msdfgen::EdgeHolder(b->last, c1, c2, to));
        b->last = to;
    }
    catch (const std::bad_alloc &)
    {
        b->failed = true;
    }
}

// HarfBuzz closes a contour with a line back to its start itself.
static void close_path(hb_draw_funcs_t *, void *data, hb_draw_state_t *, void *)
{
    outline_builder *b = (outline_builder *)data;
    if (b->path)
    {
        if (b->open)
            path_close(b);
        return;
    }
    if (b->open)
        close_contour(b);
}

// The builder's own live budget, which HarfBuzz spends as it draws.
static int64_t *budget_remaining(hb_draw_funcs_t *, void *data, void *)
{
    return &((outline_builder *)data)->budget;
}

hb_draw_funcs_t *rbttext_create_draw_funcs(void)
{
    hb_draw_funcs_t *funcs = hb_draw_funcs_create();
    if (funcs == hb_draw_funcs_get_empty())
        return nullptr;
    hb_draw_funcs_set_move_to_func(funcs, move_to, nullptr, nullptr);
    hb_draw_funcs_set_line_to_func(funcs, line_to, nullptr, nullptr);
    hb_draw_funcs_set_quadratic_to_func(funcs, quadratic_to, nullptr, nullptr);
    hb_draw_funcs_set_cubic_to_func(funcs, cubic_to, nullptr, nullptr);
    hb_draw_funcs_set_close_path_func(funcs, close_path, nullptr, nullptr);
    hb_draw_funcs_set_get_budget_remaining_func(funcs, budget_remaining, nullptr, nullptr);
    hb_draw_funcs_make_immutable(funcs);
    return funcs;
}

// ---- Outlines as paths --------------------------------------------------------

// What one draw of a glyph as a path left.
struct path_draw_result
{
    uint64_t count;
    bool drawn;      // HarfBuzz read the glyph
    bool refused;    // past the cap
    bool spent;      // the budget run out, the cap not passed
    bool not_finite; // a coordinate not finite
};

// Draws [glyph] once: counted and checked, and with [segments] its first
// [room] segments stored.
static path_draw_result draw_path(rbttext_face face, uint32_t glyph, uint32_t max_segments,
                                  RBTTEXT_OUTLINE_SEGMENT *segments, uint32_t room)
{
    outline_path path = {};
    path.segments = segments;
    path.room = room;
    // A count of UINT32_MAX is past every cap: it is what the cap's refusal gives.
    path.max_segments = max_segments < UINT32_MAX ? max_segments : UINT32_MAX - 1;
    outline_builder builder = {};
    builder.path = &path;
    builder.budget = GLYPH_BUDGET;
    path_draw_result out = {};
    out.drawn = hb_font_draw_glyph_or_fail(face->font, glyph, face->draw, &builder) != 0;
    if (builder.open)
        path_close(&builder); // the draw's end, defensively
    out.count = path.count;
    out.refused = builder.refused;
    out.spent = !builder.refused && builder.budget <= 0;
    out.not_finite = path.not_finite;
    return out;
}

rbttext_bound_draw rbttext_draw_bound(rbttext_face face, uint32_t glyph)
{
    outline_path path = {};
    path.max_segments = UINT32_MAX - 1;
    path.bound = true;
    outline_builder builder = {};
    builder.path = &path;
    builder.budget = GLYPH_BUDGET;
    rbttext_bound_draw out = {};
    out.drawn = hb_font_draw_glyph_or_fail(face->font, glyph, face->draw, &builder) != 0;
    if (builder.open)
        path_close(&builder);
    out.spent = builder.refused || builder.budget <= 0;
    // The larger of the two: the segments', and every operation's, which also
    // covers what draws nothing and is written all the same (operands an
    // operator leaves over, a seac's own, an empty glyph's width).
    const uint64_t operations = (uint64_t)(GLYPH_BUDGET - (out.spent ? 0 : builder.budget));
    const uint64_t operation_bytes = BOUND_OPERATION_BYTES * operations;
    out.bytes = path.bytes > operation_bytes ? path.bytes : operation_bytes;
    return out;
}

// Whether the face's table directory names a glyf, CFF or CFF2 table;
// allocates nothing.
static bool has_outline_table(rbttext_face face)
{
    hb_tag_t tags[16];
    unsigned int start = 0;
    for (;;)
    {
        unsigned int count = 16;
        const unsigned int total = hb_face_get_table_tags(face->hb_face, start, &count, tags);
        for (unsigned int i = 0; i < count; i++)
        {
            if (tags[i] == HB_TAG('g', 'l', 'y', 'f') || tags[i] == HB_TAG('C', 'F', 'F', ' ') ||
                tags[i] == HB_TAG('C', 'F', 'F', '2'))
                return true;
        }
        start += count;
        if (count == 0 || start >= total)
            return false;
    }
}

// Whether the face gives [glyph] as COLR layers or paint, or as a PNG bitmap
// (HarfBuzz's one blob, freed here).
static bool has_colour_or_bitmap(rbttext_face face, uint32_t glyph)
{
    if (hb_ot_color_glyph_get_layers(face->hb_face, glyph, 0, nullptr, nullptr) > 0)
        return true;
    if (hb_ot_color_glyph_has_paint(face->hb_face, glyph))
        return true;
    if (!hb_ot_color_has_png(face->hb_face))
        return false;
    hb_blob_t *png = hb_ot_color_glyph_reference_png(face->font, glyph);
    const bool has = hb_blob_get_length(png) > 0;
    hb_blob_destroy(png);
    return has;
}

// ---- Generation ---------------------------------------------------------------------

RBT_RESULT rbttext_glyph_render(rbttext_face face, uint32_t glyph, double pixels_per_em, double distance_range,
                             uint32_t max_edges, uint8_t *pixels, rbttext_glyph_bounds *out_bounds,
                             RBTTEXT_ERROR *error)
{
    memset(out_bounds, 0, sizeof(*out_bounds));
    msdfgen::Shape shape;
    outline_builder builder = {};
    builder.shape = &shape;
    builder.scale = 1.0 / (double)face->metrics.units_per_em;
    builder.max_edges = max_edges;
    builder.budget = GLYPH_BUDGET;
    hb_font_draw_glyph(face->font, glyph, face->draw, &builder);
    if (builder.open)
        close_contour(&builder); // the draw's end, defensively
    // Out of memory first: it also stopped the count.
    if (builder.failed)
        throw std::bad_alloc();
    if (builder.refused)
        return RBT_RESULT_LIMIT; // worded by the caller, who knows the desc
    shape.normalize();
    if (shape.edgeCount() == 0)
        return RBT_RESULT_OK; // nothing to draw: a 0 by 0 image

    // The image covers the outline's bounds with half the range around
    // them and one pixel more, out to whole pixels, so its edges are at
    // pixel corners. The pixel more is for the colour channels: off a
    // convex corner they hold the distance to each edge's line, not to the
    // corner, so a texel within half the range of both lines reads as near
    // the outline, and bilinear sampling at the image's edge blends it in.
    double l = INFINITY;
    double b = INFINITY;
    double r = -INFINITY;
    double t = -INFINITY;
    shape.bound(l, b, r, t);
    const double margin = distance_range / 2.0 + 1.0;
    const double left = floor(l * pixels_per_em - margin);
    const double right = ceil(r * pixels_per_em + margin);
    const double bottom = floor(b * pixels_per_em - margin);
    const double top = ceil(t * pixels_per_em + margin);
    const double width = right - left;
    const double height = top - bottom;
    if (!(width <= (double)RBTTEXT_MAX_IMAGE_SIDE) || !(height <= (double)RBTTEXT_MAX_IMAGE_SIDE))
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT,
                           "pixels_per_em %g makes glyph %u's image larger than %u pixels a side", pixels_per_em, glyph,
                           RBTTEXT_MAX_IMAGE_SIDE);
    // Points not finite (a VARC glyph's scales can give them) leave the
    // bounds where bound() began, a width or height of -infinity: refused as
    // one of NaN is above, and never cast.
    if (!(width >= 0.0))
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT,
                           "pixels_per_em %g gives glyph %u's image no width: its outline isn't finite", pixels_per_em,
                           glyph);
    if (!(height >= 0.0))
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT,
                           "pixels_per_em %g gives glyph %u's image no height: its outline isn't finite", pixels_per_em,
                           glyph);
    out_bounds->width = (uint32_t)width;
    out_bounds->height = (uint32_t)height;
    out_bounds->plane_left = (float)(left / pixels_per_em);
    out_bounds->plane_right = (float)(right / pixels_per_em);
    out_bounds->plane_top = (float)(-top / pixels_per_em);
    out_bounds->plane_bottom = (float)(-bottom / pixels_per_em);
    if (!pixels)
        return RBT_RESULT_OK;

    // An outline wound the other way (as CFF's are against TrueType's) is
    // reversed, found by the sign of the distance from a point outside it.
    msdfgen::Shape::Bounds bounds = shape.getBounds();
    msdfgen::Point2 outside(bounds.l - (bounds.r - bounds.l) - 1.0, bounds.b - (bounds.t - bounds.b) - 1.0);
    if (msdfgen::SimpleTrueShapeDistanceFinder::oneShotDistance(shape, outside) > 0.0)
    {
        for (msdfgen::Contour &contour : shape.contours)
            contour.reverse();
    }
    // A fixed seed, so the same glyph is colored the same every time.
    msdfgen::edgeColoringSimple(shape, 3.0, 0);
    const int w = (int)width;
    const int h = (int)height;
    msdfgen::Bitmap<float, 4> field(w, h, msdfgen::Y_UPWARD);
    msdfgen::Projection projection(msdfgen::Vector2(pixels_per_em, pixels_per_em),
                                   msdfgen::Vector2(-left / pixels_per_em, -bottom / pixels_per_em));
    msdfgen::DistanceMapping mapping(msdfgen::Range(distance_range / pixels_per_em));
    msdfgen::generateMTSDF(field, shape, msdfgen::SDFTransformation(projection, mapping),
                           msdfgen::MSDFGeneratorConfig(true));
    // Rows from the top; each channel round(255 * clamp(v)).
    for (int y = 0; y < h; y++)
    {
        uint8_t *row = pixels + (size_t)y * (size_t)w * 4;
        for (int x = 0; x < w; x++)
        {
            const float *texel = field(x, h - 1 - y);
            for (int ch = 0; ch < 4; ch++)
            {
                double v = (double)texel[ch];
                if (!(v > 0.0))
                    v = 0.0;
                if (v > 1.0)
                    v = 1.0;
                row[x * 4 + ch] = (uint8_t)floor(255.0 * v + 0.5);
            }
        }
    }
    return RBT_RESULT_OK;
}

// The checks of an RBTTEXT_GLYPH_GENERATE_DESC's fields, its base checked.
static RBT_RESULT check_generate_desc(const RBTTEXT_GLYPH_GENERATE_DESC &d, RBTTEXT_ERROR *error)
{
    if (!d.face)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's face is null");
    if (!isfinite(d.pixels_per_em))
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's pixels_per_em is not finite");
    if (d.pixels_per_em <= 0.0f)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's pixels_per_em is not above 0");
    if (!isfinite(d.distance_range))
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's distance_range is not finite");
    if (d.distance_range <= 0.0f)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's distance_range is not above 0");
    if (d.max_edges == 0)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's max_edges is 0");
    return RBT_RESULT_OK;
}

// One pass over a generate desc's glyph (the size pass, with [pixels]
// NULL), its refusal for edges worded with the desc's cap. Throws
// std::bad_alloc.
static RBT_RESULT render_desc_glyph(const RBTTEXT_GLYPH_GENERATE_DESC &d, uint8_t *pixels, rbttext_glyph_bounds *bounds,
                                  RBTTEXT_ERROR *error)
{
    RBT_RESULT result = rbttext_glyph_render(d.face, d.glyph, (double)d.pixels_per_em, (double)d.distance_range,
                                             d.max_edges, pixels, bounds, error);
    if (result == RBT_RESULT_LIMIT)
        return rbttext_fail(error, RBT_RESULT_LIMIT, "glyph %u's outline is over desc's max_edges of %u edges", d.glyph,
                           d.max_edges);
    return result;
}

// The checks that need the face: an outline face, and a glyph it has.
static RBT_RESULT check_generate_face(const RBTTEXT_GLYPH_GENERATE_DESC &d, RBTTEXT_ERROR *error)
{
    if (d.face->kind != RBTTEXT_FACE_KIND_OUTLINE)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT,
                           "desc's face is a stroke face, which has no distance field");
    if (d.glyph >= d.face->metrics.glyph_count)
        return rbttext_fail(error, RBT_RESULT_NOT_FOUND, "glyph %u is past the face's last glyph (%u)", d.glyph,
                           d.face->metrics.glyph_count - 1);
    return RBT_RESULT_OK;
}

// ---- Atlases ------------------------------------------------------------------------

rbttext_atlas_t::~rbttext_atlas_t()
{
    for (rbttext_page &page : pages)
        free(page.pixels);
}

static void delete_atlas(rbttext_atlas_t *atlas)
{
    atlas->~rbttext_atlas_t();
    free(atlas);
}

static rbttext_atlas_t *new_atlas(const RBTTEXT_ATLAS_DESC &settings)
{
    rbttext_atlas_t *atlas = (rbttext_atlas_t *)malloc(sizeof(rbttext_atlas_t));
    if (!atlas)
        return nullptr;
    atlas = new (atlas) rbttext_atlas_t();
    atlas->settings = settings;
    atlas->settings.base = rbt_struct_base(RBT_STRUCT_TYPE_TEXT_ATLAS_DESC);
    return atlas;
}

static uint64_t entry_hash(rbttext_face face, uint32_t glyph)
{
    return ((uint64_t)(uintptr_t)face * 0x9E3779B97F4A7C15ull) ^ glyph;
}

static const rbttext_atlas_entry *find_entry(const rbttext_atlas_t *atlas, rbttext_face face, uint32_t glyph)
{
    const uint32_t *index = atlas->index.find(entry_hash(face, glyph), [&](uint32_t value) {
        const rbttext_atlas_entry &e = atlas->entries[value];
        return e.face == face && e.glyph == glyph;
    });
    return index ? &atlas->entries[*index] : nullptr;
}

// Adds a page: zero pixels, and a skyline flat along its bottom... its top,
// since rows run from the top.
static RBT_RESULT add_page(rbttext_atlas_t *atlas, RBTTEXT_ERROR *error)
{
    const size_t size = (size_t)atlas->settings.page_width * atlas->settings.page_height * 4;
    rbttext_page page;
    page.pixels = (uint8_t *)calloc(1, size);
    if (!page.pixels)
        return rbttext_out_of_memory(error, "adding a page");
    rbttext_skyline floor_span = {0, 0, atlas->settings.page_width};
    if (page.skyline.push(floor_span) != EQ_SUCCESS)
    {
        free(page.pixels);
        return rbttext_out_of_memory(error, "adding a page");
    }
    if (atlas->pages.push(std::move(page)) != EQ_SUCCESS)
    {
        free(page.pixels);
        return rbttext_out_of_memory(error, "adding a page");
    }
    return RBT_RESULT_OK;
}

// Where a [width] by [height] rectangle fits lowest (then leftmost) on
// [page]'s skyline, starting at span [*out_span]; false if nowhere.
static bool skyline_fit(const rbttext_page &page, uint32_t page_width, uint32_t page_height, uint32_t width,
                        uint32_t height, uint32_t *out_span, uint32_t *out_y)
{
    bool found = false;
    uint32_t best_y = 0;
    uint32_t best_x = 0;
    for (uint32_t i = 0; i < page.skyline.count; i++)
    {
        const uint32_t x = page.skyline[i].x;
        if (x + width > page_width)
            break;
        uint32_t y = 0;
        uint32_t covered = 0;
        for (uint32_t j = i; j < page.skyline.count && covered < width; j++)
        {
            if (page.skyline[j].y > y)
                y = page.skyline[j].y;
            covered = page.skyline[j].x + page.skyline[j].width - x;
        }
        if (y + height > page_height)
            continue;
        if (!found || y < best_y || (y == best_y && x < best_x))
        {
            found = true;
            best_y = y;
            best_x = x;
            *out_span = i;
        }
    }
    *out_y = best_y;
    return found;
}

// Raises [page]'s skyline over the rectangle placed at span [span].
static EQ_RESULT skyline_place(rbttext_page &page, uint32_t span, uint32_t width, uint32_t height, uint32_t y)
{
    const uint32_t x = page.skyline[span].x;
    const uint32_t end = x + width;
    rbttext_skyline placed = {x, y + height, width};
    // Spans wholly under the rectangle go; one it covers in part is cut.
    uint32_t i = span;
    while (i < page.skyline.count && page.skyline[i].x + page.skyline[i].width <= end)
        i++;
    if (i < page.skyline.count && page.skyline[i].x < end)
    {
        page.skyline[i].width -= end - page.skyline[i].x;
        page.skyline[i].x = end;
    }
    if (EQ_RESULT result = page.skyline.remove(span, i - span))
        return result;
    if (EQ_RESULT result = page.skyline.insert(span, placed))
        return result;
    // Neighbours at one height become one span.
    for (uint32_t k = 0; k + 1 < page.skyline.count;)
    {
        if (page.skyline[k].y == page.skyline[k + 1].y)
        {
            page.skyline[k].width += page.skyline[k + 1].width;
            if (EQ_RESULT result = page.skyline.remove(k + 1))
                return result;
        }
        else
            k++;
    }
    return EQ_SUCCESS;
}

static void mark_dirty(rbttext_page &page, uint32_t x, uint32_t y, uint32_t width, uint32_t height)
{
    if (!page.dirty)
    {
        page.dirty = 1;
        page.x0 = x;
        page.y0 = y;
        page.x1 = x + width;
        page.y1 = y + height;
        return;
    }
    if (x < page.x0)
        page.x0 = x;
    if (y < page.y0)
        page.y0 = y;
    if (x + width > page.x1)
        page.x1 = x + width;
    if (y + height > page.y1)
        page.y1 = y + height;
}

static void fill_atlas_glyph(const rbttext_atlas_entry &e, RBTTEXT_ATLAS_GLYPH *out)
{
    RBT_STRUCT_BASE_OUT base = out->base;
    memset(out, 0, sizeof(*out));
    out->base = base;
    out->page = e.page;
    out->x = e.x;
    out->y = e.y;
    out->width = e.width;
    out->height = e.height;
    out->plane_left = e.plane_left;
    out->plane_top = e.plane_top;
    out->plane_right = e.plane_right;
    out->plane_bottom = e.plane_bottom;
}

// Packs an image of [bounds] into [atlas], arguments checked and the glyph
// not held yet. Throws std::bad_alloc (the index).
static RBT_RESULT place_glyph(rbttext_atlas_t *atlas, rbttext_face face, uint32_t glyph, const rbttext_glyph_bounds &bounds,
                            const uint8_t *pixels, const rbttext_atlas_entry **out_entry, RBTTEXT_ERROR *error)
{
    const RBTTEXT_ATLAS_DESC &s = atlas->settings;
    rbttext_atlas_entry entry = {};
    entry.face = face;
    entry.glyph = glyph;
    entry.width = bounds.width;
    entry.height = bounds.height;
    entry.plane_left = bounds.plane_left;
    entry.plane_top = bounds.plane_top;
    entry.plane_right = bounds.plane_right;
    entry.plane_bottom = bounds.plane_bottom;
    if (bounds.width && bounds.height)
    {
        if (bounds.width > s.page_width || bounds.height > s.page_height)
            return rbttext_fail(error, RBT_RESULT_LIMIT, "glyph %u's image is %ux%u pixels, larger than a %ux%u page", glyph,
                               bounds.width, bounds.height, s.page_width, s.page_height);
        uint32_t page = 0;
        uint32_t span = 0;
        uint32_t y = 0;
        bool fits = false;
        for (; page < atlas->pages.count && !fits; page++)
            fits = skyline_fit(atlas->pages[page], s.page_width, s.page_height, bounds.width, bounds.height, &span, &y);
        if (fits)
            page--;
        else
        {
            if (atlas->pages.count >= s.max_pages)
                return rbttext_fail(error, RBT_RESULT_LIMIT, "the atlas is full at its max_pages of %u", s.max_pages);
            if (RBT_RESULT result = add_page(atlas, error))
                return result;
            page = (uint32_t)atlas->pages.count - 1;
            fits = skyline_fit(atlas->pages[page], s.page_width, s.page_height, bounds.width, bounds.height, &span, &y);
        }
        rbttext_page &target = atlas->pages[page];
        entry.page = page;
        entry.x = target.skyline[span].x;
        entry.y = y;
        if (skyline_place(target, span, bounds.width, bounds.height, y) != EQ_SUCCESS)
            return rbttext_out_of_memory(error, "packing the glyph");
        for (uint32_t row = 0; row < bounds.height; row++)
            memcpy(target.pixels + ((size_t)(entry.y + row) * s.page_width + entry.x) * 4,
                   pixels + (size_t)row * bounds.width * 4, (size_t)bounds.width * 4);
        mark_dirty(target, entry.x, entry.y, bounds.width, bounds.height);
    }
    if (atlas->entries.push(entry) != EQ_SUCCESS)
        return rbttext_out_of_memory(error, "adding the glyph");
    atlas->index.add(entry_hash(face, glyph), (uint32_t)atlas->entries.count - 1);
    *out_entry = &atlas->entries[atlas->entries.count - 1];
    return RBT_RESULT_OK;
}

// The checks of an RBTTEXT_ATLAS_DESC, for rbttext_atlas_create() and
// rbttext_atlas_load(); [name] is what the message calls it.
static RBT_RESULT check_atlas_desc(const RBTTEXT_ATLAS_DESC *desc, const char *name, RBTTEXT_ERROR *error)
{
    if (RBT_RESULT result = rbt_struct_check(&desc->base, RBT_STRUCT_TYPE_TEXT_ATLAS_DESC))
        return rbttext_fail(error, result, "%s %s", name, rbt_struct_check_message(result));
    const RBTTEXT_ATLAS_DESC &d = *desc;
    if (!isfinite(d.pixels_per_em))
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's pixels_per_em is not finite", name);
    if (d.pixels_per_em <= 0.0f)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's pixels_per_em is not above 0", name);
    if (!isfinite(d.distance_range))
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's distance_range is not finite", name);
    if (d.distance_range <= 0.0f)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's distance_range is not above 0", name);
    if (d.page_width == 0)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's page_width is 0", name);
    if (d.page_height == 0)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's page_height is 0", name);
    double cell = (double)d.pixels_per_em + (double)d.distance_range;
    if ((double)d.page_width < cell)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT,
                           "%s's page_width is less than pixels_per_em plus distance_range", name);
    if ((double)d.page_height < cell)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT,
                           "%s's page_height is less than pixels_per_em plus distance_range", name);
    if (d.max_pages == 0)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's max_pages is 0", name);
    if (d.max_edges == 0)
        return rbttext_fail(error, RBT_RESULT_INVALID_ARGUMENT, "%s's max_edges is 0", name);
    return RBT_RESULT_OK;
}

// One pass over [glyph] of the layout's face [face_index] at the atlas's
// settings, its refusal for edges worded with the atlas's cap. Throws
// std::bad_alloc.
static RBT_RESULT render_atlas_glyph(const rbttext_atlas_t *atlas, rbttext_face face, uint32_t face_index,
                                   uint32_t glyph, uint8_t *pixels, rbttext_glyph_bounds *bounds, RBTTEXT_ERROR *error)
{
    const RBTTEXT_ATLAS_DESC &s = atlas->settings;
    RBT_RESULT result = rbttext_glyph_render(face, glyph, (double)s.pixels_per_em, (double)s.distance_range,
                                             s.max_edges, pixels, bounds, error);
    if (result == RBT_RESULT_LIMIT)
        return rbttext_fail(error, RBT_RESULT_LIMIT,
                           "glyph %u of the layout's face %u is over the atlas's max_edges of %u edges", glyph,
                           face_index, s.max_edges);
    return result;
}

// Generates [glyph] of [face], the layout's face [face_index], at the
// atlas's settings and packs it, unless it is held already. Throws
// std::bad_alloc.
static RBT_RESULT add_glyph(rbttext_atlas_t *atlas, rbttext_face face, uint32_t face_index, uint32_t glyph,
                          eq::array<uint8_t> &scratch, RBTTEXT_ERROR *error)
{
    if (find_entry(atlas, face, glyph))
        return RBT_RESULT_OK;
    if (glyph >= face->metrics.glyph_count)
        return rbttext_fail(error, RBT_RESULT_NOT_FOUND,
                           "glyph %u of the layout's face %u is past the face's last glyph (%u)", glyph, face_index,
                           face->metrics.glyph_count - 1);
    rbttext_glyph_bounds bounds;
    if (RBT_RESULT result = render_atlas_glyph(atlas, face, face_index, glyph, nullptr, &bounds, error))
        return result;
    // Refused before it is generated, not after.
    if (bounds.width > atlas->settings.page_width || bounds.height > atlas->settings.page_height)
        return rbttext_fail(error, RBT_RESULT_LIMIT,
                           "glyph %u of the layout's face %u has a %ux%u-pixel image, larger than a %ux%u page", glyph,
                           face_index, bounds.width, bounds.height, atlas->settings.page_width,
                           atlas->settings.page_height);
    if (scratch.resize((size_t)bounds.width * bounds.height * 4) != EQ_SUCCESS)
        return rbttext_out_of_memory(error, "generating the glyph");
    if (bounds.width && bounds.height)
    {
        if (RBT_RESULT result = render_atlas_glyph(atlas, face, face_index, glyph, scratch.data, &bounds, error))
            return result;
    }
    const rbttext_atlas_entry *entry = nullptr;
    return place_glyph(atlas, face, glyph, bounds, scratch.data, &entry, error);
}

// ---- Saving and loading -------------------------------------------------------------

// The bytes: little-endian throughout, floats as their bits.
//   "APTXATLS", format version, generator version,
//   pixels_per_em, distance_range, page_width, page_height, max_pages,
//   face count, then per face its kind and fingerprint (3 values),
//   page count, then per page its skyline (span count, then x, y, width
//   each) and its pixels,
//   glyph count, then per glyph its face's place in the list, glyph id,
//   page, x, y, width, height and plane bounds (4 floats),
//   and last the CRC-32 of everything before it.
static const uint8_t ATLAS_MAGIC[8] = {'A', 'P', 'T', 'X', 'A', 'T', 'L', 'S'};
static const uint32_t ATLAS_FORMAT_VERSION = 1;

struct writer
{
    uint8_t *data; // null while only counting
    uint64_t size;
};

static void put32(writer &w, uint32_t v)
{
    if (w.data)
    {
        w.data[w.size] = (uint8_t)v;
        w.data[w.size + 1] = (uint8_t)(v >> 8);
        w.data[w.size + 2] = (uint8_t)(v >> 16);
        w.data[w.size + 3] = (uint8_t)(v >> 24);
    }
    w.size += 4;
}

static void put_float(writer &w, float f)
{
    uint32_t v;
    memcpy(&v, &f, sizeof(v));
    put32(w, v);
}

static void put_bytes(writer &w, const void *bytes, uint64_t size)
{
    if (w.data)
        memcpy(w.data + w.size, bytes, (size_t)size);
    w.size += size;
}

static void write_atlas(const rbttext_atlas_t *atlas, const rbttext_face *faces, uint32_t face_count,
                        const uint32_t *entry_faces, writer &w)
{
    const RBTTEXT_ATLAS_DESC &s = atlas->settings;
    put_bytes(w, ATLAS_MAGIC, sizeof(ATLAS_MAGIC));
    put32(w, ATLAS_FORMAT_VERSION);
    put32(w, RBTTEXT_GENERATOR_VERSION);
    put_float(w, s.pixels_per_em);
    put_float(w, s.distance_range);
    put32(w, s.page_width);
    put32(w, s.page_height);
    put32(w, s.max_pages);
    put32(w, face_count);
    for (uint32_t i = 0; i < face_count; i++)
    {
        put32(w, (uint32_t)faces[i]->kind);
        for (uint32_t v : faces[i]->fingerprint)
            put32(w, v);
    }
    put32(w, (uint32_t)atlas->pages.count);
    const uint64_t page_size = (uint64_t)s.page_width * s.page_height * 4;
    for (const rbttext_page &page : atlas->pages)
    {
        put32(w, (uint32_t)page.skyline.count);
        for (const rbttext_skyline &span : page.skyline)
        {
            put32(w, span.x);
            put32(w, span.y);
            put32(w, span.width);
        }
        put_bytes(w, page.pixels, page_size);
    }
    put32(w, (uint32_t)atlas->entries.count);
    for (uint32_t i = 0; i < atlas->entries.count; i++)
    {
        const rbttext_atlas_entry &e = atlas->entries[i];
        put32(w, entry_faces ? entry_faces[i] : 0);
        put32(w, e.glyph);
        put32(w, e.page);
        put32(w, e.x);
        put32(w, e.y);
        put32(w, e.width);
        put32(w, e.height);
        put_float(w, e.plane_left);
        put_float(w, e.plane_top);
        put_float(w, e.plane_right);
        put_float(w, e.plane_bottom);
    }
    uint32_t crc = w.data ? libdeflate_crc32(0, w.data, (size_t)w.size) : 0;
    put32(w, crc);
}

struct reader
{
    const uint8_t *data;
    uint64_t size;
    uint64_t at;
    bool short_read;
};

static uint32_t get32(reader &r)
{
    if (r.size - r.at < 4)
    {
        r.short_read = true;
        r.at = r.size;
        return 0;
    }
    const uint8_t *p = r.data + r.at;
    r.at += 4;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static float get_float(reader &r)
{
    uint32_t v = get32(r);
    float f;
    memcpy(&f, &v, sizeof(f));
    return f;
}

static RBT_RESULT corrupt(RBTTEXT_ERROR *error, const char *what)
{
    return rbttext_fail(error, RBT_RESULT_CORRUPT_DATA, "the saved atlas is damaged: %s", what);
}

static RBT_RESULT read_atlas(const RBTTEXT_ATLAS_LOAD_DESC &d, rbttext_atlas_t *atlas, RBTTEXT_ERROR *error)
{
    const uint8_t *data = (const uint8_t *)d.data;
    if (d.data_size < sizeof(ATLAS_MAGIC) + 8)
        return corrupt(error, "too short to be one");
    if (memcmp(data, ATLAS_MAGIC, sizeof(ATLAS_MAGIC)) != 0)
        return corrupt(error, "it doesn't start as a saved atlas does");
    reader r = {data, d.data_size, sizeof(ATLAS_MAGIC), false};
    const uint32_t format = get32(r);
    if (format != ATLAS_FORMAT_VERSION)
        return rbttext_fail(error, RBT_RESULT_UNSUPPORTED, "the atlas was saved in format version %u; this build reads %u",
                           format, ATLAS_FORMAT_VERSION);
    if (d.data_size < r.at + 8)
        return corrupt(error, "too short to be one");
    const uint64_t body = d.data_size - 4;
    const uint32_t stored_crc = (uint32_t)data[body] | ((uint32_t)data[body + 1] << 8) |
                                ((uint32_t)data[body + 2] << 16) | ((uint32_t)data[body + 3] << 24);
    if (libdeflate_crc32(0, data, (size_t)body) != stored_crc)
        return corrupt(error, "its checksum doesn't match");
    r.size = body;

    const uint32_t generator = get32(r);
    if (generator != RBTTEXT_GENERATOR_VERSION)
        return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH,
                           "the atlas was generated by generator version %u; this build is %u", generator,
                           RBTTEXT_GENERATOR_VERSION);
    const RBTTEXT_ATLAS_DESC &want = *d.atlas;
    const float ppem = get_float(r);
    const float range = get_float(r);
    const uint32_t page_width = get32(r);
    const uint32_t page_height = get32(r);
    const uint32_t max_pages = get32(r);
    if (r.short_read)
        return corrupt(error, "it ends in its settings");
    if (memcmp(&ppem, &want.pixels_per_em, sizeof(float)) != 0)
        return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH, "the atlas was saved at %g pixels per em, not %g",
                           (double)ppem, (double)want.pixels_per_em);
    if (memcmp(&range, &want.distance_range, sizeof(float)) != 0)
        return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH, "the atlas was saved with a distance range of %g, not %g",
                           (double)range, (double)want.distance_range);
    if (page_width != want.page_width)
        return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH, "the atlas was saved with pages %u wide, not %u",
                           page_width, want.page_width);
    if (page_height != want.page_height)
        return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH, "the atlas was saved with pages %u high, not %u",
                           page_height, want.page_height);
    if (max_pages != want.max_pages)
        return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH, "the atlas was saved with max_pages %u, not %u",
                           max_pages, want.max_pages);

    const uint32_t face_count = get32(r);
    if (r.short_read)
        return corrupt(error, "it ends before its faces");
    if (face_count != d.face_count)
        return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH, "the atlas was saved with %u faces, not %u", face_count,
                           d.face_count);
    for (uint32_t i = 0; i < face_count; i++)
    {
        const uint32_t kind = get32(r);
        uint32_t fingerprint[3];
        for (uint32_t &v : fingerprint)
            v = get32(r);
        if (r.short_read)
            return corrupt(error, "it ends in its faces");
        const rbttext_face face = d.faces[i];
        if (kind != (uint32_t)face->kind || memcmp(fingerprint, face->fingerprint, sizeof(fingerprint)) != 0)
            return rbttext_fail(error, RBT_RESULT_TEXT_ATLAS_MISMATCH,
                               "faces[%u] is not the face the atlas was saved with in its place", i);
    }

    const uint32_t page_count = get32(r);
    if (r.short_read)
        return corrupt(error, "it ends before its pages");
    if (page_count > max_pages)
        return corrupt(error, "it has more pages than its max_pages");
    const uint64_t page_size = (uint64_t)page_width * page_height * 4;
    for (uint32_t p = 0; p < page_count; p++)
    {
        const uint32_t spans = get32(r);
        if (r.short_read)
            return corrupt(error, "it ends in its pages");
        if (spans == 0 || spans > page_width)
            return corrupt(error, "a page's skyline is not one");
        if ((r.size - r.at) / 12 < spans)
            return corrupt(error, "it ends in a page's skyline");
        if (RBT_RESULT result = add_page(atlas, error))
            return result;
        rbttext_page &page = atlas->pages[p];
        if (page.skyline.resize(spans) != EQ_SUCCESS)
            return rbttext_out_of_memory(error, "loading the atlas");
        uint32_t expected_x = 0;
        for (uint32_t i = 0; i < spans; i++)
        {
            rbttext_skyline &span = page.skyline[i];
            span.x = get32(r);
            span.y = get32(r);
            span.width = get32(r);
            if (span.x != expected_x || span.width == 0 || span.width > page_width - span.x || span.y > page_height)
                return corrupt(error, "a page's skyline is not one");
            expected_x = span.x + span.width;
        }
        if (expected_x != page_width)
            return corrupt(error, "a page's skyline doesn't span it");
        if (r.size - r.at < page_size)
            return corrupt(error, "it ends in a page's pixels");
        memcpy(page.pixels, data + r.at, (size_t)page_size);
        r.at += page_size;
        mark_dirty(page, 0, 0, page_width, page_height);
    }

    const uint32_t glyph_count = get32(r);
    if (r.short_read)
        return corrupt(error, "it ends before its glyphs");
    if ((r.size - r.at) / 44 < glyph_count)
        return corrupt(error, "it ends in its glyphs");
    if (atlas->entries.reserve(glyph_count) != EQ_SUCCESS)
        return rbttext_out_of_memory(error, "loading the atlas");
    for (uint32_t i = 0; i < glyph_count; i++)
    {
        rbttext_atlas_entry e = {};
        const uint32_t face_index = get32(r);
        e.glyph = get32(r);
        e.page = get32(r);
        e.x = get32(r);
        e.y = get32(r);
        e.width = get32(r);
        e.height = get32(r);
        e.plane_left = get_float(r);
        e.plane_top = get_float(r);
        e.plane_right = get_float(r);
        e.plane_bottom = get_float(r);
        if (face_index >= face_count)
            return corrupt(error, "a glyph names a face past the last");
        e.face = d.faces[face_index];
        if (e.face->kind != RBTTEXT_FACE_KIND_OUTLINE || e.glyph >= e.face->metrics.glyph_count)
            return corrupt(error, "a glyph isn't one of its face's");
        if (e.width || e.height)
        {
            if (e.page >= page_count)
                return corrupt(error, "a glyph is on a page past the last");
            if (e.width > page_width || e.x > page_width - e.width || e.height > page_height ||
                e.y > page_height - e.height)
                return corrupt(error, "a glyph lies outside its page");
        }
        if (find_entry(atlas, e.face, e.glyph))
            return corrupt(error, "a glyph is listed twice");
        (void)atlas->entries.push(e);
        atlas->index.add(entry_hash(e.face, e.glyph), i);
    }
    if (r.at != r.size)
        return corrupt(error, "it has bytes after its glyphs");
    return RBT_RESULT_OK;
}

// ---- Entry points -------------------------------------------------------------------

extern "C"
{
    RBT_RESULT rbttext_generate_glyph(const RBTTEXT_GLYPH_GENERATE_DESC *desc, void *pixels, uint64_t pixels_size,
                                   RBTTEXT_GLYPH_IMAGE *out_image, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (!desc)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc is null");
        if (RBT_RESULT result = rbt_struct_check(&desc->base, RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC))
            return rbttext_fail(out_error, result, "desc %s", rbt_struct_check_message(result));
        if (RBT_RESULT result = check_generate_desc(*desc, out_error))
            return result;
        if (rbttext_missing(pixels, pixels_size))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "pixels is null with a pixels_size of %llu",
                               (unsigned long long)pixels_size);
        if (!out_image)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "out_image is null");
        if (RBT_RESULT result = rbt_struct_out_check(&out_image->base, RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE))
            return rbttext_fail(out_error, result, "out_image %s", rbt_struct_check_message(result));
        if (RBT_RESULT result = check_generate_face(*desc, out_error))
            return result;
        try
        {
            rbttext_glyph_bounds bounds;
            if (RBT_RESULT result = render_desc_glyph(*desc, nullptr, &bounds, out_error))
                return result;
            const uint64_t needed = (uint64_t)bounds.width * bounds.height * 4;
            if (pixels_size != 0 && pixels_size < needed)
                return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                                   "pixels_size is %llu bytes, and the %ux%u image needs %llu",
                                   (unsigned long long)pixels_size, bounds.width, bounds.height,
                                   (unsigned long long)needed);
            if (pixels_size != 0 && needed != 0)
            {
                if (RBT_RESULT result = render_desc_glyph(*desc, (uint8_t *)pixels, &bounds, out_error))
                    return result;
            }
            out_image->width = bounds.width;
            out_image->height = bounds.height;
            out_image->plane_left = bounds.plane_left;
            out_image->plane_top = bounds.plane_top;
            out_image->plane_right = bounds.plane_right;
            out_image->plane_bottom = bounds.plane_bottom;
            return RBT_RESULT_OK;
        }
        catch (const std::bad_alloc &)
        {
            return rbttext_out_of_memory(out_error, "generating the glyph");
        }
    }

    // Marked Thread: in the header, so no overlap check.
    RBT_RESULT rbttext_face_get_glyph_outline(rbttext_face face, uint32_t glyph, uint32_t max_segments,
                                              RBTTEXT_OUTLINE_SEGMENT *segments, uint32_t capacity,
                                              uint32_t *out_count, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (out_count)
            *out_count = 0;
        if (!face)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "face is null");
        if (RBT_STALE(face, "rbttext_face_get_glyph_outline", "face"))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "face is destroyed");
        if (face->kind != RBTTEXT_FACE_KIND_OUTLINE)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                                "face is a stroke face, whose glyphs are strokes, not outlines");
        if (glyph >= face->metrics.glyph_count)
            return rbttext_fail(out_error, RBT_RESULT_NOT_FOUND, "glyph %u is past the face's last glyph (%u)", glyph,
                                face->metrics.glyph_count - 1);
        if (max_segments == 0)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "max_segments is 0");
        if (rbttext_missing(segments, capacity))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "segments is null with a capacity of %u",
                                capacity);
        if (!out_count)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "out_count is null");

        // The counting pass finds every refusal but the last, so none of them
        // writes to [segments].
        const path_draw_result counted = draw_path(face, glyph, max_segments, nullptr, 0);
        if (counted.refused)
        {
            *out_count = UINT32_MAX;
            return rbttext_fail(out_error, RBT_RESULT_LIMIT, "glyph %u's outline is over max_segments of %u segments",
                                glyph, max_segments);
        }
        if (counted.spent)
            return rbttext_fail(out_error, RBT_RESULT_LIMIT,
                                "glyph %u's outline ran out the work budget a glyph is drawn within", glyph);
        if (counted.not_finite)
            return rbttext_fail(out_error, RBT_RESULT_TEXT_NOT_A_FONT,
                                "glyph %u's outline has a point that isn't finite", glyph);
        if (!counted.drawn)
        {
            if (!has_outline_table(face))
                return rbttext_fail(out_error, RBT_RESULT_UNSUPPORTED,
                                    "face has no outlines (no glyf, CFF or CFF2 table)");
            return rbttext_fail(out_error, RBT_RESULT_TEXT_NOT_A_FONT, "glyph %u's outline can't be read", glyph);
        }
        if (counted.count == 0 && has_colour_or_bitmap(face, glyph))
            return rbttext_fail(out_error, RBT_RESULT_UNSUPPORTED,
                                "glyph %u has no outline, but a bitmap or colour layers", glyph);
        const uint32_t count = (uint32_t)counted.count;
        if (capacity != 0 && capacity < count)
        {
            *out_count = count;
            return rbttext_fail(out_error, RBT_RESULT_LIMIT,
                                "glyph %u's outline is %u segments, over the capacity of %u", glyph, count, capacity);
        }
        if (capacity != 0)
        {
            // The writing pass, uncapped but for the count's own limit: it
            // counts all HarfBuzz gives, so a difference either way is seen.
            const path_draw_result written = draw_path(face, glyph, UINT32_MAX, segments, count);
            if (written.count != counted.count || written.refused || written.spent || written.not_finite ||
                !written.drawn)
            {
                const uint64_t stored = written.count < count ? written.count : count;
                if (stored != 0)
                    memset(segments, 0, (size_t)stored * sizeof(*segments));
                return rbttext_out_of_memory(out_error, "drawing the glyph's outline");
            }
        }
        *out_count = count;
        return RBT_RESULT_OK;
    }

    RBT_RESULT rbttext_atlas_create(const RBTTEXT_ATLAS_DESC *desc, rbttext_atlas *out_atlas, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (!out_atlas)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "out_atlas is null");
        *out_atlas = nullptr;
        if (!desc)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc is null");
        if (RBT_RESULT result = check_atlas_desc(desc, "desc", out_error))
            return result;
        rbttext_atlas_t *atlas = new_atlas(*desc);
        if (!atlas)
            return rbttext_out_of_memory(out_error, "creating the atlas");
        *out_atlas = atlas;
        return RBT_RESULT_OK;
    }

    RBT_RESULT rbttext_atlas_get_info(rbttext_atlas atlas, RBTTEXT_ATLAS_INFO *out_info)
    {
        if (!atlas)
            return RBT_RESULT_INVALID_ARGUMENT;
        if (RBT_STALE(atlas, "rbttext_atlas_get_info", "atlas"))
            return RBT_RESULT_INVALID_ARGUMENT;
        RBT_ENTER(atlas->overlap, "rbttext", "rbttext_atlas_get_info", "atlas");
        if (!out_info)
            return RBT_RESULT_INVALID_ARGUMENT;
        if (RBT_RESULT result = rbt_struct_out_check(&out_info->base, RBT_STRUCT_TYPE_TEXT_ATLAS_INFO))
            return result;
        out_info->pixels_per_em = atlas->settings.pixels_per_em;
        out_info->distance_range = atlas->settings.distance_range;
        out_info->page_width = atlas->settings.page_width;
        out_info->page_height = atlas->settings.page_height;
        out_info->page_count = (uint32_t)atlas->pages.count;
        out_info->glyph_count = (uint32_t)atlas->entries.count;
        uint32_t dirty = 0;
        for (const rbttext_page &page : atlas->pages)
            dirty += page.dirty;
        out_info->dirty_rect_count = dirty;
        return RBT_RESULT_OK;
    }

    RBT_RESULT rbttext_atlas_insert(rbttext_atlas atlas, const RBTTEXT_GLYPH_GENERATE_DESC *desc, const void *pixels,
                                 uint64_t pixels_size, RBTTEXT_ATLAS_GLYPH *out_glyph, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (!atlas)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "atlas is null");
        if (RBT_STALE(atlas, "rbttext_atlas_insert", "atlas"))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "atlas is destroyed");
        if (!desc)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc is null");
        if (RBT_RESULT result = rbt_struct_check(&desc->base, RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC))
            return rbttext_fail(out_error, result, "desc %s", rbt_struct_check_message(result));
        if (RBT_RESULT result = check_generate_desc(*desc, out_error))
            return result;
        if (rbttext_missing(pixels, pixels_size))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "pixels is null with a pixels_size of %llu",
                               (unsigned long long)pixels_size);
        if (out_glyph)
        {
            if (RBT_RESULT result = rbt_struct_out_check(&out_glyph->base, RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH))
                return rbttext_fail(out_error, result, "out_glyph %s", rbt_struct_check_message(result));
        }
        if (desc->pixels_per_em != atlas->settings.pixels_per_em)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                               "desc's pixels_per_em is %g, and the atlas's %g", (double)desc->pixels_per_em,
                               (double)atlas->settings.pixels_per_em);
        if (desc->distance_range != atlas->settings.distance_range)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                               "desc's distance_range is %g, and the atlas's %g", (double)desc->distance_range,
                               (double)atlas->settings.distance_range);
        if (RBT_RESULT result = check_generate_face(*desc, out_error))
            return result;
        try
        {
            // The size pass, before the pixels' size and the held glyph: a
            // glyph past the desc's cap is refused even if the atlas holds it.
            rbttext_glyph_bounds bounds;
            if (RBT_RESULT result = render_desc_glyph(*desc, nullptr, &bounds, out_error))
                return result;
            const uint64_t needed = (uint64_t)bounds.width * bounds.height * 4;
            if (pixels_size != needed)
                return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                                   "pixels_size is %llu bytes, and the glyph's %ux%u image is %llu",
                                   (unsigned long long)pixels_size, bounds.width, bounds.height,
                                   (unsigned long long)needed);
            const rbttext_atlas_entry *entry = find_entry(atlas, desc->face, desc->glyph);
            if (!entry)
            {
                if (RBT_RESULT result = place_glyph(atlas, desc->face, desc->glyph, bounds, (const uint8_t *)pixels,
                                                  &entry, out_error))
                    return result;
            }
            if (out_glyph)
                fill_atlas_glyph(*entry, out_glyph);
            return RBT_RESULT_OK;
        }
        catch (const std::bad_alloc &)
        {
            return rbttext_out_of_memory(out_error, "inserting the glyph");
        }
    }

    RBT_RESULT rbttext_atlas_add_layout(rbttext_atlas atlas, rbttext_layout layout, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (!atlas)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "atlas is null");
        if (RBT_STALE(atlas, "rbttext_atlas_add_layout", "atlas"))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "atlas is destroyed");
        if (!layout)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "layout is null");
        if (RBT_STALE(layout, "rbttext_atlas_add_layout", "layout"))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "layout is destroyed");
        if (!layout->chain)
            return RBT_RESULT_OK; // empty: nothing to add
        if (layout->chain->kind != RBTTEXT_FACE_KIND_OUTLINE)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                               "layout was built with stroke faces, which have no distance fields");
        try
        {
            eq::array<uint8_t> scratch;
            for (const RBTTEXT_GLYPH &g : layout->glyphs)
            {
                if (RBT_RESULT result =
                        add_glyph(atlas, layout->chain->faces[g.face_index], g.face_index, g.glyph, scratch, out_error))
                    return result;
            }
            return RBT_RESULT_OK;
        }
        catch (const std::bad_alloc &)
        {
            return rbttext_out_of_memory(out_error, "adding the layout's glyphs");
        }
    }

    RBT_RESULT rbttext_atlas_find_glyph(rbttext_atlas atlas, rbttext_face face, uint32_t glyph,
                                     RBTTEXT_ATLAS_GLYPH *out_glyph)
    {
        if (!atlas)
            return RBT_RESULT_INVALID_ARGUMENT;
        if (RBT_STALE(atlas, "rbttext_atlas_find_glyph", "atlas"))
            return RBT_RESULT_INVALID_ARGUMENT;
        RBT_ENTER(atlas->overlap, "rbttext", "rbttext_atlas_find_glyph", "atlas");
        if (!face)
            return RBT_RESULT_INVALID_ARGUMENT;
        if (RBT_STALE(face, "rbttext_atlas_find_glyph", "face"))
            return RBT_RESULT_INVALID_ARGUMENT;
        if (!out_glyph)
            return RBT_RESULT_INVALID_ARGUMENT;
        if (RBT_RESULT result = rbt_struct_out_check(&out_glyph->base, RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH))
            return result;
        const rbttext_atlas_entry *entry = find_entry(atlas, face, glyph);
        if (!entry)
            return RBT_RESULT_NOT_FOUND;
        fill_atlas_glyph(*entry, out_glyph);
        return RBT_RESULT_OK;
    }

    RBT_RESULT rbttext_atlas_get_page(rbttext_atlas atlas, uint32_t page, const void **out_pixels)
    {
        if (!atlas)
            return RBT_RESULT_INVALID_ARGUMENT;
        if (RBT_STALE(atlas, "rbttext_atlas_get_page", "atlas"))
            return RBT_RESULT_INVALID_ARGUMENT;
        RBT_ENTER(atlas->overlap, "rbttext", "rbttext_atlas_get_page", "atlas");
        if (!out_pixels)
            return RBT_RESULT_INVALID_ARGUMENT;
        *out_pixels = nullptr;
        if (page >= atlas->pages.count)
            return RBT_RESULT_NOT_FOUND;
        *out_pixels = atlas->pages[page].pixels;
        return RBT_RESULT_OK;
    }

    RBT_RESULT rbttext_atlas_take_dirty(rbttext_atlas atlas, RBTTEXT_DIRTY_RECT *rects, uint32_t capacity,
                                     uint32_t *out_count)
    {
        if (!atlas)
            return RBT_RESULT_INVALID_ARGUMENT;
        if (RBT_STALE(atlas, "rbttext_atlas_take_dirty", "atlas"))
            return RBT_RESULT_INVALID_ARGUMENT;
        RBT_ENTER(atlas->overlap, "rbttext", "rbttext_atlas_take_dirty", "atlas");
        if (rbttext_missing(rects, capacity))
            return RBT_RESULT_INVALID_ARGUMENT;
        if (!out_count)
            return RBT_RESULT_INVALID_ARGUMENT;
        uint32_t taken = 0;
        for (uint32_t p = 0; p < atlas->pages.count && taken < capacity; p++)
        {
            rbttext_page &page = atlas->pages[p];
            if (!page.dirty)
                continue;
            RBTTEXT_DIRTY_RECT &rect = rects[taken++];
            rect.page = p;
            rect.x = page.x0;
            rect.y = page.y0;
            rect.width = page.x1 - page.x0;
            rect.height = page.y1 - page.y0;
            page.dirty = 0;
        }
        *out_count = taken;
        return RBT_RESULT_OK;
    }

    RBT_RESULT rbttext_atlas_save(rbttext_atlas atlas, const rbttext_face *faces, uint32_t face_count, void *buffer,
                               uint64_t capacity, uint64_t *out_size, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (!atlas)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "atlas is null");
        if (RBT_STALE(atlas, "rbttext_atlas_save", "atlas"))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "atlas is destroyed");
        RBT_ENTER(atlas->overlap, "rbttext", "rbttext_atlas_save", "atlas");
        if (rbttext_missing(faces, face_count))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "faces is null with a face_count of %u", face_count);
        for (uint32_t i = 0; i < face_count; i++)
        {
            if (!faces[i])
                return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "faces[%u] is null", i);
            for (uint32_t j = 0; j < i; j++)
            {
                if (faces[i] == faces[j])
                    return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "faces[%u] is faces[%u] again", i, j);
            }
        }
        if (rbttext_missing(buffer, capacity))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "buffer is null with a capacity of %llu",
                               (unsigned long long)capacity);
        if (!out_size)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "out_size is null");
        *out_size = 0;
        // Each glyph's face, as its place in [faces].
        eq::array<uint32_t> entry_faces;
        if (entry_faces.resize(atlas->entries.count) != EQ_SUCCESS)
            return rbttext_out_of_memory(out_error, "saving the atlas");
        for (uint32_t i = 0; i < atlas->entries.count; i++)
        {
            const rbttext_face face = atlas->entries[i].face;
            uint32_t place = face_count;
            for (uint32_t f = 0; f < face_count && place == face_count; f++)
            {
                if (faces[f] == face)
                    place = f;
            }
            if (place == face_count)
                return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT,
                                   "the atlas holds glyph %u of a face that isn't in faces", atlas->entries[i].glyph);
            entry_faces[i] = place;
        }
        writer counter = {nullptr, 0};
        write_atlas(atlas, faces, face_count, entry_faces.data, counter);
        *out_size = counter.size;
        if (capacity == 0)
            return RBT_RESULT_OK;
        if (capacity < counter.size)
            return rbttext_fail(out_error, RBT_RESULT_LIMIT, "capacity is %llu bytes, and the atlas needs %llu",
                               (unsigned long long)capacity, (unsigned long long)counter.size);
        writer out = {(uint8_t *)buffer, 0};
        write_atlas(atlas, faces, face_count, entry_faces.data, out);
        return RBT_RESULT_OK;
    }

    RBT_RESULT rbttext_atlas_load(const RBTTEXT_ATLAS_LOAD_DESC *desc, rbttext_atlas *out_atlas, RBTTEXT_ERROR *out_error)
    {
        rbttext_clear_error(out_error);
        if (!out_atlas)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "out_atlas is null");
        *out_atlas = nullptr;
        if (!desc)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc is null");
        if (RBT_RESULT result = rbt_struct_check(&desc->base, RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC))
            return rbttext_fail(out_error, result, "desc %s", rbt_struct_check_message(result));
        const RBTTEXT_ATLAS_LOAD_DESC &d = *desc;
        if (!d.atlas)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc's atlas is null");
        if (RBT_RESULT result = check_atlas_desc(d.atlas, "desc's atlas", out_error))
            return result;
        if (!d.data)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc's data is null");
        if (d.data_size == 0)
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc's data_size is 0");
        if (rbttext_missing(d.faces, d.face_count))
            return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "desc's faces is null with a face_count of %u",
                               d.face_count);
        for (uint32_t i = 0; i < d.face_count; i++)
        {
            if (!d.faces[i])
                return rbttext_fail(out_error, RBT_RESULT_INVALID_ARGUMENT, "faces[%u] is null", i);
        }
        rbttext_atlas_t *atlas = new_atlas(*d.atlas);
        if (!atlas)
            return rbttext_out_of_memory(out_error, "loading the atlas");
        RBT_RESULT result;
        try
        {
            result = read_atlas(d, atlas, out_error);
        }
        catch (const std::bad_alloc &)
        {
            result = rbttext_out_of_memory(out_error, "loading the atlas");
        }
        if (result != RBT_RESULT_OK)
        {
            delete_atlas(atlas);
            return result;
        }
        *out_atlas = atlas;
        return RBT_RESULT_OK;
    }

    void rbttext_atlas_destroy(rbttext_atlas atlas)
    {
        if (!atlas)
            return;
        if (RBT_STALE(atlas, "rbttext_atlas_destroy", "atlas"))
            return;
        delete_atlas(atlas);
    }
}
