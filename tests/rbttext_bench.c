// What a face's subset costs (card A112, rbttext_face_write_subset()): run by
// hand in Release, built but not registered as a test.
//
//   rbttext_bench <data folder> <large TrueType font> <large CFF font>
//
// The two large fonts are named by path (none is kept in the repository):
// 100 glyphs of each, spread evenly over its ids. Then the hostile fonts of
// the data folder, at their worst: the subroutine bomb's 1,000 glyphs at a
// max_size of 16 MiB (refused by the bound before HarfBuzz runs), the moveto
// bomb, wide2 (100 composites of two leaves each, named alone) and a
// composite 64 levels deep. Typical: the large fonts' 100 glyphs.
//
// Each case runs in a child of its own (the bench run again with --case),
// so its peak memory is its own: the median, the least and the most of 11
// runs after a warm-up, in milliseconds a subset, then the child's peak
// resident memory by the platform's own count (getrusage()'s ru_maxrss on
// Linux and the Mac; Windows' GetProcessMemoryInfo(), not verified yet).
//
// Written in C, as the tests of C headers are.

#include "text/rbttext.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

#define RUNS 11
#define GLYPHS 100
#define BOMB_LINES 1000

static double now_ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static int compare(const void *a, const void *b)
{
    const double x = *(const double *)a;
    const double y = *(const double *)b;
    return (x > y) - (x < y);
}

// This process's peak resident memory, in KiB.
static uint64_t peak_kib(void)
{
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return 0;
    return (uint64_t)counters.PeakWorkingSetSize / 1024;
#else
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) != 0)
        return 0;
#if defined(__APPLE__)
    return (uint64_t)usage.ru_maxrss / 1024; // bytes on the Mac
#else
    return (uint64_t)usage.ru_maxrss; // KiB on Linux
#endif
#endif
}

static uint8_t *read_path(const char *path, size_t *out_size)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return NULL;
    uint8_t *data = NULL;
    size_t size = 0, room = 0, got = 0;
    uint8_t block[1 << 16];
    while ((got = fread(block, 1, sizeof(block), file)) > 0)
    {
        if (size + got > room)
        {
            room = (size + got) * 2;
            uint8_t *grown = (uint8_t *)realloc(data, room);
            if (!grown)
            {
                free(data);
                fclose(file);
                return NULL;
            }
            data = grown;
        }
        memcpy(data + size, block, got);
        size += got;
    }
    fclose(file);
    *out_size = size;
    return data;
}

static rbttext_face open_path(const char *path)
{
    size_t size = 0;
    uint8_t *data = read_path(path, &size);
    RBTTEXT_FACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type = RBT_STRUCT_TYPE_TEXT_FACE_DESC;
    desc.data = data;
    desc.data_size = size;
    desc.copy_data = true;
    desc.max_data_size = UINT64_MAX; // no caps: the bench's own fonts
    desc.max_faces = UINT32_MAX;
    desc.max_tables = UINT32_MAX;
    desc.max_glyphs = UINT32_MAX;
    desc.max_axes = UINT32_MAX;
    rbttext_face face = NULL;
    if (!data || rbttext_face_create(&desc, &face, NULL) != RBT_RESULT_OK)
    {
        printf("couldn't open %s\n", path);
        exit(1);
    }
    free(data);
    return face;
}

static uint32_t glyph_count_of(rbttext_face face)
{
    RBTTEXT_FACE_METRICS metrics;
    memset(&metrics, 0, sizeof(metrics));
    metrics.base.type = RBT_STRUCT_TYPE_TEXT_FACE_METRICS;
    return rbttext_face_get_metrics(face, &metrics) == RBT_RESULT_OK ? metrics.glyph_count : 0;
}

typedef struct bench_case
{
    const char *what;
    int font;           // 0: argv[2], 1: argv[3], 2: a data font
    const char *name;   // the data font's
    uint32_t first;     // the ids: first + i * step, count of them
    uint32_t step;
    uint32_t count;
    uint64_t max_size;
    RBT_RESULT expected;
} bench_case;

static const bench_case cases[6] = {
    {"100 glyphs of the large TrueType font", 0, NULL, 0, 0, GLYPHS, UINT64_MAX, RBT_RESULT_OK},
    {"100 glyphs of the large CFF font", 1, NULL, 0, 0, GLYPHS, UINT64_MAX, RBT_RESULT_OK},
    {"the subroutine bomb, 1,000 glyphs at 16 MiB: refused", 2, "rbttext_subset_cff_bombs.otf", 4, 1, BOMB_LINES,
     16u << 20, RBT_RESULT_LIMIT},
    {"the moveto bomb", 2, "rbttext_subset_cff_bombs.otf", 1, 1, 1, UINT64_MAX, RBT_RESULT_OK},
    {"wide2, named alone", 2, "rbttext_subset_glyf.ttf", 4, 1, 1, UINT64_MAX, RBT_RESULT_OK},
    {"a composite 64 levels deep", 3, NULL, 65, 1, 1, UINT64_MAX, RBT_RESULT_OK},
};

static uint32_t ids[BOMB_LINES];

// One case, in this process: its times and peak printed.
static int run_case(int which, char **argv)
{
    const bench_case *c = &cases[which];
    char path[1024];
    if (c->font == 0 || c->font == 1)
        snprintf(path, sizeof(path), "%s", argv[2 + c->font]);
    else
        snprintf(path, sizeof(path), "%s/%s", argv[1], c->font == 2 ? c->name : "rbttext_subset_deep_64.ttf");
    rbttext_face face = open_path(path);
    uint32_t step = c->step, first = c->first;
    if (c->font < 2)
    {
        const uint32_t count = glyph_count_of(face);
        step = count > GLYPHS ? count / GLYPHS : 1;
        first = step > 1 ? step / 2 : 0;
    }
    for (uint32_t i = 0; i < c->count; i++)
        ids[i] = first + i * step;
    double runs[RUNS];
    uint64_t size = 0;
    int failures = 0;
    for (int run = -1; run < RUNS; run++)
    {
        const double start = now_ms();
        if (rbttext_face_write_subset(face, ids, c->count, c->max_size, NULL, 0, &size, NULL) != c->expected)
            failures++;
        if (run >= 0)
            runs[run] = now_ms() - start;
    }
    qsort(runs, RUNS, sizeof(runs[0]), compare);
    rbttext_face_destroy(face);
    printf("%-54s %10.3f %10.3f %10.3f %10llu %12llu%s\n", c->what, runs[RUNS / 2], runs[0], runs[RUNS - 1],
           (unsigned long long)peak_kib(), c->expected == RBT_RESULT_OK ? (unsigned long long)size : 0ull,
           failures ? "  (another result than expected)" : "");
    return failures ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc == 6 && strcmp(argv[4], "--case") == 0)
        return run_case(atoi(argv[5]) % 6, argv);
    if (argc != 4)
    {
        printf("rbttext_bench <data folder> <large TrueType font> <large CFF font>\n");
        return 1;
    }
    printf("%-54s %10s %10s %10s %10s %12s\n", "milliseconds a subset, 11 runs", "median", "least", "most",
           "peak KiB", "output B");
    fflush(stdout);
    int failed = 0;
    for (int i = 0; i < 6; i++)
    {
        char command[4096];
        snprintf(command, sizeof(command), "\"%s\" \"%s\" \"%s\" \"%s\" --case %d", argv[0], argv[1], argv[2], argv[3],
                 i);
        failed += system(command) != 0;
    }
    if (failed)
        printf("%d case(s) failed\n", failed);
    return failed ? 1 : 0;
}
