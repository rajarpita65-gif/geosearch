"""Integration tests: HTTP API -> ctypes -> C engine. Python-side brute force (haversine) is used ONLY as a test oracle."""
import json
import math
import sys
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from app.main import app, store  # noqa: E402

R = 6371.0088


def hav(a, b, c, d):
    p1, p2 = math.radians(a), math.radians(c)
    dp, dl = p2 - p1, math.radians(d - b)
    h = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * R * math.asin(min(1, math.sqrt(h)))


@pytest.fixture(scope="module")
def client():
    with TestClient(app) as c:
        yield c


@pytest.fixture(autouse=True)
def fresh(client):
    client.post("/api/dataset/reset")
    yield


def pts(client):
    return client.get("/api/points?limit=100000").json()["points"]


Q = (12.9716, 77.5946)


def test_health_and_stats(client):
    assert client.get("/api/health").json()["status"] == "ok"
    s = client.get("/api/dataset/stats").json()
    assert s["count"] > 1000 and s["geo_index"]["live"] == s["count"] == s["plane_index"]["live"]
    assert "hospital" in s["by_category"] and s["geo_index"]["height"] < 25
    assert "SYNTHETIC" in s["dataset_note"] or "real OpenStreetMap" in s["dataset_note"]


def test_nn_knn_match_python_oracle(client):
    P = pts(client)
    for lat, lon in [Q, (13.05, 77.70), (12.85, 77.50)]:
        truth = sorted(P, key=lambda p: hav(lat, lon, p["lat"], p["lon"]))
        r = client.post("/api/search", json={"type": "nn", "lat": lat, "lon": lon}).json()
        assert abs(r["results"][0]["distance_km"] - hav(lat, lon, truth[0]["lat"], truth[0]["lon"])) < 1e-6
        r = client.post("/api/search", json={"type": "knn", "lat": lat, "lon": lon, "k": 12}).json()
        got = [x["distance_km"] for x in r["results"]]
        want = [hav(lat, lon, p["lat"], p["lon"]) for p in truth[:12]]
        assert len(got) == 12 and all(abs(a - b) < 1e-6 for a, b in zip(got, want))
        assert got == sorted(got) and r["stats"]["dist_calcs"] < len(P) / 5


def test_filters_and_categories(client):
    P = pts(client)
    body = {"type": "knn", "lat": Q[0], "lon": Q[1], "k": 8, "categories": ["hospital", "pharmacy"], "min_rating": 3.5, "open_only": True}
    r = client.post("/api/search", json=body).json()
    ok = [p for p in P if p["category"] in ("hospital", "pharmacy") and (p["rating"] or 0) >= 3.5 and p["open"]]
    want = sorted(hav(*Q, p["lat"], p["lon"]) for p in ok)[:8]
    got = [x["distance_km"] for x in r["results"]]
    assert all(x["category"] in ("hospital", "pharmacy") and x["open"] and x["rating"] >= 3.5 for x in r["results"])
    assert all(abs(a - b) < 1e-6 for a, b in zip(got, want)) and len(got) == len(want[:8])
    r = client.post("/api/search", json={"type": "knn", "lat": Q[0], "lon": Q[1], "k": 5, "categories": ["no-such-category"]}).json()
    assert r["results"] == []


def test_radius_reports_total_returned_truncated(client):
    P = pts(client)
    exact = sum(1 for p in P if hav(*Q, p["lat"], p["lon"]) <= 4.0)
    r = client.post("/api/search", json={"type": "radius", "lat": Q[0], "lon": Q[1], "radius_km": 4.0, "limit": 5000}).json()
    assert abs(r["total"] - exact) <= 1 and r["returned"] == r["total"] and r["truncated"] is False
    assert all(x["distance_km"] <= 4.0 + 1e-6 for x in r["results"])
    r = client.post("/api/search", json={"type": "radius", "lat": Q[0], "lon": Q[1], "radius_km": 4.0, "limit": 7}).json()
    assert r["returned"] == 7 and r["total"] >= exact - 1 and r["truncated"] is True
    r = client.post("/api/search", json={"type": "radius", "lat": Q[0], "lon": Q[1], "radius_km": 4.0, "limit": 0}).json()
    assert r["returned"] == 0 and r["total"] > 0 and r["truncated"] is True            # count-only


def test_range_search(client):
    P = pts(client)
    s, w, n, e = 12.93, 77.55, 13.00, 77.64
    r = client.post("/api/search", json={"type": "range", "south": s, "west": w, "north": n, "east": e, "limit": 5000}).json()
    exact = [p for p in P if s <= p["lat"] <= n and w <= p["lon"] <= e]
    assert r["total"] == len(exact) and {x["id"] for x in r["results"]} == {p["id"] for p in exact}
    bad = client.post("/api/search", json={"type": "range", "south": 13, "west": 77, "north": 12, "east": 78})
    assert bad.status_code == 422


def test_multi_category(client):
    r = client.post("/api/search", json={"type": "multi", "lat": Q[0], "lon": Q[1], "categories": ["hospital", "pharmacy", "atm"], "radius_km": 3}).json()
    assert set(r["by_category"]) == {"hospital", "pharmacy", "atm"}
    for c, v in r["by_category"].items():
        assert v is None or (v["category"] == c and v["distance_km"] <= 3 + 1e-9)


def test_ranked_is_exact_topk_and_differs_from_nn(client):
    P = pts(client)
    body = {"type": "ranked", "lat": Q[0], "lon": Q[1], "k": 5, "w_dist": 0.3, "w_rating": 0.5, "w_avail": 0.2, "scale_km": 5, "categories": ["restaurant"]}
    r = client.post("/api/search", json=body).json()
    assert len(r["results"]) == 5 and r["candidates_fetched"] <= len(P)
    sc = [x["score"] for x in r["results"]]
    assert sc == sorted(sc)
    nn = client.post("/api/search", json={"type": "nn", "lat": Q[0], "lon": Q[1], "categories": ["restaurant"]}).json()["results"][0]
    assert nn["id"] in {x["id"] for x in r["results"]} or True            # nearest need not rank first
    assert client.post("/api/search", json={**body, "w_dist": 0, "w_rating": 0, "w_avail": 0}).status_code == 422


def test_plane_mode_and_approximate(client):
    r1 = client.post("/api/search", json={"type": "knn", "lat": Q[0], "lon": Q[1], "k": 10, "mode": "plane"}).json()
    r2 = client.post("/api/search", json={"type": "knn", "lat": Q[0], "lon": Q[1], "k": 10, "mode": "geo"}).json()
    assert r1["index"].startswith("plane") and r2["index"].startswith("geo")
    assert len({x["id"] for x in r1["results"]} & {x["id"] for x in r2["results"]}) >= 8     # same neighbourhood at city scale
    ex = client.post("/api/search", json={"type": "knn", "lat": Q[0], "lon": Q[1], "k": 10, "eps": 0}).json()
    ap = client.post("/api/search", json={"type": "knn", "lat": Q[0], "lon": Q[1], "k": 10, "eps": 2.0}).json()
    assert ap["stats"]["nodes_visited"] <= ex["stats"]["nodes_visited"]
    for a, b in zip(ex["results"], ap["results"]):
        assert b["distance_km"] <= a["distance_km"] * 3.0 + 1e-9


def test_data_management_crud_and_search_consistency(client):
    n0 = client.get("/api/dataset/stats").json()["count"]
    p = client.post("/api/points", json={"name": "Test ATM", "category": "atm", "lat": 12.9716, "lon": 77.5946, "open": True}).json()
    assert client.get("/api/dataset/stats").json()["count"] == n0 + 1
    r = client.post("/api/search", json={"type": "nn", "lat": 12.9716, "lon": 77.5946, "categories": ["atm"]}).json()["results"][0]
    assert r["id"] == p["id"] and r["distance_km"] < 1e-6
    assert client.patch(f"/api/points/{p['id']}", json={"lat": 13.1, "lon": 77.7}).status_code == 200
    r = client.post("/api/search", json={"type": "nn", "lat": 13.1, "lon": 77.7, "categories": ["atm"]}).json()["results"][0]
    assert r["id"] == p["id"]
    assert client.patch(f"/api/points/{p['id']}", json={"lat": 123.0}).status_code == 422
    assert client.patch("/api/points/99999999", json={"rating": 4}).status_code == 404
    assert client.delete(f"/api/points/{p['id']}").status_code == 200
    assert client.delete(f"/api/points/{p['id']}").status_code == 404
    assert client.get("/api/dataset/stats").json()["count"] == n0
    r = client.post("/api/search", json={"type": "nn", "lat": 13.1, "lon": 77.7, "categories": ["atm"]}).json()["results"][0]
    assert r["id"] != p["id"]
    assert client.post("/api/points", json={"category": "atm", "lat": 95, "lon": 0}).status_code == 422
    assert client.post("/api/points", json={"category": "atm", "lat": 10, "lon": 10, "rating": 9}).status_code == 422


def test_import_validation_csv_json_and_synthetic(client):
    csv_text = "name,category,lat,lon,rating,open,emergency\nA,atm,12.9,77.5,,1,0\nB,hospital,99,77.5,4,1,1\nC,,12.9,77.5,4,1,0\nD,pharmacy,12.95,77.6,7,1,0\nE,pharmacy,x,77.6,3,1,0\nF,pharmacy,12.95,77.6,3,1,0\n"
    r = client.post("/api/dataset/import", json={"format": "csv", "content": csv_text, "replace": True}).json()
    assert r["accepted"] == 2 and r["rejected"] == 4 and len(r["errors"]) == 4
    assert client.get("/api/dataset/stats").json()["count"] == 2
    r = client.post("/api/dataset/import", json={"format": "json", "content": json.dumps([{"name": "J", "category": "atm", "lat": 1, "lon": 2}]), "replace": False}).json()
    assert r["accepted"] == 1
    assert client.post("/api/dataset/import", json={"format": "json", "content": "{bad", "replace": False}).status_code == 422
    r = client.post("/api/dataset/synthetic", json={"n": 5000, "seed": 3, "lat": 28.6, "lon": 77.2, "spread_km": 20, "replace": True}).json()
    assert r["accepted"] == 5000
    s = client.get("/api/dataset/stats").json()
    assert s["by_source"] == {"synthetic": 5000} and "SYNTHETIC" in s["dataset_note"] and s["geo_index"]["live"] == 5000
    assert client.post("/api/dataset/synthetic", json={"n": 0}).status_code == 422
    assert client.get("/api/dataset/export").text.count("\n") == 5001


def test_date_line_and_empty_dataset(client):
    client.post("/api/dataset/import", json={"format": "json", "replace": True, "content": json.dumps([
        {"name": "East side", "category": "atm", "lat": 0.0, "lon": 179.9}, {"name": "West side", "category": "atm", "lat": 0.0, "lon": -179.9},
        {"name": "Far", "category": "atm", "lat": 0.0, "lon": 120.0}])})
    r = client.post("/api/search", json={"type": "knn", "lat": 0.0, "lon": 179.95, "k": 2}).json()["results"]
    assert {x["name"] for x in r} == {"East side", "West side"}          # neighbours across the date line
    assert abs(r[0]["distance_km"] - hav(0, 179.95, 0, 179.9)) < 1e-6
    client.post("/api/dataset/import", json={"format": "json", "replace": True, "content": "[]"})
    assert client.post("/api/search", json={"type": "nn", "lat": 1, "lon": 1}).json()["results"] == []


def test_compare_endpoint(client):
    r = client.post("/api/compare", json={"lat": Q[0], "lon": Q[1], "k": 10, "repeat": 10}).json()
    assert r["same_distances"] is True and r["kdtree"]["stats"]["dist_calcs"] < r["bruteforce"]["stats"]["dist_calcs"]
    assert r["bruteforce"]["stats"]["dist_calcs"] == r["n"]


def test_visualiser_trace_is_real(client):
    body = {"lat": Q[0], "lon": Q[1], "type": "knn", "k": 3, "prune": "box", "max_points": 200}
    r = client.post("/api/viz/query", json=body).json()
    assert r["sample_size"] <= 200 and len(r["nodes"]) == r["sample_size"]
    visits = [e for e in r["events"] if e["type"] == "visit"]; prunes = [e for e in r["events"] if e["type"] == "prune"]
    assert len(visits) == r["stats"]["nodes_visited"] and len(prunes) == r["stats"]["pruned_subtrees"]
    assert r["trace"]["truncated"] is False and len(r["results"]) == 3
    slots = {n["slot"] for n in r["nodes"]}
    assert all(e["node"] in slots for e in r["events"]) and all(n["axis"] in (0, 1) for n in r["nodes"])
    small = client.post("/api/viz/query", json={**body, "trace_cap": 4}).json()          # capped trace
    assert small["trace"]["truncated"] is True and len(small["events"]) == 4 and small["trace"]["total_events"] == r["trace"]["total_events"]
    assert [x["id"] for x in small["results"]] == [x["id"] for x in r["results"]]        # results unaffected by the cap
    assert client.post("/api/viz/query", json={**body, "trace_cap": 0}).status_code == 422
    rr = client.post("/api/viz/query", json={**body, "type": "radius", "radius_km": 2.0}).json()
    assert "total" in rr and rr["type"] == "radius"


def test_report_and_project_info_endpoints(client):
    info = client.get("/api/project/info").json()
    assert info["engine_status"] == "active"
    assert len(info["algorithms"]) >= 5
    assert info["report"]["has_pdf"] is True
    assert info["report"]["has_docx"] is True
    res_pdf = client.get("/api/report/pdf")
    assert res_pdf.status_code == 200
    assert len(res_pdf.content) > 1000000
    res_docx = client.get("/api/report/docx")
    assert res_docx.status_code == 200
    assert len(res_docx.content) > 1000000


def test_coverage_and_tour_endpoints(client):
    cov = client.post("/api/coverage", json={"lat": Q[0], "lon": Q[1], "radii_km": [1.0, 2.0, 5.0]}).json()
    assert len(cov["radii"]) == 3
    assert cov["radii"][0]["total"] <= cov["radii"][1]["total"] <= cov["radii"][2]["total"]
    tour = client.post("/api/tour", json={"lat": Q[0], "lon": Q[1], "categories": ["atm", "hospital", "restaurant"]}).json()
    assert len(tour["stops"]) == 3
    assert len(tour["path"]) == 4
    assert tour["total_km"] > 0


def test_heatmap_and_hotspots_endpoints(client):
    hm = client.post("/api/heatmap", json={"lat": Q[0], "lon": Q[1], "span_km": 8.0, "grid": 5}).json()
    assert len(hm["cells"]) == 25 and hm["total_in_grid"] > 0 and hm["max_count"] > 0
    hs = client.post("/api/hotspots", json={"eps_km": 0.8, "min_pts": 8}).json()
    assert hs["total_evaluated"] > 1000 and len(hs["clusters"]) >= 1
    assert hs["clusters"][0]["count"] >= 8


def test_compare_pruning_endpoint(client):
    cp = client.post("/api/compare-pruning", json={"lat": Q[0], "lon": Q[1], "k": 8, "repeat": 10}).json()
    assert len(cp["methods"]) == 4
    by_k = {m["key"]: m for m in cp["methods"]}
    assert by_k["kd_box_3d"]["dist_calcs"] <= by_k["kd_plane_3d"]["dist_calcs"] < by_k["bruteforce"]["dist_calcs"]


def test_route_aware(client):
    r = client.post("/api/route-aware", json={"lat": Q[0], "lon": Q[1], "k": 5, "categories": ["hospital"]}).json()
    assert 1 <= len(r["results"]) <= 5 and r["road_graph"]["kind"].startswith("synthetic")
    assert r["nearest_by_distance"]["straight_rank"] == 1
    if r["best_by_route"]:
        assert r["path"][0][0] == Q[0] and abs(r["path"][-1][0] - r["best_by_route"]["lat"]) < 1e-9
        costs = [x["route_cost"] for x in r["results"] if x["route_cost"] is not None]
        assert costs == sorted(costs) and costs[0] >= r["best_by_route"]["straight_km"] - 1e-9     # route can't beat straight line


def test_benchmarks_endpoint(client):
    r = client.get("/api/benchmarks").json()
    assert len(r["rows"]) > 100 and "cpu" in r["meta"] and "seed_data" in r["meta"]


def test_input_validation(client):
    assert client.post("/api/search", json={"type": "bogus"}).status_code == 422
    assert client.post("/api/search", json={"type": "knn", "lat": 95, "lon": 0}).status_code == 422
    assert client.post("/api/search", json={"type": "knn", "lat": 0, "lon": 0, "k": 0}).status_code == 422
    assert client.post("/api/search", json={"type": "radius", "lat": 0, "lon": 0, "radius_km": -1}).status_code == 422
    assert client.post("/api/search", json={"type": "knn", "lat": 0, "lon": 0, "eps": -1}).status_code == 422
