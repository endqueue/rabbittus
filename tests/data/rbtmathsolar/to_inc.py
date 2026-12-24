# Turns the tools' rows into the .inc files the tests include, every double in
# hex (README.md has the commands).
#
#   to_inc.py noaa <noaa_run.py's rows>
#   to_inc.py horizons <horizons.py's rows> <the reference's angles for them>
#
# The rows are read as numbers and nothing else: a field that isn't one, or is
# out of its range, ends the run.
import math, sys


def number(text, low, high):
    v = float(text)
    if not (math.isfinite(v) and low <= v <= high):
        sys.exit("out of range: %r" % text)
    return v


def integer(text, low, high):
    v = int(text)
    if not low <= v <= high:
        sys.exit("out of range: %r" % text)
    return v


def noaa(rows_path):
    print("// NOAA's day spreadsheet, delta T 0 (README.md): year, month, day, seconds; the declination (T), the")
    print("// elevation (AE), its refraction (AF) and the two added (AG), degrees.")
    for line in open(rows_path):
        f = line.split()
        if len(f) != 13:
            sys.exit("not a row: %r" % line)
        date = (integer(f[2], 1901, 2099), integer(f[3], 1, 12), integer(f[4], 1, 31))
        seconds = number(f[5], 0, 86400.001)
        values = [number(f[6], -24, 24), number(f[9], -90, 90), number(f[10], -2, 2), number(f[11], -91, 91)]
        print("{%d, %d, %d, %s, %s}," % (*date, seconds.hex(), ", ".join(v.hex() for v in values)))


# The measured worst times 1.05, rounded up to 1e-4.
def bound(worst):
    return math.ceil(worst * 1.05 * 1e4) / 1e4


def horizons(rows_path, angles_path):
    rows = [line.split() for line in open(rows_path)]
    angles = [number(line, 0, 180) for line in open(angles_path)]
    if len(rows) != len(angles):
        sys.exit("%d rows, %d angles" % (len(rows), len(angles)))
    centuries = [0.0] * 100
    poles = {-90.0: 0.0, 90.0: 0.0}
    print("// NASA/JPL Solar System Dynamics, Horizons System (README.md). Latitude, longitude; year, month, day,")
    print("// seconds; azimuth, elevation, degrees; TDB - UT, seconds.")
    print("#ifdef SOLAR_HORIZONS_ROWS")
    for f, angle in zip(rows, angles):
        if len(f) != 11 or f[0] not in ("A", "B", "C"):
            sys.exit("not a row: %r" % f)
        latitude, longitude = number(f[2], -90, 90), number(f[3], -180, 180)
        year = integer(f[4], 1, 9999)
        rest = (integer(f[5], 1, 12), integer(f[6], 1, 31), integer(f[7], 0, 86399))
        values = [number(f[8], 0, 360), number(f[9], -90, 90), number(f[10], -1e6, 1e6)]
        print("{%s, %s, %d, %d, %d, %d, %s}," % (latitude.hex(), longitude.hex(), year, *rest, ", ".join(v.hex() for v in values)))
        if not 1800 <= year <= 2100:
            centuries[year // 100] = max(centuries[year // 100], angle)
        elif abs(latitude) == 90:
            poles[latitude] = max(poles[latitude], angle)
    print("#endif")
    print("// Each century's bound, degrees, the years 1 to 99 first, over its rows outside 1800 to 2100 (none in 1800 to")
    print("// 2099: 0): the reference program's worst times 1.05, rounded up to 1e-4.")
    print("#ifdef SOLAR_HORIZONS_CENTURIES")
    for worst in centuries:
        print("%.4f," % bound(worst))
    print("#endif")
    print("// The poles' elevation, 1800 to 2100, the same way: south, north.")
    print("#ifdef SOLAR_HORIZONS_POLES")
    print("%.4f, %.4f" % (bound(poles[-90.0]), bound(poles[90.0])))
    print("#endif")


if len(sys.argv) == 3 and sys.argv[1] == "noaa":
    noaa(sys.argv[2])
elif len(sys.argv) == 4 and sys.argv[1] == "horizons":
    horizons(sys.argv[2], sys.argv[3])
else:
    sys.exit("usage: to_inc.py noaa <rows> | horizons <rows> <angles>")
