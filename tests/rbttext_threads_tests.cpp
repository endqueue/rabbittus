// Rabbittus Text's calls that only read a face, overlapping (rbttext.h,
// "Threads"): four threads each take every glyph's outline of one variable
// face (rbttext_face_get_glyph_outline(), counted then filled) beside two
// that generate its glyphs (rbttext_generate_glyph()), and every result is
// the bytes one thread alone gets from a face of its own. Each round makes
// the shared face anew, so the face's first draws, which make HarfBuzz's
// scratch and load its tables, overlap too.
//
// C++ only for std::thread and std::atomic, which C has no portable form of
// on every compiler the workspace builds with; it calls the C API only, as
// rbttext_tests.c does. Run under -tsan too (its ctest label is `threads`).
//
// Takes the data folder as its argument.

#include "text/rbttext.h"

#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <thread>
#include <vector>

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

static const uint32_t MAX_SEGMENTS = 1u << 14;
static const int OUTLINE_THREADS = 4;
static const int GENERATE_THREADS = 2;
static const int ROUNDS = 20;
static const int PASSES = 4; // each thread's, over every glyph, a round

struct glyph_results
{
    std::vector<RBTTEXT_OUTLINE_SEGMENT> outline;
    std::vector<uint8_t> pixels;
};

static bool take_outline(rbttext_face face, uint32_t glyph, std::vector<RBTTEXT_OUTLINE_SEGMENT> *out)
{
    uint32_t count = 0;
    if (rbttext_face_get_glyph_outline(face, glyph, MAX_SEGMENTS, nullptr, 0, &count, nullptr) != RBT_RESULT_OK)
        return false;
    out->assign(count, RBTTEXT_OUTLINE_SEGMENT{});
    if (count == 0)
        return true;
    uint32_t filled = 0;
    return rbttext_face_get_glyph_outline(face, glyph, MAX_SEGMENTS, out->data(), count, &filled, nullptr) ==
               RBT_RESULT_OK &&
           filled == count;
}

static bool generate(rbttext_face face, uint32_t glyph, std::vector<uint8_t> *out)
{
    RBTTEXT_GLYPH_GENERATE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_GENERATE_DESC;
    desc.face = face;
    desc.glyph = glyph;
    desc.pixels_per_em = 24.0f;
    desc.distance_range = 4.0f;
    desc.max_edges = UINT32_MAX; // no cap: the test's own font
    RBTTEXT_GLYPH_IMAGE image;
    memset(&image, 0, sizeof(image));
    image.base.type = RBT_STRUCT_TYPE_TEXT_GLYPH_IMAGE;
    if (rbttext_generate_glyph(&desc, nullptr, 0, &image, nullptr) != RBT_RESULT_OK)
        return false;
    out->assign((size_t)image.width * image.height * 4, 0);
    if (out->empty())
        return true;
    return rbttext_generate_glyph(&desc, out->data(), out->size(), &image, nullptr) == RBT_RESULT_OK;
}

static bool same_outline(const std::vector<RBTTEXT_OUTLINE_SEGMENT> &a, const std::vector<RBTTEXT_OUTLINE_SEGMENT> &b)
{
    return a.size() == b.size() && (a.empty() || memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
}

static std::vector<uint8_t> read_file(const char *dir, const char *name)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    std::vector<uint8_t> bytes;
    FILE *file = fopen(path, "rb");
    if (!file)
        return bytes;
    uint8_t block[4096];
    size_t got = 0;
    while ((got = fread(block, 1, sizeof(block), file)) > 0)
        bytes.insert(bytes.end(), block, block + got);
    fclose(file);
    return bytes;
}

// The variable face at a weight between its masters, so its outlines come
// through HarfBuzz's variation scratch.
static rbttext_face open_face(const std::vector<uint8_t> &font)
{
    const RBTTEXT_VARIATION weight = {0x77676874u, 637.0f};
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = font.data();
    desc.data_size = font.size();
    desc.variations = &weight;
    desc.variation_count = 1;
    desc.max_data_size = UINT64_MAX; // no caps: the test's own font
    desc.max_faces = UINT32_MAX;
    desc.max_tables = UINT32_MAX;
    desc.max_glyphs = UINT32_MAX;
    desc.max_axes = UINT32_MAX;
    rbttext_face face = nullptr;
    CHECK(rbttext_face_create(&desc, &face, nullptr) == RBT_RESULT_OK);
    return face;
}

int main(int argc, char **argv)
{
    if (argc != 2)
    {
        printf("rbttext_threads_tests <data folder>\n");
        return 1;
    }
    const std::vector<uint8_t> font = read_file(argv[1], "rbttext_variable_abc.ttf");
    CHECK(!font.empty());
    if (font.empty())
        return 1;

    // One thread's alone.
    rbttext_face alone = open_face(font);
    if (!alone)
        return 1;
    RBTTEXT_FACE_METRICS metrics;
    memset(&metrics, 0, sizeof(metrics));
    metrics.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    CHECK(rbttext_face_get_metrics(alone, &metrics) == RBT_RESULT_OK);
    std::vector<glyph_results> expected(metrics.glyph_count);
    size_t segments = 0;
    for (uint32_t g = 0; g < metrics.glyph_count; g++)
    {
        CHECK(take_outline(alone, g, &expected[g].outline));
        CHECK(generate(alone, g, &expected[g].pixels));
        segments += expected[g].outline.size();
    }
    rbttext_face_destroy(alone);
    CHECK(segments > 0);

    std::atomic<uint32_t> wrong_outlines{0};
    std::atomic<uint32_t> wrong_images{0};
    for (int round = 0; round < ROUNDS; round++)
    {
        rbttext_face face = open_face(font);
        if (!face)
            return 1;
        std::atomic<int> ready{0};
        const int thread_count = OUTLINE_THREADS + GENERATE_THREADS;
        std::vector<std::thread> threads;
        for (int t = 0; t < thread_count; t++)
        {
            threads.emplace_back([&, t] {
                ready.fetch_add(1);
                while (ready.load() < thread_count)
                    std::this_thread::yield();
                glyph_results got;
                for (int pass = 0; pass < PASSES; pass++)
                {
                    for (uint32_t i = 0; i < metrics.glyph_count; i++)
                    {
                        const uint32_t g = (i + (uint32_t)t) % metrics.glyph_count;
                        if (t < OUTLINE_THREADS)
                        {
                            if (!take_outline(face, g, &got.outline) || !same_outline(got.outline, expected[g].outline))
                                wrong_outlines.fetch_add(1);
                        }
                        else if (!generate(face, g, &got.pixels) || got.pixels != expected[g].pixels)
                            wrong_images.fetch_add(1);
                    }
                }
            });
        }
        for (std::thread &thread : threads)
            thread.join();
        rbttext_face_destroy(face);
    }
    CHECK(wrong_outlines.load() == 0);
    CHECK(wrong_images.load() == 0);
    printf("rbttext_threads_tests: %d rounds of %d threads taking outlines beside %d generating: %u outlines and %u "
           "images wrong\n",
           ROUNDS, OUTLINE_THREADS, GENERATE_THREADS, wrong_outlines.load(), wrong_images.load());
    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
