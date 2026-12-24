// The sun's position (include/math/rbtmathsolar.h, card A89), through the
// public header: against JPL Horizons' directions
// (tests/data/rbtmathsolar/horizons.inc), at the header's edges, and every
// refusal. The parts shared with NOAA's algorithm are tested against its
// spreadsheet in rbtmathsolar_internal_tests.cpp; the results' bits in
// rbtmathsolar_bits_tests.c.
//
// Written in C, as the other tests of a C header are; built with contraction
// off, as the library is. The truth's sines and cosines are libm's: every
// comparison with them is a tolerance far above their last bits.

#include "math/rbtmathsolar.h"
#include <float.h>
#include <math.h>
#include <stdbool.h>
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

#define PI 3.14159265358979323846
#define TO_RADIANS (PI / 180.0)

static RBTMATH_SOLAR_POSITION_DESC make_desc(double latitude, double longitude, double delta_t, RBTMATH_SOLAR_REFRACTION refraction)
{
    RBTMATH_SOLAR_POSITION_DESC d;
    memset(&d, 0, sizeof(d));
    d.base.type         = RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC;
    d.latitude_degrees  = latitude;
    d.longitude_degrees = longitude;
    d.delta_t_seconds   = delta_t;
    d.refraction        = refraction;
    return d;
}

static RBTMATH_SOLAR_INSTANT make_instant(int32_t year, uint16_t month, uint16_t day, double seconds)
{
    RBTMATH_SOLAR_INSTANT i;
    memset(&i, 0, sizeof(i));
    i.year        = year;
    i.month       = month;
    i.day         = day;
    i.utc_seconds = seconds;
    return i;
}

static RBTMATH_SOLAR_POSITION compute_one(const RBTMATH_SOLAR_POSITION_DESC *desc, RBTMATH_SOLAR_INSTANT instant)
{
    RBTMATH_SOLAR_POSITION p;
    RBTMATH_ERROR error;
    memset(&p, 0, sizeof(p));
    const RBT_RESULT result = rbtmath_solar_compute_positions(desc, &instant, 1, &p, &error);
    if (result != RBT_RESULT_OK)
    {
        printf("FAIL %d-%u-%u %a refused: %s\n", (int)instant.year, instant.month, instant.day, instant.utc_seconds, error.message);
        failures++;
    }
    return p;
}

// The angle between two directions, radians.
static double angle_between(const double a[3], const double b[3])
{
    const double x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    return atan2(sqrt(x * x + y * y + z * z), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
}

// What every position holds: the azimuth in [+0, 2 pi), the elevation in
// [-pi/2, pi/2], the direction of length 1 within 3 ulps and of those angles.
static bool well_formed(const RBTMATH_SOLAR_POSITION *p)
{
    if (!(p->azimuth_radians >= 0.0) || signbit(p->azimuth_radians) || !(p->azimuth_radians < 0x1.921fb54442d18p+2))
        return false;
    if (!(p->elevation_radians >= -0x1.921fb54442d18p+0) || !(p->elevation_radians <= 0x1.921fb54442d18p+0))
        return false;
    const double *v = p->direction;
    if (!(fabs(sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]) - 1.0) <= 3.0 * DBL_EPSILON))
        return false;
    const double w[3] = {sin(p->azimuth_radians) * cos(p->elevation_radians), cos(p->azimuth_radians) * cos(p->elevation_radians),
                         sin(p->elevation_radians)};
    return angle_between(v, w) <= 1e-14;
}

// ---- Horizons ---------------------------------------------------------------

typedef struct horizons_row
{
    double latitude, longitude;
    int32_t year;
    uint16_t month, day;
    int32_t seconds;
    double azimuth, elevation; // airless, apparent, topocentric, degrees
    double delta_t;            // its TDB - UT
} horizons_row;

static const horizons_row horizons_rows[] = {
#define SOLAR_HORIZONS_ROWS
#include "data/rbtmathsolar/horizons.inc"
#undef SOLAR_HORIZONS_ROWS
};
static const double century_bounds[] = {
#define SOLAR_HORIZONS_CENTURIES
#include "data/rbtmathsolar/horizons.inc"
#undef SOLAR_HORIZONS_CENTURIES
};
static const double pole_bounds[] = { // south, north
#define SOLAR_HORIZONS_POLES
#include "data/rbtmathsolar/horizons.inc"
#undef SOLAR_HORIZONS_POLES
};
enum { HORIZONS_ROWS = sizeof(horizons_rows) / sizeof(horizons_rows[0]) };

static void test_horizons(void)
{
    CHECK(HORIZONS_ROWS == 1742);
    CHECK(sizeof(century_bounds) / sizeof(century_bounds[0]) == 100);
    CHECK(sizeof(pole_bounds) / sizeof(pole_bounds[0]) == 2);
    int bad = 0, past = 0, near = 0, poles = 0;
    for (int i = 0; i < HORIZONS_ROWS; i++)
    {
        const horizons_row *r                   = &horizons_rows[i];
        const RBTMATH_SOLAR_POSITION_DESC desc = make_desc(r->latitude, r->longitude, r->delta_t, RBTMATH_SOLAR_REFRACTION_NONE);
        const RBTMATH_SOLAR_POSITION p         = compute_one(&desc, make_instant(r->year, r->month, r->day, r->seconds));
        const bool pole = fabs(r->latitude) == 90.0, stated = r->year >= 1800 && r->year <= 2100;
        double off, bound;
        if (pole)
            // Horizons' azimuth at a pole is a convention of its own.
            off = fabs(p.elevation_radians / TO_RADIANS - r->elevation);
        else
        {
            const double az = r->azimuth * TO_RADIANS, el = r->elevation * TO_RADIANS;
            const double truth[3] = {sin(az) * cos(el), cos(az) * cos(el), sin(el)};
            off                   = angle_between(p.direction, truth) / TO_RADIANS;
        }
        if (!stated)
            bound = century_bounds[r->year / 100];
        else
            bound = pole ? pole_bounds[r->latitude > 0.0] : 0.01025;
        if (stated && pole)
            poles++;
        else if (stated)
        {
            near++;
            // One instant is past 0.01: McMurdo, 2013-06-01 13:08:26.
            if (off > 0.01 && !(r->year == 2013 && r->month == 6 && r->day == 1 && r->seconds == 47306))
                past++;
        }
        if (!(off <= bound))
        {
            if (bad < 5)
                printf("FAIL horizons: latitude %g, longitude %g, %d-%u-%u %d s: %.4f degrees, %.4f allowed\n", r->latitude, r->longitude,
                       (int)r->year, r->month, r->day, (int)r->seconds, off, bound);
            bad++;
        }
    }
    if (bad)
    {
        printf("FAIL horizons: %d of %d rows past their bound\n", bad, (int)HORIZONS_ROWS);
        failures++;
    }
    CHECK(past == 0);
    CHECK(near == 744);
    CHECK(poles == 30);
}

// ---- Edges ------------------------------------------------------------------

typedef struct edge_row
{
    int32_t year;
    uint16_t month, day;
    double seconds, value; // the hour angle, or the longitude, degrees
} edge_row;

static const edge_row pole_rows[] = {
#define SOLAR_POLES
#include "data/rbtmathsolar/edges.inc"
#undef SOLAR_POLES
};
static const edge_row noon_rows[] = {
#define SOLAR_NOON
#include "data/rbtmathsolar/edges.inc"
#undef SOLAR_NOON
};

static double wrapped_difference(double a, double b)
{
    return fabs(remainder(a - b, 2.0 * PI));
}

static void test_poles(void)
{
    CHECK(sizeof(pole_rows) / sizeof(pole_rows[0]) == 8);
    for (size_t i = 0; i < sizeof(pole_rows) / sizeof(pole_rows[0]); i++)
    {
        const edge_row *r                      = &pole_rows[i];
        const RBTMATH_SOLAR_INSTANT at         = make_instant(r->year, r->month, r->day, r->seconds);
        const RBTMATH_SOLAR_POSITION_DESC north = make_desc(90.0, 25.0, 0.0, RBTMATH_SOLAR_REFRACTION_NONE);
        const RBTMATH_SOLAR_POSITION_DESC south = make_desc(-90.0, 25.0, 0.0, RBTMATH_SOLAR_REFRACTION_NONE);
        const RBTMATH_SOLAR_POSITION n = compute_one(&north, at), s = compute_one(&south, at);
        CHECK(wrapped_difference(n.azimuth_radians, (r->value + 180.0) * TO_RADIANS) <= 1e-12);
        CHECK(wrapped_difference(s.azimuth_radians, -r->value * TO_RADIANS) <= 1e-12);
        CHECK(well_formed(&n));
        CHECK(well_formed(&s));
        // The same sun from both ends, less the parallax at each.
        CHECK(fabs(n.elevation_radians + s.elevation_radians) <= 1e-4);
    }
}

static void test_edges(void)
{
    // An hour angle of exactly 0, the sun culminating north: due north, +0.
    CHECK(sizeof(noon_rows) / sizeof(noon_rows[0]) == 1);
    {
        const RBTMATH_SOLAR_POSITION_DESC desc = make_desc(-45.0, noon_rows[0].value, 0.0, RBTMATH_SOLAR_REFRACTION_NONE);
        const RBTMATH_SOLAR_POSITION p =
            compute_one(&desc, make_instant(noon_rows[0].year, noon_rows[0].month, noon_rows[0].day, noon_rows[0].seconds));
        CHECK(p.azimuth_radians == 0.0 && !signbit(p.azimuth_radians));
        CHECK(p.direction[0] == 0.0 && p.direction[1] > 0.0);
        CHECK(well_formed(&p));
    }
    // One meridian by both its names, over the years and places.
    double worst = 0.0;
    for (int32_t year = 1; year <= 9999; year += 7)
        for (int lat = -90; lat <= 90; lat += 30)
        {
            const RBTMATH_SOLAR_POSITION_DESC east = make_desc(lat, 180.0, 0.0, RBTMATH_SOLAR_REFRACTION_NONE);
            const RBTMATH_SOLAR_POSITION_DESC west = make_desc(lat, -180.0, 0.0, RBTMATH_SOLAR_REFRACTION_NONE);
            const RBTMATH_SOLAR_INSTANT at         = make_instant(year, (uint16_t)(1 + year % 12), 15, (double)(year * 8.625));
            const RBTMATH_SOLAR_POSITION e = compute_one(&east, at), w = compute_one(&west, at);
            const double off = angle_between(e.direction, w.direction);
            worst            = off > worst ? off : worst;
            CHECK(well_formed(&e));
        }
    if (!(worst <= 3e-9))
        printf("the two are %g radians apart at worst\n", worst);
    CHECK(worst <= 3e-9);

    // Every accepted extreme, each refraction.
    const double last                       = 0x1.517ffffffffffp+16;
    const RBTMATH_SOLAR_INSTANT instants[] = {
        make_instant(2000, 2, 29, 0.0),   make_instant(2024, 2, 29, 43200.0), make_instant(1, 1, 1, 0.0),  make_instant(1, 1, 1, -0.0),
        make_instant(1, 12, 31, last),    make_instant(9999, 1, 1, 0.0),      make_instant(9999, 12, 31, last), make_instant(2024, 6, 21, last),
        make_instant(2024, 6, 21, -0.0),  make_instant(2024, 12, 21, 21600.0),
    };
    enum { INSTANTS = sizeof(instants) / sizeof(instants[0]) };
    const double latitudes[] = {-90.0, -23.44, 0.0, -0.0, 51.5, 90.0}, longitudes[] = {-180.0, 0.0, 180.0},
                 delta_ts[] = {-RBTMATH_SOLAR_MAX_DELTA_T_SECONDS, 0.0, RBTMATH_SOLAR_MAX_DELTA_T_SECONDS};
    int below = 0;
    for (int a = 0; a < 6; a++)
        for (int b = 0; b < 3; b++)
            for (int c = 0; c < 3; c++)
            {
                RBTMATH_SOLAR_POSITION plain[INSTANTS], refracted[INSTANTS];
                RBTMATH_SOLAR_POSITION_DESC desc = make_desc(latitudes[a], longitudes[b], delta_ts[c], RBTMATH_SOLAR_REFRACTION_NONE);
                CHECK(rbtmath_solar_compute_positions(&desc, instants, INSTANTS, plain, NULL) == RBT_RESULT_OK);
                desc.refraction = RBTMATH_SOLAR_REFRACTION_STANDARD;
                CHECK(rbtmath_solar_compute_positions(&desc, instants, INSTANTS, refracted, NULL) == RBT_RESULT_OK);
                for (int i = 0; i < INSTANTS; i++)
                {
                    CHECK(well_formed(&plain[i]));
                    CHECK(well_formed(&refracted[i]));
                    CHECK(plain[i].azimuth_radians == refracted[i].azimuth_radians);
                    // Never lowered, and by the model's most near the horizon.
                    const double lifted = (refracted[i].elevation_radians - plain[i].elevation_radians) / TO_RADIANS;
                    CHECK(lifted >= -1e-9 && lifted <= 0.6);
                    // Below the horizon, NOAA's own term: 20.772 arcseconds
                    // over the tangent.
                    const double el = plain[i].elevation_radians;
                    if (el / TO_RADIANS < -0.6 && el / TO_RADIANS > -89.0)
                    {
                        below++;
                        CHECK(fabs(lifted - 20.772 / 3600.0 / tan(-el)) <= 1e-9);
                    }
                }
                CHECK(memcmp(&plain[2], &plain[3], sizeof(plain[2])) == 0); // seconds 0 and -0
            }
    CHECK(below > 50);
}

// ---- Refusals ---------------------------------------------------------------

typedef struct fault
{
    const char *message;
    int field; // the desc's fields 0 to 5, in the checks' order
    double value;
} fault;

static void apply(RBTMATH_SOLAR_POSITION_DESC *d, const fault *f, RBT_STRUCT_BASE *chained)
{
    switch (f->field)
    {
    case 0: d->base.type = RBT_STRUCT_TYPE_MATH_NOISE_DESC; break;
    case 1: d->base.next = chained; break;
    case 2: d->latitude_degrees = f->value; break;
    case 3: d->longitude_degrees = f->value; break;
    case 4: d->delta_t_seconds = f->value; break;
    default: d->refraction = (RBTMATH_SOLAR_REFRACTION)(int)f->value; break;
    }
}

static bool untouched(const void *bytes, size_t size)
{
    for (size_t i = 0; i < size; i++)
        if (((const unsigned char *)bytes)[i] != 0xA5)
            return false;
    return true;
}

// Refused with this result, this message and nothing written.
static void refuse(const RBTMATH_SOLAR_POSITION_DESC *desc, const RBTMATH_SOLAR_INSTANT *instants, uint32_t count,
                   RBTMATH_SOLAR_POSITION *out, uint32_t out_count, RBT_RESULT want, const char *message, int line)
{
    RBTMATH_ERROR error;
    memset(&error, 0, sizeof(error));
    const RBT_RESULT got = rbtmath_solar_compute_positions(desc, instants, count, out, &error);
    if (got != want || !strstr(error.message, message))
    {
        printf("FAIL (%s:%d): result %d, wanted %d; \"%s\", wanted \"%s\"\n", __FILE__, line, (int)got, (int)want, error.message, message);
        failures++;
    }
    if (rbtmath_solar_compute_positions(desc, instants, count, out, NULL) != want)
    {
        printf("FAIL (%s:%d): another result with no error struct\n", __FILE__, line);
        failures++;
    }
    if (out && !untouched(out, out_count * sizeof(*out)))
    {
        printf("FAIL (%s:%d): the output written on a refusal\n", __FILE__, line);
        failures++;
        memset(out, 0xA5, out_count * sizeof(*out));
    }
}
#define REFUSE(desc, instants, count, out, out_count, want, message) refuse(desc, instants, count, out, out_count, want, message, __LINE__)

static void test_refusals(void)
{
    static const fault faults[] = {
        {"base.type", 0, 0.0},
        {"chained", 1, 0.0},
        {"latitude_degrees is not finite", 2, NAN},
        {"latitude_degrees is not finite", 2, INFINITY},
        {"latitude_degrees is not finite", 2, -INFINITY},
        {"latitude_degrees, ", 2, 0x1.6800000000001p+6},
        {"latitude_degrees, ", 2, -0x1.6800000000001p+6},
        {"longitude_degrees is not finite", 3, NAN},
        {"longitude_degrees is not finite", 3, INFINITY},
        {"longitude_degrees is not finite", 3, -INFINITY},
        {"longitude_degrees, ", 3, 0x1.6800000000001p+7},
        {"longitude_degrees, ", 3, -0x1.6800000000001p+7},
        {"delta_t_seconds is not finite", 4, NAN},
        {"delta_t_seconds is not finite", 4, INFINITY},
        {"delta_t_seconds is not finite", 4, -INFINITY},
        {"delta_t_seconds, ", 4, 0x1.e848000000001p+19},
        {"delta_t_seconds, ", 4, -0x1.e848000000001p+19},
        {"refraction, 0,", 5, 0.0},
        {"refraction, 3,", 5, 3.0},
    };
    enum { FAULTS = sizeof(faults) / sizeof(faults[0]) };
    const RBTMATH_SOLAR_POSITION_DESC good = make_desc(51.5, 0.0, 69.0, RBTMATH_SOLAR_REFRACTION_STANDARD);
    const RBTMATH_SOLAR_INSTANT fine = make_instant(2024, 6, 21, 43200.0), wrong = make_instant(0, 0, 0, NAN);
    RBT_STRUCT_BASE chained;
    memset(&chained, 0, sizeof(chained));
    chained.type = RBT_STRUCT_TYPE_MATH_NOISE_DESC;

    // Both arrays inside one block, so that they can overlap.
    static double block[64];
    memset(block, 0xA5, sizeof(block));
    RBTMATH_SOLAR_INSTANT *const at = (RBTMATH_SOLAR_INSTANT *)(void *)block;
    RBTMATH_SOLAR_POSITION out[8];
    memset(out, 0xA5, sizeof(out));

    // The desc: each fault with every later one present too, NULL arrays the
    // last of them.
    REFUSE(NULL, NULL, 1, NULL, 0, RBT_RESULT_INVALID_ARGUMENT, "desc is NULL");
    REFUSE(NULL, NULL, 0, NULL, 0, RBT_RESULT_INVALID_ARGUMENT, "desc is NULL");
    for (int i = 0; i < FAULTS; i++)
    {
        RBTMATH_SOLAR_POSITION_DESC all = good, alone = good;
        for (int k = FAULTS - 1; k >= i; k--)
            if (k == i || faults[k].field != faults[i].field)
                apply(&all, &faults[k], &chained);
        apply(&alone, &faults[i], &chained);
        const RBT_RESULT want = faults[i].field == 0   ? RBT_RESULT_STRUCT_WRONG_TYPE
                                : faults[i].field == 1 ? RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN
                                                       : RBT_RESULT_INVALID_ARGUMENT;
        REFUSE(&all, NULL, 1, NULL, 0, want, faults[i].message);
        REFUSE(&all, &wrong, 1, out, 8, want, faults[i].message);
        REFUSE(&alone, &fine, 1, out, 8, want, faults[i].message);
        REFUSE(&alone, NULL, 0, NULL, 0, want, faults[i].message);
    }

    // The arrays.
    REFUSE(&good, NULL, 1, NULL, 0, RBT_RESULT_INVALID_ARGUMENT, "instants is NULL");
    REFUSE(&good, NULL, 1, out, 8, RBT_RESULT_INVALID_ARGUMENT, "instants is NULL");
    REFUSE(&good, &wrong, 1, NULL, 0, RBT_RESULT_INVALID_ARGUMENT, "out_positions is NULL");
    CHECK(sizeof(RBTMATH_SOLAR_INSTANT) == 16 && sizeof(RBTMATH_SOLAR_POSITION) == 40);
    at[0] = fine;
    at[1] = wrong;
    {
        // Two instants are bytes 0 to 31: a position from byte 24 overlaps
        // them, one from 32 doesn't; and the other way round.
        RBTMATH_ERROR error;
        const RBTMATH_SOLAR_INSTANT kept[2] = {at[0], at[1]};
        CHECK(rbtmath_solar_compute_positions(&good, at, 2, (RBTMATH_SOLAR_POSITION *)(void *)(block + 3), &error) ==
              RBT_RESULT_INVALID_ARGUMENT);
        CHECK(strstr(error.message, "overlap"));
        CHECK(memcmp(kept, at, sizeof(kept)) == 0);
        at[1] = fine;
        CHECK(rbtmath_solar_compute_positions(&good, at, 2, (RBTMATH_SOLAR_POSITION *)(void *)(block + 4), &error) == RBT_RESULT_OK);
        CHECK(error.message[0] == '\0');
        RBTMATH_SOLAR_INSTANT *after = (RBTMATH_SOLAR_INSTANT *)(void *)(block + 9);
        after[0] = after[1] = fine;
        CHECK(rbtmath_solar_compute_positions(&good, after, 2, (RBTMATH_SOLAR_POSITION *)(void *)block, &error) ==
              RBT_RESULT_INVALID_ARGUMENT);
        CHECK(strstr(error.message, "overlap"));
        after    = (RBTMATH_SOLAR_INSTANT *)(void *)(block + 10);
        after[0] = after[1] = fine;
        CHECK(rbtmath_solar_compute_positions(&good, after, 2, (RBTMATH_SOLAR_POSITION *)(void *)block, &error) == RBT_RESULT_OK);
    }

    // An instant's fields, each with every later one wrong too, at index 7
    // after seven good ones: its index named, nothing written.
    static const struct
    {
        int32_t year;
        uint16_t month, day;
        double seconds;
        const char *message;
    } instants[] = {
        {0, 0, 0, NAN, "instants[7]'s year, 0,"},
        {10000, 13, 32, -1.0, "instants[7]'s year, 10000,"},
        {-1, 1, 1, 0.0, "instants[7]'s year, -1,"},
        {2024, 0, 0, NAN, "instants[7]'s month, 0,"},
        {2024, 13, 0, NAN, "instants[7]'s month, 13,"},
        {2024, 1, 0, NAN, "instants[7]'s day, 0,"},
        {2024, 1, 32, NAN, "instants[7]'s day, 32,"},
        {2024, 4, 31, NAN, "instants[7]'s day, 31,"},
        {1900, 2, 29, NAN, "instants[7]'s day, 29,"},
        {2023, 2, 29, 86400.0, "instants[7]'s day, 29,"},
        {2024, 2, 30, 0.0, "instants[7]'s day, 30,"},
        {2024, 2, 29, NAN, "instants[7]'s utc_seconds is not finite"},
        {2024, 2, 29, INFINITY, "instants[7]'s utc_seconds is not finite"},
        {2024, 2, 29, -INFINITY, "instants[7]'s utc_seconds is not finite"},
        {2024, 2, 29, -0x1p-1074, "instants[7]'s utc_seconds, "},
        {2024, 2, 29, 86400.0, "instants[7]'s utc_seconds, 86400,"},
    };
    for (size_t i = 0; i < sizeof(instants) / sizeof(instants[0]); i++)
    {
        RBTMATH_SOLAR_INSTANT eight[8];
        for (int k = 0; k < 7; k++)
            eight[k] = fine;
        eight[7] = make_instant(instants[i].year, instants[i].month, instants[i].day, instants[i].seconds);
        REFUSE(&good, eight, 8, out, 8, RBT_RESULT_INVALID_ARGUMENT, instants[i].message);
    }

    // A count of 0 checks the desc and writes nothing; a success empties an
    // earlier failure's message.
    {
        RBTMATH_ERROR error;
        CHECK(rbtmath_solar_compute_positions(NULL, NULL, 0, NULL, &error) == RBT_RESULT_INVALID_ARGUMENT);
        CHECK(error.message[0] != '\0');
        CHECK(rbtmath_solar_compute_positions(&good, NULL, 0, NULL, &error) == RBT_RESULT_OK);
        CHECK(error.message[0] == '\0');
        CHECK(rbtmath_solar_compute_positions(&good, &wrong, 0, out, NULL) == RBT_RESULT_OK);
        CHECK(untouched(out, sizeof(out)));
        CHECK(rbtmath_solar_compute_positions(&good, &wrong, 1, out, &error) == RBT_RESULT_INVALID_ARGUMENT);
        CHECK(rbtmath_solar_compute_positions(&good, &fine, 1, out, &error) == RBT_RESULT_OK);
        CHECK(error.message[0] == '\0');
        CHECK(untouched(out + 1, sizeof(out) - sizeof(out[0])));
    }
}

int main(void)
{
    test_horizons();
    test_poles();
    test_edges();
    test_refusals();
    if (failures)
    {
        printf("rbtmathsolar_tests: %d failure(s)\n", failures);
        return 1;
    }
    printf("rbtmathsolar_tests: all passed\n");
    return 0;
}
