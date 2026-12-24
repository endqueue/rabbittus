// The hour angle, degrees, at longitude 25, delta T 0: year, month, day, seconds, H.
#ifdef SOLAR_POLES
{2024, 6, 21, 0x0p+0, 0x1.9917479f24p+7},
{2024, 12, 21, 0x1.518p+15, 0x1.96c26ab9p+4},
{2025, 3, 20, 0x1.046a8p+15, 0x1.560894c7c2p+8},
{1900, 9, 23, 0x1.38808p+16, -0x1.677bd5bf9p+7},
{1, 1, 1, 0x0p+0, -0x1.3a1866a8p+7},
{1, 7, 4, 0x1.81c8p+13, -0x1.9dab6f08p+6},
{9999, 12, 31, 0x1.517fp+16, 0x1.9acb91d8p+7},
{9999, 6, 21, 0x1.de65p+15, 0x1.8e46eeep+6},
#endif
// A longitude where it is exactly +0 (after 2000: the sum is above 0, and so is its fmod), delta T 0:
// year, month, day, seconds, longitude.
#ifdef SOLAR_NOON
{2024, 6, 21, 0x1.518p+15, 0x1.ed4a82bp-2},
#endif
