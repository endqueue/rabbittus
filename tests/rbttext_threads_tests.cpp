// Rabbittus Text's calls that only read a face, overlapping (rbttext.h,
// "Threads"): four threads each take every glyph's outline of one variable
// face (rbttext_face_get_glyph_outline(), counted then filled) beside two
// that generate its glyphs (rbttext_generate_glyph()), and every result is
// the bytes one thread alone gets from a face of its own. Each round makes
// the shared face anew, so the face's first draws, which make HarfBuzz's
// scratch and load its tables, overlap too; the same on a CFF2 face, whose
// Font DICTs its first draw reads. Then a face's subset (card
// A112, rbttext_face_write_subset()): on the variable face and on a CFF
// face (whose subset draws its glyphs first), two threads subsetting one
// face beside one that shapes a layout from it and generates its glyphs,
// every subset the bytes one thread alone writes. Last, two threads each
// drawing, and subsetting, a face of its own.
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

static bool write_subset(rbttext_face face, const uint32_t *glyphs, uint32_t count, std::vector<uint8_t> *out)
{
    uint64_t size = 0;
    if (rbttext_face_write_subset(face, glyphs, count, UINT64_MAX, nullptr, 0, &size, nullptr) != RBT_RESULT_OK)
        return false;
    out->assign((size_t)size, 0);
    uint64_t written = 0;
    return rbttext_face_write_subset(face, glyphs, count, UINT64_MAX, out->data(), size, &written, nullptr) ==
               RBT_RESULT_OK &&
           written == size;
}

// A layout of [text] on a chain of [face] alone, built and destroyed.
static bool shape(rbttext_face face, const char *text)
{
    RBTTEXT_CHAIN_DESC chain_desc;
    memset(&chain_desc, 0, sizeof(chain_desc));
    chain_desc.base.type = RBT_STRUCT_TYPE_TEXT_CHAIN_DESC;
    chain_desc.faces = &face;
    chain_desc.face_count = 1;
    rbttext_chain chain = nullptr;
    if (rbttext_chain_create(&chain_desc, &chain, nullptr) != RBT_RESULT_OK)
        return false;
    RBTTEXT_LAYOUT_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_LAYOUT_DESC;
    desc.chain = chain;
    desc.text = text;
    desc.text_size = (uint32_t)strlen(text);
    desc.direction = RBTTEXT_DIRECTION_AUTO;
    desc.features = RBTTEXT_FEATURE_KERNING | RBTTEXT_FEATURE_LIGATURES;
    desc.em_size = 12.0f;
    desc.max_width = 1000.0f;
    desc.align = RBTTEXT_ALIGN_START;
    desc.line_spacing = 1.0f;
    rbttext_layout layout = nullptr;
    bool ok = rbttext_layout_create(&layout) == RBT_RESULT_OK &&
              rbttext_layout_build(layout, &desc, nullptr) == RBT_RESULT_OK;
    rbttext_layout_destroy(layout);
    rbttext_chain_destroy(chain);
    return ok;
}

static const int SUBSET_THREADS = 2;
static const int SUBSET_ROUNDS = 10;

// Two threads subsetting [glyphs] of a face made anew each round beside one
// shaping [text] and generating every glyph; the wrong results counted.
static uint32_t overlap_subsets(rbttext_face (*make)(const std::vector<uint8_t> &), const std::vector<uint8_t> &font,
                                const uint32_t *glyphs, uint32_t count, const char *text)
{
    rbttext_face alone = make(font);
    if (!alone)
        return 1;
    std::vector<uint8_t> expected;
    CHECK(write_subset(alone, glyphs, count, &expected));
    RBTTEXT_FACE_METRICS metrics;
    memset(&metrics, 0, sizeof(metrics));
    metrics.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    CHECK(rbttext_face_get_metrics(alone, &metrics) == RBT_RESULT_OK);
    std::vector<std::vector<uint8_t>> pixels(metrics.glyph_count);
    for (uint32_t g = 0; g < metrics.glyph_count; g++)
        CHECK(generate(alone, g, &pixels[g]));
    rbttext_face_destroy(alone);
    if (expected.empty())
        return 1;
    std::atomic<uint32_t> wrong{0};
    for (int round = 0; round < SUBSET_ROUNDS; round++)
    {
        rbttext_face face = make(font);
        if (!face)
            return 1;
        std::atomic<int> ready{0};
        const int thread_count = SUBSET_THREADS + 1;
        std::vector<std::thread> threads;
        for (int t = 0; t < thread_count; t++)
        {
            threads.emplace_back([&, t] {
                ready.fetch_add(1);
                while (ready.load() < thread_count)
                    std::this_thread::yield();
                for (int pass = 0; pass < PASSES; pass++)
                {
                    if (t < SUBSET_THREADS)
                    {
                        std::vector<uint8_t> got;
                        if (!write_subset(face, glyphs, count, &got) || got != expected)
                            wrong.fetch_add(1);
                        continue;
                    }
                    if (!shape(face, text))
                        wrong.fetch_add(1);
                    std::vector<uint8_t> got;
                    for (uint32_t g = 0; g < metrics.glyph_count; g++)
                    {
                        if (!generate(face, g, &got) || got != pixels[g])
                            wrong.fetch_add(1);
                    }
                }
            });
        }
        for (std::thread &thread : threads)
            thread.join();
        rbttext_face_destroy(face);
    }
    return wrong.load();
}

// A face as its file has it: the CFF and CFF2 ones.
static rbttext_face open_plain_face(const std::vector<uint8_t> &font)
{
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = font.data();
    desc.data_size = font.size();
    desc.max_data_size = UINT64_MAX; // no caps: the test's own font
    desc.max_faces = UINT32_MAX;
    desc.max_tables = UINT32_MAX;
    desc.max_glyphs = UINT32_MAX;
    desc.max_axes = UINT32_MAX;
    rbttext_face face = nullptr;
    CHECK(rbttext_face_create(&desc, &face, nullptr) == RBT_RESULT_OK);
    return face;
}

static const int SEPARATE_THREADS = 2;
static const int SEPARATE_ROUNDS = 100;

// Two threads each on a face of its own over the same bytes, sharing nothing
// the caller made: every outline taken, then [glyphs] subsetted where there
// are any. The library orders the two only where it counts references to what
// it shares, so over the rounds -tsan sees any memory they both write.
static void overlap_separate_faces(const std::vector<uint8_t> &font, const uint32_t *glyphs, uint32_t count)
{
    std::atomic<int> ready{0};
    std::vector<uint8_t> subsets[SEPARATE_THREADS];
    std::vector<RBTTEXT_OUTLINE_SEGMENT> outlines[SEPARATE_THREADS];
    bool ok[SEPARATE_THREADS] = {};
    rbttext_face faces[SEPARATE_THREADS] = {};
    for (int t = 0; t < SEPARATE_THREADS; t++)
        faces[t] = open_plain_face(font);
    std::vector<std::thread> threads;
    for (int t = 0; t < SEPARATE_THREADS; t++)
    {
        threads.emplace_back([&, t] {
            ready.fetch_add(1);
            while (ready.load() < SEPARATE_THREADS)
                std::this_thread::yield();
            RBTTEXT_FACE_METRICS metrics;
            memset(&metrics, 0, sizeof(metrics));
            metrics.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
            bool good = rbttext_face_get_metrics(faces[t], &metrics) == RBT_RESULT_OK;
            for (uint32_t g = 0; good && g < metrics.glyph_count; g++)
            {
                std::vector<RBTTEXT_OUTLINE_SEGMENT> outline;
                good = take_outline(faces[t], g, &outline);
                outlines[t].insert(outlines[t].end(), outline.begin(), outline.end());
            }
            if (good && count > 0)
                good = write_subset(faces[t], glyphs, count, &subsets[t]);
            ok[t] = good;
        });
    }
    for (std::thread &thread : threads)
        thread.join();
    for (int t = 0; t < SEPARATE_THREADS; t++)
    {
        CHECK(ok[t]);
        CHECK(!outlines[t].empty() && same_outline(outlines[t], outlines[0]));
        CHECK(subsets[t] == subsets[0] && subsets[t].empty() == (count == 0));
        rbttext_face_destroy(faces[t]);
    }
}

// OUTLINE_THREADS taking every glyph's outline of a face made anew each round
// beside GENERATE_THREADS generating its glyphs; the wrong results counted.
static void overlap_outlines(rbttext_face (*make)(const std::vector<uint8_t> &), const std::vector<uint8_t> &font,
                             const char *name)
{
    // One thread's alone.
    rbttext_face alone = make(font);
    if (!alone)
        return;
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
        rbttext_face face = make(font);
        if (!face)
            return;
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
    printf("rbttext_threads_tests: %d rounds of %d threads taking %s's outlines beside %d generating: %u outlines and "
           "%u images wrong\n",
           ROUNDS, OUTLINE_THREADS, name, GENERATE_THREADS, wrong_outlines.load(), wrong_images.load());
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

    overlap_outlines(open_face, font, "the variable face");
    const std::vector<uint8_t> cff2 = read_file(argv[1], "rbttext_test_cff2.otf");
    CHECK(!cff2.empty());
    if (!cff2.empty())
    {
        overlap_outlines(open_plain_face, cff2, "the CFF2 face");
        for (int round = 0; round < SEPARATE_ROUNDS; round++)
            overlap_separate_faces(cff2, nullptr, 0);
    }

    const uint32_t variable_glyphs[3] = {1, 2, 3};
    const uint32_t wrong_variable = overlap_subsets(open_face, font, variable_glyphs, 3, "abc cab");
    const std::vector<uint8_t> cff = read_file(argv[1], "rbttext_subset_cff.otf");
    CHECK(!cff.empty());
    const uint32_t cff_glyphs[4] = {1, 2, 4, 9};
    const uint32_t wrong_cff = cff.empty() ? 1 : overlap_subsets(open_plain_face, cff, cff_glyphs, 4, "Ae\xC3\xA9" "A");
    for (int round = 0; round < SEPARATE_ROUNDS && !cff.empty(); round++)
        overlap_separate_faces(cff, cff_glyphs, 4);
    CHECK(wrong_variable == 0);
    CHECK(wrong_cff == 0);
    printf("rbttext_threads_tests: %d rounds of %d threads subsetting beside one shaping and generating: %u wrong on "
           "the variable face, %u on the CFF face\n",
           SUBSET_ROUNDS, SUBSET_THREADS, wrong_variable, wrong_cff);
    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    return 0;
}
