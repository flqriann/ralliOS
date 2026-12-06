#!/usr/bin/env python3
"""Suchindex für die Zielsuche (places.db) aus einem OSM-Extrakt.

  build-places.py <region.osm.pbf> <places.db> <tmpdir>

Einträge (kind / rank):
  1 Ort       (Stadt 9, Kleinstadt 8, Stadtteil 5, Dorf 6, Weiler 4)
  2 Straße    (3)  aus den Adressen zusammengefasst, Mittelpunkt
  3 Adresse   (2)  Straße + Hausnummer
  4 Ziel      (3)  Tankstelle, Ladestation, Parkplatz, Krankenhaus, Bahnhof, ...

Die App (PlaceSearch.cpp) sucht in der FTS4-Tabelle "search" (docid = places.id).
Die Einträge werden nach Rang sortiert eingefügt, damit die ersten Treffer
einer Suche die wichtigsten sind. normalize() muss zu PlaceSearch::normalize passen.
"""
import os
import re
import sqlite3
import sys
import unicodedata
from collections import defaultdict

import osmium

PLACE_RANK = {"city": 9, "town": 8, "village": 6, "suburb": 5, "hamlet": 4, "quarter": 4}
POI_TAGS = {
    "amenity": {"fuel", "charging_station", "parking", "hospital", "pharmacy", "police",
                "townhall", "university", "car_wash", "car_rental"},
    "shop": {"supermarket", "mall", "car", "car_repair", "doityourself"},
    "railway": {"station"},
    "aeroway": {"aerodrome"},
    "tourism": {"hotel", "attraction", "museum", "camp_site", "viewpoint"},
    "leisure": {"stadium"},
}
POI_LABEL = {
    "fuel": "Tankstelle", "charging_station": "Ladestation", "parking": "Parkplatz",
    "hospital": "Krankenhaus", "pharmacy": "Apotheke", "police": "Polizei",
    "townhall": "Gemeindeamt", "university": "Universität", "car_wash": "Autowäsche",
    "car_rental": "Autovermietung", "supermarket": "Supermarkt", "mall": "Einkaufszentrum",
    "car": "Autohaus", "car_repair": "Werkstatt", "doityourself": "Baumarkt",
    "station": "Bahnhof", "aerodrome": "Flughafen", "hotel": "Hotel",
    "attraction": "Sehenswürdigkeit", "museum": "Museum", "camp_site": "Campingplatz",
    "viewpoint": "Aussichtspunkt", "stadium": "Stadion",
}

_nonword = re.compile(r"[^\w]+", re.UNICODE)
_str = re.compile(r"str\.(?=\s|$)")


def normalize(text):
    s = text.lower().replace("ß", "ss")
    s = "".join(ch for ch in unicodedata.normalize("NFKD", s) if unicodedata.category(ch) != "Mn")
    s = _str.sub("strasse", s)
    s = _nonword.sub(" ", s).replace("_", " ")
    return " ".join(s.split())


def centroid(nodes):
    lat = lon = 0.0
    n = 0
    for nd in nodes:
        if nd.location.valid():
            lat += nd.location.lat
            lon += nd.location.lon
            n += 1
    return (lat / n, lon / n) if n else None


class Collector(osmium.SimpleHandler):
    def __init__(self):
        super().__init__()
        self.places = []                      # (name, kind_class, lat, lon)
        self.addresses = []                   # (street, number, postcode, city, lat, lon)
        self.pois = []                        # (name, label, city, postcode, lat, lon)

    def _handle(self, tags, pos):
        if pos is None:
            return
        lat, lon = pos
        name = tags.get("name:de") or tags.get("name")
        place = tags.get("place")
        if place in PLACE_RANK and name:
            self.places.append((name, place, lat, lon))
        street = tags.get("addr:street") or tags.get("addr:place")
        number = tags.get("addr:housenumber")
        if street and number:
            self.addresses.append((street, number, tags.get("addr:postcode", ""),
                                   tags.get("addr:city", ""), lat, lon))
        if name:
            for key, values in POI_TAGS.items():
                v = tags.get(key)
                if v in values:
                    self.pois.append((name, POI_LABEL.get(v, ""), tags.get("addr:city", ""),
                                      tags.get("addr:postcode", ""), lat, lon))
                    break

    def node(self, n):
        if len(n.tags) == 0:
            return
        self._handle(n.tags, (n.location.lat, n.location.lon) if n.location.valid() else None)

    def way(self, w):
        tags = w.tags
        if not (("addr:housenumber" in tags) or any(k in tags for k in POI_TAGS)):
            return
        try:
            self._handle(tags, centroid(w.nodes))
        except osmium.InvalidLocationError:
            pass


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(1)
    pbf, out, tmp = sys.argv[1:]
    os.makedirs(tmp, exist_ok=True)
    c = Collector()
    index = os.path.join(tmp, "nodes.idx")
    c.apply_file(pbf, locations=True, idx="sparse_file_array," + index)
    if os.path.exists(index):
        os.remove(index)
    print(f"Orte {len(c.places)}, Adressen {len(c.addresses)}, Ziele {len(c.pois)}", flush=True)

    # Postleitzahl je Ort (häufigste PLZ der Adressen in der Nähe; Fallback auf Ortsnamen)
    plz_geo = defaultdict(lambda: defaultdict(int))
    plz_city = defaultdict(lambda: defaultdict(int))
    streets = defaultdict(lambda: [0.0, 0.0, 0])
    for street, number, pc, city, lat, lon in c.addresses:
        if city and pc:
            plz_geo[(city, round(lat, 1), round(lon, 1))][pc] += 1
            plz_city[city][pc] += 1
        s = streets[(street, pc, city)]
        s[0] += lat
        s[1] += lon
        s[2] += 1

    def where(pc, city):
        return " ".join(x for x in (pc, city) if x)

    rows = []   # (rank, kind, name, detail, lat, lon)
    for name, cls, lat, lon in c.places:
        counts = plz_geo.get((name, round(lat, 1), round(lon, 1))) or plz_city.get(name)
        best = max(counts.items(), key=lambda kv: kv[1])[0] if counts else ""
        rows.append((PLACE_RANK[cls], 1, name, best, lat, lon))
    c.places.clear()
    plz_geo.clear()
    plz_city.clear()
    for (street, pc, city), (slat, slon, n) in streets.items():
        rows.append((3, 2, street, where(pc, city), slat / n, slon / n))
    streets.clear()
    while c.addresses:
        street, number, pc, city, lat, lon = c.addresses.pop()
        rows.append((2, 3, f"{street} {number}", where(pc, city), lat, lon))
    for name, label, city, pc, lat, lon in c.pois:
        detail = ", ".join(x for x in (label, where(pc, city)) if x)
        rows.append((3, 4, name, detail, lat, lon))
    c.pois.clear()
    rows.sort(key=lambda r: -r[0])
    print(f"Einträge gesamt {len(rows)}", flush=True)

    if os.path.exists(out):
        os.remove(out)
    db = sqlite3.connect(out)
    db.executescript("""
        PRAGMA journal_mode = OFF;
        PRAGMA synchronous = OFF;
        CREATE TABLE places (id INTEGER PRIMARY KEY, name TEXT, detail TEXT,
                             kind INTEGER, rank INTEGER, lat REAL, lon REAL);
        CREATE VIRTUAL TABLE search USING fts4(text);
    """)
    batch_p, batch_s = [], []
    for i, (rank, kind, name, detail, lat, lon) in enumerate(rows, start=1):
        batch_p.append((i, name, detail, kind, rank, round(lat, 6), round(lon, 6)))
        batch_s.append((i, normalize(name + " " + detail)))
        if len(batch_p) >= 200000:
            db.executemany("INSERT INTO places VALUES (?,?,?,?,?,?,?)", batch_p)
            db.executemany("INSERT INTO search (docid, text) VALUES (?,?)", batch_s)
            batch_p.clear()
            batch_s.clear()
    db.executemany("INSERT INTO places VALUES (?,?,?,?,?,?,?)", batch_p)
    db.executemany("INSERT INTO search (docid, text) VALUES (?,?)", batch_s)
    db.commit()
    db.execute("INSERT INTO search(search) VALUES ('optimize')")
    db.commit()
    db.execute("VACUUM")
    db.close()
    print("places.db fertig", flush=True)


if __name__ == "__main__":
    main()
