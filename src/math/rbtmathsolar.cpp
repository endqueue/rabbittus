#include "math/rbtmathsolar.h"
#include "../rbtstructbase.hpp"
#include "rbtmathsolar_internal.hpp"
#include <cmath>
#include <cstdarg>
#include <stdio.h>

// RbtMath's position of the sun (rbtmathsolar.h), by the header's
// Definition: each call checks its arguments whole, every instant included,
// before it writes anything, then walks the instants once. The desc's own
// parts (the latitude's sine and cosine) are worked out once a call. Nothing
// allocates and nothing is kept, so a batch split anywhere gives the same
// bits.
//
// Built without floating-point contraction (CMakeLists.txt,
// rabbittus_no_contract); rbtmathfunctions_internal.hpp asserts
// FLT_EVAL_METHOD 0 and refuses fast math.

using namespace rbtsolar;

namespace
{

// ---- Errors -----------------------------------------------------------------

RBT_RESULT fail(RBTMATH_ERROR *error, RBT_RESULT result, const char *format, ...)
{
    if (error)
    {
        va_list args;
        va_start(args, format);
        vsnprintf(error->message, sizeof(error->message), format, args);
        va_end(args);
    }
    return result;
}

// ---- Checks -----------------------------------------------------------------

// A desc, field by field in the struct's order, each its own check and
// message.
RBT_RESULT check_desc(const RBTMATH_SOLAR_POSITION_DESC *desc, RBTMATH_ERROR *error)
{
    if (!desc)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc is NULL");
    const RBT_RESULT based = rbt_struct_check(&desc->base, RBT_STRUCT_TYPE_MATH_SOLAR_POSITION_DESC);
    if (based != RBT_RESULT_OK)
        return fail(error, based, "desc %s", rbt_struct_check_message(based));
    if (!std::isfinite(desc->latitude_degrees))
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's latitude_degrees is not finite");
    if (std::fabs(desc->latitude_degrees) > 90.0)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's latitude_degrees, %.17g, is not -90 to 90", desc->latitude_degrees);
    if (!std::isfinite(desc->longitude_degrees))
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's longitude_degrees is not finite");
    if (std::fabs(desc->longitude_degrees) > 180.0)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's longitude_degrees, %.17g, is not -180 to 180", desc->longitude_degrees);
    if (!std::isfinite(desc->delta_t_seconds))
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "desc's delta_t_seconds is not finite");
    if (std::fabs(desc->delta_t_seconds) > RBTMATH_SOLAR_MAX_DELTA_T_SECONDS)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT,
                    "desc's delta_t_seconds, %.17g, is past RBTMATH_SOLAR_MAX_DELTA_T_SECONDS (%g) either way", desc->delta_t_seconds,
                    RBTMATH_SOLAR_MAX_DELTA_T_SECONDS);
    if (desc->refraction < RBTMATH_SOLAR_REFRACTION_NONE || desc->refraction > RBTMATH_SOLAR_REFRACTION_STANDARD)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT,
                    "desc's refraction, %u, is not RBTMATH_SOLAR_REFRACTION_NONE or RBTMATH_SOLAR_REFRACTION_STANDARD",
                    (unsigned)desc->refraction);
    return RBT_RESULT_OK;
}

// An instant, field by field; `index` names it in the message.
RBT_RESULT check_instant(const RBTMATH_SOLAR_INSTANT &instant, uint32_t index, RBTMATH_ERROR *error)
{
    if (instant.year < RBTMATH_SOLAR_MIN_YEAR || instant.year > RBTMATH_SOLAR_MAX_YEAR)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "instants[%u]'s year, %d, is not %d to %d", index, (int)instant.year,
                    RBTMATH_SOLAR_MIN_YEAR, RBTMATH_SOLAR_MAX_YEAR);
    if (instant.month < 1 || instant.month > 12)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "instants[%u]'s month, %u, is not 1 to 12", index, (unsigned)instant.month);
    const uint32_t last_day = days_in_month(instant.year, instant.month);
    if (instant.day < 1 || instant.day > last_day)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "instants[%u]'s day, %u, is not 1 to %u, month %u's in the year %d", index,
                    (unsigned)instant.day, last_day, (unsigned)instant.month, (int)instant.year);
    if (!std::isfinite(instant.utc_seconds))
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "instants[%u]'s utc_seconds is not finite", index);
    if (instant.utc_seconds < 0.0)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT, "instants[%u]'s utc_seconds, %.17g, is below 0", index, instant.utc_seconds);
    if (instant.utc_seconds >= 86400.0)
        return fail(error, RBT_RESULT_INVALID_ARGUMENT,
                    "instants[%u]'s utc_seconds, %.17g, is not below 86400 (a leap second is 86399 plus its fraction)", index,
                    instant.utc_seconds);
    return RBT_RESULT_OK;
}

// ---- The position -----------------------------------------------------------

// Steps 5 and 6's hour angle, in degrees, not reduced: Greenwich apparent
// sidereal time at UT, the longitude added, less the sun's right ascension.
double hour_angle(double n, double seconds, double longitude, const sun &s)
{
    const double Du = (n - 0.5) + (seconds / 86400.0);
    const double Tu = Du / 36525.0;
    const double G  = ((280.46061837 + 360.98564736629 * Du) + 0.000387933 * Tu * Tu) - (((Tu * Tu) * Tu) / 38710000.0);
    return ((G + (-0.00478 * s.sW) * s.ce) + longitude) - rbtfn::atan2(s.yv, s.cl) * R2D;
}

} // namespace

// ---- The call ---------------------------------------------------------------

extern "C"
{

    RBT_RESULT rbtmath_solar_compute_positions(const RBTMATH_SOLAR_POSITION_DESC *desc, const RBTMATH_SOLAR_INSTANT *instants,
                                               uint32_t count, RBTMATH_SOLAR_POSITION *out_positions, RBTMATH_ERROR *error)
    {
        const RBT_RESULT checked = check_desc(desc, error);
        if (checked != RBT_RESULT_OK)
            return checked;
        if (count > 0)
        {
            if (!instants)
                return fail(error, RBT_RESULT_INVALID_ARGUMENT, "instants is NULL and count is %u", count);
            if (!out_positions)
                return fail(error, RBT_RESULT_INVALID_ARGUMENT, "out_positions is NULL and count is %u", count);
            // Byte ranges as 64-bit integers: 40 bytes by 2^32 fits.
            const uint64_t in  = (uint64_t)(uintptr_t)instants;
            const uint64_t out = (uint64_t)(uintptr_t)out_positions;
            if (in < out + (uint64_t)count * sizeof(*out_positions) && out < in + (uint64_t)count * sizeof(*instants))
                return fail(error, RBT_RESULT_INVALID_ARGUMENT, "out_positions overlaps instants");
        }
        for (uint32_t i = 0; i < count; i++)
        {
            const RBT_RESULT sound = check_instant(instants[i], i, error);
            if (sound != RBT_RESULT_OK)
                return sound;
        }

        const sine_cosine phi = sincos_degrees(desc->latitude_degrees);
        for (uint32_t i = 0; i < count; i++)
        {
            const RBTMATH_SOLAR_INSTANT &instant = instants[i];
            // Steps 1 to 4.
            const double n = (double)days(instant.year, instant.month, instant.day);
            const sun s    = sun_at(centuries(n, instant.utc_seconds, desc->delta_t_seconds));
            // Steps 5 to 8.
            const sine_cosine H = sincos_degrees(hour_angle(n, instant.utc_seconds, desc->longitude_degrees, s));
            horizontal at       = horizontal_of(s, H, phi);
            if (desc->refraction == RBTMATH_SOLAR_REFRACTION_STANDARD)
                at.el = refract(at.el);
            // Step 9.
            const sine_cosine a = sincos(at.az <= PI ? at.az : at.az - TWO_PI);
            const sine_cosine x = sincos(at.el);

            RBTMATH_SOLAR_POSITION &position = out_positions[i];
            position.azimuth_radians         = at.az;
            position.elevation_radians       = at.el;
            position.direction[0]            = a.sin * x.cos;
            position.direction[1]            = a.cos * x.cos;
            position.direction[2]            = x.sin;
        }
        if (error)
            error->message[0] = '\0';
        return RBT_RESULT_OK;
    }

} // extern "C"
