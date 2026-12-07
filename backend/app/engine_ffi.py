"""ctypes bindings to the C engine (libgeosearch.so). NO search logic lives here:
every NN / kNN / radius / range / rank / Dijkstra / insert / delete call is executed by C."""
import ctypes as C
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIB_PATH = Path(os.environ.get("GS_LIB", ROOT / "engine" / "build" / "libgeosearch.so"))

GS_OK, GS_ERR_NULL, GS_ERR_ARG, GS_ERR_NOMEM, GS_ERR_COORD, GS_ERR_FULL, GS_ERR_NOTFOUND, GS_ERR_CORRUPT = 0, -1, -2, -3, -4, -5, -6, -7
PRUNE_PLANE, PRUNE_BOX = 0, 1
EV_VISIT, EV_ACCEPT, EV_PRUNE = 0, 1, 2
FLAG_OPEN, FLAG_EMERGENCY = 1, 2
EARTH_R_KM = 6371.0088


class EngineError(Exception):
    def __init__(self, status: int, where: str):
        self.status, self.where = status, where
        super().__init__(f"{where}: engine status {status}")


class Point(C.Structure):
    _fields_ = [("id", C.c_int32), ("x", C.c_double * 3), ("rating", C.c_float), ("cat", C.c_uint8), ("flags", C.c_uint8)]


class Hit(C.Structure):
    _fields_ = [("id", C.c_int32), ("dist2", C.c_double)]


class Stats(C.Structure):
    _fields_ = [("nodes_visited", C.c_int64), ("dist_calcs", C.c_int64), ("pruned_subtrees", C.c_int64)]


class TraceEvent(C.Structure):
    _fields_ = [("node", C.c_int32), ("value", C.c_double), ("bound", C.c_double), ("type", C.c_uint8), ("axis", C.c_int8)]


class Trace(C.Structure):
    _fields_ = [("ev", C.POINTER(TraceEvent)), ("cap", C.c_int32), ("count", C.c_int32), ("total", C.c_int64), ("truncated", C.c_uint8)]


class ResultBuf(C.Structure):
    _fields_ = [("hits", C.POINTER(Hit)), ("cap", C.c_int32), ("returned", C.c_int32), ("total", C.c_int32), ("truncated", C.c_uint8)]


class Filter(C.Structure):
    _fields_ = [("cat_mask", C.c_uint32), ("min_rating", C.c_float), ("require_flags", C.c_uint8)]


class QueryOpts(C.Structure):
    _fields_ = [("prune", C.c_int), ("stats", C.POINTER(Stats)), ("trace", C.POINTER(Trace)),
                ("filter", C.POINTER(Filter)), ("eps", C.c_double)]


class ExportNode(C.Structure):
    _fields_ = [("slot", C.c_int32), ("id", C.c_int32), ("left", C.c_int32), ("right", C.c_int32), ("parent", C.c_int32),
                ("axis", C.c_int8), ("alive", C.c_uint8), ("x", C.c_double * 3)]


class KdConfig(C.Structure):
    _fields_ = [("split", C.c_int), ("alpha", C.c_double), ("tomb_frac", C.c_double)]


class KdInfo(C.Structure):
    _fields_ = [("n_nodes", C.c_int32), ("live", C.c_int32), ("height", C.c_int32)]


class RankWeights(C.Structure):
    _fields_ = [("w_dist", C.c_double), ("w_rating", C.c_double), ("w_avail", C.c_double), ("dist_scale", C.c_double)]


class Ranked(C.Structure):
    _fields_ = [("id", C.c_int32), ("dist2", C.c_double), ("score", C.c_double)]


class GraphStruct(C.Structure):
    _fields_ = [("n", C.c_int32), ("head", C.c_void_p), ("e", C.c_void_p), ("ne", C.c_int32), ("cap", C.c_int32)]


_lib = None


def lib() -> C.CDLL:
    global _lib
    if _lib is None:
        if not LIB_PATH.exists():
            raise RuntimeError(f"C engine not built: {LIB_PATH}. Run `make lib` in engine/.")
        L = C.CDLL(str(LIB_PATH))
        vp, i32, dbl = C.c_void_p, C.c_int32, C.c_double
        P = C.POINTER
        L.kd_build.argtypes = [P(vp), P(Point), C.c_int, C.c_int, P(KdConfig)]; L.kd_build.restype = C.c_int
        L.kd_free.argtypes = [vp]; L.kd_free.restype = None
        L.kd_insert.argtypes = [vp, P(Point)]; L.kd_insert.restype = C.c_int
        L.kd_delete.argtypes = [vp, i32]; L.kd_delete.restype = C.c_int
        L.kd_update.argtypes = [vp, i32, P(dbl)]; L.kd_update.restype = C.c_int
        L.kd_set_attrs.argtypes = [vp, i32, C.c_float, C.c_uint8, C.c_uint8]; L.kd_set_attrs.restype = C.c_int
        L.kd_get_point.argtypes = [vp, i32, P(Point)]; L.kd_get_point.restype = C.c_int
        L.kd_nn.argtypes = [vp, P(dbl), P(Hit), P(QueryOpts)]; L.kd_nn.restype = C.c_int
        L.kd_knn.argtypes = [vp, P(dbl), C.c_int, P(Hit), P(C.c_int), P(QueryOpts)]; L.kd_knn.restype = C.c_int
        L.kd_radius.argtypes = [vp, P(dbl), dbl, P(ResultBuf), P(QueryOpts)]; L.kd_radius.restype = C.c_int
        L.kd_range.argtypes = [vp, P(dbl), P(dbl), P(ResultBuf), P(QueryOpts)]; L.kd_range.restype = C.c_int
        L.kd_rank_topk.argtypes = [vp, P(dbl), C.c_int, P(RankWeights), P(Filter), P(Ranked), P(C.c_int), P(C.c_int)]; L.kd_rank_topk.restype = C.c_int
        L.kd_live_count.argtypes = [vp]; L.kd_live_count.restype = i32
        L.kd_memory_bytes.argtypes = [vp]; L.kd_memory_bytes.restype = C.c_size_t
        L.kd_validate.argtypes = [vp, P(KdInfo)]; L.kd_validate.restype = C.c_int
        L.kd_rebuild_count.argtypes = [vp]; L.kd_rebuild_count.restype = C.c_int64
        L.kd_free_slots.argtypes = [vp]; L.kd_free_slots.restype = i32
        L.kd_export.argtypes = [vp, P(ExportNode), C.c_int, P(C.c_int)]; L.kd_export.restype = C.c_int
        L.bf_nn.argtypes = [P(Point), C.c_int, C.c_int, P(dbl), P(Hit), P(Stats)]; L.bf_nn.restype = C.c_int
        L.bf_knn.argtypes = [P(Point), C.c_int, C.c_int, P(dbl), C.c_int, P(Hit), P(C.c_int), P(Stats)]; L.bf_knn.restype = C.c_int
        L.bf_radius.argtypes = [P(Point), C.c_int, C.c_int, P(dbl), dbl, P(ResultBuf), P(Stats)]; L.bf_radius.restype = C.c_int
        L.geo_to_xyz.argtypes = [dbl, dbl, P(dbl)]; L.geo_to_xyz.restype = C.c_int
        L.geo_haversine_km.argtypes = [dbl] * 4; L.geo_haversine_km.restype = dbl
        L.geo_km_to_chord.argtypes = [dbl]; L.geo_km_to_chord.restype = dbl
        L.geo_chord2_to_km.argtypes = [dbl]; L.geo_chord2_to_km.restype = dbl
        L.gs_trace_init.argtypes = [P(Trace), i32]; L.gs_trace_init.restype = C.c_int
        L.gs_trace_free.argtypes = [P(Trace)]; L.gs_trace_free.restype = None
        L.graph_init.argtypes = [P(GraphStruct), C.c_int]; L.graph_init.restype = C.c_int
        L.graph_free.argtypes = [P(GraphStruct)]; L.graph_free.restype = None
        L.graph_add_edge.argtypes = [P(GraphStruct), C.c_int, C.c_int, dbl, C.c_int]; L.graph_add_edge.restype = C.c_int
        L.graph_dijkstra.argtypes = [P(GraphStruct), C.c_int, P(dbl), P(C.c_int32)]; L.graph_dijkstra.restype = C.c_int
        _lib = L
    return _lib


def _check(st: int, where: str, ok=(GS_OK,)):
    if st not in ok:
        raise EngineError(st, where)


def haversine_km(lat1, lon1, lat2, lon2) -> float:
    return lib().geo_haversine_km(lat1, lon1, lat2, lon2)


def geo_xyz(lat: float, lon: float):
    v = (C.c_double * 3)()
    _check(lib().geo_to_xyz(lat, lon, v), "geo_to_xyz")
    return v


def make_point(pid: int, coords, rating: float, cat: int, flags: int) -> Point:
    p = Point()
    p.id = pid
    for i, c in enumerate(coords):
        p.x[i] = c
    p.rating, p.cat, p.flags = rating, cat, flags
    return p


def make_filter(cat_mask=0, min_rating=0.0, require_flags=0) -> Filter:
    return Filter(cat_mask, min_rating, require_flags)


class Index:
    """A KD-tree owned by the C engine (dim = 2 or 3)."""

    def __init__(self, dim: int, points=None):
        self.dim = dim
        self._t = C.c_void_p()
        pts = list(points or [])
        arr = (Point * max(1, len(pts)))(*pts)
        _check(lib().kd_build(C.byref(self._t), arr, len(pts), dim, None), "kd_build")

    def close(self):
        if self._t:
            lib().kd_free(self._t)
            self._t = C.c_void_p()

    def __del__(self):
        try:
            self.close()
        except Exception:
            pass

    # ---- dynamic operations
    def insert(self, p: Point): _check(lib().kd_insert(self._t, C.byref(p)), "kd_insert")
    def delete(self, pid: int): _check(lib().kd_delete(self._t, pid), "kd_delete")
    def update(self, pid: int, coords):
        x = (C.c_double * 3)(*coords)
        _check(lib().kd_update(self._t, pid, x), "kd_update")
    def set_attrs(self, pid: int, rating: float, cat: int, flags: int): _check(lib().kd_set_attrs(self._t, pid, rating, cat, flags), "kd_set_attrs")

    # ---- info
    def live(self) -> int: return lib().kd_live_count(self._t)
    def memory_bytes(self) -> int: return lib().kd_memory_bytes(self._t)
    def info(self) -> dict:
        i = KdInfo()
        _check(lib().kd_validate(self._t, C.byref(i)), "kd_validate")
        return {"live": i.live, "nodes": i.n_nodes, "height": i.height, "rebuilds": lib().kd_rebuild_count(self._t),
                "free_slots": lib().kd_free_slots(self._t), "memory_bytes": self.memory_bytes(), "dim": self.dim}

    # ---- queries
    def _opts(self, prune, eps, flt, stats, trace):
        o = QueryOpts()
        o.prune = PRUNE_BOX if prune == "box" else PRUNE_PLANE
        o.eps = eps
        o.filter = C.cast(C.pointer(flt), C.POINTER(Filter)) if flt is not None else None
        o.stats = C.cast(C.pointer(stats), C.POINTER(Stats)) if stats is not None else None
        o.trace = C.cast(C.pointer(trace), C.POINTER(Trace)) if trace is not None else None
        return o

    def nn(self, q, prune="box", eps=0.0, flt=None, stats=None, trace=None):
        qa = (C.c_double * 3)(*q); h = Hit(); o = self._opts(prune, eps, flt, stats, trace)
        st = lib().kd_nn(self._t, qa, C.byref(h), C.byref(o))
        if st == GS_ERR_NOTFOUND:
            return []
        _check(st, "kd_nn")
        return [(h.id, h.dist2)]

    def knn(self, q, k, prune="box", eps=0.0, flt=None, stats=None, trace=None):
        qa = (C.c_double * 3)(*q); out = (Hit * k)(); n = C.c_int(0); o = self._opts(prune, eps, flt, stats, trace)
        _check(lib().kd_knn(self._t, qa, k, out, C.byref(n), C.byref(o)), "kd_knn")
        return [(out[i].id, out[i].dist2) for i in range(n.value)]

    def radius(self, q, r, cap=2000, prune="box", flt=None, stats=None, trace=None):
        qa = (C.c_double * 3)(*q); buf_hits = (Hit * max(1, cap))(); b = ResultBuf(C.cast(buf_hits, C.POINTER(Hit)), cap, 0, 0, 0)
        o = self._opts(prune, 0.0, flt, stats, trace)
        _check(lib().kd_radius(self._t, qa, r, C.byref(b), C.byref(o)), "kd_radius")
        return [(buf_hits[i].id, buf_hits[i].dist2) for i in range(b.returned)], b.total, b.returned, bool(b.truncated)

    def range(self, lo, hi, cap=2000, flt=None, stats=None, trace=None):
        la = (C.c_double * 3)(*lo); ha = (C.c_double * 3)(*hi)
        buf_hits = (Hit * max(1, cap))(); b = ResultBuf(C.cast(buf_hits, C.POINTER(Hit)), cap, 0, 0, 0)
        o = self._opts("box", 0.0, flt, stats, trace)
        _check(lib().kd_range(self._t, la, ha, C.byref(b), C.byref(o)), "kd_range")
        return [buf_hits[i].id for i in range(b.returned)], b.total, b.returned, bool(b.truncated)

    def rank_topk(self, q, k, w_dist, w_rating, w_avail, dist_scale, flt=None):
        qa = (C.c_double * 3)(*q); out = (Ranked * k)(); n = C.c_int(0); fetched = C.c_int(0)
        w = RankWeights(w_dist, w_rating, w_avail, dist_scale)
        fp = C.cast(C.pointer(flt), C.POINTER(Filter)) if flt is not None else None
        _check(lib().kd_rank_topk(self._t, qa, k, C.byref(w), fp, out, C.byref(n), C.byref(fetched)), "kd_rank_topk")
        return [(out[i].id, out[i].dist2, out[i].score) for i in range(n.value)], fetched.value

    def export_nodes(self, cap=5000):
        arr = (ExportNode * cap)(); n = C.c_int(0)
        st = lib().kd_export(self._t, arr, cap, C.byref(n))
        _check(st, "kd_export", ok=(GS_OK, GS_ERR_FULL))
        return [{"slot": a.slot, "id": a.id, "left": a.left, "right": a.right, "parent": a.parent, "axis": a.axis,
                 "alive": bool(a.alive), "x": list(a.x)} for a in arr[: n.value]]


class BruteForce:
    """Linear scan baseline executed by the C engine over a contiguous point array."""

    def __init__(self, points, dim):
        self.n, self.dim = len(points), dim
        self.arr = (Point * max(1, self.n))(*points)

    def nn(self, q, stats=None):
        qa = (C.c_double * 3)(*q); h = Hit()
        st = lib().bf_nn(self.arr, self.n, self.dim, qa, C.byref(h), C.byref(stats) if stats is not None else None)
        return [] if st == GS_ERR_NOTFOUND else (_check(st, "bf_nn") or [(h.id, h.dist2)])

    def knn(self, q, k, stats=None):
        qa = (C.c_double * 3)(*q); out = (Hit * k)(); n = C.c_int(0)
        _check(lib().bf_knn(self.arr, self.n, self.dim, qa, k, out, C.byref(n), C.byref(stats) if stats is not None else None), "bf_knn")
        return [(out[i].id, out[i].dist2) for i in range(n.value)]

    def radius_count(self, q, r, stats=None):
        qa = (C.c_double * 3)(*q); b = ResultBuf(None, 0, 0, 0, 0)
        _check(lib().bf_radius(self.arr, self.n, self.dim, qa, r, C.byref(b), C.byref(stats) if stats is not None else None), "bf_radius")
        return b.total


class Graph:
    """Weighted graph owned by the C engine (adjacency lists + Dijkstra)."""

    def __init__(self, n: int):
        self._g = GraphStruct(); self.n = n
        _check(lib().graph_init(C.byref(self._g), n), "graph_init")

    def add_edge(self, u, v, w, bidirectional=True):
        _check(lib().graph_add_edge(C.byref(self._g), u, v, w, 1 if bidirectional else 0), "graph_add_edge")

    def dijkstra(self, src):
        dist = (C.c_double * self.n)(); prev = (C.c_int32 * self.n)()
        _check(lib().graph_dijkstra(C.byref(self._g), src, dist, prev), "graph_dijkstra")
        return dist, prev

    def close(self):
        lib().graph_free(C.byref(self._g))

    def __del__(self):
        try:
            self.close()
        except Exception:
            pass
