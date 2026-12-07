"""Route-aware search extension: KD-tree candidates (C) + Dijkstra on a road graph (C).

The road network is a SYNTHETIC jittered grid (OpenStreetMap road data is not available offline):
edge cost = great-circle length x a random congestion factor in [1,3]; ~6% of edges are removed
(rivers/barriers). It exists to demonstrate why the geographically nearest POI is not always the
cheapest to reach; it is not a real Bengaluru road network."""
import math
import random

from . import engine_ffi as E


class RoadNet:
    def __init__(self, store, grid=26, seed=7):
        self.store, self.grid = store, grid
        st = store.stats()["bbox"]
        pad = 0.01
        self.s, self.n_, self.w, self.e = st["south"] - pad, st["north"] + pad, st["west"] - pad, st["east"] + pad
        rng = random.Random(seed)
        self.nodes = []                               # (lat, lon)
        for r in range(grid):
            for c in range(grid):
                la = self.s + (self.n_ - self.s) * (r + rng.uniform(-0.25, 0.25)) / (grid - 1)
                lo = self.w + (self.e - self.w) * (c + rng.uniform(-0.25, 0.25)) / (grid - 1)
                self.nodes.append((max(-89.9, min(89.9, la)), lo))
        self.g = E.Graph(grid * grid)
        self.edges = 0
        for r in range(grid):
            for c in range(grid):
                u = r * grid + c
                for dr, dc in ((0, 1), (1, 0)):
                    rr, cc = r + dr, c + dc
                    if rr < grid and cc < grid and rng.random() > 0.06:
                        v = rr * grid + cc
                        km = E.haversine_km(*self.nodes[u], *self.nodes[v])
                        self.g.add_edge(u, v, km * rng.uniform(1.0, 3.0), True); self.edges += 1
        # snapping index: a second KD-tree (2-D projected) over the intersections
        pts = [E.make_point(i, store.project(*self.nodes[i]), 0.0, 0, 1) for i in range(len(self.nodes))]
        self.snap = E.Index(2, pts)

    def snap_node(self, lat, lon):
        q = list(self.store.project(lat, lon)) + [0.0]
        h = self.snap.nn(q)
        return h[0][0]

    def route_aware(self, lat, lon, k, categories, min_rating, open_only, emergency_only):
        st = self.store
        with st.lock:
            flt = st.make_filter(categories, min_rating, open_only, emergency_only)
            q = list(E.geo_xyz(lat, lon))
            ncand = min(max(3 * k, 15), 60)
            cands = st.geo.knn(q, ncand, "box", 0.0, flt)                 # KD-tree: straight-line candidates
            if not cands:
                return {"results": []}
            s = self.snap_node(lat, lon)
            dist, prev = self.g.dijkstra(s)                                # Dijkstra: single source, in C
            q_access = E.haversine_km(lat, lon, *self.nodes[s])
            rows = []
            for rank, (pid, d2) in enumerate(cands):
                p = st.pois[pid]
                c = self.snap_node(p.lat, p.lon)
                route = q_access + dist[c] + E.haversine_km(p.lat, p.lon, *self.nodes[c]) if dist[c] != math.inf else math.inf
                rows.append({"id": pid, "name": p.name, "category": p.category, "lat": p.lat, "lon": p.lon,
                             "straight_km": E.haversine_km(lat, lon, p.lat, p.lon), "route_cost": None if route == math.inf else route,
                             "straight_rank": rank + 1, "_c": c})
            reach = [r for r in rows if r["route_cost"] is not None]
            reach.sort(key=lambda r: r["route_cost"])
            for i, r in enumerate(reach): r["route_rank"] = i + 1
            unreachable = [r for r in rows if r["route_cost"] is None]
            for r in unreachable: r["route_rank"] = None
            best = reach[0] if reach else None
            path = []
            if best:                                                     # reconstruct the polyline from Dijkstra's predecessor tree
                v = best["_c"]
                while v != -1:
                    path.append(self.nodes[v]); v = prev[v]
                path.reverse()
                path = [(lat, lon)] + path + [(best["lat"], best["lon"])]
            for r in rows: r.pop("_c", None)
            top = reach[:k] + unreachable[: max(0, k - len(reach))]
            nearest = rows[0]
            return {"results": top, "nearest_by_distance": nearest, "best_by_route": best,
                    "route_changes_winner": bool(best and best["id"] != nearest["id"]),
                    "path": path, "candidates_considered": len(rows), "road_graph": {"nodes": len(self.nodes), "edges": self.edges,
                    "kind": "synthetic grid (not real road data)"}}
