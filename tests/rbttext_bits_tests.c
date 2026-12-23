// Rabbittus Text's "same bits on every platform" (rbttext.h): one layout and one
// saved atlas, built from the two fonts tests/rbttext_tests.c makes
// (written out to tests/data/rbttext with its --write-fonts), are compared
// by CRC-32 with the values first recorded on macOS. The sizes, spacing and
// width are deliberately not binary fractions, so rounding shows.
//
// A failure on one platform is a determinism bug, or a dependency that
// computes differently there (RBTTEXT_TODO.md): the values are never
// re-recorded to make one pass.
//
// Written in C, like rbttext_tests.c. Takes the data folder as its argument.

#include "text/rbttext.h"
#include "rbttext_sfnt_read.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("FAIL (%s:%d): %s\n", __FILE__, __LINE__, #condition);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

// Recorded on macOS (Apple clang 21, arm64), Debug and Release, 2026-10-29.
#define EXPECTED_LAYOUT_CRC 0x8F07D913u
#define EXPECTED_ATLAS_CRC 0x2144DF1Cu
// Added 2026-10-30, recorded on macOS: the CAD readers' arcs (LFF bulges,
// SHX octant, fractional and bulge arcs) and a variable font's glyph.
#define EXPECTED_STROKES_CRC 0x7520233Au
#define EXPECTED_VARIABLE_CRC 0x22AA3A3Cu
#define EXPECTED_ATLAS_SIZE 66192u
// Added 2026-12-22 (card A106), recorded on the Fedora desktop (GCC 15,
// x86-64), Debug and Release: each glyph's least max_edges that is OK
// (rbttext.h, "Edges"), the count compared on every machine. The layout's
// glyphs in its order, as little-endian uint32s, by CRC-32; the variable
// 'a''s as a number.
#define EXPECTED_LEAST_EDGES_CRC 0x3BD4512Du // 4 a rectangle, 1 a space or the empty .notdef
#define EXPECTED_VARIABLE_LEAST_EDGES 47u
// Added 2026-12-23 (card A111), recorded on the Fedora desktop (GCC 15,
// x86-64), Debug and Release: the outlines of the layout's glyphs in its
// order, then the CFF 'o', then the variable 'a' at weight 637, each segment
// as seven little-endian uint32s (the kind, then the floats' bits), by
// CRC-32. No VARC glyph: HarfBuzz turns one by libm (card A110, open).
#define EXPECTED_OUTLINE_CRC 0x5F388632u
// Added 2026-12-23 (card A112), recorded on the Fedora desktop (GCC 15 and
// Clang 21 agreeing, x86-64), Debug and Release: each subset's bytes
// (rbttext_face_write_subset()) by CRC-32, and its size. Re-recorded only in
// a commit changing HarfBuzz's pin, the changed copy or a test font, and
// named there.
typedef struct SubsetCase
{
    const char *font;
    uint32_t index;
    float weight; // 0: the face's default
    uint32_t codepoints[9]; // the glyphs by character, or (where codepoints[0] is 0) by id below
    uint32_t ids[9];
    uint32_t count;
    uint32_t crc, size;
} SubsetCase;
static const SubsetCase subset_cases[6] = {
    {"rbttext_test_a.ttf", 0, 0.0f, {0x61, 0x41}, {0}, 2, 0x790A94BBu, 512u}, // static TrueType
    {"rbttext_subset_cff.otf", 0, 0.0f, {0}, {1, 2, 3, 4, 5, 6, 7, 8, 9}, 9, 0x6E9584A1u, 788u}, // name-keyed CFF
    {"rbttext_subset_cid.otf", 0, 0.0f, {0}, {1, 3, 4, 5, 7, 9}, 6, 0x07CADDF1u, 732u}, // CID-keyed CFF
    {"rbttext_variable_abc.ttf", 0, 637.0f, {0x61, 0x62, 0x63}, {0}, 3, 0x33056633u, 848u}, // a glyf instance
    {"rbttext_test_ab.ttc", 1, 0.0f, {0x61, 0x4E00}, {0}, 2, 0x0A70522Cu, 488u}, // a TTC's second face
    {"rbttext_subset_cff_ops.otf", 0, 0.0f, {0}, {1}, 1, 0x26D6C7FAu, 480u}, // 12 21, reserved ops
};

static uint32_t crc32_of(uint32_t crc, const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    crc = ~crc;
    while (size--)
    {
        crc ^= *bytes++;
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static uint8_t *read_file(const char *dir, const char *name, size_t *out_size)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    uint8_t *data = NULL;
    if (fseek(file, 0, SEEK_END) == 0)
    {
        long size = ftell(file);
        if (size > 0 && fseek(file, 0, SEEK_SET) == 0)
        {
            data = (uint8_t *)malloc((size_t)size);
            if (data && fread(data, 1, (size_t)size, file) != (size_t)size)
            {
                free(data);
                data = NULL;
            }
            *out_size = (size_t)size;
        }
    }
    fclose(file);
    return data;
}

// Whether [glyph]'s size pass (pixels NULL) is OK at [max_edges].
static bool size_ok(rbttext_face face, uint32_t glyph, float pixels_per_em, float distance_range, uint32_t max_edges)
{
    RBTTEXT_GLYPH_GENERATE_DESC gd;
    memset(&gd, 0, sizeof(gd));
    gd.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    gd.face = face;
    gd.glyph = glyph;
    gd.pixels_per_em = pixels_per_em;
    gd.distance_range = distance_range;
    gd.max_edges = max_edges;
    RBTTEXT_GLYPH_IMAGE image;
    memset(&image, 0, sizeof(image));
    image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    return rbttext_generate_glyph(&gd, NULL, 0, &image, NULL) == RBT_RESULT_OK;
}

// The least max_edges at which [glyph]'s size pass is OK, by bisection
// over 1 to UINT32_MAX; 0 if it isn't OK at UINT32_MAX.
static uint32_t least_edges(rbttext_face face, uint32_t glyph, float pixels_per_em, float distance_range)
{
    if (!size_ok(face, glyph, pixels_per_em, distance_range, UINT32_MAX))
        return 0;
    uint32_t lo = 1, hi = UINT32_MAX;
    while (lo < hi)
    {
        const uint32_t mid = lo + (hi - lo) / 2;
        if (size_ok(face, glyph, pixels_per_em, distance_range, mid))
            hi = mid;
        else
            lo = mid + 1;
    }
    return lo;
}

// [crc] over [glyph]'s outline, each segment as seven little-endian uint32s.
static uint32_t outline_crc(rbttext_face face, uint32_t glyph, uint32_t crc)
{
    uint32_t count = 0;
    CHECK(rbttext_face_get_glyph_outline(face, glyph, UINT32_MAX, NULL, 0, &count, NULL) == RBT_RESULT_OK);
    if (!count)
        return crc;
    RBTTEXT_OUTLINE_SEGMENT *segments = (RBTTEXT_OUTLINE_SEGMENT *)malloc(count * sizeof(*segments));
    CHECK(segments != NULL);
    if (!segments)
        return crc;
    if (rbttext_face_get_glyph_outline(face, glyph, UINT32_MAX, segments, count, &count, NULL) != RBT_RESULT_OK)
    {
        CHECK(!"the outline filled");
        count = 0;
    }
    for (uint32_t i = 0; i < count; i++)
    {
        const float values[6] = {segments[i].x1, segments[i].y1, segments[i].x2,
                                 segments[i].y2, segments[i].x,  segments[i].y};
        uint32_t words[7];
        words[0] = (uint32_t)segments[i].kind;
        memcpy(&words[1], values, sizeof(values));
        for (int k = 0; k < 7; k++)
        {
            const uint8_t bytes[4] = {(uint8_t)words[k], (uint8_t)(words[k] >> 8), (uint8_t)(words[k] >> 16),
                                      (uint8_t)(words[k] >> 24)};
            crc = crc32_of(crc, bytes, 4);
        }
    }
    free(segments);
    return crc;
}

// Every stroke point of [face]'s glyphs for [codepoints], as bytes.
static uint32_t strokes_crc(rbttext_face face, const uint32_t *codepoints, int count, uint32_t crc)
{
    for (int i = 0; i < count; i++)
    {
        uint32_t glyph = 0;
        const RbtVec2 *points = NULL;
        const RBTTEXT_STROKE_POLYLINE *lines = NULL;
        uint32_t point_count = 0, line_count = 0;
        CHECK(rbttext_face_find_glyph(face, codepoints[i], &glyph) == RBT_RESULT_OK);
        CHECK(rbttext_face_get_glyph_strokes(face, glyph, &points, &point_count, &lines, &line_count) == RBT_RESULT_OK);
        for (uint32_t k = 0; k < point_count; k++)
        {
            uint32_t bits[2];
            memcpy(&bits[0], &points[k].x, 4);
            memcpy(&bits[1], &points[k].y, 4);
            for (int b = 0; b < 2; b++)
            {
                uint8_t bytes[4] = {(uint8_t)bits[b], (uint8_t)(bits[b] >> 8), (uint8_t)(bits[b] >> 16), (uint8_t)(bits[b] >> 24)};
                crc = crc32_of(crc, bytes, 4);
            }
        }
    }
    return crc;
}

// One subset case's CRC-32 and size; false (with a failure) when it can't be made.
static bool subset_crc(const char *dir, const SubsetCase *c, uint32_t *out_crc, uint64_t *out_size)
{
    *out_crc = 0;
    *out_size = 0;
    size_t size = 0;
    uint8_t *font = read_file(dir, c->font, &size);
    CHECK(font != NULL);
    if (!font)
        return false;
    RBTTEXT_VARIATION v = {0x77676874u, c->weight};
    RBTTEXT_FACE_DESC fd;
    memset(&fd, 0, sizeof(fd));
    fd.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    fd.data = font;
    fd.data_size = size;
    fd.collection_index = c->index;
    fd.variations = c->weight != 0.0f ? &v : NULL;
    fd.variation_count = c->weight != 0.0f ? 1 : 0;
    fd.max_data_size = UINT64_MAX; // no caps: the test's own fonts
    fd.max_faces = UINT32_MAX;
    fd.max_tables = UINT32_MAX;
    fd.max_glyphs = UINT32_MAX;
    fd.max_axes = UINT32_MAX;
    rbttext_face face = NULL;
    CHECK(rbttext_face_create(&fd, &face, NULL) == RBT_RESULT_OK);
    uint32_t glyphs[9];
    for (uint32_t i = 0; face && i < c->count; i++)
    {
        glyphs[i] = c->ids[i];
        if (c->codepoints[0] != 0)
            CHECK(rbttext_face_find_glyph(face, c->codepoints[i], &glyphs[i]) == RBT_RESULT_OK);
    }
    bool ok = false;
    uint64_t subset_size = 0;
    if (face)
    {
        const RBT_RESULT result = rbttext_face_write_subset(face, glyphs, c->count, UINT64_MAX, NULL, 0, &subset_size,
                                                            NULL);
        CHECK(result == RBT_RESULT_OK);
        uint8_t *bytes = result == RBT_RESULT_OK ? (uint8_t *)malloc((size_t)subset_size) : NULL;
        if (bytes && rbttext_face_write_subset(face, glyphs, c->count, UINT64_MAX, bytes, subset_size, &subset_size,
                                               NULL) == RBT_RESULT_OK)
        {
            const SfntBytes sfnt = {bytes, subset_size};
            CHECK(sfnt_glyph_count(sfnt) > 0); // an sfnt the reader reads
            *out_crc = crc32_of(0, bytes, (size_t)subset_size);
            *out_size = subset_size;
            ok = true;
        }
        free(bytes);
    }
    rbttext_face_destroy(face);
    free(font);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        printf("rbttext_bits_tests <data folder>\n");
        return 1;
    }
    size_t size_a = 0, size_b = 0;
    uint8_t *font_a = read_file(argv[1], "rbttext_test_a.ttf", &size_a);
    uint8_t *font_b = read_file(argv[1], "rbttext_test_b.ttf", &size_b);
    CHECK(font_a != NULL);
    CHECK(font_b != NULL);
    if (!font_a || !font_b)
        return 1;

    rbttext_face faces[2] = {NULL, NULL};
    RBTTEXT_FACE_DESC face_desc;
    memset(&face_desc, 0, sizeof(face_desc));
    face_desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    face_desc.data = font_a;
    face_desc.data_size = size_a;
    face_desc.max_data_size = UINT64_MAX; // no caps: the test's own fonts
    face_desc.max_faces = UINT32_MAX;
    face_desc.max_tables = UINT32_MAX;
    face_desc.max_glyphs = UINT32_MAX;
    face_desc.max_axes = UINT32_MAX;
    CHECK(rbttext_face_create(&face_desc, &faces[0], NULL) == RBT_RESULT_OK);
    face_desc.data = font_b;
    face_desc.data_size = size_b;
    CHECK(rbttext_face_create(&face_desc, &faces[1], NULL) == RBT_RESULT_OK);

    RBTTEXT_CHAIN_DESC chain_desc;
    memset(&chain_desc, 0, sizeof(chain_desc));
    chain_desc.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    chain_desc.faces = faces;
    chain_desc.face_count = 2;
    rbttext_chain chain = NULL;
    CHECK(rbttext_chain_create(&chain_desc, &chain, NULL) == RBT_RESULT_OK);

    // Ligature, kerning, fallback, .notdef, Hebrew, Han, wrapping, CR LF.
    const char *text = "fi AV az\naQ a\xD7\x90\xD7\x91 aa aa aa \xE4\xB8\x80 ab\r\nba";
    RBTTEXT_LAYOUT_DESC layout_desc;
    memset(&layout_desc, 0, sizeof(layout_desc));
    layout_desc.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_DESC;
    layout_desc.chain = chain;
    layout_desc.text = text;
    layout_desc.text_size = (uint32_t)strlen(text);
    layout_desc.direction = RBTTEXT_DIRECTION_AUTO;
    layout_desc.features = RBTTEXT_FEATURE_KERNING | RBTTEXT_FEATURE_LIGATURES;
    layout_desc.em_size = 13.7f;
    layout_desc.max_width = 41.3f;
    layout_desc.align = RBTTEXT_ALIGN_CENTER;
    layout_desc.line_spacing = 1.15f;
    layout_desc.letter_spacing = 0.3f;
    rbttext_layout layout = NULL;
    CHECK(rbttext_layout_create(&layout) == RBT_RESULT_OK);
    CHECK(rbttext_layout_build(layout, &layout_desc, NULL) == RBT_RESULT_OK);
    const RBTTEXT_GLYPH *glyphs = NULL;
    const RBTTEXT_LINE *lines = NULL;
    const RBTTEXT_RUN *runs = NULL;
    uint32_t glyph_count = 0, line_count = 0, run_count = 0;
    CHECK(rbttext_layout_get_glyphs(layout, &glyphs, &glyph_count) == RBT_RESULT_OK);
    CHECK(rbttext_layout_get_lines(layout, &lines, &line_count) == RBT_RESULT_OK);
    CHECK(rbttext_layout_get_runs(layout, &runs, &run_count) == RBT_RESULT_OK);
    uint32_t layout_crc = crc32_of(0, glyphs, glyph_count * sizeof(RBTTEXT_GLYPH));
    layout_crc = crc32_of(layout_crc, lines, line_count * sizeof(RBTTEXT_LINE));
    layout_crc = crc32_of(layout_crc, runs, run_count * sizeof(RBTTEXT_RUN));

    RBTTEXT_ATLAS_DESC atlas_desc;
    memset(&atlas_desc, 0, sizeof(atlas_desc));
    atlas_desc.base.type = RBT_STRUCT_TYPE_TEXT_ATLAS_DESC;
    atlas_desc.pixels_per_em = 37.5f;
    atlas_desc.distance_range = 6.0f;
    atlas_desc.page_width = 128;
    atlas_desc.page_height = 128;
    atlas_desc.max_pages = 8;
    atlas_desc.max_edges = UINT32_MAX; // no cap: the test's own fonts
    rbttext_atlas atlas = NULL;
    CHECK(rbttext_atlas_create(&atlas_desc, &atlas, NULL) == RBT_RESULT_OK);
    CHECK(rbttext_atlas_add_layout(atlas, layout, NULL) == RBT_RESULT_OK);
    uint64_t saved_size = 0;
    CHECK(rbttext_atlas_save(atlas, faces, 2, NULL, 0, &saved_size, NULL) == RBT_RESULT_OK);
    uint8_t *saved = (uint8_t *)malloc(saved_size ? (size_t)saved_size : 1);
    CHECK(saved != NULL);
    uint32_t atlas_crc = 0;
    if (saved)
    {
        CHECK(rbttext_atlas_save(atlas, faces, 2, saved, saved_size, &saved_size, NULL) == RBT_RESULT_OK);
        atlas_crc = crc32_of(0, saved, (size_t)saved_size);
    }

    // Each layout glyph's least cap, at the atlas's settings.
    uint32_t least_crc = 0;
    printf("rbttext_bits_tests: least max_edges, by glyph:");
    for (uint32_t i = 0; i < glyph_count; i++)
    {
        const uint32_t least = least_edges(faces[glyphs[i].face_index], glyphs[i].glyph, atlas_desc.pixels_per_em,
                                           atlas_desc.distance_range);
        const uint8_t bytes[4] = {(uint8_t)least, (uint8_t)(least >> 8), (uint8_t)(least >> 16), (uint8_t)(least >> 24)};
        least_crc = crc32_of(least_crc, bytes, 4);
        printf(" %u", least);
    }
    printf("\n");

    printf("rbttext_bits_tests: layout of %u glyphs, %u lines, %u runs: CRC-32 %08X (expected %08X)\n", glyph_count,
           line_count, run_count, layout_crc, EXPECTED_LAYOUT_CRC);
    printf("rbttext_bits_tests: saved atlas of %llu bytes: CRC-32 %08X (expected %08X)\n",
           (unsigned long long)saved_size, atlas_crc, EXPECTED_ATLAS_CRC);
    CHECK(layout_crc == EXPECTED_LAYOUT_CRC);
    CHECK(saved_size == EXPECTED_ATLAS_SIZE);
    CHECK(atlas_crc == EXPECTED_ATLAS_CRC);
    printf("rbttext_bits_tests: least max_edges: CRC-32 %08X (expected %08X)\n", least_crc, EXPECTED_LEAST_EDGES_CRC);
    CHECK(least_crc == EXPECTED_LEAST_EDGES_CRC);

    // The outlines: the layout's glyphs, then the CFF 'o' (the variable 'a'
    // below).
    uint32_t outlines = 0;
    for (uint32_t i = 0; i < glyph_count; i++)
        outlines = outline_crc(faces[glyphs[i].face_index], glyphs[i].glyph, outlines);
    {
        size_t size_c = 0;
        uint8_t *font_c = read_file(argv[1], "rbttext_test_cff.otf", &size_c);
        CHECK(font_c != NULL);
        face_desc.data = font_c;
        face_desc.data_size = size_c;
        rbttext_face face = NULL;
        if (font_c)
            CHECK(rbttext_face_create(&face_desc, &face, NULL) == RBT_RESULT_OK);
        uint32_t glyph = 0;
        if (face && rbttext_face_find_glyph(face, 0x6F, &glyph) == RBT_RESULT_OK)
            outlines = outline_crc(face, glyph, outlines);
        rbttext_face_destroy(face);
        free(font_c);
    }

    // The CAD readers' arcs: awkward bulges and a fine tolerance in LFF;
    // octant, fractional and bulge arcs in SHX.
    uint32_t strokes = 0;
    {
        const char *lff = "[0041] A\n0,0;3.7,9,A0.37;7.1,0.3,A-1.3;1,1,A2.5\n";
        RBTTEXT_LFF_FACE_DESC d;
        memset(&d, 0, sizeof(d));
        d.base.type = RBT_STRUCT_TYPE_TEXT_LFF_FACE_DESC;
        d.data = lff;
        d.data_size = strlen(lff);
        d.units_per_em = 9.3f;
        d.arc_tolerance = 0.0013f;
        d.metrics.ascender = 1.0f;
        d.metrics.descender = -0.3f;
        d.max_data_size = UINT64_MAX; // no caps: the test's own font
        d.max_glyphs = UINT32_MAX;
        d.max_points = UINT32_MAX;
        rbttext_face face = NULL;
        CHECK(rbttext_face_create_lff(&d, &face, NULL) == RBT_RESULT_OK);
        const uint32_t cps[1] = {0x41};
        if (face)
            strokes = strokes_crc(face, cps, 1, strokes);
        rbttext_face_destroy(face);
    }
    {
        static const uint8_t shx[] = {
            'A', 'u', 't', 'o', 'C', 'A', 'D', '-', '8', '6', ' ', 's', 'h', 'a', 'p', 'e', 's', ' ', '1', '.', '0', '\r', '\n', 0x1a,
            0, 0, 0x41, 0, 2, 0,
            0, 0, 6, 0,          // shape 0, 6 bytes
            0x41, 0, 22, 0,      // shape 'A', 22 bytes
            't', 0, 13, 3, 0, 0,
            'A', 0, 2, 8, 13, 0, 1, 11, 37, 201, 0, 13, 0x23, 10, 7, 0x91, 12, 9, 0xF5, 0x51, 0x42, 0};
        RBTTEXT_SHX_FACE_DESC d;
        memset(&d, 0, sizeof(d));
        d.base.type = RBT_STRUCT_TYPE_TEXT_SHX_FACE_DESC;
        d.data = shx;
        d.data_size = sizeof(shx);
        d.arc_tolerance = 0.0007f;
        d.max_data_size = UINT64_MAX;
        d.max_glyphs = UINT32_MAX;
        d.max_points = UINT32_MAX;
        d.max_steps = UINT32_MAX;
        rbttext_face face = NULL;
        CHECK(rbttext_face_create_shx(&d, &face, NULL) == RBT_RESULT_OK);
        const uint32_t cps[1] = {0x41};
        if (face)
            strokes = strokes_crc(face, cps, 1, strokes);
        rbttext_face_destroy(face);
    }
    // A variable font between its masters: Roboto's 'a' at weight 637.
    uint32_t variable = 0;
    uint32_t variable_least = 0;
    {
        size_t size_v = 0;
        uint8_t *font_v = read_file(argv[1], "rbttext_variable_abc.ttf", &size_v);
        CHECK(font_v != NULL);
        RBTTEXT_VARIATION v = {0x77676874u, 637.0f};
        RBTTEXT_FACE_DESC fd;
        memset(&fd, 0, sizeof(fd));
        fd.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
        fd.data = font_v;
        fd.data_size = size_v;
        fd.variations = &v;
        fd.variation_count = 1;
        fd.max_data_size = UINT64_MAX; // no caps: the test's own fonts
        fd.max_faces = UINT32_MAX;
        fd.max_tables = UINT32_MAX;
        fd.max_glyphs = UINT32_MAX;
        fd.max_axes = UINT32_MAX;
        rbttext_face face = NULL;
        if (font_v)
            CHECK(rbttext_face_create(&fd, &face, NULL) == RBT_RESULT_OK);
        uint32_t glyph = 0;
        if (face && rbttext_face_find_glyph(face, 0x61, &glyph) == RBT_RESULT_OK)
        {
            RBTTEXT_GLYPH_GENERATE_DESC gd;
            memset(&gd, 0, sizeof(gd));
            gd.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
            gd.face = face;
            gd.glyph = glyph;
            gd.pixels_per_em = 37.3f;
            gd.distance_range = 4.7f;
            gd.max_edges = UINT32_MAX;
            RBTTEXT_GLYPH_IMAGE image;
            memset(&image, 0, sizeof(image));
            image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
            CHECK(rbttext_generate_glyph(&gd, NULL, 0, &image, NULL) == RBT_RESULT_OK);
            const size_t bytes = (size_t)image.width * image.height * 4;
            uint8_t *pixels = (uint8_t *)malloc(bytes ? bytes : 1);
            if (pixels && rbttext_generate_glyph(&gd, pixels, bytes, &image, NULL) == RBT_RESULT_OK)
                variable = crc32_of(0, pixels, bytes);
            free(pixels);
            variable_least = least_edges(face, glyph, gd.pixels_per_em, gd.distance_range);
            outlines = outline_crc(face, glyph, outlines);
        }
        rbttext_face_destroy(face);
        free(font_v);
    }
    printf("rbttext_bits_tests: CAD arcs: CRC-32 %08X (expected %08X)\n", strokes, EXPECTED_STROKES_CRC);
    printf("rbttext_bits_tests: variable 'a': CRC-32 %08X (expected %08X)\n", variable, EXPECTED_VARIABLE_CRC);
    CHECK(strokes == EXPECTED_STROKES_CRC);
    CHECK(variable == EXPECTED_VARIABLE_CRC);
    printf("rbttext_bits_tests: variable 'a''s least max_edges: %u (expected %u)\n", variable_least,
           EXPECTED_VARIABLE_LEAST_EDGES);
    CHECK(variable_least == EXPECTED_VARIABLE_LEAST_EDGES);
    printf("rbttext_bits_tests: outlines: CRC-32 %08X (expected %08X)\n", outlines, EXPECTED_OUTLINE_CRC);
    CHECK(outlines == EXPECTED_OUTLINE_CRC);
    for (int i = 0; i < 6; i++)
    {
        const SubsetCase *c = &subset_cases[i];
        uint32_t crc = 0;
        uint64_t size = 0;
        CHECK(subset_crc(argv[1], c, &crc, &size));
        printf("rbttext_bits_tests: subset of %s, face %u: CRC-32 %08X, %llu bytes (expected %08X, %u)\n", c->font,
               c->index, crc, (unsigned long long)size, c->crc, c->size);
        CHECK(crc == c->crc);
        CHECK(size == c->size);
    }

    free(saved);
    rbttext_atlas_destroy(atlas);
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    rbttext_face_destroy(faces[0]);
    rbttext_face_destroy(faces[1]);
    free(font_a);
    free(font_b);
    return failures ? 1 : 0;
}
