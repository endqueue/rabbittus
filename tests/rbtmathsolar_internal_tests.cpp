// The parts of the sun's position the public call doesn't return
// (src/math/rbtmathsolar_internal.hpp, card A89): the declination and the
// refraction against NOAA's own spreadsheet
// (tests/data/rbtmathsolar/noaa.inc), which the Definition shares with it
// (steps 1 to 4 and 8), and step 7's zenith and wrap, which no instant
// reaches exactly.
//
// C++, since it tests an internal C++ header; built with contraction off, as
// the library is.

#include "rbtmathsolar_internal.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>

static int failures = 0;

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            std::printf("FAIL (%s:%d): %s\n", __FILE__, __LINE__, #condition);                                         \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

struct noaa_row
{
    int32_t year;
    uint16_t month, day;
    double seconds;
    double declination, elevation, refraction, refracted; // degrees
};

static const noaa_row noaa_rows[] = {
#include "data/rbtmathsolar/noaa.inc"
};

static void test_noaa()
{
    CHECK(sizeof(noaa_rows) / sizeof(noaa_rows[0]) == 7200);
    double declination = 0.0, refraction = 0.0, refracted = 0.0;
    for (const noaa_row &r : noaa_rows)
    {
        const double n          = (double)rbtsolar::days(r.year, r.month, r.day);
        const rbtsolar::sun sun = rbtsolar::sun_at(rbtsolar::centuries(n, r.seconds, 0.0));
        declination = std::fmax(declination, std::fabs(rbtfn::atan2(sun.sd, sun.cd) * rbtsolar::R2D - r.declination));
        const double el = r.elevation * rbtsolar::D2R, lifted = rbtsolar::refract(el);
        refraction = std::fmax(refraction, std::fabs((lifted - el) * rbtsolar::R2D - r.refraction));
        refracted  = std::fmax(refracted, std::fabs(lifted * rbtsolar::R2D - r.refracted));
    }
    std::printf("rbtmathsolar_internal_tests: NOAA's rows, at worst: declination %.2g, refraction %.2g, refracted elevation %.2g "
                "degrees\n",
                declination, refraction, refracted);
    CHECK(declination <= 1e-10);
    CHECK(refraction <= 1e-10);
    CHECK(refracted <= 1e-10);
}

static bool is_positive_zero(double v) { return v == 0.0 && !std::signbit(v); }

static void test_azimuth_edges()
{
    // The zenith and the nadir: +0, whatever the zeros' signs.
    CHECK(is_positive_zero(rbtsolar::azimuth(0.0, 0.0)));
    CHECK(is_positive_zero(rbtsolar::azimuth(0.0, -0.0)));
    CHECK(is_positive_zero(rbtsolar::azimuth(-0.0, 0.0)));
    CHECK(is_positive_zero(rbtsolar::azimuth(-0.0, -0.0)));
    // A hair west of north: 2 pi once rounded, so +0.
    CHECK(is_positive_zero(rbtsolar::azimuth(-0x1p-1074, 1.0)));
    CHECK(rbtsolar::azimuth(-0x1p-40, 1.0) < rbtsolar::TWO_PI);
    CHECK(rbtsolar::azimuth(-0x1p-40, 1.0) > 6.28);
    CHECK(rbtsolar::azimuth(0.0, -1.0) == rbtsolar::PI);
}

static void test_days()
{
    CHECK(rbtsolar::days(2000, 1, 1) == 0);
    CHECK(rbtsolar::days(1970, 1, 1) == -10957);
    CHECK(rbtsolar::days(1, 1, 1) == -730119);
    // Every day of the calendar follows the one before it.
    int64_t next = -730119;
    int wrong    = 0;
    for (int32_t y = 1; y <= 9999; y++)
        for (uint32_t m = 1; m <= 12; m++)
            for (uint32_t d = 1; d <= rbtsolar::days_in_month(y, m); d++)
                wrong += rbtsolar::days(y, m, d) != next++;
    CHECK(wrong == 0);
    CHECK(next - 1 == 2921939);
    CHECK(rbtsolar::days_in_month(1900, 2) == 28);
    CHECK(rbtsolar::days_in_month(2000, 2) == 29);
}

int main()
{
    test_noaa();
    test_azimuth_edges();
    test_days();
    if (failures)
    {
        std::printf("rbtmathsolar_internal_tests: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("rbtmathsolar_internal_tests: all passed\n");
    return 0;
}
