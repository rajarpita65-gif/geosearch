"""Regenerates every chart in the report from data/bench_results/bench_results.csv (real measurements only)."""
import csv, sys
from pathlib import Path
import matplotlib; matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, FancyArrowPatch, Polygon

ROOT = Path(__file__).resolve().parents[1]; OUT = ROOT / "docs" / "diagrams"; OUT.mkdir(exist_ok=True, parents=True)
rows = list(csv.DictReader(open(ROOT / "data/bench_results/bench_results.csv")))
C = {"bruteforce": "#6b7280", "kd_plane": "#4f46e5", "kd_box": "#059669"}
L = {"bruteforce": "Brute force", "kd_plane": "KD-tree (plane pruning)", "kd_box": "KD-tree (box pruning)"}
plt.rcParams.update({"font.family": "serif", "font.size": 10, "axes.spines.top": False, "axes.spines.right": False, "axes.grid": True, "grid.alpha": .3})

def sc(dist, dim, q, m):
    r = [x for x in rows if x["experiment"] == "scaling" and x["distribution"] == dist and x["dim"] == str(dim) and x["query"] == q and x["method"] == m]
    r.sort(key=lambda x: int(x["n"])); return [int(x["n"]) for x in r], r

# 1/2 scaling: latency and nodes, uniform 3-D kNN(10)
for key, col, ylabel, fn, title in (("lat", "lat_median_us", "Median query latency (µs)", "fig_scaling_latency.png", "kNN (k=10), uniform 3-D"),
                                    ("nodes", "nodes_visited_avg", "Points examined per query", "fig_scaling_nodes.png", "kNN (k=10), uniform 3-D")):
    fig, ax = plt.subplots(figsize=(6.2, 3.8))
    for m in C:
        n, r = sc("uniform", 3, "knn10", m); ax.plot(n, [float(x[col]) for x in r], "o-", color=C[m], label=L[m], lw=1.8, ms=4)
    ax.set_xscale("log"); ax.set_yscale("log"); ax.set_xlabel("Dataset size n"); ax.set_ylabel(ylabel); ax.set_title(title); ax.legend(frameon=False)
    fig.tight_layout(); fig.savefig(OUT / fn, dpi=200); plt.close(fig)

# 3 query types at n=100k, uniform vs clustered (3-D), speed-up of kd_box over brute force
fig, ax = plt.subplots(figsize=(6.2, 3.6)); qs = ["nn", "knn10", "radius", "range"]; w = .38
for j, dist in enumerate(("uniform", "clustered")):
    sp = []
    for q in qs:
        b = [x for x in rows if x["experiment"] == "scaling" and x["distribution"] == dist and x["dim"] == "3" and x["n"] == "100000" and x["query"] == q and x["method"] == "bruteforce"][0]
        k = [x for x in rows if x["experiment"] == "scaling" and x["distribution"] == dist and x["dim"] == "3" and x["n"] == "100000" and x["query"] == q and x["method"] == "kd_box"][0]
        sp.append(float(b["lat_median_us"]) / float(k["lat_median_us"]))
    bars = ax.bar([i + (j - .5) * w for i in range(4)], sp, w, label=dist, color=["#4f46e5", "#f59e0b"][j])
    for bb, s in zip(bars, sp): ax.text(bb.get_x() + bb.get_width() / 2, s, f"{s:.0f}×", ha="center", va="bottom", fontsize=8)
ax.set_xticks(range(4)); ax.set_xticklabels(["NN", "kNN (k=10)", "Radius", "Range"]); ax.set_ylabel("Speed-up over brute force"); ax.set_title("3-D, n = 100,000 (median latency ratio)"); ax.legend(frameon=False)
fig.tight_layout(); fig.savefig(OUT / "fig_speedup.png", dpi=200); plt.close(fig)

# 4 approximate search
ap = [x for x in rows if x["experiment"] == "approx"]
fig, (a, b) = plt.subplots(1, 2, figsize=(7, 3.3)); e = [float(x["param"].split("=")[1]) if "=" in x["param"] else float(x["param"]) for x in ap]
a.plot(e, [float(x["accuracy_pct"]) for x in ap], "o-", color="#4f46e5"); a.set_xlabel("ε"); a.set_ylabel("Exact-neighbour recall (%)"); a.set_ylim(60, 101)
b.plot(e, [float(x["nodes_visited_avg"]) for x in ap], "o-", color="#059669"); b.set_xlabel("ε"); b.set_ylabel("Points examined per query"); b.set_ylim(0)
fig.suptitle("Approximate kNN, n = 100,000, 3-D", fontsize=10); fig.tight_layout(); fig.savefig(OUT / "fig_approx.png", dpi=200); plt.close(fig)

# 5 dynamic: tree height after inserts
dy = {x["method"]: x for x in rows if x["experiment"] == "dynamic"}
def ex(x, key): return float([t.split("=")[1] for t in x["extra"].split(";") if t.startswith(key + "=")][0])
labels = ["Static\nbalanced build", "Incremental\nrandom order", "Incremental\nsorted order", "After 300k\nupdates"]
hs = [ex(dy["static_balanced"], "height"), ex(dy["dynamic_inserts_random_order"], "height"), ex(dy["dynamic_inserts_sorted_order"], "height"), ex(dy["dynamic_after_churn"], "height")]
fig, ax = plt.subplots(figsize=(6.2, 3.4)); bars = ax.bar(labels, hs, color=["#6b7280", "#4f46e5", "#4f46e5", "#059669"])
for bb, h in zip(bars, hs): ax.text(bb.get_x() + bb.get_width() / 2, h, f"{h:.0f}", ha="center", va="bottom")
ax.axhline(ex(dy["dynamic_inserts_sorted_order"], "naive_bst_height"), color="#dc2626", ls="--"); ax.set_yscale("log")
ax.text(3.45, ex(dy["dynamic_inserts_sorted_order"], "naive_bst_height") * .6, "height of an unbalanced BST\non the same sorted input: 100,000", ha="right", color="#dc2626", fontsize=8)
ax.set_ylabel("Tree height (log scale)"); ax.set_title("Height with scapegoat-style rebuilding (n = 100,000, 2-D)"); ax.set_ylim(5, 3e5)
fig.tight_layout(); fig.savefig(OUT / "fig_dynamic.png", dpi=200); plt.close(fig)

# ---- diagrams
def box(ax, x, y, w, h, t, fc="#eef2ff", ec="#4f46e5", fs=8.5):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.02,rounding_size=0.08", fc=fc, ec=ec, lw=1.3)); ax.text(x + w / 2, y + h / 2, t, ha="center", va="center", fontsize=fs)
def arrow(ax, p, q, t=None):
    ax.add_patch(FancyArrowPatch(p, q, arrowstyle="-|>", mutation_scale=11, color="#374151", lw=1.1))
    if t: ax.text((p[0] + q[0]) / 2 + .05, (p[1] + q[1]) / 2 + .05, t, fontsize=7.5, color="#374151")

fig, ax = plt.subplots(figsize=(7.4, 5.2)); ax.set_xlim(0, 10); ax.set_ylim(0, 7.2); ax.axis("off")
box(ax, 2.7, 6.3, 4.6, .7, "React + TypeScript + Tailwind frontend\nLeaflet map · Recharts · SVG KD-tree visualiser", "#fef3c7", "#d97706")
box(ax, 2.7, 4.7, 4.6, .9, "FastAPI backend (Python)\nvalidation · unit conversion · JSON · dataset store\nroute-aware orchestration", "#e0f2fe", "#0284c7")
box(ax, 2.7, 3.35, 4.6, .8, "ctypes bridge (engine_ffi.py)\nstructs mirror the C ABI", "#f3f4f6", "#6b7280")
box(ax, .3, .2, 9.4, 2.6, "", "#ecfdf5", "#059669")
ax.text(5, 2.55, "C11 engine  —  libgeosearch.so  (independently compilable, no Python dependency)", ha="center", fontsize=9, weight="bold")
for i, t in enumerate(["KD-tree\nbuild · insert · delete\nscapegoat rebuild", "Search\nNN · kNN · radius\nrange · approx · ranked", "Hash table\nid → node slot", "Max-heap\nintroselect", "Graph\nDijkstra · A*", "Brute force\nbaseline"]):
    box(ax, .5 + i * 1.55, .45, 1.4, 1.7, t, "#ffffff", "#059669", 7.3)
arrow(ax, (5, 6.3), (5, 5.6), "HTTP / JSON"); arrow(ax, (5, 4.7), (5, 4.15)); arrow(ax, (5, 3.35), (5, 2.8), "C calls")
ax.text(9.7, 4.9, "CSV / JSON\nimport", fontsize=8, ha="right"); ax.text(.3, 4.9, "bench.c →\nCSV results", fontsize=8)
fig.tight_layout(); fig.savefig(OUT / "fig_architecture.png", dpi=200); plt.close(fig)

fig, ax = plt.subplots(figsize=(6.6, 6.6)); ax.set_xlim(0, 11); ax.set_ylim(0, 10.6); ax.axis("off")
def dia(x, y, t, w=3.8, h=1.3):
    ax.add_patch(Polygon([(x, y + h / 2), (x + w / 2, y + h), (x + w, y + h / 2), (x + w / 2, y)], fc="#fef3c7", ec="#d97706", lw=1.2)); ax.text(x + w / 2, y + h / 2, t, ha="center", va="center", fontsize=7.6)
box(ax, 3.6, 9.8, 3.8, .6, "Start: query q, k; node = root", "#e5e7eb", "#6b7280")
dia(3.6, 8.2, "node is empty?", 3.8, 1.2); box(ax, 8.0, 8.3, 2.8, 1.0, "Return to caller", "#e5e7eb", "#6b7280")
box(ax, 3.6, 6.7, 3.8, .85, "Visit node: d² = dist²(q, p)\nif it passes the filter, offer to heap")
box(ax, 3.6, 5.5, 3.8, .75, "near = side of the splitting plane\ncontaining q;  far = other side")
box(ax, 3.6, 4.4, 3.8, .6, "Search near subtree (recursive call)")
dia(3.4, 2.7, "lower bound of far side\n× (1+ε)² ≥ heap bound?", 4.2, 1.4); box(ax, 8.2, 3.05, 2.6, .85, "Prune far subtree\n(count + trace event)", "#fee2e2", "#dc2626")
box(ax, 3.6, 1.2, 3.8, .6, "Search far subtree (recursive call)"); box(ax, 3.6, .1, 3.8, .6, "Return heap sorted by distance", "#d1fae5", "#059669")
for a_, b_ in (((5.5, 9.8), (5.5, 9.4)), ((5.5, 8.2), (5.5, 7.55)), ((5.5, 6.7), (5.5, 6.25)), ((5.5, 5.5), (5.5, 5.0)), ((5.5, 4.4), (5.5, 4.1)), ((5.5, 2.7), (5.5, 1.8)), ((5.5, 1.2), (5.5, .7))): arrow(ax, a_, b_)
arrow(ax, (7.4, 8.8), (8.0, 8.8)); ax.text(7.5, 8.95, "yes", fontsize=7.5); ax.text(5.6, 7.75, "no", fontsize=7.5)
arrow(ax, (7.6, 3.4), (8.2, 3.4)); ax.text(7.65, 3.55, "yes", fontsize=7.5); ax.text(5.6, 2.2, "no", fontsize=7.5)
ax.annotate("", xy=(9.5, 3.05), xytext=(9.5, .4), arrowprops=dict(arrowstyle="-", color="#374151", lw=1.1)); arrow(ax, (9.5, .4), (7.4, .4)); ax.text(9.6, 1.6, "skip far side", fontsize=7.5)
fig.tight_layout(); fig.savefig(OUT / "fig_flow_knn.png", dpi=200); plt.close(fig)

# KD-tree illustration (tiny worked example, computed from the public example in CLRS-style 2-D points)
fig, (a, b) = plt.subplots(1, 2, figsize=(7.2, 3.4)); P = [(2, 3), (5, 4), (9, 6), (4, 7), (8, 1), (7, 2)]
def build(pts, d, x0, x1, y0, y1, depth=0):
    if not pts: return
    pts = sorted(pts, key=lambda p: p[d]); m = len(pts) // 2; p = pts[m]
    if d == 0: a.plot([p[0], p[0]], [y0, y1], color="#4f46e5", lw=1)
    else: a.plot([x0, x1], [p[1], p[1]], color="#059669", lw=1)
    a.plot(*p, "ko", ms=4); a.text(p[0] + .12, p[1] + .12, f"{p}", fontsize=7)
    if d == 0: build(pts[:m], 1, x0, p[0], y0, y1); build(pts[m + 1:], 1, p[0], x1, y0, y1)
    else: build(pts[:m], 0, x0, x1, y0, p[1]); build(pts[m + 1:], 0, x0, x1, p[1], y1)
build(P, 0, 0, 10, 0, 8); a.set_xlim(0, 10); a.set_ylim(0, 8); a.set_title("Space partition (median splits)", fontsize=9); a.grid(False)
b.axis("off"); b.set_xlim(0, 10); b.set_ylim(0, 6)
def node(x, y, t): b.add_patch(FancyBboxPatch((x - .75, y - .3), 1.5, .6, boxstyle="round,pad=0.02", fc="#eef2ff", ec="#4f46e5")); b.text(x, y, t, ha="center", va="center", fontsize=7.5)
node(5, 5.2, "(7,2) x"); node(2.6, 3.6, "(5,4) y"); node(7.4, 3.6, "(9,6) y"); node(1.3, 2, "(2,3) x"); node(3.9, 2, "(4,7) x"); node(8.7, 2, "(8,1) x")
for p, q in (((5, 4.9), (2.6, 3.9)), ((5, 4.9), (7.4, 3.9)), ((2.6, 3.3), (1.3, 2.3)), ((2.6, 3.3), (3.9, 2.3)), ((7.4, 3.3), (8.7, 2.3))): b.plot([p[0], q[0]], [p[1], q[1]], color="#6b7280", lw=1)
b.set_title("Resulting KD-tree (left ≤ split ≤ right)", fontsize=9); fig.tight_layout(); fig.savefig(OUT / "fig_kdtree_example.png", dpi=200); plt.close(fig)
print("figures written:", sorted(p.name for p in OUT.glob("*.png")))
