# Runs NOAA's day spreadsheet (NOAA_Solar_Calculations_day.ods, unmodified formulas) headless
# through LibreOffice's UNO API: per scenario sets B3 (latitude), B4 (longitude), B5 (time zone 0)
# and B7 (date), recalculates, and prints each of its 240 rows.
import sys, uno, time, datetime
from com.sun.star.beans import PropertyValue
ods, port = sys.argv[1], int(sys.argv[2])
ctx = None
local = uno.getComponentContext()
res = local.ServiceManager.createInstanceWithContext("com.sun.star.bridge.UnoUrlResolver", local)
for i in range(60):
    try:
        ctx = res.resolve("uno:socket,host=127.0.0.1,port=%d;urp;StarOffice.ComponentContext" % port); break
    except Exception: time.sleep(1)
desktop = ctx.ServiceManager.createInstanceWithContext("com.sun.star.frame.Desktop", ctx)
p = PropertyValue(); p.Name = "Hidden"; p.Value = True
doc = desktop.loadComponentFromURL(uno.systemPathToFileUrl(ods), "_blank", 0, (p,))
sh = doc.Sheets.getByIndex(0)
def col(c):
    n = 0
    for ch in c: n = n * 26 + ord(ch) - 64
    return n - 1
for line in sys.stdin:
    f = line.split()
    if len(f) != 5: continue
    lat, lon, y, mo, d = float(f[0]), float(f[1]), int(f[2]), int(f[3]), int(f[4])
    sh.getCellByPosition(1, 2).setValue(lat)
    sh.getCellByPosition(1, 3).setValue(lon)
    sh.getCellByPosition(1, 4).setValue(0)
    serial = (datetime.date(y, mo, d) - datetime.date(1899, 12, 30)).days
    sh.getCellByPosition(1, 6).setValue(serial)
    doc.calculateAll()
    for r in range(1, 241):
        g = lambda c: sh.getCellByPosition(col(c), r).getValue()
        print(lat, lon, y, mo, d, repr(g('E') * 86400.0), repr(g('T')), repr(g('V')), repr(g('AC')), repr(g('AE')), repr(g('AF')), repr(g('AG')), repr(g('AH')))
doc.close(True)
