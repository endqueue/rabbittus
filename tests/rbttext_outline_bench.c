// What a glyph's outline costs, and what the atlas's drawing of one does
// (card A111): run by hand in Release, built but not registered as a test.
//
//   rbttext_outline_bench <data folder>
//
// Each line is 11 runs after a warm-up: the median, the least and the most,
// in microseconds a call. Typical: a text glyph (Roboto's variable 'a' at
// weight 637). Worst: rbttext_varc_budget.ttf's 'a', which spends HarfBuzz's
// whole work budget, once a draw. The atlas's drawing is timed by the size
// pass of rbttext_generate_glyph() (no pixels), which draws the outline
// through the same callbacks, and by the whole of a glyph's generation.
//
// Built with RBTTEXT_BENCH_ATLAS_ONLY defined, it times the atlas's drawing
// alone, so the same file measures a library from before the outline call.
//
// Written in C, as the tests of C headers are.

#include "text/rbttext.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RUNS 11

static double now_us(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}

static int compare(const void *a, const void *b)
{
    const double x = *(const double *)a;
    const double y = *(const double *)b;
    return (x > y) - (x < y);
}

// One glyph of a font, and what a call on it takes.
typedef struct subject
{
    rbttext_face face;
    uint32_t glyph;
    void *memory;      // the pixels or the segments a call fills
    uint64_t capacity; // bytes for pixels, elements for segments; 0 to only size or count
    uint32_t cap;      // max_edges or max_segments
    RBT_RESULT expected;
} subject;

typedef RBT_RESULT (*timed_call)(const subject *s);

static RBT_RESULT call_generate(const subject *s)
{
    RBTTEXT_GLYPH_GENERATE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    desc.face = s->face;
    desc.glyph = s->glyph;
    desc.pixels_per_em = 32.0f;
    desc.distance_range = 4.0f;
    desc.max_edges = s->cap;
    RBTTEXT_GLYPH_IMAGE image;
    memset(&image, 0, sizeof(image));
    image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    return rbttext_generate_glyph(&desc, s->memory, s->capacity, &image, NULL);
}

#ifndef RBTTEXT_BENCH_ATLAS_ONLY
static RBT_RESULT call_outline(const subject *s)
{
    uint32_t count = 0;
    return rbttext_face_get_glyph_outline(s->face, s->glyph, s->cap, (RBTTEXT_OUTLINE_SEGMENT *)s->memory,
                                          (uint32_t)s->capacity, &count, NULL);
}
#endif

static int failures = 0;

// [calls] calls a run, one run to warm up, then RUNS.
static void measure(const char *what, timed_call call, const subject *s, int calls)
{
    double runs[RUNS];
    for (int run = -1; run < RUNS; run++)
    {
        const double start = now_us();
        for (int i = 0; i < calls; i++)
        {
            if (call(s) != s->expected)
                failures++;
        }
        if (run >= 0)
            runs[run] = (now_us() - start) / calls;
    }
    qsort(runs, RUNS, sizeof(runs[0]), compare);
    printf("%-58s %12.3f %12.3f %12.3f\n", what, runs[RUNS / 2], runs[0], runs[RUNS - 1]);
}

static uint8_t *read_file(const char *dir, const char *name, size_t *out_size)
{
    static uint8_t block[1 << 16];
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    *out_size = fread(block, 1, sizeof(block), file);
    fclose(file);
    uint8_t *data = (uint8_t *)malloc(*out_size ? *out_size : 1);
    if (data)
        memcpy(data, block, *out_size);
    return data;
}

// A subject of [name]'s glyph for [codepoint], the face copying the bytes.
static subject open_subject(const char *dir, const char *name, uint32_t codepoint, const RBTTEXT_VARIATION *variation)
{
    subject s;
    memset(&s, 0, sizeof(s));
    s.cap = UINT32_MAX;
    size_t size = 0;
    uint8_t *data = read_file(dir, name, &size);
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = data;
    desc.data_size = size;
    desc.copy_data = true;
    desc.variations = variation;
    desc.variation_count = variation ? 1 : 0;
    desc.max_data_size = UINT64_MAX; // no caps: the bench's own fonts
    desc.max_faces = UINT32_MAX;
    desc.max_tables = UINT32_MAX;
    desc.max_glyphs = UINT32_MAX;
    desc.max_axes = UINT32_MAX;
    if (!data || rbttext_face_create(&desc, &s.face, NULL) != RBT_RESULT_OK ||
        rbttext_face_find_glyph(s.face, codepoint, &s.glyph) != RBT_RESULT_OK)
    {
        printf("couldn't open %s/%s\n", dir, name);
        exit(1);
    }
    free(data);
    return s;
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        printf("rbttext_outline_bench <data folder>\n");
        return 1;
    }
    const RBTTEXT_VARIATION weight = {0x77676874u, 637.0f};
    subject text = open_subject(argv[1], "rbttext_variable_abc.ttf", 'a', &weight);
    subject leaf = open_subject(argv[1], "rbttext_varc_edges.ttf", 'b', NULL);
    subject plain = open_subject(argv[1], "rbttext_test_a.ttf", 'a', NULL);
    printf("%-58s %12s %12s %12s\n", "microseconds a call, 11 runs", "median", "least", "most");

    // The atlas's drawing.
    measure("atlas, size pass: a square", call_generate, &plain, 20000);
    measure("atlas, size pass: a text glyph (variable 'a')", call_generate, &text, 5000);
    measure("atlas, size pass: a glyph of 1,000 lines", call_generate, &leaf, 500);
    static uint8_t pixels[1 << 20];
    text.memory = pixels;
    text.capacity = sizeof(pixels);
    measure("atlas, generated whole: a text glyph at 32 pixels an em", call_generate, &text, 50);

#ifndef RBTTEXT_BENCH_ATLAS_ONLY
    static RBTTEXT_OUTLINE_SEGMENT segments[2048];
    text.memory = NULL;
    text.capacity = 0;
    measure("outline, counted: a text glyph (variable 'a')", call_outline, &text, 5000);
    text.memory = segments;
    text.capacity = 2048;
    measure("outline, filled: a text glyph", call_outline, &text, 5000);
    leaf.memory = segments;
    leaf.capacity = 2048;
    measure("outline, filled: a glyph of 1,000 lines", call_outline, &leaf, 500);
    subject budget = open_subject(argv[1], "rbttext_varc_budget.ttf", 'a', NULL);
    budget.cap = 1u << 18;
    budget.expected = RBT_RESULT_LIMIT;
    measure("outline, refused at the whole work budget", call_outline, &budget, 5);
    rbttext_face_destroy(budget.face);
#endif
    rbttext_face_destroy(plain.face);
    rbttext_face_destroy(leaf.face);
    rbttext_face_destroy(text.face);
    if (failures)
        printf("%d call(s) gave another result than expected\n", failures);
    return failures ? 1 : 0;
}
