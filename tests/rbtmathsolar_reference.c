// The sun's position worked out a second time (include/math/rbtmathsolar.h,
// "Definition"; card A89): a reading of the Definition's text written apart
// from src/math/rbtmathsolar.cpp and before it, over the public
// rbtmath_compute_tan() and rbtmath_compute_atan2() (a count of 1) and C's
// fmod and sqrt. What it prints is recorded beside the tests, so the library
// is held to the Definition, not to itself. Run by hand, never by the build;
// tests/data/rbtmathsolar/README.md has the commands. It must be built with
// contraction off (-ffp-contract=off).
//
//   golden              golden.inc: SOLAR_GOLDEN_COUNT places and instants,
//                       their results' bits
//   hash                the hashed run's value (hash.inc)
//   edges               edges.inc: the hour angle at the poles' instants, and
//                       a longitude where it is exactly 0
//   horizons [delta T]  from horizons.py's rows on standard input, a line a
//                       row: the angle between its direction and this one, in
//                       degrees (at a pole, the elevations' difference), with
//                       the row's delta T or the one given

#include "math/rbtmathfunctions.h"
#include "rbtmathsolar_inputs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static const double D2R      = 0x1.1df46a2529d39p-6;
static const double R2D      = 0x1.ca5dc1a63c1f8p+5;
static const double TWO_PI   = 0x1.921fb54442d18p+2;
static const double PI       = 0x1.921fb54442d18p+1;
static const double PARALLAX = 0x1.65a4ec8ec826ap-15;

typedef struct angles
{
    double hour_angle; // H, in degrees, not reduced
    double azimuth, elevation;
    double x, y, z;
} angles;

static double TAN(double x)
{
    double r = 0.0;
    if (rbtmath_compute_tan(&x, 1, &r, NULL) != RBT_RESULT_OK)
        exit(2);
    return r;
}

static double ATAN2(double y, double x)
{
    double r = 0.0;
    if (rbtmath_compute_atan2(&y, &x, 1, &r, NULL) != RBT_RESULT_OK)
        exit(2);
    return r;
}

static void SINCOS(double x, double *sine, double *cosine)
{
    double t = TAN(x * 0.5);
    double q = t * t;
    double d = 1.0 + q;
    *sine    = (t + t) / d;
    *cosine  = (1.0 - q) / d;
}

static void SINCOS_DEG(double a, double *sine, double *cosine)
{
    double r = fmod(a, 360.0);
    if (r > 180.0)
        r = r - 360.0;
    if (r < -180.0)
        r = r + 360.0;
    SINCOS(r * D2R, sine, cosine);
}

// Counted from 0001-01-01, a year and a month at a time; 2000-01-01 is day
// 730119 of that count.
static int64_t DAYS(int32_t year, int month, int day)
{
    int64_t before = (int64_t)year - 1;
    int64_t days   = before * 365 + before / 4 - before / 100 + before / 400;
    for (int m = 1; m < month; m++)
        days += solar_days_in_month(year, (uint16_t)m);
    return days + (day - 1) - 730119;
}

static angles position(const solar_place *place, const solar_instant *instant)
{
    angles out;
    double ignored;
    const double s = instant->utc_seconds, phi = place->latitude_degrees, lon = place->longitude_degrees;

    // 1.
    double n = (double)DAYS(instant->year, instant->month, instant->day);
    double D = (n - 0.5) + ((s + place->delta_t_seconds) / 86400.0);
    double T = D / 36525.0;

    // 2.
    double L0 = fmod(280.46646 + T * (36000.76983 + T * 0.0003032), 360.0);
    if (L0 < 0.0)
        L0 = L0 + 360.0;
    double M = 357.52911 + T * (35999.05029 - 0.0001537 * T);
    double sM, s2M, s3M;
    SINCOS_DEG(M, &sM, &ignored);
    SINCOS_DEG(2.0 * M, &s2M, &ignored);
    SINCOS_DEG(3.0 * M, &s3M, &ignored);

    // 3.
    double C = (sM * (1.914602 - T * (0.004817 + 0.000014 * T)) + s2M * (0.019993 - 0.000101 * T)) + s3M * 0.000289;
    double W = 125.04 - 1934.136 * T;
    double sW, cW;
    SINCOS_DEG(W, &sW, &cW);
    double lam = ((L0 + C) - 0.00569) - 0.00478 * sW;
    double eps = (23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0) + 0.00256 * cW;

    // 4.
    double sl, cl, se, ce;
    SINCOS_DEG(lam, &sl, &cl);
    SINCOS_DEG(eps, &se, &ce);
    double sd = se * sl;
    double yv = ce * sl;
    double cd = sqrt(cl * cl + yv * yv);

    // 5.
    double Du = (n - 0.5) + (s / 86400.0);
    double Tu = Du / 36525.0;
    double G  = ((280.46061837 + 360.98564736629 * Du) + 0.000387933 * Tu * Tu) - (((Tu * Tu) * Tu) / 38710000.0);
    double H  = ((G + (-0.00478 * sW) * ce) + lon) - ATAN2(yv, cl) * R2D;
    out.hour_angle = H;

    // 6.
    double sH, cH, sp, cp;
    SINCOS_DEG(H, &sH, &cH);
    SINCOS_DEG(phi, &sp, &cp);

    // 7.
    double east  = 0.0 - (cd * sH);
    double north = sd * cp - (cd * cH) * sp;
    double up    = sd * sp + (cd * cH) * cp;
    double el    = ATAN2(up, sqrt(east * east + north * north));
    double az    = 0.0;
    if (!(east == 0.0 && north == 0.0))
    {
        az = ATAN2(east, north);
        if (az < 0.0)
        {
            az = az + TWO_PI;
            if (az >= TWO_PI)
                az = 0.0;
        }
    }
    double sE, cE;
    SINCOS(el, &sE, &cE);
    el = el - PARALLAX * cE;

    // 8.
    if (place->refraction == 2)
    {
        double g = el * R2D, r;
        if (g > 85.0)
            r = 0.0;
        else if (g > 5.0)
        {
            double k  = TAN(el);
            double k3 = k * k * k;
            r         = (58.1 / k - 0.07 / k3) + 0.000086 / (k3 * k * k);
        }
        else if (g > -0.575)
            r = 1735.0 + g * (-518.2 + g * (103.4 + g * (-12.79 + g * 0.711)));
        else
            r = -20.772 / TAN(el);
        el = el + (r / 3600.0) * D2R;
    }

    // 9.
    double sa, ca, sx, cx;
    SINCOS(az <= PI ? az : az - TWO_PI, &sa, &ca);
    SINCOS(el, &sx, &cx);
    out.azimuth   = az;
    out.elevation = el;
    out.x         = sa * cx;
    out.y         = ca * cx;
    out.z         = sx;
    return out;
}

static void print_golden(void)
{
    uint64_t state = SOLAR_GOLDEN_SEED;
    for (int i = 0; i < SOLAR_GOLDEN_COUNT; i++)
    {
        const solar_place p   = solar_next_place(&state);
        const solar_instant t = solar_next_instant(&state);
        const angles a        = position(&p, &t);
        const double v[8]     = {p.latitude_degrees, p.longitude_degrees, p.delta_t_seconds, a.azimuth, a.elevation, a.x, a.y, a.z};
        unsigned long long u[8];
        for (int k = 0; k < 8; k++)
            u[k] = (unsigned long long)solar_to_bits(v[k]);
        printf("{0x%016llXull, 0x%016llXull, 0x%016llXull, %u, %d, %u, %u, 0x%016llXull,\n"
               " {0x%016llXull, 0x%016llXull, 0x%016llXull, 0x%016llXull, 0x%016llXull}},\n",
               u[0], u[1], u[2], (unsigned)p.refraction, (int)t.year, (unsigned)t.month, (unsigned)t.day,
               (unsigned long long)solar_to_bits(t.utc_seconds), u[3], u[4], u[5], u[6], u[7]);
    }
}

static void print_hash(void)
{
    uint64_t state = SOLAR_RUN_SEED, hash = SOLAR_FNV_START;
    for (int i = 0; i < SOLAR_RUN_PLACES; i++)
    {
        const solar_place p = solar_next_place(&state);
        for (int k = 0; k < SOLAR_RUN_INSTANTS; k++)
        {
            const solar_instant t = solar_next_instant(&state);
            const angles a        = position(&p, &t);
            hash                  = solar_hash_double(hash, a.azimuth);
            hash                  = solar_hash_double(hash, a.elevation);
            hash                  = solar_hash_double(hash, a.x);
            hash                  = solar_hash_double(hash, a.y);
            hash                  = solar_hash_double(hash, a.z);
        }
    }
    printf("0x%016llXull\n", (unsigned long long)hash);
}

static void print_edges(void)
{
    // The poles' instants: both solstices, an equinox, and the first and last
    // years.
    static const solar_instant at[8] = {{2024, 6, 21, 0.0},       {2024, 12, 21, 43200.0}, {2025, 3, 20, 33333.25}, {1900, 9, 23, 80000.5},
                                        {1, 1, 1, 0.0},           {1, 7, 4, 12345.0},      {9999, 12, 31, 86399.0}, {9999, 6, 21, 61234.5}};
    printf("// The hour angle, degrees, at longitude 25, delta T 0: year, month, day, seconds, H.\n#ifdef SOLAR_POLES\n");
    solar_place place = {90.0, 25.0, 0.0, 1};
    for (int i = 0; i < 8; i++)
        printf("{%d, %u, %u, %a, %a},\n", (int)at[i].year, (unsigned)at[i].month, (unsigned)at[i].day, at[i].utc_seconds,
               fmod(position(&place, &at[i]).hour_angle, 360.0));
    printf("#endif\n// A longitude where it is exactly +0 (after 2000: the sum is above 0, and so is its fmod), delta T 0:\n"
           "// year, month, day, seconds, longitude.\n#ifdef SOLAR_NOON\n");
    const solar_instant noon = {2024, 6, 21, 43200.0};
    place.longitude_degrees  = 0.0;
    double lon               = -fmod(position(&place, &noon).hour_angle, 360.0);
    if (lon < -180.0)
        lon = lon + 360.0;
    for (int i = 0; i < 100; i++)
    {
        place.longitude_degrees = lon;
        const double h          = fmod(position(&place, &noon).hour_angle, 360.0);
        if (h == 0.0 && !signbit(h))
        {
            printf("{%d, %u, %u, %a, %a},\n#endif\n", (int)noon.year, (unsigned)noon.month, (unsigned)noon.day, noon.utc_seconds, lon);
            return;
        }
        lon = lon - (h > 180.0 ? h - 360.0 : h);
    }
    fprintf(stderr, "no longitude found\n");
    exit(1);
}

static void print_horizons(const char *delta_t)
{
    // The truth's sines and cosines are libm's: this output is a measure, to
    // 1e-6 degrees, not a value anything compares bits with.
    const double to_radians = 3.14159265358979323846 / 180.0;
    char set[8], name[64];
    solar_place p;
    solar_instant t;
    int year, month, day, seconds;
    double az, el, dt;
    while (scanf("%7s %63s %lf %lf %d %d %d %d %lf %lf %lf", set, name, &p.latitude_degrees, &p.longitude_degrees, &year, &month, &day,
                 &seconds, &az, &el, &dt) == 11)
    {
        t.year            = year;
        t.month           = (uint16_t)month;
        t.day             = (uint16_t)day;
        t.utc_seconds     = seconds;
        p.delta_t_seconds = delta_t ? atof(delta_t) : dt;
        p.refraction      = 1;
        const angles a    = position(&p, &t);
        if (fabs(p.latitude_degrees) == 90.0)
        {
            printf("%.9f\n", fabs(a.elevation / to_radians - el));
            continue;
        }
        const double x = sin(az * to_radians) * cos(el * to_radians), y = cos(az * to_radians) * cos(el * to_radians),
                     z  = sin(el * to_radians);
        const double cx = a.y * z - a.z * y, cy = a.z * x - a.x * z, cz = a.x * y - a.y * x;
        printf("%.9f\n", atan2(sqrt(cx * cx + cy * cy + cz * cz), a.x * x + a.y * y + a.z * z) / to_radians);
    }
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "golden") == 0)
        print_golden();
    else if (argc == 2 && strcmp(argv[1], "hash") == 0)
        print_hash();
    else if (argc == 2 && strcmp(argv[1], "edges") == 0)
        print_edges();
    else if (argc >= 2 && strcmp(argv[1], "horizons") == 0)
        print_horizons(argc > 2 ? argv[2] : NULL);
    else
    {
        fprintf(stderr, "usage: rbtmathsolar_reference golden | hash | edges | horizons [delta T] < rows\n");
        return 1;
    }
    return 0;
}
