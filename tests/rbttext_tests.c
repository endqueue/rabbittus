// Headless tests for Rabbittus Text (include/text/rbttext.h): the contract, as the
// implementation will have to meet it.
//
// Written in C on purpose: rbttext.h is a C front end, and this proves it
// compiles and links as one.
//
// Written before the implementation (RBTTEXT_TODO.md, the contract pass), and
// not to be edited by it. Two kinds of test:
//   - Argument checks, which every call makes before anything else and
//     which pass today.
//   - Behaviour: shaping, fallback, .notdef, wrapping, ligatures, kerning,
//     bidirectional runs, single-stroke faces, distance fields, packing,
//     dirty rectangles, saving and loading. Each is written against the
//     real behaviour. A call that returns RBT_RESULT_NOT_IMPLEMENTED marks
//     its test pending and ends it; anything else is checked. So the
//     implementation turns them on call by call, without touching this file.
//
// The fonts are built here, byte by byte (build_font()): two small TrueType
// fonts and a collection of both, with glyph ids, advances, outlines, a
// kerning pair and a ligature chosen so that every expected position is an
// exact binary fraction, and compared with ==. Run with --write-fonts <dir>
// to write them out for a font tool to check.

#include "text/rbttext.h"
#include "rbttext_sfnt_read.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures = 0;
static const char *current_test = "";

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("FAIL %s (%s:%d): %s\n", current_test, __FILE__, __LINE__, #condition);                           \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// ---- Pending tests ----------------------------------------------------------------

static bool test_pending = false;

// Marks the current test pending: a call it needs returned
// RBT_RESULT_NOT_IMPLEMENTED.
static void mark_pending(int line)
{
    if (!test_pending)
        printf("PENDING %s (%s:%d): not implemented yet\n", current_test, __FILE__, line);
    test_pending = true;
}

// True if [result] is from a built call; marks the test pending if not.
static bool built(RBT_RESULT result, int line)
{
    if (result == RBT_RESULT_NOT_IMPLEMENTED)
    {
        mark_pending(line);
        return false;
    }
    return true;
}

#define BUILT(result) built((result), __LINE__)

// ---- What a test made, destroyed when it ends ---------------------------------------

#define MAX_TRACKED 64

static rbttext_face tracked_faces[MAX_TRACKED];
static int tracked_face_count = 0;
static rbttext_chain tracked_chains[MAX_TRACKED];
static int tracked_chain_count = 0;
static rbttext_layout tracked_layouts[MAX_TRACKED];
static int tracked_layout_count = 0;
static rbttext_atlas tracked_atlases[MAX_TRACKED];
static int tracked_atlas_count = 0;
static void *tracked_memory[MAX_TRACKED];
static int tracked_memory_count = 0;

static void track_face(rbttext_face face)
{
    if (face && tracked_face_count < MAX_TRACKED)
        tracked_faces[tracked_face_count++] = face;
}

static void track_chain(rbttext_chain chain)
{
    if (chain && tracked_chain_count < MAX_TRACKED)
        tracked_chains[tracked_chain_count++] = chain;
}

static void track_layout(rbttext_layout layout)
{
    if (layout && tracked_layout_count < MAX_TRACKED)
        tracked_layouts[tracked_layout_count++] = layout;
}

static void track_atlas(rbttext_atlas atlas)
{
    if (atlas && tracked_atlas_count < MAX_TRACKED)
        tracked_atlases[tracked_atlas_count++] = atlas;
}

static void *track_memory(size_t size)
{
    void *memory = calloc(1, size ? size : 1);
    if (memory && tracked_memory_count < MAX_TRACKED)
        tracked_memory[tracked_memory_count++] = memory;
    return memory;
}

static void destroy_tracked(void)
{
    for (int i = 0; i < tracked_layout_count; i++)
        rbttext_layout_destroy(tracked_layouts[i]);
    for (int i = 0; i < tracked_atlas_count; i++)
        rbttext_atlas_destroy(tracked_atlases[i]);
    for (int i = 0; i < tracked_chain_count; i++)
        rbttext_chain_destroy(tracked_chains[i]);
    for (int i = 0; i < tracked_face_count; i++)
        rbttext_face_destroy(tracked_faces[i]);
    for (int i = 0; i < tracked_memory_count; i++)
        free(tracked_memory[i]);
    tracked_face_count = 0;
    tracked_chain_count = 0;
    tracked_layout_count = 0;
    tracked_atlas_count = 0;
    tracked_memory_count = 0;
}

// ---- Building fonts -------------------------------------------------------------------

typedef struct Bytes
{
    uint8_t data[16384];
    uint32_t size;
    bool overflowed; // a write past data was dropped: no test reads such bytes
} Bytes;

static void put8(Bytes *b, uint32_t v)
{
    const uint32_t at = b->size++;
    if (at < sizeof(b->data))
        b->data[at] = (uint8_t)v;
    else
        b->overflowed = true;
}

static void put16(Bytes *b, uint32_t v)
{
    put8(b, v >> 8);
    put8(b, v);
}

static void put32(Bytes *b, uint32_t v)
{
    put16(b, v >> 16);
    put16(b, v);
}

static void put_tag(Bytes *b, const char *tag)
{
    for (int i = 0; i < 4; i++)
        put8(b, (uint8_t)tag[i]);
}

static void pad4(Bytes *b)
{
    while (b->size % 4)
        put8(b, 0);
}

static void set16(Bytes *b, uint32_t at, uint32_t v)
{
    b->data[at] = (uint8_t)(v >> 8);
    b->data[at + 1] = (uint8_t)v;
}

static void set32(Bytes *b, uint32_t at, uint32_t v)
{
    set16(b, at, v >> 16);
    set16(b, at + 2, v);
}

static uint32_t table_checksum(const uint8_t *data, uint32_t size)
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < size; i += 4)
    {
        uint32_t word = 0;
        for (uint32_t j = 0; j < 4; j++)
            word = (word << 8) | (i + j < size ? data[i + j] : 0);
        sum += word;
    }
    return sum;
}

// One point of an outline glyph: TrueType's on- or off-curve point.
typedef struct TestPoint
{
    int16_t x, y;
    bool on;
} TestPoint;

// One glyph of a test font: a rectangle, nothing, or (with contour_count
// above 0) an outline: each contour's last point in ends, the points in
// order (card A106's edges font only, so the other fonts' bytes don't move).
typedef struct TestGlyph
{
    uint32_t codepoint; // 0: not in the character map
    uint16_t advance;
    bool empty;
    int16_t x0, y0, x1, y1;
    uint16_t contour_count;
    const uint16_t *ends;
    const TestPoint *points;
} TestGlyph;

typedef struct TestFont
{
    const TestGlyph *glyphs;
    uint16_t glyph_count;
    uint32_t revision; // 16.16, part of the face's fingerprint
    bool kern;         // a kerning pair, kern_left then kern_right, by kern_value
    uint16_t kern_left, kern_right;
    int16_t kern_value;
    bool liga; // a 'liga' ligature, liga_first liga_second -> liga_glyph
    uint16_t liga_first, liga_second, liga_glyph;
} TestFont;

// Every test font: 1024 units per em, ascender 768, descender -256, no line
// gap, so that a line is exactly one em and every position below is an
// exact binary fraction.
#define UPEM 1024

// Font A, 9 glyphs.
#define A_NOTDEF 0
#define A_SPACE 1
#define A_LOWER_A 2
#define A_LOWER_B 3
#define A_LOWER_F 4
#define A_LOWER_I 5
#define A_FI 6
#define A_UPPER_A 7
#define A_UPPER_V 8
static const TestGlyph font_a_glyphs[] = {
    {0, 512, false, 64, 0, 448, 704},     // .notdef
    {0x20, 256, true, 0, 0, 0, 0},        // space
    {0x61, 512, false, 64, 0, 448, 384},  // a: a square, 0.375 em a side
    {0x62, 512, false, 64, 0, 448, 704},  // b
    {0x66, 320, false, 64, 0, 256, 704},  // f
    {0x69, 192, false, 64, 0, 128, 448},  // i
    {0, 512, false, 64, 0, 448, 704},     // f_i, reached only through 'liga'
    {0x41, 640, false, 32, 0, 608, 704},  // A
    {0x56, 640, false, 32, 0, 608, 704},  // V
};
static const TestFont font_a_spec = {font_a_glyphs, 9, 0x00010000, true, A_UPPER_A, A_UPPER_V, -128,
                                     true, A_LOWER_F, A_LOWER_I, A_FI};

// Font B, 6 glyphs: the fallback.
#define B_NOTDEF 0
#define B_LOWER_A 1
#define B_LOWER_Z 2
#define B_HAN_ONE 3
#define B_ALEF 4
#define B_BET 5
static const TestGlyph font_b_glyphs[] = {
    {0, 512, false, 64, 0, 448, 704},        // .notdef
    {0x61, 768, false, 64, 0, 704, 384},     // a, wider than font A's
    {0x7A, 384, false, 64, 0, 320, 384},     // z
    {0x4E00, 1024, false, -128, 256, 1152, 448}, // U+4E00, a bar 1.25 em wide: wider than an em
    {0x5D0, 512, false, 64, 0, 448, 448},    // U+05D0 HEBREW LETTER ALEF
    {0x5D1, 384, false, 64, 0, 320, 448},    // U+05D1 HEBREW LETTER BET
};
static const TestFont font_b_spec = {font_b_glyphs, 6, 0x00020000, false, 0, 0, 0, false, 0, 0, 0};

// The edges font, 7 glyphs (card A106: rbttext.h, "Edges"), outlines only,
// at codepoints neither font above has, so a chain of font A then this one
// lays them out from its second face. Its glyphs, by the edges each counts:
#define E_SQUARE 1        // 'x': font A's 'a' as an outline: 4 lines, 4
#define E_QUAD 2          // 'y': one quadratic (on, off), counted 3
#define E_TEAR 3          // 'w': a teardrop (on, off, on): 2 segments, counted 6
#define E_QUAD_SQUARE 4   // 'q': the quadratic and the square: 7
#define E_TEAR_SQUARE 5   // 'r': the teardrop and the square: 10
#define E_EMPTY_SQUARE 6  // 'e': 5,000 one-point contours, then the square: 4
#define E_EMPTY_CONTOURS 5000
static const uint16_t e_square_ends[1] = {3};
static const TestPoint e_square_points[4] = {{64, 0, true}, {64, 384, true}, {448, 384, true}, {448, 0, true}};
static const uint16_t e_quad_ends[1] = {1};
static const TestPoint e_quad_points[2] = {{64, 0, true}, {256, 384, false}};
static const uint16_t e_tear_ends[1] = {2};
static const TestPoint e_tear_points[3] = {{64, 0, true}, {256, 384, false}, {448, 0, true}};
static const uint16_t e_quad_square_ends[2] = {1, 5};
static const TestPoint e_quad_square_points[6] = {{64, 0, true},    {256, 384, false}, {64, 0, true},
                                                  {64, 384, true}, {448, 384, true},  {448, 0, true}};
static const uint16_t e_tear_square_ends[2] = {2, 6};
static const TestPoint e_tear_square_points[7] = {{64, 0, true},    {256, 384, false}, {448, 0, true}, {64, 0, true},
                                                  {64, 384, true}, {448, 384, true},  {448, 0, true}};
static uint16_t e_empty_ends[E_EMPTY_CONTOURS + 1];       // made by build_fonts()
static TestPoint e_empty_points[E_EMPTY_CONTOURS + 4];
static const TestGlyph font_edges_glyphs[] = {
    {0, 512, false, 0, 0, 0, 0, 1, e_square_ends, e_square_points},                          // .notdef
    {0x78, 512, false, 0, 0, 0, 0, 1, e_square_ends, e_square_points},                       // x
    {0x79, 512, false, 0, 0, 0, 0, 1, e_quad_ends, e_quad_points},                           // y
    {0x77, 512, false, 0, 0, 0, 0, 1, e_tear_ends, e_tear_points},                           // w
    {0x71, 512, false, 0, 0, 0, 0, 2, e_quad_square_ends, e_quad_square_points},             // q
    {0x72, 512, false, 0, 0, 0, 0, 2, e_tear_square_ends, e_tear_square_points},             // r
    {0x65, 512, false, 0, 0, 0, 0, E_EMPTY_CONTOURS + 1, e_empty_ends, e_empty_points},      // e
};
static const TestFont font_edges_spec = {font_edges_glyphs, 7, 0x00030000, false, 0, 0, 0, false, 0, 0, 0};

typedef struct Table
{
    const char *tag;
    Bytes bytes;
} Table;

static Table font_tables[16];

static void build_head(Bytes *b, const TestFont *f)
{
    put32(b, 0x00010000);
    put32(b, f->revision);
    put32(b, 0); // checkSumAdjustment, set once the font is whole
    put32(b, 0x5F0F3CF5);
    put16(b, 0x000B);
    put16(b, UPEM);
    put32(b, 0);
    put32(b, 0); // created
    put32(b, 0);
    put32(b, 0); // modified
    put16(b, (uint16_t)-128);
    put16(b, 0);
    put16(b, 1152);
    put16(b, 704);
    put16(b, 0);  // macStyle
    put16(b, 8);  // lowestRecPPEM
    put16(b, 2);  // fontDirectionHint
    put16(b, 1);  // indexToLocFormat: long
    put16(b, 0);  // glyphDataFormat
}

static void build_hhea(Bytes *b, const TestFont *f)
{
    uint16_t max_advance = 0;
    for (uint16_t i = 0; i < f->glyph_count; i++)
        if (f->glyphs[i].advance > max_advance)
            max_advance = f->glyphs[i].advance;
    put32(b, 0x00010000);
    put16(b, 768);
    put16(b, (uint16_t)-256);
    put16(b, 0);
    put16(b, max_advance);
    put16(b, (uint16_t)-128); // minLeftSideBearing
    put16(b, (uint16_t)-128); // minRightSideBearing
    put16(b, 1152);           // xMaxExtent
    put16(b, 1);              // caretSlopeRise
    put16(b, 0);
    put16(b, 0);
    for (int i = 0; i < 4; i++)
        put16(b, 0);
    put16(b, 0);
    put16(b, f->glyph_count);
}

static void build_maxp(Bytes *b, const TestFont *f)
{
    put32(b, 0x00010000);
    put16(b, f->glyph_count);
    put16(b, 4); // maxPoints
    put16(b, 1); // maxContours
    put16(b, 0);
    put16(b, 0);
    put16(b, 2); // maxZones
    for (int i = 0; i < 8; i++)
        put16(b, 0);
}

static void build_os2(Bytes *b, const TestFont *f)
{
    uint32_t first = 0xFFFF, last = 0;
    for (uint16_t i = 0; i < f->glyph_count; i++)
    {
        uint32_t c = f->glyphs[i].codepoint;
        if (!c)
            continue;
        if (c < first)
            first = c;
        if (c > last)
            last = c;
    }
    put16(b, 4);   // version
    put16(b, 512); // xAvgCharWidth
    put16(b, 400);
    put16(b, 5);
    put16(b, 0); // fsType
    for (int i = 0; i < 8; i++)
        put16(b, 0); // sub- and superscript sizes and offsets
    put16(b, 64);    // yStrikeoutSize
    put16(b, 320);   // yStrikeoutPosition
    put16(b, 0);     // sFamilyClass
    for (int i = 0; i < 10; i++)
        put8(b, 0); // panose
    put32(b, 1);
    put32(b, 0);
    put32(b, 0);
    put32(b, 0);
    put_tag(b, "NONE");
    put16(b, 0x00C0); // REGULAR | USE_TYPO_METRICS
    put16(b, first);
    put16(b, last);
    put16(b, 768);
    put16(b, (uint16_t)-256);
    put16(b, 0);
    put16(b, 768); // usWinAscent
    put16(b, 256); // usWinDescent
    put32(b, 1);
    put32(b, 0);
    put16(b, 448); // sxHeight
    put16(b, 704); // sCapHeight
    put16(b, 0);
    put16(b, 0x20);
    put16(b, 2);
}

static void build_post(Bytes *b)
{
    put32(b, 0x00030000);
    put32(b, 0);
    put16(b, (uint16_t)-128); // underlinePosition
    put16(b, 64);             // underlineThickness
    for (int i = 0; i < 5; i++)
        put32(b, 0);
}

static void build_name(Bytes *b)
{
    put16(b, 0);
    put16(b, 0);
    put16(b, 6);
}

static void build_cmap(Bytes *b, const TestFont *f)
{
    // Format 4, one segment per codepoint, sorted, then the 0xFFFF end.
    uint32_t codes[32];
    uint16_t gids[32];
    uint16_t n = 0;
    for (uint16_t g = 0; g < f->glyph_count; g++)
    {
        if (!f->glyphs[g].codepoint)
            continue;
        uint16_t at = n++;
        while (at > 0 && codes[at - 1] > f->glyphs[g].codepoint)
        {
            codes[at] = codes[at - 1];
            gids[at] = gids[at - 1];
            at--;
        }
        codes[at] = f->glyphs[g].codepoint;
        gids[at] = g;
    }
    uint16_t segments = (uint16_t)(n + 1);
    uint16_t search = 1, selector = 0;
    while (search * 2 <= segments)
    {
        search *= 2;
        selector++;
    }
    search *= 2;
    put16(b, 0);
    put16(b, 1);
    put16(b, 3);
    put16(b, 1);
    put32(b, 12);
    put16(b, 4);
    put16(b, 16 + 8 * segments);
    put16(b, 0);
    put16(b, segments * 2);
    put16(b, search);
    put16(b, selector);
    put16(b, segments * 2 - search);
    for (uint16_t i = 0; i < n; i++)
        put16(b, codes[i]);
    put16(b, 0xFFFF);
    put16(b, 0);
    for (uint16_t i = 0; i < n; i++)
        put16(b, codes[i]);
    put16(b, 0xFFFF);
    for (uint16_t i = 0; i < n; i++)
        put16(b, (uint16_t)(gids[i] - codes[i]));
    put16(b, 1);
    for (uint16_t i = 0; i < segments; i++)
        put16(b, 0);
}

// An outline glyph's glyf entry: its bounds, contour ends, no
// instructions, then flags run-length coded (a point's delta of 0 stored as
// "the same", so 5,000 points at one place take a few bytes) and each
// delta that isn't 0 in 16 bits. Returns the glyph's xMin, for hmtx.
static int16_t put_outline(Bytes *glyf, const TestGlyph *g)
{
    const uint32_t n = (uint32_t)g->ends[g->contour_count - 1] + 1;
    int16_t x0 = g->points[0].x, y0 = g->points[0].y, x1 = x0, y1 = y0;
    for (uint32_t i = 1; i < n; i++)
    {
        const TestPoint *p = &g->points[i];
        x0 = p->x < x0 ? p->x : x0;
        y0 = p->y < y0 ? p->y : y0;
        x1 = p->x > x1 ? p->x : x1;
        y1 = p->y > y1 ? p->y : y1;
    }
    put16(glyf, g->contour_count);
    put16(glyf, (uint16_t)x0);
    put16(glyf, (uint16_t)y0);
    put16(glyf, (uint16_t)x1);
    put16(glyf, (uint16_t)y1);
    for (uint16_t c = 0; c < g->contour_count; c++)
        put16(glyf, g->ends[c]);
    put16(glyf, 0);
    uint8_t previous = 0;
    uint32_t run = 0;
    for (uint32_t i = 0; i <= n; i++)
    {
        uint8_t flag = 0;
        if (i < n)
        {
            const int dx = g->points[i].x - (i ? g->points[i - 1].x : 0);
            const int dy = g->points[i].y - (i ? g->points[i - 1].y : 0);
            flag = (uint8_t)((g->points[i].on ? 0x01 : 0) | (dx == 0 ? 0x10 : 0) | (dy == 0 ? 0x20 : 0));
        }
        if (i > 0 && (i == n || flag != previous || run == 256))
        {
            if (run > 1)
            {
                put8(glyf, previous | 0x08u);
                put8(glyf, run - 1);
            }
            else
                put8(glyf, previous);
            run = 0;
        }
        previous = flag;
        run++;
    }
    for (uint32_t i = 0; i < n; i++)
    {
        const int dx = g->points[i].x - (i ? g->points[i - 1].x : 0);
        if (dx != 0)
            put16(glyf, (uint16_t)dx);
    }
    for (uint32_t i = 0; i < n; i++)
    {
        const int dy = g->points[i].y - (i ? g->points[i - 1].y : 0);
        if (dy != 0)
            put16(glyf, (uint16_t)dy);
    }
    pad4(glyf);
    return x0;
}

static void build_glyf_loca_hmtx(Bytes *glyf, Bytes *loca, Bytes *hmtx, const TestFont *f)
{
    for (uint16_t i = 0; i < f->glyph_count; i++)
    {
        const TestGlyph *g = &f->glyphs[i];
        put32(loca, glyf->size);
        put16(hmtx, g->advance);
        if (g->contour_count)
        {
            put16(hmtx, (uint16_t)put_outline(glyf, g));
            continue;
        }
        put16(hmtx, (uint16_t)(g->empty ? 0 : g->x0));
        if (g->empty)
            continue;
        // One rectangle, clockwise (TrueType's outer direction), every
        // coordinate a 16-bit delta.
        put16(glyf, 1);
        put16(glyf, (uint16_t)g->x0);
        put16(glyf, (uint16_t)g->y0);
        put16(glyf, (uint16_t)g->x1);
        put16(glyf, (uint16_t)g->y1);
        put16(glyf, 3);
        put16(glyf, 0);
        for (int p = 0; p < 4; p++)
            put8(glyf, 0x01);
        put16(glyf, (uint16_t)g->x0);
        put16(glyf, 0);
        put16(glyf, (uint16_t)(g->x1 - g->x0));
        put16(glyf, 0);
        put16(glyf, (uint16_t)g->y0);
        put16(glyf, (uint16_t)(g->y1 - g->y0));
        put16(glyf, 0);
        put16(glyf, (uint16_t)(g->y0 - g->y1));
        pad4(glyf);
    }
    put32(loca, glyf->size);
}

static void build_kern(Bytes *b, const TestFont *f)
{
    put16(b, 0);
    put16(b, 1);
    put16(b, 0);
    put16(b, 20);
    put16(b, 0x0001);
    put16(b, 1);
    put16(b, 6);
    put16(b, 0);
    put16(b, 0);
    put16(b, f->kern_left);
    put16(b, f->kern_right);
    put16(b, (uint16_t)f->kern_value);
}

static void build_gsub(Bytes *b, const TestFont *f)
{
    // Header, then a ScriptList (DFLT, its default LangSys using feature
    // 0), a FeatureList ('liga', lookup 0) and a LookupList (one
    // LigatureSubst), at the offsets written out below.
    put16(b, 1);
    put16(b, 0);
    put16(b, 10);
    put16(b, 30);
    put16(b, 44);
    // ScriptList at 10.
    put16(b, 1);
    put_tag(b, "DFLT");
    put16(b, 8);
    put16(b, 4); // Script: defaultLangSys
    put16(b, 0);
    put16(b, 0); // LangSys
    put16(b, 0xFFFF);
    put16(b, 1);
    put16(b, 0);
    // FeatureList at 30.
    put16(b, 1);
    put_tag(b, "liga");
    put16(b, 8);
    put16(b, 0); // Feature
    put16(b, 1);
    put16(b, 0);
    // LookupList at 44.
    put16(b, 1);
    put16(b, 4);
    put16(b, 4); // Lookup: type 4, ligature substitution
    put16(b, 0);
    put16(b, 1);
    put16(b, 8);
    put16(b, 1); // LigatureSubstFormat1
    put16(b, 8);
    put16(b, 1);
    put16(b, 14);
    put16(b, 1); // Coverage format 1
    put16(b, 1);
    put16(b, f->liga_first);
    put16(b, 1); // LigatureSet
    put16(b, 4);
    put16(b, f->liga_glyph); // Ligature
    put16(b, 2);
    put16(b, f->liga_second);
}

// Builds [f] into [out] at [out]'s end, its table offsets counted from the
// start of [out] (so a collection's fonts can follow each other), with
// [extra_count] tables of [extra] beside its own, sorted in by tag (a tag
// may repeat one of the font's, for the directory tests).
static void build_font_with(Bytes *out, const TestFont *f, const Table *extra, int extra_count)
{
    int n = 0;
    memset(font_tables, 0, sizeof(font_tables));
    // Tags in ascending byte order, as the table directory needs them.
    if (f->liga)
    {
        font_tables[n].tag = "GSUB";
        build_gsub(&font_tables[n++].bytes, f);
    }
    font_tables[n].tag = "OS/2";
    build_os2(&font_tables[n++].bytes, f);
    font_tables[n].tag = "cmap";
    build_cmap(&font_tables[n++].bytes, f);
    int glyf = n;
    font_tables[n++].tag = "glyf";
    int head = n;
    font_tables[n].tag = "head";
    build_head(&font_tables[n++].bytes, f);
    font_tables[n].tag = "hhea";
    build_hhea(&font_tables[n++].bytes, f);
    int hmtx = n;
    font_tables[n++].tag = "hmtx";
    if (f->kern)
    {
        font_tables[n].tag = "kern";
        build_kern(&font_tables[n++].bytes, f);
    }
    int loca = n;
    font_tables[n++].tag = "loca";
    font_tables[n].tag = "maxp";
    build_maxp(&font_tables[n++].bytes, f);
    font_tables[n].tag = "name";
    build_name(&font_tables[n++].bytes);
    font_tables[n].tag = "post";
    build_post(&font_tables[n++].bytes);
    build_glyf_loca_hmtx(&font_tables[glyf].bytes, &font_tables[loca].bytes, &font_tables[hmtx].bytes, f);
    // The extra tables, each moved down past the tags above it (stable, so
    // a repeated tag lands after the font's own).
    const int own = n;
    for (int e = 0; e < extra_count && n < (int)(sizeof(font_tables) / sizeof(font_tables[0])); e++)
    {
        int at = n++;
        font_tables[at] = extra[e];
        while (at > 0 && memcmp(font_tables[at - 1].tag, font_tables[at].tag, 4) > 0)
        {
            Table swap = font_tables[at - 1];
            font_tables[at - 1] = font_tables[at];
            font_tables[at] = swap;
            if (at - 1 == head)
                head = at;
            at--;
        }
    }
    if (n - own < extra_count)
        out->overflowed = true;

    uint32_t start = out->size;
    uint16_t search = 1, selector = 0;
    while (search * 2 <= n)
    {
        search *= 2;
        selector++;
    }
    put32(out, 0x00010000);
    put16(out, (uint32_t)n);
    put16(out, search * 16u);
    put16(out, selector);
    put16(out, (uint32_t)n * 16u - search * 16u);
    uint32_t directory = out->size;
    for (int i = 0; i < n; i++)
    {
        put32(out, 0);
        put32(out, 0);
        put32(out, 0);
        put32(out, 0);
    }
    uint32_t head_at = 0;
    for (int i = 0; i < n; i++)
    {
        Bytes *t = &font_tables[i].bytes;
        uint32_t at = out->size;
        if (i == head)
            head_at = at;
        for (uint32_t j = 0; j < t->size; j++)
            put8(out, t->data[j]);
        pad4(out);
        uint32_t record = directory + (uint32_t)i * 16u;
        for (int c = 0; c < 4; c++)
            out->data[record + c] = (uint8_t)font_tables[i].tag[c];
        set32(out, record + 4, table_checksum(t->data, t->size));
        set32(out, record + 8, at);
        set32(out, record + 12, t->size);
    }
    set32(out, head_at + 8, 0xB1B0AFBAu - table_checksum(out->data + start, out->size - start));
}

static void build_font(Bytes *out, const TestFont *f)
{
    build_font_with(out, f, NULL, 0);
}

static Bytes font_a;
static Bytes font_b;
static Bytes font_ab_collection;
static Bytes font_edges;

static void build_fonts(void)
{
    // The edges font's 'e': 5,000 one-point contours at the square's
    // middle, then the square.
    for (uint16_t i = 0; i < E_EMPTY_CONTOURS; i++)
    {
        e_empty_ends[i] = i;
        e_empty_points[i].x = 256;
        e_empty_points[i].y = 192;
        e_empty_points[i].on = true;
    }
    e_empty_ends[E_EMPTY_CONTOURS] = E_EMPTY_CONTOURS + 3;
    for (int p = 0; p < 4; p++)
        e_empty_points[E_EMPTY_CONTOURS + p] = e_square_points[p];
    font_edges.size = 0;
    build_font(&font_edges, &font_edges_spec);
    font_a.size = 0;
    build_font(&font_a, &font_a_spec);
    font_b.size = 0;
    build_font(&font_b, &font_b_spec);
    // A collection: 'ttcf' 1.0 with two fonts, A then B.
    Bytes *c = &font_ab_collection;
    c->size = 0;
    put_tag(c, "ttcf");
    put32(c, 0x00010000);
    put32(c, 2);
    put32(c, 0);
    put32(c, 0);
    set32(c, 12, c->size);
    build_font(c, &font_a_spec);
    set32(c, 16, c->size);
    build_font(c, &font_b_spec);
}

static bool write_file(const char *dir, const char *name, const Bytes *b)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *file = fopen(path, "wb");
    if (!file)
        return false;
    bool ok = fwrite(b->data, 1, b->size, file) == b->size;
    return fclose(file) == 0 && ok;
}

// ---- Helpers ------------------------------------------------------------------------

static int sentinel_object;
#define SENTINEL ((void *)&sentinel_object)

// Every cap of a face desc at its type's largest value, which caps nothing
// (rbttext.h, "Defaults"): the font is read as it would be with no caps.
static void loose_caps(RBTTEXT_FACE_DESC *desc)
{
    desc->max_data_size = UINT64_MAX;
    desc->max_faces = UINT32_MAX;
    desc->max_tables = UINT32_MAX;
    desc->max_glyphs = UINT32_MAX;
    desc->max_axes = UINT32_MAX;
}

static void loose_lff_caps(RBTTEXT_LFF_FACE_DESC *desc)
{
    desc->max_data_size = UINT64_MAX;
    desc->max_glyphs = UINT32_MAX;
    desc->max_points = UINT32_MAX;
}

// A face from [bytes], or NULL: the test is then pending or has failed.
static rbttext_face open_face(const Bytes *bytes, uint32_t index)
{
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = bytes->data;
    desc.data_size = bytes->size;
    desc.collection_index = index;
    loose_caps(&desc);
    rbttext_face face = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create(&desc, &face, &error);
    if (!BUILT(result))
        return NULL;
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
        printf("  %s\n", error.message);
    CHECK(error.message[0] == '\0' || result != RBT_RESULT_OK);
    track_face(face);
    return face;
}

// A chain of [count] faces, or NULL.
static rbttext_chain open_chain(const rbttext_face *faces, uint32_t count)
{
    RBTTEXT_CHAIN_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    desc.faces = faces;
    desc.face_count = count;
    rbttext_chain chain = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_chain_create(&desc, &chain, &error);
    if (!BUILT(result))
        return NULL;
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
        printf("  %s\n", error.message);
    track_chain(chain);
    return chain;
}

// Font A then font B, or NULL.
static rbttext_chain open_chain_ab(rbttext_face *out_a, rbttext_face *out_b)
{
    rbttext_face faces[2];
    faces[0] = open_face(&font_a, 0);
    if (!faces[0])
        return NULL;
    faces[1] = open_face(&font_b, 0);
    if (!faces[1])
        return NULL;
    if (out_a)
        *out_a = faces[0];
    if (out_b)
        *out_b = faces[1];
    return open_chain(faces, 2);
}

// The desc most tests lay out with: em units, no wrapping, left aligned,
// the font's own line spacing, kerning and ligatures on.
static RBTTEXT_LAYOUT_DESC layout_desc(rbttext_chain chain, const char *text)
{
    RBTTEXT_LAYOUT_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_DESC;
    desc.chain = chain;
    desc.text = text;
    desc.text_size = (uint32_t)strlen(text);
    desc.language = NULL;
    desc.direction = RBTTEXT_DIRECTION_LTR;
    desc.features = RBTTEXT_FEATURE_KERNING | RBTTEXT_FEATURE_LIGATURES;
    desc.em_size = 1.0f;
    desc.max_width = 0.0f;
    desc.align = RBTTEXT_ALIGN_LEFT;
    desc.line_spacing = 1.0f;
    desc.letter_spacing = 0.0f;
    return desc;
}

// A layout of [desc], or NULL.
static rbttext_layout lay_out(const RBTTEXT_LAYOUT_DESC *desc)
{
    rbttext_layout layout = NULL;
    RBT_RESULT result = rbttext_layout_create(&layout);
    if (!BUILT(result))
        return NULL;
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
        return NULL;
    track_layout(layout);
    RBTTEXT_ERROR error;
    result = rbttext_layout_build(layout, desc, &error);
    if (!BUILT(result))
        return NULL;
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
    {
        printf("  %s\n", error.message);
        return NULL;
    }
    CHECK(error.message[0] == '\0');
    return layout;
}

// A layout's arrays and info, or false.
typedef struct LaidOut
{
    RBTTEXT_LAYOUT_INFO info;
    const RBTTEXT_GLYPH *glyphs;
    uint32_t glyph_count;
    const RBTTEXT_LINE *lines;
    uint32_t line_count;
    const RBTTEXT_RUN *runs;
    uint32_t run_count;
} LaidOut;

static bool read_layout(rbttext_layout layout, LaidOut *out)
{
    memset(out, 0, sizeof(*out));
    out->info.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_INFO;
    RBT_RESULT result = rbttext_layout_get_info(layout, &out->info);
    if (!BUILT(result))
        return false;
    CHECK(result == RBT_RESULT_OK);
    CHECK(out->info.base.type == RBT_STRUCT_TYPE_TEXT_LAYOUT_INFO);
    CHECK(out->info.base.next == NULL);
    result = rbttext_layout_get_glyphs(layout, &out->glyphs, &out->glyph_count);
    if (!BUILT(result))
        return false;
    CHECK(result == RBT_RESULT_OK);
    result = rbttext_layout_get_lines(layout, &out->lines, &out->line_count);
    if (!BUILT(result))
        return false;
    CHECK(result == RBT_RESULT_OK);
    result = rbttext_layout_get_runs(layout, &out->runs, &out->run_count);
    if (!BUILT(result))
        return false;
    CHECK(result == RBT_RESULT_OK);
    CHECK(out->glyph_count == out->info.glyph_count);
    CHECK(out->line_count == out->info.line_count);
    CHECK(out->run_count == out->info.run_count);
    return true;
}

// Lays out [desc] and reads it, or false.
static bool lay_out_and_read(const RBTTEXT_LAYOUT_DESC *desc, LaidOut *out)
{
    rbttext_layout layout = lay_out(desc);
    if (!layout)
        return false;
    return read_layout(layout, out);
}

// ---- Argument checks: they pass today --------------------------------------------------

static void test_face_create_arguments(void)
{
    static const uint8_t bytes[16] = {0};
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = bytes;
    desc.data_size = sizeof(bytes);
    loose_caps(&desc);
    rbttext_face face;
    RBTTEXT_ERROR error;

    CHECK(rbttext_face_create(&desc, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(error.message[0] != '\0');

    face = (rbttext_face)SENTINEL;
    CHECK(rbttext_face_create(NULL, &face, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(face == NULL);
    CHECK(error.message[0] != '\0');
    CHECK(rbttext_face_create(NULL, &face, NULL) == RBT_RESULT_INVALID_ARGUMENT);

    RBTTEXT_FACE_DESC bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    face = (rbttext_face)SENTINEL;
    CHECK(rbttext_face_create(&bad, &face, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    CHECK(face == NULL);
    bad.base.type = RBT_STRUCT_TYPE_UNKNOWN;
    CHECK(rbttext_face_create(&bad, &face, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);

    RBT_STRUCT_BASE chained = {RBT_STRUCT_TYPE_TEXT_FACE_DESC, NULL};
    bad = desc;
    bad.base.next = &chained;
    CHECK(rbttext_face_create(&bad, &face, &error) == RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN);
    CHECK(error.message[0] != '\0');

    bad = desc;
    bad.data = NULL;
    CHECK(rbttext_face_create(&bad, &face, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(error.message[0] != '\0');

    bad = desc;
    bad.data_size = 0;
    CHECK(rbttext_face_create(&bad, &face, &error) == RBT_RESULT_INVALID_ARGUMENT);

    bad = desc;
    bad.data_size = 0x100000000ull;
    CHECK(rbttext_face_create(&bad, &face, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(face == NULL);
}

// A stroke face desc with two glyphs, 'L' and a space, that passes every
// check; the argument tests break one field at a time.
static const RbtVec2 stroke_points[3] = {{0.125f, 0.75f}, {0.125f, 0.0f}, {0.5f, 0.0f}};
static const RBTTEXT_STROKE_POLYLINE stroke_polylines[1] = {{0, 3}};
static const RBTTEXT_STROKE_GLYPH stroke_glyphs[2] = {{0x4C, 0.625f, 0, 1}, {0x20, 0.25f, 1, 0}};

static RBTTEXT_STROKE_FACE_DESC stroke_desc(void)
{
    RBTTEXT_STROKE_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_STROKE_FACE_DESC;
    desc.glyphs = stroke_glyphs;
    desc.glyph_count = 2;
    desc.polylines = stroke_polylines;
    desc.polyline_count = 1;
    desc.points = stroke_points;
    desc.point_count = 3;
    desc.metrics.ascender = 0.75f;
    desc.metrics.descender = -0.25f;
    desc.metrics.line_gap = 0.0f;
    return desc;
}

static void expect_stroke_refused(const RBTTEXT_STROKE_FACE_DESC *desc, int line)
{
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    RBT_RESULT result = rbttext_face_create_stroke(desc, &face, &error);
    if (result != RBT_RESULT_INVALID_ARGUMENT)
        printf("FAIL %s (%s:%d): expected RBT_RESULT_INVALID_ARGUMENT, got %d\n", current_test, __FILE__, line,
               (int)result);
    if (result != RBT_RESULT_INVALID_ARGUMENT)
        failures++;
    CHECK(face == NULL);
    CHECK(error.message[0] != '\0');
}

static void test_stroke_face_arguments(void)
{
    RBTTEXT_STROKE_FACE_DESC desc = stroke_desc();
    RBTTEXT_STROKE_FACE_DESC bad;
    rbttext_face face;
    RBTTEXT_ERROR error;

    CHECK(rbttext_face_create_stroke(&desc, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    face = (rbttext_face)SENTINEL;
    CHECK(rbttext_face_create_stroke(NULL, &face, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(face == NULL);

    bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    CHECK(rbttext_face_create_stroke(&bad, &face, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    RBT_STRUCT_BASE chained = {RBT_STRUCT_TYPE_TEXT_STROKE_FACE_DESC, NULL};
    bad = desc;
    bad.base.next = &chained;
    CHECK(rbttext_face_create_stroke(&bad, &face, &error) == RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN);

    bad = desc;
    bad.glyphs = NULL;
    expect_stroke_refused(&bad, __LINE__);
    bad = desc;
    bad.glyph_count = 0;
    expect_stroke_refused(&bad, __LINE__);
    bad = desc;
    bad.polylines = NULL;
    expect_stroke_refused(&bad, __LINE__);
    bad = desc;
    bad.points = NULL;
    expect_stroke_refused(&bad, __LINE__);

    RBTTEXT_STROKE_GLYPH glyphs[2];
    memcpy(glyphs, stroke_glyphs, sizeof(glyphs));
    bad = desc;
    bad.glyphs = glyphs;
    glyphs[0].codepoint = 0x110000;
    expect_stroke_refused(&bad, __LINE__);
    glyphs[0].codepoint = 0xD800;
    expect_stroke_refused(&bad, __LINE__);
    glyphs[0] = stroke_glyphs[0];
    glyphs[0].advance = NAN;
    expect_stroke_refused(&bad, __LINE__);
    glyphs[0].advance = -0.5f;
    expect_stroke_refused(&bad, __LINE__);
    glyphs[0] = stroke_glyphs[0];
    glyphs[0].first_polyline = 2;
    expect_stroke_refused(&bad, __LINE__);
    glyphs[0] = stroke_glyphs[0];
    glyphs[0].polyline_count = 2;
    expect_stroke_refused(&bad, __LINE__);

    RBTTEXT_STROKE_POLYLINE polylines[1] = {{0, 1}};
    bad = desc;
    bad.polylines = polylines;
    expect_stroke_refused(&bad, __LINE__);
    polylines[0].point_count = 4;
    expect_stroke_refused(&bad, __LINE__);
    polylines[0].first_point = 2;
    polylines[0].point_count = 2;
    expect_stroke_refused(&bad, __LINE__);

    RbtVec2 points[3];
    memcpy(points, stroke_points, sizeof(points));
    bad = desc;
    bad.points = points;
    points[1].x = INFINITY;
    expect_stroke_refused(&bad, __LINE__);
    points[1].x = 0.0f;
    points[2].y = NAN;
    expect_stroke_refused(&bad, __LINE__);

    bad = desc;
    bad.metrics.ascender = -0.25f;
    expect_stroke_refused(&bad, __LINE__);
    bad = desc;
    bad.metrics.descender = NAN;
    expect_stroke_refused(&bad, __LINE__);
    bad = desc;
    bad.metrics.line_gap = -0.125f;
    expect_stroke_refused(&bad, __LINE__);
}

// A small Hershey font: a space, an 'I' (one stroke) and an 'H' (two,
// with a pen-up between them), each 8 units wide, 32 units to the em.
static const char hershey_text[] = "    1  1NV\n"
                                   "    2  3NVRNRV\n"
                                   "    3  6NVPNPV RTNTV\n";
static const uint32_t hershey_codepoints[3] = {0x20, 0x49, 0x48};

static RBTTEXT_HERSHEY_FACE_DESC hershey_desc(void)
{
    RBTTEXT_HERSHEY_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_HERSHEY_FACE_DESC;
    desc.data = hershey_text;
    desc.data_size = sizeof(hershey_text) - 1;
    desc.codepoints = hershey_codepoints;
    desc.codepoint_count = 3;
    desc.first_codepoint = 0;
    desc.units_per_em = 32.0f;
    desc.baseline = 4.0f;
    desc.metrics.ascender = 0.75f;
    desc.metrics.descender = -0.25f;
    desc.metrics.line_gap = 0.0f;
    return desc;
}

static void expect_hershey_refused(const RBTTEXT_HERSHEY_FACE_DESC *desc, int line)
{
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    RBT_RESULT result = rbttext_face_create_hershey(desc, &face, &error);
    if (result != RBT_RESULT_INVALID_ARGUMENT)
        printf("FAIL %s (%s:%d): expected RBT_RESULT_INVALID_ARGUMENT, got %d\n", current_test, __FILE__, line,
               (int)result);
    if (result != RBT_RESULT_INVALID_ARGUMENT)
        failures++;
    CHECK(face == NULL);
    CHECK(error.message[0] != '\0');
}

static void test_hershey_face_arguments(void)
{
    RBTTEXT_HERSHEY_FACE_DESC desc = hershey_desc();
    RBTTEXT_HERSHEY_FACE_DESC bad;
    rbttext_face face;
    RBTTEXT_ERROR error;

    CHECK(rbttext_face_create_hershey(&desc, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    face = (rbttext_face)SENTINEL;
    CHECK(rbttext_face_create_hershey(NULL, &face, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(face == NULL);
    bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_STROKE_FACE_DESC;
    CHECK(rbttext_face_create_hershey(&bad, &face, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    RBT_STRUCT_BASE chained = {RBT_STRUCT_TYPE_TEXT_HERSHEY_FACE_DESC, NULL};
    bad = desc;
    bad.base.next = &chained;
    CHECK(rbttext_face_create_hershey(&bad, &face, &error) == RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN);

    bad = desc;
    bad.data = NULL;
    expect_hershey_refused(&bad, __LINE__);
    bad = desc;
    bad.data_size = 0;
    expect_hershey_refused(&bad, __LINE__);
    bad = desc;
    bad.codepoints = NULL;
    expect_hershey_refused(&bad, __LINE__); // a count of 3 with no codepoints
    bad = desc;
    bad.codepoint_count = 0;
    expect_hershey_refused(&bad, __LINE__);
    uint32_t codepoints[3] = {0x20, 0xDFFF, 0x48};
    bad = desc;
    bad.codepoints = codepoints;
    expect_hershey_refused(&bad, __LINE__);
    bad = desc;
    bad.codepoints = NULL;
    bad.codepoint_count = 0;
    bad.first_codepoint = 0x110000;
    expect_hershey_refused(&bad, __LINE__);
    bad = desc;
    bad.units_per_em = 0.0f;
    expect_hershey_refused(&bad, __LINE__);
    bad = desc;
    bad.units_per_em = NAN;
    expect_hershey_refused(&bad, __LINE__);
    bad = desc;
    bad.baseline = INFINITY;
    expect_hershey_refused(&bad, __LINE__);
    bad = desc;
    bad.metrics.ascender = bad.metrics.descender;
    expect_hershey_refused(&bad, __LINE__);
}

static void test_face_getter_arguments(void)
{
    RBTTEXT_FACE_METRICS metrics;
    memset(&metrics, 0, sizeof(metrics));
    metrics.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    CHECK(rbttext_face_get_metrics(NULL, &metrics) == RBT_RESULT_INVALID_ARGUMENT);
    uint32_t glyph = 7;
    CHECK(rbttext_face_find_glyph(NULL, 0x61, &glyph) == RBT_RESULT_INVALID_ARGUMENT);
    const RbtVec2 *points;
    const RBTTEXT_STROKE_POLYLINE *polylines;
    uint32_t point_count, polyline_count;
    CHECK(rbttext_face_get_glyph_strokes(NULL, 0, &points, &point_count, &polylines, &polyline_count) ==
          RBT_RESULT_INVALID_ARGUMENT);
    rbttext_face_destroy(NULL);
}

static void test_chain_arguments(void)
{
    rbttext_face none[1] = {NULL};
    RBTTEXT_CHAIN_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    desc.faces = none;
    desc.face_count = 1;
    rbttext_chain chain;
    RBTTEXT_ERROR error;

    CHECK(rbttext_chain_create(&desc, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    chain = (rbttext_chain)SENTINEL;
    CHECK(rbttext_chain_create(NULL, &chain, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(chain == NULL);
    RBTTEXT_CHAIN_DESC bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_DESC;
    CHECK(rbttext_chain_create(&bad, &chain, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    RBT_STRUCT_BASE chained = {RBT_STRUCT_TYPE_TEXT_CHAIN_DESC, NULL};
    bad = desc;
    bad.base.next = &chained;
    CHECK(rbttext_chain_create(&bad, &chain, &error) == RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN);
    bad = desc;
    bad.faces = NULL;
    CHECK(rbttext_chain_create(&bad, &chain, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.face_count = 0;
    CHECK(rbttext_chain_create(&bad, &chain, &error) == RBT_RESULT_INVALID_ARGUMENT);
    error.message[0] = '\0';
    chain = (rbttext_chain)SENTINEL;
    CHECK(rbttext_chain_create(&desc, &chain, &error) == RBT_RESULT_INVALID_ARGUMENT); // faces[0] is NULL
    CHECK(chain == NULL);
    CHECK(error.message[0] != '\0');

    CHECK(rbttext_chain_get_face(NULL, 0) == NULL);
    CHECK(rbttext_chain_get_face_count(NULL) == 0);
    uint32_t face_index, glyph;
    CHECK(rbttext_chain_find_glyph(NULL, 0x61, &face_index, &glyph) == RBT_RESULT_INVALID_ARGUMENT);
    rbttext_chain_destroy(NULL);
}

static void test_layout_arguments(void)
{
    CHECK(rbttext_layout_create(NULL) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_LAYOUT_DESC desc = layout_desc(NULL, "a");
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    CHECK(rbttext_layout_build(NULL, &desc, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(error.message[0] != '\0');
    RBTTEXT_LAYOUT_INFO info;
    memset(&info, 0, sizeof(info));
    info.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_INFO;
    CHECK(rbttext_layout_get_info(NULL, &info) == RBT_RESULT_INVALID_ARGUMENT);
    const RBTTEXT_GLYPH *glyphs;
    const RBTTEXT_LINE *lines;
    const RBTTEXT_RUN *runs;
    uint32_t count;
    CHECK(rbttext_layout_get_glyphs(NULL, &glyphs, &count) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_layout_get_lines(NULL, &lines, &count) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_layout_get_runs(NULL, &runs, &count) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_layout_get_strokes(NULL, NULL, 0, &count) == RBT_RESULT_INVALID_ARGUMENT);
    rbttext_layout_destroy(NULL);
}

static void test_generate_arguments(void)
{
    RBTTEXT_GLYPH_GENERATE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    desc.face = NULL;
    desc.glyph = 0;
    desc.pixels_per_em = 32.0f;
    desc.distance_range = 4.0f;
    desc.max_edges = UINT32_MAX;
    RBTTEXT_GLYPH_IMAGE image;
    memset(&image, 0, sizeof(image));
    image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    RBTTEXT_ERROR error;

    CHECK(rbttext_generate_glyph(NULL, NULL, 0, &image, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(error.message[0] != '\0');
    RBTTEXT_GLYPH_GENERATE_DESC bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_DESC;
    CHECK(rbttext_generate_glyph(&bad, NULL, 0, &image, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    RBT_STRUCT_BASE chained = {RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC, NULL};
    bad = desc;
    bad.base.next = &chained;
    CHECK(rbttext_generate_glyph(&bad, NULL, 0, &image, &error) == RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN);
    error.message[0] = '\0';
    CHECK(rbttext_generate_glyph(&desc, NULL, 0, &image, &error) == RBT_RESULT_INVALID_ARGUMENT); // no face
    CHECK(error.message[0] != '\0');
}

static RBTTEXT_ATLAS_DESC atlas_desc(float pixels_per_em, float distance_range, uint32_t page, uint32_t max_pages)
{
    RBTTEXT_ATLAS_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_DESC;
    desc.pixels_per_em = pixels_per_em;
    desc.distance_range = distance_range;
    desc.page_width = page;
    desc.page_height = page;
    desc.max_pages = max_pages;
    desc.max_edges = UINT32_MAX; // no cap: the tests' own fonts
    return desc;
}

static void expect_atlas_refused(const RBTTEXT_ATLAS_DESC *desc, int line)
{
    rbttext_atlas atlas = (rbttext_atlas)SENTINEL;
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    RBT_RESULT result = rbttext_atlas_create(desc, &atlas, &error);
    if (result != RBT_RESULT_INVALID_ARGUMENT)
        printf("FAIL %s (%s:%d): expected RBT_RESULT_INVALID_ARGUMENT, got %d\n", current_test, __FILE__, line,
               (int)result);
    if (result != RBT_RESULT_INVALID_ARGUMENT)
        failures++;
    CHECK(atlas == NULL);
    CHECK(error.message[0] != '\0');
}

static void test_atlas_arguments(void)
{
    RBTTEXT_ATLAS_DESC desc = atlas_desc(32.0f, 4.0f, 256, 4);
    RBTTEXT_ATLAS_DESC bad;
    rbttext_atlas atlas;
    RBTTEXT_ERROR error;

    CHECK(rbttext_atlas_create(&desc, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    atlas = (rbttext_atlas)SENTINEL;
    CHECK(rbttext_atlas_create(NULL, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(atlas == NULL);
    bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
    CHECK(rbttext_atlas_create(&bad, &atlas, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    RBT_STRUCT_BASE chained = {RBT_STRUCT_TYPE_TEXT_ATLAS_DESC, NULL};
    bad = desc;
    bad.base.next = &chained;
    CHECK(rbttext_atlas_create(&bad, &atlas, &error) == RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN);

    bad = desc;
    bad.pixels_per_em = 0.0f;
    expect_atlas_refused(&bad, __LINE__);
    bad.pixels_per_em = -32.0f;
    expect_atlas_refused(&bad, __LINE__);
    bad.pixels_per_em = NAN;
    expect_atlas_refused(&bad, __LINE__);
    bad = desc;
    bad.distance_range = 0.0f;
    expect_atlas_refused(&bad, __LINE__);
    bad.distance_range = INFINITY;
    expect_atlas_refused(&bad, __LINE__);
    bad = desc;
    bad.page_width = 0;
    expect_atlas_refused(&bad, __LINE__);
    bad = desc;
    bad.page_height = 0;
    expect_atlas_refused(&bad, __LINE__);
    bad = desc;
    bad.page_width = 35; // under 32 + 4
    expect_atlas_refused(&bad, __LINE__);
    bad = desc;
    bad.page_height = 35;
    expect_atlas_refused(&bad, __LINE__);
    bad = desc;
    bad.max_pages = 0;
    expect_atlas_refused(&bad, __LINE__);

    RBTTEXT_ATLAS_INFO info;
    memset(&info, 0, sizeof(info));
    info.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_INFO;
    CHECK(rbttext_atlas_get_info(NULL, &info) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_GLYPH_GENERATE_DESC generate;
    memset(&generate, 0, sizeof(generate));
    generate.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    CHECK(rbttext_atlas_insert(NULL, &generate, NULL, 0, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_atlas_add_layout(NULL, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_ATLAS_GLYPH glyph;
    memset(&glyph, 0, sizeof(glyph));
    glyph.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH;
    CHECK(rbttext_atlas_find_glyph(NULL, NULL, 0, &glyph) == RBT_RESULT_INVALID_ARGUMENT);
    const void *pixels;
    CHECK(rbttext_atlas_get_page(NULL, 0, &pixels) == RBT_RESULT_INVALID_ARGUMENT);
    uint32_t count;
    CHECK(rbttext_atlas_take_dirty(NULL, NULL, 0, &count) == RBT_RESULT_INVALID_ARGUMENT);
    uint64_t size;
    CHECK(rbttext_atlas_save(NULL, NULL, 0, NULL, 0, &size, &error) == RBT_RESULT_INVALID_ARGUMENT);
    rbttext_atlas_destroy(NULL);
}

static void test_atlas_load_arguments(void)
{
    static const uint8_t bytes[16] = {0};
    RBTTEXT_ATLAS_DESC settings = atlas_desc(32.0f, 4.0f, 256, 4);
    rbttext_face none[1] = {NULL};
    RBTTEXT_ATLAS_LOAD_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
    desc.atlas = &settings;
    desc.data = bytes;
    desc.data_size = sizeof(bytes);
    desc.faces = NULL;
    desc.face_count = 0;
    rbttext_atlas atlas;
    RBTTEXT_ERROR error;

    CHECK(rbttext_atlas_load(&desc, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    atlas = (rbttext_atlas)SENTINEL;
    CHECK(rbttext_atlas_load(NULL, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(atlas == NULL);
    RBTTEXT_ATLAS_LOAD_DESC bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_DESC;
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    bad = desc;
    bad.atlas = NULL;
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_ATLAS_DESC bad_settings = settings;
    bad_settings.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
    bad = desc;
    bad.atlas = &bad_settings;
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    bad_settings = settings;
    bad_settings.pixels_per_em = 0.0f;
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.data = NULL;
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.data_size = 0;
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.face_count = 1;
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.faces = none;
    bad.face_count = 1;
    error.message[0] = '\0';
    CHECK(rbttext_atlas_load(&bad, &atlas, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(atlas == NULL);
    CHECK(error.message[0] != '\0');
}

// ---- Faces ------------------------------------------------------------------------

static void test_face_metrics(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    RBTTEXT_FACE_METRICS m;
    memset(&m, 0, sizeof(m));
    m.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    RBT_RESULT result = rbttext_face_get_metrics(a, &m);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(m.base.type == RBT_STRUCT_TYPE_TEXT_FACE_METRICS);
    CHECK(m.base.next == NULL);
    CHECK(m.kind == RBTTEXT_FACE_KIND_OUTLINE);
    CHECK(m.units_per_em == UPEM);
    CHECK(m.glyph_count == 9);
    CHECK(m.ascender == 0.75f);
    CHECK(m.descender == -0.25f);
    CHECK(m.line_gap == 0.0f);
    CHECK(m.underline_position == -0.125f);
    CHECK(m.underline_thickness == 0.0625f);
    CHECK(m.strikeout_position == 0.3125f);
    CHECK(m.strikeout_thickness == 0.0625f);
    CHECK(m.cap_height == 0.6875f);
    CHECK(m.x_height == 0.4375f);

    RBTTEXT_FACE_METRICS wrong = m;
    wrong.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_INFO;
    CHECK(rbttext_face_get_metrics(a, &wrong) == RBT_RESULT_STRUCT_WRONG_TYPE);
    CHECK(rbttext_face_get_metrics(a, NULL) == RBT_RESULT_INVALID_ARGUMENT);
}

static void test_face_find_glyph(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    uint32_t glyph = 99;
    RBT_RESULT result = rbttext_face_find_glyph(a, 0x61, &glyph);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(glyph == A_LOWER_A);
    CHECK(rbttext_face_find_glyph(a, 0x56, &glyph) == RBT_RESULT_OK);
    CHECK(glyph == A_UPPER_V);
    glyph = 99;
    CHECK(rbttext_face_find_glyph(a, 0x7A, &glyph) == RBT_RESULT_NOT_FOUND);
    CHECK(glyph == 0);
    CHECK(rbttext_face_find_glyph(a, 0x61, NULL) == RBT_RESULT_INVALID_ARGUMENT);
}

static void test_face_not_a_font(void)
{
    uint8_t junk[256];
    for (int i = 0; i < 256; i++)
        junk[i] = (uint8_t)(i * 37 + 11);
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = junk;
    desc.data_size = sizeof(junk);
    loose_caps(&desc);
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create(&desc, &face, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_TEXT_NOT_A_FONT);
    CHECK(face == NULL);
    CHECK(error.message[0] != '\0');
    track_face(result == RBT_RESULT_OK ? face : NULL);

    // A font cut short.
    desc.data = font_a.data;
    desc.data_size = 40;
    face = (rbttext_face)SENTINEL;
    result = rbttext_face_create(&desc, &face, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_TEXT_NOT_A_FONT);
    CHECK(face == NULL);
    track_face(result == RBT_RESULT_OK ? face : NULL);
}

static void test_face_collection(void)
{
    rbttext_face first = open_face(&font_ab_collection, 0);
    if (!first)
        return;
    rbttext_face second = open_face(&font_ab_collection, 1);
    if (!second)
        return;
    RBTTEXT_FACE_METRICS m;
    memset(&m, 0, sizeof(m));
    m.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    RBT_RESULT result = rbttext_face_get_metrics(first, &m);
    if (!BUILT(result))
        return;
    CHECK(m.glyph_count == 9);
    CHECK(rbttext_face_get_metrics(second, &m) == RBT_RESULT_OK);
    CHECK(m.glyph_count == 6);

    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = font_ab_collection.data;
    desc.data_size = font_ab_collection.size;
    desc.collection_index = 2;
    loose_caps(&desc);
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    CHECK(rbttext_face_create(&desc, &face, &error) == RBT_RESULT_NOT_FOUND);
    CHECK(face == NULL);
    // One font, asked for its second.
    desc.data = font_a.data;
    desc.data_size = font_a.size;
    desc.collection_index = 1;
    face = (rbttext_face)SENTINEL;
    CHECK(rbttext_face_create(&desc, &face, &error) == RBT_RESULT_NOT_FOUND);
    CHECK(face == NULL);
}

static void test_face_copies_data(void)
{
    uint8_t *copy = (uint8_t *)track_memory(font_a.size);
    if (!copy)
        return;
    memcpy(copy, font_a.data, font_a.size);
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = copy;
    desc.data_size = font_a.size;
    desc.copy_data = true;
    loose_caps(&desc);
    rbttext_face face = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create(&desc, &face, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    track_face(face);
    if (result != RBT_RESULT_OK)
        return;
    memset(copy, 0, font_a.size); // the caller's bytes are gone
    uint32_t glyph = 0;
    result = rbttext_face_find_glyph(face, 0x62, &glyph);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(glyph == A_LOWER_B);
    rbttext_chain chain = open_chain(&face, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC layout = layout_desc(chain, "ab");
    LaidOut out;
    if (!lay_out_and_read(&layout, &out))
        return;
    CHECK(out.glyph_count == 2);
    if (out.glyph_count == 2)
        CHECK(out.glyphs[1].x == 0.5f);
}

// ---- Fallback chains ------------------------------------------------------------------

static void test_chain_lookup(void)
{
    rbttext_face a = NULL, b = NULL;
    rbttext_chain chain = open_chain_ab(&a, &b);
    if (!chain)
        return;
    CHECK(rbttext_chain_get_face_count(chain) == 2);
    CHECK(rbttext_chain_get_face(chain, 0) == a);
    CHECK(rbttext_chain_get_face(chain, 1) == b);
    CHECK(rbttext_chain_get_face(chain, 2) == NULL);

    uint32_t face_index = 99, glyph = 99;
    RBT_RESULT result = rbttext_chain_find_glyph(chain, 0x61, &face_index, &glyph);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(face_index == 0);
    CHECK(glyph == A_LOWER_A);
    CHECK(rbttext_chain_find_glyph(chain, 0x7A, &face_index, &glyph) == RBT_RESULT_OK);
    CHECK(face_index == 1);
    CHECK(glyph == B_LOWER_Z);
    face_index = 99;
    glyph = 99;
    CHECK(rbttext_chain_find_glyph(chain, 0x51, &face_index, &glyph) == RBT_RESULT_NOT_FOUND);
    CHECK(face_index == 0);
    CHECK(glyph == 0);
}

static void test_chain_refusals(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_face twice[2] = {a, a};
    RBTTEXT_CHAIN_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    desc.faces = twice;
    desc.face_count = 2;
    rbttext_chain chain = (rbttext_chain)SENTINEL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_chain_create(&desc, &chain, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(chain == NULL);

    // Outline and stroke faces don't mix.
    RBTTEXT_STROKE_FACE_DESC stroke = stroke_desc();
    rbttext_face s = NULL;
    result = rbttext_face_create_stroke(&stroke, &s, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    track_face(s);
    rbttext_face mixed[2] = {a, s};
    desc.faces = mixed;
    chain = (rbttext_chain)SENTINEL;
    result = rbttext_chain_create(&desc, &chain, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(chain == NULL);
    CHECK(error.message[0] != '\0');
}

// ---- Shaping and layout --------------------------------------------------------------

static void test_layout_simple(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "ab");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    CHECK(out.line_count == 1);
    CHECK(out.run_count == 1);
    CHECK(out.info.missing_codepoint_count == 0);
    CHECK(out.info.replaced_sequence_count == 0);
    CHECK(out.info.width == 1.0f);
    CHECK(out.info.height == 1.0f);
    if (out.glyph_count != 2 || out.line_count != 1 || out.run_count != 1)
        return;
    const RBTTEXT_GLYPH *g = out.glyphs;
    CHECK(g[0].glyph == A_LOWER_A);
    CHECK(g[0].face_index == 0);
    CHECK(g[0].x == 0.0f);
    CHECK(g[0].y == 0.75f);
    CHECK(g[0].advance == 0.5f);
    CHECK(g[0].text_offset == 0);
    CHECK(g[0].text_size == 1);
    CHECK(g[0].line == 0);
    CHECK(g[0].run == 0);
    CHECK(g[0].box_left == 0.0f);
    CHECK(g[0].box_top == 0.0f);
    CHECK(g[0].box_right == 0.5f);
    CHECK(g[0].box_bottom == 1.0f);
    CHECK(g[1].glyph == A_LOWER_B);
    CHECK(g[1].x == 0.5f);
    CHECK(g[1].y == 0.75f);
    CHECK(g[1].text_offset == 1);
    CHECK(g[1].text_size == 1);
    CHECK(g[1].box_right == 1.0f);

    const RBTTEXT_LINE *l = out.lines;
    CHECK(l[0].first_glyph == 0);
    CHECK(l[0].glyph_count == 2);
    CHECK(l[0].first_run == 0);
    CHECK(l[0].run_count == 1);
    CHECK(l[0].text_offset == 0);
    CHECK(l[0].text_size == 2);
    CHECK(l[0].baseline == 0.75f);
    CHECK(l[0].box_left == 0.0f);
    CHECK(l[0].box_top == 0.0f);
    CHECK(l[0].box_right == 1.0f);
    CHECK(l[0].box_bottom == 1.0f);

    const RBTTEXT_RUN *r = out.runs;
    CHECK(r[0].first_glyph == 0);
    CHECK(r[0].glyph_count == 2);
    CHECK(r[0].text_offset == 0);
    CHECK(r[0].text_size == 2);
    CHECK(r[0].face_index == 0);
    CHECK(r[0].script == RBTTEXT_TAG('L', 'a', 't', 'n'));
    CHECK(r[0].bidi_level == 0);
    CHECK(r[0].direction == RBTTEXT_DIRECTION_LTR);
    CHECK(r[0].line == 0);
}

static void test_layout_em_size(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "ab");
    desc.em_size = 32.0f;
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    if (out.glyph_count != 2)
        return;
    CHECK(out.glyphs[1].x == 16.0f);
    CHECK(out.glyphs[1].y == 24.0f);
    CHECK(out.glyphs[1].advance == 16.0f);
    CHECK(out.info.width == 32.0f);
    CHECK(out.info.height == 32.0f);
}

static void test_layout_kerning(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "AV");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    // Kerned by -0.125 em. How a shaper shares a pair's kerning between
    // the two glyphs' advances and offsets is its own (HarfBuzz splits a
    // legacy kern table's value), so only where V lands and the line's
    // width are checked.
    if (out.glyph_count == 2)
    {
        CHECK(out.glyphs[0].glyph == A_UPPER_A);
        CHECK(out.glyphs[1].glyph == A_UPPER_V);
        CHECK(out.glyphs[1].x == 0.5f);
    }
    CHECK(out.info.width == 1.125f);
    desc.features = RBTTEXT_FEATURE_LIGATURES;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    if (out.glyph_count == 2)
    {
        CHECK(out.glyphs[1].x == 0.625f);
        CHECK(out.glyphs[0].advance == 0.625f);
    }
    CHECK(out.info.width == 1.25f);
}

static void test_layout_ligature(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "fib");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    if (out.glyph_count == 2)
    {
        CHECK(out.glyphs[0].glyph == A_FI);
        CHECK(out.glyphs[0].text_offset == 0);
        CHECK(out.glyphs[0].text_size == 2);
        CHECK(out.glyphs[0].advance == 0.5f);
        CHECK(out.glyphs[1].glyph == A_LOWER_B);
        CHECK(out.glyphs[1].text_offset == 2);
        CHECK(out.glyphs[1].x == 0.5f);
    }
    desc.features = RBTTEXT_FEATURE_KERNING;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 3);
    if (out.glyph_count == 3)
    {
        CHECK(out.glyphs[0].glyph == A_LOWER_F);
        CHECK(out.glyphs[1].glyph == A_LOWER_I);
        CHECK(out.glyphs[1].x == 0.3125f);
        CHECK(out.glyphs[2].x == 0.5f);
    }
    // The same ligature switched off through an extra feature is refused:
    // 'liga' is RBTTEXT_FEATURE_LIGATURES'.
    RBTTEXT_FEATURE liga = {RBTTEXT_TAG('l', 'i', 'g', 'a'), 0};
    desc.extra_features = &liga;
    desc.extra_feature_count = 1;
    rbttext_layout layout = NULL;
    if (!BUILT(rbttext_layout_create(&layout)))
        return;
    track_layout(layout);
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_layout_build(layout, &desc, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
}

static void test_layout_fallback(void)
{
    rbttext_chain chain = open_chain_ab(NULL, NULL);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "az");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    CHECK(out.run_count == 2);
    CHECK(out.info.missing_codepoint_count == 0);
    if (out.glyph_count == 2)
    {
        CHECK(out.glyphs[0].face_index == 0);
        CHECK(out.glyphs[0].glyph == A_LOWER_A);
        CHECK(out.glyphs[1].face_index == 1);
        CHECK(out.glyphs[1].glyph == B_LOWER_Z);
        CHECK(out.glyphs[1].x == 0.5f);
        CHECK(out.glyphs[1].advance == 0.375f);
        CHECK(out.glyphs[1].run == 1);
    }
    if (out.run_count == 2)
    {
        CHECK(out.runs[0].face_index == 0);
        CHECK(out.runs[1].face_index == 1);
        CHECK(out.runs[1].first_glyph == 1);
        CHECK(out.runs[1].text_offset == 1);
    }

    // The first face with the glyph wins: B before A.
    rbttext_face reversed[2];
    reversed[0] = rbttext_chain_get_face(chain, 1);
    reversed[1] = rbttext_chain_get_face(chain, 0);
    rbttext_chain chain_ba = open_chain(reversed, 2);
    if (!chain_ba)
        return;
    desc = layout_desc(chain_ba, "a");
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 1);
    if (out.glyph_count == 1)
    {
        CHECK(out.glyphs[0].face_index == 0);
        CHECK(out.glyphs[0].glyph == B_LOWER_A);
        CHECK(out.glyphs[0].advance == 0.75f);
    }
}

static void test_layout_notdef(void)
{
    rbttext_chain chain = open_chain_ab(NULL, NULL);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "aQb");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 3); // never skipped
    CHECK(out.info.missing_codepoint_count == 1);
    if (out.glyph_count != 3)
        return;
    CHECK(out.glyphs[1].face_index == 0);
    CHECK(out.glyphs[1].glyph == 0);
    CHECK(out.glyphs[1].text_offset == 1);
    CHECK(out.glyphs[1].advance == 0.5f);
    CHECK(out.glyphs[2].x == 1.0f);
}

static void test_layout_invalid_utf8(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "a\xFF"
                                                 "b");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 3);
    CHECK(out.info.replaced_sequence_count == 1);
    CHECK(out.info.missing_codepoint_count == 1); // U+FFFD, which neither font has
    if (out.glyph_count != 3)
        return;
    CHECK(out.glyphs[0].glyph == A_LOWER_A);
    CHECK(out.glyphs[1].glyph == 0);
    CHECK(out.glyphs[1].text_offset == 1);
    CHECK(out.glyphs[1].text_size == 1);
    CHECK(out.glyphs[2].glyph == A_LOWER_B);
    CHECK(out.glyphs[2].text_offset == 2);

    // A sequence cut short at the end of the text.
    desc = layout_desc(chain, "a\xE4\xB8");
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    CHECK(out.info.replaced_sequence_count == 1);
}

static void test_layout_default_ignorable(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    // U+200D ZERO WIDTH JOINER between two letters: no glyph, not missing.
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "a\xE2\x80\x8D"
                                                 "b");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    CHECK(out.info.missing_codepoint_count == 0);
    if (out.glyph_count == 2)
        CHECK(out.glyphs[1].x == 0.5f);
}

static void test_layout_wrapping(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    // "aa aa " is 2.25 em with its space hanging, "aa aa aa" 3.5.
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "aa aa aa");
    desc.max_width = 2.5f;
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 2);
    CHECK(out.glyph_count == 8);
    CHECK(out.info.width == 2.25f);
    CHECK(out.info.height == 2.0f);
    if (out.line_count != 2 || out.glyph_count != 8)
        return;
    CHECK(out.lines[0].first_glyph == 0);
    CHECK(out.lines[0].glyph_count == 6);
    CHECK(out.lines[0].text_offset == 0);
    CHECK(out.lines[0].text_size == 6);
    CHECK(out.lines[0].box_right == 2.25f);
    CHECK(out.lines[1].first_glyph == 6);
    CHECK(out.lines[1].glyph_count == 2);
    CHECK(out.lines[1].text_offset == 6);
    CHECK(out.lines[1].text_size == 2);
    CHECK(out.lines[1].baseline == 1.75f);
    CHECK(out.lines[1].box_top == 1.0f);
    CHECK(out.lines[1].box_bottom == 2.0f);
    CHECK(out.glyphs[5].glyph == A_SPACE);
    CHECK(out.glyphs[5].line == 0);
    CHECK(out.glyphs[5].x == 2.25f); // the hanging space, after "aa aa"
    CHECK(out.glyphs[6].line == 1);
    CHECK(out.glyphs[6].x == 0.0f);
    CHECK(out.glyphs[6].y == 1.75f);
    CHECK(out.glyphs[7].x == 0.5f);
    CHECK(out.glyphs[7].box_top == 1.0f);

    // A word wider than the line wraps between clusters.
    desc = layout_desc(chain, "aaaaa");
    desc.max_width = 1.2f;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 3);
    if (out.line_count == 3)
    {
        CHECK(out.lines[0].glyph_count == 2);
        CHECK(out.lines[1].glyph_count == 2);
        CHECK(out.lines[2].glyph_count == 1);
        CHECK(out.lines[2].text_offset == 4);
    }
}

static void test_layout_newlines(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "a\nb");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 2);
    CHECK(out.glyph_count == 2); // the break gives no glyph
    CHECK(out.info.missing_codepoint_count == 0);
    if (out.line_count == 2 && out.glyph_count == 2)
    {
        CHECK(out.lines[0].text_offset == 0);
        CHECK(out.lines[0].text_size == 2);
        CHECK(out.lines[0].glyph_count == 1);
        CHECK(out.lines[1].text_offset == 2);
        CHECK(out.lines[1].text_size == 1);
        CHECK(out.lines[1].first_glyph == 1);
        CHECK(out.glyphs[1].line == 1);
        CHECK(out.glyphs[1].x == 0.0f);
        CHECK(out.glyphs[1].y == 1.75f);
    }

    desc = layout_desc(chain, "a\r\nb");
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 2);
    CHECK(out.glyph_count == 2);
    if (out.line_count == 2)
        CHECK(out.lines[0].text_size == 3);

    // A break at the end leaves a last, empty line.
    desc = layout_desc(chain, "a\n");
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 2);
    if (out.line_count == 2)
        CHECK(out.lines[1].glyph_count == 0);
    CHECK(out.info.height == 2.0f);

    // U+2028 LINE SEPARATOR is a mandatory break too.
    desc = layout_desc(chain, "a\xE2\x80\xA8"
                              "b");
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 2);
    CHECK(out.glyph_count == 2);
}

static void test_layout_empty(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "");
    desc.text = NULL;
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 0);
    CHECK(out.glyphs == NULL);
    CHECK(out.line_count == 1);
    CHECK(out.info.width == 0.0f);
    CHECK(out.info.height == 1.0f);
    if (out.line_count == 1)
    {
        CHECK(out.lines[0].glyph_count == 0);
        CHECK(out.lines[0].baseline == 0.75f);
    }
}

static void test_layout_alignment(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "ab");
    desc.max_width = 4.0f;
    desc.align = RBTTEXT_ALIGN_CENTER;
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    if (out.line_count == 1 && out.glyph_count == 2)
    {
        CHECK(out.lines[0].box_left == 1.5f);
        CHECK(out.lines[0].box_right == 2.5f);
        CHECK(out.glyphs[0].x == 1.5f);
    }
    desc.align = RBTTEXT_ALIGN_RIGHT;
    if (!lay_out_and_read(&desc, &out))
        return;
    if (out.glyph_count == 2)
        CHECK(out.glyphs[0].x == 3.0f);
    desc.align = RBTTEXT_ALIGN_END; // a left-to-right paragraph ends on the right
    if (!lay_out_and_read(&desc, &out))
        return;
    if (out.glyph_count == 2)
        CHECK(out.glyphs[0].x == 3.0f);
    desc.align = RBTTEXT_ALIGN_START;
    if (!lay_out_and_read(&desc, &out))
        return;
    if (out.glyph_count == 2)
        CHECK(out.glyphs[0].x == 0.0f);

    // With no max_width, lines align within the widest.
    desc = layout_desc(chain, "ab\na");
    desc.align = RBTTEXT_ALIGN_CENTER;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 2);
    if (out.line_count == 2)
    {
        CHECK(out.lines[0].box_left == 0.0f);
        CHECK(out.lines[1].box_left == 0.25f);
    }
    CHECK(out.info.width == 1.0f);
}

static void test_layout_spacing(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "ab");
    desc.letter_spacing = 0.25f;
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    if (out.glyph_count == 2)
    {
        CHECK(out.glyphs[0].advance == 0.75f);
        CHECK(out.glyphs[1].x == 0.75f);
        CHECK(out.glyphs[1].advance == 0.5f); // none after the last cluster
    }
    CHECK(out.info.width == 1.25f);

    desc = layout_desc(chain, "a\na");
    desc.line_spacing = 2.0f;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.line_count == 2);
    if (out.line_count == 2)
    {
        CHECK(out.lines[0].baseline == 1.25f);
        CHECK(out.lines[1].baseline == 3.25f);
        CHECK(out.lines[1].box_top == 2.0f);
        CHECK(out.lines[1].box_bottom == 4.0f);
    }
    CHECK(out.info.height == 4.0f);
}

static void test_layout_scripts_and_bidi(void)
{
    rbttext_chain chain = open_chain_ab(NULL, NULL);
    if (!chain)
        return;
    // 'a' then U+4E00: a Latin run from A, a Han run from B.
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "a\xE4\xB8\x80");
    LaidOut out;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.run_count == 2);
    if (out.run_count == 2)
    {
        CHECK(out.runs[0].script == RBTTEXT_TAG('L', 'a', 't', 'n'));
        CHECK(out.runs[1].script == RBTTEXT_TAG('H', 'a', 'n', 'i'));
        CHECK(out.runs[1].face_index == 1);
        CHECK(out.runs[1].text_offset == 1);
        CHECK(out.runs[1].text_size == 3);
    }
    CHECK(out.info.width == 1.5f);

    // 'a', alef, bet in a left-to-right paragraph: the Hebrew run is
    // reversed, so visual order is a, bet, alef.
    desc = layout_desc(chain, "a\xD7\x90\xD7\x91");
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 3);
    CHECK(out.run_count == 2);
    if (out.glyph_count == 3)
    {
        CHECK(out.glyphs[0].glyph == A_LOWER_A);
        CHECK(out.glyphs[1].glyph == B_BET);
        CHECK(out.glyphs[1].text_offset == 3);
        CHECK(out.glyphs[1].x == 0.5f);
        CHECK(out.glyphs[2].glyph == B_ALEF);
        CHECK(out.glyphs[2].text_offset == 1);
        CHECK(out.glyphs[2].x == 0.875f);
    }
    if (out.run_count == 2)
    {
        CHECK(out.runs[0].direction == RBTTEXT_DIRECTION_LTR);
        CHECK(out.runs[0].bidi_level == 0);
        CHECK(out.runs[1].direction == RBTTEXT_DIRECTION_RTL);
        CHECK(out.runs[1].bidi_level == 1);
        CHECK(out.runs[1].script == RBTTEXT_TAG('H', 'e', 'b', 'r'));
    }

    // Latin in a right-to-left paragraph keeps its order, at level 2, and
    // starts from the right.
    desc = layout_desc(chain, "ab");
    desc.direction = RBTTEXT_DIRECTION_RTL;
    desc.max_width = 4.0f;
    desc.align = RBTTEXT_ALIGN_START;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    if (out.glyph_count == 2)
    {
        CHECK(out.glyphs[0].glyph == A_LOWER_A);
        CHECK(out.glyphs[0].x == 3.0f);
    }
    if (out.run_count == 1)
    {
        CHECK(out.runs[0].bidi_level == 2);
        CHECK(out.runs[0].direction == RBTTEXT_DIRECTION_LTR);
    }

    // AUTO takes the paragraph's direction from its first strong character.
    desc = layout_desc(chain, "\xD7\x90"
                              "a");
    desc.direction = RBTTEXT_DIRECTION_AUTO;
    if (!lay_out_and_read(&desc, &out))
        return;
    CHECK(out.glyph_count == 2);
    if (out.glyph_count == 2)
    {
        CHECK(out.glyphs[0].glyph == A_LOWER_A); // rightmost in logical order, leftmost on screen
        CHECK(out.glyphs[1].glyph == B_ALEF);
    }
}

static void test_layout_deterministic(void)
{
    rbttext_chain chain = open_chain_ab(NULL, NULL);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "fi AV az\naQ a\xD7\x90\xD7\x91 aa aa aa");
    desc.max_width = 3.0f;
    desc.em_size = 16.0f;
    LaidOut first, second;
    if (!lay_out_and_read(&desc, &first))
        return;
    rbttext_layout other = lay_out(&desc);
    if (!other)
        return;
    if (!read_layout(other, &second))
        return;
    CHECK(first.glyph_count == second.glyph_count);
    CHECK(first.line_count == second.line_count);
    CHECK(first.run_count == second.run_count);
    if (first.glyph_count == second.glyph_count && first.glyph_count)
        CHECK(memcmp(first.glyphs, second.glyphs, first.glyph_count * sizeof(RBTTEXT_GLYPH)) == 0);
    if (first.line_count == second.line_count && first.line_count)
        CHECK(memcmp(first.lines, second.lines, first.line_count * sizeof(RBTTEXT_LINE)) == 0);
    if (first.run_count == second.run_count && first.run_count)
        CHECK(memcmp(first.runs, second.runs, first.run_count * sizeof(RBTTEXT_RUN)) == 0);
}

static void test_layout_rebuild_and_failure(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_chain chain = open_chain(&a, 1);
    if (!chain)
        return;
    rbttext_layout layout = NULL;
    RBT_RESULT result = rbttext_layout_create(&layout);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    track_layout(layout);
    LaidOut out;
    if (!read_layout(layout, &out))
        return;
    CHECK(out.glyph_count == 0); // never built
    CHECK(out.line_count == 0);
    CHECK(out.glyphs == NULL);

    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "ab");
    RBTTEXT_ERROR error;
    result = rbttext_layout_build(layout, &desc, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    desc = layout_desc(chain, "b");
    CHECK(rbttext_layout_build(layout, &desc, &error) == RBT_RESULT_OK);
    if (!read_layout(layout, &out))
        return;
    CHECK(out.glyph_count == 1);

    // The argument checks a layout makes, each on its own.
    RBTTEXT_LAYOUT_DESC bad;
    bad = desc;
    bad.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    CHECK(rbttext_layout_build(layout, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.chain = NULL;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.text = NULL;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.direction = (RBTTEXT_DIRECTION)0;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad.direction = (RBTTEXT_DIRECTION)4;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.features = 0x80;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_FEATURE twice[2] = {{RBTTEXT_TAG('s', 'm', 'c', 'p'), 1}, {RBTTEXT_TAG('s', 'm', 'c', 'p'), 0}};
    bad = desc;
    bad.extra_features = twice;
    bad.extra_feature_count = 2;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad.extra_features = NULL;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.em_size = 0.0f;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad.em_size = NAN;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.max_width = -1.0f;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad.max_width = INFINITY;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.align = (RBTTEXT_ALIGN)0;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad.align = (RBTTEXT_ALIGN)6;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.line_spacing = 0.0f;
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.letter_spacing = NAN;
    error.message[0] = '\0';
    CHECK(rbttext_layout_build(layout, &bad, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(error.message[0] != '\0');

    // A failed build leaves the layout empty.
    if (!read_layout(layout, &out))
        return;
    CHECK(out.glyph_count == 0);
    CHECK(out.line_count == 0);

    const RBTTEXT_GLYPH *glyphs;
    uint32_t count;
    CHECK(rbttext_layout_get_glyphs(layout, NULL, &count) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_layout_get_glyphs(layout, &glyphs, NULL) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_LAYOUT_INFO info;
    memset(&info, 0, sizeof(info));
    info.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    CHECK(rbttext_layout_get_info(layout, &info) == RBT_RESULT_STRUCT_WRONG_TYPE);
}

// ---- Single-stroke faces ----------------------------------------------------------------

static void test_stroke_face(void)
{
    RBTTEXT_STROKE_FACE_DESC desc = stroke_desc();
    rbttext_face face = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_stroke(&desc, &face, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    track_face(face);
    if (result != RBT_RESULT_OK)
        return;

    RBTTEXT_FACE_METRICS m;
    memset(&m, 0, sizeof(m));
    m.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    result = rbttext_face_get_metrics(face, &m);
    if (!BUILT(result))
        return;
    CHECK(m.kind == RBTTEXT_FACE_KIND_STROKE);
    CHECK(m.units_per_em == 0);
    CHECK(m.glyph_count == 3); // .notdef and two
    CHECK(m.ascender == 0.75f);
    CHECK(m.descender == -0.25f);

    uint32_t glyph = 0;
    result = rbttext_face_find_glyph(face, 0x4C, &glyph);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(glyph == 1); // glyphs[0]

    const RbtVec2 *points = NULL;
    const RBTTEXT_STROKE_POLYLINE *polylines = NULL;
    uint32_t point_count = 0, polyline_count = 0;
    result = rbttext_face_get_glyph_strokes(face, 1, &points, &point_count, &polylines, &polyline_count);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(point_count == 3);
    CHECK(polyline_count == 1);
    if (point_count == 3 && polyline_count == 1)
    {
        CHECK(polylines[0].first_point == 0);
        CHECK(polylines[0].point_count == 3);
        CHECK(points[0].x == 0.125f);
        CHECK(points[0].y == -0.75f); // y down
        CHECK(points[1].y == 0.0f);
        CHECK(points[2].x == 0.5f);
    }
    CHECK(rbttext_face_get_glyph_strokes(face, 3, &points, &point_count, &polylines, &polyline_count) ==
          RBT_RESULT_NOT_FOUND);

    rbttext_chain chain = open_chain(&face, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC layout_d = layout_desc(chain, "L L");
    rbttext_layout layout = lay_out(&layout_d);
    if (!layout)
        return;
    LaidOut out;
    if (!read_layout(layout, &out))
        return;
    CHECK(out.glyph_count == 3);
    if (out.glyph_count == 3)
    {
        CHECK(out.glyphs[1].x == 0.625f);
        CHECK(out.glyphs[2].x == 0.875f);
    }
    uint32_t count = 0;
    result = rbttext_layout_get_strokes(layout, NULL, 0, &count);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(count == 4);
    RBTTEXT_SEGMENT segments[4];
    CHECK(rbttext_layout_get_strokes(layout, segments, 2, &count) == RBT_RESULT_LIMIT);
    CHECK(rbttext_layout_get_strokes(layout, segments, 4, &count) == RBT_RESULT_OK);
    CHECK(count == 4);
    if (count == 4)
    {
        CHECK(segments[0].x0 == 0.125f);
        CHECK(segments[0].y0 == 0.0f);
        CHECK(segments[0].x1 == 0.125f);
        CHECK(segments[0].y1 == 0.75f);
        CHECK(segments[0].glyph_index == 0);
        CHECK(segments[1].x1 == 0.5f);
        CHECK(segments[1].y1 == 0.75f);
        CHECK(segments[2].x0 == 1.0f);
        CHECK(segments[2].glyph_index == 2);
        CHECK(segments[3].x1 == 1.375f);
    }

    // A stroke face has no distance field, and a stroke layout no atlas
    // glyphs.
    RBTTEXT_GLYPH_GENERATE_DESC generate;
    memset(&generate, 0, sizeof(generate));
    generate.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    generate.face = face;
    generate.glyph = 1;
    generate.pixels_per_em = 32.0f;
    generate.distance_range = 4.0f;
    generate.max_edges = UINT32_MAX;
    RBTTEXT_GLYPH_IMAGE image;
    memset(&image, 0, sizeof(image));
    image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    result = rbttext_generate_glyph(&generate, NULL, 0, &image, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_ATLAS_DESC settings = atlas_desc(32.0f, 4.0f, 64, 4);
    rbttext_atlas atlas = NULL;
    result = rbttext_atlas_create(&settings, &atlas, &error);
    if (!BUILT(result))
        return;
    track_atlas(atlas);
    result = rbttext_atlas_add_layout(atlas, layout, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
}

static void test_stroke_face_duplicates(void)
{
    RBTTEXT_STROKE_GLYPH glyphs[2];
    memcpy(glyphs, stroke_glyphs, sizeof(glyphs));
    glyphs[1].codepoint = glyphs[0].codepoint;
    RBTTEXT_STROKE_FACE_DESC desc = stroke_desc();
    desc.glyphs = glyphs;
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_stroke(&desc, &face, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(face == NULL);
    track_face(result == RBT_RESULT_OK ? face : NULL);
}

static void test_hershey_face(void)
{
    RBTTEXT_HERSHEY_FACE_DESC desc = hershey_desc();
    rbttext_face face = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_hershey(&desc, &face, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    track_face(face);
    if (result != RBT_RESULT_OK)
        return;

    uint32_t glyph_i = 0, glyph_h = 0;
    result = rbttext_face_find_glyph(face, 0x49, &glyph_i);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(rbttext_face_find_glyph(face, 0x48, &glyph_h) == RBT_RESULT_OK);

    const RbtVec2 *points = NULL;
    const RBTTEXT_STROKE_POLYLINE *polylines = NULL;
    uint32_t point_count = 0, polyline_count = 0;
    result = rbttext_face_get_glyph_strokes(face, glyph_i, &points, &point_count, &polylines, &polyline_count);
    if (!BUILT(result))
        return;
    CHECK(point_count == 2);
    CHECK(polyline_count == 1);
    if (point_count == 2)
    {
        CHECK(points[0].x == 0.125f); // (0 - left -4) / 32
        CHECK(points[0].y == -0.25f); // file y -4, baseline 4: a quarter em up
        CHECK(points[1].y == 0.0f);
    }
    // The pen lifts between the H's two strokes.
    CHECK(rbttext_face_get_glyph_strokes(face, glyph_h, &points, &point_count, &polylines, &polyline_count) ==
          RBT_RESULT_OK);
    CHECK(polyline_count == 2);
    CHECK(point_count == 4);
    if (point_count == 4)
    {
        CHECK(points[0].x == 0.0625f);
        CHECK(points[3].x == 0.1875f);
    }

    rbttext_chain chain = open_chain(&face, 1);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC layout_d = layout_desc(chain, "I I");
    rbttext_layout layout = lay_out(&layout_d);
    if (!layout)
        return;
    LaidOut out;
    if (!read_layout(layout, &out))
        return;
    CHECK(out.glyph_count == 3);
    if (out.glyph_count == 3)
    {
        CHECK(out.glyphs[1].x == 0.25f); // the space, 8 units
        CHECK(out.glyphs[2].x == 0.5f);
    }
    RBTTEXT_SEGMENT segments[2];
    uint32_t count = 0;
    result = rbttext_layout_get_strokes(layout, segments, 2, &count);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(count == 2);
    if (count == 2)
    {
        CHECK(segments[0].x0 == 0.125f);
        CHECK(segments[0].y0 == 0.5f);
        CHECK(segments[0].y1 == 0.75f);
        CHECK(segments[1].x0 == 0.625f);
    }

    // Not a Hershey font, and a codepoint list that doesn't match.
    RBTTEXT_HERSHEY_FACE_DESC bad = desc;
    bad.data = "hello, world";
    bad.data_size = 12;
    bad.codepoints = NULL;
    bad.codepoint_count = 0;
    bad.first_codepoint = 0x20;
    rbttext_face other = (rbttext_face)SENTINEL;
    result = rbttext_face_create_hershey(&bad, &other, &error);
    CHECK(result == RBT_RESULT_TEXT_NOT_A_FONT);
    CHECK(other == NULL);
    track_face(result == RBT_RESULT_OK ? other : NULL);
    bad = desc;
    bad.codepoint_count = 2;
    other = (rbttext_face)SENTINEL;
    result = rbttext_face_create_hershey(&bad, &other, &error);
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
    track_face(result == RBT_RESULT_OK ? other : NULL);
}

// ---- Distance fields ------------------------------------------------------------------

static RBTTEXT_GLYPH_GENERATE_DESC generate_desc(rbttext_face face, uint32_t glyph, float pixels_per_em,
                                                float distance_range)
{
    RBTTEXT_GLYPH_GENERATE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    desc.face = face;
    desc.glyph = glyph;
    desc.pixels_per_em = pixels_per_em;
    desc.distance_range = distance_range;
    desc.max_edges = UINT32_MAX; // no cap: the tests' own fonts (rbttext.h, "Edges")
    return desc;
}

static RBTTEXT_GLYPH_IMAGE empty_image(void)
{
    RBTTEXT_GLYPH_IMAGE image;
    memset(&image, 0, sizeof(image));
    image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    return image;
}

// Generates a glyph into tracked memory, or returns NULL.
static uint8_t *generate(const RBTTEXT_GLYPH_GENERATE_DESC *desc, RBTTEXT_GLYPH_IMAGE *image, uint64_t *out_size)
{
    *image = empty_image();
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_generate_glyph(desc, NULL, 0, image, &error);
    if (!BUILT(result))
        return NULL;
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
        return NULL;
    uint64_t size = (uint64_t)image->width * image->height * 4;
    uint8_t *pixels = (uint8_t *)track_memory((size_t)size);
    if (!pixels)
        return NULL;
    RBTTEXT_GLYPH_IMAGE again = empty_image();
    result = rbttext_generate_glyph(desc, size ? pixels : NULL, size, &again, &error);
    if (!BUILT(result))
        return NULL;
    CHECK(result == RBT_RESULT_OK);
    CHECK(again.width == image->width);
    CHECK(again.height == image->height);
    CHECK(again.plane_left == image->plane_left);
    CHECK(again.plane_bottom == image->plane_bottom);
    *out_size = size;
    return result == RBT_RESULT_OK ? pixels : NULL;
}

// A channel of [pixels] sampled bilinearly at the point (ex, ey), in em
// units from the glyph's origin with y down, through the image's plane
// bounds; 0 to 255.
static double sample(const uint8_t *pixels, const RBTTEXT_GLYPH_IMAGE *image, int channel, double ex, double ey)
{
    double u = (ex - image->plane_left) / (image->plane_right - image->plane_left) * image->width - 0.5;
    double v = (ey - image->plane_top) / (image->plane_bottom - image->plane_top) * image->height - 0.5;
    int x0 = (int)floor(u), y0 = (int)floor(v);
    double fx = u - x0, fy = v - y0;
    double value = 0.0;
    for (int dy = 0; dy < 2; dy++)
        for (int dx = 0; dx < 2; dx++)
        {
            int x = x0 + dx, y = y0 + dy;
            if (x < 0)
                x = 0;
            if (y < 0)
                y = 0;
            if (x >= (int)image->width)
                x = (int)image->width - 1;
            if (y >= (int)image->height)
                y = (int)image->height - 1;
            double weight = (dx ? fx : 1.0 - fx) * (dy ? fy : 1.0 - fy);
            value += weight * pixels[((size_t)y * image->width + x) * 4 + channel];
        }
    return value;
}

static double median_at(const uint8_t *pixels, const RBTTEXT_GLYPH_IMAGE *image, double ex, double ey)
{
    double r = sample(pixels, image, 0, ex, ey);
    double g = sample(pixels, image, 1, ex, ey);
    double b = sample(pixels, image, 2, ex, ey);
    double lo = r < g ? r : g, hi = r < g ? g : r;
    return b < lo ? lo : (b > hi ? hi : b);
}

static void test_distance_field(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    // Glyph 'a' is the square [0.0625, 0.4375] by [0, 0.375] em, y up: at
    // 64 pixels per em, 24 pixels a side; the range is 4 pixels.
    RBTTEXT_GLYPH_GENERATE_DESC desc = generate_desc(a, A_LOWER_A, 64.0f, 4.0f);
    RBTTEXT_GLYPH_IMAGE image;
    uint64_t size = 0;
    uint8_t *pixels = generate(&desc, &image, &size);
    if (!pixels)
        return;
    CHECK(image.base.type == RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE);
    CHECK(image.base.next == NULL);
    const double margin = 2.0 / 64.0; // half the range, in em
    CHECK(image.plane_left <= 0.0625 - margin);
    CHECK(image.plane_right >= 0.4375 + margin);
    CHECK(image.plane_top <= -0.375 - margin);
    CHECK(image.plane_bottom >= 0.0 + margin);
    CHECK(fabs((image.plane_right - image.plane_left) * 64.0 - image.width) < 1e-3);
    CHECK(fabs((image.plane_bottom - image.plane_top) * 64.0 - image.height) < 1e-3);

    // Alpha is the true signed distance: 0.5 on the outline, a quarter
    // more per pixel inside, clamped.
    const double mid_y = -0.1875;
    CHECK(sample(pixels, &image, 3, 0.25, mid_y) >= 250.0);
    CHECK(fabs(sample(pixels, &image, 3, 0.0625, mid_y) - 127.5) <= 20.0);
    CHECK(fabs(sample(pixels, &image, 3, 0.0625 + 1.0 / 64.0, mid_y) - 191.25) <= 20.0);
    CHECK(fabs(sample(pixels, &image, 3, 0.0625 - 1.0 / 64.0, mid_y) - 63.75) <= 20.0);
    CHECK(fabs(sample(pixels, &image, 3, 0.25, -0.375) - 127.5) <= 20.0); // the top edge
    CHECK(pixels[3] <= 8);                                               // the corner pixel, outside
    // The median of RGB agrees near the edge and inside.
    CHECK(median_at(pixels, &image, 0.25, mid_y) >= 250.0);
    CHECK(fabs(median_at(pixels, &image, 0.0625, mid_y) - 127.5) <= 24.0);
    CHECK(median_at(pixels, &image, image.plane_left + 0.5 / 64.0, image.plane_top + 0.5 / 64.0) <= 8.0);

    // The same glyph again gives the same bytes.
    RBTTEXT_GLYPH_IMAGE image2;
    uint64_t size2 = 0;
    uint8_t *pixels2 = generate(&desc, &image2, &size2);
    if (!pixels2)
        return;
    CHECK(size2 == size);
    if (size2 == size)
        CHECK(memcmp(pixels, pixels2, (size_t)size) == 0);

    // Too little memory, a glyph past the last, and a glyph with no outline.
    RBTTEXT_GLYPH_IMAGE out = empty_image();
    RBTTEXT_ERROR error;
    CHECK(rbttext_generate_glyph(&desc, pixels, size - 1, &out, &error) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_GLYPH_GENERATE_DESC past = generate_desc(a, 9, 64.0f, 4.0f);
    out = empty_image();
    CHECK(rbttext_generate_glyph(&past, NULL, 0, &out, &error) == RBT_RESULT_NOT_FOUND);
    RBTTEXT_GLYPH_GENERATE_DESC space = generate_desc(a, A_SPACE, 64.0f, 4.0f);
    out = empty_image();
    CHECK(rbttext_generate_glyph(&space, NULL, 0, &out, &error) == RBT_RESULT_OK);
    CHECK(out.width == 0);
    CHECK(out.height == 0);
    CHECK(out.plane_left == 0.0f);
    CHECK(out.plane_right == 0.0f);

    // The argument checks that need a face.
    RBTTEXT_GLYPH_GENERATE_DESC bad = desc;
    bad.pixels_per_em = 0.0f;
    out = empty_image();
    CHECK(rbttext_generate_glyph(&bad, NULL, 0, &out, &error) == RBT_RESULT_INVALID_ARGUMENT);
    bad = desc;
    bad.distance_range = NAN;
    CHECK(rbttext_generate_glyph(&bad, NULL, 0, &out, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_generate_glyph(&desc, NULL, 16, &out, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_generate_glyph(&desc, NULL, 0, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    out.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH;
    CHECK(rbttext_generate_glyph(&desc, NULL, 0, &out, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
}

// ---- The atlas ------------------------------------------------------------------------

static rbttext_atlas open_atlas(float pixels_per_em, float distance_range, uint32_t page, uint32_t max_pages)
{
    RBTTEXT_ATLAS_DESC desc = atlas_desc(pixels_per_em, distance_range, page, max_pages);
    rbttext_atlas atlas = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_atlas_create(&desc, &atlas, &error);
    if (!BUILT(result))
        return NULL;
    CHECK(result == RBT_RESULT_OK);
    track_atlas(atlas);
    return atlas;
}

static bool read_atlas_info(rbttext_atlas atlas, RBTTEXT_ATLAS_INFO *info)
{
    memset(info, 0, sizeof(*info));
    info->base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_INFO;
    RBT_RESULT result = rbttext_atlas_get_info(atlas, info);
    if (!BUILT(result))
        return false;
    CHECK(result == RBT_RESULT_OK);
    return result == RBT_RESULT_OK;
}

static RBTTEXT_ATLAS_GLYPH empty_atlas_glyph(void)
{
    RBTTEXT_ATLAS_GLYPH glyph;
    memset(&glyph, 0, sizeof(glyph));
    glyph.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH;
    return glyph;
}

// Generates and inserts one glyph; false if pending or failed.
static bool insert(rbttext_atlas atlas, rbttext_face face, uint32_t glyph, RBTTEXT_ATLAS_GLYPH *out_glyph,
                   const uint8_t **out_pixels, RBTTEXT_GLYPH_IMAGE *out_image)
{
    RBTTEXT_ATLAS_INFO info;
    if (!read_atlas_info(atlas, &info))
        return false;
    RBTTEXT_GLYPH_GENERATE_DESC desc = generate_desc(face, glyph, info.pixels_per_em, info.distance_range);
    uint64_t size = 0;
    uint8_t *pixels = generate(&desc, out_image, &size);
    if (!pixels)
        return false; // pending, or failed
    *out_glyph = empty_atlas_glyph();
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_atlas_insert(atlas, &desc, size ? pixels : NULL, size, out_glyph, &error);
    if (!BUILT(result))
        return false;
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
        printf("  %s\n", error.message);
    if (out_pixels)
        *out_pixels = pixels;
    return result == RBT_RESULT_OK;
}

static bool rects_overlap(const RBTTEXT_ATLAS_GLYPH *a, const RBTTEXT_ATLAS_GLYPH *b)
{
    if (a->page != b->page)
        return false;
    if (a->width == 0 || a->height == 0 || b->width == 0 || b->height == 0)
        return false;
    if (a->x + a->width <= b->x || b->x + b->width <= a->x)
        return false;
    return !(a->y + a->height <= b->y || b->y + b->height <= a->y);
}

static void test_atlas_packing(void)
{
    rbttext_face a = NULL, b = NULL;
    rbttext_chain chain = open_chain_ab(&a, &b);
    if (!chain)
        return;
    // Pages of 48 pixels hold a couple of glyphs each, so this spreads
    // over several.
    rbttext_atlas atlas = open_atlas(32.0f, 4.0f, 48, 64);
    if (!atlas)
        return;
    RBTTEXT_ATLAS_INFO info;
    if (!read_atlas_info(atlas, &info))
        return;
    CHECK(info.page_count == 0);
    CHECK(info.glyph_count == 0);
    CHECK(info.pixels_per_em == 32.0f);
    CHECK(info.distance_range == 4.0f);
    CHECK(info.page_width == 48);
    CHECK(info.page_height == 48);

    enum { COUNT = 13 };
    rbttext_face faces[COUNT];
    uint32_t ids[COUNT];
    RBTTEXT_ATLAS_GLYPH placed[COUNT];
    const uint8_t *images[COUNT];
    RBTTEXT_GLYPH_IMAGE sizes[COUNT];
    int n = 0;
    for (uint32_t g = 0; g < 9; g++)
    {
        faces[n] = a;
        ids[n++] = g;
    }
    for (uint32_t g = 0; g < 5; g++)
    {
        if (g == B_HAN_ONE)
            continue; // wider than a 48-pixel page at 32 pixels per em
        faces[n] = b;
        ids[n++] = g;
    }
    for (int i = 0; i < n; i++)
        if (!insert(atlas, faces[i], ids[i], &placed[i], &images[i], &sizes[i]))
            return;
    if (!read_atlas_info(atlas, &info))
        return;
    CHECK(info.glyph_count == (uint32_t)n);
    CHECK(info.page_count > 1);

    for (int i = 0; i < n; i++)
    {
        const RBTTEXT_ATLAS_GLYPH *p = &placed[i];
        CHECK(p->base.type == RBT_STRUCT_TYPE_TEXT_ATLAS_GLYPH);
        CHECK(p->page < info.page_count);
        CHECK(p->x + p->width <= info.page_width);
        CHECK(p->y + p->height <= info.page_height);
        CHECK(p->width == sizes[i].width);
        CHECK(p->height == sizes[i].height);
        CHECK(p->plane_left == sizes[i].plane_left);
        CHECK(p->plane_top == sizes[i].plane_top);
        CHECK(p->plane_right == sizes[i].plane_right);
        CHECK(p->plane_bottom == sizes[i].plane_bottom);
        for (int j = 0; j < i; j++)
            CHECK(!rects_overlap(p, &placed[j]));
        // The page holds the image as generated.
        const void *page = NULL;
        CHECK(rbttext_atlas_get_page(atlas, p->page, &page) == RBT_RESULT_OK);
        if (page && images[i])
        {
            const uint8_t *row = (const uint8_t *)page;
            for (uint32_t y = 0; y < p->height; y++)
                CHECK(memcmp(row + ((size_t)(p->y + y) * info.page_width + p->x) * 4,
                             images[i] + (size_t)y * p->width * 4, (size_t)p->width * 4) == 0);
        }
        // Found where it was put.
        RBTTEXT_ATLAS_GLYPH found = empty_atlas_glyph();
        CHECK(rbttext_atlas_find_glyph(atlas, faces[i], ids[i], &found) == RBT_RESULT_OK);
        CHECK(found.page == p->page);
        CHECK(found.x == p->x);
        CHECK(found.y == p->y);
    }
    const void *page = NULL;
    CHECK(rbttext_atlas_get_page(atlas, info.page_count, &page) == RBT_RESULT_NOT_FOUND);
    RBTTEXT_ATLAS_GLYPH found = empty_atlas_glyph();
    CHECK(rbttext_atlas_find_glyph(atlas, b, B_HAN_ONE, &found) == RBT_RESULT_NOT_FOUND);

    // Inserting a glyph again leaves it where it is.
    RBTTEXT_ATLAS_GLYPH again;
    const uint8_t *image_again;
    RBTTEXT_GLYPH_IMAGE size_again;
    if (!insert(atlas, a, A_LOWER_B, &again, &image_again, &size_again))
        return;
    CHECK(again.page == placed[A_LOWER_B].page);
    CHECK(again.x == placed[A_LOWER_B].x);
    CHECK(again.y == placed[A_LOWER_B].y);
    RBTTEXT_ATLAS_INFO after;
    if (!read_atlas_info(atlas, &after))
        return;
    CHECK(after.glyph_count == info.glyph_count);
}

static void test_atlas_dirty(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    rbttext_atlas atlas = open_atlas(32.0f, 4.0f, 48, 64);
    if (!atlas)
        return;
    RBTTEXT_ATLAS_GLYPH placed[4];
    RBTTEXT_GLYPH_IMAGE sizes[4];
    const uint32_t ids[4] = {A_LOWER_A, A_LOWER_B, A_LOWER_F, A_UPPER_V};
    for (int i = 0; i < 4; i++)
        if (!insert(atlas, a, ids[i], &placed[i], NULL, &sizes[i]))
            return;
    RBTTEXT_ATLAS_INFO info;
    if (!read_atlas_info(atlas, &info))
        return;
    CHECK(info.dirty_rect_count >= 1);
    CHECK(info.dirty_rect_count <= info.page_count);

    RBTTEXT_DIRTY_RECT rects[64];
    uint32_t count = 99;
    RBT_RESULT result = rbttext_atlas_take_dirty(atlas, NULL, 0, &count);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(count == 0); // nothing taken
    // Take one, then the rest.
    CHECK(rbttext_atlas_take_dirty(atlas, rects, 1, &count) == RBT_RESULT_OK);
    CHECK(count == 1);
    uint32_t taken = count;
    CHECK(rbttext_atlas_take_dirty(atlas, rects + 1, 63, &count) == RBT_RESULT_OK);
    taken += count;
    CHECK(taken == info.dirty_rect_count);
    for (uint32_t i = 0; i < taken; i++)
    {
        CHECK(rects[i].page < info.page_count);
        CHECK(rects[i].width > 0);
        CHECK(rects[i].height > 0);
        CHECK(rects[i].x + rects[i].width <= info.page_width);
        CHECK(rects[i].y + rects[i].height <= info.page_height);
        if (i > 0)
            CHECK(rects[i].page > rects[i - 1].page);
    }
    // Every glyph lies inside its page's rectangle.
    for (int g = 0; g < 4; g++)
    {
        bool covered = false;
        for (uint32_t i = 0; i < taken; i++)
        {
            const RBTTEXT_DIRTY_RECT *r = &rects[i];
            if (r->page == placed[g].page && r->x <= placed[g].x && r->y <= placed[g].y &&
                placed[g].x + placed[g].width <= r->x + r->width && placed[g].y + placed[g].height <= r->y + r->height)
                covered = true;
        }
        CHECK(covered);
    }
    if (!read_atlas_info(atlas, &info))
        return;
    CHECK(info.dirty_rect_count == 0);
    CHECK(rbttext_atlas_take_dirty(atlas, rects, 64, &count) == RBT_RESULT_OK);
    CHECK(count == 0);

    // One more glyph: one rectangle, around it.
    RBTTEXT_ATLAS_GLYPH more;
    RBTTEXT_GLYPH_IMAGE more_size;
    if (!insert(atlas, a, A_UPPER_A, &more, NULL, &more_size))
        return;
    CHECK(rbttext_atlas_take_dirty(atlas, rects, 64, &count) == RBT_RESULT_OK);
    CHECK(count == 1);
    if (count == 1)
    {
        CHECK(rects[0].page == more.page);
        CHECK(rects[0].x <= more.x);
        CHECK(rects[0].y <= more.y);
        CHECK(more.x + more.width <= rects[0].x + rects[0].width);
        CHECK(more.y + more.height <= rects[0].y + rects[0].height);
    }
    CHECK(rbttext_atlas_take_dirty(atlas, NULL, 4, &count) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_atlas_take_dirty(atlas, rects, 4, NULL) == RBT_RESULT_INVALID_ARGUMENT);
}

static void test_atlas_limits(void)
{
    rbttext_face a = NULL, b = NULL;
    rbttext_chain chain = open_chain_ab(&a, &b);
    if (!chain)
        return;
    // A glyph wider than a page: U+4E00 in font B is 1.25 em.
    rbttext_atlas small = open_atlas(32.0f, 4.0f, 36, 8);
    if (!small)
        return;
    RBTTEXT_GLYPH_GENERATE_DESC wide = generate_desc(b, B_HAN_ONE, 32.0f, 4.0f);
    RBTTEXT_GLYPH_IMAGE image;
    uint64_t size = 0;
    uint8_t *pixels = generate(&wide, &image, &size);
    if (!pixels)
        return;
    RBTTEXT_ATLAS_GLYPH placed = empty_atlas_glyph();
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_atlas_insert(small, &wide, pixels, size, &placed, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_LIMIT);

    // One page only: full sooner or later.
    rbttext_atlas one = open_atlas(32.0f, 4.0f, 48, 1);
    if (!one)
        return;
    bool limited = false;
    for (uint32_t g = 0; g < 9 && !limited; g++)
    {
        RBTTEXT_GLYPH_GENERATE_DESC desc = generate_desc(a, g, 32.0f, 4.0f);
        pixels = generate(&desc, &image, &size);
        if (!pixels)
            return;
        placed = empty_atlas_glyph();
        result = rbttext_atlas_insert(one, &desc, size ? pixels : NULL, size, &placed, &error);
        CHECK(result == RBT_RESULT_OK || result == RBT_RESULT_LIMIT);
        limited = result == RBT_RESULT_LIMIT;
    }
    CHECK(limited);
    RBTTEXT_ATLAS_INFO info;
    if (!read_atlas_info(one, &info))
        return;
    CHECK(info.page_count == 1);

    // Settings other than the atlas's, and pixels of the wrong size.
    RBTTEXT_GLYPH_GENERATE_DESC other = generate_desc(a, A_LOWER_A, 48.0f, 4.0f);
    pixels = generate(&other, &image, &size);
    if (!pixels)
        return;
    result = rbttext_atlas_insert(small, &other, pixels, size, NULL, &error);
    CHECK(result == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_GLYPH_GENERATE_DESC right = generate_desc(a, A_LOWER_A, 32.0f, 4.0f);
    pixels = generate(&right, &image, &size);
    if (!pixels)
        return;
    CHECK(rbttext_atlas_insert(small, &right, pixels, size - 4, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(rbttext_atlas_insert(small, &right, NULL, size, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    RBTTEXT_ATLAS_GLYPH wrong = empty_atlas_glyph();
    wrong.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    CHECK(rbttext_atlas_insert(small, &right, pixels, size, &wrong, &error) == RBT_RESULT_STRUCT_WRONG_TYPE);
    CHECK(rbttext_atlas_insert(small, &right, pixels, size, NULL, &error) == RBT_RESULT_OK);
}

static void test_atlas_add_layout(void)
{
    rbttext_chain chain = open_chain_ab(NULL, NULL);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "fib azQ");
    rbttext_layout layout = lay_out(&desc);
    if (!layout)
        return;
    rbttext_atlas atlas = open_atlas(32.0f, 4.0f, 128, 16);
    if (!atlas)
        return;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_atlas_add_layout(atlas, layout, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    LaidOut out;
    if (!read_layout(layout, &out))
        return;
    for (uint32_t i = 0; i < out.glyph_count; i++)
    {
        rbttext_face face = rbttext_chain_get_face(chain, out.glyphs[i].face_index);
        RBTTEXT_ATLAS_GLYPH found = empty_atlas_glyph();
        CHECK(rbttext_atlas_find_glyph(atlas, face, out.glyphs[i].glyph, &found) == RBT_RESULT_OK);
    }
    // Adding it again adds nothing.
    RBTTEXT_ATLAS_INFO before, after;
    if (!read_atlas_info(atlas, &before))
        return;
    CHECK(rbttext_atlas_add_layout(atlas, layout, &error) == RBT_RESULT_OK);
    if (!read_atlas_info(atlas, &after))
        return;
    CHECK(after.glyph_count == before.glyph_count);
}

static void test_atlas_save_load(void)
{
    rbttext_face a = NULL, b = NULL;
    rbttext_chain chain = open_chain_ab(&a, &b);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC layout_d = layout_desc(chain, "ab fi AV z");
    rbttext_layout layout = lay_out(&layout_d);
    if (!layout)
        return;
    RBTTEXT_ATLAS_DESC settings = atlas_desc(32.0f, 4.0f, 64, 16);
    rbttext_atlas atlas = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_atlas_create(&settings, &atlas, &error);
    if (!BUILT(result))
        return;
    track_atlas(atlas);
    result = rbttext_atlas_add_layout(atlas, layout, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);

    rbttext_face faces[2] = {a, b};
    uint64_t size = 0;
    result = rbttext_atlas_save(atlas, faces, 2, NULL, 0, &size, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    CHECK(size > 0);
    uint8_t *saved = (uint8_t *)track_memory((size_t)size);
    uint8_t *saved_again = (uint8_t *)track_memory((size_t)size);
    if (!saved || !saved_again)
        return;
    uint64_t written = 0;
    CHECK(rbttext_atlas_save(atlas, faces, 2, saved, size - 1, &written, &error) == RBT_RESULT_LIMIT);
    CHECK(rbttext_atlas_save(atlas, faces, 2, saved, size, &written, &error) == RBT_RESULT_OK);
    CHECK(written == size);
    CHECK(rbttext_atlas_save(atlas, faces, 2, saved_again, size, &written, &error) == RBT_RESULT_OK);
    CHECK(memcmp(saved, saved_again, (size_t)size) == 0);
    // A face the atlas holds glyphs of must be listed.
    CHECK(rbttext_atlas_save(atlas, faces, 1, saved_again, size, &written, &error) == RBT_RESULT_INVALID_ARGUMENT);

    RBTTEXT_ATLAS_LOAD_DESC load;
    memset(&load, 0, sizeof(load));
    load.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
    load.atlas = &settings;
    load.data = saved;
    load.data_size = size;
    load.faces = faces;
    load.face_count = 2;
    rbttext_atlas loaded = NULL;
    result = rbttext_atlas_load(&load, &loaded, &error);
    if (!BUILT(result))
        return;
    CHECK(result == RBT_RESULT_OK);
    track_atlas(loaded);
    if (result != RBT_RESULT_OK)
        return;

    RBTTEXT_ATLAS_INFO original, copy;
    if (!read_atlas_info(atlas, &original))
        return;
    if (!read_atlas_info(loaded, &copy))
        return;
    CHECK(copy.page_count == original.page_count);
    CHECK(copy.glyph_count == original.glyph_count);
    CHECK(copy.dirty_rect_count == copy.page_count); // every page, in full
    LaidOut out;
    if (!read_layout(layout, &out))
        return;
    for (uint32_t i = 0; i < out.glyph_count; i++)
    {
        rbttext_face face = rbttext_chain_get_face(chain, out.glyphs[i].face_index);
        RBTTEXT_ATLAS_GLYPH x = empty_atlas_glyph(), y = empty_atlas_glyph();
        CHECK(rbttext_atlas_find_glyph(atlas, face, out.glyphs[i].glyph, &x) == RBT_RESULT_OK);
        CHECK(rbttext_atlas_find_glyph(loaded, face, out.glyphs[i].glyph, &y) == RBT_RESULT_OK);
        CHECK(x.page == y.page);
        CHECK(x.x == y.x);
        CHECK(x.y == y.y);
        CHECK(x.width == y.width);
        CHECK(x.plane_top == y.plane_top);
    }
    for (uint32_t p = 0; p < copy.page_count; p++)
    {
        const void *x = NULL, *y = NULL;
        CHECK(rbttext_atlas_get_page(atlas, p, &x) == RBT_RESULT_OK);
        CHECK(rbttext_atlas_get_page(loaded, p, &y) == RBT_RESULT_OK);
        if (x && y)
            CHECK(memcmp(x, y, (size_t)copy.page_width * copy.page_height * 4) == 0);
    }
    RBTTEXT_DIRTY_RECT rects[16];
    uint32_t count = 0;
    CHECK(rbttext_atlas_take_dirty(loaded, rects, 16, &count) == RBT_RESULT_OK);
    for (uint32_t i = 0; i < count; i++)
    {
        CHECK(rects[i].x == 0);
        CHECK(rects[i].y == 0);
        CHECK(rects[i].width == copy.page_width);
        CHECK(rects[i].height == copy.page_height);
    }

    // Other settings, other faces, fewer faces: a mismatch.
    rbttext_atlas refused = (rbttext_atlas)SENTINEL;
    RBTTEXT_ATLAS_DESC other_settings = atlas_desc(48.0f, 4.0f, 64, 16);
    RBTTEXT_ATLAS_LOAD_DESC bad = load;
    bad.atlas = &other_settings;
    CHECK(rbttext_atlas_load(&bad, &refused, &error) == RBT_RESULT_TEXT_ATLAS_MISMATCH);
    CHECK(refused == NULL);
    rbttext_face swapped[2] = {b, a};
    bad = load;
    bad.faces = swapped;
    CHECK(rbttext_atlas_load(&bad, &refused, &error) == RBT_RESULT_TEXT_ATLAS_MISMATCH);
    bad = load;
    bad.face_count = 1;
    CHECK(rbttext_atlas_load(&bad, &refused, &error) == RBT_RESULT_TEXT_ATLAS_MISMATCH);

    // Damaged bytes: corrupt.
    memcpy(saved_again, saved, (size_t)size);
    saved_again[size / 2] ^= 0x5A;
    bad = load;
    bad.data = saved_again;
    CHECK(rbttext_atlas_load(&bad, &refused, &error) == RBT_RESULT_CORRUPT_DATA);
    CHECK(refused == NULL);
    bad = load;
    bad.data_size = size - 1;
    refused = (rbttext_atlas)SENTINEL;
    CHECK(rbttext_atlas_load(&bad, &refused, &error) == RBT_RESULT_CORRUPT_DATA);
    CHECK(refused == NULL);
}

// ---- Running ------------------------------------------------------------------------

static int tests_run = 0;
static int tests_passed = 0;
static int tests_pending = 0;
static int tests_failed = 0;

// ---- CAD single-stroke formats and variable fonts (2026-10-30) ----------------

static const char *data_dir = NULL; // the tests' data folder, argv[1]

static RBTTEXT_STROKE_METRICS cad_metrics(void)
{
    RBTTEXT_STROKE_METRICS m;
    m.ascender = 1.0f;
    m.descender = -0.25f;
    m.line_gap = 0.0f;
    return m;
}

static rbttext_face lff_face(const char *text, RBT_RESULT *out_result)
{
    RBTTEXT_LFF_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_LFF_FACE_DESC;
    d.data = text;
    d.data_size = strlen(text);
    d.units_per_em = 9.0f;
    d.arc_tolerance = 0.01f;
    d.metrics = cad_metrics();
    loose_lff_caps(&d);
    rbttext_face face = NULL;
    *out_result = rbttext_face_create_lff(&d, &face, NULL);
    if (face)
        track_face(face);
    return face;
}

static bool strokes_of(rbttext_face face, uint32_t codepoint, const RbtVec2 **points, uint32_t *point_count,
                       const RBTTEXT_STROKE_POLYLINE **polylines, uint32_t *polyline_count)
{
    uint32_t glyph = 0;
    if (rbttext_face_find_glyph(face, codepoint, &glyph) != RBT_RESULT_OK)
        return false;
    return rbttext_face_get_glyph_strokes(face, glyph, points, point_count, polylines, polyline_count) == RBT_RESULT_OK;
}

// LFF: an I, an O-like half circle by a bulge, an L referring to the I, the
// space LibreCAD's fonts leave out; then every refusal.
static void test_lff_face(void)
{
    const char *text = "# Format: LibreCAD Font 1\n"
                       "# LetterSpacing: 2\n"
                       "# WordSpacing: 5\n"
                       "\n"
                       "[0049] I\n"
                       "0,0;0,9\n"
                       "\n"
                       "[004F] O\n"
                       "4,0;4,8,A1\n"
                       "\n"
                       "[004C] L\n"
                       "C0049\n"
                       "0,0;5,0\n";
    RBT_RESULT result;
    rbttext_face face = lff_face(text, &result);
    CHECK(result == RBT_RESULT_OK);
    if (!face)
        return;
    const RbtVec2 *points = NULL;
    const RBTTEXT_STROKE_POLYLINE *lines = NULL;
    uint32_t point_count = 0, line_count = 0;
    CHECK(strokes_of(face, 0x49, &points, &point_count, &lines, &line_count));
    CHECK(point_count == 2 && line_count == 1);
    if (point_count == 2)
        CHECK(points[0].y == 0.0f && points[1].y == -1.0f); // 9 up, y down in em
    // The arc: every point on the circle round (4, 4), radius 4, to the
    // right of the chord (anticlockwise from the bottom), and no chord's
    // middle further inside than the tolerance.
    CHECK(strokes_of(face, 0x4F, &points, &point_count, &lines, &line_count));
    CHECK(line_count == 1 && point_count > 8);
    float rightmost = 0.0f;
    for (uint32_t i = 0; i < point_count; i++)
    {
        const float x = points[i].x * 9.0f - 4.0f, y = -points[i].y * 9.0f - 4.0f;
        CHECK(fabsf(sqrtf(x * x + y * y) - 4.0f) < 1e-4f);
        CHECK(x >= -1e-4f);
        if (points[i].x > rightmost)
            rightmost = points[i].x;
        if (i > 0)
        {
            const float mx = (points[i].x + points[i - 1].x) * 4.5f - 4.0f;
            const float my = -(points[i].y + points[i - 1].y) * 4.5f - 4.0f;
            CHECK(4.0f - sqrtf(mx * mx + my * my) <= 0.01f * 9.0f + 1e-4f);
        }
    }
    CHECK(fabsf(rightmost - 8.0f / 9.0f) < 1e-4f);
    // L: the I's stroke copied, then its foot.
    CHECK(strokes_of(face, 0x4C, &points, &point_count, &lines, &line_count));
    CHECK(line_count == 2 && point_count == 4);
    // Advances: the rightmost x plus the letter spacing; the space, the
    // word spacing.
    rbttext_chain chain = open_chain(&face, 1);
    if (chain)
    {
        RBTTEXT_LAYOUT_DESC ld = layout_desc(chain, "I O");
        rbttext_layout layout = lay_out(&ld);
        LaidOut out;
        if (layout && read_layout(layout, &out) && out.glyph_count == 3)
        {
            CHECK(fabsf(out.glyphs[1].x - 2.0f / 9.0f) < 1e-6f);
            CHECK(fabsf(out.glyphs[2].x - 7.0f / 9.0f) < 1e-6f);
        }
        else
            CHECK(!"the LFF face lays out");
    }
    // The same text, the same face, bit for bit.
    rbttext_face again = lff_face(text, &result);
    const RbtVec2 *points2 = NULL;
    uint32_t point_count2 = 0;
    CHECK(again && strokes_of(face, 0x4F, &points, &point_count, &lines, &line_count) &&
          strokes_of(again, 0x4F, &points2, &point_count2, &lines, &line_count) && point_count == point_count2 &&
          memcmp(points, points2, sizeof(RbtVec2) * point_count) == 0);

    const char *bad[] = {"[0049] I\n0,0;0,9\n\n[0049] I\n0,0;1,1\n", // twice
                         "[0049] I\nC0041\n",                        // a reference to nothing
                         "[0049] I\n0,0;0\n",                         // not x,y
                         "[0049] I\n0,0,B2;1,1\n",                    // not Ab
                         "0,0;1,1\n",                                 // strokes outside a glyph
                         "[ZZ] I\n",                                  // not hex
                         "# only a header\n"};                        // no glyph
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
    {
        rbttext_face refused = lff_face(bad[i], &result);
        CHECK(result == RBT_RESULT_TEXT_NOT_A_FONT && refused == NULL);
    }
    RBTTEXT_LFF_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_LFF_FACE_DESC;
    d.data = text;
    d.data_size = strlen(text);
    d.units_per_em = 9.0f;
    d.metrics = cad_metrics();
    loose_lff_caps(&d);
    rbttext_face refused = NULL;
    CHECK(rbttext_face_create_lff(&d, &refused, NULL) == RBT_RESULT_INVALID_ARGUMENT); // no tolerance
    d.arc_tolerance = 0.01f;
    d.units_per_em = 0.0f;
    CHECK(rbttext_face_create_lff(&d, &refused, NULL) == RBT_RESULT_INVALID_ARGUMENT);
}

// An SHX file built here, on the heap, growing as it is written.
typedef struct ShxFile
{
    uint8_t *bytes;
    uint32_t size;
    uint32_t capacity;
    bool failed; // an allocation failed: the file is short, and the test fails
} ShxFile;

#define SHX_EMPTY {NULL, 0, 0, false}

static void shx_put(ShxFile *f, const void *data, uint32_t size)
{
    if (f->failed)
        return;
    if (size > f->capacity - f->size)
    {
        uint32_t capacity = f->capacity ? f->capacity : 1024;
        while (capacity - f->size < size)
            capacity *= 2;
        uint8_t *bytes = (uint8_t *)realloc(f->bytes, capacity);
        if (!bytes)
        {
            f->failed = true;
            CHECK(!"the SHX file's bytes were allocated");
            return;
        }
        f->bytes = bytes;
        f->capacity = capacity;
    }
    memcpy(f->bytes + f->size, data, size);
    f->size += size;
}

static void shx_free(ShxFile *f)
{
    free(f->bytes);
    memset(f, 0, sizeof(*f));
}

// [to] made a copy of [from], its own bytes.
static void shx_copy(ShxFile *to, const ShxFile *from)
{
    to->size = 0;
    shx_put(to, from->bytes, from->size);
}

static void shx_u16(ShxFile *f, uint32_t v)
{
    uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    shx_put(f, b, 2);
}

// A shapes 1.0 file of [count] shapes: numbers, names and commands.
static void shx_shapes(ShxFile *f, uint32_t count, const uint32_t *numbers, const char *const *names,
                       const uint8_t *const *specs, const uint32_t *spec_sizes)
{
    f->size = 0;
    shx_put(f, "AutoCAD-86 shapes 1.0\r\n\x1a", 24);
    shx_u16(f, 0);
    shx_u16(f, 255);
    shx_u16(f, count);
    for (uint32_t i = 0; i < count; i++)
    {
        shx_u16(f, numbers[i]);
        shx_u16(f, (uint32_t)strlen(names[i]) + 1 + spec_sizes[i]);
    }
    for (uint32_t i = 0; i < count; i++)
    {
        shx_put(f, names[i], (uint32_t)strlen(names[i]) + 1);
        shx_put(f, specs[i], spec_sizes[i]);
    }
}

// A unifont 1.0 file of [count] shapes after its information ("above" 10,
// "below" 2): each shape's number, then its definition (a name ending in
// NUL, then its commands).
static void shx_unifont(ShxFile *f, uint32_t count, const uint32_t *numbers, const uint8_t *const *defs,
                        const uint32_t *def_sizes)
{
    f->size = 0;
    shx_put(f, "AutoCAD-86 unifont 1.0\r\n\x1a", 25);
    const uint32_t all = count + 1; // the information is a shape too
    const uint8_t all_bytes[4] = {(uint8_t)all, (uint8_t)(all >> 8), (uint8_t)(all >> 16), (uint8_t)(all >> 24)};
    shx_put(f, all_bytes, 4);
    static const uint8_t uinfo[] = {'u', 0, 10, 2, 0, 0, 0, 0};
    shx_u16(f, sizeof(uinfo));
    shx_put(f, uinfo, sizeof(uinfo));
    for (uint32_t i = 0; i < count; i++)
    {
        shx_u16(f, numbers[i]);
        shx_u16(f, def_sizes[i]);
        shx_put(f, defs[i], def_sizes[i]);
    }
}

// An SHX face desc's caps.
typedef struct ShxCaps
{
    uint64_t max_data_size;
    uint32_t max_glyphs;
    uint32_t max_points;
    uint32_t max_steps;
} ShxCaps;

// Every cap at its type's largest value, which caps nothing.
static const ShxCaps shx_loose = {UINT64_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};

static RBTTEXT_SHX_FACE_DESC shx_desc(const ShxFile *f, const uint32_t *high, uint32_t high_count, const ShxCaps *caps)
{
    RBTTEXT_SHX_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_SHX_FACE_DESC;
    d.data = f->bytes;
    d.data_size = f->size;
    d.high_codepoints = high;
    d.high_codepoint_count = high_count;
    d.arc_tolerance = 0.001f;
    d.line_gap = 0.2f;
    d.max_data_size = caps->max_data_size;
    d.max_glyphs = caps->max_glyphs;
    d.max_points = caps->max_points;
    d.max_steps = caps->max_steps;
    return d;
}

// A face read from [f] under [caps] (NULL: loose), kept until the test
// ends; [error] (may be NULL) says why when it isn't.
static rbttext_face shx_face(const ShxFile *f, const uint32_t *high, uint32_t high_count, const ShxCaps *caps,
                             RBTTEXT_ERROR *error, RBT_RESULT *out_result)
{
    RBTTEXT_SHX_FACE_DESC d = shx_desc(f, high, high_count, caps ? caps : &shx_loose);
    rbttext_face face = NULL;
    *out_result = rbttext_face_create_shx(&d, &face, error);
    if (face)
        track_face(face);
    return face;
}

// As expect_face(), for an SHX desc; on success the face's glyph count and,
// in [out_points] (may be NULL), its points, every glyph's summed. The
// face is destroyed at once.
static uint32_t expect_shx(const RBTTEXT_SHX_FACE_DESC *desc, RBT_RESULT expected, const char *needle,
                           uint64_t *out_points, int line)
{
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_shx(desc, &face, &error);
    uint32_t glyphs = 0;
    uint64_t points = 0;
    if (result == RBT_RESULT_OK)
    {
        RBTTEXT_FACE_METRICS m;
        memset(&m, 0, sizeof(m));
        m.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
        if (rbttext_face_get_metrics(face, &m) == RBT_RESULT_OK)
            glyphs = m.glyph_count;
        for (uint32_t g = 0; g < glyphs; g++)
        {
            const RbtVec2 *p = NULL;
            const RBTTEXT_STROKE_POLYLINE *l = NULL;
            uint32_t pc = 0, lc = 0;
            if (rbttext_face_get_glyph_strokes(face, g, &p, &pc, &l, &lc) == RBT_RESULT_OK)
                points += pc;
        }
        rbttext_face_destroy(face);
    }
    bool ok = result == expected;
    if (expected != RBT_RESULT_OK)
        ok = ok && face == NULL && (!needle || strstr(error.message, needle) != NULL);
    if (!ok)
    {
        printf("FAIL %s (%s:%d): expected %d, got %d \"%s\"\n", current_test, __FILE__, line, (int)expected, (int)result,
               result == RBT_RESULT_OK ? "" : error.message);
        failures++;
    }
    if (out_points)
        *out_points = points;
    return glyphs;
}

#define EXPECT_SHX(desc, expected, needle, out_points) expect_shx((desc), (expected), (needle), (out_points), __LINE__)

// test_shx_face()'s font: shape 0 ("above" 10, "below" 2), then an I, an O,
// an S, a C and shape 128 (the corpus's shx.bin, past its selector).
static const uint8_t shx_info[] = {10, 2, 0, 0};
static const uint8_t shx_shape_i[] = {0xA4, 2, 0x50, 0};                                // up 10, pen up, east 5
static const uint8_t shx_shape_o[] = {2, 8, 10, 5, 1, 10, 5, 0x00, 2, 8, 2, 0xFB, 0}; // a circle round (5, 5), to (12, 0)
static const uint8_t shx_shape_s[] = {5, 7, 0x49, 6, 1, 4, 2, 0x20, 12, 0, 4, 127, 14, 0x40, 9, 1, 0, 0, 1, 0, 0, 0};
static const uint8_t shx_shape_c[] = {2, 8, 10, 0, 1, 11, 0, 128, 0, 10, 0x02, 0}; // radius 10 from 0 to 67.5 degrees
static const uint8_t shx_shape_e[] = {0x34, 0};                                    // shape 128: up 3

static void shx_sample(ShxFile *f)
{
    const uint32_t numbers[] = {0, 0x49, 0x4F, 0x53, 0x43, 128};
    const char *names[] = {"test", "I", "O", "S", "C", "E"};
    const uint8_t *specs[] = {shx_info, shx_shape_i, shx_shape_o, shx_shape_s, shx_shape_c, shx_shape_e};
    const uint32_t sizes[] = {sizeof(shx_info),    sizeof(shx_shape_i), sizeof(shx_shape_o),
                              sizeof(shx_shape_s), sizeof(shx_shape_c), sizeof(shx_shape_e)};
    shx_shapes(f, 6, numbers, names, specs, sizes);
}

// test_shx_face()'s unifont: U+0041, and U+0410 drawing it by its two-byte
// number.
static const uint8_t shx_uni_a[] = {'A', 0, 0x14, 0};               // U+0041: up 1
static const uint8_t shx_uni_cyr[] = {0, 7, 0x00, 0x41, 0x10, 0};   // U+0410: the A, then east 1

static void shx_sample_unifont(ShxFile *f)
{
    const uint32_t numbers[] = {0x41, 0x410};
    const uint8_t *defs[] = {shx_uni_a, shx_uni_cyr};
    const uint32_t sizes[] = {sizeof(shx_uni_a), sizeof(shx_uni_cyr)};
    shx_unifont(f, 2, numbers, defs, sizes);
}

static bool near2(RbtVec2 p, float x, float y)
{
    return fabsf(p.x - x) < 1e-4f && fabsf(p.y - y) < 1e-4f;
}

// SHX: vectors, pen up and down, an octant circle, a subshape, push and
// pop, scale, a bulge arc, the vertical skip, a displacement list, a
// fractional arc, a high shape through the caller's code page, a unifont;
// then refusals. "above" is 10, so a unit is a tenth of an em.
static void test_shx_face(void)
{
    ShxFile f = SHX_EMPTY;
    shx_sample(&f);
    const uint32_t high[] = {0xE9};
    RBT_RESULT result;
    rbttext_face face = shx_face(&f, high, 1, NULL, NULL, &result);
    CHECK(result == RBT_RESULT_OK);
    if (!face)
    {
        shx_free(&f);
        return;
    }
    RBTTEXT_FACE_METRICS m;
    memset(&m, 0, sizeof(m));
    m.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    CHECK(rbttext_face_get_metrics(face, &m) == RBT_RESULT_OK && m.ascender == 1.0f && fabsf(m.descender + 0.2f) < 1e-6f);
    const RbtVec2 *p = NULL;
    const RBTTEXT_STROKE_POLYLINE *lines = NULL;
    uint32_t n = 0, ln = 0;
    CHECK(strokes_of(face, 0x49, &p, &n, &lines, &ln) && n == 2 && ln == 1 && near2(p[0], 0, 0) && near2(p[1], 0, -1));
    // O: a closed circle of radius 0.5 em round (0.5, 0.5) up.
    CHECK(strokes_of(face, 0x4F, &p, &n, &lines, &ln) && ln == 1 && n > 16);
    for (uint32_t i = 0; i < n; i++)
    {
        const float x = p[i].x - 0.5f, y = -p[i].y - 0.5f;
        CHECK(fabsf(sqrtf(x * x + y * y) - 0.5f) < 1e-4f);
    }
    CHECK(n > 1 && near2(p[0], 1.0f, -0.5f) && near2(p[n - 1], 1.0f, -0.5f));
    // S: the I's stroke (the subshape), then from (0, 0) after the pop: two
    // units scaled by 2 east, a half circle to (4, 8) bulging east, the
    // skipped north vector, then (6, 8) and (6, 10).
    CHECK(strokes_of(face, 0x53, &p, &n, &lines, &ln) && ln == 2);
    if (ln == 2 && n > 6)
    {
        CHECK(near2(p[0], 0, 0) && near2(p[1], 0, -1));
        CHECK(near2(p[2], 0, 0) && near2(p[3], 0.4f, 0));
        CHECK(near2(p[n - 3], 0.4f, -0.8f) && near2(p[n - 2], 0.6f, -0.8f) && near2(p[n - 1], 0.6f, -1.0f));
        float east = 0.0f;
        for (uint32_t i = 3; i < n - 2; i++)
            east = fmaxf(east, p[i].x);
        CHECK(fabsf(east - 0.8f) < 1e-3f); // the half circle reaches x 8
    }
    // C: from (10, 0) round the origin to 67.5 degrees.
    CHECK(strokes_of(face, 0x43, &p, &n, &lines, &ln) && ln == 1 && n > 2);
    if (n > 2)
    {
        CHECK(near2(p[0], 1.0f, 0.0f));
        CHECK(near2(p[n - 1], 0.38268343f, -0.92387953f));
    }
    // Shape 128, through the caller's code page.
    CHECK(strokes_of(face, 0xE9, &p, &n, &lines, &ln) && n == 2);
    // Advances: where the pen ends.
    uint32_t glyph = 0;
    CHECK(rbttext_face_find_glyph(face, 0x4F, &glyph) == RBT_RESULT_OK);

    // A unifont: a shape drawing another by its two-byte number.
    {
        ShxFile u = SHX_EMPTY;
        shx_sample_unifont(&u);
        rbttext_face uface = shx_face(&u, NULL, 0, NULL, NULL, &result);
        CHECK(result == RBT_RESULT_OK);
        CHECK(uface && strokes_of(uface, 0x410, &p, &n, &lines, &ln) && n == 3 && near2(p[2], 0.1f, -0.1f));
        shx_free(&u);
    }

    // Refusals.
    ShxFile bad = SHX_EMPTY;
    shx_copy(&bad, &f);
    memcpy(bad.bytes, "AutoCAD-86 bigfont 1.0\r\n\x1a", 25);
    rbttext_face refused = shx_face(&bad, NULL, 0, NULL, NULL, &result);
    CHECK(result == RBT_RESULT_UNSUPPORTED && refused == NULL);
    shx_copy(&bad, &f);
    bad.bytes[0] = 'X';
    refused = shx_face(&bad, NULL, 0, NULL, NULL, &result);
    CHECK(result == RBT_RESULT_TEXT_NOT_A_FONT);
    static const uint8_t unknown[] = {15, 0};
    static const uint8_t loop[] = {7, 0x52, 0};
    static const uint8_t pushes[] = {5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 0};
    static const uint8_t unended[] = {0x14};
    const uint8_t *refusing[] = {unknown, loop, pushes, unended};
    const uint32_t refusing_sizes[] = {sizeof(unknown), sizeof(loop), sizeof(pushes), sizeof(unended)};
    for (int i = 0; i < 4; i++)
    {
        const uint32_t nums[] = {0, 0x52};
        const char *nm[] = {"t", "R"};
        const uint8_t *sp[] = {shx_info, refusing[i]};
        const uint32_t sz[] = {sizeof(shx_info), refusing_sizes[i]};
        shx_shapes(&bad, 2, nums, nm, sp, sz);
        refused = shx_face(&bad, NULL, 0, NULL, NULL, &result);
        CHECK(result == RBT_RESULT_TEXT_NOT_A_FONT && refused == NULL);
    }
    RBTTEXT_SHX_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_SHX_FACE_DESC;
    d.data = f.bytes;
    d.data_size = f.size;
    d.line_gap = 0.0f;
    d.max_data_size = UINT64_MAX;
    d.max_glyphs = UINT32_MAX;
    d.max_points = UINT32_MAX;
    d.max_steps = UINT32_MAX;
    CHECK(rbttext_face_create_shx(&d, &refused, NULL) == RBT_RESULT_INVALID_ARGUMENT); // no tolerance
    shx_free(&bad);
    shx_free(&f);
}

static uint8_t *read_data(const char *name, size_t *out_size)
{
    if (!data_dir)
        return NULL;
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", data_dir, name);
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    uint8_t *data = (uint8_t *)malloc((size_t)size);
    if (data && fread(data, 1, (size_t)size, file) != (size_t)size)
    {
        free(data);
        data = NULL;
    }
    fclose(file);
    *out_size = (size_t)size;
    return data;
}

// Variable fonts: Roboto's a, b and c. Its axes are read; at its heaviest
// weight 'a' advances by another width and draws other pixels than at the
// default; an
// unknown axis, a value out of range, an axis twice and NaN are refused.
static void test_variable_face(void)
{
    size_t size = 0;
    uint8_t *font = read_data("rbttext_variable_abc.ttf", &size);
    CHECK(font != NULL);
    if (!font)
        return;
    RBTTEXT_FACE_DESC fd;
    memset(&fd, 0, sizeof(fd));
    fd.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    fd.data = font;
    fd.data_size = size;
    fd.copy_data = true;
    loose_caps(&fd);
    rbttext_face plain = NULL, bold = NULL, refused = NULL;
    CHECK(rbttext_face_create(&fd, &plain, NULL) == RBT_RESULT_OK);
    const uint32_t wght = 0x77676874u;
    uint32_t axes = rbttext_face_get_axis_count(plain);
    CHECK(axes >= 1);
    RBTTEXT_AXIS weight;
    memset(&weight, 0, sizeof(weight));
    bool found = false;
    for (uint32_t i = 0; i < axes; i++)
    {
        RBTTEXT_AXIS axis;
        CHECK(rbttext_face_get_axis(plain, i, &axis) == RBT_RESULT_OK);
        if (axis.tag == wght)
        {
            weight = axis;
            found = true;
        }
    }
    CHECK(found && weight.min_value < weight.default_value && weight.default_value < weight.max_value);
    RBTTEXT_AXIS none;
    CHECK(rbttext_face_get_axis(plain, axes, &none) == RBT_RESULT_NOT_FOUND);
    CHECK(rbttext_face_get_axis_count(NULL) == 0);

    RBTTEXT_VARIATION v[2] = {{wght, weight.max_value}, {wght, weight.min_value}};
    fd.variations = v;
    fd.variation_count = 1;
    CHECK(rbttext_face_create(&fd, &bold, NULL) == RBT_RESULT_OK);
    if (plain && bold)
    {
        track_face(plain);
        track_face(bold);
        // Advances, laid out at one em.
        float advances[2] = {0, 0};
        rbttext_face faces[2] = {plain, bold};
        for (int i = 0; i < 2; i++)
        {
            rbttext_chain chain = open_chain(&faces[i], 1);
            RBTTEXT_LAYOUT_DESC ld = layout_desc(chain, "a");
            rbttext_layout layout = chain ? lay_out(&ld) : NULL;
            LaidOut out;
            if (layout && read_layout(layout, &out) && out.glyph_count == 1)
                advances[i] = out.glyphs[0].advance;
        }
        // Roboto's bold 'a' is a little narrower than its default (0.531 em
        // against 0.544): it moves, which way is the font's.
        CHECK(advances[0] > 0.0f && advances[1] > 0.0f && advances[1] != advances[0]);
        // Pixels.
        uint32_t glyph = 0;
        CHECK(rbttext_face_find_glyph(plain, 0x61, &glyph) == RBT_RESULT_OK);
        uint8_t *images[2] = {NULL, NULL};
        uint32_t sizes[2] = {0, 0};
        for (int i = 0; i < 2; i++)
        {
            RBTTEXT_GLYPH_GENERATE_DESC gd;
            memset(&gd, 0, sizeof(gd));
            gd.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
            gd.face = faces[i];
            gd.glyph = glyph;
            gd.pixels_per_em = 32.0f;
            gd.distance_range = 4.0f;
            gd.max_edges = UINT32_MAX;
            RBTTEXT_GLYPH_IMAGE image;
            memset(&image, 0, sizeof(image));
            image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
            if (rbttext_generate_glyph(&gd, NULL, 0, &image, NULL) == RBT_RESULT_OK)
            {
                sizes[i] = image.width * image.height * 4;
                images[i] = (uint8_t *)malloc(sizes[i]);
                CHECK(rbttext_generate_glyph(&gd, images[i], sizes[i], &image, NULL) == RBT_RESULT_OK);
            }
        }
        CHECK(images[0] && images[1] && (sizes[0] != sizes[1] || memcmp(images[0], images[1], sizes[0]) != 0));
        free(images[0]);
        free(images[1]);
    }
    else
    {
        rbttext_face_destroy(plain);
        rbttext_face_destroy(bold);
    }
    fd.variation_count = 2; // one axis twice
    CHECK(rbttext_face_create(&fd, &refused, NULL) == RBT_RESULT_INVALID_ARGUMENT && refused == NULL);
    RBTTEXT_VARIATION out_of_range = {wght, weight.max_value + 1.0f};
    RBTTEXT_VARIATION unknown = {0x7A7A7A7Au, 1.0f};
    RBTTEXT_VARIATION nan = {wght, NAN};
    const RBTTEXT_VARIATION *bad[3] = {&out_of_range, &unknown, &nan};
    for (int i = 0; i < 3; i++)
    {
        fd.variations = bad[i];
        fd.variation_count = 1;
        CHECK(rbttext_face_create(&fd, &refused, NULL) == RBT_RESULT_INVALID_ARGUMENT && refused == NULL);
    }
    fd.variations = NULL;
    CHECK(rbttext_face_create(&fd, &refused, NULL) == RBT_RESULT_INVALID_ARGUMENT);
    free(font);
}


// ---- Caps on a face (card A99) ---------------------------------------------------------

static uint32_t get16(const Bytes *b, uint32_t at)
{
    return ((uint32_t)b->data[at] << 8) | b->data[at + 1];
}

static uint32_t get32(const Bytes *b, uint32_t at)
{
    return (get16(b, at) << 16) | get16(b, at + 2);
}

// The table record of [tag] in the directory at [directory], or 0.
static uint32_t find_record(const Bytes *b, uint32_t directory, const char *tag)
{
    const uint32_t count = get16(b, directory + 4);
    for (uint32_t i = 0; i < count; i++)
    {
        const uint32_t record = directory + 12 + i * 16;
        if (memcmp(b->data + record, tag, 4) == 0)
            return record;
    }
    return 0;
}

static bool load_variable(Bytes *out)
{
    size_t size = 0;
    uint8_t *font = read_data("rbttext_variable_abc.ttf", &size);
    CHECK(font != NULL);
    if (!font)
        return false;
    CHECK(size <= sizeof(out->data));
    memset(out, 0, sizeof(*out));
    if (size <= sizeof(out->data))
    {
        memcpy(out->data, font, size);
        out->size = (uint32_t)size;
    }
    free(font);
    return out->size != 0;
}

static RBTTEXT_FACE_DESC caps_desc(const Bytes *b)
{
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = b->data;
    desc.data_size = b->size;
    loose_caps(&desc);
    return desc;
}

// Creates a face from [desc] and checks it returns [expected]; a refusal
// leaves out_face NULL and a message holding [needle] (when not NULL).
static void expect_face(const RBTTEXT_FACE_DESC *desc, RBT_RESULT expected, const char *needle, int line)
{
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create(desc, &face, &error);
    if (result == RBT_RESULT_OK)
        track_face(face);
    bool ok = result == expected;
    if (expected != RBT_RESULT_OK)
        ok = ok && face == NULL && (!needle || strstr(error.message, needle) != NULL);
    if (!ok)
    {
        printf("FAIL %s (%s:%d): expected %d, got %d \"%s\"\n", current_test, __FILE__, line, (int)expected, (int)result,
               result == RBT_RESULT_OK ? "" : error.message);
        failures++;
    }
}

#define EXPECT_FACE(desc, expected, needle) expect_face((desc), (expected), (needle), __LINE__)

static RBTTEXT_LFF_FACE_DESC caps_lff_desc(const char *text)
{
    RBTTEXT_LFF_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_LFF_FACE_DESC;
    d.data = text;
    d.data_size = strlen(text);
    d.units_per_em = 9.0f;
    d.arc_tolerance = 0.01f;
    d.metrics = cad_metrics();
    loose_lff_caps(&d);
    return d;
}

// As expect_face(), for an LFF desc; on success the face's glyph count.
static uint32_t expect_lff(const RBTTEXT_LFF_FACE_DESC *desc, RBT_RESULT expected, const char *needle, int line)
{
    rbttext_face face = (rbttext_face)SENTINEL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create_lff(desc, &face, &error);
    uint32_t glyphs = 0;
    if (result == RBT_RESULT_OK)
    {
        track_face(face);
        RBTTEXT_FACE_METRICS m;
        memset(&m, 0, sizeof(m));
        m.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
        if (rbttext_face_get_metrics(face, &m) == RBT_RESULT_OK)
            glyphs = m.glyph_count;
    }
    bool ok = result == expected;
    if (expected != RBT_RESULT_OK)
        ok = ok && face == NULL && (!needle || strstr(error.message, needle) != NULL);
    if (!ok)
    {
        printf("FAIL %s (%s:%d): expected %d, got %d \"%s\"\n", current_test, __FILE__, line, (int)expected, (int)result,
               result == RBT_RESULT_OK ? "" : error.message);
        failures++;
    }
    return glyphs;
}

#define EXPECT_LFF(desc, expected, needle) expect_lff((desc), (expected), (needle), __LINE__)

static const char caps_lff_text[] = "[0041] A\n0,0;1,1\n\n[0042] B\nC0041\n";

// Each required cap at 0 is refused, naming the field.
static void test_caps_zero(void)
{
    static const char *const names[4] = {"max_data_size", "max_faces", "max_tables", "max_glyphs"};
    for (int i = 0; i < 4; i++)
    {
        RBTTEXT_FACE_DESC d = caps_desc(&font_a);
        if (i == 0)
            d.max_data_size = 0;
        if (i == 1)
            d.max_faces = 0;
        if (i == 2)
            d.max_tables = 0;
        if (i == 3)
            d.max_glyphs = 0;
        EXPECT_FACE(&d, RBT_RESULT_INVALID_ARGUMENT, names[i]);
    }
    static const char *const lff_names[3] = {"max_data_size", "max_glyphs", "max_points"};
    for (int i = 0; i < 3; i++)
    {
        RBTTEXT_LFF_FACE_DESC d = caps_lff_desc(caps_lff_text);
        if (i == 0)
            d.max_data_size = 0;
        if (i == 1)
            d.max_glyphs = 0;
        if (i == 2)
            d.max_points = 0;
        EXPECT_LFF(&d, RBT_RESULT_INVALID_ARGUMENT, lff_names[i]);
    }
}

// Every cap at its type's largest value reads every font as without caps;
// max_faces 1 reads a file holding one font.
static void test_caps_none(void)
{
    RBTTEXT_FACE_DESC d = caps_desc(&font_a);
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d.max_faces = 1;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d = caps_desc(&font_b);
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d = caps_desc(&font_ab_collection);
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d.collection_index = 1;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    Bytes variable;
    if (load_variable(&variable))
    {
        d = caps_desc(&variable);
        EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    }
    RBTTEXT_LFF_FACE_DESC l = caps_lff_desc(caps_lff_text);
    CHECK(EXPECT_LFF(&l, RBT_RESULT_OK, NULL) == 4);
}

// max_data_size: one under the bytes' size is refused before anything is
// read; exactly their size reads.
static void test_caps_bytes(void)
{
    uint8_t junk[256];
    for (int i = 0; i < 256; i++)
        junk[i] = (uint8_t)(i * 37 + 11);
    RBTTEXT_FACE_DESC d = caps_desc(&font_a);
    d.data = junk;
    d.data_size = sizeof(junk);
    d.max_data_size = sizeof(junk) - 1;
    EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_data_size");
    d = caps_desc(&font_a);
    d.max_data_size = font_a.size;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);

    static const char not_lff[] = "this is not an LFF font\n";
    RBTTEXT_LFF_FACE_DESC l = caps_lff_desc(not_lff);
    l.max_data_size = sizeof(not_lff) - 2;
    EXPECT_LFF(&l, RBT_RESULT_LIMIT, "max_data_size");
    l = caps_lff_desc(caps_lff_text);
    l.max_data_size = sizeof(caps_lff_text) - 1;
    EXPECT_LFF(&l, RBT_RESULT_OK, NULL);
}

// max_faces against a collection of two, checked before collection_index;
// collection_index's own range.
static void test_caps_faces(void)
{
    RBTTEXT_FACE_DESC d = caps_desc(&font_ab_collection);
    d.max_faces = 1;
    EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_faces");
    d.collection_index = 5;
    EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_faces");
    d.collection_index = 1;
    d.max_faces = 2;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d.collection_index = 65535;
    EXPECT_FACE(&d, RBT_RESULT_NOT_FOUND, NULL);
    d.collection_index = 65536;
    EXPECT_FACE(&d, RBT_RESULT_INVALID_ARGUMENT, "collection_index");
}

// max_tables, max_glyphs and max_axes: at the font's count it reads, one
// under is refused; a count is bounded by the bytes before its cap.
static void test_caps_counts(void)
{
    RBTTEXT_FACE_DESC d = caps_desc(&font_a); // 12 tables, 9 glyphs, no axes
    d.max_tables = 12;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d.max_tables = 11;
    EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_tables");
    d = caps_desc(&font_a);
    d.max_glyphs = 9;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d.max_glyphs = 8;
    EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_glyphs");
    d = caps_desc(&font_a);
    d.max_axes = 0;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d = caps_desc(&font_ab_collection);
    d.collection_index = 1; // font B: 10 tables, 6 glyphs
    d.max_tables = 10;
    d.max_glyphs = 6;
    EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
    d.max_glyphs = 5;
    EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_glyphs");

    Bytes variable; // 22 tables, 4 glyphs, 2 axes
    if (load_variable(&variable))
    {
        d = caps_desc(&variable);
        d.max_tables = 22;
        d.max_glyphs = 4;
        d.max_axes = 2;
        EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
        d.max_tables = 21;
        EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_tables");
        d.max_tables = 22;
        d.max_glyphs = 3;
        EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_glyphs");
        d.max_glyphs = 4;
        d.max_axes = 1;
        EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_axes");
        d.max_axes = 0;
        EXPECT_FACE(&d, RBT_RESULT_LIMIT, "max_axes");

        // Two axes of one tag: no range a variation of it could keep to, so
        // no font; its second axis given the first's tag in the bytes.
        d.max_axes = 2;
        bool found = false;
        for (size_t i = 0; i < 22 && !found; i++)
        {
            const uint8_t *record = variable.data + 12 + i * 16;
            if (memcmp(record, "fvar", 4) != 0)
                continue;
            found = true;
            uint8_t *fvar = variable.data + (((size_t)record[8] << 24) | ((size_t)record[9] << 16) |
                                             ((size_t)record[10] << 8) | (size_t)record[11]);
            uint8_t *axis = fvar + (((size_t)fvar[4] << 8) | (size_t)fvar[5]);
            uint8_t second[4];
            memcpy(second, axis + 20, 4);
            memcpy(axis + 20, axis, 4);
            EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "fvar");
            memcpy(axis + 20, second, 4);
            EXPECT_FACE(&d, RBT_RESULT_OK, NULL);
        }
        CHECK(found);
    }

    // A claim not laid out in the bytes is no font, whatever the cap.
    Bytes small;
    memset(&small, 0, sizeof(small));
    put_tag(&small, "ttcf");
    put32(&small, 0x00010000);
    put32(&small, 70000);
    d = caps_desc(&small);
    d.max_faces = 1;
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    small.size = 0;
    put32(&small, 0x00010000);
    put16(&small, 70);
    put16(&small, 0);
    put16(&small, 0);
    put16(&small, 0);
    d = caps_desc(&small);
    d.max_tables = 1;
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
}

// A one-table extra for build_font_with().
static Table extra_table(const char *tag, uint32_t glyph_count)
{
    Table t;
    memset(&t, 0, sizeof(t));
    t.tag = tag;
    if (glyph_count)
    {
        TestFont f = font_a_spec;
        f.glyph_count = (uint16_t)glyph_count;
        build_maxp(&t.bytes, &f);
    }
    else
    {
        put32(&t.bytes, 0);
    }
    return t;
}

static Table directory_extras[4];

// The bytes the pre-read reads, each refused where it is wrong.
static void test_caps_directory(void)
{
    static Bytes b;
    RBTTEXT_FACE_DESC d;
    uint32_t record;

    // maxp running past the end, plainly and wrapping 32 bits.
    b = font_a;
    record = find_record(&b, 0, "maxp");
    CHECK(record != 0);
    set32(&b, record + 12, b.size - get32(&b, record + 8) + 1);
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "'maxp'");
    set32(&b, record + 12, 0xFFFFFFFFu - get32(&b, record + 8) + 0x11u);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "'maxp'");
    // A maxp of 5 bytes: the font has no glyphs (guard).
    b = font_a;
    set32(&b, record + 12, 5);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    // numGlyphs 0 (guard).
    b = font_a;
    set16(&b, get32(&b, record + 8) + 4, 0);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);

    Bytes variable;
    if (load_variable(&variable))
    {
        b = variable;
        record = find_record(&b, 0, "fvar");
        CHECK(record != 0);
        d = caps_desc(&b);
        set32(&b, record + 12, b.size - get32(&b, record + 8) + 1);
        EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "'fvar'");
        set32(&b, record + 12, 0xFFFFFFFFu - get32(&b, record + 8) + 0x11u);
        EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "'fvar'");
        set32(&b, record + 12, 15);
        EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "under 16");
    }

    // Two 'maxp' (the second of one glyph) in a font of 16 tables, which
    // HarfBuzz searches by halves; then a tag that isn't text, twice.
    directory_extras[0] = extra_table("maxp", 1);
    directory_extras[1] = extra_table("zzz1", 0);
    directory_extras[2] = extra_table("zzz2", 0);
    directory_extras[3] = extra_table("zzz3", 0);
    memset(&b, 0, sizeof(b));
    build_font_with(&b, &font_a_spec, directory_extras, 4);
    CHECK(!b.overflowed && get16(&b, 4) == 16);
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "lists 'maxp' twice");
    directory_extras[0] = extra_table("\x00\xFF\x41\x41", 0);
    directory_extras[1] = extra_table("\x00\xFF\x41\x41", 0);
    memset(&b, 0, sizeof(b));
    build_font_with(&b, &font_a_spec, directory_extras, 2);
    CHECK(!b.overflowed);
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, "0x00FF4141");

    // Kinds HarfBuzz reads that Rabbittus Text doesn't.
    b = font_ab_collection;
    memcpy(b.data + get32(&b, 12), "typ1", 4);
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_UNSUPPORTED, "typ1");
    b = font_a;
    memcpy(b.data, "typ1", 4);
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_UNSUPPORTED, "typ1");
    memset(&b, 0, sizeof(b));
    put32(&b, 0x00000100);
    for (int i = 0; i < 12; i++)
        put8(&b, 0);
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_UNSUPPORTED, "dfont");

    // Guards: each no font today too.
    b = font_a;
    b.size = 100; // the directory runs past the end
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    b = font_ab_collection;
    b.size = 16; // the offset table runs past the end
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    b = font_ab_collection;
    set32(&b, 12, b.size + 100); // a face past the end
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    set32(&b, 12, 0); // a face at offset 0
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    b = font_ab_collection;
    set16(&b, 4, 3); // major version 3
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    b = font_ab_collection;
    set32(&b, 8, 0x40000001u); // 4 x numFonts wraps 32 bits
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    set32(&b, 8, 0); // no fonts
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    b = font_ab_collection;
    memcpy(b.data + get32(&b, 12), "ttcf", 4); // a member that is a collection
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
    b = font_a;
    set16(&b, 4, 0); // no tables
    d = caps_desc(&b);
    EXPECT_FACE(&d, RBT_RESULT_TEXT_NOT_A_FONT, NULL);
}

// LFF text of [count] glyphs from U+0041: the first a line of two points,
// each after it referring twice to the one before, so glyph i holds
// 2^(i+1) points and the file 2^(count+1) - 2.
static char *lff_bomb(uint32_t count)
{
    char *text = (char *)track_memory(32 + (size_t)count * 32);
    if (!text)
        return NULL;
    size_t at = (size_t)sprintf(text, "[0041] A\n0,0;1,1\n");
    for (uint32_t i = 1; i < count; i++)
        at += (size_t)sprintf(text + at, "\n[%04X] x\nC%04X\nC%04X\n", 0x41 + i, 0x41 + i - 1, 0x41 + i - 1);
    return text;
}

// max_points at each place a point is stored, and against references that
// double; max_glyphs at the "[hhhh]" line.
static void test_lff_caps(void)
{
    // Glyph 11's first reference (line 45) would take 4,094 points to 6,142.
    char *bomb = lff_bomb(20);
    if (!bomb)
        return;
    RBTTEXT_LFF_FACE_DESC d = caps_lff_desc(bomb);
    d.max_points = 4096;
    EXPECT_LFF(&d, RBT_RESULT_LIMIT, "line 45: the font holds more than its max_points of 4096 points");
    d.max_points = UINT32_MAX;
    EXPECT_LFF(&d, RBT_RESULT_OK, NULL);

    // A vertex, an arc's halving, a one-point line's second point, a
    // reference: at the cap it reads, one under it is refused.
    static const char vertices[] = "[0041] A\n0,0;1,0;2,0\n";
    static const char arc[] = "[0041] A\n0,0;9,0,A1\n";
    static const char dot[] = "[0041] A\n0,0\n";
    static const char reference[] = "[0041] A\n0,0;1,0\n\n[0042] B\nC0041\n";
    const char *const texts[4] = {vertices, arc, dot, reference};
    for (int i = 0; i < 4; i++)
    {
        d = caps_lff_desc(texts[i]);
        rbttext_face face = NULL;
        CHECK(rbttext_face_create_lff(&d, &face, NULL) == RBT_RESULT_OK);
        if (!face)
            continue;
        track_face(face);
        uint32_t points = 0;
        for (uint32_t c = 0x41; c <= 0x42; c++)
        {
            const RbtVec2 *p;
            const RBTTEXT_STROKE_POLYLINE *l;
            uint32_t pc = 0, lc = 0;
            if (strokes_of(face, c, &p, &pc, &l, &lc))
                points += pc;
        }
        CHECK(points >= 2);
        d.max_points = points;
        EXPECT_LFF(&d, RBT_RESULT_OK, NULL);
        d.max_points = points - 1;
        EXPECT_LFF(&d, RBT_RESULT_LIMIT, "max_points");
    }

    // Past 2^22 points under a looser cap: the caller's cap, not a constant.
    bomb = lff_bomb(22);
    if (!bomb)
        return;
    d = caps_lff_desc(bomb);
    d.max_points = 5000000;
    EXPECT_LFF(&d, RBT_RESULT_LIMIT, "max_points of 5000000");

    // Glyphs: no space in the file, so the face adds it and .notdef.
    static const char three[] = "[0041] A\n0,0;1,0\n\n[0042] B\n0,0;1,0\n\n[0043] C\n0,0;1,0\n";
    d = caps_lff_desc(three);
    d.max_glyphs = 3;
    CHECK(EXPECT_LFF(&d, RBT_RESULT_OK, NULL) == 5);
    d.max_glyphs = 2;
    EXPECT_LFF(&d, RBT_RESULT_LIMIT, "line 7: glyph U+0043 is over its max_glyphs of 2");
    // Past the cap and a duplicate at once: the cap, as the line is read.
    static const char again[] = "[0041] A\n0,0;1,0\n\n[0042] B\n0,0;1,0\n\n[0041] A\n0,0;1,0\n";
    d = caps_lff_desc(again);
    d.max_glyphs = 2;
    EXPECT_LFF(&d, RBT_RESULT_LIMIT, "max_glyphs");
    d.max_glyphs = 3;
    EXPECT_LFF(&d, RBT_RESULT_TEXT_NOT_A_FONT, "twice");
}

// ---- Caps on an SHX face (card A105) ---------------------------------------------------

// A shapes 1.0 file of shape 0 (shx_info) and [count] shapes, each named
// "s" (at most 8).
static void shx_font(ShxFile *f, uint32_t count, const uint32_t *numbers, const uint8_t *const *specs,
                     const uint32_t *sizes)
{
    uint32_t all_numbers[9] = {0};
    const char *names[9] = {"t", "s", "s", "s", "s", "s", "s", "s", "s"};
    const uint8_t *all_specs[9] = {shx_info};
    uint32_t all_sizes[9] = {sizeof(shx_info)};
    for (uint32_t i = 0; i < count && i < 8; i++)
    {
        all_numbers[i + 1] = numbers[i];
        all_specs[i + 1] = specs[i];
        all_sizes[i + 1] = sizes[i];
    }
    shx_shapes(f, count + 1, all_numbers, names, all_specs, all_sizes);
}

// A unifont of four shapes, each drawing the one below 2,048 times, the
// lowest one vector east (pen down, or up first with [pen_up]): 2^33 points
// or steps asked for in about 18 KB. U+0043's 2^22 points pass a cap of
// 2^22 while subshape U+0041 runs.
static void shx_bomb(ShxFile *f, bool pen_up)
{
    static const uint8_t low_down[] = {'a', 0, 0x10, 0};
    static const uint8_t low_up[] = {'a', 0, 2, 0x10, 0};
    static uint8_t calls[3][2 + 2048 * 3 + 1];
    for (int s = 0; s < 3; s++)
    {
        uint8_t *def = calls[s];
        def[0] = (uint8_t)('b' + s);
        def[1] = 0;
        for (int i = 0; i < 2048; i++)
        {
            def[2 + i * 3] = 7;
            def[3 + i * 3] = 0;
            def[4 + i * 3] = (uint8_t)(0x41 + s);
        }
        def[2 + 2048 * 3] = 0;
    }
    const uint32_t numbers[4] = {0x41, 0x42, 0x43, 0x44};
    const uint8_t *defs[4] = {pen_up ? low_up : low_down, calls[0], calls[1], calls[2]};
    const uint32_t sizes[4] = {pen_up ? (uint32_t)sizeof(low_up) : (uint32_t)sizeof(low_down), sizeof(calls[0]),
                               sizeof(calls[1]), sizeof(calls[2])};
    shx_unifont(f, 4, numbers, defs, sizes);
}

// Each cap at 0 is refused, naming the field, before the bytes are read;
// two at 0, the first; a field before the caps, first; data_size past 4
// GiB under a cap and under none.
static void test_shx_caps_zero(void)
{
    static const uint8_t a[] = {0x14, 0};
    const uint32_t numbers[] = {0x41};
    const uint8_t *specs[] = {a};
    const uint32_t sizes[] = {sizeof(a)};
    ShxFile f = SHX_EMPTY;
    shx_font(&f, 1, numbers, specs, sizes);
    static const char *const names[4] = {"desc's max_data_size is 0", "desc's max_glyphs is 0",
                                         "desc's max_points is 0", "desc's max_steps is 0"};
    for (int i = 0; i < 4; i++)
    {
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        if (i == 0)
            d.max_data_size = 0;
        if (i == 1)
            d.max_glyphs = 0;
        if (i == 2)
            d.max_points = 0;
        if (i == 3)
            d.max_steps = 0;
        EXPECT_SHX(&d, RBT_RESULT_INVALID_ARGUMENT, names[i], NULL);
    }
    RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
    d.max_glyphs = 0;
    d.max_steps = 0;
    EXPECT_SHX(&d, RBT_RESULT_INVALID_ARGUMENT, "desc's max_glyphs is 0", NULL);
    d = shx_desc(&f, NULL, 0, &shx_loose);
    d.max_points = 0;
    d.arc_tolerance = 0.0f;
    EXPECT_SHX(&d, RBT_RESULT_INVALID_ARGUMENT, "arc_tolerance", NULL);
    // Past 4 GiB (only the size is wrong: nothing past the file's bytes is
    // read on either path).
    d = shx_desc(&f, NULL, 0, &shx_loose);
    d.data_size = 0x100000000ull;
    d.max_data_size = f.size;
    EXPECT_SHX(&d, RBT_RESULT_LIMIT, "max_data_size", NULL);
    d.max_data_size = UINT64_MAX;
    EXPECT_SHX(&d, RBT_RESULT_TEXT_NOT_A_FONT, "4 GiB", NULL);
    shx_free(&f);
}

// Two faces' strokes alike: the same glyphs, points and polylines.
static bool same_strokes(rbttext_face a, rbttext_face b)
{
    RBTTEXT_FACE_METRICS ma, mb;
    memset(&ma, 0, sizeof(ma));
    ma.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    mb = ma;
    if (rbttext_face_get_metrics(a, &ma) != RBT_RESULT_OK || rbttext_face_get_metrics(b, &mb) != RBT_RESULT_OK)
        return false;
    if (ma.glyph_count != mb.glyph_count)
        return false;
    for (uint32_t g = 0; g < ma.glyph_count; g++)
    {
        const RbtVec2 *pa = NULL, *pb = NULL;
        const RBTTEXT_STROKE_POLYLINE *la = NULL, *lb = NULL;
        uint32_t pca = 0, pcb = 0, lca = 0, lcb = 0;
        RBT_RESULT ra = rbttext_face_get_glyph_strokes(a, g, &pa, &pca, &la, &lca);
        RBT_RESULT rb = rbttext_face_get_glyph_strokes(b, g, &pb, &pcb, &lb, &lcb);
        if (ra != rb || pca != pcb || lca != lcb)
            return false;
        if (pca && memcmp(pa, pb, pca * sizeof(RbtVec2)) != 0)
            return false;
        if (lca && memcmp(la, lb, lca * sizeof(RBTTEXT_STROKE_POLYLINE)) != 0)
            return false;
    }
    return true;
}

// Every cap at its type's largest reads test_shx_face()'s fonts as caps at
// the reader's old constants do (guard).
static void test_shx_caps_none(void)
{
    const ShxCaps old = {UINT64_MAX, UINT32_MAX, 1u << 22, 1u << 18};
    const uint32_t high[] = {0xE9};
    ShxFile f = SHX_EMPTY;
    for (int font = 0; font < 2; font++)
    {
        if (font == 0)
            shx_sample(&f);
        else
            shx_sample_unifont(&f);
        RBT_RESULT loose_result, old_result;
        rbttext_face loose = shx_face(&f, high, font == 0 ? 1 : 0, &shx_loose, NULL, &loose_result);
        rbttext_face capped = shx_face(&f, high, font == 0 ? 1 : 0, &old, NULL, &old_result);
        CHECK(loose_result == RBT_RESULT_OK && old_result == RBT_RESULT_OK);
        CHECK(loose && capped && same_strokes(loose, capped));
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, high, font == 0 ? 1 : 0, &shx_loose);
        CHECK(EXPECT_SHX(&d, RBT_RESULT_OK, NULL, NULL) == (font == 0 ? 6u : 3u));
    }
    shx_free(&f);
}

// max_data_size: one under the bytes' size is refused before anything is
// read; exactly a font's size reads.
static void test_shx_caps_bytes(void)
{
    uint8_t junk[64];
    for (int i = 0; i < 64; i++)
        junk[i] = (uint8_t)(i * 37 + 11);
    ShxFile f = SHX_EMPTY;
    shx_put(&f, junk, sizeof(junk));
    RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
    d.max_data_size = sizeof(junk) - 1;
    EXPECT_SHX(&d, RBT_RESULT_LIMIT, "desc's data_size 64 is over its max_data_size of 63", NULL);
    shx_sample(&f);
    d = shx_desc(&f, NULL, 0, &shx_loose);
    d.max_data_size = f.size;
    EXPECT_SHX(&d, RBT_RESULT_OK, NULL, NULL);
    shx_free(&f);
}

// max_glyphs counts the shapes that draw a codepoint, in file order,
// before any runs: a repeat before the shape past the cap is the repeat,
// at it the cap.
static void test_shx_caps_glyphs(void)
{
    static const uint8_t up[] = {0x14, 0};
    ShxFile f = SHX_EMPTY;
    {
        // A control shape (10) and a high shape no high_codepoints names
        // (128) aren't glyphs.
        const uint32_t numbers[] = {10, 0x41, 0x42, 128, 0x43};
        const uint8_t *specs[] = {up, up, up, up, up};
        const uint32_t sizes[] = {sizeof(up), sizeof(up), sizeof(up), sizeof(up), sizeof(up)};
        shx_font(&f, 5, numbers, specs, sizes);
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        d.max_glyphs = 3;
        CHECK(EXPECT_SHX(&d, RBT_RESULT_OK, NULL, NULL) == 4);
        d.max_glyphs = 2;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "shape 67: the file holds more than its max_glyphs of 2 glyphs", NULL);
    }
    {
        // The third glyph both past the cap and a repeat: the cap.
        const uint32_t numbers[] = {0x41, 0x42, 128};
        const uint8_t *specs[] = {up, up, up};
        const uint32_t sizes[] = {sizeof(up), sizeof(up), sizeof(up)};
        shx_font(&f, 3, numbers, specs, sizes);
        const uint32_t high[] = {0x41};
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, high, 1, &shx_loose);
        d.max_glyphs = 2;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "shape 128: the file holds more than its max_glyphs of 2 glyphs", NULL);
        d.max_glyphs = 3;
        EXPECT_SHX(&d, RBT_RESULT_TEXT_NOT_A_FONT, "shape 128 draws U+0041, which shape 65 drew", NULL);
    }
    {
        // A repeat after a glyph past 262,144 steps (control shapes 1 and
        // 2, pen up: 10 x 250 x 252 vectors): the repeat, nothing run.
        static uint8_t vectors[1 + 250 + 1];
        static uint8_t calls[1 + 250 * 2 + 1];
        vectors[0] = 2;
        calls[0] = 2;
        for (int i = 0; i < 250; i++)
        {
            vectors[1 + i] = 0x10;
            calls[1 + i * 2] = 7;
            calls[2 + i * 2] = 1;
        }
        vectors[251] = 0;
        calls[501] = 0;
        static uint8_t costly[1 + 10 * 2 + 1];
        costly[0] = 2;
        for (int i = 0; i < 10; i++)
        {
            costly[1 + i * 2] = 7;
            costly[2 + i * 2] = 2;
        }
        costly[21] = 0;
        const uint32_t numbers[] = {1, 2, 0x41, 0x42, 128};
        const uint8_t *specs[] = {vectors, calls, costly, up, up};
        const uint32_t sizes[] = {sizeof(vectors), sizeof(calls), sizeof(costly), sizeof(up), sizeof(up)};
        shx_font(&f, 5, numbers, specs, sizes);
        const uint32_t high[] = {0x41};
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, high, 1, &shx_loose);
        EXPECT_SHX(&d, RBT_RESULT_TEXT_NOT_A_FONT, "shape 128 draws U+0041, which shape 65 drew", NULL);
        d.max_steps = 1u << 18;
        EXPECT_SHX(&d, RBT_RESULT_TEXT_NOT_A_FONT, "shape 128 draws U+0041, which shape 65 drew", NULL);
        // Without the repeat, the glyph is past that cap.
        d.high_codepoint_count = 0;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "shape 65 takes more than its max_steps of 262144 steps, in subshape 1", NULL);
    }
    shx_free(&f);
}

// max_points: at a font's count it reads, one under is refused, for each
// place a point is stored. (A one-point polyline, which LFF can make,
// can't be drawn in SHX: every move with the pen down stores its start
// and its end.)
static void test_shx_caps_points(void)
{
    static const uint8_t vector[] = {0x14, 0};
    static const uint8_t displacements[] = {9, 1, 0, 0, 1, 0, 0, 0};
    static const uint8_t arc[] = {12, 10, 0, 127, 0};
    static const uint8_t twice[] = {7, 1, 2, 0x10, 1, 7, 1, 0}; // shape 1, pen up, east, pen down, shape 1
    const uint8_t *cases[4] = {vector, displacements, arc, twice};
    const uint32_t case_sizes[4] = {sizeof(vector), sizeof(displacements), sizeof(arc), sizeof(twice)};
    const uint64_t at_least[4] = {2, 3, 4, 4};
    ShxFile f = SHX_EMPTY;
    for (int i = 0; i < 4; i++)
    {
        const uint32_t numbers[] = {1, 0x41};
        const uint8_t *specs[] = {vector, cases[i]};
        const uint32_t sizes[] = {sizeof(vector), case_sizes[i]};
        shx_font(&f, 2, numbers, specs, sizes);
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        uint64_t points = 0;
        EXPECT_SHX(&d, RBT_RESULT_OK, NULL, &points);
        CHECK(points >= at_least[i]);
        if (points < 2)
            continue;
        d.max_points = (uint32_t)points;
        EXPECT_SHX(&d, RBT_RESULT_OK, NULL, NULL);
        d.max_points = (uint32_t)points - 1;
        char needle[128];
        snprintf(needle, sizeof(needle), "shape 65: the font holds more than its max_points of %u points%s",
                 (unsigned)points - 1, i == 3 ? ", in subshape 1" : "");
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, needle, NULL);
    }
    // The bomb: past 2^22 points in U+0043 while U+0041 runs, quickly.
    shx_bomb(&f, false);
    CHECK(f.size < 20000);
    RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
    d.max_points = 1u << 22;
    EXPECT_SHX(&d, RBT_RESULT_LIMIT, "shape 67: the font holds more than its max_points of 4194304 points, in subshape 65",
               NULL);
    shx_free(&f);
}

// max_steps: at a glyph's count it reads, one under is refused, for each
// kind of step; a list's every entry a step; the budget a glyph's.
static void test_shx_caps_steps(void)
{
    static const uint8_t sub[] = {0x10, 0};
    static const uint8_t vector[] = {0x10, 0};                                // 2
    static const uint8_t call[] = {7, 1, 0};                                  // 1 + 2 + 1
    static const uint8_t calls[] = {7, 1, 7, 1, 0};                           // 1 + 2 + 1 + 2 + 1
    static const uint8_t displacements[] = {9, 1, 0, 0, 1, 0, 0, 0};          // 1 + 2 + 1
    static const uint8_t arcs[] = {13, 10, 0, 127, 0, 10, 0, 0, 0, 0};        // 1 + 2 + 1
    static const uint8_t skip[] = {14, 9, 1, 0, 0, 1, 0, 0, 0};               // 1 + 1 + 2 + 1
    const uint8_t *cases[6] = {vector, call, calls, displacements, arcs, skip};
    const uint32_t case_sizes[6] = {sizeof(vector), sizeof(call), sizeof(calls), sizeof(displacements), sizeof(arcs),
                                    sizeof(skip)};
    const uint32_t steps[6] = {2, 4, 7, 4, 4, 5};
    ShxFile f = SHX_EMPTY;
    for (int i = 0; i < 6; i++)
    {
        const uint32_t numbers[] = {1, 0x41};
        const uint8_t *specs[] = {sub, cases[i]};
        const uint32_t sizes[] = {sizeof(sub), case_sizes[i]};
        shx_font(&f, 2, numbers, specs, sizes);
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        d.max_steps = steps[i];
        EXPECT_SHX(&d, RBT_RESULT_OK, NULL, NULL);
        d.max_steps = steps[i] - 1;
        char needle[96];
        snprintf(needle, sizeof(needle), "shape 65 takes more than its max_steps of %u steps", steps[i] - 1);
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, needle, NULL);
    }
    // In a subshape, the message says so.
    {
        const uint32_t numbers[] = {1, 0x41};
        const uint8_t *specs[] = {sub, call};
        const uint32_t sizes[] = {sizeof(sub), sizeof(call)};
        shx_font(&f, 2, numbers, specs, sizes);
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        d.max_steps = 1;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "shape 65 takes more than its max_steps of 1 steps, in subshape 1", NULL);
    }
    // 1,000 pen-up displacements: 1,003 steps, not 3.
    static uint8_t list[1 + 1 + 1000 * 2 + 2 + 1];
    list[0] = 2;
    list[1] = 9;
    for (int i = 0; i < 1000; i++)
    {
        list[2 + i * 2] = 1;
        list[3 + i * 2] = 0;
    }
    list[2002] = 0;
    list[2003] = 0;
    list[2004] = 0;
    {
        const uint32_t numbers[] = {0x41};
        const uint8_t *specs[] = {list};
        const uint32_t sizes[] = {sizeof(list)};
        shx_font(&f, 1, numbers, specs, sizes);
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        d.max_steps = 999;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "max_steps of 999", NULL);
        d.max_steps = 1003;
        EXPECT_SHX(&d, RBT_RESULT_OK, NULL, NULL);
        d.max_steps = 1002;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "max_steps of 1002", NULL);
    }
    // The bomb with its pen up: no point to stop it, the steps do.
    shx_bomb(&f, true);
    {
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        d.max_points = 1u << 22;
        d.max_steps = 1u << 18;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "shape 67 takes more than its max_steps of 262144 steps, in subshape", NULL);
    }
    // The budget is each glyph's: two of 600 steps at 600.
    static uint8_t six_hundred[1 + 1 + 597 * 2 + 2 + 1];
    six_hundred[0] = 2;
    six_hundred[1] = 9;
    for (int i = 0; i < 597; i++)
    {
        six_hundred[2 + i * 2] = 1;
        six_hundred[3 + i * 2] = 0;
    }
    six_hundred[1196] = 0;
    six_hundred[1197] = 0;
    six_hundred[1198] = 0;
    {
        const uint32_t numbers[] = {0x41, 0x42};
        const uint8_t *specs[] = {six_hundred, six_hundred};
        const uint32_t sizes[] = {sizeof(six_hundred), sizeof(six_hundred)};
        shx_font(&f, 2, numbers, specs, sizes);
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, NULL, 0, &shx_loose);
        d.max_steps = 600;
        CHECK(EXPECT_SHX(&d, RBT_RESULT_OK, NULL, NULL) == 3);
        d.max_steps = 599;
        EXPECT_SHX(&d, RBT_RESULT_LIMIT, "shape 65 takes more than its max_steps of 599 steps", NULL);
    }
    shx_free(&f);
}

// A codepoint drawn twice found in one pass over the shapes, not by
// walking every glyph read before: 65,408 high shapes, the last drawing
// the first's codepoint, refused before any runs. Its time, printed, goes
// in the build's record.
static void test_shx_duplicate_linear(void)
{
    enum
    {
        HIGH = 65408
    };
    uint32_t *numbers = (uint32_t *)malloc((HIGH + 1) * sizeof(uint32_t));
    const char **names = (const char **)malloc((HIGH + 1) * sizeof(const char *));
    const uint8_t **specs = (const uint8_t **)malloc((HIGH + 1) * sizeof(const uint8_t *));
    uint32_t *sizes = (uint32_t *)malloc((HIGH + 1) * sizeof(uint32_t));
    uint32_t *high = (uint32_t *)malloc(HIGH * sizeof(uint32_t));
    ShxFile f = SHX_EMPTY;
    CHECK(numbers && names && specs && sizes && high);
    if (numbers && names && specs && sizes && high)
    {
        static const uint8_t east[] = {0x10, 0};
        numbers[0] = 0;
        names[0] = "t";
        specs[0] = shx_info;
        sizes[0] = sizeof(shx_info);
        for (uint32_t i = 0; i < HIGH; i++)
        {
            numbers[1 + i] = 128 + i;
            names[1 + i] = "";
            specs[1 + i] = east;
            sizes[1 + i] = sizeof(east);
            high[i] = 0x10000 + i;
        }
        high[HIGH - 1] = 0x10000;
        shx_shapes(&f, HIGH + 1, numbers, names, specs, sizes);
        CHECK(f.size > 400000 && f.size < 500000);
        RBTTEXT_SHX_FACE_DESC d = shx_desc(&f, high, HIGH, &shx_loose);
        const clock_t start = clock();
        EXPECT_SHX(&d, RBT_RESULT_TEXT_NOT_A_FONT, "shape 65535 draws U+10000, which shape 128 drew", NULL);
        printf("  test_shx_duplicate_linear: refused in %.3f s of CPU\n",
               (double)(clock() - start) / (double)CLOCKS_PER_SEC);
    }
    shx_free(&f);
    free(high);
    free(sizes);
    free(specs);
    free(names);
    free(numbers);
}

// ---- A cap on a glyph's edges (card A106) -------------------------------------

// The face of the edges font, or NULL.
static rbttext_face edges_face(void)
{
    return open_face(&font_edges, 0);
}

static RBTTEXT_GLYPH_GENERATE_DESC capped_desc(rbttext_face face, uint32_t glyph, uint32_t max_edges)
{
    RBTTEXT_GLYPH_GENERATE_DESC desc = generate_desc(face, glyph, 32.0f, 4.0f);
    desc.max_edges = max_edges;
    return desc;
}

// The size pass of [glyph] at [max_edges] (pixels NULL): its result, with
// its message in [error].
static RBT_RESULT size_pass(rbttext_face face, uint32_t glyph, uint32_t max_edges, RBTTEXT_ERROR *error)
{
    RBTTEXT_GLYPH_GENERATE_DESC desc = capped_desc(face, glyph, max_edges);
    RBTTEXT_GLYPH_IMAGE image = empty_image();
    error->message[0] = '\0';
    return rbttext_generate_glyph(&desc, NULL, 0, &image, error);
}

// The message a refused glyph's generate and insert give.
static bool names_cap(const RBTTEXT_ERROR *error, uint32_t glyph, uint32_t max_edges)
{
    char expected[128];
    snprintf(expected, sizeof(expected), "glyph %u's outline is over desc's max_edges of %u edges", glyph, max_edges);
    if (strstr(error->message, expected))
        return true;
    printf("  expected \"%s\", got \"%s\"\n", expected, error->message);
    return false;
}

// OK at [needed], refused at one under, the message naming both.
static void expect_edges(rbttext_face face, uint32_t glyph, uint32_t needed, int line)
{
    RBTTEXT_ERROR error;
    RBT_RESULT at = size_pass(face, glyph, needed, &error);
    if (at != RBT_RESULT_OK)
    {
        printf("FAIL %s (%s:%d): glyph %u at max_edges %u: expected OK, got %d \"%s\"\n", current_test, __FILE__,
               line, glyph, needed, (int)at, error.message);
        failures++;
    }
    RBT_RESULT under = size_pass(face, glyph, needed - 1, &error);
    if (under != RBT_RESULT_LIMIT)
    {
        printf("FAIL %s (%s:%d): glyph %u at max_edges %u: expected LIMIT, got %d\n", current_test, __FILE__, line,
               glyph, needed - 1, (int)under);
        failures++;
    }
    else
        CHECK(names_cap(&error, glyph, needed - 1));
}

// Field by field: a struct's padding (its base's, after `type`) needn't
// survive a copy, so memcmp can't compare two of them.
static bool same_image(const RBTTEXT_GLYPH_IMAGE *a, const RBTTEXT_GLYPH_IMAGE *b)
{
    return a->base.type == b->base.type && a->base.next == b->base.next && a->width == b->width &&
           a->height == b->height && a->plane_left == b->plane_left && a->plane_top == b->plane_top &&
           a->plane_right == b->plane_right && a->plane_bottom == b->plane_bottom;
}

static bool same_atlas_glyph(const RBTTEXT_ATLAS_GLYPH *a, const RBTTEXT_ATLAS_GLYPH *b)
{
    return a->base.type == b->base.type && a->base.next == b->base.next && a->page == b->page && a->x == b->x &&
           a->y == b->y && a->width == b->width && a->height == b->height && a->plane_left == b->plane_left &&
           a->plane_top == b->plane_top && a->plane_right == b->plane_right && a->plane_bottom == b->plane_bottom;
}

static bool same_info(const RBTTEXT_ATLAS_INFO *a, const RBTTEXT_ATLAS_INFO *b)
{
    return a->pixels_per_em == b->pixels_per_em && a->distance_range == b->distance_range &&
           a->page_width == b->page_width && a->page_height == b->page_height && a->page_count == b->page_count &&
           a->glyph_count == b->glyph_count && a->dirty_rect_count == b->dirty_rect_count;
}

static void test_edges_zero(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    RBTTEXT_ERROR error;
    RBTTEXT_GLYPH_GENERATE_DESC desc = generate_desc(a, A_LOWER_A, 32.0f, 4.0f);
    desc.max_edges = 0;
    RBTTEXT_GLYPH_IMAGE image = empty_image();
    error.message[0] = '\0';
    CHECK(rbttext_generate_glyph(&desc, NULL, 0, &image, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(strstr(error.message, "desc's max_edges is 0") != NULL);

    rbttext_atlas atlas = open_atlas(32.0f, 4.0f, 64, 4);
    if (!atlas)
        return;
    error.message[0] = '\0';
    CHECK(rbttext_atlas_insert(atlas, &desc, NULL, 0, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(strstr(error.message, "desc's max_edges is 0") != NULL);

    RBTTEXT_ATLAS_DESC settings = atlas_desc(32.0f, 4.0f, 64, 4);
    settings.max_edges = 0;
    rbttext_atlas made = (rbttext_atlas)SENTINEL;
    error.message[0] = '\0';
    CHECK(rbttext_atlas_create(&settings, &made, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(made == NULL);
    if (made != NULL && made != (rbttext_atlas)SENTINEL)
        track_atlas(made);
    CHECK(strstr(error.message, "desc's max_edges is 0") != NULL);

    // An atlas saved, loaded at a cap of 0: refused before its bytes are read.
    RBTTEXT_ATLAS_DESC loose = atlas_desc(32.0f, 4.0f, 64, 4);
    rbttext_atlas empty = NULL;
    CHECK(rbttext_atlas_create(&loose, &empty, NULL) == RBT_RESULT_OK);
    track_atlas(empty);
    uint8_t saved[4096];
    uint64_t size = 0;
    CHECK(rbttext_atlas_save(empty, &a, 1, saved, sizeof(saved), &size, NULL) == RBT_RESULT_OK);
    RBTTEXT_ATLAS_LOAD_DESC load;
    memset(&load, 0, sizeof(load));
    load.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
    load.atlas = &settings;
    load.data = saved;
    load.data_size = size;
    load.faces = &a;
    load.face_count = 1;
    made = (rbttext_atlas)SENTINEL;
    error.message[0] = '\0';
    CHECK(rbttext_atlas_load(&load, &made, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(made == NULL);
    if (made != NULL && made != (rbttext_atlas)SENTINEL)
        track_atlas(made);
    CHECK(strstr(error.message, "desc's atlas's max_edges is 0") != NULL);
}

static void test_edges_exact(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    // Font A's 'a' is a square: 4 lines.
    RBTTEXT_GLYPH_GENERATE_DESC loose = generate_desc(a, A_LOWER_A, 32.0f, 4.0f);
    RBTTEXT_GLYPH_IMAGE loose_image;
    uint64_t loose_size = 0;
    uint8_t *loose_pixels = generate(&loose, &loose_image, &loose_size);
    RBTTEXT_GLYPH_GENERATE_DESC at = loose;
    at.max_edges = 4;
    RBTTEXT_GLYPH_IMAGE image;
    uint64_t size = 0;
    uint8_t *pixels = generate(&at, &image, &size);
    if (!loose_pixels || !pixels)
        return;
    CHECK(size == loose_size);
    CHECK(same_image(&image, &loose_image));
    if (size == loose_size)
        CHECK(memcmp(pixels, loose_pixels, (size_t)size) == 0);

    // One under: refused, the pixels and the image as they were.
    RBTTEXT_GLYPH_GENERATE_DESC under = loose;
    under.max_edges = 3;
    uint8_t *mark = (uint8_t *)track_memory((size_t)size);
    if (!mark)
        return;
    memset(mark, 0xA5, (size_t)size);
    RBTTEXT_GLYPH_IMAGE marked = empty_image();
    marked.width = 12345;
    marked.height = 54321;
    marked.plane_left = 1.5f;
    marked.plane_top = 2.5f;
    marked.plane_right = 3.5f;
    marked.plane_bottom = 4.5f;
    RBTTEXT_GLYPH_IMAGE out = marked;
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    CHECK(rbttext_generate_glyph(&under, mark, size, &out, &error) == RBT_RESULT_LIMIT);
    CHECK(names_cap(&error, A_LOWER_A, 3));
    CHECK(same_image(&out, &marked));
    bool untouched = true;
    for (uint64_t i = 0; i < size; i++)
        untouched = untouched && mark[i] == 0xA5;
    CHECK(untouched);
    out = marked;
    CHECK(rbttext_generate_glyph(&under, NULL, 0, &out, &error) == RBT_RESULT_LIMIT);
    CHECK(same_image(&out, &marked));

    // Past the 16,384-pixel side: as today within the cap, the cap first
    // past it.
    RBTTEXT_GLYPH_GENERATE_DESC huge = at;
    huge.pixels_per_em = 50000.0f; // 'a' is 0.375 em: 18,750 pixels
    out = empty_image();
    CHECK(rbttext_generate_glyph(&huge, NULL, 0, &out, &error) == RBT_RESULT_INVALID_ARGUMENT);
    huge.max_edges = 3;
    error.message[0] = '\0';
    CHECK(rbttext_generate_glyph(&huge, NULL, 0, &out, &error) == RBT_RESULT_LIMIT);
    CHECK(names_cap(&error, A_LOWER_A, 3));
}

static void test_edges_short_contours(void)
{
    rbttext_face e = edges_face();
    if (!e)
        return;
    expect_edges(e, E_SQUARE, 4, __LINE__);
    expect_edges(e, E_QUAD, 3, __LINE__);
    expect_edges(e, E_TEAR, 6, __LINE__);
    expect_edges(e, E_QUAD_SQUARE, 7, __LINE__);
    expect_edges(e, E_TEAR_SQUARE, 10, __LINE__);
}

static void test_edges_empty_contours(void)
{
    rbttext_face e = edges_face();
    if (!e)
        return;
    expect_edges(e, E_EMPTY_SQUARE, 4, __LINE__);
    // Its image is the square's alone, byte for byte.
    RBTTEXT_GLYPH_GENERATE_DESC square = capped_desc(e, E_SQUARE, UINT32_MAX);
    RBTTEXT_GLYPH_GENERATE_DESC empties = capped_desc(e, E_EMPTY_SQUARE, 4);
    RBTTEXT_GLYPH_IMAGE square_image, empties_image;
    uint64_t square_size = 0, empties_size = 0;
    clock_t start = clock();
    uint8_t *square_pixels = generate(&square, &square_image, &square_size);
    clock_t middle = clock();
    uint8_t *empties_pixels = generate(&empties, &empties_image, &empties_size);
    clock_t end = clock();
    if (!square_pixels || !empties_pixels)
        return;
    CHECK(same_image(&square_image, &empties_image));
    CHECK(square_size == empties_size);
    if (square_size == empties_size)
        CHECK(memcmp(square_pixels, empties_pixels, (size_t)square_size) == 0);
    printf("  the square generated twice in %.4f s of CPU; with 5,000 empty contours, %.4f s\n",
           (double)(middle - start) / CLOCKS_PER_SEC, (double)(end - middle) / CLOCKS_PER_SEC);
}

static void test_edges_insert(void)
{
    rbttext_face e = edges_face();
    if (!e)
        return;
    RBTTEXT_ATLAS_DESC settings = atlas_desc(32.0f, 4.0f, 64, 4);
    settings.max_edges = 100; // the descs' caps below differ from it, and are taken
    rbttext_atlas atlas = NULL;
    RBTTEXT_ERROR error;
    CHECK(rbttext_atlas_create(&settings, &atlas, &error) == RBT_RESULT_OK);
    if (!atlas)
        return;
    track_atlas(atlas);

    RBTTEXT_GLYPH_GENERATE_DESC at = capped_desc(e, E_SQUARE, 4);
    RBTTEXT_GLYPH_IMAGE image;
    uint64_t size = 0;
    uint8_t *pixels = generate(&at, &image, &size);
    if (!pixels)
        return;
    RBTTEXT_ATLAS_GLYPH placed = empty_atlas_glyph();
    CHECK(rbttext_atlas_insert(atlas, &at, pixels, size, &placed, &error) == RBT_RESULT_OK);
    RBTTEXT_ATLAS_INFO before, after;
    if (!read_atlas_info(atlas, &before))
        return;

    // Held, but past this desc's cap: refused, nothing changed.
    RBTTEXT_GLYPH_GENERATE_DESC under = capped_desc(e, E_SQUARE, 3);
    RBTTEXT_ATLAS_GLYPH marked = empty_atlas_glyph();
    marked.page = 77;
    marked.x = 78;
    marked.y = 79;
    marked.width = 80;
    marked.height = 81;
    RBTTEXT_ATLAS_GLYPH out = marked;
    error.message[0] = '\0';
    CHECK(rbttext_atlas_insert(atlas, &under, pixels, size, &out, &error) == RBT_RESULT_LIMIT);
    CHECK(names_cap(&error, E_SQUARE, 3));
    CHECK(same_atlas_glyph(&out, &marked));
    if (!read_atlas_info(atlas, &after))
        return;
    CHECK(same_info(&before, &after));

    // Another glyph past its desc's cap: refused, nothing added.
    RBTTEXT_GLYPH_GENERATE_DESC loose = capped_desc(e, E_TEAR_SQUARE, UINT32_MAX);
    uint8_t *tear = generate(&loose, &image, &size);
    if (!tear)
        return;
    RBTTEXT_GLYPH_GENERATE_DESC nine = capped_desc(e, E_TEAR_SQUARE, 9);
    error.message[0] = '\0';
    CHECK(rbttext_atlas_insert(atlas, &nine, tear, size, NULL, &error) == RBT_RESULT_LIMIT);
    CHECK(names_cap(&error, E_TEAR_SQUARE, 9));
    if (!read_atlas_info(atlas, &after))
        return;
    CHECK(same_info(&before, &after));
    RBTTEXT_ATLAS_GLYPH found = empty_atlas_glyph();
    CHECK(rbttext_atlas_find_glyph(atlas, e, E_TEAR_SQUARE, &found) == RBT_RESULT_NOT_FOUND);
    // At its cap it goes in, over the atlas's 100 or under it alike.
    RBTTEXT_GLYPH_GENERATE_DESC ten = capped_desc(e, E_TEAR_SQUARE, 10);
    CHECK(rbttext_atlas_insert(atlas, &ten, tear, size, NULL, &error) == RBT_RESULT_OK);
    CHECK(rbttext_atlas_find_glyph(atlas, e, E_TEAR_SQUARE, &found) == RBT_RESULT_OK);
}

// A chain of font A then the edges font, its layout of [text], or NULL.
static rbttext_layout edges_layout(const char *text, rbttext_face *out_a, rbttext_face *out_e)
{
    rbttext_face faces[2] = {open_face(&font_a, 0), edges_face()};
    if (!faces[0] || !faces[1])
        return NULL;
    rbttext_chain chain = open_chain(faces, 2);
    if (!chain)
        return NULL;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, text);
    *out_a = faces[0];
    *out_e = faces[1];
    return lay_out(&desc);
}

static rbttext_atlas capped_atlas(uint32_t max_edges)
{
    RBTTEXT_ATLAS_DESC settings = atlas_desc(32.0f, 4.0f, 64, 4);
    settings.max_edges = max_edges;
    rbttext_atlas atlas = NULL;
    CHECK(rbttext_atlas_create(&settings, &atlas, NULL) == RBT_RESULT_OK);
    track_atlas(atlas);
    return atlas;
}

static void test_edges_add_layout(void)
{
    rbttext_face a = NULL, e = NULL;
    rbttext_layout layout = edges_layout("xry", &a, &e);
    rbttext_atlas atlas = capped_atlas(4);
    if (!layout || !atlas)
        return;
    // 'x' 4 edges, 'r' 10, 'y' 3: stopped at 'r', of the chain's face 1.
    RBTTEXT_ERROR error;
    for (int call = 0; call < 2; call++)
    {
        error.message[0] = '\0';
        CHECK(rbttext_atlas_add_layout(atlas, layout, &error) == RBT_RESULT_LIMIT);
        CHECK(strstr(error.message, "glyph 5 of the layout's face 1 is over the atlas's max_edges of 4 edges") != NULL);
        RBTTEXT_ATLAS_GLYPH found = empty_atlas_glyph();
        CHECK(rbttext_atlas_find_glyph(atlas, e, E_SQUARE, &found) == RBT_RESULT_OK);
        CHECK(rbttext_atlas_find_glyph(atlas, e, E_TEAR_SQUARE, &found) == RBT_RESULT_NOT_FOUND);
        CHECK(rbttext_atlas_find_glyph(atlas, e, E_QUAD, &found) == RBT_RESULT_NOT_FOUND);
    }

    // With 'r' inserted first at no cap, it is held, so never drawn again.
    rbttext_atlas held = capped_atlas(4);
    if (!held)
        return;
    RBTTEXT_GLYPH_GENERATE_DESC loose = capped_desc(e, E_TEAR_SQUARE, UINT32_MAX);
    RBTTEXT_GLYPH_IMAGE image;
    uint64_t size = 0;
    uint8_t *tear = generate(&loose, &image, &size);
    if (!tear)
        return;
    CHECK(rbttext_atlas_insert(held, &loose, tear, size, NULL, &error) == RBT_RESULT_OK);
    CHECK(rbttext_atlas_add_layout(held, layout, &error) == RBT_RESULT_OK);
    RBTTEXT_ATLAS_GLYPH found = empty_atlas_glyph();
    CHECK(rbttext_atlas_find_glyph(held, e, E_SQUARE, &found) == RBT_RESULT_OK);
    CHECK(rbttext_atlas_find_glyph(held, e, E_TEAR_SQUARE, &found) == RBT_RESULT_OK);
    CHECK(rbttext_atlas_find_glyph(held, e, E_QUAD, &found) == RBT_RESULT_OK);
}

// Saves [atlas] with [faces] into tracked memory; its size, or 0.
static uint64_t save_atlas(rbttext_atlas atlas, rbttext_face *faces, uint32_t face_count, uint8_t **out)
{
    uint64_t size = 0;
    *out = NULL;
    if (rbttext_atlas_save(atlas, faces, face_count, NULL, 0, &size, NULL) != RBT_RESULT_OK)
        return 0;
    *out = (uint8_t *)track_memory((size_t)size);
    if (!*out)
        return 0;
    uint64_t written = 0;
    CHECK(rbttext_atlas_save(atlas, faces, face_count, *out, size, &written, NULL) == RBT_RESULT_OK);
    return written;
}

static void test_edges_save_load(void)
{
    rbttext_face a = NULL, e = NULL;
    rbttext_layout layout = edges_layout("x", &a, &e);
    rbttext_atlas four = capped_atlas(4);
    rbttext_atlas five = capped_atlas(5);
    if (!layout || !four || !five)
        return;
    RBTTEXT_ERROR error;
    CHECK(rbttext_atlas_add_layout(four, layout, &error) == RBT_RESULT_OK);
    CHECK(rbttext_atlas_add_layout(five, layout, &error) == RBT_RESULT_OK);
    rbttext_face faces[2] = {a, e};
    uint8_t *saved_four = NULL, *saved_five = NULL;
    const uint64_t size_four = save_atlas(four, faces, 2, &saved_four);
    const uint64_t size_five = save_atlas(five, faces, 2, &saved_five);
    CHECK(size_four != 0);
    CHECK(size_four == size_five);
    if (!saved_four || !saved_five || size_four != size_five)
        return;
    CHECK(memcmp(saved_four, saved_five, (size_t)size_four) == 0); // the cap isn't saved

    // Loaded at a cap of 1: every glyph there, and the cap the desc's.
    RBTTEXT_ATLAS_DESC settings = atlas_desc(32.0f, 4.0f, 64, 4);
    settings.max_edges = 1;
    RBTTEXT_ATLAS_LOAD_DESC load;
    memset(&load, 0, sizeof(load));
    load.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_LOAD_DESC;
    load.atlas = &settings;
    load.data = saved_four;
    load.data_size = size_four;
    load.faces = faces;
    load.face_count = 2;
    rbttext_atlas loaded = NULL;
    CHECK(rbttext_atlas_load(&load, &loaded, &error) == RBT_RESULT_OK);
    if (!loaded)
        return;
    track_atlas(loaded);
    RBTTEXT_ATLAS_GLYPH found = empty_atlas_glyph();
    CHECK(rbttext_atlas_find_glyph(loaded, e, E_SQUARE, &found) == RBT_RESULT_OK);
    // A later layout over the same faces: 'y' (3 edges) past the cap.
    rbttext_chain chain = open_chain(faces, 2);
    if (!chain)
        return;
    RBTTEXT_LAYOUT_DESC desc = layout_desc(chain, "xy");
    rbttext_layout xy = lay_out(&desc);
    if (!xy)
        return;
    error.message[0] = '\0';
    CHECK(rbttext_atlas_add_layout(loaded, xy, &error) == RBT_RESULT_LIMIT);
    CHECK(strstr(error.message, "glyph 2 of the layout's face 1 is over the atlas's max_edges of 1 edges") != NULL);
}

// HarfBuzz's live budget: a VARC glyph drawing a 1,000-edge leaf 4,000
// times (tests/data/rbttext/make_varc_edges.py) is refused at a cap of
// 1,000 without drawing the rest: its time is the leaf's, not 4,000 leaves'.
static void test_edges_varc(void)
{
    static Bytes varc;
    size_t size = 0;
    uint8_t *font = read_data("rbttext_varc_edges.ttf", &size);
    CHECK(font != NULL);
    if (!font)
        return;
    CHECK(size <= sizeof(varc.data));
    memset(&varc, 0, sizeof(varc));
    if (size <= sizeof(varc.data))
    {
        memcpy(varc.data, font, size);
        varc.size = (uint32_t)size;
    }
    free(font);
    if (!varc.size)
        return;
    rbttext_face face = open_face(&varc, 0);
    if (!face)
        return;
    uint32_t composite = 0, leaf = 0;
    CHECK(rbttext_face_find_glyph(face, 0x61, &composite) == RBT_RESULT_OK);
    CHECK(rbttext_face_find_glyph(face, 0x62, &leaf) == RBT_RESULT_OK);
    expect_edges(face, leaf, 1000, __LINE__);
    RBTTEXT_ERROR error;
    clock_t start = clock();
    CHECK(size_pass(face, composite, 1000, &error) == RBT_RESULT_LIMIT);
    clock_t end = clock();
    CHECK(names_cap(&error, composite, 1000));
    printf("  the VARC glyph refused at 1,000 edges in %.4f s of CPU\n", (double)(end - start) / CLOCKS_PER_SEC);
}

// ---- A glyph's outline (card A111) --------------------------------------------

// Past every glyph of the test fonts but the VARC ones made to be large.
#define OUTLINE_TEST_SEGMENTS (1u << 14)
#define OUTLINE_COUNT_SENTINEL 0xA5A5A5A5u

static RBTTEXT_OUTLINE_SEGMENT outline_a[OUTLINE_TEST_SEGMENTS + 1];
static RBTTEXT_OUTLINE_SEGMENT outline_b[OUTLINE_TEST_SEGMENTS + 1];

static void mark_segments(RBTTEXT_OUTLINE_SEGMENT *segments, uint32_t count)
{
    memset(segments, 0xA5, count * sizeof(*segments));
}

static bool segments_marked(const RBTTEXT_OUTLINE_SEGMENT *segments, uint32_t count)
{
    const uint8_t *bytes = (const uint8_t *)segments;
    for (size_t i = 0; i < count * sizeof(*segments); i++)
    {
        if (bytes[i] != 0xA5)
            return false;
    }
    return true;
}

// One call that must be refused as [expected], [out_count] left at
// [expected_count], the array untouched and the message holding [needle].
static void expect_outline_refused(rbttext_face face, uint32_t glyph, uint32_t max_segments, uint32_t capacity,
                                   RBT_RESULT expected, uint32_t expected_count, const char *needle, int line)
{
    RBTTEXT_OUTLINE_SEGMENT marked[8];
    RBTTEXT_OUTLINE_SEGMENT *segments = capacity > 8 ? outline_a : marked;
    const uint32_t room = capacity > 8 ? OUTLINE_TEST_SEGMENTS : 8;
    mark_segments(segments, room);
    uint32_t count = OUTLINE_COUNT_SENTINEL;
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    RBT_RESULT result = rbttext_face_get_glyph_outline(face, glyph, max_segments, segments, capacity, &count, &error);
    if (result != expected || count != expected_count || !segments_marked(segments, room) ||
        strstr(error.message, needle) == NULL)
    {
        printf("FAIL %s (%s:%d): glyph %u at max_segments %u, capacity %u: expected %d, count %u, \"%s\"; got %d, "
               "count %u, \"%s\"%s\n",
               current_test, __FILE__, line, glyph, max_segments, capacity, (int)expected, expected_count, needle,
               (int)result, count, error.message, segments_marked(segments, room) ? "" : ", the array written");
        failures++;
    }
}

// Refused alike when only counted and when filled.
static void expect_no_outline(rbttext_face face, uint32_t glyph, uint32_t max_segments, RBT_RESULT expected,
                              uint32_t expected_count, const char *needle, int line)
{
    expect_outline_refused(face, glyph, max_segments, 0, expected, expected_count, needle, line);
    expect_outline_refused(face, glyph, max_segments, 8, expected, expected_count, needle, line);
    expect_outline_refused(face, glyph, max_segments, OUTLINE_TEST_SEGMENTS, expected, expected_count, needle, line);
}

// A glyph that is OK with no segments, counted and filled.
static void expect_empty_outline(rbttext_face face, uint32_t glyph, int line)
{
    for (uint32_t capacity = 0; capacity <= 8; capacity += 8)
    {
        RBTTEXT_OUTLINE_SEGMENT marked[8];
        mark_segments(marked, 8);
        uint32_t count = OUTLINE_COUNT_SENTINEL;
        RBTTEXT_ERROR error;
        RBT_RESULT result = rbttext_face_get_glyph_outline(face, glyph, 1, marked, capacity, &count, &error);
        if (result != RBT_RESULT_OK || count != 0 || !segments_marked(marked, 8) || error.message[0] != '\0')
        {
            printf("FAIL %s (%s:%d): glyph %u, capacity %u: expected OK, count 0; got %d, count %u, \"%s\"\n",
                   current_test, __FILE__, line, glyph, capacity, (int)result, count, error.message);
            failures++;
        }
    }
}

// The glyph's outline counted, then filled into [out] (OUTLINE_TEST_SEGMENTS
// and one more long), the elements past the count still marked: its count,
// or 0 with a failure.
static uint32_t take_outline(rbttext_face face, uint32_t glyph, RBTTEXT_OUTLINE_SEGMENT *out, int line)
{
    uint32_t counted = OUTLINE_COUNT_SENTINEL, filled = OUTLINE_COUNT_SENTINEL;
    RBTTEXT_ERROR error;
    mark_segments(out, OUTLINE_TEST_SEGMENTS + 1);
    RBT_RESULT count_result =
        rbttext_face_get_glyph_outline(face, glyph, OUTLINE_TEST_SEGMENTS, out, 0, &counted, &error);
    const bool untouched = segments_marked(out, OUTLINE_TEST_SEGMENTS + 1);
    const uint32_t null_counted_before = counted;
    if (count_result == RBT_RESULT_OK)
        count_result = rbttext_face_get_glyph_outline(face, glyph, OUTLINE_TEST_SEGMENTS, NULL, 0, &counted, NULL);
    RBT_RESULT result = count_result;
    if (count_result == RBT_RESULT_OK)
        result = rbttext_face_get_glyph_outline(face, glyph, OUTLINE_TEST_SEGMENTS, out, OUTLINE_TEST_SEGMENTS, &filled,
                                                &error);
    if (result != RBT_RESULT_OK || !untouched || counted != null_counted_before || filled != counted ||
        !segments_marked(out + filled, OUTLINE_TEST_SEGMENTS + 1 - filled))
    {
        printf("FAIL %s (%s:%d): glyph %u's outline: result %d, counted %u then %u, filled %u, \"%s\"\n", current_test,
               __FILE__, line, glyph, (int)result, null_counted_before, counted, filled,
               result == RBT_RESULT_OK ? "" : error.message);
        failures++;
        return 0;
    }
    return filled;
}

static bool positive_zero(float v)
{
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    return bits == 0;
}

static bool finite_point(float x, float y)
{
    // Never -0: every zero is written +0.
    return isfinite(x) && isfinite(y) && (x != 0.0f || positive_zero(x)) && (y != 0.0f || positive_zero(y));
}

// The outline's form: each contour a MOVE, at least one segment and a
// CLOSE, the last segment ending at the MOVE's bits; every point finite and
// every unused field 0. [*out_drawn]: its LINE, QUADRATIC and CUBIC segments.
static bool well_formed(const RBTTEXT_OUTLINE_SEGMENT *s, uint32_t count, uint32_t *out_drawn)
{
    uint32_t drawn = 0, in_contour = 0;
    bool open = false;
    float start[2] = {0, 0}, last[2] = {0, 0};
    for (uint32_t i = 0; i < count; i++)
    {
        const bool none1 = positive_zero(s[i].x1) && positive_zero(s[i].y1);
        const bool none2 = positive_zero(s[i].x2) && positive_zero(s[i].y2);
        if (!finite_point(s[i].x1, s[i].y1) || !finite_point(s[i].x2, s[i].y2) || !finite_point(s[i].x, s[i].y))
            return false;
        switch (s[i].kind)
        {
        case RBTTEXT_OUTLINE_SEGMENT_KIND_MOVE:
            if (open || !none1 || !none2)
                return false;
            open = true;
            in_contour = 0;
            start[0] = s[i].x;
            start[1] = s[i].y;
            break;
        case RBTTEXT_OUTLINE_SEGMENT_KIND_LINE:
            if (!open || !none1 || !none2)
                return false;
            in_contour++;
            break;
        case RBTTEXT_OUTLINE_SEGMENT_KIND_QUADRATIC:
            if (!open || !none2)
                return false;
            in_contour++;
            break;
        case RBTTEXT_OUTLINE_SEGMENT_KIND_CUBIC:
            if (!open)
                return false;
            in_contour++;
            break;
        case RBTTEXT_OUTLINE_SEGMENT_KIND_CLOSE:
            if (!open || in_contour == 0 || !none1 || !none2 || !positive_zero(s[i].x) || !positive_zero(s[i].y))
                return false;
            if (memcmp(start, last, sizeof(start)) != 0)
                return false;
            drawn += in_contour;
            open = false;
            break;
        default:
            return false;
        }
        last[0] = s[i].x;
        last[1] = s[i].y;
    }
    *out_drawn = drawn;
    return !open;
}

static void expect_segments(const RBTTEXT_OUTLINE_SEGMENT *got, uint32_t got_count,
                            const RBTTEXT_OUTLINE_SEGMENT *expected, uint32_t expected_count, int line)
{
    if (got_count == expected_count && memcmp(got, expected, expected_count * sizeof(*expected)) == 0)
        return;
    printf("FAIL %s (%s:%d): expected %u segments, got %u:\n", current_test, __FILE__, line, expected_count, got_count);
    for (uint32_t i = 0; i < got_count && i < 32; i++)
        printf("  %u: kind %d (%g, %g) (%g, %g) (%g, %g)\n", i, (int)got[i].kind, got[i].x1, got[i].y1, got[i].x2,
               got[i].y2, got[i].x, got[i].y);
    failures++;
}

// Twice the signed area of a contour's end points: above 0 counter-clockwise.
static double contour_turn(const RBTTEXT_OUTLINE_SEGMENT *s, uint32_t first)
{
    double turn = 0.0;
    for (uint32_t i = first + 1; s[i].kind != RBTTEXT_OUTLINE_SEGMENT_KIND_CLOSE; i++)
        turn += (double)s[i - 1].x * s[i].y - (double)s[i].x * s[i - 1].y;
    return turn;
}

#define OUTLINE_MOVE(px, py) {RBTTEXT_OUTLINE_SEGMENT_KIND_MOVE, 0, 0, 0, 0, px, py}
#define OUTLINE_LINE(px, py) {RBTTEXT_OUTLINE_SEGMENT_KIND_LINE, 0, 0, 0, 0, px, py}
#define OUTLINE_QUAD(cx, cy, px, py) {RBTTEXT_OUTLINE_SEGMENT_KIND_QUADRATIC, cx, cy, 0, 0, px, py}
#define OUTLINE_CUBIC(ax, ay, bx, by, px, py) {RBTTEXT_OUTLINE_SEGMENT_KIND_CUBIC, ax, ay, bx, by, px, py}
#define OUTLINE_CLOSE {RBTTEXT_OUTLINE_SEGMENT_KIND_CLOSE, 0, 0, 0, 0, 0, 0}

// Font A's 'a' and the edges font's square, in the fonts' order.
static const RBTTEXT_OUTLINE_SEGMENT square_segments[6] = {
    OUTLINE_MOVE(64, 0), OUTLINE_LINE(64, 384), OUTLINE_LINE(448, 384), OUTLINE_LINE(448, 0), OUTLINE_LINE(64, 0),
    OUTLINE_CLOSE};

// A face of the data folder's [name], its bytes in tracked memory, at
// [variation] when not NULL; NULL with a failure.
static rbttext_face open_data_face_at(const char *name, const RBTTEXT_VARIATION *variation)
{
    size_t size = 0;
    uint8_t *font = read_data(name, &size);
    CHECK(font != NULL);
    if (!font)
        return NULL;
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = font;
    desc.data_size = size;
    desc.copy_data = true;
    desc.variations = variation;
    desc.variation_count = variation ? 1 : 0;
    loose_caps(&desc);
    rbttext_face face = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create(&desc, &face, &error);
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
        printf("  %s: %s\n", name, error.message);
    free(font);
    track_face(face);
    return face;
}

static rbttext_face open_data_face(const char *name)
{
    return open_data_face_at(name, NULL);
}

static uint32_t glyph_of(rbttext_face face, uint32_t codepoint)
{
    uint32_t glyph = 0;
    CHECK(rbttext_face_find_glyph(face, codepoint, &glyph) == RBT_RESULT_OK);
    return glyph;
}

static uint32_t glyph_count_of(rbttext_face face)
{
    RBTTEXT_FACE_METRICS metrics;
    memset(&metrics, 0, sizeof(metrics));
    metrics.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    CHECK(rbttext_face_get_metrics(face, &metrics) == RBT_RESULT_OK);
    return metrics.glyph_count;
}

static void test_outline_arguments(void)
{
    rbttext_face a = open_face(&font_a, 0);
    RBTTEXT_STROKE_FACE_DESC sd = stroke_desc();
    rbttext_face stroke = NULL;
    CHECK(rbttext_face_create_stroke(&sd, &stroke, NULL) == RBT_RESULT_OK);
    track_face(stroke);
    if (!a || !stroke)
        return;
    const RBT_RESULT invalid = RBT_RESULT_INVALID_ARGUMENT;
    expect_outline_refused(NULL, A_LOWER_A, 6, 6, invalid, 0, "face is null", __LINE__);
    expect_outline_refused(stroke, 1, 6, 6, invalid, 0, "stroke face", __LINE__);
    expect_outline_refused(a, A_LOWER_A, 0, 6, invalid, 0, "max_segments is 0", __LINE__);
    expect_outline_refused(a, 9, 6, 6, RBT_RESULT_NOT_FOUND, 0, "glyph 9 is past", __LINE__);
    expect_outline_refused(a, UINT32_MAX, 6, 6, RBT_RESULT_NOT_FOUND, 0, "glyph 4294967295 is past", __LINE__);
    // In parameter order: the face, the glyph, then max_segments.
    expect_outline_refused(stroke, 9, 0, 6, invalid, 0, "stroke face", __LINE__);
    expect_outline_refused(a, 9, 0, 6, RBT_RESULT_NOT_FOUND, 0, "glyph 9 is past", __LINE__);

    RBTTEXT_ERROR error;
    uint32_t count = OUTLINE_COUNT_SENTINEL;
    CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, 6, NULL, 1, &count, &error) == invalid);
    CHECK(count == 0);
    CHECK(strstr(error.message, "segments is null") != NULL);
    count = OUTLINE_COUNT_SENTINEL;
    CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, 0, NULL, 1, &count, &error) == invalid);
    CHECK(count == 0);
    CHECK(strstr(error.message, "max_segments is 0") != NULL);
    RBTTEXT_OUTLINE_SEGMENT marked[6];
    mark_segments(marked, 6);
    CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, 6, marked, 6, NULL, &error) == invalid);
    CHECK(strstr(error.message, "out_count is null") != NULL);
    CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, 6, NULL, 1, NULL, &error) == invalid);
    CHECK(strstr(error.message, "segments is null") != NULL);
    CHECK(segments_marked(marked, 6));
    // With no error to fill.
    CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, 0, marked, 6, &count, NULL) == invalid);
}

static void test_outline_square(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    uint32_t count = OUTLINE_COUNT_SENTINEL;
    CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, UINT32_MAX, NULL, 0, &count, NULL) == RBT_RESULT_OK);
    CHECK(count == 6);
    const uint32_t capacities[2] = {6, 100};
    for (int i = 0; i < 2; i++)
    {
        RBTTEXT_OUTLINE_SEGMENT segments[101];
        mark_segments(segments, 101);
        count = OUTLINE_COUNT_SENTINEL;
        RBTTEXT_ERROR error;
        CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, UINT32_MAX, segments, capacities[i], &count, &error) ==
              RBT_RESULT_OK);
        CHECK(error.message[0] == '\0');
        if (count <= 100)
        {
            expect_segments(segments, count, square_segments, 6, __LINE__);
            CHECK(segments_marked(segments + count, 101 - count));
        }
    }
}

static void test_outline_quadratic(void)
{
    rbttext_face e = edges_face();
    if (!e)
        return;
    static const RBTTEXT_OUTLINE_SEGMENT quad[3] = {OUTLINE_MOVE(64, 0), OUTLINE_QUAD(256, 384, 64, 0), OUTLINE_CLOSE};
    static const RBTTEXT_OUTLINE_SEGMENT tear[4] = {OUTLINE_MOVE(64, 0), OUTLINE_QUAD(256, 384, 448, 0),
                                                    OUTLINE_LINE(64, 0), OUTLINE_CLOSE};
    uint32_t count = take_outline(e, E_QUAD, outline_a, __LINE__);
    expect_segments(outline_a, count, quad, 3, __LINE__);
    count = take_outline(e, E_TEAR, outline_a, __LINE__);
    expect_segments(outline_a, count, tear, 4, __LINE__);

    // A point TrueType implies halfway between two off-curve ones, and none
    // finer than a half.
    rbttext_face v = open_data_face("rbttext_variable_abc.ttf");
    if (!v)
        return;
    count = take_outline(v, glyph_of(v, 0x61), outline_a, __LINE__);
    uint32_t halves = 0, finer = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        const float values[2] = {outline_a[i].x, outline_a[i].y};
        for (int k = 0; k < 2; k++)
        {
            const float twice = values[k] * 2.0f;
            if (twice != floorf(twice))
                finer++;
            else if (values[k] != floorf(values[k]))
                halves++;
        }
    }
    CHECK(halves > 0);
    CHECK(finer == 0);
}

static void test_outline_cubic(void)
{
    static const RBTTEXT_OUTLINE_SEGMENT square[6] = {OUTLINE_MOVE(64, 0),     OUTLINE_LINE(448, 0),
                                                      OUTLINE_LINE(448, 384), OUTLINE_LINE(64, 384),
                                                      OUTLINE_LINE(64, 0),    OUTLINE_CLOSE};
    static const RBTTEXT_OUTLINE_SEGMENT o[12] = {OUTLINE_MOVE(256, 0),
                                                  OUTLINE_CUBIC(400, 0, 448, 100, 448, 192),
                                                  OUTLINE_CUBIC(448, 300, 400, 384, 256, 384),
                                                  OUTLINE_CUBIC(100, 384, 64, 300, 64, 192),
                                                  OUTLINE_CUBIC(64, 100, 100, 0, 256, 0),
                                                  OUTLINE_CLOSE,
                                                  OUTLINE_MOVE(256, 64),
                                                  OUTLINE_CUBIC(150, 64, 128, 120, 128, 192),
                                                  OUTLINE_CUBIC(128, 260, 150, 320, 256, 320),
                                                  OUTLINE_CUBIC(360, 320, 384, 260, 384, 192),
                                                  OUTLINE_CUBIC(384, 120, 360, 64, 256, 64),
                                                  OUTLINE_CLOSE};
    static const char *const names[2] = {"rbttext_test_cff.otf", "rbttext_test_cff2.otf"};
    for (int i = 0; i < 2; i++)
    {
        rbttext_face face = open_data_face(names[i]);
        if (!face)
            continue;
        uint32_t count = take_outline(face, glyph_of(face, 0x61), outline_a, __LINE__);
        expect_segments(outline_a, count, square, 6, __LINE__);
        if (count == 6)
            CHECK(contour_turn(outline_a, 0) > 0.0);
        count = take_outline(face, glyph_of(face, 0x6F), outline_a, __LINE__);
        expect_segments(outline_a, count, o, 12, __LINE__);
        if (count == 12)
        {
            CHECK(contour_turn(outline_a, 0) > 0.0); // the outer contour, counter-clockwise
            CHECK(contour_turn(outline_a, 6) < 0.0);
        }
    }
    // TrueType's outer contour the other way.
    CHECK(contour_turn(square_segments, 0) < 0.0);
}

static void test_outline_variable(void)
{
    const RBTTEXT_VARIATION weight = {0x77676874u, 432.7f};
    rbttext_face plain = open_data_face("rbttext_variable_abc.ttf");
    rbttext_face varied = open_data_face_at("rbttext_variable_abc.ttf", &weight);
    if (!plain || !varied)
        return;
    const uint32_t glyph = glyph_of(varied, 0x61);
    const uint32_t plain_count = take_outline(plain, glyph, outline_b, __LINE__);
    const uint32_t count = take_outline(varied, glyph, outline_a, __LINE__);
    uint32_t finer = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        const float twice = outline_a[i].x * 2.0f;
        if (twice != floorf(twice))
            finer++;
    }
    CHECK(finer > 0); // the deltas' fractions, unrounded
    CHECK(count == plain_count); // the same points, moved
    if (count == plain_count)
        CHECK(count == 0 || memcmp(outline_a, outline_b, count * sizeof(outline_a[0])) != 0);
}

static void test_outline_empty(void)
{
    rbttext_face a = open_face(&font_a, 0);
    rbttext_face cff = open_data_face("rbttext_test_cff.otf");
    rbttext_face cff2 = open_data_face("rbttext_test_cff2.otf");
    if (!a || !cff || !cff2)
        return;
    expect_empty_outline(a, A_SPACE, __LINE__);
    expect_empty_outline(cff, 0, __LINE__); // its .notdef draws nothing
    expect_empty_outline(cff, glyph_of(cff, 0x20), __LINE__);
    expect_empty_outline(cff2, 0, __LINE__);
    expect_empty_outline(cff2, glyph_of(cff2, 0x20), __LINE__);
    // Empty by design, told from a glyph that draws.
    CHECK(take_outline(a, A_LOWER_A, outline_a, __LINE__) == 6);
}

static void test_outline_colour(void)
{
    rbttext_face color = open_data_face("rbttext_test_color.ttf");
    rbttext_face cbdt = open_data_face("rbttext_test_cbdt.ttf");
    if (!color || !cbdt)
        return;
    static const char none[] = "acde"; // COLR version 0, CBDT, COLR version 1, sbix
    for (int i = 0; i < 4; i++)
        expect_no_outline(color, glyph_of(color, (uint32_t)none[i]), 6, RBT_RESULT_UNSUPPORTED, 0, "bitmap or colour",
                          __LINE__);
    const uint32_t count = take_outline(color, glyph_of(color, 'b'), outline_a, __LINE__);
    expect_segments(outline_a, count, square_segments, 6, __LINE__);
    expect_empty_outline(color, glyph_of(color, 'f'), __LINE__); // no PNG: not told from a space
    expect_empty_outline(color, 0, __LINE__);
    // No outline table: every glyph, the space too.
    expect_no_outline(cbdt, glyph_of(cbdt, 'c'), 6, RBT_RESULT_UNSUPPORTED, 0, "no outlines", __LINE__);
    expect_no_outline(cbdt, glyph_of(cbdt, ' '), 6, RBT_RESULT_UNSUPPORTED, 0, "no outlines", __LINE__);
}

// Font A with the end of 'a''s glyf data at [bytes] past its start (its
// next loca offset; loca is long here).
static void cut_glyph(Bytes *out, uint32_t bytes)
{
    *out = font_a;
    const uint32_t record = find_record(out, 0, "loca");
    CHECK(record != 0);
    if (!record)
        return;
    const uint32_t loca = get32(out, record + 8);
    set32(out, loca + (A_LOWER_A + 1) * 4, get32(out, loca + A_LOWER_A * 4) + bytes);
}

static void test_outline_failed(void)
{
    static Bytes cut;
    // Past the header (10 bytes), the contour's end, the instructions' size
    // and the flags (8 bytes), into the coordinates.
    cut_glyph(&cut, 20);
    rbttext_face face = open_face(&cut, 0);
    if (face)
    {
        expect_no_outline(face, A_LOWER_A, 6, RBT_RESULT_TEXT_NOT_A_FONT, 0, "can't be read", __LINE__);
        CHECK(take_outline(face, A_LOWER_F, outline_a, __LINE__) == 6); // the others as they were
    }
    cut_glyph(&cut, 8); // inside its header: HarfBuzz draws it as empty
    static Bytes header;
    header = cut;
    face = open_face(&header, 0);
    if (face)
        expect_empty_outline(face, A_LOWER_A, __LINE__);

    // The CFF square's charstring: its rmoveto (21, after 64 and 0) made a
    // callsubr (10) of a subroutine the font doesn't have.
    size_t size = 0;
    uint8_t *cff = read_data("rbttext_test_cff.otf", &size);
    CHECK(cff != NULL);
    if (!cff)
        return;
    static const uint8_t square_start[4] = {139 + 64, 22, 0xF8, 0x14}; // 64 hmoveto 384
    uint32_t broken = 0;
    for (size_t i = 0; i + sizeof(square_start) <= size; i++)
    {
        if (memcmp(cff + i, square_start, sizeof(square_start)) == 0)
        {
            cff[i + 1] = 10; // callsubr, and the font has none
            broken++;
        }
    }
    CHECK(broken == 1);
    static Bytes broken_cff;
    memset(&broken_cff, 0, sizeof(broken_cff));
    CHECK(size <= sizeof(broken_cff.data));
    if (size <= sizeof(broken_cff.data))
    {
        memcpy(broken_cff.data, cff, size);
        broken_cff.size = (uint32_t)size;
    }
    free(cff);
    face = open_face(&broken_cff, 0);
    if (face)
        expect_no_outline(face, glyph_of(face, 0x61), 6, RBT_RESULT_TEXT_NOT_A_FONT, 0, "can't be read", __LINE__);
}

static void test_outline_budget(void)
{
    rbttext_face face = open_data_face("rbttext_varc_budget.ttf");
    if (!face)
        return;
    const uint32_t glyph = glyph_of(face, 0x61);
    expect_no_outline(face, glyph, 1u << 18, RBT_RESULT_LIMIT, 0, "work budget", __LINE__);
    // Generation draws what HarfBuzz gave before the budget ran out.
    RBTTEXT_ERROR error;
    CHECK(size_pass(face, glyph, 1u << 18, &error) == RBT_RESULT_OK);
}

static void test_outline_cap(void)
{
    rbttext_face a = open_face(&font_a, 0);
    rbttext_face e = edges_face();
    if (!a || !e)
        return;
    expect_no_outline(a, A_LOWER_A, 5, RBT_RESULT_LIMIT, UINT32_MAX,
                      "glyph 2's outline is over max_segments of 5 segments", __LINE__);
    expect_no_outline(a, A_LOWER_A, 1, RBT_RESULT_LIMIT, UINT32_MAX,
                      "glyph 2's outline is over max_segments of 1 segments", __LINE__);
    RBTTEXT_OUTLINE_SEGMENT segments[6];
    uint32_t count = OUTLINE_COUNT_SENTINEL;
    CHECK(rbttext_face_get_glyph_outline(a, A_LOWER_A, 6, segments, 6, &count, NULL) == RBT_RESULT_OK);
    CHECK(count == 6);
    // Each of the 5,000 one-point contours is drawn as a line of no length,
    // kept as the font's (its edges, which the atlas drops, are none); then
    // the square.
    const uint32_t kept = 3 * E_EMPTY_CONTOURS;
    expect_no_outline(e, E_EMPTY_SQUARE, kept + 5, RBT_RESULT_LIMIT, UINT32_MAX,
                      "glyph 6's outline is over max_segments of 15005 segments", __LINE__);
    count = OUTLINE_COUNT_SENTINEL;
    CHECK(rbttext_face_get_glyph_outline(e, E_EMPTY_SQUARE, kept + 6, outline_a, kept + 6, &count, NULL) ==
          RBT_RESULT_OK);
    CHECK(count == kept + 6);
    if (count == kept + 6)
    {
        static const RBTTEXT_OUTLINE_SEGMENT point_segments[3] = {
            {RBTTEXT_OUTLINE_SEGMENT_KIND_MOVE, 0, 0, 0, 0, 256, 192},
            {RBTTEXT_OUTLINE_SEGMENT_KIND_LINE, 0, 0, 0, 0, 256, 192},
            {RBTTEXT_OUTLINE_SEGMENT_KIND_CLOSE, 0, 0, 0, 0, 0, 0},
        };
        expect_segments(outline_a, 3, point_segments, 3, __LINE__);
        expect_segments(outline_a + kept, 6, square_segments, 6, __LINE__);
    }
}

static void test_outline_capacity(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    expect_outline_refused(a, A_LOWER_A, 6, 5, RBT_RESULT_LIMIT, 6, "capacity of 5", __LINE__);
    expect_outline_refused(a, A_LOWER_A, UINT32_MAX, 1, RBT_RESULT_LIMIT, 6, "capacity of 1", __LINE__);
    // The cap first.
    expect_outline_refused(a, A_LOWER_A, 5, 5, RBT_RESULT_LIMIT, UINT32_MAX, "max_segments of 5", __LINE__);
}

static void test_outline_not_finite(void)
{
    rbttext_face face = open_data_face("rbttext_varc_huge.ttf");
    if (!face)
        return;
    const uint32_t glyph = glyph_of(face, 0x61);
    expect_no_outline(face, glyph, 64, RBT_RESULT_TEXT_NOT_A_FONT, 0, "finite", __LINE__);
    // Over the cap first: its count is under 64 and over 1.
    expect_no_outline(face, glyph, 1, RBT_RESULT_LIMIT, UINT32_MAX, "max_segments of 1", __LINE__);
    // Generation's answer to the same glyph, as it stands (card A114).
    RBTTEXT_ERROR error;
    CHECK(size_pass(face, glyph, 64, &error) == RBT_RESULT_INVALID_ARGUMENT);
    CHECK(strstr(error.message, "pixels_per_em") != NULL);
}

// Every glyph of [face] but [skipped]: count then fill alike, twice the
// same bytes, each contour closed exactly, and generation OK at three times
// its segments. Returns how many were OK.
static uint32_t check_every_outline(rbttext_face face, uint32_t skipped, bool edges)
{
    uint32_t taken = 0;
    const uint32_t glyph_count = glyph_count_of(face);
    for (uint32_t g = 0; g < glyph_count; g++)
    {
        if (g == skipped)
            continue;
        uint32_t counted = OUTLINE_COUNT_SENTINEL;
        RBT_RESULT result =
            rbttext_face_get_glyph_outline(face, g, OUTLINE_TEST_SEGMENTS, NULL, 0, &counted, NULL);
        if (result == RBT_RESULT_UNSUPPORTED)
            continue; // the colour fonts'
        const uint32_t count = take_outline(face, g, outline_a, __LINE__);
        const uint32_t again = take_outline(face, g, outline_b, __LINE__);
        CHECK(count == counted);
        CHECK(again == count);
        CHECK(memcmp(outline_a, outline_b, count * sizeof(outline_a[0])) == 0);
        uint32_t drawn = 0;
        CHECK(well_formed(outline_a, count, &drawn));
        if (count)
            taken++;
        if (!edges)
            continue;
        RBTTEXT_ERROR error;
        CHECK(size_pass(face, g, drawn ? 3 * drawn : 1, &error) == RBT_RESULT_OK);
        if (count)
            CHECK(size_pass(face, g, 3 * count, &error) == RBT_RESULT_OK);
    }
    return taken;
}

static void every_outline(bool edges)
{
    static const struct
    {
        const char *name;
        uint32_t skipped_codepoint; // the VARC glyph too large to fill, refused or not finite; 0 for none
        uint32_t taken;             // the glyphs that draw
    } fonts[] = {
        {"rbttext_test_a.ttf", 0, 8},         {"rbttext_test_b.ttf", 0, 6},     {"rbttext_test_edges.ttf", 0, 7},
        {"rbttext_variable_abc.ttf", 0, 3},   {"rbttext_test_cff.otf", 0, 2},   {"rbttext_test_cff2.otf", 0, 2},
        {"rbttext_test_color.ttf", 0, 2},     {"rbttext_test_cbdt.ttf", 0, 0},  {"rbttext_varc_edges.ttf", 0x61, 1},
    };
    for (size_t i = 0; i < sizeof(fonts) / sizeof(fonts[0]); i++)
    {
        rbttext_face face = open_data_face(fonts[i].name);
        if (!face)
            continue;
        const uint32_t skipped = fonts[i].skipped_codepoint ? glyph_of(face, fonts[i].skipped_codepoint) : UINT32_MAX;
        const uint32_t taken = check_every_outline(face, skipped, edges);
        if (taken != fonts[i].taken)
        {
            printf("FAIL %s: %s: expected %u glyphs that draw, got %u\n", current_test, fonts[i].name, fonts[i].taken,
                   taken);
            failures++;
        }
    }
    // The variable font between its masters.
    const RBTTEXT_VARIATION weight = {0x77676874u, 637.0f};
    rbttext_face varied = open_data_face_at("rbttext_variable_abc.ttf", &weight);
    if (varied)
        CHECK(check_every_outline(varied, UINT32_MAX, edges) >= 3);
    // The budget font's leaf, 300 components of nothing and a square.
    rbttext_face budget = open_data_face("rbttext_varc_budget.ttf");
    if (budget)
    {
        const uint32_t count = take_outline(budget, 3, outline_a, __LINE__);
        expect_segments(outline_a, count, square_segments, 6, __LINE__);
    }
}

static void test_outline_closed(void)
{
    every_outline(false);
    // The 4,000 leaves of 1,000 edges, only counted.
    rbttext_face varc = open_data_face("rbttext_varc_edges.ttf");
    if (!varc)
        return;
    uint32_t count = OUTLINE_COUNT_SENTINEL;
    CHECK(rbttext_face_get_glyph_outline(varc, glyph_of(varc, 0x61), UINT32_MAX, NULL, 0, &count, NULL) ==
          RBT_RESULT_OK);
    CHECK(count == 4008000);
}

static void test_outline_edges(void)
{
    every_outline(true);
}

// ---- A face's subset (card A112) ----------------------------------------------------

// The output's size sentinel, and the byte a buffer is filled with to show
// it untouched.
#define SUBSET_SIZE_SENTINEL 0xA5A5A5A5A5A5A5A5ull
#define SUBSET_MARK 0xA5

// Bytes in tracked memory: a data font, a rewritten font or a subset.
typedef struct Blob
{
    uint8_t *data;
    uint64_t size;
} Blob;

static SfntBytes sfnt_of(Blob b)
{
    SfntBytes s = {b.data, b.size};
    return s;
}

static SfntBytes sfnt_of_bytes(const Bytes *b)
{
    SfntBytes s = {b->data, b->size};
    return s;
}

static Blob blob_of_data(const char *name)
{
    Blob b = {NULL, 0};
    size_t size = 0;
    uint8_t *font = read_data(name, &size);
    CHECK(font != NULL);
    if (!font)
        return b;
    b.data = (uint8_t *)track_memory(size);
    CHECK(b.data != NULL);
    if (b.data)
    {
        memcpy(b.data, font, size);
        b.size = size;
    }
    free(font);
    return b;
}

static void w16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void w32(uint8_t *p, uint32_t v)
{
    w16(p, v >> 16);
    w16(p + 2, v);
}

// One table of a rewrite: [tag]'s bytes replaced by (or added as) [data],
// or the table removed.
typedef struct TableEdit
{
    const char *tag;
    const uint8_t *data;
    uint32_t size;
    bool remove;
} TableEdit;

#define REWRITE_MAX_TABLES 64

// [src], a plain sfnt, with each edit made, its directory sorted by tag and
// its checksums and head's checkSumAdjustment made again, in tracked memory;
// empty with a failure.
static Blob rewrite_sfnt(SfntBytes src, const TableEdit *edits, int edit_count)
{
    Blob out = {NULL, 0};
    uint32_t tags[REWRITE_MAX_TABLES];
    const uint8_t *datas[REWRITE_MAX_TABLES];
    uint32_t sizes[REWRITE_MAX_TABLES];
    int n = 0;
    const uint32_t count = sfnt_table_count(src);
    for (uint32_t i = 0; i < count; i++)
    {
        uint32_t tag, offset, length;
        CHECK(sfnt_table_at(src, i, &tag, &offset, &length));
        bool edited = false;
        for (int e = 0; e < edit_count; e++)
            edited = edited || sfnt_tag(edits[e].tag) == tag;
        if (edited)
            continue;
        CHECK(n < REWRITE_MAX_TABLES);
        if (n == REWRITE_MAX_TABLES)
            return out;
        tags[n] = tag;
        datas[n] = src.data + offset;
        sizes[n++] = length;
    }
    for (int e = 0; e < edit_count; e++)
    {
        if (edits[e].remove)
            continue;
        CHECK(n < REWRITE_MAX_TABLES);
        if (n == REWRITE_MAX_TABLES)
            return out;
        tags[n] = sfnt_tag(edits[e].tag);
        datas[n] = edits[e].data;
        sizes[n++] = edits[e].size;
    }
    for (int i = 1; i < n; i++)
    {
        for (int j = i; j > 0 && tags[j - 1] > tags[j]; j--)
        {
            uint32_t t = tags[j - 1];
            tags[j - 1] = tags[j];
            tags[j] = t;
            const uint8_t *d = datas[j - 1];
            datas[j - 1] = datas[j];
            datas[j] = d;
            uint32_t s = sizes[j - 1];
            sizes[j - 1] = sizes[j];
            sizes[j] = s;
        }
    }
    uint64_t total = 12 + 16 * (uint64_t)n;
    for (int i = 0; i < n; i++)
        total += ((uint64_t)sizes[i] + 3) & ~(uint64_t)3;
    out.data = (uint8_t *)track_memory((size_t)total);
    CHECK(out.data != NULL);
    if (!out.data)
        return out;
    out.size = total;
    memcpy(out.data, src.data, 4); // the sfnt version
    uint32_t search = 1, selector = 0;
    while (search * 2 <= (uint32_t)n)
    {
        search *= 2;
        selector++;
    }
    w16(out.data + 4, (uint32_t)n);
    w16(out.data + 6, search * 16);
    w16(out.data + 8, selector);
    w16(out.data + 10, (uint32_t)n * 16 - search * 16);
    uint64_t at = 12 + 16 * (uint64_t)n, head_at = 0;
    for (int i = 0; i < n; i++)
    {
        uint8_t *record = out.data + 12 + 16 * i;
        memcpy(out.data + at, datas[i], sizes[i]);
        if (tags[i] == sfnt_tag("head") && sizes[i] >= 12)
        {
            head_at = at;
            w32(out.data + at + 8, 0);
        }
        w32(record, tags[i]);
        w32(record + 4, table_checksum(out.data + at, sizes[i]));
        w32(record + 8, (uint32_t)at);
        w32(record + 12, sizes[i]);
        at += ((uint64_t)sizes[i] + 3) & ~(uint64_t)3;
    }
    if (head_at)
        w32(out.data + head_at + 8, 0xB1B0AFBAu - table_checksum(out.data, (uint32_t)out.size));
    return out;
}

// Font A's OS/2 (version 4, 96 bytes) with [version], [fs_type] and
// [length] (up to 100, past 96 zero), into [out].
static uint32_t os2_variant(uint8_t out[100], uint32_t version, uint32_t fs_type, uint32_t length)
{
    SfntBytes os2;
    memset(out, 0, 100);
    CHECK(sfnt_table(sfnt_of_bytes(&font_a), "OS/2", &os2) && os2.size == 96);
    if (os2.size == 96)
        memcpy(out, os2.data, 96);
    w16(out, version);
    w16(out + 8, fs_type);
    return length;
}

// Font A with its OS/2's fsType [fs_type].
static Blob fs_type_font(uint32_t fs_type)
{
    uint8_t os2[100];
    const TableEdit edit = {"OS/2", os2, os2_variant(os2, 4, fs_type, 96), false};
    return rewrite_sfnt(sfnt_of_bytes(&font_a), &edit, 1);
}

// Font A with an OS/2 of [version] cut to [length] bytes, its fsType [fs_type].
static Blob short_os2_font(uint32_t version, uint32_t length, uint32_t fs_type)
{
    uint8_t os2[100];
    const TableEdit edit = {"OS/2", os2, os2_variant(os2, version, fs_type, length), false};
    return rewrite_sfnt(sfnt_of_bytes(&font_a), &edit, 1);
}

// Font A with no OS/2.
static Blob no_os2_font(void)
{
    const TableEdit edit = {"OS/2", NULL, 0, true};
    return rewrite_sfnt(sfnt_of_bytes(&font_a), &edit, 1);
}

// Font A's post made version 2.5 (a byte offset a glyph), cut to 12 bytes,
// or removed.
typedef enum PostVariant
{
    POST_2_5 = 1,
    POST_12_BYTES,
    POST_NONE,
} PostVariant;

static Blob post_font(PostVariant variant)
{
    uint8_t post[48];
    SfntBytes source;
    CHECK(sfnt_table(sfnt_of_bytes(&font_a), "post", &source) && source.size == 32);
    memset(post, 0, sizeof(post));
    if (source.size == 32)
        memcpy(post, source.data, 32);
    TableEdit edit = {"post", post, 12, variant == POST_NONE};
    if (variant == POST_2_5)
    {
        // Version 2.5: numGlyphs, then each glyph's offset into the standard
        // Macintosh order, every glyph its own index.
        w32(post, 0x00025000);
        w16(post + 32, font_a_spec.glyph_count);
        edit.size = 34 + font_a_spec.glyph_count;
    }
    return rewrite_sfnt(sfnt_of_bytes(&font_a), &edit, 1);
}

// Font A's glyphs 0 and 1 its .notdef and 'a' (the square), then [levels]
// composites, each of the one before (glyph 2 of the square): the last,
// glyph levels + 1, nests [levels] levels deep, its leaf at level [levels].
// No GSUB or kern (they name font A's ids).
#define DEEP_MAX_LEVELS 65
#define A_GLYPHS_MAX 16
static Blob deep_font(uint32_t levels)
{
    const uint32_t count = levels + 2;
    static uint8_t glyf[1024 + 16 * (DEEP_MAX_LEVELS + 2)];
    static uint8_t loca[4 * (DEEP_MAX_LEVELS + 3)];
    static uint8_t hmtx[4 * (DEEP_MAX_LEVELS + 2)];
    uint8_t maxp[32], hhea[36];
    Blob none = {NULL, 0};
    CHECK(levels <= DEEP_MAX_LEVELS);
    if (levels > DEEP_MAX_LEVELS)
        return none;
    const SfntBytes a = sfnt_of_bytes(&font_a);
    SfntBytes notdef, square, maxp_a, hhea_a;
    CHECK(sfnt_glyph(a, A_NOTDEF, &notdef) && sfnt_glyph(a, A_LOWER_A, &square));
    CHECK(sfnt_table(a, "maxp", &maxp_a) && maxp_a.size == 32 && sfnt_table(a, "hhea", &hhea_a) && hhea_a.size == 36);
    if (notdef.size + square.size > 1024 || maxp_a.size != 32 || hhea_a.size != 36)
        return none;
    uint32_t at = 0;
    w32(loca, 0);
    memcpy(glyf, notdef.data, notdef.size);
    at += (uint32_t)notdef.size;
    w32(loca + 4, at);
    memcpy(glyf + at, square.data, square.size);
    at += (uint32_t)square.size;
    for (uint32_t g = 2; g < count; g++)
    {
        w32(loca + 4 * g, at);
        uint8_t *c = glyf + at;
        w16(c, 0xFFFF); // a composite
        w16(c + 2, 64);
        w16(c + 4, 0);
        w16(c + 6, 448);
        w16(c + 8, 384);
        w16(c + 10, 0x0002); // ARGS_ARE_XY_VALUES, byte arguments, the last record
        w16(c + 12, g - 1);
        c[14] = 0;
        c[15] = 0;
        at += 16;
    }
    w32(loca + 4 * count, at);
    for (uint32_t g = 0; g < count; g++)
    {
        w16(hmtx + 4 * g, 512);
        w16(hmtx + 4 * g + 2, 64);
    }
    memcpy(maxp, maxp_a.data, 32);
    w16(maxp + 4, count);
    memcpy(hhea, hhea_a.data, 36);
    w16(hhea + 34, count);
    const TableEdit edits[7] = {
        {"glyf", glyf, at, false},          {"loca", loca, 4 * (count + 1), false}, {"hmtx", hmtx, 4 * count, false},
        {"maxp", maxp, 32, false},          {"hhea", hhea, 36, false},              {"GSUB", NULL, 0, true},
        {"kern", NULL, 0, true},
    };
    return rewrite_sfnt(a, edits, 7);
}

// Font A with 'a' a square whose flags are [lead] single ones, then one
// repeated [repeat] times: past the last point where lead + 1 + repeat is
// over 4. Every delta is in 16 bits. No GSUB or kern, as above.
static Blob flag_repeat_font(uint32_t lead, uint32_t repeat)
{
    static const int16_t deltas[8] = {64, 384, 0, -384, 0, 0, 384, 0}; // x, then y
    static uint8_t glyf[2048];
    uint8_t square[40], loca[4 * (A_GLYPHS_MAX + 1)];
    Blob none = {NULL, 0};
    w16(square, 1); // one contour
    w16(square + 2, 64);
    w16(square + 4, 0);
    w16(square + 6, 448);
    w16(square + 8, 384);
    w16(square + 10, 3); // its last point
    w16(square + 12, 0); // no instructions
    uint32_t n = 14;
    CHECK(lead < 4 && repeat < 256);
    if (lead >= 4 || repeat >= 256)
        return none;
    for (uint32_t i = 0; i < lead; i++)
        square[n++] = 0x01; // on the curve
    square[n++] = 0x01 | 0x08;
    square[n++] = (uint8_t)repeat;
    for (int i = 0; i < 8; i++, n += 2)
        w16(square + n, (uint16_t)deltas[i]);
    while (n % 4)
        square[n++] = 0;

    const SfntBytes a = sfnt_of_bytes(&font_a);
    const uint32_t count = sfnt_glyph_count(a);
    CHECK(count <= A_GLYPHS_MAX);
    if (count > A_GLYPHS_MAX)
        return none;
    uint32_t at = 0;
    for (uint32_t g = 0; g < count; g++)
    {
        SfntBytes glyph;
        CHECK(sfnt_glyph(a, g, &glyph));
        if (g == A_LOWER_A)
        {
            glyph.data = square;
            glyph.size = n;
        }
        w32(loca + 4 * g, at);
        CHECK(at + glyph.size <= sizeof(glyf));
        if (at + glyph.size > sizeof(glyf))
            return none;
        if (glyph.size)
            memcpy(glyf + at, glyph.data, glyph.size);
        at += (uint32_t)glyph.size;
    }
    w32(loca + 4 * count, at);
    const TableEdit edits[4] = {
        {"glyf", glyf, at, false},
        {"loca", loca, 4 * (count + 1), false},
        {"GSUB", NULL, 0, true},
        {"kern", NULL, 0, true},
    };
    return rewrite_sfnt(a, edits, 4);
}

// [font] with its OS/2's fsType set to [fs_type]; [font] must have an OS/2.
static Blob with_fs_type(Blob font, uint32_t fs_type)
{
    static uint8_t os2[128];
    SfntBytes t;
    Blob none = {NULL, 0};
    CHECK(sfnt_table(sfnt_of(font), "OS/2", &t) && t.size >= 10 && t.size <= sizeof(os2));
    if (t.size < 10 || t.size > sizeof(os2))
        return none;
    memcpy(os2, t.data, t.size);
    w16(os2 + 8, fs_type);
    const TableEdit edit = {"OS/2", os2, (uint32_t)t.size, false};
    return rewrite_sfnt(sfnt_of(font), &edit, 1);
}

static rbttext_face open_blob_face(Blob b, uint32_t index)
{
    if (!b.data)
        return NULL;
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = b.data;
    desc.data_size = b.size;
    desc.collection_index = index;
    desc.copy_data = true;
    loose_caps(&desc);
    rbttext_face face = NULL;
    RBTTEXT_ERROR error;
    RBT_RESULT result = rbttext_face_create(&desc, &face, &error);
    CHECK(result == RBT_RESULT_OK);
    if (result != RBT_RESULT_OK)
        printf("  %s\n", error.message);
    track_face(face);
    return face;
}

static bool all_marked(const uint8_t *bytes, size_t size)
{
    for (size_t i = 0; i < size; i++)
    {
        if (bytes[i] != SUBSET_MARK)
            return false;
    }
    return true;
}

// One call that must be refused as [expected], out_size left at
// [expected_size], a marked buffer of [capacity] bytes (at most 64 KiB)
// untouched and the message holding [needle]. False when pending.
static bool expect_subset_refused(rbttext_face face, const uint32_t *glyphs, uint32_t count, uint64_t max_size,
                                  uint64_t capacity, RBT_RESULT expected, uint64_t expected_size, const char *needle,
                                  int line)
{
    static uint8_t buffer[65536];
    memset(buffer, SUBSET_MARK, sizeof(buffer));
    uint64_t size = SUBSET_SIZE_SENTINEL;
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    const RBT_RESULT result = rbttext_face_write_subset(face, glyphs, count, max_size, capacity ? buffer : NULL,
                                                        capacity, &size, &error);
    if (!built(result, line))
        return false;
    if (result != expected || size != expected_size || !all_marked(buffer, sizeof(buffer)) ||
        strstr(error.message, needle) == NULL)
    {
        printf("FAIL %s (%s:%d): expected %d, size %llu, \"%s\"; got %d, size %llu, \"%s\"%s\n", current_test,
               __FILE__, line, (int)expected, (unsigned long long)expected_size, needle, (int)result,
               (unsigned long long)size, error.message, all_marked(buffer, sizeof(buffer)) ? "" : ", the buffer written");
        failures++;
    }
    return true;
}

// The subset of [glyphs], its size asked first, then written into a buffer
// of exactly that size, in tracked memory; empty when pending or failed.
static Blob take_subset(rbttext_face face, const uint32_t *glyphs, uint32_t count, int line)
{
    Blob out = {NULL, 0};
    uint64_t size = SUBSET_SIZE_SENTINEL, written = SUBSET_SIZE_SENTINEL;
    RBTTEXT_ERROR error;
    error.message[0] = '\0';
    RBT_RESULT result = rbttext_face_write_subset(face, glyphs, count, UINT64_MAX, NULL, 0, &size, &error);
    if (!built(result, line))
        return out;
    if (result != RBT_RESULT_OK || size == 0 || size > (1u << 30))
    {
        printf("FAIL %s (%s:%d): the subset's size: result %d, size %llu, \"%s\"\n", current_test, __FILE__, line,
               (int)result, (unsigned long long)size, error.message);
        failures++;
        return out;
    }
    uint8_t *data = (uint8_t *)track_memory((size_t)size + 16);
    CHECK(data != NULL);
    if (!data)
        return out;
    memset(data, SUBSET_MARK, (size_t)size + 16);
    result = rbttext_face_write_subset(face, glyphs, count, UINT64_MAX, data, size, &written, &error);
    if (result != RBT_RESULT_OK || written != size || error.message[0] != '\0' || !all_marked(data + size, 16))
    {
        printf("FAIL %s (%s:%d): the subset: result %d, size %llu then %llu, \"%s\"\n", current_test, __FILE__, line,
               (int)result, (unsigned long long)size, (unsigned long long)written, error.message);
        failures++;
        return out;
    }
    out.data = data;
    out.size = size;
    return out;
}

static bool same_blob(Blob a, Blob b)
{
    return a.data && b.data && a.size == b.size && memcmp(a.data, b.data, (size_t)a.size) == 0;
}

// The directory's tags are exactly [tags], in order.
static void expect_tables(Blob font, const char *const *tags, uint32_t count, int line)
{
    const SfntBytes s = sfnt_of(font);
    bool same = sfnt_table_count(s) == count;
    for (uint32_t i = 0; same && i < count; i++)
    {
        uint32_t tag, offset, length;
        same = sfnt_table_at(s, i, &tag, &offset, &length) && tag == sfnt_tag(tags[i]);
    }
    if (!same)
    {
        printf("FAIL %s (%s:%d): the subset's tables:", current_test, __FILE__, line);
        for (uint32_t i = 0; i < sfnt_table_count(s); i++)
        {
            uint32_t tag = 0, offset, length;
            sfnt_table_at(s, i, &tag, &offset, &length);
            printf(" %c%c%c%c", (char)(tag >> 24), (char)(tag >> 16), (char)(tag >> 8), (char)tag);
        }
        printf("\n");
        failures++;
    }
}

static const char *const glyf_tables[8] = {"OS/2", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "post"};
static const char *const cff_tables[7] = {"CFF ", "OS/2", "head", "hhea", "hmtx", "maxp", "post"};

// The output's post: 32 bytes, version 3, the source's bytes 4 to 15, the
// memory fields 0.
static void expect_post(Blob out, SfntBytes source, int line)
{
    SfntBytes post, from;
    const bool has = sfnt_table(sfnt_of(out), "post", &post);
    CHECK(sfnt_table(source, "post", &from) && from.size >= 16);
    static const uint8_t zero[16] = {0};
    static const uint8_t version3[4] = {0, 3, 0, 0};
    if (!has || post.size != 32 || memcmp(post.data, version3, 4) != 0 || from.size < 16 ||
        memcmp(post.data + 4, from.data + 4, 12) != 0 || memcmp(post.data + 16, zero, 16) != 0)
    {
        printf("FAIL %s (%s:%d): the subset's post (%s, %llu bytes)\n", current_test, __FILE__, line,
               has ? "present" : "missing", (unsigned long long)post.size);
        failures++;
    }
}

// The output reopened, with each of [kept] drawn as the source draws it
// and every other id below the count empty with advance 0 (glyf: no bytes).
static rbttext_face expect_same_glyphs(rbttext_face source, Blob out, const uint32_t *kept, uint32_t kept_count,
                                       int line)
{
    rbttext_face face = open_blob_face(out, 0);
    if (!face)
        return NULL;
    uint32_t highest = 0;
    for (uint32_t i = 0; i < kept_count; i++)
        highest = kept[i] > highest ? kept[i] : highest;
    const uint32_t count = glyph_count_of(face);
    CHECK(count == highest + 1);
    CHECK(sfnt_glyph_count(sfnt_of(out)) == count);
    for (uint32_t i = 0; i < kept_count; i++)
    {
        const uint32_t from = take_outline(source, kept[i], outline_a, line);
        const uint32_t to = take_outline(face, kept[i], outline_b, line);
        expect_segments(outline_b, to, outline_a, from, line);
    }
    SfntBytes glyf;
    const bool is_glyf = sfnt_table(sfnt_of(out), "glyf", &glyf);
    for (uint32_t g = 1; g < count; g++)
    {
        bool is_kept = false;
        for (uint32_t i = 0; i < kept_count; i++)
            is_kept = is_kept || kept[i] == g;
        if (is_kept)
            continue;
        uint32_t advance = 1;
        CHECK(sfnt_advance(sfnt_of(out), g, &advance) && advance == 0);
        expect_empty_outline(face, g, line);
        if (is_glyf)
        {
            SfntBytes bytes;
            CHECK(sfnt_glyph(sfnt_of(out), g, &bytes) && bytes.size == 0);
        }
    }
    return face;
}

// No glyph of the output's glyf has instructions or names an id at or past
// the glyph count, maxp's hint fields are 0.
static void expect_no_hinting(Blob out, int line)
{
    const SfntBytes s = sfnt_of(out);
    const uint32_t count = sfnt_glyph_count(s);
    bool ok = sfnt_maxp_hint_sum(s) == 0;
    for (uint32_t g = 0; ok && g < count; g++)
    {
        SfntBytes bytes;
        SfntGlyphInfo info;
        ok = sfnt_glyph(s, g, &bytes) && sfnt_glyph_info(bytes, &info) && info.instruction_length == 0 &&
             !info.any_instructions_flag;
        for (uint32_t c = 0; ok && c < info.component_count && c < 64; c++)
            ok = info.components[c] < count;
        if (ok && info.contours < 0) // padding to 4 at most
            ok = bytes.size >= info.records_end && bytes.size - info.records_end < 4;
    }
    if (!ok)
    {
        printf("FAIL %s (%s:%d): the subset keeps hinting, a byte past a composite's records or an id past its count\n",
               current_test, __FILE__, line);
        failures++;
    }
}

static void test_subset_arguments(void)
{
    rbttext_face a = open_face(&font_a, 0);
    RBTTEXT_STROKE_FACE_DESC sd = stroke_desc();
    rbttext_face stroke = NULL;
    CHECK(rbttext_face_create_stroke(&sd, &stroke, NULL) == RBT_RESULT_OK);
    track_face(stroke);
    if (!a || !stroke)
        return;
    const RBT_RESULT invalid = RBT_RESULT_INVALID_ARGUMENT;
    const uint32_t glyphs[2] = {A_LOWER_A, A_UPPER_A};
    if (!expect_subset_refused(NULL, glyphs, 2, UINT64_MAX, 16, invalid, 0, "face is null", __LINE__))
        return;
    expect_subset_refused(stroke, glyphs, 2, UINT64_MAX, 16, invalid, 0, "stroke face", __LINE__);
    expect_subset_refused(a, NULL, 2, UINT64_MAX, 16, invalid, 0, "glyphs is null", __LINE__);
    expect_subset_refused(a, glyphs, 0, UINT64_MAX, 16, invalid, 0, "count is 0", __LINE__);
    expect_subset_refused(a, glyphs, 2, 0, 16, invalid, 0, "max_size is 0", __LINE__);
    // In parameter order.
    expect_subset_refused(stroke, NULL, 0, 0, 16, invalid, 0, "stroke face", __LINE__);
    expect_subset_refused(a, NULL, 0, 0, 16, invalid, 0, "glyphs is null", __LINE__);
    expect_subset_refused(a, glyphs, 0, 0, 16, invalid, 0, "count is 0", __LINE__);
    RBTTEXT_ERROR error;
    uint64_t size = SUBSET_SIZE_SENTINEL;
    CHECK(rbttext_face_write_subset(a, glyphs, 2, UINT64_MAX, NULL, 16, &size, &error) == invalid);
    CHECK(size == 0);
    CHECK(strstr(error.message, "buffer is null") != NULL);
    uint8_t marked[16];
    memset(marked, SUBSET_MARK, sizeof(marked));
    CHECK(rbttext_face_write_subset(a, glyphs, 2, UINT64_MAX, marked, sizeof(marked), NULL, &error) == invalid);
    CHECK(strstr(error.message, "out_size is null") != NULL);
    CHECK(rbttext_face_write_subset(a, glyphs, 2, 0, marked, sizeof(marked), NULL, &error) == invalid);
    CHECK(strstr(error.message, "max_size is 0") != NULL);
    CHECK(all_marked(marked, sizeof(marked)));
    // With no error to fill.
    CHECK(rbttext_face_write_subset(a, glyphs, 0, UINT64_MAX, marked, sizeof(marked), &size, NULL) == invalid);
    // An id at the count, and past it, the first one named.
    const uint32_t past[3] = {A_LOWER_A, 9, UINT32_MAX};
    expect_subset_refused(a, past, 3, UINT64_MAX, 16, RBT_RESULT_NOT_FOUND, 0, "glyph 9 (glyphs[1]) is past", __LINE__);
    expect_subset_refused(a, past + 2, 1, UINT64_MAX, 16, RBT_RESULT_NOT_FOUND, 0, "glyph 4294967295", __LINE__);
}

// The stages' order: each pair of faults gives the earlier one's result.
static void test_subset_order(void)
{
    Blob varc = blob_of_data("rbttext_varc_edges.ttf");
    rbttext_face varc_face = open_blob_face(varc, 0);
    rbttext_face varc_forbidden = open_blob_face(with_fs_type(varc, 2), 0);
    rbttext_face short_forbidden = open_blob_face(short_os2_font(0, 68, 2), 0);
    rbttext_face deep = open_blob_face(deep_font(65), 0);
    rbttext_face deep_forbidden = open_blob_face(with_fs_type(deep_font(65), 2), 0);
    rbttext_face a = open_face(&font_a, 0);
    if (!varc_face || !varc_forbidden || !short_forbidden || !deep || !deep_forbidden || !a)
        return;
    const uint32_t past = glyph_count_of(varc_face);
    if (!expect_subset_refused(varc_face, &past, 1, UINT64_MAX, 16, RBT_RESULT_NOT_FOUND, 0, "is past", __LINE__))
        return;
    const uint32_t one = 1;
    expect_subset_refused(varc_forbidden, &one, 1, UINT64_MAX, 16, RBT_RESULT_UNSUPPORTED, 0, "VARC", __LINE__);
    expect_subset_refused(short_forbidden, &one, 1, UINT64_MAX, 16, RBT_RESULT_TEXT_NOT_A_FONT, 0, "OS/2", __LINE__);
    const uint32_t top = 66;
    expect_subset_refused(deep_forbidden, &top, 1, UINT64_MAX, 16, RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN, 0, "fsType",
                          __LINE__);
    expect_subset_refused(deep, &top, 1, 1, 16, RBT_RESULT_TEXT_NOT_A_FONT, 0, "64 levels", __LINE__);
    // max_size before capacity.
    const uint32_t glyphs[2] = {A_LOWER_A, A_UPPER_A};
    Blob out = take_subset(a, glyphs, 2, __LINE__);
    if (out.data)
        expect_subset_refused(a, glyphs, 2, out.size - 1, out.size - 1, RBT_RESULT_LIMIT, UINT64_MAX, "max_size",
                              __LINE__);
}

// A static TrueType face: what is kept, what is dropped, the same bytes
// for repeats and any order.
static void test_subset_glyf(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    const uint32_t glyphs[2] = {A_UPPER_A, A_LOWER_A};
    Blob out = take_subset(a, glyphs, 2, __LINE__);
    if (!out.data)
        return;
    expect_tables(out, glyf_tables, 8, __LINE__);
    expect_post(out, sfnt_of_bytes(&font_a), __LINE__);
    expect_no_hinting(out, __LINE__);
    CHECK(expect_same_glyphs(a, out, glyphs, 2, __LINE__) != NULL);
    // .notdef empty when 0 isn't named, kept when it is.
    SfntBytes notdef;
    CHECK(sfnt_glyph(sfnt_of(out), 0, &notdef) && notdef.size == 0);
    const uint32_t with_notdef[3] = {A_UPPER_A, A_LOWER_A, A_NOTDEF};
    Blob kept = take_subset(a, with_notdef, 3, __LINE__);
    CHECK(sfnt_glyph(sfnt_of(kept), 0, &notdef) && notdef.size > 0);
    CHECK(expect_same_glyphs(a, kept, with_notdef, 3, __LINE__) != NULL);
    // OS/2: its version's length, the source's fsType, the kept glyphs'
    // characters ('A' and 'a': Basic Latin, bit 0).
    const SfntOs2 os2 = sfnt_os2(sfnt_of(out));
    CHECK(os2.present && os2.version == 4 && os2.length == 96 && os2.fs_type == 0);
    CHECK(os2.first_char == 0x41 && os2.last_char == 0x61);
    CHECK(os2.unicode_range[0] == 1 && os2.unicode_range[1] == 0 && os2.unicode_range[2] == 0 &&
          os2.unicode_range[3] == 0);
    // Repeats and order.
    const uint32_t again[5] = {A_LOWER_A, A_UPPER_A, A_LOWER_A, A_UPPER_A, A_LOWER_A};
    CHECK(same_blob(take_subset(a, again, 5, __LINE__), out));
    // Nothing of the dropped tables: the GSUB, the kern pair, the names.
    static const uint8_t liga[4] = {'l', 'i', 'g', 'a'};
    CHECK(!sfnt_contains(sfnt_of(out), liga, 4));
}

// Every fsType: forbidden, allowed and no OS/2 at all.
static void test_subset_fs_type(void)
{
    static const uint32_t forbidden[7] = {0x0002, 0x0102, 0x0104, 0x010C, 0x0200, 0x0208, 0x0100};
    static const uint32_t allowed[7] = {0, 0x0004, 0x0008, 0x0006, 0x000E, 0x00F1, 0xFC00};
    const uint32_t glyphs[1] = {A_LOWER_A};
    for (int i = 0; i < 7; i++)
    {
        rbttext_face face = open_blob_face(fs_type_font(forbidden[i]), 0);
        if (face && !expect_subset_refused(face, glyphs, 1, UINT64_MAX, 16, RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN, 0,
                                           "fsType", __LINE__))
            return;
    }
    for (int i = 0; i < 7; i++)
    {
        rbttext_face face = open_blob_face(fs_type_font(allowed[i]), 0);
        if (!face)
            continue;
        Blob out = take_subset(face, glyphs, 1, __LINE__);
        if (!out.data)
            return;
        const SfntOs2 os2 = sfnt_os2(sfnt_of(out));
        CHECK(os2.present && os2.fs_type == allowed[i]);
    }
    rbttext_face none = open_blob_face(no_os2_font(), 0);
    if (!none)
        return;
    Blob out = take_subset(none, glyphs, 1, __LINE__);
    if (!out.data)
        return;
    static const char *const no_os2_tables[7] = {"glyf", "head", "hhea", "hmtx", "loca", "maxp", "post"};
    expect_tables(out, no_os2_tables, 7, __LINE__);
}

// An OS/2 shorter than its version's length.
static void test_subset_short_os2(void)
{
    static const struct
    {
        uint32_t version, length;
    } cut[4] = {{0, 68}, {1, 78}, {2, 95}, {5, 99}};
    const uint32_t glyphs[1] = {A_LOWER_A};
    for (int i = 0; i < 4; i++)
    {
        rbttext_face face = open_blob_face(short_os2_font(cut[i].version, cut[i].length, 0), 0);
        if (face && !expect_subset_refused(face, glyphs, 1, UINT64_MAX, 16, RBT_RESULT_TEXT_NOT_A_FONT, 0, "OS/2",
                                           __LINE__))
            return;
    }
}

// post 2.5 written as version 3; one of 12 bytes, or none, gives none.
static void test_subset_post(void)
{
    const uint32_t glyphs[1] = {A_LOWER_A};
    Blob v25 = post_font(POST_2_5);
    rbttext_face face = open_blob_face(v25, 0);
    if (!face)
        return;
    Blob out = take_subset(face, glyphs, 1, __LINE__);
    if (!out.data)
        return;
    expect_post(out, sfnt_of(v25), __LINE__);
    static const char *const no_post[7] = {"OS/2", "glyf", "head", "hhea", "hmtx", "loca", "maxp"};
    for (PostVariant v = POST_12_BYTES; v <= POST_NONE; v = (PostVariant)(v + 1))
    {
        rbttext_face cut = open_blob_face(post_font(v), 0);
        if (!cut)
            continue;
        Blob o = take_subset(cut, glyphs, 1, __LINE__);
        if (o.data)
            expect_tables(o, no_post, 7, __LINE__);
    }
}

// The glyf font: composites' trailing bytes and instructions, wide2, glyph
// 0 as a component, a component past the count, every dropped table.
#define G_A 1
#define G_B 2
#define G_C 3
#define G_W 4
#define G_Z 5
#define G_X 6
static void test_subset_composites(void)
{
    Blob font = blob_of_data("rbttext_subset_glyf.ttf");
    rbttext_face face = open_blob_face(font, 0);
    if (!face)
        return;
    static const uint8_t marker[17] = {'R', 'b', 't', 'T', 'r', 'a', 'i', 'l', 'i',
                                       'n', 'g', 'M', 'a', 'r', 'k', 'e', 'r'};
    CHECK(sfnt_contains(sfnt_of(font), marker, sizeof(marker)));
    const uint32_t bc[2] = {G_B, G_C};
    Blob out = take_subset(face, bc, 2, __LINE__);
    if (!out.data)
        return;
    expect_tables(out, glyf_tables, 8, __LINE__);
    expect_no_hinting(out, __LINE__);
    CHECK(!sfnt_contains(sfnt_of(out), marker, sizeof(marker)));
    const uint32_t bca[3] = {G_A, G_B, G_C};
    CHECK(expect_same_glyphs(face, out, bca, 3, __LINE__) != NULL);
    // wide2 named alone: its 100 composites and their 2 leaves kept, no id
    // past the count.
    const uint32_t w[1] = {G_W};
    Blob wide = take_subset(face, w, 1, __LINE__);
    if (wide.data)
    {
        expect_no_hinting(wide, __LINE__);
        CHECK(sfnt_glyph_count(sfnt_of(wide)) == glyph_count_of(face));
        rbttext_face reopened = open_blob_face(wide, 0);
        if (reopened)
        {
            const uint32_t from = take_outline(face, G_W, outline_a, __LINE__);
            const uint32_t to = take_outline(reopened, G_W, outline_b, __LINE__);
            expect_segments(outline_b, to, outline_a, from, __LINE__);
            CHECK(from == 200 * 6);
        }
    }
    // Glyph 0 as a component: drawn whole.
    const uint32_t z[1] = {G_Z};
    Blob zero = take_subset(face, z, 1, __LINE__);
    if (zero.data)
    {
        SfntBytes notdef;
        CHECK(sfnt_glyph(sfnt_of(zero), 0, &notdef) && notdef.size > 0);
        rbttext_face reopened = open_blob_face(zero, 0);
        if (reopened)
        {
            const uint32_t from = take_outline(face, G_Z, outline_a, __LINE__);
            const uint32_t to = take_outline(reopened, G_Z, outline_b, __LINE__);
            expect_segments(outline_b, to, outline_a, from, __LINE__);
            CHECK(from == 12);
        }
    }
    // A component past the count.
    const uint32_t x[2] = {G_A, G_X};
    expect_subset_refused(face, x, 2, UINT64_MAX, 16, RBT_RESULT_TEXT_NOT_A_FONT, 0, "past", __LINE__);
    // Nothing of the dropped tables.
    static const uint8_t unknown[21] = {'R', 'b', 't', 'U', 'n', 'k', 'n', 'o', 'w', 'n', 'T',
                                        'a', 'b', 'l', 'e', 'M', 'a', 'r', 'k', 'e', 'r'};
    CHECK(sfnt_contains(sfnt_of(font), unknown, sizeof(unknown)));
    CHECK(!sfnt_contains(sfnt_of(out), unknown, sizeof(unknown)));
}

// A simple glyph's last flag repeated to its last point, one past it, and
// far past it: a glyph HarfBuzz draws alike each time, cutting the repeat at
// the last point, and the subset keeps it whole.
static void test_subset_flag_repeat(void)
{
    static const struct
    {
        uint32_t lead, repeat;
    } runs[3] = {{0, 3}, {1, 3}, {0, 255}};
    const uint32_t glyphs[1] = {A_LOWER_A};
    for (int i = 0; i < 3; i++)
    {
        rbttext_face face = open_blob_face(flag_repeat_font(runs[i].lead, runs[i].repeat), 0);
        if (!face)
            continue;
        CHECK(take_outline(face, A_LOWER_A, outline_a, __LINE__) == 6);
        Blob out = take_subset(face, glyphs, 1, __LINE__);
        if (!out.data)
            return;
        CHECK(expect_same_glyphs(face, out, glyphs, 1, __LINE__) != NULL);
    }
}

// 64 levels deep: kept; 65: refused.
static void test_subset_deep(void)
{
    rbttext_face deep = open_blob_face(deep_font(64), 0);
    rbttext_face deeper = open_blob_face(deep_font(65), 0);
    if (!deep || !deeper)
        return;
    const uint32_t top = 65, top_deeper = 66;
    if (!expect_subset_refused(deeper, &top_deeper, 1, UINT64_MAX, 16, RBT_RESULT_TEXT_NOT_A_FONT, 0, "64 levels",
                               __LINE__))
        return;
    Blob out = take_subset(deep, &top, 1, __LINE__);
    if (!out.data)
        return;
    expect_no_hinting(out, __LINE__);
    CHECK(sfnt_glyph_count(sfnt_of(out)) == 66);
    rbttext_face reopened = open_blob_face(out, 0);
    if (!reopened)
        return;
    const uint32_t from = take_outline(deep, top, outline_a, __LINE__);
    const uint32_t to = take_outline(reopened, top, outline_b, __LINE__);
    expect_segments(outline_b, to, outline_a, from, __LINE__);
    CHECK(from == 6);
}

// Each kept CFF glyph's width, and .notdef's, the source's (a gap's
// charstring is endchar alone: its width is its Font DICT's default).
static void expect_cff_widths(Blob source, Blob out, const uint32_t *kept, uint32_t kept_count, int line)
{
    CffFont from, to;
    const bool read = cff_font(sfnt_of(source), &from) && cff_font(sfnt_of(out), &to);
    bool same = read;
    for (uint32_t i = 0; same && i <= kept_count; i++)
    {
        const uint32_t g = i < kept_count ? kept[i] : 0;
        double a = -1, b = -2;
        same = cff_width(&from, g, &a) && cff_width(&to, g, &b) && a == b;
        if (!same)
            printf("  glyph %u's CFF width: %g in the source, %g in the subset\n", g, a, b);
    }
    if (!same)
    {
        printf("FAIL %s (%s:%d): the subset's CFF widths%s\n", current_test, __FILE__, line,
               read ? "" : " (a CFF table not read)");
        failures++;
    }
}

// A CFF subset is never past the estimate it is refused by: at a max_size
// one byte under its output it is refused by the estimate, before HarfBuzz
// runs, never by the output's own check (whose message is another).
static void expect_estimate_holds(rbttext_face face, const uint32_t *glyphs, uint32_t count, int line)
{
    uint64_t size = 0;
    if (!built(rbttext_face_write_subset(face, glyphs, count, UINT64_MAX, NULL, 0, &size, NULL), line) || size == 0)
        return;
    expect_subset_refused(face, glyphs, count, size - 1, 16, RBT_RESULT_LIMIT, UINT64_MAX, "bound", line);
}

// Operands a drawn float rounds away, operands no segment uses, and a seac's
// base and accent above the highest id named, each counted by the estimate.
static void test_subset_bound(void)
{
    static const char *const fonts[4] = {"rbttext_subset_cff.otf", "rbttext_subset_cid.otf",
                                         "rbttext_subset_cff_ops.otf", "rbttext_subset_cff_bombs.otf"};
    for (int i = 0; i < 4; i++)
    {
        rbttext_face face = open_data_face(fonts[i]);
        const uint32_t one[1] = {1};
        if (face)
            expect_estimate_holds(face, one, 1, __LINE__);
    }
    rbttext_face face = open_data_face("rbttext_subset_cff_bound.otf");
    if (!face)
        return;
    const uint32_t far_away[1] = {1};
    expect_estimate_holds(face, far_away, 1, __LINE__);
    const uint32_t left_over[1] = {2};
    expect_estimate_holds(face, left_over, 1, __LINE__);
    const uint32_t marked[1] = {3};
    expect_estimate_holds(face, marked, 1, __LINE__);
    Blob out = take_subset(face, marked, 1, __LINE__);
    if (out.data)
        CHECK(sfnt_glyph_count(sfnt_of(out)) == 1506);
}

// A name-keyed CFF: outlines, widths, seac's closure, a gap's name kept,
// no subroutines.
#define F_A 1
#define F_E 2
#define F_EACUTE 4
#define F_GAP 8
#define F_CJK 9
static void test_subset_cff(void)
{
    Blob font = blob_of_data("rbttext_subset_cff.otf");
    rbttext_face face = open_blob_face(font, 0);
    if (!face)
        return;
    const uint32_t all[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    Blob out = take_subset(face, all, 9, __LINE__);
    if (!out.data)
        return;
    expect_tables(out, cff_tables, 7, __LINE__);
    expect_post(out, sfnt_of(font), __LINE__);
    CHECK(expect_same_glyphs(face, out, all, 9, __LINE__) != NULL);
    expect_cff_widths(font, out, all, 9, __LINE__);
    // A CFF .notdef keeps its outline unnamed.
    rbttext_face reopened = open_blob_face(out, 0);
    if (reopened)
        CHECK(take_outline(reopened, 0, outline_a, __LINE__) == 6);
    // seac: eacute alone keeps e and acute.
    const uint32_t eacute[1] = {F_EACUTE};
    Blob accented = take_subset(face, eacute, 1, __LINE__);
    if (accented.data)
    {
        rbttext_face r = open_blob_face(accented, 0);
        if (r)
        {
            const uint32_t from = take_outline(face, F_EACUTE, outline_a, __LINE__);
            const uint32_t to = take_outline(r, F_EACUTE, outline_b, __LINE__);
            expect_segments(outline_b, to, outline_a, from, __LINE__);
        }
    }
    // A gap keeps its charset name (the record's Q2).
    const uint32_t gap[2] = {F_A, F_CJK};
    Blob gapped = take_subset(face, gap, 2, __LINE__);
    static const uint8_t gap_name[16] = {'R', 'b', 't', 'G', 'a', 'p', 'N', 'a', 'm', 'e', 'M', 'a', 'r', 'k', 'e', 'r'};
    if (gapped.data)
    {
        CHECK(sfnt_contains(sfnt_of(gapped), gap_name, sizeof(gap_name)));
        CHECK(expect_same_glyphs(face, gapped, gap, 2, __LINE__) != NULL);
        // OS/2's ranges: Basic Latin (bit 0) and CJK Unified Ideographs (bit 59).
        const SfntOs2 os2 = sfnt_os2(sfnt_of(gapped));
        CHECK(os2.first_char == 0x41 && os2.last_char == 0x4E00);
        CHECK(os2.unicode_range[0] == 1 && os2.unicode_range[1] == (1u << 27));
    }
}

// A seac of e and acute, both above it, whichever way its charstring comes
// to its endchar: inside a subroutine, before a byte nothing reads, or as its
// last byte. Each alone keeps both and draws the source's outline, within
// the estimate.
static void test_subset_cff_seac(void)
{
    rbttext_face face = open_data_face("rbttext_subset_cff_seac.otf");
    if (!face)
        return;
    for (uint32_t glyph = 1; glyph <= 3; glyph++)
    {
        const uint32_t one[1] = {glyph};
        Blob out = take_subset(face, one, 1, __LINE__);
        if (!out.data)
            return;
        CHECK(sfnt_glyph_count(sfnt_of(out)) == 6);
        rbttext_face reopened = open_blob_face(out, 0);
        if (!reopened)
            return;
        const uint32_t from = take_outline(face, glyph, outline_a, __LINE__);
        const uint32_t to = take_outline(reopened, glyph, outline_b, __LINE__);
        expect_segments(outline_b, to, outline_a, from, __LINE__);
        CHECK(from > 0);
        expect_estimate_holds(face, one, 1, __LINE__);
    }
}

// A CID-keyed CFF: CID = GID, FDSelect's entries Font DICTs, Font DICT
// 1's markers gone, every width the source's.
static void test_subset_cid(void)
{
    Blob font = blob_of_data("rbttext_subset_cid.otf");
    rbttext_face face = open_blob_face(font, 0);
    if (!face)
        return;
    const uint32_t some[6] = {1, 3, 4, 5, 7, 9};
    Blob out = take_subset(face, some, 6, __LINE__);
    if (!out.data)
        return;
    expect_tables(out, cff_tables, 7, __LINE__);
    CHECK(expect_same_glyphs(face, out, some, 6, __LINE__) != NULL);
    expect_cff_widths(font, out, some, 6, __LINE__);
    CffFont f;
    CHECK(cff_font(sfnt_of(out), &f) && f.cid);
    for (uint32_t g = 0; g < f.glyph_count; g++)
    {
        uint32_t cid = UINT32_MAX, fd = UINT32_MAX;
        CHECK(cff_charset(&f, g, &cid) && cid == g);
        CHECK(cff_fd(&f, g, &fd) && fd < f.fd_array.count);
    }
    static const uint8_t notice[19] = {'R', 'b', 't', 'T', 'e', 'x', 't', 'M', 'a', 'r',
                                       'k', 'e', 'r', 'N', 'o', 't', 'i', 'c', 'e'};
    static const uint8_t reserved[3] = {139 + 7, 12, 63};
    CHECK(sfnt_contains(sfnt_of(font), notice, sizeof(notice)) && sfnt_contains(sfnt_of(font), reserved, 3));
    CHECK(!sfnt_contains(sfnt_of(out), notice, sizeof(notice)));
    CHECK(!sfnt_contains(sfnt_of(out), reserved, 3));
}

// 12 21 and reserved DICT operators gone with their operands.
static void test_subset_cff_ops(void)
{
    Blob font = blob_of_data("rbttext_subset_cff_ops.otf");
    rbttext_face face = open_blob_face(font, 0);
    if (!face)
        return;
    const uint32_t glyphs[1] = {1};
    Blob out = take_subset(face, glyphs, 1, __LINE__);
    if (!out.data)
        return;
    static const uint8_t postscript[23] = {'R', 'b', 't', 'T', 'e', 'x', 't', 'P', 'o', 's', 't', 'S',
                                           'c', 'r', 'i', 'p', 't', 'M', 'a', 'r', 'k', 'e', 'r'};
    static const uint8_t top_marker[3] = {28, 0x5A, 0xA5};
    static const uint8_t private_marker[3] = {248, 137, 22};
    CHECK(sfnt_contains(sfnt_of(font), postscript, sizeof(postscript)));
    CHECK(sfnt_contains(sfnt_of(font), top_marker, 3) && sfnt_contains(sfnt_of(font), private_marker, 3));
    CHECK(!sfnt_contains(sfnt_of(out), postscript, sizeof(postscript)));
    CHECK(!sfnt_contains(sfnt_of(out), top_marker, 3));
    CHECK(!sfnt_contains(sfnt_of(out), private_marker, 3));
    CffFont f;
    CHECK(cff_font(sfnt_of(out), &f) && !cff_dict_find(&f.top, 1221, NULL) && !cff_dict_find(&f.top, 1263, NULL));
    CHECK(expect_same_glyphs(face, out, glyphs, 1, __LINE__) != NULL);
}

// The bombs: the subroutine bomb at 16 MiB, the moveto bomb, the glyph past
// HB_CFF_MAX_OPS and the one that fails to draw.
#define BOMB_MOVES 1
#define BOMB_LONG 2
#define BOMB_BROKEN 3
#define BOMB_LINES_FIRST 4
#define BOMB_LINES 1000
static void test_subset_bombs(void)
{
    rbttext_face face = open_data_face("rbttext_subset_cff_bombs.otf");
    if (!face)
        return;
    static uint32_t lines[BOMB_LINES];
    for (uint32_t i = 0; i < BOMB_LINES; i++)
        lines[i] = BOMB_LINES_FIRST + i;
    clock_t start = clock();
    if (!expect_subset_refused(face, lines, BOMB_LINES, 16u << 20, 16, RBT_RESULT_LIMIT, UINT64_MAX, "max_size",
                               __LINE__))
        return;
    clock_t end = clock();
    printf("  the subroutine bomb refused at 16 MiB in %.4f s of CPU\n", (double)(end - start) / CLOCKS_PER_SEC);
    const uint32_t moves[1] = {BOMB_MOVES};
    start = clock();
    Blob out = take_subset(face, moves, 1, __LINE__);
    end = clock();
    printf("  the moveto bomb's subset in %.4f s of CPU\n", (double)(end - start) / CLOCKS_PER_SEC);
    if (out.data)
    {
        CHECK(out.size < 4096);
        CHECK(expect_same_glyphs(face, out, moves, 1, __LINE__) != NULL);
    }
    const uint32_t long_glyph[1] = {BOMB_LONG};
    expect_subset_refused(face, long_glyph, 1, UINT64_MAX, 16, RBT_RESULT_TEXT_NOT_A_FONT, 0, "glyph 2", __LINE__);
    const uint32_t broken[1] = {BOMB_BROKEN};
    expect_subset_refused(face, broken, 1, UINT64_MAX, 16, RBT_RESULT_TEXT_NOT_A_FONT, 0, "glyph 3", __LINE__);
}

// The capacity and max_size, each at the size and one byte under.
static void test_subset_capacity(void)
{
    rbttext_face a = open_face(&font_a, 0);
    if (!a)
        return;
    const uint32_t glyphs[2] = {A_LOWER_A, A_UPPER_A};
    Blob out = take_subset(a, glyphs, 2, __LINE__);
    if (!out.data)
        return;
    CHECK(out.size < 65536);
    expect_subset_refused(a, glyphs, 2, UINT64_MAX, out.size - 1, RBT_RESULT_LIMIT, out.size, "capacity", __LINE__);
    expect_subset_refused(a, glyphs, 2, out.size - 1, 0, RBT_RESULT_LIMIT, UINT64_MAX, "max_size", __LINE__);
    uint64_t size = SUBSET_SIZE_SENTINEL;
    CHECK(rbttext_face_write_subset(a, glyphs, 2, out.size, NULL, 0, &size, NULL) == RBT_RESULT_OK);
    CHECK(size == out.size);
    uint8_t *buffer = (uint8_t *)track_memory((size_t)out.size * 2);
    if (!buffer)
        return;
    memset(buffer, SUBSET_MARK, (size_t)out.size * 2);
    size = SUBSET_SIZE_SENTINEL;
    CHECK(rbttext_face_write_subset(a, glyphs, 2, out.size, buffer, out.size * 2, &size, NULL) == RBT_RESULT_OK);
    CHECK(size == out.size && memcmp(buffer, out.data, (size_t)out.size) == 0);
    CHECK(all_marked(buffer + out.size, (size_t)out.size));
}

// A collection's second face, written alone, is font B's own subset.
static void test_subset_collection(void)
{
    rbttext_face second = open_face(&font_ab_collection, 1);
    rbttext_face b = open_face(&font_b, 0);
    if (!second || !b)
        return;
    const uint32_t glyphs[2] = {B_LOWER_A, B_HAN_ONE};
    Blob out = take_subset(second, glyphs, 2, __LINE__);
    if (!out.data)
        return;
    uint32_t version = 0;
    CHECK(sfnt_u32(sfnt_of(out), 0, &version) && version == 0x00010000u);
    CHECK(same_blob(out, take_subset(b, glyphs, 2, __LINE__)));
    CHECK(expect_same_glyphs(second, out, glyphs, 2, __LINE__) != NULL);
}

// A variable face at two instances: two static fonts, each within half a
// unit of the face's outline.
static void test_subset_variable(void)
{
    const RBTTEXT_VARIATION weight = {0x77676874u, 637.0f};
    rbttext_face plain = open_data_face("rbttext_variable_abc.ttf");
    rbttext_face varied = open_data_face_at("rbttext_variable_abc.ttf", &weight);
    if (!plain || !varied)
        return;
    const uint32_t glyphs[3] = {glyph_of(plain, 0x61), glyph_of(plain, 0x62), glyph_of(plain, 0x63)};
    Blob a = take_subset(plain, glyphs, 3, __LINE__);
    Blob b = take_subset(varied, glyphs, 3, __LINE__);
    if (!a.data || !b.data)
        return;
    CHECK(!same_blob(a, b));
    expect_tables(b, glyf_tables, 8, __LINE__);
    rbttext_face reopened = open_blob_face(b, 0);
    if (!reopened)
        return;
    for (int i = 0; i < 3; i++)
    {
        const uint32_t from = take_outline(varied, glyphs[i], outline_a, __LINE__);
        const uint32_t to = take_outline(reopened, glyphs[i], outline_b, __LINE__);
        CHECK(from == to && from > 0);
        float worst = 0.0f;
        for (uint32_t s = 0; s < from && s < to; s++)
        {
            CHECK(outline_a[s].kind == outline_b[s].kind);
            const float d[6] = {outline_a[s].x - outline_b[s].x,   outline_a[s].y - outline_b[s].y,
                                outline_a[s].x1 - outline_b[s].x1, outline_a[s].y1 - outline_b[s].y1,
                                outline_a[s].x2 - outline_b[s].x2, outline_a[s].y2 - outline_b[s].y2};
            for (int k = 0; k < 6; k++)
                worst = fabsf(d[k]) > worst ? fabsf(d[k]) : worst;
        }
        CHECK(worst <= 0.5f + 1.0f / 64.0f);
    }
}

// Faces a subset can't be made of.
static void test_subset_unsupported(void)
{
    static const char *const names[4] = {"rbttext_varc_edges.ttf", "rbttext_test_cff2.otf",
                                         "rbttext_subset_cff2_var.otf", "rbttext_subset_glyf_cff.ttf"};
    static const char *const needles[4] = {"VARC", "CFF2", "CFF2", "both"};
    const uint32_t one = 1;
    for (int i = 0; i < 4; i++)
    {
        rbttext_face face = open_data_face(names[i]);
        if (face && !expect_subset_refused(face, &one, 1, UINT64_MAX, 16, RBT_RESULT_UNSUPPORTED, 0, needles[i],
                                           __LINE__))
            return;
    }
    // No outline table at all.
    const TableEdit edits[2] = {{"glyf", NULL, 0, true}, {"loca", NULL, 0, true}};
    rbttext_face none = open_blob_face(rewrite_sfnt(sfnt_of_bytes(&font_a), edits, 2), 0);
    if (none)
        expect_subset_refused(none, &one, 1, UINT64_MAX, 16, RBT_RESULT_UNSUPPORTED, 0, "no glyf or CFF", __LINE__);
}

// The C-built variants, written out for a font tool (--write-fonts).
static bool write_blob(const char *dir, const char *name, Blob b)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *file = b.data ? fopen(path, "wb") : NULL;
    if (!file)
        return false;
    bool ok = fwrite(b.data, 1, (size_t)b.size, file) == (size_t)b.size;
    return fclose(file) == 0 && ok;
}

static bool write_subset_fonts(const char *dir)
{
    static const uint32_t fs_types[14] = {0,      2,      4,      8,      0x0006, 0x000E, 0x00F1,
                                          0xFC00, 0x0102, 0x0104, 0x010C, 0x0200, 0x0208, 0x0100};
    bool ok = true;
    char name[64];
    for (int i = 0; i < 14; i++)
    {
        snprintf(name, sizeof(name), "rbttext_subset_fstype_%04x.ttf", fs_types[i]);
        ok = write_blob(dir, name, fs_type_font(fs_types[i])) && ok;
    }
    ok = write_blob(dir, "rbttext_subset_no_os2.ttf", no_os2_font()) && ok;
    ok = write_blob(dir, "rbttext_subset_os2_v0_68.ttf", short_os2_font(0, 68, 0)) && ok;
    ok = write_blob(dir, "rbttext_subset_os2_v1_78.ttf", short_os2_font(1, 78, 0)) && ok;
    ok = write_blob(dir, "rbttext_subset_os2_v2_95.ttf", short_os2_font(2, 95, 0)) && ok;
    ok = write_blob(dir, "rbttext_subset_os2_v5_99.ttf", short_os2_font(5, 99, 0)) && ok;
    ok = write_blob(dir, "rbttext_subset_post_2_5.ttf", post_font(POST_2_5)) && ok;
    ok = write_blob(dir, "rbttext_subset_post_12.ttf", post_font(POST_12_BYTES)) && ok;
    ok = write_blob(dir, "rbttext_subset_post_none.ttf", post_font(POST_NONE)) && ok;
    ok = write_blob(dir, "rbttext_subset_deep_64.ttf", deep_font(64)) && ok;
    ok = write_blob(dir, "rbttext_subset_deep_65.ttf", deep_font(65)) && ok;
    ok = write_blob(dir, "rbttext_subset_flag_repeat.ttf", flag_repeat_font(0, 255)) && ok;
    destroy_tracked();
    return ok;
}

static void run(const char *name, void (*test)(void))
{
    current_test = name;
    test_pending = false;
    int before = failures;
    test();
    destroy_tracked();
    tests_run++;
    if (failures != before)
        tests_failed++;
    else if (test_pending)
        tests_pending++;
    else
        tests_passed++;
}

#define RUN(test) run(#test, test)

int main(int argc, char **argv)
{
    build_fonts();
    if (argc == 3 && strcmp(argv[1], "--write-fonts") == 0)
    {
        bool ok = write_file(argv[2], "rbttext_test_a.ttf", &font_a);
        ok = write_file(argv[2], "rbttext_test_b.ttf", &font_b) && ok;
        ok = write_file(argv[2], "rbttext_test_ab.ttc", &font_ab_collection) && ok;
        ok = write_file(argv[2], "rbttext_test_edges.ttf", &font_edges) && ok;
        ok = write_subset_fonts(argv[2]) && ok;
        printf(ok ? "rbttext_tests: fonts written to %s\n" : "rbttext_tests: couldn't write fonts to %s\n", argv[2]);
        return ok ? 0 : 1;
    }

    if (argc == 2)
        data_dir = argv[1];

    // Argument checks.
    RUN(test_face_create_arguments);
    RUN(test_stroke_face_arguments);
    RUN(test_hershey_face_arguments);
    RUN(test_face_getter_arguments);
    RUN(test_chain_arguments);
    RUN(test_layout_arguments);
    RUN(test_generate_arguments);
    RUN(test_atlas_arguments);
    RUN(test_atlas_load_arguments);

    // Faces and fallback.
    RUN(test_face_metrics);
    RUN(test_face_find_glyph);
    RUN(test_face_not_a_font);
    RUN(test_face_collection);
    RUN(test_face_copies_data);
    RUN(test_chain_lookup);
    RUN(test_chain_refusals);

    // Shaping and layout.
    RUN(test_layout_simple);
    RUN(test_layout_em_size);
    RUN(test_layout_kerning);
    RUN(test_layout_ligature);
    RUN(test_layout_fallback);
    RUN(test_layout_notdef);
    RUN(test_layout_invalid_utf8);
    RUN(test_layout_default_ignorable);
    RUN(test_layout_wrapping);
    RUN(test_layout_newlines);
    RUN(test_layout_empty);
    RUN(test_layout_alignment);
    RUN(test_layout_spacing);
    RUN(test_layout_scripts_and_bidi);
    RUN(test_layout_deterministic);
    RUN(test_layout_rebuild_and_failure);

    // Single-stroke faces.
    RUN(test_stroke_face);
    RUN(test_stroke_face_duplicates);
    RUN(test_hershey_face);
    RUN(test_lff_face);
    RUN(test_shx_face);
    RUN(test_variable_face);

    // Caps on a face.
    RUN(test_caps_zero);
    RUN(test_caps_none);
    RUN(test_caps_bytes);
    RUN(test_caps_faces);
    RUN(test_caps_counts);
    RUN(test_caps_directory);
    RUN(test_lff_caps);
    RUN(test_shx_caps_zero);
    RUN(test_shx_caps_none);
    RUN(test_shx_caps_bytes);
    RUN(test_shx_caps_glyphs);
    RUN(test_shx_caps_points);
    RUN(test_shx_caps_steps);
    RUN(test_shx_duplicate_linear);

    // The atlas.
    RUN(test_distance_field);
    RUN(test_atlas_packing);
    RUN(test_atlas_dirty);
    RUN(test_atlas_limits);
    RUN(test_atlas_add_layout);
    RUN(test_atlas_save_load);

    // A cap on a glyph's edges (card A106).
    RUN(test_edges_zero);
    RUN(test_edges_exact);
    RUN(test_edges_short_contours);
    RUN(test_edges_empty_contours);
    RUN(test_edges_insert);
    RUN(test_edges_add_layout);
    RUN(test_edges_save_load);
    RUN(test_edges_varc);

    // A glyph's outline (card A111).
    RUN(test_outline_arguments);
    RUN(test_outline_square);
    RUN(test_outline_quadratic);
    RUN(test_outline_cubic);
    RUN(test_outline_variable);
    RUN(test_outline_empty);
    RUN(test_outline_colour);
    RUN(test_outline_failed);
    RUN(test_outline_budget);
    RUN(test_outline_cap);
    RUN(test_outline_capacity);
    RUN(test_outline_not_finite);
    RUN(test_outline_closed);
    RUN(test_outline_edges);

    // A face's subset (card A112).
    RUN(test_subset_arguments);
    RUN(test_subset_order);
    RUN(test_subset_glyf);
    RUN(test_subset_fs_type);
    RUN(test_subset_short_os2);
    RUN(test_subset_post);
    RUN(test_subset_composites);
    RUN(test_subset_flag_repeat);
    RUN(test_subset_deep);
    RUN(test_subset_cff);
    RUN(test_subset_cff_seac);
    RUN(test_subset_cid);
    RUN(test_subset_cff_ops);
    RUN(test_subset_bombs);
    RUN(test_subset_bound);
    RUN(test_subset_capacity);
    RUN(test_subset_collection);
    RUN(test_subset_variable);
    RUN(test_subset_unsupported);

    printf("rbttext_tests: %d tests, %d passed, %d pending (not implemented yet), %d failed\n", tests_run,
           tests_passed, tests_pending, tests_failed);
    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
