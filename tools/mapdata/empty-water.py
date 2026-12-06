#!/usr/bin/env python3
"""Ersatz für water-polygons-split-3857.zip (Meeresflächen von osmdata.openstreetmap.de),
falls der Server nicht erreichbar ist. Enthält nur ein winziges Quadrat mitten im
Südatlantik (EPSG:3857), damit Planetiler eine gültige Shapefile-Quelle hat.

  empty-water.py <ziel.zip>
"""
import datetime
import struct
import sys
import zipfile

PRJ = ('PROJCS["WGS 84 / Pseudo-Mercator",GEOGCS["WGS 84",DATUM["WGS_1984",'
       'SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],'
       'UNIT["degree",0.0174532925199433]],PROJECTION["Mercator_1SP"],'
       'PARAMETER["central_meridian",0],PARAMETER["scale_factor",1],'
       'PARAMETER["false_easting",0],PARAMETER["false_northing",0],UNIT["metre",1],'
       'AXIS["X",EAST],AXIS["Y",NORTH],AUTHORITY["EPSG","3857"]]')


def shp_header(file_words, box):
    h = struct.pack(">i", 9994) + b"\0" * 20 + struct.pack(">i", file_words)
    h += struct.pack("<ii", 1000, 5) + struct.pack("<4d", *box) + b"\0" * 32
    return h


def main():
    out = sys.argv[1]
    x0, y0, x1, y1 = -2000000.0, -5000000.0, -1999000.0, -4999000.0
    box = (x0, y0, x1, y1)
    ring = [(x0, y0), (x0, y1), (x1, y1), (x1, y0), (x0, y0)]   # im Uhrzeigersinn
    content = struct.pack("<i4d", 5, *box) + struct.pack("<ii", 1, len(ring)) + struct.pack("<i", 0)
    content += b"".join(struct.pack("<2d", *p) for p in ring)
    words = len(content) // 2
    shp = shp_header(50 + 4 + words, box) + struct.pack(">ii", 1, words) + content
    shx = shp_header(50 + 4, box) + struct.pack(">ii", 50, words)

    today = datetime.date.today()
    field = b"FID".ljust(11, b"\0") + b"N" + b"\0" * 4 + bytes([10, 0]) + b"\0" * 14
    dbf = struct.pack("<BBBBIHH", 3, today.year - 1900, today.month, today.day, 1, 32 + 32 + 1, 11)
    dbf += b"\0" * 20 + field + b"\r" + b" " + b"0".rjust(10) + b"\x1a"

    base = "water-polygons-split-3857/water_polygons"
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(base + ".shp", shp)
        z.writestr(base + ".shx", shx)
        z.writestr(base + ".dbf", dbf)
        z.writestr(base + ".prj", PRJ)
        z.writestr(base + ".cpg", "UTF-8")


if __name__ == "__main__":
    main()
