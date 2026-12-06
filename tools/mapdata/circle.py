#!/usr/bin/env python3
"""Kreis um einen Punkt als GeoJSON-Polygon (für osmium extract) und seine
Bounding Box (für Planetiler).

  circle.py <lat> <lon> <radius_km> <ziel.geojson>   -> gibt "minlon,minlat,maxlon,maxlat" aus
"""
import json
import math
import sys

R_EARTH = 6371.0088


def destination(lat, lon, bearing_deg, dist_km):
    """Punkt in dist_km Entfernung in Richtung bearing (Großkreis)."""
    phi1, lam1 = math.radians(lat), math.radians(lon)
    theta, delta = math.radians(bearing_deg), dist_km / R_EARTH
    phi2 = math.asin(math.sin(phi1) * math.cos(delta) + math.cos(phi1) * math.sin(delta) * math.cos(theta))
    lam2 = lam1 + math.atan2(math.sin(theta) * math.sin(delta) * math.cos(phi1),
                             math.cos(delta) - math.sin(phi1) * math.sin(phi2))
    return math.degrees(phi2), math.degrees(lam2)


def main():
    lat, lon, radius, out = float(sys.argv[1]), float(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
    ring = []
    for i in range(128):
        la, lo = destination(lat, lon, i * 360.0 / 128, radius)
        ring.append([round(lo, 6), round(la, 6)])
    ring.reverse()   # RFC 7946: Außenring gegen den Uhrzeigersinn
    ring.append(ring[0])
    with open(out, "w") as f:
        json.dump({"type": "Feature", "properties": {},
                   "geometry": {"type": "Polygon", "coordinates": [ring]}}, f)
    lons = [p[0] for p in ring]
    lats = [p[1] for p in ring]
    print(f"{min(lons):.5f},{min(lats):.5f},{max(lons):.5f},{max(lats):.5f}")


if __name__ == "__main__":
    main()
