# Queries JPL Horizons (https://ssd.jpl.nasa.gov/api/horizons.api) for the Sun's airless apparent
# azimuth and elevation (quantity 4) and TDB-UT (quantity 30) at public places and test instants.
import sys, datetime, urllib.parse, urllib.request, time, json
PLACES = [  # name, latitude, east longitude (public places only)
 ("Greenwich", 51.4778, -0.0015), ("Null Island", 0.0, 0.0), ("Mauna Kea", 19.8207, -155.4681),
 ("Quito", -0.2299, -78.5250), ("Tromso", 69.6496, 18.9560), ("Longyearbyen", 78.2232, 15.6267),
 ("McMurdo", -77.8463, 166.6683), ("South Pole", -90.0, 0.0), ("North Pole", 90.0, 0.0),
 ("Sydney", -33.8688, 151.2093), ("Cape Town", -33.9249, 18.4241), ("Reykjavik", 64.1466, -21.9426),
 ("Tokyo", 35.6762, 139.6503), ("Anchorage", 61.2181, -149.9003), ("Ushuaia", -54.8019, -68.3030),
 ("Singapore", 1.3521, 103.8198), ("Easter Island", -27.1127, -109.3497), ("Fiji", -17.7134, 178.0650),
 ("Samoa", -13.7590, -172.1046), ("Delhi", 28.6139, 77.2090)]
import random
_r = random.Random(20261222)  # Python's Mersenne Twister: a low-bit LCG sampled only Jan, May and Sep
def rnd(n):
    return _r.randrange(n)
def instant(y):
    mo = 1 + rnd(12); dim = [31, 29 if (y % 4 == 0 and (y % 100 != 0 or y % 400 == 0)) else 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][mo - 1]
    d = 1 + rnd(dim); s = rnd(86400)
    if (y, mo) == (9999, 12) and d > 29: d = 29
    return y, mo, d, s
def jd(y, mo, d, s):
    n = (datetime.date(y, mo, d) - datetime.date(1, 1, 1)).days
    return "%.9f" % (1721425.5 + n + s / 86400.0)
jobs = []
for i, (name, lat, lon) in enumerate(PLACES):
    jobs.append(("A", name, lat, lon, [instant(1800 + rnd(301)) for _ in range(12)]))
for i, (name, lat, lon) in enumerate(PLACES[:10]):
    jobs.append(("B", name, lat, lon, [instant(min(9999, max(1, 100 * c + rnd(100)))) for c in range(100)]))
# Set C: where Smart's equation of time is furthest off (early November, mid February), every 2 hours
for name, lat, lon in (PLACES[0], PLACES[2], PLACES[3]):
    insts = [(y, mo, d, 7200 * h + 900) for y in (1800, 1850, 1900, 1950, 2000, 2050, 2100) for (mo, d) in ((11, 3), (2, 11)) for h in range(12)]
    jobs.append(("C", name, lat, lon, insts))
only = sys.argv[1] if len(sys.argv) > 1 else "AB"
log = open("horizons_queries_%s.txt" % only, "w")
out = open("horizons_rows_%s.txt" % only, "w")
chunks = []
for set_, name, lat, lon, insts in jobs:
    for k in range(0, len(insts), 20):
        chunks.append((set_, name, lat, lon, insts[k:k + 20]))
for set_, name, lat, lon, insts in chunks:
    if set_ not in only: continue
    params = {"format": "text", "COMMAND": "'10'", "OBJ_DATA": "'NO'", "MAKE_EPHEM": "'YES'", "EPHEM_TYPE": "'OBSERVER'",
              "CENTER": "'coord@399'", "COORD_TYPE": "'GEODETIC'", "SITE_COORD": "'%s,%s,0'" % (lon, lat),
              "TLIST_TYPE": "'JD'", "TIME_TYPE": "'UT'", "TLIST": " ".join("'%s'" % jd(*t) for t in insts),
              "QUANTITIES": "'4,30'", "ANG_FORMAT": "'DEG'", "APPARENT": "'AIRLESS'", "EXTRA_PREC": "'YES'",
              "CSV_FORMAT": "'YES'", "CAL_FORMAT": "'JD'"}
    url = "https://ssd.jpl.nasa.gov/api/horizons.api?" + urllib.parse.urlencode(params)
    log.write("%s %s: %s\n" % (set_, name, url))
    for attempt in range(6):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "solar-position-test/1.0"})
            txt = urllib.request.urlopen(req, timeout=120).read().decode(); break
        except Exception as ex:
            print("retry", name, ex, file=sys.stderr); time.sleep(10 * (attempt + 1))
    body = txt[txt.index("$$SOE") + 5:txt.index("$$EOE")].strip().splitlines()
    byjd = {}
    for l in body:
        f = [x.strip() for x in l.split(",")]
        byjd[f[0]] = (f[3], f[4], f[5])
    for t in insts:
        k = jd(*t)
        if k not in byjd: print("missing", name, t, file=sys.stderr); continue
        az, el, dt = byjd[k]
        out.write("%s %r %s %s %d %d %d %d %s %s %s\n" % (set_, name.replace(" ", "_"), lat, lon, t[0], t[1], t[2], t[3], az, el, dt))
    time.sleep(1)
