#!/usr/bin/env python3
"""Fetch REAL Bengaluru points of interest from OpenStreetMap (Overpass API) into
data/sample/bengaluru_osm.csv. Run this on a machine with internet access:

    python3 data/fetch_osm_bengaluru.py

The backend automatically prefers bengaluru_osm.csv over the synthetic sample
(bengaluru_synthetic.csv) when it exists. Uses only the standard library.
(c) OpenStreetMap contributors, ODbL.
"""
import csv, json, sys, time, urllib.parse, urllib.request
from pathlib import Path

BBOX = (12.80, 77.45, 13.16, 77.80)          # south, west, north, east
ENDPOINTS = ["https://overpass-api.de/api/interpreter", "https://overpass.kumi.systems/api/interpreter"]
# category -> list of OSM tag filters
CATS = {
    "hospital":    ['amenity"="hospital'],
    "restaurant":  ['amenity"="restaurant'],
    "atm":         ['amenity"="atm'],
    "pharmacy":    ['amenity"="pharmacy'],
    "petrol":      ['amenity"="fuel'],
    "education":   ['amenity"="school', 'amenity"="college', 'amenity"="university'],
    "emergency":   ['amenity"="police', 'amenity"="fire_station'],
}

def query(cat, filters):
    s, w, n, e = BBOX
    parts = "".join(f'nwr["{f}"]({s},{w},{n},{e});' for f in filters)
    return f"[out:json][timeout:120];({parts});out center tags;"

def fetch(q):
    last = None
    for url in ENDPOINTS:
        try:
            req = urllib.request.Request(url, data=urllib.parse.urlencode({"data": q}).encode(),
                                         headers={"User-Agent": "GeoSearch-RVCE-DSA-project/1.0"})
            with urllib.request.urlopen(req, timeout=180) as r:
                return json.load(r)
        except Exception as ex:                       # try the next mirror
            last = ex
    raise SystemExit(f"Overpass request failed: {last}")

def main():
    out = Path(__file__).resolve().parent / "sample" / "bengaluru_osm.csv"
    rows, seen = [], set()
    for cat, filters in CATS.items():
        print("fetching", cat, "...", flush=True)
        for el in fetch(query(cat, filters)).get("elements", []):
            lat = el.get("lat") or (el.get("center") or {}).get("lat")
            lon = el.get("lon") or (el.get("center") or {}).get("lon")
            key = (el["type"], el["id"])
            if lat is None or lon is None or key in seen:
                continue
            seen.add(key)
            t = el.get("tags", {})
            name = t.get("name") or f"{cat} (unnamed)"
            emergency = 1 if t.get("emergency") == "yes" or cat == "emergency" else 0
            rows.append([f"{el['type'][0]}{el['id']}", name, cat, lat, lon, "", 1,
                         emergency, "osm"])
        time.sleep(2)                                  # be polite to the public API
    with out.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["osm_id", "name", "category", "lat", "lon", "rating", "open", "emergency", "source"])
        w.writerows(rows)
    print(f"wrote {len(rows)} real OSM points to {out}")

if __name__ == "__main__":
    main()
