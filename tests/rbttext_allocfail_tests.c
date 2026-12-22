// Rabbittus Text's face creates failing for want of memory (card A99): an
// outline face (rbttext_face_create(), its bytes borrowed and copied) and
// an LFF face (rbttext_face_create_lff(), with a reference and an arc) are
// each made once whole to count the allocations of ours, then again failing
// their Nth allocation for every N. Each run returns RBT_RESULT_OUT_OF_MEMORY
// or RBT_RESULT_OK (HarfBuzz may do without an allocation it was refused),
// and leaves nothing of ours allocated once the face, if any, is destroyed.
// HarfBuzz answering a failed allocation as RBT_RESULT_TEXT_NOT_A_FONT is
// listed, not failed (the draft's "Tests"). Then the outline pre-read is
// shown to allocate nothing: a face refused by its caps after the pre-read
// makes only the face's and the blob's allocations (and the copy's, with
// copy_data). tests/rbtarchive_allocfail.h says how each platform's
// allocations are failed; under a sanitizer the test reports itself skipped.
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

// ---- Running them -----------------------------------------------------------------

typedef RBT_RESULT (*path_fn)(void);

// The path once whole, then failing each of its allocations in turn.
static void run_path(const char *name, path_fn path)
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
        else if (result == RBT_RESULT_TEXT_NOT_A_FONT)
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
    if (argc != 2 || !read_font(argv[1]))
    {
        printf("FAIL: the tests' data folder wasn't given, or its variable font wasn't read\n");
        return 1;
    }
    if (!alloc_fail_prepare((const void *)(uintptr_t)&run_path))
    {
        printf("FAIL: the test executable's image wasn't found\n");
        return 1;
    }
    run_path("outline face, borrowed", path_outline_borrowed);
    run_path("outline face, copied", path_outline_copied);
    run_path("LFF face", path_lff);
    check_pre_read();
    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("rbttext_allocfail_tests: passed\n");
    return 0;
}
