// Rabbittus Text's face creates failing for want of memory (card A99): an
// outline face (rbttext_face_create(), its bytes borrowed and copied), an
// LFF face (rbttext_face_create_lff(), with a reference and an arc) and an
// SHX face (rbttext_face_create_shx(), the fuzz corpus's shx.bin; card
// A105) are each made once whole to count the allocations of ours, then
// again failing their Nth allocation for every N. Each run returns
// RBT_RESULT_OUT_OF_MEMORY or RBT_RESULT_OK (HarfBuzz may do without an
// allocation it was refused), and leaves nothing of ours allocated once
// the face, if any, is destroyed. HarfBuzz answering a failed allocation
// as RBT_RESULT_TEXT_NOT_A_FONT is listed, not failed (the draft's
// "Tests"), on every path but SHX's. Then the outline pre-read is shown to
// allocate nothing: a face refused by its caps after the pre-read makes
// only the face's and the blob's allocations (and the copy's, with
// copy_data). Then a glyph's generation refused by its cap on edges (card
// A106): the edges font's 'e' (5,000 empty contours, then a square of 4
// edges) at a max_edges of 3, which is RBT_RESULT_LIMIT whole, and failing
// any allocation of its run is out of memory, OK at 0 by 0 (HarfBuzz
// drawing nothing without it, listed), or the refusal only where HarfBuzz
// still drew an outline without it (listed; run_edges() says how that is
// told); nothing of ours is left. Then a glyph's outline (card A111), each
// allocation failed on a fresh face: the variable 'a' filled, and a VARC
// glyph of two leaves (rbttext_varc_leaves.ttf) filled, then counted and
// filled. A fill is whole, OK with no segments, no font, or out of memory
// with every element all 0 or untouched, the 0s first; never OK with another
// count. Then a face's subset (card A112): a glyf and a CFF face's, each
// warmed by one unfailed subset, then each allocation failed in turn (out
// of memory, no font, or OK with the same bytes; the buffer untouched
// otherwise; nothing left), a cold face's listed, and the refusals before
// HarfBuzz runs (an id past the count, a CFF2 face, fsType 2, 65 levels
// deep, the subroutine bomb's bound) shown to allocate nothing.
// tests/rbtarchive_allocfail.h says how each platform's allocations are
// failed; under a sanitizer the test reports itself skipped.
//
// Run with the tests' data folder (tests/data/rbttext) as its argument.
//
// Written in C, as the other tests of C headers are.

#include "rbtarchive_allocfail.h"
#include "text/rbttext.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(condition)                                                                                              \
    do                                                                                                                \
    {                                                                                                                 \
        if (!(condition))                                                                                             \
        {                                                                                                             \
            printf("FAIL (%s:%d): %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                               \
        }                                                                                                             \
    } while (0)

// ---- The inputs ---------------------------------------------------------------

#define FONT_CAPACITY 16384
static uint8_t font[FONT_CAPACITY];
static uint64_t font_size;

static bool read_font(const char *dir)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/rbttext_variable_abc.ttf", dir);
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    size_t size = fread(font, 1, sizeof(font), file);
    fclose(file);
    font_size = size;
    return size > 0 && size < sizeof(font);
}

// An LFF font with a polyline, an arc and a reference.
static const char lff_text[] = "# LetterSpacing: 3\n[0041] A\n0,0;4,9;8,0\n2,3;6,3\n\n[004F] O\n0,0;9,0,A1\n\n"
                               "[00C5] A ring\nC0041\n4,10\n";

// An SHX font: the fuzz corpus's shx.bin past its selector byte (vectors, a
// circle, a subshape, push and pop, scale, arcs, the vertical skip, a
// displacement list, a fractional arc, shape 128 as U+00E9).
static const uint8_t shx_font[] = {
    0x41, 0x75, 0x74, 0x6f, 0x43, 0x41, 0x44, 0x2d, 0x38, 0x36, 0x20, 0x73, 0x68, 0x61, 0x70, 0x65, 0x73, 0x20,
    0x31, 0x2e, 0x30, 0x0d, 0x0a, 0x1a, 0x00, 0x00, 0xff, 0x00, 0x06, 0x00, 0x00, 0x00, 0x09, 0x00, 0x49, 0x00,
    0x06, 0x00, 0x4f, 0x00, 0x0f, 0x00, 0x53, 0x00, 0x18, 0x00, 0x43, 0x00, 0x0e, 0x00, 0x80, 0x00, 0x04, 0x00,
    0x74, 0x65, 0x73, 0x74, 0x00, 0x0a, 0x02, 0x00, 0x00, 0x49, 0x00, 0xa4, 0x02, 0x50, 0x00, 0x4f, 0x00, 0x02,
    0x08, 0x0a, 0x05, 0x01, 0x0a, 0x05, 0x00, 0x02, 0x08, 0x02, 0xfb, 0x00, 0x53, 0x00, 0x05, 0x07, 0x49, 0x06,
    0x01, 0x04, 0x02, 0x20, 0x0c, 0x00, 0x04, 0x7f, 0x0e, 0x40, 0x09, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x43, 0x00, 0x02, 0x08, 0x0a, 0x00, 0x01, 0x0b, 0x00, 0x80, 0x00, 0x0a, 0x02, 0x00, 0x45, 0x00, 0x34, 0x00};

// rbttext_tests' edges font (rbttext_test_edges.ttf, written by
// `rbttext_tests --write-fonts tests/data/rbttext`), and its 'e'.
static uint8_t edges_font[FONT_CAPACITY];
static uint64_t edges_font_size;
#define EDGES_EMPTY_SQUARE 6

static bool read_edges_font(const char *dir)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/rbttext_test_edges.ttf", dir);
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    size_t size = fread(edges_font, 1, sizeof(edges_font), file);
    fclose(file);
    edges_font_size = size;
    return size > 0 && size < sizeof(edges_font);
}

// A collection's header with two faces, which a max_faces of 1 refuses
// once the pre-read has read it.
static const uint8_t two_faces[20] = {'t', 't', 'c', 'f', 0, 1, 0, 0, 0, 0, 0, 2, 0, 0, 0, 20, 0, 0, 0, 20};

static RBTTEXT_FACE_DESC outline_desc(bool copy)
{
    RBTTEXT_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    d.data = font;
    d.data_size = font_size;
    d.copy_data = copy;
    d.max_data_size = UINT64_MAX;
    d.max_faces = UINT32_MAX;
    d.max_tables = UINT32_MAX;
    d.max_glyphs = UINT32_MAX;
    d.max_axes = UINT32_MAX;
    return d;
}

// ---- The paths ------------------------------------------------------------------

static RBT_RESULT path_outline_borrowed(void)
{
    RBTTEXT_FACE_DESC d = outline_desc(false);
    rbttext_face face = NULL;
    RBT_RESULT result = rbttext_face_create(&d, &face, NULL);
    CHECK((result == RBT_RESULT_OK) == (face != NULL));
    rbttext_face_destroy(face);
    return result;
}

static RBT_RESULT path_outline_copied(void)
{
    RBTTEXT_FACE_DESC d = outline_desc(true);
    rbttext_face face = NULL;
    RBT_RESULT result = rbttext_face_create(&d, &face, NULL);
    CHECK((result == RBT_RESULT_OK) == (face != NULL));
    rbttext_face_destroy(face);
    return result;
}

static RBT_RESULT path_lff(void)
{
    RBTTEXT_LFF_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_LFF_FACE_DESC;
    d.data = lff_text;
    d.data_size = sizeof(lff_text) - 1;
    d.units_per_em = 9.0f;
    d.arc_tolerance = 0.01f;
    d.metrics.ascender = 1.0f;
    d.metrics.descender = -0.25f;
    d.max_data_size = UINT64_MAX;
    d.max_glyphs = UINT32_MAX;
    d.max_points = UINT32_MAX;
    rbttext_face face = NULL;
    RBT_RESULT result = rbttext_face_create_lff(&d, &face, NULL);
    CHECK((result == RBT_RESULT_OK) == (face != NULL));
    rbttext_face_destroy(face);
    return result;
}

static RBT_RESULT path_shx(void)
{
    static const uint32_t high[1] = {0xE9};
    RBTTEXT_SHX_FACE_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type = RBT_STRUCT_TYPE_TEXT_SHX_FACE_DESC;
    d.data = shx_font;
    d.data_size = sizeof(shx_font);
    d.high_codepoints = high;
    d.high_codepoint_count = 1;
    d.arc_tolerance = 0.01f;
    d.line_gap = 0.2f;
    d.max_data_size = UINT64_MAX;
    d.max_glyphs = UINT32_MAX;
    d.max_points = UINT32_MAX;
    d.max_steps = UINT32_MAX;
    rbttext_face face = NULL;
    RBT_RESULT result = rbttext_face_create_shx(&d, &face, NULL);
    CHECK((result == RBT_RESULT_OK) == (face != NULL));
    rbttext_face_destroy(face);
    return result;
}

// The edges font's 'e' at [max_edges]: its face made, the size pass run,
// the face destroyed. [*out_image]: the pass's image when OK.
static RBT_RESULT path_edges(uint32_t max_edges, RBTTEXT_GLYPH_IMAGE *out_image)
{
    RBTTEXT_FACE_DESC d = outline_desc(false);
    d.data = edges_font;
    d.data_size = edges_font_size;
    rbttext_face face = NULL;
    RBT_RESULT result = rbttext_face_create(&d, &face, NULL);
    CHECK((result == RBT_RESULT_OK) == (face != NULL));
    memset(out_image, 0, sizeof(*out_image));
    out_image->base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    if (result != RBT_RESULT_OK)
        return result;
    RBTTEXT_GLYPH_GENERATE_DESC gd;
    memset(&gd, 0, sizeof(gd));
    gd.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    gd.face = face;
    gd.glyph = EDGES_EMPTY_SQUARE;
    gd.pixels_per_em = 32.0f;
    gd.distance_range = 4.0f;
    gd.max_edges = max_edges;
    result = rbttext_generate_glyph(&gd, NULL, 0, out_image, NULL);
    rbttext_face_destroy(face);
    return result;
}

// The capped glyph failing each allocation of its run in turn. Out of
// memory, or OK at 0 by 0 (HarfBuzz drawing nothing without it, listed).
// RBT_RESULT_LIMIT only where HarfBuzz did without the allocation and
// still drew an outline, which the same failure with no cap shows by giving
// an image (placed by other metrics, maybe: without hmtx HarfBuzz places
// it by its bounds): HarfBuzz's lazy loads of the face's tables, those it
// lacks among them (gvar, the metrics' variations, vmtx), all before the
// first draw callback, so the two runs' allocations match to there. A
// failed allocation of the drawing's own (msdfgen's, in a callback) is out
// of memory with no cap too, so it is never listed.
static void run_edges(void)
{
    RBTTEXT_GLYPH_IMAGE image;
    CHECK(path_edges(UINT32_MAX, &image) == RBT_RESULT_OK);
    CHECK(image.width > 0 && image.height > 0);
    CHECK(path_edges(3, &image) == RBT_RESULT_LIMIT);
    alloc_fail_begin(0);
    RBT_RESULT result = path_edges(3, &image);
    alloc_fail_counts counts = alloc_fail_end();
    CHECK(result == RBT_RESULT_LIMIT);
    CHECK(counts.live == 0);
    const uint64_t total = counts.made;
    CHECK(total > 0);
    uint64_t out_of_memory = 0, empty = 0, without = 0, not_a_font = 0;
    for (uint64_t n = 1; n <= total; n++)
    {
        alloc_fail_begin(n);
        result = path_edges(3, &image);
        counts = alloc_fail_end();
        CHECK(counts.failed);
        CHECK(counts.live == 0);
        if (result == RBT_RESULT_OUT_OF_MEMORY)
        {
            out_of_memory++;
            continue;
        }
        if (result == RBT_RESULT_OK && image.width == 0 && image.height == 0)
        {
            empty++;
            printf("  listed: the capped glyph, allocation %llu of %llu failed, and HarfBuzz drew nothing\n",
                   (unsigned long long)n, (unsigned long long)total);
            continue;
        }
        if (result == RBT_RESULT_TEXT_NOT_A_FONT)
        {
            not_a_font++;
            printf("  listed: the capped glyph, allocation %llu of %llu failed, and HarfBuzz answered as no font\n",
                   (unsigned long long)n, (unsigned long long)total);
            continue;
        }
        if (result == RBT_RESULT_LIMIT)
        {
            RBTTEXT_GLYPH_IMAGE loose;
            alloc_fail_begin(n);
            RBT_RESULT loose_result = path_edges(UINT32_MAX, &loose);
            counts = alloc_fail_end();
            CHECK(counts.live == 0);
            if (loose_result == RBT_RESULT_OK && loose.width > 0 && loose.height > 0)
            {
                without++;
                printf("  listed: the capped glyph, allocation %llu of %llu failed, and HarfBuzz drew an outline "
                       "without it\n",
                       (unsigned long long)n, (unsigned long long)total);
                continue;
            }
        }
        printf("FAIL the capped glyph: allocation %llu of %llu failed, and the path gave result %d%s\n",
               (unsigned long long)n, (unsigned long long)total, (int)result,
               result == RBT_RESULT_OK ? " with an image" : "");
        failures++;
    }
    printf("  the capped glyph: %llu allocations of ours, each failed in turn: %llu out of memory, %llu drawn "
           "empty, %llu refused with HarfBuzz doing without, %llu no font\n",
           (unsigned long long)total, (unsigned long long)out_of_memory, (unsigned long long)empty,
           (unsigned long long)without, (unsigned long long)not_a_font);
}

// ---- A glyph's outline (card A111) ------------------------------------------------

static uint8_t leaves_font[FONT_CAPACITY];
static uint64_t leaves_font_size;

static bool read_leaves_font(const char *dir)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/rbttext_varc_leaves.ttf", dir);
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    size_t size = fread(leaves_font, 1, sizeof(leaves_font), file);
    fclose(file);
    leaves_font_size = size;
    return size > 0 && size < sizeof(leaves_font);
}

#define OUTLINE_CAPACITY 128
#define OUTLINE_SENTINEL 0xA5
static RBTTEXT_OUTLINE_SEGMENT outline[OUTLINE_CAPACITY];

typedef struct outline_run
{
    bool made; // the face was
    RBT_RESULT result;
    uint32_t count;
} outline_run;

// 'a' of the font at [data].
static uint32_t find_outline_glyph(const uint8_t *data, uint64_t size)
{
    RBTTEXT_FACE_DESC d = outline_desc(false);
    d.data = data;
    d.data_size = size;
    rbttext_face face = NULL;
    uint32_t glyph = 0;
    CHECK(rbttext_face_create(&d, &face, NULL) == RBT_RESULT_OK);
    if (face)
        CHECK(rbttext_face_find_glyph(face, 0x61, &glyph) == RBT_RESULT_OK);
    rbttext_face_destroy(face);
    return glyph;
}

// [glyph] of the font at [data] filled into the array, marked before, on a
// face of its own; [count_first]: counted by a call of its own before.
static outline_run path_outline(const uint8_t *data, uint64_t size, uint32_t glyph, bool count_first)
{
    outline_run run = {false, RBT_RESULT_OK, 0};
    memset(outline, OUTLINE_SENTINEL, sizeof(outline));
    RBTTEXT_FACE_DESC d = outline_desc(false);
    d.data = data;
    d.data_size = size;
    rbttext_face face = NULL;
    run.result = rbttext_face_create(&d, &face, NULL);
    if (run.result != RBT_RESULT_OK)
        return run;
    run.made = true;
    if (count_first)
        run.result = rbttext_face_get_glyph_outline(face, glyph, OUTLINE_CAPACITY, NULL, 0, &run.count, NULL);
    if (run.result == RBT_RESULT_OK)
        run.result = rbttext_face_get_glyph_outline(face, glyph, OUTLINE_CAPACITY, outline, OUTLINE_CAPACITY,
                                                    &run.count, NULL);
    rbttext_face_destroy(face);
    return run;
}

// How many of the array's first elements are all 0, the rest untouched; -1
// if any element is neither, or a 0 one follows an untouched one.
static int zeroed_elements(void)
{
    int zeroed = 0;
    bool past = false;
    for (int i = 0; i < OUTLINE_CAPACITY; i++)
    {
        const uint8_t *bytes = (const uint8_t *)&outline[i];
        size_t zeros = 0, marked = 0;
        for (size_t b = 0; b < sizeof(outline[i]); b++)
        {
            zeros += bytes[b] == 0;
            marked += bytes[b] == OUTLINE_SENTINEL;
        }
        if (marked == sizeof(outline[i]))
            past = true;
        else if (zeros == sizeof(outline[i]) && !past)
            zeroed++;
        else
            return -1;
    }
    return zeroed;
}

// [differs]: whether some failure is expected to make a fill's two draws
// differ with something written (HarfBuzz leaving a leaf out of one alone).
static void run_outline(const char *name, const uint8_t *data, uint64_t size, bool count_first, bool differs)
{
    const uint32_t glyph = find_outline_glyph(data, size);
    outline_run run = path_outline(data, size, glyph, count_first);
    CHECK(run.made && run.result == RBT_RESULT_OK);
    const uint32_t whole = run.count;
    CHECK(whole > 0 && whole < OUTLINE_CAPACITY);
    alloc_fail_begin(0);
    run = path_outline(data, size, glyph, count_first);
    alloc_fail_counts counts = alloc_fail_end();
    CHECK(run.result == RBT_RESULT_OK && run.count == whole);
    CHECK(counts.live == 0);
    const uint64_t total = counts.made;
    CHECK(total > 0);
    uint64_t unmade = 0, ok = 0, empty = 0, not_a_font = 0, differed = 0, cleared = 0;
    for (uint64_t n = 1; n <= total; n++)
    {
        alloc_fail_begin(n);
        run = path_outline(data, size, glyph, count_first);
        counts = alloc_fail_end();
        CHECK(counts.failed);
        CHECK(counts.live == 0);
        const int zeroed = zeroed_elements();
        if (!run.made)
        {
            CHECK(run.result == RBT_RESULT_OUT_OF_MEMORY || run.result == RBT_RESULT_TEXT_NOT_A_FONT);
            CHECK(zeroed == 0);
            unmade++;
        }
        else if (run.result == RBT_RESULT_OK && run.count == whole)
            ok++;
        else if (run.result == RBT_RESULT_OK && run.count == 0 && zeroed == 0)
            empty++;
        else if (run.result == RBT_RESULT_TEXT_NOT_A_FONT && run.count == 0 && zeroed == 0)
            not_a_font++;
        else if (run.result == RBT_RESULT_OUT_OF_MEMORY && run.count == 0 && zeroed >= 0)
        {
            differed++;
            cleared += zeroed > 0;
        }
        else
        {
            printf("FAIL %s: allocation %llu of %llu failed: result %d, count %u of %u, %d elements zeroed\n", name,
                   (unsigned long long)n, (unsigned long long)total, (int)run.result, run.count, whole, zeroed);
            failures++;
        }
    }
    CHECK((cleared > 0) == differs);
    printf("  %s: %llu allocations of ours, each failed in turn: %llu no face, %llu whole, %llu drawn empty, %llu "
           "no font, %llu out of memory for two draws that differ (%llu of them cleared elements)\n",
           name, (unsigned long long)total, (unsigned long long)unmade, (unsigned long long)ok,
           (unsigned long long)empty, (unsigned long long)not_a_font, (unsigned long long)differed,
           (unsigned long long)cleared);
}

// ---- A face's subset (card A112) --------------------------------------------------

#define SUBSET_FONT_CAPACITY 32768
#define SUBSET_CAPACITY 65536
#define SUBSET_MARK 0xA5

typedef struct subset_font
{
    uint8_t data[SUBSET_FONT_CAPACITY];
    uint64_t size;
} subset_font;

static subset_font subset_glyf, subset_cff, subset_bombs, subset_cff2, subset_deep, subset_forbidden;
static uint8_t subset_whole[SUBSET_CAPACITY];
static uint8_t subset_out[SUBSET_CAPACITY];
static uint64_t subset_whole_size;

static bool read_subset_font(const char *dir, const char *name, subset_font *out)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    size_t size = fread(out->data, 1, sizeof(out->data), file);
    fclose(file);
    out->size = size;
    return size > 0 && size < sizeof(out->data);
}

// Font A with its OS/2 fsType 2, patched in place (no checksum read it).
static bool make_forbidden(void)
{
    const uint8_t *d = subset_glyf.data;
    const uint32_t count = ((uint32_t)d[4] << 8) | d[5];
    for (uint32_t i = 0; i < count && 12 + 16 * (uint64_t)i + 16 <= subset_glyf.size; i++)
    {
        const uint8_t *r = d + 12 + 16 * i;
        if (memcmp(r, "OS/2", 4) != 0)
            continue;
        const uint32_t at = ((uint32_t)r[8] << 24) | ((uint32_t)r[9] << 16) | ((uint32_t)r[10] << 8) | r[11];
        if (at + 10 > subset_glyf.size)
            return false;
        subset_forbidden = subset_glyf;
        subset_forbidden.data[at + 8] = 0;
        subset_forbidden.data[at + 9] = 2;
        return true;
    }
    return false;
}

static rbttext_face open_subset_face(const subset_font *f)
{
    RBTTEXT_FACE_DESC d = outline_desc(false);
    d.data = f->data;
    d.data_size = f->size;
    rbttext_face face = NULL;
    CHECK(rbttext_face_create(&d, &face, NULL) == RBT_RESULT_OK);
    return face;
}

// One subset written into subset_out, marked first.
static RBT_RESULT write_subset(rbttext_face face, const uint32_t *glyphs, uint32_t count, uint64_t max_size,
                               uint64_t *out_size)
{
    memset(subset_out, SUBSET_MARK, sizeof(subset_out));
    return rbttext_face_write_subset(face, glyphs, count, max_size, subset_out, sizeof(subset_out), out_size, NULL);
}

static bool subset_out_marked(void)
{
    for (size_t i = 0; i < sizeof(subset_out); i++)
    {
        if (subset_out[i] != SUBSET_MARK)
            return false;
    }
    return true;
}

// The subset of [glyphs] on a face warmed by one unfailed subset of them,
// then failing each of its allocations in turn: out of memory, no font or
// OK with the unfailed bytes, the buffer untouched but on OK, nothing left.
// [first_out_of_memory]: the first allocation's failure is out of memory.
static void run_subset(const char *name, const subset_font *f, const uint32_t *glyphs, uint32_t count,
                       bool first_out_of_memory)
{
    rbttext_face face = open_subset_face(f);
    if (!face)
        return;
    uint64_t size = 0;
    CHECK(write_subset(face, glyphs, count, UINT64_MAX, &size) == RBT_RESULT_OK);
    CHECK(size > 0 && size <= sizeof(subset_whole));
    subset_whole_size = size;
    memcpy(subset_whole, subset_out, sizeof(subset_whole));
    alloc_fail_begin(0);
    RBT_RESULT result = write_subset(face, glyphs, count, UINT64_MAX, &size);
    alloc_fail_counts counts = alloc_fail_end();
    CHECK(result == RBT_RESULT_OK && size == subset_whole_size);
    CHECK(memcmp(subset_out, subset_whole, (size_t)subset_whole_size) == 0);
    CHECK(counts.live == 0);
    const uint64_t total = counts.made;
    CHECK(total > 0);
    uint64_t out_of_memory = 0, ok = 0, not_a_font = 0;
    for (uint64_t n = 1; n <= total; n++)
    {
        alloc_fail_begin(n);
        size = 1;
        result = write_subset(face, glyphs, count, UINT64_MAX, &size);
        counts = alloc_fail_end();
        CHECK(counts.failed);
        CHECK(counts.live == 0);
        if (n == 1 && first_out_of_memory)
            CHECK(result == RBT_RESULT_OUT_OF_MEMORY);
        if (result == RBT_RESULT_OK && size == subset_whole_size &&
            memcmp(subset_out, subset_whole, (size_t)size) == 0)
            ok++;
        else if (result == RBT_RESULT_OUT_OF_MEMORY && size == 0 && subset_out_marked())
            out_of_memory++;
        else if (result == RBT_RESULT_TEXT_NOT_A_FONT && size == 0 && subset_out_marked())
            not_a_font++;
        else
        {
            printf("FAIL %s: allocation %llu of %llu failed: result %d, size %llu of %llu%s\n", name,
                   (unsigned long long)n, (unsigned long long)total, (int)result, (unsigned long long)size,
                   (unsigned long long)subset_whole_size, subset_out_marked() ? "" : ", the buffer written");
            failures++;
        }
    }
    rbttext_face_destroy(face);
    printf("  %s: %llu allocations of ours, each failed in turn: %llu out of memory, %llu OK without it, %llu no "
           "font\n",
           name, (unsigned long long)total, (unsigned long long)out_of_memory, (unsigned long long)ok,
           (unsigned long long)not_a_font);
}

// A cold face's first subset, its allocations counted (the tables it loads
// onto the face among them), not failed: listed.
static void list_cold_subset(const char *name, const subset_font *f, const uint32_t *glyphs, uint32_t count)
{
    RBTTEXT_FACE_DESC d = outline_desc(false);
    d.data = f->data;
    d.data_size = f->size;
    rbttext_face face = NULL;
    CHECK(rbttext_face_create(&d, &face, NULL) == RBT_RESULT_OK);
    if (!face)
        return;
    uint64_t size = 0;
    alloc_fail_begin(0);
    const RBT_RESULT result = write_subset(face, glyphs, count, UINT64_MAX, &size);
    alloc_fail_counts counts = alloc_fail_end();
    CHECK(result == RBT_RESULT_OK);
    rbttext_face_destroy(face);
    printf("  listed: %s on a cold face: %llu allocations of ours, %llu kept on the face until it is destroyed\n",
           name, (unsigned long long)counts.made, (unsigned long long)counts.live);
}

// A refusal that makes no allocation, on a face warmed by one glyph's
// outline (the tables and scratch HarfBuzz keeps on the face for a draw).
static void check_subset_refusal(const char *name, const subset_font *f, const uint32_t *glyphs, uint32_t count,
                                 uint64_t max_size, RBT_RESULT expected)
{
    rbttext_face face = open_subset_face(f);
    if (!face)
        return;
    uint32_t segments = 0;
    rbttext_face_get_glyph_outline(face, 0, UINT32_MAX, NULL, 0, &segments, NULL);
    uint64_t size = 1;
    alloc_fail_begin(0);
    const RBT_RESULT result = write_subset(face, glyphs, count, max_size, &size);
    alloc_fail_counts counts = alloc_fail_end();
    rbttext_face_destroy(face);
    if (result != expected || counts.made != 0 || !subset_out_marked())
    {
        printf("FAIL %s: expected %d with no allocation; got %d with %llu allocations of ours%s\n", name,
               (int)expected, (int)result, (unsigned long long)counts.made,
               subset_out_marked() ? "" : ", the buffer written");
        failures++;
    }
    else
        printf("  %s: refused, no allocation of ours\n", name);
}

static void run_subsets(void)
{
    const uint32_t glyf_glyphs[2] = {2, 7}; // font A's 'a' and 'A'
    const uint32_t cff_glyphs[3] = {1, 2, 4}; // A, e and eacute
    run_subset("a glyf face's subset", &subset_glyf, glyf_glyphs, 2, true);
    run_subset("a CFF face's subset", &subset_cff, cff_glyphs, 3, false);
    list_cold_subset("a glyf face's subset", &subset_glyf, glyf_glyphs, 2);
    list_cold_subset("a CFF face's subset", &subset_cff, cff_glyphs, 3);
    const uint32_t past[1] = {9};
    check_subset_refusal("an id past the count", &subset_glyf, past, 1, UINT64_MAX, RBT_RESULT_NOT_FOUND);
    const uint32_t one[1] = {1};
    check_subset_refusal("a CFF2 face", &subset_cff2, one, 1, UINT64_MAX, RBT_RESULT_UNSUPPORTED);
    check_subset_refusal("fsType 2", &subset_forbidden, glyf_glyphs, 2, UINT64_MAX,
                         RBT_RESULT_TEXT_EMBEDDING_FORBIDDEN);
    const uint32_t top[1] = {66};
    check_subset_refusal("65 levels deep", &subset_deep, top, 1, UINT64_MAX, RBT_RESULT_TEXT_NOT_A_FONT);
    static uint32_t lines[1000];
    for (uint32_t i = 0; i < 1000; i++)
        lines[i] = 4 + i;
    check_subset_refusal("the subroutine bomb at 16 MiB", &subset_bombs, lines, 1000, 16u << 20, RBT_RESULT_LIMIT);
}

// ---- Running them -----------------------------------------------------------------

typedef RBT_RESULT (*path_fn)(void);

// The path once whole, then failing each of its allocations in turn.
// [list_not_a_font]: whether RBT_RESULT_TEXT_NOT_A_FONT is listed rather
// than failed (HarfBuzz's answer to a failed allocation; the outline and
// LFF paths as card A99 built them). The SHX path takes no such allowance.
static void run_path(const char *name, path_fn path, bool list_not_a_font)
{
    // Once outside a region: HarfBuzz makes some of its tables once a
    // process, on first use, and keeps them.
    CHECK(path() == RBT_RESULT_OK);
    alloc_fail_begin(0);
    RBT_RESULT result = path();
    alloc_fail_counts counts = alloc_fail_end();
    CHECK(result == RBT_RESULT_OK);
    CHECK(counts.live == 0);
    const uint64_t total = counts.made;
    CHECK(total > 0);
    uint64_t out_of_memory = 0, ok = 0, not_a_font = 0;
    for (uint64_t n = 1; n <= total; n++)
    {
        alloc_fail_begin(n);
        result = path();
        counts = alloc_fail_end();
        CHECK(counts.failed);
        CHECK(counts.live == 0);
        if (result == RBT_RESULT_OUT_OF_MEMORY)
            out_of_memory++;
        else if (result == RBT_RESULT_OK)
            ok++;
        else if (result == RBT_RESULT_TEXT_NOT_A_FONT && list_not_a_font)
        {
            not_a_font++;
            printf("  listed: %s, allocation %llu of %llu failed, and HarfBuzz answered as no font\n", name,
                   (unsigned long long)n, (unsigned long long)total);
        }
        else
        {
            printf("FAIL %s: allocation %llu of %llu failed, and the path gave result %d\n", name,
                   (unsigned long long)n, (unsigned long long)total, (int)result);
            failures++;
        }
    }
    printf("  %s: %llu allocations of ours, each failed in turn: %llu out of memory, %llu read without it, "
           "%llu no font\n",
           name, (unsigned long long)total, (unsigned long long)out_of_memory, (unsigned long long)ok,
           (unsigned long long)not_a_font);
}

// A refusal after the whole pre-read makes the face's and the blob's
// allocations, the copy's too with copy_data, and none of its own.
static void check_pre_read(void)
{
    for (int copy = 0; copy < 2; copy++)
    {
        RBTTEXT_FACE_DESC d = outline_desc(copy != 0);
        d.data = two_faces;
        d.data_size = sizeof(two_faces);
        d.max_faces = 1;
        rbttext_face face = NULL;
        alloc_fail_begin(0);
        RBT_RESULT result = rbttext_face_create(&d, &face, NULL);
        alloc_fail_counts counts = alloc_fail_end();
        CHECK(result == RBT_RESULT_LIMIT);
        CHECK(face == NULL);
        CHECK(counts.made == (copy ? 3u : 2u));
        CHECK(counts.live == 0);
        printf("  a max_faces refusal, copy_data %s: %llu allocations of ours\n", copy ? "on" : "off",
               (unsigned long long)counts.made);

        d = outline_desc(copy != 0);
        d.max_axes = 1; // the font has 2: refused after maxp and fvar are read
        alloc_fail_begin(0);
        result = rbttext_face_create(&d, &face, NULL);
        counts = alloc_fail_end();
        CHECK(result == RBT_RESULT_LIMIT);
        CHECK(face == NULL);
        CHECK(counts.made == (copy ? 3u : 2u));
        CHECK(counts.live == 0);
        printf("  a max_axes refusal, copy_data %s: %llu allocations of ours\n", copy ? "on" : "off",
               (unsigned long long)counts.made);
    }
}

int main(int argc, char **argv)
{
    if (!alloc_fail_available())
    {
        printf("rbttext_allocfail_tests: skipped, no allocation can be failed in this build (a sanitizer's heap)\n");
        return 0;
    }
    if (argc != 2 || !read_font(argv[1]) || !read_edges_font(argv[1]) || !read_leaves_font(argv[1]))
    {
        printf("FAIL: the tests' data folder wasn't given, or its variable, edges or VARC leaves font wasn't read\n");
        return 1;
    }
    if (!read_subset_font(argv[1], "rbttext_test_a.ttf", &subset_glyf) ||
        !read_subset_font(argv[1], "rbttext_subset_cff.otf", &subset_cff) ||
        !read_subset_font(argv[1], "rbttext_subset_cff_bombs.otf", &subset_bombs) ||
        !read_subset_font(argv[1], "rbttext_test_cff2.otf", &subset_cff2) ||
        !read_subset_font(argv[1], "rbttext_subset_deep_65.ttf", &subset_deep) || !make_forbidden())
    {
        printf("FAIL: the subset tests' fonts weren't read\n");
        return 1;
    }
    if (!alloc_fail_prepare((const void *)(uintptr_t)&run_path))
    {
        printf("FAIL: the test executable's image wasn't found\n");
        return 1;
    }
    run_path("outline face, borrowed", path_outline_borrowed, true);
    run_path("outline face, copied", path_outline_copied, true);
    run_path("LFF face", path_lff, true);
    run_path("SHX face", path_shx, false);
    check_pre_read();
    run_edges();
    run_outline("the variable 'a''s outline filled", font, font_size, false, false);
    run_outline("a VARC glyph's outline filled", leaves_font, leaves_font_size, false, true);
    run_outline("a VARC glyph's outline counted, then filled", leaves_font, leaves_font_size, true, true);
    run_subsets();
    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("rbttext_allocfail_tests: passed\n");
    return 0;
}
