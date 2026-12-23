/*
 * rbtmath_solar_draft.h - Rabbittus Math: the sun's position, the same bits on
 * every platform (card A89).
 *
 * DRAFT, not approved. Card A89, decided 2026-12-01 (DECISIONS.md, "Decided",
 * "A85 to A93"); its sources decided 2026-12-22 ("A89's sources"). Not built,
 * not in any target. Version 4.
 *   Version 1: the first. Version 2, lens 1 (the astronomy); 3, lens 2
 *   (the bits); 4, lens 3 (the tests, and the whole against the card).
 *   Findings: the workspace's prompts/owed_drafts_21_a89_record.md.
 *
 * Written against rabbittus at ece30c6 (0.3.0, untagged): include/rbtcore.h,
 * include/math/rbtmathfunctions.h, rbtmatherror.h, rbtmathmedium.h and
 * rbtmathnoise.h as read on 2026-12-22, src/math/rbtmathfunctions_internal.hpp,
 * CMakeLists.txt and abi.txt.
 *
 * Every declaration below is marked [ADDED], [CHANGED] or [REMOVED]; nothing
 * unmarked changes. It is the whole of a new header,
 * include/math/rbtmathsolar.h, all [ADDED], but one [CHANGED] line of
 * include/rbtcore.h (a struct type, a macro here so that the file compiles).
 * Checked with
 *   clang -fsyntax-only -std=c11 -Wall -Wextra -Werror -pedantic -I include -x c
 *   clang -fsyntax-only -std=c++17 -Wall -Wextra -Werror -pedantic -I include -x c++
 * and the same with gcc, after math/rbtmathfunctions.h. No macro set: the
 * module has no platform's code.
 *
 * ---------------------------------------------------------------------------
 * Why
 * ---------------------------------------------------------------------------
 *
 * A caller placing a model on Earth lights it by the sun at a date and a
 * time: the sun's direction from a place. It is pure maths (an instant and a
 * place in, two angles out), wanted the same on every platform (a shadow
 * study saved on one machine and opened on another draws the same shadows,
 * and a test compares bits), and the caller has no sin or cos that gives the
 * same bits (libm's differ in their last bits between platforms; Rabbittus
 * Math has tan, atan, atan2, exp2, exp and log2 only). So it is Rabbittus
 * Math's, beside its elementary functions, which it is built from.
 *
 * The algorithm is NOAA's (its solar calculator and spreadsheets,
 * https://gml.noaa.gov/grad/solcalc/calcdetails.html, read 2026-12-22),
 * after Meeus' Astronomical Algorithms (2nd ed., 1998, chapters 25 and 28):
 * the sun's low-precision coordinates, Smart's equation of time, the hour
 * angle from it, and NOAA's model of refraction. It is written below as its
 * spreadsheet's formulas (NOAA_Solar_Calculations_day.ods, columns G to AH),
 * with three differences, none of them a change of the algorithm: the angles
 * are reduced exactly before each sine and cosine; the Julian century is
 * worked out from a day count, not a Julian day (more bits, the same value);
 * and the azimuth and elevation come from a vector by atan2, not by acos,
 * which is ill-conditioned near the zenith and undefined at a pole.
 *
 * ---------------------------------------------------------------------------
 * Accuracy, measured (the record, lens 1)
 * ---------------------------------------------------------------------------
 *
 * Against NOAA's own equations: its day spreadsheet run headless by
 * LibreOffice 25.8's UNO interface, 30 places and dates from 1901 to 2099,
 * 240 rows each (7,200), with the time zone 0 and the caller's delta T 0:
 * elevation, declination and refraction within 1e-10 degrees, the equation
 * of time within 1.1e-10 minutes, the azimuth within 1.7e-9 degrees where
 * the latitude is inside +-89.99 and the elevation inside +-89 (the
 * spreadsheet's acos, not this definition, loses bits outside: 5.4e-7
 * degrees at 89.9999 north; at a pole its azimuth is noise).
 *
 * Against an independent source, JPL Horizons (DE441; airless apparent
 * azimuth and elevation, quantity 4; its TDB - UT, quantity 30, given as
 * delta T), the angle between the two directions (instants drawn by
 * Python's random; version 1's low-bit LCG had sampled only January, May
 * and September, lens 1):
 * - 1800 to 2100, 720 instants (216 at 18 places, every month; and 504 on
 *   3 November and 11 February, every 2 hours, at 3 places, every 50
 *   years, where Smart's equation of time is furthest off, about 3 s of
 *   time): at most 0.0175 degrees (Mauna Kea, 2100-11-03), median 0.0085;
 *   240 of the 720 past 0.01. The poles' elevation, 24 instants: within
 *   0.0046.
 * - Samples, not bounds: 8 instants a century at 8 places, years 1 to
 *   9999, the worst a century: 0.086 degrees in the 1st century falling to
 *   0.017 by the 13th; 0.0066 to 0.017 from the 13th to the 31st (add the
 *   November excess above); then rising, 0.044 by 4100, 0.087 by 5100,
 *   0.16 by 6100, 0.26 by 7100, 0.39 by 8100, 0.78 by 9999 (the record
 *   lists every century). Two causes, apart from Smart's truncation (lens 1,
 *   P1.4): the hour angle's mean sun is L0 at T, not at UT, so delta T
 *   moves it with the true sun and the far past keeps delta T's error
 *   (0.086 to 0.035 in the 1st century with L0 at UT); and L0's T^2 term
 *   is not sidereal time's (0.77 to 0.27 at 9999 with GMST's terms).
 *   Past the present the "truth" holds Horizons' last delta T (69.18 s);
 *   the real sun's position then rests on the caller's forecast.
 * - The delta T field barely acts on these equations: delta T moves L0 and
 *   the sun's right ascension together, so the hour angle hardly changes
 *   and only the declination moves (at most 0.0013 degrees per 1000 s;
 *   the 1st century's worst 0.098 with delta T 0 against 0.086).
 * Horizons is topocentric and NOAA geocentric: the sun's parallax, at most
 * 8.9 arcseconds (0.0025 degrees at perihelion), is in those numbers.
 *
 * So this header promises (its "Accuracy" below) 0.018 degrees from 1800 to
 * 2100 and states every other year approximate. NOAA itself: "very good
 * for years between 1800 and 2100. Results should still be sufficiently
 * accurate for the range from -1000 to 3000." Card A89 and its TODO line
 * asked for "NOAA's examples within 0.01 degrees": that holds (1e-10), but
 * shows only that NOAA's equations are written down faithfully. Against
 * the sun itself, 0.01 holds (0.0102 at worst, one instant in 720) with
 * two changes to NOAA's algorithm, measured, which are question Q1 (the
 * record, "For the user"), not made here, since the card decided NOAA's:
 *   Q1 (b): the hour angle from Greenwich sidereal time at UT (Meeus 12.4,
 *   with nutation in right ascension) less the sun's right ascension,
 *   instead of Smart's equation of time; and the sun's parallax subtracted
 *   from the elevation (8.794 arcseconds times its cosine). Measured on the
 *   same 720: at most 0.0102 degrees (one instant past 0.01, McMurdo
 *   2013-06-01), median 0.0023; on the November and February sweeps at
 *   most 0.0059; years 1 to 5099 at most 0.0089 a century's sample; 0.023
 *   by 6100, 0.044 by 7100, 0.087 by 8100, 0.25 by 9999. Its delta T acts
 *   fully (the 1st century 0.0040 with Horizons' delta T, 0.12 with 0).
 *   Its lines are marked "Q1 (b)" in the Definition below.
 *
 * ---------------------------------------------------------------------------
 * The header: include/math/rbtmathsolar.h [ADDED], whole
 * ---------------------------------------------------------------------------
 *
 * [ADDED] The file comment, as the header has it:
 *
 * @file rbtmathsolar.h
 * @brief Rabbittus Math's position of the sun: its direction from a place
 * on Earth at an instant, as an azimuth, an elevation and a unit vector,
 * the same bits on every platform.
 *
 * Built in src/math/rbtmathsolar.cpp (its step 7 in
 * src/math/rbtmathsolar_internal.hpp), with headless tests in
 * tests/rbtmathsolar_tests.c, tests/rbtmathsolar_bits_tests.c and
 * tests/rbtmathsolar_internal_tests.cpp. In no
 * umbrella header: a caller includes it.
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
 * Algorithms (2nd ed., chapters 25 and 28): the sun's apparent longitude
 * and the obliquity from low-order series in the Julian century, the hour
 * angle from the equation of time, and the azimuth and elevation from both.
 * Written out under "Definition".
 *
 * @par Accuracy
 * Measured against JPL Horizons (DE441), the angle between the directions:
 * within 0.018 degrees from 1800 to 2100 (median 0.0085). Every other year
 * is approximate, by samples: about 0.09 degrees for the years 1 to 1200
 * and 0.02 from 1200 to 3100, growing past 3100 to 0.09 by 5100 and 0.78 by
 * 9999. Within 1e-10 degrees of NOAA's own spreadsheet in elevation and
 * 2e-9 in azimuth (1901 to 2099; the azimuth where |latitude| < 89.99 and
 * |elevation| < 89). Past the present,
 * every figure assumes the caller's delta T is right.
 * Error sources beyond these, the caller's: the time is UT (UTC from 1972,
 * UT1 before), and UTC is not UT1 (|UT1 - UTC| <= 0.9 s, so the hour angle
 * is off by at most 0.0038 degrees); a leap second (23:59:60) has no
 * seconds value of its own (pass 86399 plus its fraction, 1 s off at most,
 * 0.0042 degrees); delta T left at 0 moves the declination only, by at
 * most 0.0013 degrees per 1000 s of the true delta T (under 0.0001 today,
 * about 0.012 in the year 1); refraction is a standard atmosphere's, and
 * near the horizon the true one's differs by a large fraction of a degree.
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
 * 9e6, 1.1e9 by Q1 (b)). On a thread that flushes subnormals to zero the
 * results are the same: no intermediate is subnormal, and a subnormal
 * input is absorbed by the sum it enters (measured on x86 with FTZ and
 * DAZ; arm64's FPCR.FZ owed). A result never changes once released.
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
 *   0.016708634 0x1.11c11725d038p-6; 0.000042037 0x1.60a1c525fe303p-15;
 *   0.0000001267 0x1.10160fc64d8p-23; 1.914602 0x1.ea235b4edb2f6p+0;
 *   0.004817 0x1.3bafd976ff3aep-8; 0.000014 0x1.d5c31593e5fb7p-17;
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
 *   20.772 0x1.4c5a1cac08312p+4; Q1 (b): 280.46061837
 *   0x1.1875eb15e3164p+8; 360.98564736629 0x1.68fc5362c39aap+8;
 *   0.000387933 0x1.96c6f8c4c4b7fp-12. (Integers, 0.5 and 1.25 exact.)
 *
 * CONSTANTS.
 *   D2R    = 0x1.1df46a2529d39p-6      (pi / 180)
 *   R2D    = 0x1.ca5dc1a63c1f8p+5      (180 / pi)
 *   TWO_PI = 0x1.921fb54442d18p+2
 *   PI     = 0x1.921fb54442d18p+1      (180 D2R rounds to it exactly)
 *   Q1 (b): PARALLAX = 0x1.65a4ec8ec826ap-15  ((8.794 / 3600) D2R, two
 *            roundings: 8.794 arcseconds in radians)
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
 *      e = 0.016708634 - T (0.000042037 + 0.0000001267 T).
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
 *   5. ty = TAN((eps D2R) 0.5); y = ty ty;
 *      (s2L, c2L) = SINCOS_DEG(2 L0); s4L = sin of SINCOS_DEG(4 L0);
 *      E = 4 (R2D ((((y s2L - 2 e sM) + 4 e y sM c2L) - 0.5 y y s4L)
 *          - 1.25 e e s2M))                         (minutes of time)
 *   6. H = (((s / 240) + (E / 4)) + lon) - 180; (sH, cH) = SINCOS_DEG(H);
 *      (sp, cp) = SINCOS_DEG(phi).
 *      Q1 (b): H is instead the following, before (sH, cH) are taken:
 *      Du = (n - 0.5) + (s / 86400); Tu = Du / 36525;
 *      G = ((280.46061837 + 360.98564736629 Du) + 0.000387933 Tu Tu)
 *          - (((Tu Tu) Tu) / 38710000);
 *      H = ((G + (-0.00478 sW) ce) + lon) - ATAN2(yv, cl) R2D.
 *   7. east = 0 - (cd sH) (never -0); north = sd cp - (cd cH) sp;
 *      up = sd sp + (cd cH) cp.
 *      el = ATAN2(up, sqrt(east east + north north)).
 *      east and north both compare equal to 0 (either sign): az = +0.
 *      Otherwise az = ATAN2(east, north);
 *      az < 0: az = az + TWO_PI, and then az >= TWO_PI: az = +0.
 *      Q1 (b), after el: (sE, cE) = SINCOS(el);
 *      el = el - PARALLAX cE.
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
 * - Longitude 180 and -180 are the same meridian: the hour angle within
 *   an ulp, the directions within 1e-13 radians (the azimuth more near the
 *   zenith), not always the same bits.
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

#include "math/rbtmathfunctions.h"

#include <stdint.h>

#if __cplusplus
extern "C" {
#endif

/* [CHANGED] include/rbtcore.h, RBT_STRUCT_TYPE, in Rabbittus Math's block
 * after RBT_STRUCT_TYPE_MATH_NOISE_WARP_DESC = 4008 (its comment line gains
 * math/rbtmathsolar.h):
 *	RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC = 4009, (RBTMATH_SOLAR_POSITION_DESC.)
 * Why: the desc below has a base; 4009 is the block's next free value. */
#define RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC ((RBT_STRUCT_TYPE)4009)

/**
 * @brief [ADDED] The largest |delta T| a desc may give: 10^6 seconds (11.6
 * days; delta T is about 10,600 s in the year 1, and its extrapolations
 * reach about 2.2 x 10^5 s by 9999).
 * Why: a bound keeps every angle the Definition reduces finite and its
 * series in the range measured; a constant, since the design imposes it.
 */
#define RBTMATH_SOLAR_MAX_DELTA_T_SECONDS 1000000.0

/**
 * @brief [ADDED] The first year an instant may have.
 * Why (both years): the proleptic Gregorian calendar's four-digit years,
 * the range a date is written in, inside which no day count can overflow;
 * the accuracy past 2100 and before 1800 is stated, not refused (Q2).
 */
#define RBTMATH_SOLAR_MIN_YEAR 1
/** @brief [ADDED] The last year an instant may have. */
#define RBTMATH_SOLAR_MAX_YEAR 9999

/**
 * @brief [ADDED] Whether the elevation includes the atmosphere's refraction.
 * Why: a light's direction wants where the sun is seen (refracted), a
 * comparison with an ephemeris or a geometric construction wants where it
 * is (not); the caller's choice, with no default.
 */
typedef enum RBTMATH_SOLAR_REFRACTION RBT_ENUM_BASE {
	/** Never valid: a desc left zeroed is refused. */
	RBTMATH_SOLAR_REFRACTION_UNKNOWN = 0,
	/** The geometric elevation, no atmosphere. */
	RBTMATH_SOLAR_REFRACTION_NONE = 1,
	/** NOAA's model of a standard atmosphere's refraction added to the
	 * elevation (Definition, step 8): 0 above 85 degrees, about 0.48
	 * degrees at the horizon. */
	RBTMATH_SOLAR_REFRACTION_STANDARD = 2,
} RBTMATH_SOLAR_REFRACTION;

/**
 * @brief [ADDED] A place, and what applies to every instant of a call.
 * Only read during the call.
 * Why a desc, not arguments: it may grow (a pressure and temperature for
 * refraction, an observer's height), so it has a base.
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
	 * #RBTMATH_SOLAR_MAX_DELTA_T_SECONDS. 0 is NOAA's own equations, which
	 * ignore it ("Accuracy" says what that costs). The caller's, since it
	 * is measured, not computed, and its future is a forecast. */
	double delta_t_seconds;
	/** Whether the elevation is refracted: NONE or STANDARD. */
	RBTMATH_SOLAR_REFRACTION refraction;
} RBTMATH_SOLAR_POSITION_DESC;

/**
 * @brief [ADDED] An instant: a UTC date and the seconds since its midnight.
 * Why a struct of a calendar date, not a Julian date: a date is what a
 * caller has, and only a date can be checked (no 31 April, no 29 February
 * 2100); the day count is exact in integers. 16 bytes, no padding.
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
	 * or more, below 86400. A leap second's (23:59:60) is passed as 86399 plus its
	 * fraction. */
	double utc_seconds;
} RBTMATH_SOLAR_INSTANT;

/**
 * @brief [ADDED] Where the sun is, seen from the desc's place.
 * Why both the angles and the vector: a caller shows the angles and lights
 * by the vector, and has no sin or cos of the same bits to make one from
 * the other.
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
 * @brief [ADDED] The sun's position from one place at each instant.
 * Why one place and many instants: a caller animating a day or a year at a
 * site makes one call; places differ by call. Named as its neighbours'
 * batch calls (rbtmath_noise_compute_points), not R6's
 * rbtmath_solar_position. An instant is UT, so the call has no time zone:
 * the UTC offset the TODO line names is the caller's to apply.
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

/*
 * ---------------------------------------------------------------------------
 * The build [ADDED]
 * ---------------------------------------------------------------------------
 *
 * - src/math/rbtmathsolar.cpp (4 spaces, Allman, as the newer modules),
 *   including src/math/rbtmathfunctions_internal.hpp for TAN and ATAN2 a
 *   value at a time, as rbtmathmedium.cpp does; its helpers static but
 *   step 7, an inline function in src/math/rbtmathsolar_internal.hpp (so
 *   the internal test reaches it), both in the source list.
 * - CMakeLists.txt: the source in the library's source list after
 *   src/math/rbtmathfunctions_internal.hpp, the header in the header list
 *   after include/math/rbtmathfunctions.h, and the source in
 *   rabbittus_no_contract(SOURCES ...), its comment gaining "the sun's
 *   position (rbtmathsolar.h)"; rbtmatherror.h's list of includers gains
 *   it; rbtmathfunctions.h's "Out of scope" keeps sin and cos (they stay
 *   private: Q3).
 * - Its tests' three targets, each with rabbittus_no_contract(TARGETS
 *   ...); rbtmathsolar_bits_tests linked with Threads::Threads and given
 *   the threads label (in the list the workspace's label file keeps for
 *   Rabbittus' tests), ./check.sh --thread-census after; and
 *   rbtnoalloc_tests' scenario. tests/rbtmathsolar_bench.c, run by hand in
 *   Release: ns per instant, beside the neighbours' benches.
 *
 * ---------------------------------------------------------------------------
 * ABI (read against abi.txt at ece30c6)
 * ---------------------------------------------------------------------------
 *
 * No break: abi.txt has no rbtmath_solar_ name and no 4009. Added: the
 * function rbtmath_solar_compute_positions, the types
 * RBTMATH_SOLAR_POSITION_DESC, RBTMATH_SOLAR_INSTANT, RBTMATH_SOLAR_POSITION
 * and RBTMATH_SOLAR_REFRACTION, the enumerator
 * RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC, and three constants. Then tests/misuse/make_misuse_tests.py rerun.
 * ./check.sh --update-abi at the build. RABBITTUS_VERSION stays 0.3.0 while
 * it is untagged (an addition in the open minor). At 1.0 the two frozen
 * structs, the desc's layout and the enum's values freeze, and the
 * Definition's results: from then a better algorithm is a new call.
 *
 * ---------------------------------------------------------------------------
 * Tests [ADDED], each seen failing first at the build, on the Fedora
 * desktop, against the broken version named
 * ---------------------------------------------------------------------------
 *
 * The data, beside the tests, each made by a tool kept beside it, with its
 * command in tests/data/rbtmathsolar/README.md:
 * - noaa.inc: the 7,200 rows of NOAA's day spreadsheet above
 *   (tools: noaa_run.py, LibreOffice headless through UNO; the spreadsheet
 *   fetched by its URL and checked by its recorded SHA-256, not kept).
 *   NOAA's work, a US Government work. to_inc.py turns each tool's rows
 *   into a .inc, the doubles in hex.
 * - horizons.inc: the 1,742 Horizons rows above (horizons.py, every query
 *   URL listed in queries.txt). Cited as JPL's Solar System Dynamics group
 *   asks (https://ssd.jpl.nasa.gov/about/, "Acknowledgements", read
 *   2026-12-22): "For referencing the data downloaded from the SSD
 *   website, please use the following citation: 'NASA/JPL Solar System
 *   Dynamics. Data retrieved on (Downloaded Year, Month, Date). (Title of
 *   the Page). https://ssd.jpl.nasa.gov'", filled in: "NASA/JPL Solar
 *   System Dynamics. Data retrieved on 2026 December 22. Horizons System.
 *   https://ssd.jpl.nasa.gov". No other term of reuse is published there
 *   (Q4). The stored file is the reference: a rerun may differ (Horizons'
 *   future TDB - UT, a new DE). Each century's and each pole's bound is in
 *   it, written by to_inc.py as the measured worst times 1.05, rounded up
 *   to 1e-4.
 * - golden.inc: 1,000 instants and places, stored as hex (a fixed 64-bit
 *   integer generator across the years, both refractions, the poles, 180
 *   and -180,
 *   delta T +-1e6, 29 February, midnight and 86399.999 s), each output's
 *   bits in hex, made by tests/rbtmathsolar_reference.c, run by hand: a
 *   reading of the Definition written apart from src/math/rbtmathsolar.cpp,
 *   calling only the public rbtmath_compute_tan and rbtmath_compute_atan2
 *   (count 1), C's fmod and sqrt, so the library is held to the Definition,
 *   not to itself (two such readings, lens 2's and the author's, agree in
 *   every bit over 100,090 inputs). Built by hand with -ffp-contract=off
 *   (the README's command).
 *
 * rbtmathsolar_tests.c (C, through the public header):
 *  1. test_noaa: every noaa.inc row (refraction STANDARD, delta T 0): the
 *     elevations within 1e-10 degrees, the azimuth within 2e-9 where
 *     |latitude| < 89.99 and |elevation| < 89. Fails first with lam's
 *     nutation term dropped
 *     (measured 1.8e-3 degrees off) and with refraction added twice
 *     (0.57 degrees).
 *  2. test_horizons: every horizons.inc row, refraction NONE (Horizons is
 *     airless), with its delta T, within
 *     0.018 degrees from 1800 to 2100 (the angle between the directions;
 *     elevation only at the poles), and within its century's or pole's
 *     bound in the file outside. Fails first with delta T dropped from D
 *     (the 1st century 0.0983 against its bound 0.0898), and with the
 *     azimuth's quadrant swapped
 *     (atan2(north, east): measured 172 degrees off). The nutation term
 *     dropped is not caught here (0.0175 to 0.0175): test 1 catches it.
 *  3. test_edges: both poles (the azimuth against the reference program's
 *     H + 180 north, -H south, within 1e-12 radians), 180 against -180
 *     (directions within 1e-13 radians), 29 February 2000 and 2024, year 1
 *     and 9999's first and last days, seconds -0, 0 and
 *     0x1.517ffffffffffp+16, latitude +-90 and delta T +-1e6 exactly,
 *     below the horizon with each refraction, direction's length 1 within
 *     3 ulps everywhere; an hour angle of exactly 0 where the sun
 *     culminates north (the longitude found by the reference program):
 *     fails first with east = -(cd sH) (az -0).
 *     rbtmathsolar_internal_tests.cpp (C++: it tests the internal header's
 *     step 7, which no instant reaches exactly): east +0 and north -0 give
 *     az +0, failing first with the zenith's rule removed (+pi); east
 *     -0x1p-1074 and north 1 give +0, failing first without
 *     "az >= TWO_PI: az = +0" (2 pi).
 *  4. test_refusals: each refusal in the @return's order, every later
 *     fault also present (its message, not the later one's), its result,
 *     its message naming the field (and index), and the output untouched
 *     (filled with a pattern before, compared after): NULL desc, wrong
 *     type, next set, each field NaN, +-infinity and one ulp past its
 *     bound, refraction 0 and 3, NULL arrays, overlap, year 0 and 10000,
 *     month 0 and 13, day 0, 31 April, 29 February 1900 and 2023, seconds
 *     -0x1p-1074, 86400, NaN; and an error refused at index 7 with 0 to 6
 *     valid, nothing written; count 0 with NULL arrays OK, count 0 with a
 *     bad desc refused, error NULL on a refusal, a success emptying an
 *     earlier failure's message. Fails first with the instants checked
 *     while writing (index 0 to 6 written).
 *  5. rbtnoalloc_tests gains rbtmath_solar_compute_positions over 1,000
 *     instants: zero allocations; fails first with a per-call malloc'd
 *     scratch array.
 *  6. rbt_misuse_tests regenerated: the zeroed call refused (NULL desc);
 *     run ten times in Debug.
 * rbtmathsolar_bits_tests.c: golden.inc compared bit for bit
 * (test_same_bits, rbtmathmedium_tests' form), and 100,000 instants, each
 * field from a fixed 64-bit integer generator (doubles by one exact
 * scaling, never by arithmetic the test's build could change), the
 * outputs' five doubles' bits little-endian in index order hashed by
 * FNV-1a 64 (as rbtmathfunctions_bits_tests.c), pinned in hex from the
 * reference program over the same inputs, not the library; alone, with
 * subnormals flushed, and split by ranges over 1 and 4 threads of Rabbittus
 * Jobs' pool (the threads label; fails first with a static scratch buffer
 * shared between calls), the same bits; fmod against an exact integer
 * reference over the range reached (fails first with a - 360 trunc(a /
 * 360)). Fails first
 * with the sines and cosines from libm's sin and cos (measured: 96,153 of
 * 100,003 outputs differ in bits; within 1e-10 of NOAA's, so only this test
 * catches it).
 *
 * Measured now, outside the build (the record, lens 2): the Definition in
 * a scratch program over 100,003 inputs gives the same bits by gcc 15 and
 * clang 21 at -O0 and -O3, contraction off, for each refraction, and so
 * does Q1 (b); lens 2's own reading, over 100,090 more (delta T +-1e6, the
 * poles, subnormals), the same bits as the author's, by both compilers, and
 * with FTZ and DAZ set. With contraction allowed on an FMA target
 * (x86-64-v3) 85,867 of 100,090 differ: rabbittus_no_contract is
 * load-bearing, and arm64 (FMA always) is its real check. arm64 and MSVC:
 * Not verified yet.
 *
 * ---------------------------------------------------------------------------
 * Compared
 * ---------------------------------------------------------------------------
 *
 * - NOAA's spreadsheet (its formulas read from NOAA_Solar_Calculations_day.ods,
 *   SHA-256 d013d001...cd3b5) and its calculation-details page; Meeus,
 *   chapters 12, 13, 25 and 28.
 * - NREL's SPA (Reda and Andreas, 2004, NREL/TP-560-34302): 0.0003 degrees
 *   from -2000 to 6000, by the VSOP87 series (a few thousand terms); its C
 *   source is under NREL's terms and was neither fetched nor run. Not
 *   chosen: card A89 decided NOAA's; SPA's paper's tables give values a
 *   later card could test against.
 * - JPL Horizons, above. Hazel: .refs/ missing on this machine, not read
 *   (it has a sky but no solar position, by R6's note).
 */
