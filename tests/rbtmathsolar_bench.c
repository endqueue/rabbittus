// Numbers, not a test (card A89): one core, ns a position of the sun
// (include/math/rbtmathsolar.h), each refraction, for one instant a call, a
// day's minutes and a year's hours; runs of each after a warm-up, the median,
// the least and the most. Run by hand, Release; the numbers go in
// RBTMATH_TODO.md with the machine named.
//
// Written in C, as the other tests of a C header are.

#include "math/rbtmathsolar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { YEAR = 8760, RUNS = 21, POSITIONS = 1 << 18 };
static RBTMATH_SOLAR_INSTANT instants[YEAR];
static RBTMATH_SOLAR_POSITION positions[YEAR];
static volatile double sink;

static double now_seconds(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int by_value(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(void)
{
    static const uint16_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int at                         = 0;
    for (uint16_t m = 1; m <= 12; m++)
        for (uint16_t d = 1; d <= days[m - 1]; d++)
            for (int h = 0; h < 24; h++, at++)
            {
                instants[at].year        = 2025;
                instants[at].month       = m;
                instants[at].day         = d;
                instants[at].utc_seconds = h * 3600.0;
            }
    RBTMATH_SOLAR_POSITION_DESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.base.type         = RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC;
    desc.latitude_degrees  = 51.4778;
    desc.longitude_degrees = -0.0015;
    desc.delta_t_seconds   = 69.2;
    static const uint32_t counts[3]      = {1, 1440, YEAR};
    static const char *const what[3]     = {"one instant a call", "1,440 a call", "8,760 a call"};
    static const char *const lifted[3]   = {"", "NONE", "STANDARD"};
    printf("%-32s %10s %10s %10s  (ns a position, %d runs of %d)\n", "", "median", "least", "most", RUNS, POSITIONS);
    for (int c = 0; c < 3; c++)
        for (int r = 1; r <= 2; r++)
        {
            desc.refraction      = (RBTMATH_SOLAR_REFRACTION)r;
            const uint32_t calls = POSITIONS / counts[c];
            double times[RUNS];
            for (int run = -2; run < RUNS; run++) // two to warm up
            {
                const double start = now_seconds();
                for (uint32_t i = 0; i < calls; i++)
                {
                    const uint32_t first = counts[c] == 1 ? i % YEAR : 0;
                    if (rbtmath_solar_compute_positions(&desc, instants + first, counts[c], positions, NULL) != RBT_RESULT_OK)
                        return 1;
                    sink = positions[0].azimuth_radians;
                }
                if (run >= 0)
                    times[run] = (now_seconds() - start) * 1e9 / ((double)calls * counts[c]);
            }
            qsort(times, RUNS, sizeof(times[0]), by_value);
            char name[64];
            snprintf(name, sizeof(name), "%s, %s", what[c], lifted[r]);
            printf("%-32s %10.1f %10.1f %10.1f\n", name, times[RUNS / 2], times[0], times[RUNS - 1]);
        }
    return 0;
}
