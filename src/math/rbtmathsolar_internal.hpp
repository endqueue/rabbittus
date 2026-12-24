#pragma once

// The position of the sun's steps (rbtmathsolar.h, "Definition") that its
// own tests read apart: 1 to 4 (the sun's place in the sky's own
// coordinates, NOAA's), 7 (the azimuth and the elevation) and 8 (NOAA's
// refraction), and the constants and helpers under them. Each operation is
// the Definition's, in its order, rounded once: every source that includes
// this is built with floating-point contraction off (CMakeLists.txt,
// rabbittus_no_contract). Of libm, only sqrt and fmod, which are exact by
// IEEE 754 and by C. Nothing here is writable.

#include "rbtmathfunctions_internal.hpp"

#include <cmath>
#include <cstdint>

namespace rbtsolar
{

// ---- CONSTANTS -------------------------------------------------------------------

constexpr double D2R      = 0x1.1df46a2529d39p-6;
constexpr double R2D      = 0x1.ca5dc1a63c1f8p+5;
constexpr double TWO_PI   = 0x1.921fb54442d18p+2;
constexpr double PI       = 0x1.921fb54442d18p+1;
constexpr double PARALLAX = 0x1.65a4ec8ec826ap-15;

// ---- HELPERS ---------------------------------------------------------------------

struct sine_cosine
{
    double sin, cos;
};

// SINCOS: |x| <= PI, through tan of the half angle.
inline sine_cosine sincos(double x)
{
    const double t = rbtfn::tan(x * 0.5);
    const double q = t * t;
    const double d = 1.0 + q;
    return {(t + t) / d, (1.0 - q) / d};
}

// SINCOS_DEG: any finite angle in degrees, reduced exactly first.
inline sine_cosine sincos_degrees(double a)
{
    double r = std::fmod(a, 360.0);
    if (r > 180.0)
        r = r - 360.0;
    else if (r < -180.0)
        r = r + 360.0;
    return sincos(r * D2R);
}

inline bool is_leap(int32_t year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }

inline uint32_t days_in_month(int32_t year, uint32_t month)
{
    constexpr uint8_t DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return month == 2 && is_leap(year) ? 29u : DAYS[month - 1];
}

// DAYS: from 2000-01-01, proleptic Gregorian, for the years 1 to 9999: in
// years that begin on 1 March, so that a leap day is a year's last, and eras
// of 400 of them (146,097 days). 730,425 days are from the first era's start
// (0000-03-01) to 2000-01-01.
inline int64_t days(int32_t year, uint32_t month, uint32_t day)
{
    const int64_t y            = (int64_t)year - (month <= 2 ? 1 : 0);
    const int64_t era          = y / 400;
    const int64_t year_of_era  = y - era * 400;
    const int64_t march_month  = month > 2 ? (int64_t)month - 3 : (int64_t)month + 9;
    const int64_t day_of_year  = (153 * march_month + 2) / 5 + (int64_t)day - 1;
    const int64_t day_of_era   = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + day_of_era - 730425;
}

// ---- STEPS 1 TO 4 ----------------------------------------------------------------

// Step 1's T: Julian centuries from 2000-01-01 12:00, of the day n and the
// seconds since its midnight.
inline double centuries(double n, double seconds, double delta_t)
{
    return ((n - 0.5) + ((seconds + delta_t) / 86400.0)) / 36525.0;
}

// The sun at T: what the later steps read of steps 2 to 4.
struct sun
{
    double sW;     // the sine of the moon's node, for the nutation
    double ce;     // the obliquity's cosine
    double cl, yv; // the equatorial x and y
    double sd, cd; // the declination's sine and cosine
};

inline sun sun_at(double T)
{
    // Step 2.
    double L0 = std::fmod(280.46646 + T * (36000.76983 + T * 0.0003032), 360.0);
    if (L0 < 0.0)
        L0 = L0 + 360.0;
    const double M   = 357.52911 + T * (35999.05029 - 0.0001537 * T);
    const double sM  = sincos_degrees(M).sin;
    const double s2M = sincos_degrees(2.0 * M).sin;
    const double s3M = sincos_degrees(3.0 * M).sin;
    // Step 3.
    const double C      = (sM * (1.914602 - T * (0.004817 + 0.000014 * T)) + s2M * (0.019993 - 0.000101 * T)) + s3M * 0.000289;
    const sine_cosine W = sincos_degrees(125.04 - 1934.136 * T);
    const double lam    = ((L0 + C) - 0.00569) - 0.00478 * W.sin;
    const double eps =
        (23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0) + 0.00256 * W.cos;
    // Step 4.
    const sine_cosine l = sincos_degrees(lam);
    const sine_cosine e = sincos_degrees(eps);
    sun s;
    s.sW = W.sin;
    s.ce = e.cos;
    s.cl = l.cos;
    s.yv = e.cos * l.sin;
    s.sd = e.sin * l.sin;
    s.cd = std::sqrt(s.cl * s.cl + s.yv * s.yv);
    return s;
}

// ---- STEP 7 ----------------------------------------------------------------------

// The azimuth of a direction's east and north parts, in [+0, TWO_PI).
inline double azimuth(double east, double north)
{
    if (east == 0.0 && north == 0.0)
        return 0.0;
    double az = rbtfn::atan2(east, north);
    if (az < 0.0)
    {
        az = az + TWO_PI;
        if (az >= TWO_PI)
            az = 0.0;
    }
    return az;
}

struct horizontal
{
    double az, el;
};

// The sun's azimuth and elevation at the hour angle H and the latitude phi,
// its parallax subtracted.
inline horizontal horizontal_of(const sun &s, const sine_cosine &H, const sine_cosine &phi)
{
    const double east  = 0.0 - (s.cd * H.sin);
    const double north = s.sd * phi.cos - (s.cd * H.cos) * phi.sin;
    const double up    = s.sd * phi.sin + (s.cd * H.cos) * phi.cos;
    const double el    = rbtfn::atan2(up, std::sqrt(east * east + north * north));
    return {azimuth(east, north), el - PARALLAX * sincos(el).cos};
}

// ---- STEP 8 ----------------------------------------------------------------------

// The elevation el (radians) with a standard atmosphere's refraction added.
inline double refract(double el)
{
    const double g = el * R2D;
    double r; // arcseconds
    if (g > 85.0)
        r = 0.0;
    else if (g > 5.0)
    {
        const double k  = rbtfn::tan(el);
        const double k3 = k * k * k;
        r               = (58.1 / k - 0.07 / k3) + 0.000086 / (k3 * k * k);
    }
    else if (g > -0.575)
        r = 1735.0 + g * (-518.2 + g * (103.4 + g * (-12.79 + g * 0.711)));
    else
        r = -20.772 / rbtfn::tan(el);
    return el + (r / 3600.0) * D2R;
}

} // namespace rbtsolar
