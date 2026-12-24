// The sun's position, the same bits on every platform
// (include/math/rbtmathsolar.h, "Same bits"; card A89): 1,000 positions
// stored whole (tests/data/rbtmathsolar/golden.inc) and 100,000 hashed
// (hash.inc), both made by a separate reading of the Definition
// (tests/rbtmathsolar_reference.c), never by the library; the same with
// subnormals flushed, and split over 1 and 4 threads; and the platform's
// fmod, which the Definition takes as exact, against integers.
//
// These bits freeze once released. If a change is meant to change one, the
// Definition changed: that is a new call, not a new recording.
//
// Written in C, as the other tests of a C header are; built with contraction
// off, as the library is.

#include "jobs/rbtjobs.h"
#include "math/rbtmathsolar.h"
#include "rbtmathsolar_inputs.h"
#include <fenv.h>
#include <float.h>
#if !defined(FE_DFL_DISABLE_DENORMS_ENV) && !defined(_MCW_DN) && defined(__has_include)
#if __has_include(<xmmintrin.h>) && __has_include(<pmmintrin.h>)
#include <pmmintrin.h>
#include <xmmintrin.h>
#endif
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("FAIL (%s:%d): %s\n", __FILE__, __LINE__, #condition);                                              \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static RBTMATH_SOLAR_POSITION_DESC make_desc(const solar_place *p)
{
    RBTMATH_SOLAR_POSITION_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type         = RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC;
    d.latitude_degrees  = p->latitude_degrees;
    d.longitude_degrees = p->longitude_degrees;
    d.delta_t_seconds   = p->delta_t_seconds;
    d.refraction        = p->refraction == 2 ? RBTMATH_SOLAR_REFRACTION_STANDARD : RBTMATH_SOLAR_REFRACTION_NONE;
    return d;
}

static RBTMATH_SOLAR_INSTANT make_instant(const solar_instant *i)
{
    RBTMATH_SOLAR_INSTANT t;
    memset(&t, 0, sizeof(t));
    t.year        = i->year;
    t.month       = i->month;
    t.day         = i->day;
    t.utc_seconds = i->utc_seconds;
    return t;
}

// ---- Flushing subnormals ----------------------------------------------------
//
// Through whichever control this platform's own headers offer, as
// rbtmathfunctions_bits_tests.c. None: skipped, and said so.

#if defined(FE_DFL_DISABLE_DENORMS_ENV)
#define FLUSH_CONTROL "FE_DFL_DISABLE_DENORMS_ENV"
static fenv_t flush_saved;
static void flush_on(void) { fegetenv(&flush_saved); fesetenv(FE_DFL_DISABLE_DENORMS_ENV); }
static void flush_off(void) { fesetenv(&flush_saved); }
#elif defined(_MCW_DN)
#define FLUSH_CONTROL "_MCW_DN"
static unsigned int flush_saved;
static void flush_on(void) { unsigned int now; _controlfp_s(&flush_saved, 0, 0); _controlfp_s(&now, _DN_FLUSH, _MCW_DN); }
static void flush_off(void) { unsigned int now; _controlfp_s(&now, flush_saved & _MCW_DN, _MCW_DN); }
#elif defined(_MM_FLUSH_ZERO_ON) && defined(_MM_DENORMALS_ZERO_ON)
#define FLUSH_CONTROL "_MM_FLUSH_ZERO_ON and _MM_DENORMALS_ZERO_ON"
static unsigned int flush_ftz, flush_daz;
static void flush_on(void)
{
    flush_ftz = _MM_GET_FLUSH_ZERO_MODE();
    flush_daz = _MM_GET_DENORMALS_ZERO_MODE();
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
}
static void flush_off(void)
{
    _MM_SET_FLUSH_ZERO_MODE(flush_ftz);
    _MM_SET_DENORMALS_ZERO_MODE(flush_daz);
}
#endif

// ---- The golden rows --------------------------------------------------------

typedef struct golden_row
{
    uint64_t latitude, longitude, delta_t;
    uint32_t refraction;
    int32_t year;
    uint16_t month, day;
    uint64_t seconds;
    uint64_t out[5]; // azimuth, elevation, x, y, z
} golden_row;

static const golden_row golden[] = {
#include "data/rbtmathsolar/golden.inc"
};
static const uint64_t recorded_hash =
#include "data/rbtmathsolar/hash.inc"
    ;

static void test_same_bits(void)
{
    CHECK(sizeof(golden) / sizeof(golden[0]) == SOLAR_GOLDEN_COUNT);
    int bad = 0;
    for (int i = 0; i < SOLAR_GOLDEN_COUNT; i++)
    {
        const golden_row *g = &golden[i];
        const solar_place place = {solar_from_bits(g->latitude), solar_from_bits(g->longitude), solar_from_bits(g->delta_t), g->refraction};
        const solar_instant when               = {g->year, g->month, g->day, solar_from_bits(g->seconds)};
        const RBTMATH_SOLAR_POSITION_DESC desc = make_desc(&place);
        const RBTMATH_SOLAR_INSTANT instant    = make_instant(&when);
        RBTMATH_SOLAR_POSITION p;
        memset(&p, 0, sizeof(p));
        CHECK(rbtmath_solar_compute_positions(&desc, &instant, 1, &p, NULL) == RBT_RESULT_OK);
        const double got[5] = {p.azimuth_radians, p.elevation_radians, p.direction[0], p.direction[1], p.direction[2]};
        for (int k = 0; k < 5; k++)
            if (solar_to_bits(got[k]) != g->out[k])
            {
                if (bad++ < 5)
                    printf("FAIL golden row %d, value %d: 0x%016llX, recorded 0x%016llX\n", i, k, (unsigned long long)solar_to_bits(got[k]),
                           (unsigned long long)g->out[k]);
            }
    }
    if (bad)
    {
        printf("FAIL golden rows: %d of %d values differ\n", bad, SOLAR_GOLDEN_COUNT * 5);
        failures++;
    }
}

// ---- The hashed run ---------------------------------------------------------

static RBTMATH_SOLAR_POSITION_DESC run_descs[SOLAR_RUN_PLACES];
static RBTMATH_SOLAR_INSTANT run_instants[SOLAR_RUN_COUNT];
static RBTMATH_SOLAR_POSITION run_out[SOLAR_RUN_COUNT];
static unsigned char run_refused[SOLAR_RUN_COUNT]; // a range's first item: refused

// Positions [first, end) of the run, a call for each place the range
// touches: a range may start or end within a place's instants.
static void run_range(uint32_t first, uint32_t end, uint32_t worker, void *data)
{
    (void)worker;
    (void)data;
    for (uint32_t at = first; at < end;)
    {
        const uint32_t place = at / SOLAR_RUN_INSTANTS, stop = (place + 1) * SOLAR_RUN_INSTANTS, to = stop < end ? stop : end;
        if (rbtmath_solar_compute_positions(&run_descs[place], run_instants + at, to - at, run_out + at, NULL) != RBT_RESULT_OK)
            run_refused[at] = 1;
        at = to;
    }
}

static void check_run(const char *what)
{
    uint64_t hash = SOLAR_FNV_START;
    int refused   = 0;
    for (int i = 0; i < SOLAR_RUN_COUNT; i++)
    {
        const RBTMATH_SOLAR_POSITION *p = &run_out[i];
        hash                            = solar_hash_double(hash, p->azimuth_radians);
        hash                            = solar_hash_double(hash, p->elevation_radians);
        for (int k = 0; k < 3; k++)
            hash = solar_hash_double(hash, p->direction[k]);
        refused += run_refused[i];
    }
    if (hash != recorded_hash || refused)
    {
        printf("FAIL %s: 0x%016llX, recorded 0x%016llX, %d refused\n", what, (unsigned long long)hash, (unsigned long long)recorded_hash,
               refused);
        failures++;
    }
    memset(run_out, 0, sizeof(run_out));
    memset(run_refused, 0, sizeof(run_refused));
}

static void test_run(void)
{
    uint64_t state = SOLAR_RUN_SEED;
    for (int i = 0; i < SOLAR_RUN_PLACES; i++)
    {
        const solar_place place = solar_next_place(&state);
        run_descs[i]            = make_desc(&place);
        for (int k = 0; k < SOLAR_RUN_INSTANTS; k++)
        {
            const solar_instant when                     = solar_next_instant(&state);
            run_instants[i * SOLAR_RUN_INSTANTS + k] = make_instant(&when);
        }
    }
    run_range(0, SOLAR_RUN_COUNT, 0, NULL);
    check_run("the run, alone");
#if defined(FLUSH_CONTROL)
    flush_on();
    run_range(0, SOLAR_RUN_COUNT, 0, NULL);
    flush_off();
    check_run("the run, with subnormals flushed");
#else
    printf("rbtmathsolar_bits_tests: no control to flush subnormals here: that run skipped\n");
#endif
    for (int w = 0; w < 2; w++)
    {
        RBTJOBS_POOL_DESC pool_desc;
        memset(&pool_desc, 0, sizeof(pool_desc));
        pool_desc.base.type    = RBT_STRUCT_TYPE_JOBS_POOL_DESC;
        pool_desc.thread_count = w == 0 ? 0 : 3; // 1 and 4 workers: the waiting thread is one
        pool_desc.max_tasks    = 4;
        rbtjobs_pool pool      = NULL;
        CHECK(rbtjobs_pool_create(&pool_desc, &pool, NULL) == RBT_RESULT_OK);
        if (!pool)
            return;
        RBTJOBS_SCHEDULER scheduler;
        memset(&scheduler, 0, sizeof(scheduler));
        scheduler.base.type = RBT_STRUCT_TYPE_JOBS_SCHEDULER;
        CHECK(rbtjobs_pool_get_scheduler(pool, &scheduler) == RBT_RESULT_OK);
        for (int round = 0; round < 4; round++)
        {
            void *task = scheduler.enqueue(run_range, SOLAR_RUN_COUNT, 37, NULL, scheduler.user);
            if (task)
                scheduler.wait(task, scheduler.user);
            check_run(w == 0 ? "the run, on a pool of 1" : "the run, on a pool of 4");
        }
        rbtjobs_pool_destroy(pool);
    }
}

// ---- fmod -------------------------------------------------------------------
//
// a = k 2^-s with k below 2^53: a mod 360 is (k mod (360 2^s)) 2^-s, in
// integers. Every binade from 2^8 to 2^30, so |a| up to 1.1e9, the sum of
// degrees the hour angle is taken from; and multiples of 360 and their
// neighbours.

static void check_fmod(uint64_t k, int s, int *bad)
{
    const double scale = solar_from_bits((uint64_t)(1023 - s) << 52); // 2^-s
    const double a     = (double)k * scale;
    const double want  = (double)(k % (360ull << s)) * scale;
    volatile double x  = a, y = -a; // the platform's call, not the compiler's folding
    const double up = fmod(x, 360.0), down = fmod(y, 360.0);
    if (solar_to_bits(up) != solar_to_bits(want) || solar_to_bits(down) != solar_to_bits(-want))
        if ((*bad)++ < 5)
            printf("FAIL fmod(%a, 360): %a, exactly %a\n", a, up, want);
}

static void test_fmod(void)
{
    uint64_t state = 0xF30DF30DF30DF30Dull;
    int bad        = 0;
    for (int s = 22; s <= 44; s++)
        for (int i = 0; i < 20000; i++)
        {
            const uint64_t k = ((uint64_t)1 << 52) | (solar_next(&state) & 0x000FFFFFFFFFFFFFull);
            if (s == 22 && k > ((uint64_t)1100000000 << 22))
                continue;
            check_fmod(k, s, &bad);
            const uint64_t multiple = k - k % (360ull << s);
            check_fmod(multiple, s, &bad);
            check_fmod(multiple + 1, s, &bad);
            if (multiple)
                check_fmod(multiple - 1, s, &bad);
        }
    if (bad)
    {
        printf("FAIL fmod: %d values wrong\n", bad);
        failures++;
    }
}

int main(void)
{
    test_fmod();
    test_same_bits();
    test_run();
    if (failures)
    {
        printf("rbtmathsolar_bits_tests: %d failure(s)\n", failures);
        return 1;
    }
    printf("rbtmathsolar_bits_tests: all passed\n");
    return 0;
}
