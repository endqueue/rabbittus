// The sun's position's fixed inputs (include/math/rbtmathsolar.h, card A89):
// the generator rbtmathsolar_bits_tests.c and rbtmathsolar_reference.c share,
// so that the two run the same places and instants. Integers only: every
// double is an integer below 2^53 times a power of two (one exact scaling) or
// a bit pattern, so no build's arithmetic can change an input.
//
// The inputs never change: the hash and the golden rows are recorded over
// them.

#ifndef RBTMATHSOLAR_INPUTS_H
#define RBTMATHSOLAR_INPUTS_H

#include <stdint.h>
#include <string.h>

// A place, and what applies to its instants.
typedef struct solar_place
{
    double latitude_degrees;
    double longitude_degrees;
    double delta_t_seconds;
    uint32_t refraction; // 1 (NONE) or 2 (STANDARD)
} solar_place;

typedef struct solar_instant
{
    int32_t year;
    uint16_t month;
    uint16_t day;
    double utc_seconds;
} solar_instant;

static inline double solar_from_bits(uint64_t u)
{
    double v;
    memcpy(&v, &u, 8);
    return v;
}

static inline uint64_t solar_to_bits(double v)
{
    uint64_t u;
    memcpy(&u, &v, 8);
    return u;
}

// splitmix64.
static inline uint64_t solar_next(uint64_t *state)
{
    uint64_t z = (*state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// A multiple of 2^-32 in [-limit, limit], limit below 2^21.
static inline double solar_next_symmetric(uint64_t *state, int64_t limit)
{
    const int64_t steps = limit * ((int64_t)1 << 32);
    return (double)((int64_t)(solar_next(state) % (uint64_t)(2 * steps + 1)) - steps) * 0x1p-32;
}

static inline int solar_is_leap(int32_t year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static inline uint16_t solar_days_in_month(int32_t year, uint16_t month)
{
    static const uint16_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return (uint16_t)(month == 2 && solar_is_leap(year) ? 29 : days[month - 1]);
}

// One place in 16 is a pole or on a named meridian, or has the largest delta
// T, for each: the rest are drawn over the whole range.
static inline solar_place solar_next_place(uint64_t *state)
{
    solar_place p;
    switch (solar_next(state) % 16)
    {
    case 0: p.latitude_degrees = 90.0; break;
    case 1: p.latitude_degrees = -90.0; break;
    case 2: p.latitude_degrees = 0.0; break;
    case 3: p.latitude_degrees = solar_from_bits(solar_next(state) & 0x800FFFFFFFFFFFFFull); break; // subnormal
    default: p.latitude_degrees = solar_next_symmetric(state, 90); break;
    }
    switch (solar_next(state) % 16)
    {
    case 0: p.longitude_degrees = 180.0; break;
    case 1: p.longitude_degrees = -180.0; break;
    case 2: p.longitude_degrees = 0.0; break;
    case 3: p.longitude_degrees = solar_from_bits(solar_next(state) & 0x800FFFFFFFFFFFFFull); break;
    default: p.longitude_degrees = solar_next_symmetric(state, 180); break;
    }
    switch (solar_next(state) % 16)
    {
    case 0: p.delta_t_seconds = 1000000.0; break;
    case 1: p.delta_t_seconds = -1000000.0; break;
    case 2: p.delta_t_seconds = 0.0; break;
    case 3: p.delta_t_seconds = solar_from_bits(solar_next(state) & 0x800FFFFFFFFFFFFFull); break;
    case 4:
    case 5: p.delta_t_seconds = solar_next_symmetric(state, 1000000); break;
    default: p.delta_t_seconds = solar_next_symmetric(state, 20000); break;
    }
    p.refraction = 1u + (uint32_t)(solar_next(state) % 2);
    return p;
}

static inline solar_instant solar_next_instant(uint64_t *state)
{
    solar_instant i;
    switch (solar_next(state) % 32)
    {
    case 0: i.year = 1; break;
    case 1: i.year = 9999; break;
    case 2: i.year = 2000; break;
    case 3: i.year = 1800 + (int32_t)(solar_next(state) % 301); break;
    default: i.year = 1 + (int32_t)(solar_next(state) % 9999); break;
    }
    i.month = (uint16_t)(1 + solar_next(state) % 12);
    i.day   = (uint16_t)(1 + solar_next(state) % solar_days_in_month(i.year, i.month));
    if (solar_is_leap(i.year) && solar_next(state) % 8 == 0)
    {
        i.month = 2;
        i.day   = 29;
    }
    switch (solar_next(state) % 32)
    {
    case 0: i.utc_seconds = 0.0; break;
    case 1: i.utc_seconds = -0.0; break;
    case 2: i.utc_seconds = 86399.999; break;
    case 3: i.utc_seconds = 0x1.517ffffffffffp+16; break; // the last below 86400
    case 4: i.utc_seconds = solar_from_bits(solar_next(state) & 0x000FFFFFFFFFFFFFull); break;
    default: i.utc_seconds = (double)(solar_next(state) % ((uint64_t)86400 << 36)) * 0x1p-36; break;
    }
    return i;
}

// The hashed run: SOLAR_RUN_PLACES places, each with SOLAR_RUN_INSTANTS
// instants after it, in one stream. The golden rows: one instant a place.
#define SOLAR_RUN_SEED 0x5017A5017A5017A5ull
#define SOLAR_GOLDEN_SEED 0x601DE9601DE9601Dull
enum
{
    SOLAR_RUN_PLACES   = 10000,
    SOLAR_RUN_INSTANTS = 10,
    SOLAR_RUN_COUNT    = SOLAR_RUN_PLACES * SOLAR_RUN_INSTANTS,
    SOLAR_GOLDEN_COUNT = 1000
};

// FNV-1a, 64 bits, over five doubles' bits a position, little-endian:
// azimuth, elevation, x, y, z.
#define SOLAR_FNV_START 0xCBF29CE484222325ull
static inline uint64_t solar_hash_double(uint64_t hash, double v)
{
    const uint64_t u = solar_to_bits(v);
    for (int i = 0; i < 8; i++)
    {
        hash ^= (u >> (8 * i)) & 0xFFu;
        hash *= 0x100000001B3ull;
    }
    return hash;
}

#endif // RBTMATHSOLAR_INPUTS_H
