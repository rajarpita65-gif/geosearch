"""Dataset store + the two C-engine indexes. Python only validates, converts units and
formats JSON; all spatial computation happens in the C engine via engine_ffi."""
import csv
import io
import json
import math
import random
import threading
import time
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Optional

from . import engine_ffi as E

ROOT = Path(__file__).resolve().parents[2]
SAMPLE_DIR = ROOT / "data" / "sample"
R = E.EARTH_R_KM
MAX_CATEGORIES = 32


class ValidationError(ValueError):
    pass


@dataclass
class Poi:
    id: int
    name: str
    category: str
    lat: float
    lon: float
    rating: Optional[float]
    open: bool
    emergency: bool
    source: str   # "osm" | "synthetic" | "manual" | "import"


def valid_latlon(lat, lon) -> bool:
    return isinstance(lat, (int, float)) and isinstance(lon, (int, float)) and math.isfinite(lat) and math.isfinite(lon) \
        and -90 <= lat <= 90 and -180 <= lon <= 180


class Store:
    """Holds POIs and two indexes: geo (3-D unit sphere, chord distance) and plane (2-D projected km)."""

    def __init__(self):
        self.lock = threading.RLock()
        self.pois: dict[int, Poi] = {}
        self.cats: dict[str, int] = {}
        self.next_id = 1
        self.lat0, self.lon0 = 12.97, 77.59
        self.geo: Optional[E.Index] = None
        self.plane: Optional[E.Index] = None
        self._bf = None
        self._viz = None
        self.version = 0

    # ---------------------------------------------------------------- helpers
    def cat_code(self, name: str) -> int:
        name = name.strip().lower()
        if name not in self.cats:
            if len(self.cats) >= MAX_CATEGORIES:
                raise ValidationError(f"more than {MAX_CATEGORIES} categories")
            self.cats[name] = len(self.cats)
        return self.cats[name]

    def project(self, lat, lon):
        """Equirectangular projection to km around (lat0, lon0): linear in (lat, lon), so a lat/lon
        rectangle is exactly a rectangle in these coordinates."""
        return (R * math.cos(math.radians(self.lat0)) * math.radians(lon - self.lon0), R * math.radians(lat - self.lat0))

    def unproject(self, x, y):
        return (self.lat0 + math.degrees(y / R), self.lon0 + math.degrees(x / (R * math.cos(math.radians(self.lat0)))))

    @staticmethod
    def flags(p: Poi) -> int:
        return (E.FLAG_OPEN if p.open else 0) | (E.FLAG_EMERGENCY if p.emergency else 0)

    def _geo_point(self, p: Poi):
        xyz = E.geo_xyz(p.lat, p.lon)
        return E.make_point(p.id, list(xyz), p.rating or 0.0, self.cat_code(p.category), self.flags(p))

    def _plane_point(self, p: Poi):
        return E.make_point(p.id, self.project(p.lat, p.lon), p.rating or 0.0, self.cat_code(p.category), self.flags(p))

    def _touch(self):
        self._bf = None; self._viz = None; self.version += 1

    def rebuild_indexes(self):
        with self.lock:
            pts = list(self.pois.values())
            if pts:
                self.lat0 = sum(p.lat for p in pts) / len(pts)
                self.lon0 = sum(p.lon for p in pts) / len(pts)
            self.geo = E.Index(3, [self._geo_point(p) for p in pts])
            self.plane = E.Index(2, [self._plane_point(p) for p in pts])
            self._touch()

    # --------------------------------------------------------------- loading
    def clear(self):
        with self.lock:
            self.pois.clear(); self.cats.clear(); self.next_id = 1
            self.rebuild_indexes()

    def load_sample(self):
        for name in ("bengaluru_osm.csv", "bengaluru_synthetic.csv"):
            f = SAMPLE_DIR / name
            if f.exists():
                with self.lock:
                    self.pois.clear(); self.cats.clear(); self.next_id = 1
                    self.import_rows(f.read_text(encoding="utf-8"), "csv", replace=True)
                return name
        raise RuntimeError("no sample dataset found in data/sample")

    @staticmethod
    def _parse_bool(v, default=True):
        if v is None or v == "":
            return default
        if isinstance(v, bool):
            return v
        return str(v).strip().lower() in ("1", "true", "yes", "y", "open")

    def import_rows(self, content: str, fmt: str, replace=False, source="import"):
        """Validate and import CSV/JSON text. Returns {accepted, rejected, errors[:20]}."""
        if fmt == "csv":
            rows = list(csv.DictReader(io.StringIO(content)))
        elif fmt == "json":
            data = json.loads(content)
            rows = data if isinstance(data, list) else data.get("points", [])
        else:
            raise ValidationError("format must be csv or json")
        accepted, errors = [], []
        for i, r in enumerate(rows):
            try:
                lat, lon = float(r["lat"]), float(r["lon"])
                if not valid_latlon(lat, lon):
                    raise ValidationError("latitude/longitude out of range")
                cat = (r.get("category") or "").strip().lower()
                if not cat:
                    raise ValidationError("missing category")
                rating = r.get("rating")
                rating = None if rating in (None, "") else float(rating)
                if rating is not None and not (0 <= rating <= 5):
                    raise ValidationError("rating must be in [0,5]")
                accepted.append(Poi(0, (r.get("name") or f"{cat} point").strip(), cat, lat, round(lon, 7) if False else lon,
                                    rating, self._parse_bool(r.get("open")), self._parse_bool(r.get("emergency"), False),
                                    (r.get("source") or source).strip() or source))
            except (KeyError, ValueError, TypeError, ValidationError) as ex:
                errors.append(f"row {i + 1}: {ex}")
        with self.lock:
            if replace:
                self.pois.clear(); self.cats.clear(); self.next_id = 1
            for p in accepted:
                self.cat_code(p.category)            # may raise if too many categories
                p.id = self.next_id; self.next_id += 1
                self.pois[p.id] = p
            self.rebuild_indexes()
        return {"accepted": len(accepted), "rejected": len(rows) - len(accepted), "errors": errors[:20]}

    def generate_synthetic(self, n, seed, lat, lon, spread_km, replace=False):
        if not valid_latlon(lat, lon) or not (1 <= n <= 200000) or not (0.1 <= spread_km <= 500):
            raise ValidationError("invalid synthetic dataset parameters")
        rng = random.Random(seed)
        cats = ["hospital", "restaurant", "atm", "pharmacy", "petrol", "education", "emergency"]
        w = [0.07, 0.32, 0.18, 0.13, 0.07, 0.15, 0.08]
        rows = []
        for i in range(n):
            c = rng.choices(cats, w)[0]
            rr = abs(rng.gauss(0, spread_km / 2.5)); th = rng.uniform(0, 2 * math.pi)
            la = max(-89.9, min(89.9, lat + math.degrees(rr * math.sin(th) / R)))
            lo = lon + math.degrees(rr * math.cos(th) / (R * math.cos(math.radians(la))))
            lo = (lo + 180) % 360 - 180
            rows.append({"name": f"Synthetic {c} {i}", "category": c, "lat": la, "lon": lo,
                         "rating": round(rng.uniform(2.5, 5.0), 1) if c in ("restaurant", "hospital", "pharmacy", "education") else "",
                         "open": 1 if rng.random() < 0.8 else 0, "emergency": 1 if c in ("emergency",) or (c == "hospital" and rng.random() < 0.6) else 0,
                         "source": "synthetic"})
        return self.import_rows(json.dumps(rows), "json", replace=replace, source="synthetic")

    # ----------------------------------------------------------- CRUD
    def add(self, name, category, lat, lon, rating, open_, emergency):
        if not valid_latlon(lat, lon):
            raise ValidationError("latitude/longitude out of range")
        if rating is not None and not (0 <= rating <= 5):
            raise ValidationError("rating must be in [0,5]")
        if not category.strip():
            raise ValidationError("missing category")
        with self.lock:
            p = Poi(self.next_id, name or f"{category} point", category.strip().lower(), lat, lon, rating, open_, emergency, "manual")
            self.cat_code(p.category)
            self.geo.insert(self._geo_point(p)); self.plane.insert(self._plane_point(p))
            self.pois[p.id] = p; self.next_id += 1; self._touch()
            return p

    def delete(self, pid):
        with self.lock:
            if pid not in self.pois:
                raise KeyError(pid)
            self.geo.delete(pid); self.plane.delete(pid)
            del self.pois[pid]; self._touch()

    def update(self, pid, lat=None, lon=None, rating=None, open_=None, emergency=None, name=None):
        with self.lock:
            p = self.pois.get(pid)
            if p is None:
                raise KeyError(pid)
            nlat, nlon = (p.lat if lat is None else lat), (p.lon if lon is None else lon)
            if not valid_latlon(nlat, nlon):
                raise ValidationError("latitude/longitude out of range")
            if rating is not None and not (0 <= rating <= 5):
                raise ValidationError("rating must be in [0,5]")
            if (nlat, nlon) != (p.lat, p.lon):
                self.geo.update(pid, list(E.geo_xyz(nlat, nlon))); self.plane.update(pid, self.project(nlat, nlon))
            p.lat, p.lon = nlat, nlon
            if rating is not None: p.rating = rating
            if open_ is not None: p.open = open_
            if emergency is not None: p.emergency = emergency
            if name: p.name = name
            self.geo.set_attrs(pid, p.rating or 0.0, self.cat_code(p.category), self.flags(p))
            self.plane.set_attrs(pid, p.rating or 0.0, self.cat_code(p.category), self.flags(p))
            self._touch()
            return p

    # --------------------------------------------------------- stats
    def stats(self):
        with self.lock:
            by_cat, by_src = {}, {}
            for p in self.pois.values():
                by_cat[p.category] = by_cat.get(p.category, 0) + 1
                by_src[p.source] = by_src.get(p.source, 0) + 1
            lats = [p.lat for p in self.pois.values()] or [0]
            lons = [p.lon for p in self.pois.values()] or [0]
            return {"count": len(self.pois), "by_category": by_cat, "by_source": by_src,
                    "bbox": {"south": min(lats), "north": max(lats), "west": min(lons), "east": max(lons)},
                    "center": {"lat": self.lat0, "lon": self.lon0},
                    "geo_index": self.geo.info(), "plane_index": self.plane.info(), "categories": self.cats,
                    "dataset_note": "real OpenStreetMap data" if all(s == "osm" for s in by_src) and by_src else
                    ("contains SYNTHETIC data (not real places)" if "synthetic" in by_src else "user-provided data")}

    # --------------------------------------------------------- filters
    def make_filter(self, categories, min_rating, open_only, emergency_only):
        mask = 0
        for c in categories or []:
            code = self.cats.get(c.strip().lower())
            if code is None:
                continue                                   # unknown category matches nothing
            mask |= 1 << code
        if categories and mask == 0:
            mask = 1 << 31                                 # only unknown categories requested -> match nothing real
            if len(self.cats) > 31:
                mask = 0
        flags = (E.FLAG_OPEN if open_only else 0) | (E.FLAG_EMERGENCY if emergency_only else 0)
        return E.make_filter(mask, float(min_rating or 0.0), flags)

    def view(self, pid, q_lat, q_lon, extra=None):
        p = self.pois[pid]
        d = asdict(p)
        d["distance_km"] = E.haversine_km(q_lat, q_lon, p.lat, p.lon)     # final distance: haversine
        if extra: d.update(extra)
        return d

    # ------------------------------------------------------ searches
    def search(self, req: dict):
        """req: type nn|knn|radius|range|multi|ranked, lat, lon, mode geo|plane, prune plane|box, eps, ..."""
        t = req["type"]; mode = req.get("mode", "geo"); prune = req.get("prune", "box"); eps = float(req.get("eps", 0.0))
        lat, lon = req.get("lat"), req.get("lon")
        with self.lock:
            if not self.pois:
                return {"results": [], "stats": {}, "engine_us": 0, "total": 0}
            flt = self.make_filter(req.get("categories"), req.get("min_rating"), req.get("open_only"), req.get("emergency_only"))
            stats = E.Stats()
            if t == "range":
                s, w, n, e = (req["south"], req["west"], req["north"], req["east"])
                if not (valid_latlon(s, w) and valid_latlon(n, e)) or s > n or w > e:
                    raise ValidationError("invalid bounding box (south<=north, west<=east; the date line cannot be crossed)")
                lo = list(self.project(s, w)); hi = list(self.project(n, e)); lo = lo[:2] + [0.0]; hi = hi[:2] + [0.0]
                t0 = time.perf_counter_ns()
                ids, total, returned, trunc = self.plane.range(lo, hi, cap=int(req.get("limit", 1000)), flt=flt, stats=stats)
                us = (time.perf_counter_ns() - t0) / 1e3
                cl, cn = (s + n) / 2, (w + e) / 2
                return {"type": t, "results": [self.view(i, cl, cn) for i in ids], "total": total, "returned": returned,
                        "truncated": trunc, "stats": self._st(stats), "engine_us": us, "index": "plane(2D)"}
            if not valid_latlon(lat, lon):
                raise ValidationError("invalid query latitude/longitude")
            if mode == "plane":
                idx, q = self.plane, list(self.project(lat, lon)) + [0.0]
                conv = lambda d2: math.sqrt(d2)                      # km in the projected plane
                rad = lambda km: km
            else:
                idx, q = self.geo, list(E.geo_xyz(lat, lon))
                conv = lambda d2: E.lib().geo_chord2_to_km(d2)
                rad = lambda km: E.lib().geo_km_to_chord(km)
            res = {"type": t, "index": "geo(3D sphere)" if mode != "plane" else "plane(2D)"}
            t0 = time.perf_counter_ns()
            if t == "nn":
                hits = idx.nn(q, prune, eps, flt, stats)
                res.update(results=[self.view(i, lat, lon) for i, _ in hits], total=len(hits))
            elif t == "knn":
                k = int(req.get("k", 5))
                if not 1 <= k <= 500: raise ValidationError("k must be in 1..500")
                hits = idx.knn(q, k, prune, eps, flt, stats)
                res.update(results=[self.view(i, lat, lon) for i, _ in hits], total=len(hits))
            elif t == "radius":
                rkm = float(req.get("radius_km", 1.0))
                if not (0 <= rkm <= 20000): raise ValidationError("radius_km must be in 0..20000")
                hits, total, returned, trunc = idx.radius(q, rad(rkm), int(req.get("limit", 1000)), prune, flt, stats)
                hv = [self.view(i, lat, lon) for i, _ in hits]; hv.sort(key=lambda d: d["distance_km"])
                res.update(results=hv, total=total, returned=returned, truncated=trunc, radius_km=rkm)
            elif t == "multi":
                cats = req.get("categories") or []
                if not cats: raise ValidationError("multi search needs categories")
                rkm = float(req.get("radius_km", 3.0)); out = {}
                for c in cats:
                    f1 = self.make_filter([c], req.get("min_rating"), req.get("open_only"), req.get("emergency_only"))
                    hits = idx.nn(q, prune, eps, f1, stats)
                    if hits and E.haversine_km(lat, lon, self.pois[hits[0][0]].lat, self.pois[hits[0][0]].lon) <= rkm:
                        out[c] = self.view(hits[0][0], lat, lon)
                    else:
                        out[c] = None
                res.update(by_category=out, results=[v for v in out.values() if v], total=sum(1 for v in out.values() if v), radius_km=rkm)
            elif t == "ranked":
                k = int(req.get("k", 5)); wd, wr, wa = float(req.get("w_dist", 0.5)), float(req.get("w_rating", 0.3)), float(req.get("w_avail", 0.2))
                scale_km = float(req.get("scale_km", 5.0))
                if k < 1 or k > 200 or min(wd, wr, wa) < 0 or wd + wr + wa <= 0 or scale_km <= 0:
                    raise ValidationError("invalid ranking parameters")
                if mode == "plane": scale = scale_km
                else: scale = rad(scale_km)
                ranked, fetched = idx.rank_topk(q, k, wd, wr, wa, scale, flt)
                res.update(results=[self.view(i, lat, lon, {"score": sc}) for i, _, sc in ranked], total=len(ranked),
                           candidates_fetched=fetched, weights={"distance": wd, "rating": wr, "availability": wa, "scale_km": scale_km})
            else:
                raise ValidationError("unknown search type")
            res["engine_us"] = (time.perf_counter_ns() - t0) / 1e3
            res["stats"] = self._st(stats)
            res.setdefault("returned", len(res["results"])); res.setdefault("truncated", False)
            return res

    @staticmethod
    def _st(s):
        return {"nodes_visited": s.nodes_visited, "dist_calcs": s.dist_calcs, "pruned_subtrees": s.pruned_subtrees}

    # --------------------------------------------------- brute force compare
    def brute(self):
        if self._bf is None:
            pts = [self._geo_point(p) for p in self.pois.values()]
            self._bf = E.BruteForce(pts, 3)
        return self._bf

    def compare(self, lat, lon, k, repeat=20):
        """Run the same kNN with the KD-tree and with the C brute-force baseline; report both."""
        if not valid_latlon(lat, lon) or not 1 <= k <= 500:
            raise ValidationError("invalid compare parameters")
        with self.lock:
            q = list(E.geo_xyz(lat, lon)); bf = self.brute(); out = {}
            for name, fn in (("kdtree", lambda s: self.geo.knn(q, k, "box", 0.0, None, s)), ("bruteforce", lambda s: bf.knn(q, k, s))):
                st = E.Stats(); hits = fn(st); ts = []
                for _ in range(repeat):
                    t0 = time.perf_counter_ns(); fn(None); ts.append((time.perf_counter_ns() - t0) / 1e3)
                ts.sort()
                out[name] = {"median_us": ts[len(ts) // 2], "mean_us": sum(ts) / len(ts), "stats": self._st(st), "ids": [h[0] for h in hits]}
            out["same_distances"] = True
            a = self.geo.knn(q, k); b = bf.knn(q, k)
            out["same_distances"] = len(a) == len(b) and all(abs(x[1] - y[1]) < 1e-15 for x, y in zip(a, b))
            out["n"] = len(self.pois); out["note"] = "latencies include ctypes call overhead; engine counters come from C"
            return out

    # ---------------------------------------------------------- visualiser
    def viz_index(self, max_points=400, categories=None):
        """A small separate 2-D index so splitting planes can be drawn; queries on it run in C with a real trace."""
        with self.lock:
            key = (self.version, tuple(sorted(categories or [])), max_points)
            if self._viz and self._viz[0] == key:
                return self._viz[1]
            pts = sorted((p for p in self.pois.values() if not categories or p.category in [c.lower() for c in categories]), key=lambda p: p.id)
            step = max(1, len(pts) // max_points)
            sample = pts[::step][:max_points]
            idx = E.Index(2, [self._plane_point(p) for p in sample])
            self._viz = (key, (idx, {p.id: p for p in sample}, len(pts)))
            return self._viz[1]

    def viz_query(self, req):
        lat, lon = req["lat"], req["lon"]
        if not valid_latlon(lat, lon): raise ValidationError("invalid query latitude/longitude")
        t = req.get("type", "knn"); prune = req.get("prune", "box"); eps = float(req.get("eps", 0.0)); cap = int(req.get("trace_cap", 5000))
        if not 1 <= cap <= 100000: raise ValidationError("trace_cap must be in 1..100000")
        with self.lock:
            idx, sample, total_pts = self.viz_index(int(req.get("max_points", 400)), req.get("categories"))
            if not sample: return {"nodes": [], "events": [], "results": []}
            q = list(self.project(lat, lon)) + [0.0]
            tr = E.Trace(); E._check(E.lib().gs_trace_init(E.C.byref(tr), cap), "gs_trace_init")
            try:
                stats = E.Stats()
                if t == "nn": hits = idx.nn(q, prune, eps, None, stats, tr); extra = {}
                elif t == "knn": hits = idx.knn(q, int(req.get("k", 3)), prune, eps, None, stats, tr); extra = {}
                elif t == "radius":
                    hits, total, returned, trunc = idx.radius(q, float(req.get("radius_km", 1.0)), 2000, prune, None, stats, tr)
                    extra = {"total": total, "truncated": trunc}
                else: raise ValidationError("viz type must be nn, knn or radius")
                events = [{"node": tr.ev[i].node, "type": ("visit", "accept", "prune")[tr.ev[i].type], "axis": tr.ev[i].axis,
                           "value_km": (None if tr.ev[i].value < 0 else math.sqrt(tr.ev[i].value)),
                           "bound_km": (None if tr.ev[i].bound == float("inf") else math.sqrt(tr.ev[i].bound))} for i in range(tr.count)]
                tinfo = {"cap": tr.cap, "stored": tr.count, "total_events": tr.total, "truncated": bool(tr.truncated)}
            finally:
                E.lib().gs_trace_free(E.C.byref(tr))
            nodes = []
            for n in idx.export_nodes(cap=max(500, len(sample) + 10)):
                la, lo = self.unproject(n["x"][0], n["x"][1])
                p = sample.get(n["id"])
                nodes.append({**n, "lat": la, "lon": lo, "name": p.name if p else None, "category": p.category if p else None,
                              "x_km": n["x"][0], "y_km": n["x"][1]})
            qx, qy = self.project(lat, lon)
            return {"nodes": nodes, "events": events, "trace": tinfo, "results": [{"id": i, "dist_km": math.sqrt(d2)} for i, d2 in hits],
                    "stats": self._st(stats), "query": {"lat": lat, "lon": lon, "x_km": qx, "y_km": qy}, "sample_size": len(sample),
                    "dataset_size": total_pts, "type": t, **extra,
                    "note": "visualised on a 2-D Cartesian sample index (<=400 points) built from the dataset; trace is the real C execution"}
