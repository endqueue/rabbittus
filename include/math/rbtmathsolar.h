#ifndef RBTMATHSOLAR_H
#define RBTMATHSOLAR_H

/**
 * @file rbtmathsolar.h
 * @brief Rabbittus Math's position of the sun: its direction from a place
 * on Earth at an instant, as an azimuth, an elevation and a unit vector,
 * the same bits on every platform.
 *
 * Built in src/math/rbtmathsolar.cpp (its steps 1 to 4, 7 and 8 in
 * src/math/rbtmathsolar_internal.hpp), with headless tests in
 * tests/rbtmathsolar_tests.c, tests/rbtmathsolar_bits_tests.c and
 * tests/rbtmathsolar_internal_tests.cpp. In no umbrella header: a caller
 * includes it.
 *
 * Pure maths: an instant (a date in the proleptic Gregorian calendar and the
 * seconds since its midnight, UTC) and a place (a latitude and a longitude
 * on the WGS 84 ellipsoid, geodetic) in, the sun's direction out. No clock,
 * no time zone, no place's name: turning a local time into UTC, and a date
 * of another calendar into this one, is the caller's.
 *
 * General purpose: nothing here knows what the direction is for (a light,
 * a shadow study, a panel's angle, a sundial).
 *
 * Out of scope: rise, set and transit times; the moon and the planets;
 * refraction by a measured atmosphere (temperature, pressure); the sun's
 * distance, its disc, or its colour; a float version; a GPU's copy.
 *
 * @par The algorithm
 * NOAA's solar position algorithm (NOAA's Global Monitoring Laboratory's
 * solar calculator and its spreadsheets), after Meeus' Astronomical
 * Algorithms (2nd ed., chapters 12 and 25), with two changes that bring it
 * closer to the sun: the sun's apparent longitude and the obliquity are
 * NOAA's, from low-order series in the Julian century, and so is its model of
 * refraction; the hour angle is Greenwich apparent sidereal time at UT
 * (Meeus 12.4, with the nutation in right ascension) less the sun's right
 * ascension, not NOAA's equation of time; and the sun's parallax (8.794
 * arcseconds times the elevation's cosine) is subtracted from the elevation,
 * so that it is seen from the Earth's surface, not its centre. Written out
 * under "Definition".
 *
 * @par Accuracy
 * Measured against JPL Horizons (DE441), the angle between the directions:
 * within 0.0103 degrees from 1800 to 2100 (median 0.0024; one instant of 720
 * past 0.01), and the elevation at the poles within 0.0023. Every other year
 * is approximate, by samples: within 0.009 degrees for the years 1 to 5199,
 * then growing, 0.023 by 6100, 0.045 by 7100, 0.088 by 8100, 0.16 by 9100 and
 * 0.26 by 9999. The declination and the refraction are within 1e-10 degrees
 * of NOAA's own spreadsheet's (1901 to 2099). Past the present, every figure
 * assumes the caller's delta T is right.
 * Error sources beyond these, the caller's: the time is UT (UTC from 1972,
 * UT1 before), and UTC is not UT1 (|UT1 - UTC| <= 0.9 s, so the hour angle
 * is off by at most 0.0038 degrees); a leap second (23:59:60) has no
 * seconds value of its own (pass 86399 plus its fraction, 1 s off at most,
 * 0.0042 degrees); delta T left at 0 puts the sun where it was on its path
 * delta T earlier, at most 0.012 degrees per 1000 s of the true delta T
 * (under 0.001 today, about 0.12 in the year 1); refraction is a standard
 * atmosphere's, and near the horizon the true one's differs by a large
 * fraction of a degree.
 *
 * @par Same bits
 * Every call gives the same bits on every platform for the same input, in
 * the default floating-point environment (round to nearest, no trap
 * enabled): every operation is the Definition's, built without
 * floating-point contraction; its sines and cosines are composed from
 * rbtmathfunctions.h's tan, its arctangents are its atan2, and of the
 * platform's library only IEEE 754's correctly rounded sqrt and the exact
 * fmod are used (fmod's exactness on MSVC's, Apple's and bionic's libm:
 * Not verified yet; a test checks it over the range reached, |a| up to
 * 1.1e9). On a thread that flushes subnormals to zero the results are the
 * same: a subnormal input is absorbed by the sum it enters (measured on x86
 * with FTZ and DAZ; arm64's FPCR.FZ owed). A result never changes once
 * released.
 *
 * @par Definition
 * Enough for an independent copy to give the same bits.
 * @verbatim
 * Every operation is one IEEE 754 binary64 operation, rounded to nearest
 * (ties to even), in the order the parentheses give; a + b + c is
 * ((a + b) + c), a b c is ((a b) c). A product (juxtaposition) and a
 * quotient bind tighter than + and -, and are taken left to right among
 * themselves: a b / c is ((a b) / c), a / b c is ((a / b) c). A - before a
 * decimal is part of the constant. TAN(x) and ATAN2(y, x) are
 * rbtmathfunctions.h's. sqrt is IEEE 754's; fmod(a, b) is C's (exact; its
 * result has a's sign). Each decimal constant is the double given here:
 *   280.46646 0x1.187769ec2ce46p+8; 36000.76983 0x1.19418a272862fp+15;
 *   0.0003032 0x1.3deda158aabcp-12; 357.52911 0x1.658773c0c1fc9p+8;
 *   35999.05029 0x1.193e19bf9c62ap+15; 0.0001537 0x1.42550f260db0cp-13;
 *   1.914602 0x1.ea235b4edb2f6p+0; 0.004817 0x1.3bafd976ff3aep-8;
 *   0.000014 0x1.d5c31593e5fb7p-17;
 *   0.019993 0x1.4790b84988095p-6; 0.000101 0x1.a79fec99f1ae3p-14;
 *   0.000289 0x1.2f09d8c6d612cp-12; 125.04 0x1.f428f5c28f5c3p+6;
 *   1934.136 0x1.e388b43958106p+10; 0.00569 0x1.74e65bea0ba1fp-8;
 *   0.00478 0x1.394317acc4ef9p-8; 21.448 0x1.572b020c49ba6p+4;
 *   46.815 0x1.76851eb851eb8p+5; 0.00059 0x1.355475a31a4bep-11;
 *   0.001813 0x1.db445ed4a1ad6p-10; 0.00256 0x1.4f8b588e368f1p-9;
 *   58.1 0x1.d0ccccccccccdp+5; 0.07 0x1.1eb851eb851ecp-4;
 *   0.000086 0x1.68b5cbff47736p-14; 0.575 0x1.2666666666666p-1;
 *   518.2 0x1.031999999999ap+9; 103.4 0x1.9d9999999999ap+6;
 *   12.79 0x1.9947ae147ae14p+3; 0.711 0x1.6c083126e978dp-1;
 *   20.772 0x1.4c5a1cac08312p+4;
 *   280.46061837 0x1.1875eb15e3164p+8; 360.98564736629 0x1.68fc5362c39aap+8;
 *   0.000387933 0x1.96c6f8c4c4b7fp-12. (Integers and 0.5 exact.)
 *
 * CONSTANTS.
 *   D2R    = 0x1.1df46a2529d39p-6      (pi / 180)
 *   R2D    = 0x1.ca5dc1a63c1f8p+5      (180 / pi)
 *   TWO_PI = 0x1.921fb54442d18p+2
 *   PI     = 0x1.921fb54442d18p+1      (180 D2R rounds to it exactly)
 *   PARALLAX = 0x1.65a4ec8ec826ap-15   ((8.794 / 3600) D2R, two roundings:
 *            8.794 arcseconds in radians)
 *
 * HELPERS.
 *   SINCOS(x), for |x| <= PI: t = TAN(x 0.5); q = t t; d = 1 + q;
 *     sin = (t + t) / d; cos = (1 - q) / d.
 *     (x 0.5 is exact; |t| < 2^54 at |x| <= PI, so q never overflows.
 *     Measured against long double over 2 million arguments and the bad
 *     spots, x at and next to +-PI, +-PI/2, 0: within 2.4e-16 of the true
 *     value, absolute, for both.)
 *   SINCOS_DEG(a), a in degrees: r = fmod(a, 360); r > 180: r = r - 360;
 *     r < -180: r = r + 360 (both exact, Sterbenz's lemma); SINCOS(r D2R).
 *   DAYS(y, m, d): the days from 2000-01-01 to y-m-d in the proleptic
 *     Gregorian calendar, exact (Hinnant's days_from_civil less 10957),
 *     every quantity int64_t, divisions truncating, each non-negative for
 *     the years 1 to 9999.
 *
 * POSITION, for an instant (year, month, day, s) and the desc's latitude
 * phi, longitude lon (degrees), delta T dT (seconds) and refraction:
 *   1. n = DAYS(year, month, day), as a double (exact: |n| < 2^22);
 *      D = (n - 0.5) + ((s + dT) / 86400);
 *      T = D / 36525.
 *   2. L0 = fmod(280.46646 + T (36000.76983 + T 0.0003032), 360);
 *      L0 < 0: L0 = L0 + 360.
 *      M = 357.52911 + T (35999.05029 - 0.0001537 T).
 *      sM = sin of SINCOS_DEG(M); s2M = sin of SINCOS_DEG(2 M);
 *      s3M = sin of SINCOS_DEG(3 M).
 *   3. C = (sM (1.914602 - T (0.004817 + 0.000014 T)) +
 *          s2M (0.019993 - 0.000101 T)) + s3M 0.000289.
 *      W = 125.04 - 1934.136 T; (sW, cW) = SINCOS_DEG(W).
 *      lam = ((L0 + C) - 0.00569) - 0.00478 sW.
 *      eps = (23 + (26 + (21.448 - T (46.815 + T (0.00059 - T 0.001813)))
 *            / 60) / 60) + 0.00256 cW.
 *   4. (sl, cl) = SINCOS_DEG(lam); (se, ce) = SINCOS_DEG(eps);
 *      sd = se sl; yv = ce sl; cd = sqrt(cl cl + yv yv).
 *   5. Du = (n - 0.5) + (s / 86400); Tu = Du / 36525;
 *      G = ((280.46061837 + 360.98564736629 Du) + 0.000387933 Tu Tu)
 *          - (((Tu Tu) Tu) / 38710000);
 *      H = ((G + (-0.00478 sW) ce) + lon) - ATAN2(yv, cl) R2D.
 *   6. (sH, cH) = SINCOS_DEG(H); (sp, cp) = SINCOS_DEG(phi).
 *   7. east = 0 - (cd sH) (never -0); north = sd cp - (cd cH) sp;
 *      up = sd sp + (cd cH) cp.
 *      el = ATAN2(up, sqrt(east east + north north)).
 *      east and north both compare equal to 0 (either sign): az = +0.
 *      Otherwise az = ATAN2(east, north);
 *      az < 0: az = az + TWO_PI, and then az >= TWO_PI: az = +0.
 *      (sE, cE) = SINCOS(el); el = el - PARALLAX cE.
 *   8. Refraction STANDARD only: g = el R2D;
 *      g > 85: r = 0.
 *      Else g > 5: k = TAN(el); k3 = k k k;
 *        r = (58.1 / k - 0.07 / k3) + 0.000086 / (k3 k k).
 *      Else g > -0.575: r = 1735 + g (-518.2 + g (103.4 + g (-12.79 +
 *        g 0.711))).
 *      Else r = -20.772 / TAN(el).
 *      el = el + (r / 3600) D2R.                    (r in arcseconds)
 *   9. (sa, ca) = SINCOS(az <= PI ? az : az - TWO_PI); (sx, cx) = SINCOS(el).
 *      direction = (sa cx, ca cx, sx).
 * @endverbatim
 *
 * @par Edges, each by the Definition, none a special case but the zenith's
 * - At a pole: no direction is north, and the azimuth is the limit along
 *   the desc's meridian: at 90 north, the hour angle plus 180 degrees; at
 *   90 south, minus the hour angle; the elevation as anywhere.
 * - The sun at the zenith or the nadir exactly (east and north both 0):
 *   the azimuth is +0; direction (0, 0, +-1) within its rounding.
 * - The years 1 and 9999 are accepted whole, their accuracy as stated;
 *   seconds -0 is 0, and the largest accepted is the double below 86400.
 * - Below the horizon: the elevation is negative, down to -pi/2; with
 *   refraction STANDARD, NOAA's below-horizon term is added as NOAA does.
 * - Longitude 180 and -180 are the same meridian: the hour angle, a sum of
 *   up to 1.1e9 degrees, within that sum's last place (1.2e-7 degrees), the
 *   directions within 3e-9 radians (the azimuth more near the zenith), not
 *   always the same bits.
 * - 29 February is a date in a Gregorian leap year only (every fourth year,
 *   but not a century's unless divisible by 400: 2000 yes, 1900 no).
 * - The calendar is proleptic: a date before 1582-10-15 is the Gregorian
 *   calendar's, not the Julian one a historical record gives.
 *
 * @par Threads
 * Every call reads only its arguments and writes only its output, so any of
 * them may run at once, from any thread, on any data; nothing is held
 * between calls.
 *
 * @par Results
 * Calls return RBT_RESULT (rbtcore.h): RBT_RESULT_OK; or
 * RBT_RESULT_STRUCT_WRONG_TYPE, RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN or
 * RBT_RESULT_INVALID_ARGUMENT, with the reason in the RBTMATH_ERROR the
 * caller passes (NULL to skip it), nothing written; on success its message
 * is empty. Checked in order, one check and one message each, before any
 * arithmetic: the desc (NULL; its type; its next; then field by field in the
 * struct's order), then the arrays (each NULL with a count above 0, in
 * parameter order; the output overlapping the input), then every instant,
 * in index order, field by field (its index named).
 *
 * @par Allocation
 * None: a call writes only into the caller's array and its own stack.
 */

#include "../rbtcore.h"
#include "rbtmatherror.h"

#include <stdint.h>

#if __cplusplus
extern "C" {
#endif

/**
 * @brief The largest |delta T| a desc may give: 10^6 seconds (11.6
 * days; delta T is about 10,600 s in the year 1, and its extrapolations
 * reach about 2.2 x 10^5 s by 9999).
 *
 * It keeps every angle the Definition reduces finite and its series in the
 * range measured.
 */
#define RBTMATH_SOLAR_MAX_DELTA_T_SECONDS 1000000.0

/**
 * @brief The first year an instant may have.
 *
 * The proleptic Gregorian calendar's four-digit years; the accuracy before
 * 1800 and past 2100 is stated ("Accuracy"), not refused.
 */
#define RBTMATH_SOLAR_MIN_YEAR 1
/** @brief The last year an instant may have. */
#define RBTMATH_SOLAR_MAX_YEAR 9999

/**
 * @brief Whether the elevation includes the atmosphere's refraction.
 *
 * Refracted is where the sun is seen, not refracted where it is: the
 * caller's choice, with no default.
 */
typedef enum RBTMATH_SOLAR_REFRACTION RBT_ENUM_BASE {
	/** Never valid: a desc left zeroed is refused. */
	RBTMATH_SOLAR_REFRACTION_UNKNOWN = 0,
	/** No atmosphere: the elevation from the place, the sun's parallax
	 * subtracted (Definition, step 7). */
	RBTMATH_SOLAR_REFRACTION_NONE = 1,
	/** NOAA's model of a standard atmosphere's refraction added to the
	 * elevation (Definition, step 8): 0 above 85 degrees, about 0.48
	 * degrees at the horizon. */
	RBTMATH_SOLAR_REFRACTION_STANDARD = 2,
} RBTMATH_SOLAR_REFRACTION;

/**
 * @brief A place, and what applies to every instant of a call.
 *
 * Only read during the call.
 */
typedef struct RBTMATH_SOLAR_POSITION_DESC {
	/** RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC; `next` NULL (nothing
	 * chains on yet). */
	RBT_STRUCT_BASE base;
	/** Geodetic latitude in degrees, north positive: finite, -90 to 90. */
	double latitude_degrees;
	/** Longitude in degrees, east positive: finite, -180 to 180. */
	double longitude_degrees;
	/** Delta T, TT - UT1, in seconds: finite, |delta T| at most
	 * #RBTMATH_SOLAR_MAX_DELTA_T_SECONDS. 0 takes UT for TT, which puts
	 * the sun up to 0.012 degrees back on its path per 1000 s of the true
	 * delta T ("Accuracy"). The caller's, since it is measured, not
	 * computed, and its future is a forecast. */
	double delta_t_seconds;
	/** Whether the elevation is refracted: NONE or STANDARD. */
	RBTMATH_SOLAR_REFRACTION refraction;
} RBTMATH_SOLAR_POSITION_DESC;

/**
 * @brief An instant: a UTC date and the seconds since its midnight.
 *
 * 16 bytes, no padding.
 */
/* Frozen: a value, read in arrays. It never changes; a new need gets a new type. */
typedef struct RBTMATH_SOLAR_INSTANT {
	/** #RBTMATH_SOLAR_MIN_YEAR to #RBTMATH_SOLAR_MAX_YEAR, proleptic
	 * Gregorian. */
	int32_t year;
	/** 1 to 12. */
	uint16_t month;
	/** 1 to the month's days in that year. */
	uint16_t day;
	/** Seconds since the day's midnight, UT (UTC from 1972): finite, 0
	 * or more, below 86400. A leap second's (23:59:60) is passed as 86399
	 * plus its fraction. */
	double utc_seconds;
} RBTMATH_SOLAR_INSTANT;

/**
 * @brief Where the sun is, seen from the desc's place.
 *
 * Both the angles and the vector: one made from the other by the platform's
 * sin and cos would not be the same bits everywhere.
 */
/* Frozen: a value the call fills. It never changes; a new need gets a new type. */
typedef struct RBTMATH_SOLAR_POSITION {
	/** Clockwise from north, eastward, in radians: 0 or more, below 2 pi;
	 * +0 with the sun at the zenith or the nadir exactly. */
	double azimuth_radians;
	/** Above the horizon, in radians, -pi/2 to pi/2, refracted as the
	 * desc says. */
	double elevation_radians;
	/** The unit vector toward the sun in the place's east, north and up
	 * axes (x east, y north, z up; right-handed), of the azimuth and
	 * elevation above: length 1 within 3 ulps. */
	double direction[3];
} RBTMATH_SOLAR_POSITION;

/**
 * @brief The sun's position from one place at each instant.
 *
 * An instant is UT, so the call has no time zone: a UTC offset is the
 * caller's to apply. Each position depends only on the desc and its own
 * instant, so a batch split anywhere gives the same bits.
 *
 * @param[in]  desc          The place. Only read during the call.
 * @param[in]  instants      @p count instants. Only read during the call.
 *                           NULL with a count of 0.
 * @param[in]  count         How many; 0 checks the desc and writes nothing.
 * @param[out] out_positions @p count positions, by index. NULL with a count
 *                           of 0. May not overlap @p instants.
 * @param[out] error         Why it failed, when it did. May be NULL.
 *
 * @return RBT_RESULT_OK; RBT_RESULT_STRUCT_WRONG_TYPE for a desc of another
 *         type; RBT_RESULT_STRUCT_UNKNOWN_IN_CHAIN for a desc with `next`
 *         set; RBT_RESULT_INVALID_ARGUMENT, in this order, for a NULL desc
 *         (checked first), a latitude not finite or past +-90, a longitude
 *         not finite or past +-180, a delta T not finite or past its
 *         bound, a refraction not NONE or STANDARD, a NULL array with a
 *         count above 0, @p out_positions overlapping @p instants (address
 *         ranges compared as integers), or an instant (its index named)
 *         whose year is outside 1 to 9999, month outside 1 to 12, day
 *         outside its month (29 February in a common year), or seconds not
 *         finite, below 0 or 86400 or more. Nothing is written on failure.
 */
RBT_RESULT rbtmath_solar_compute_positions(
	const RBTMATH_SOLAR_POSITION_DESC *desc,
	const RBTMATH_SOLAR_INSTANT *instants,
	uint32_t count,
	RBTMATH_SOLAR_POSITION *out_positions,
	RBTMATH_ERROR *error);

#if __cplusplus
}
#endif

#endif // RBTMATHSOLAR_H
