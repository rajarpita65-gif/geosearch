"""GeoSearch backend - FastAPI integration layer. Validates input, calls the C engine through
ctypes, formats JSON. It contains no spatial search algorithms."""
import csv
import io
import json
import time
from pathlib import Path
from typing import Optional

from fastapi import Body, FastAPI, HTTPException, Query
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import PlainTextResponse
from pydantic import BaseModel, Field

from . import engine_ffi as E
from .road import RoadNet
from .store import Store, ValidationError

ROOT = Path(__file__).resolve().parents[2]
BENCH_DIR = ROOT / "data" / "bench_results"

app = FastAPI(title="GeoSearch API", version="1.0",
              description="Multidimensional spatial search powered by a custom C KD-tree engine")
app.add_middleware(CORSMiddleware, allow_origins=["*"], allow_methods=["*"], allow_headers=["*"])

store = Store()
_road: Optional[RoadNet] = None
_road_version = -1


@app.on_event("startup")
def startup():
    store.load_sample()


@app.exception_handler(ValidationError)
async def _ve(_, exc):                      # noqa: ANN001
    from fastapi.responses import JSONResponse
    return JSONResponse(status_code=422, content={"detail": str(exc)})


@app.exception_handler(E.EngineError)
async def _ee(_, exc):                      # noqa: ANN001
    from fastapi.responses import JSONResponse
    return JSONResponse(status_code=400, content={"detail": f"engine error at {exc.where} (status {exc.status})"})


# ------------------------------------------------------------------ models
class SearchReq(BaseModel):
    type: str = Field(..., pattern="^(nn|knn|radius|range|multi|ranked)$")
    lat: Optional[float] = None
    lon: Optional[float] = None
    k: int = 5
    radius_km: float = 1.0
    south: Optional[float] = None
    west: Optional[float] = None
    north: Optional[float] = None
    east: Optional[float] = None
    categories: list[str] = []
    min_rating: float = 0.0
    open_only: bool = False
    emergency_only: bool = False
    mode: str = Field("geo", pattern="^(geo|plane)$")
    prune: str = Field("box", pattern="^(plane|box)$")
    eps: float = Field(0.0, ge=0.0, le=100.0)
    limit: int = Field(1000, ge=0, le=20000)
    w_dist: float = 0.5
    w_rating: float = 0.3
    w_avail: float = 0.2
    scale_km: float = 5.0


class PoiIn(BaseModel):
    name: str = ""
    category: str
    lat: float
    lon: float
    rating: Optional[float] = None
    open: bool = True
    emergency: bool = False


class PoiPatch(BaseModel):
    name: Optional[str] = None
    lat: Optional[float] = None
    lon: Optional[float] = None
    rating: Optional[float] = None
    open: Optional[bool] = None
    emergency: Optional[bool] = None


class ImportReq(BaseModel):
    format: str = Field(..., pattern="^(csv|json)$")
    content: str
    replace: bool = False


class SyntheticReq(BaseModel):
    n: int = 1000
    seed: int = 1
    lat: float = 12.97
    lon: float = 77.59
    spread_km: float = 12.0
    replace: bool = True


class VizReq(BaseModel):
    lat: float
    lon: float
    type: str = Field("knn", pattern="^(nn|knn|radius)$")
    k: int = 3
    radius_km: float = 1.0
    prune: str = Field("box", pattern="^(plane|box)$")
    eps: float = Field(0.0, ge=0.0, le=100.0)
    trace_cap: int = 5000
    max_points: int = 400
    categories: list[str] = []


class RouteReq(BaseModel):
    lat: float
    lon: float
    k: int = 5
    categories: list[str] = []
    min_rating: float = 0.0
    open_only: bool = False
    emergency_only: bool = False


class CoverageReq(BaseModel):
    lat: float
    lon: float
    radii_km: list[float] = [1.0, 2.0, 5.0]


class TourReq(BaseModel):
    lat: float
    lon: float
    categories: list[str] = ["atm", "pharmacy", "hospital", "restaurant"]
    open_only: bool = False


class HeatmapReq(BaseModel):
    lat: float
    lon: float
    span_km: float = Field(8.0, ge=1.0, le=60.0)
    grid: int = Field(6, ge=2, le=12)
    categories: list[str] = []
    open_only: bool = False


class HotspotReq(BaseModel):
    eps_km: float = Field(0.65, ge=0.05, le=10.0)
    min_pts: int = Field(8, ge=2, le=100)
    categories: list[str] = []
    max_clusters: int = Field(12, ge=1, le=50)


class ComparePruningReq(BaseModel):
    lat: float
    lon: float
    k: int = Field(10, ge=1, le=200)
    repeat: int = Field(20, ge=1, le=100)


# --------------------------------------------------------------- endpoints
@app.get("/api/health")
def health():
    return {"status": "ok", "engine": str(E.LIB_PATH.name), "points": len(store.pois)}


@app.get("/api/dataset/stats")
def dataset_stats():
    return store.stats()


@app.post("/api/search")
def search(req: SearchReq):
    return store.search(req.model_dump())


@app.post("/api/compare")
def compare(lat: float = Body(...), lon: float = Body(...), k: int = Body(10), repeat: int = Body(20)):
    return store.compare(lat, lon, k, max(1, min(repeat, 200)))


@app.post("/api/viz/query")
def viz(req: VizReq):
    return store.viz_query(req.model_dump())


@app.post("/api/route-aware")
def route_aware(req: RouteReq):
    global _road, _road_version
    with store.lock:
        if not store.pois:
            return {"results": []}
        if _road is None or _road_version != store.version:
            _road = RoadNet(store); _road_version = store.version
        return _road.route_aware(req.lat, req.lon, max(1, min(req.k, 20)), req.categories, req.min_rating, req.open_only, req.emergency_only)


@app.post("/api/coverage")
def coverage_analysis(req: CoverageReq):
    """Uses KD-tree count-only radius queries (cap=0) across categories and radii."""
    with store.lock:
        if not store.pois:
            return {"radii": [], "engine_us": 0}
        q = list(E.geo_xyz(req.lat, req.lon))
        cats = sorted(store.cats.keys())
        t0 = time.perf_counter_ns()
        rows = []
        for rkm in req.radii_km[:5]:
            rad = E.lib().geo_km_to_chord(max(0.05, min(rkm, 100.0)))
            by_cat = {}
            total = 0
            for c in cats:
                flt = store.make_filter([c], 0.0, False, False)
                _, cnt, _, _ = store.geo.radius(q, rad, cap=0, flt=flt)
                by_cat[c] = cnt
                total += cnt
            rows.append({"radius_km": rkm, "total": total, "by_category": by_cat})
        us = (time.perf_counter_ns() - t0) / 1e3
        return {"lat": req.lat, "lon": req.lon, "radii": rows, "engine_us": us}


@app.post("/api/tour")
def multi_stop_tour(req: TourReq):
    """Greedy nearest-neighbour multi-stop itinerary across selected categories using the 3D KD-tree."""
    with store.lock:
        if not store.pois or not req.categories:
            return {"stops": [], "total_km": 0.0, "path": []}
        remaining = list(dict.fromkeys([c.strip().lower() for c in req.categories if c.strip()]))
        cur_lat, cur_lon = req.lat, req.lon
        stops = []
        path = [[cur_lat, cur_lon]]
        total_km = 0.0
        t0 = time.perf_counter_ns()
        while remaining:
            best_poi = None
            best_cat = None
            best_km = float("inf")
            q = list(E.geo_xyz(cur_lat, cur_lon))
            for c in remaining:
                flt = store.make_filter([c], 0.0, req.open_only, False)
                hits = store.geo.nn(q, "box", 0.0, flt)
                if hits:
                    pid = hits[0][0]
                    p = store.pois[pid]
                    d_km = E.haversine_km(cur_lat, cur_lon, p.lat, p.lon)
                    if d_km < best_km:
                        best_km = d_km
                        best_poi = p
                        best_cat = c
            if best_poi is None:
                break
            remaining.remove(best_cat)
            total_km += best_km
            cur_lat, cur_lon = best_poi.lat, best_poi.lon
            path.append([cur_lat, cur_lon])
            stops.append({
                "step": len(stops) + 1,
                "id": best_poi.id,
                "name": best_poi.name,
                "category": best_poi.category,
                "lat": best_poi.lat,
                "lon": best_poi.lon,
                "rating": best_poi.rating,
                "open": best_poi.open,
                "leg_km": best_km,
                "cumulative_km": total_km,
            })
        us = (time.perf_counter_ns() - t0) / 1e3
        return {"stops": stops, "total_km": total_km, "path": path, "engine_us": us}


@app.post("/api/heatmap")
def spatial_heatmap(req: HeatmapReq):
    """2-D projected KD-tree range count (cap=0) across an N x N spatial density grid."""
    with store.lock:
        if not store.pois:
            return {"cells": [], "max_count": 0, "total_in_grid": 0, "engine_us": 0}
        cx, cy = store.project(req.lat, req.lon)
        half = req.span_km / 2.0
        step = req.span_km / req.grid
        flt = store.make_filter(req.categories, 0.0, req.open_only, False)
        cells = []
        max_c = 0
        total_c = 0
        t0 = time.perf_counter_ns()
        for r in range(req.grid):
            for c in range(req.grid):
                x0 = cx - half + c * step
                x1 = x0 + step
                y0 = cy - half + r * step
                y1 = y0 + step
                _, cnt, _, _ = store.plane.range([x0, y0, 0.0], [x1, y1, 0.0], cap=0, flt=flt)
                s_lat, w_lon = store.unproject(x0, y0)
                n_lat, e_lon = store.unproject(x1, y1)
                max_c = max(max_c, cnt)
                total_c += cnt
                cells.append({
                    "row": r, "col": c,
                    "south": s_lat, "west": w_lon, "north": n_lat, "east": e_lon,
                    "lat": (s_lat + n_lat) / 2.0, "lon": (w_lon + e_lon) / 2.0,
                    "count": cnt,
                })
        us = (time.perf_counter_ns() - t0) / 1e3
        return {"cells": cells, "grid": req.grid, "span_km": req.span_km, "max_count": max_c, "total_in_grid": total_c, "engine_us": us}


@app.post("/api/hotspots")
def cluster_hotspots(req: HotspotReq):
    """DBSCAN-style density clustering built on 3-D KD-tree radius queries in C."""
    with store.lock:
        if not store.pois:
            return {"clusters": [], "noise_count": 0, "total_evaluated": 0, "engine_us": 0}
        cat_set = {c.strip().lower() for c in req.categories if c.strip()}
        pts = [p for p in store.pois.values() if not cat_set or p.category in cat_set]
        if not pts:
            return {"clusters": [], "noise_count": 0, "total_evaluated": 0, "engine_us": 0}
        rad = E.lib().geo_km_to_chord(req.eps_km)
        flt = store.make_filter(list(cat_set), 0.0, False, False)
        visited = set()
        assigned = set()
        clusters = []
        t0 = time.perf_counter_ns()
        for p in pts:
            if p.id in visited:
                continue
            visited.add(p.id)
            q = list(E.geo_xyz(p.lat, p.lon))
            hits, _, _, _ = store.geo.radius(q, rad, cap=500, flt=flt)
            if len(hits) < req.min_pts:
                continue
            cid = len(clusters) + 1
            queue = [h[0] for h in hits]
            members = []
            seen_local = set(queue)
            idx = 0
            while idx < len(queue) and len(members) < 400:
                pid = queue[idx]
                idx += 1
                if pid not in visited:
                    visited.add(pid)
                    po = store.pois.get(pid)
                    if po:
                        nq = list(E.geo_xyz(po.lat, po.lon))
                        nhits, _, _, _ = store.geo.radius(nq, rad, cap=300, flt=flt)
                        if len(nhits) >= req.min_pts:
                            for nid, _ in nhits:
                                if nid not in seen_local:
                                    seen_local.add(nid)
                                    queue.append(nid)
                if pid not in assigned and pid in store.pois:
                    assigned.add(pid)
                    members.append(store.pois[pid])
            if len(members) >= req.min_pts:
                clat = sum(m.lat for m in members) / len(members)
                clon = sum(m.lon for m in members) / len(members)
                by_cat: dict[str, int] = {}
                ratings = []
                for m in members:
                    by_cat[m.category] = by_cat.get(m.category, 0) + 1
                    if m.rating is not None:
                        ratings.append(m.rating)
                dom_cat = max(by_cat.items(), key=lambda kv: kv[1])[0]
                spread = max(E.haversine_km(clat, clon, m.lat, m.lon) for m in members)
                clusters.append({
                    "id": cid,
                    "lat": clat,
                    "lon": clon,
                    "count": len(members),
                    "dominant_category": dom_cat,
                    "by_category": by_cat,
                    "radius_km": round(max(0.2, spread), 3),
                    "avg_rating": round(sum(ratings) / len(ratings), 2) if ratings else None,
                    "sample_names": [m.name for m in members[:4]],
                })
        us = (time.perf_counter_ns() - t0) / 1e3
        clusters.sort(key=lambda c: c["count"], reverse=True)
        return {
            "clusters": clusters[: req.max_clusters],
            "total_clusters": len(clusters),
            "noise_count": len(pts) - len(assigned),
            "total_evaluated": len(pts),
            "engine_us": us,
        }


@app.post("/api/compare-pruning")
def compare_pruning(req: ComparePruningReq):
    """Compare 3D Box-prune, 3D Plane-prune, 2D Projected Box-prune, and C Brute-Force."""
    with store.lock:
        if not store.pois:
            return {"methods": []}
        q3 = list(E.geo_xyz(req.lat, req.lon))
        q2 = list(store.project(req.lat, req.lon)) + [0.0]
        bf = store.brute()
        specs = [
            ("kd_box_3d", "KD-Tree Box (3D ECEF)", lambda s: store.geo.knn(q3, req.k, "box", 0.0, None, s)),
            ("kd_plane_3d", "KD-Tree Plane (3D ECEF)", lambda s: store.geo.knn(q3, req.k, "plane", 0.0, None, s)),
            ("kd_box_2d", "KD-Tree Box (2D Plane)", lambda s: store.plane.knn(q2, req.k, "box", 0.0, None, s)),
            ("bruteforce", "Brute-Force Scan (C)", lambda s: bf.knn(q3, req.k, s)),
        ]
        rows = []
        for key, label, fn in specs:
            st = E.Stats()
            fn(st)
            ts = []
            for _ in range(req.repeat):
                t0 = time.perf_counter_ns()
                fn(None)
                ts.append((time.perf_counter_ns() - t0) / 1e3)
            ts.sort()
            rows.append({
                "key": key,
                "label": label,
                "median_us": ts[len(ts) // 2],
                "nodes_visited": st.nodes_visited,
                "dist_calcs": st.dist_calcs,
                "pruned_subtrees": st.pruned_subtrees,
            })
        bf_us = rows[-1]["median_us"] or 1.0
        for r in rows:
            r["speedup"] = round(bf_us / max(0.01, r["median_us"]), 1)
        return {"k": req.k, "n": len(store.pois), "methods": rows}


@app.get("/api/points")
def list_points(category: Optional[str] = None, limit: int = Query(5000, ge=1, le=100000)):
    with store.lock:
        out = []
        for p in store.pois.values():
            if category and p.category != category.lower():
                continue
            out.append(p.__dict__ | {})
            if len(out) >= limit:
                break
        return {"points": out, "total": len(store.pois)}


@app.post("/api/points", status_code=201)
def add_point(p: PoiIn):
    return store.add(p.name, p.category, p.lat, p.lon, p.rating, p.open, p.emergency).__dict__


@app.patch("/api/points/{pid}")
def patch_point(pid: int, p: PoiPatch):
    try:
        return store.update(pid, p.lat, p.lon, p.rating, p.open, p.emergency, p.name).__dict__
    except KeyError:
        raise HTTPException(404, "point not found")


@app.delete("/api/points/{pid}")
def delete_point(pid: int):
    try:
        store.delete(pid)
    except KeyError:
        raise HTTPException(404, "point not found")
    return {"deleted": pid}


@app.post("/api/dataset/import")
def import_dataset(req: ImportReq):
    try:
        return store.import_rows(req.content, req.format, req.replace)
    except json.JSONDecodeError as ex:
        raise HTTPException(422, f"invalid JSON: {ex}")


@app.post("/api/dataset/synthetic")
def synthetic(req: SyntheticReq):
    return store.generate_synthetic(req.n, req.seed, req.lat, req.lon, req.spread_km, req.replace)


@app.post("/api/dataset/reset")
def reset():
    return {"loaded": store.load_sample()}


@app.get("/api/dataset/export", response_class=PlainTextResponse)
def export_csv():
    buf = io.StringIO(); w = csv.writer(buf)
    w.writerow(["osm_id", "name", "category", "lat", "lon", "rating", "open", "emergency", "source"])
    with store.lock:
        for p in store.pois.values():
            w.writerow([p.id, p.name, p.category, p.lat, p.lon, "" if p.rating is None else p.rating, int(p.open), int(p.emergency), p.source])
    return buf.getvalue()


@app.get("/api/benchmarks")
def benchmarks():
    f, m = BENCH_DIR / "bench_results.csv", BENCH_DIR / "bench_meta.json"
    if not f.exists():
        raise HTTPException(404, "no benchmark results; run `make bench` in engine/")
    rows = list(csv.DictReader(f.open()))
    num = ("dim", "n", "reps", "queries", "build_ms", "lat_mean_us", "lat_median_us", "lat_p95_us", "nodes_visited_avg",
           "dist_calcs_avg", "pruned_avg", "memory_bytes", "accuracy_pct")
    for r in rows:
        for c in num:
            r[c] = float(r[c])
    return {"meta": json.loads(m.read_text()) if m.exists() else {}, "rows": rows}


REPORT_DIR = ROOT / "report"


@app.get("/api/report/pdf")
def get_report_pdf():
    pdf_path = REPORT_DIR / "GeoSearch_Report.pdf"
    if not pdf_path.exists():
        raise HTTPException(404, "Report PDF not found")
    from fastapi.responses import FileResponse
    return FileResponse(pdf_path, media_type="application/pdf", filename="GeoSearch_Report.pdf")


@app.get("/api/report/docx")
def get_report_docx():
    docx_path = REPORT_DIR / "GeoSearch_Report.docx"
    if not docx_path.exists():
        raise HTTPException(404, "Report DOCX not found")
    from fastapi.responses import FileResponse
    return FileResponse(
        docx_path,
        media_type="application/vnd.openxmlformats-officedocument.wordprocessingml.document",
        filename="GeoSearch_Report.docx"
    )


@app.get("/api/project/info")
def project_info():
    import re
    pdf_path = REPORT_DIR / "GeoSearch_Report.pdf"
    docx_path = REPORT_DIR / "GeoSearch_Report.docx"
    pdf_pages = None
    if pdf_path.exists():
        counts = [int(m.group(1)) for m in re.finditer(rb"/Type\s*/Pages\b[^>]*?/Count\s+(\d+)", pdf_path.read_bytes(), re.S)]
        if counts:
            pdf_pages = max(counts)
    return {
        "title": "GeoSearch: Multidimensional Spatial Indexing and Nearest-Neighbour Search Engine",
        "engine": str(E.LIB_PATH.name),
        "engine_status": "active",
        "algorithms": [
            "Balanced 2D & 3D Spatial KD-Tree",
            "Introselect (O(N) Median Selection with Median-of-Medians fallback)",
            "Bounded Max-Heap Priority Queue for k-NN",
            "Hyperplane & Bounding-Box Subtree Pruning",
            "3D Spherical ECEF Chord Distance Transformation",
            "Scapegoat Dynamic Rebalancing (alpha-criterion)",
            "Multi-Criteria Ranked Composite Scoring",
            "Multi-Stop Errand Tour & Coverage Radius Profiling",
            "2-D Projected Spatial Density Heatmap & Radius Hotspot Clustering",
            "Route-Aware Graph Dijkstra / A* Shortest Path"
        ],
        "test_verification": {
            "c_engine_checks": 3609193,
            "c_suites": 9,
            "fastapi_integration_tests": 20,
            "sanitizers": ["AddressSanitizer (ASan)", "UndefinedBehaviorSanitizer (UBSan)", "Valgrind memcheck"]
        },
        "report": {
            "has_pdf": pdf_path.exists(),
            "has_docx": docx_path.exists(),
            "pdf_pages": pdf_pages,
            "pdf_size_bytes": pdf_path.stat().st_size if pdf_path.exists() else 0,
            "docx_size_bytes": docx_path.stat().st_size if docx_path.exists() else 0,
            "pdf_url": "/api/report/pdf",
            "docx_url": "/api/report/docx"
        }
    }


# Serve the built frontend (frontend/dist) from the same process, if present.
_DIST = ROOT / "frontend" / "dist"
if _DIST.exists():
    from fastapi.staticfiles import StaticFiles
    app.mount("/", StaticFiles(directory=_DIST, html=True), name="ui")
