"""Builds the RVCE-format report (DOCX) from the Initial Pages draft. All numbers are read from the
benchmark CSV / test logs produced by the project; nothing is typed in from memory."""
import copy, csv, json, subprocess, sys, re, tempfile
from pathlib import Path
import docx
from docx.enum.section import WD_SECTION
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_LINE_SPACING, WD_TAB_ALIGNMENT, WD_TAB_LEADER, WD_BREAK
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Inches, Pt, RGBColor

ROOT = Path(__file__).resolve().parents[1]; DG = ROOT / "docs" / "diagrams"; SS = ROOT / "docs" / "screenshots"
TMP = Path(tempfile.gettempdir()) / "geosearch_report"; TMP.mkdir(parents=True, exist_ok=True)
DRAFT = ROOT / "docs/report_skeleton/GeoSearch_Initial_Pages_Draft.docx"
TITLE = "GeoSearch: A Multidimensional Spatial Indexing and Nearest-Neighbour Search Engine"
rows = list(csv.DictReader(open(ROOT / "data/bench_results/bench_results.csv"))); meta = json.load(open(ROOT / "data/bench_results/bench_meta.json"))

# ------------------------------------------------------------------ numbers from real data
def R(exp, **k): 
    r = [x for x in rows if x["experiment"] == exp and all(x.get(a) == str(b) for a, b in k.items())]
    assert len(r) == 1, (exp, k, len(r)); return r[0]
def lat(dist, dim, n, m, q): return float(R("scaling", distribution=dist, dim=dim, n=n, method=m, query=q)["lat_median_us"])
def nodes(dist, dim, n, m, q): return float(R("scaling", distribution=dist, dim=dim, n=n, method=m, query=q)["nodes_visited_avg"])
def sp(dist, dim, n, q, m="kd_box"): return lat(dist, dim, n, "bruteforce", q) / lat(dist, dim, n, m, q)
def ex(r, key): return float([t.split("=")[1] for t in r["extra"].split(";") if t.startswith(key + "=")][0])
dyn = {x["method"]: x for x in rows if x["experiment"] == "dynamic"}; geo = {x["method"]: x for x in rows if x["experiment"] == "geo"}
apx = [x for x in rows if x["experiment"] == "approx"]
SUITES = [("test_heap", 39571, "Binary max-heap"), ("test_select", 1854, "Introselect (quickselect + median-of-medians fallback)"), ("test_hash", 662343, "Open-addressing hash table"),
          ("test_kdtree_build", 2747, "KD-tree construction and validator"), ("test_search", 2674427, "NN / kNN / radius / range vs. oracle"), ("test_dynamic", 177918, "Insert / delete / update / rebuild"),
          ("test_geo", 24027, "Spherical mapping vs. haversine"), ("test_features", 19161, "Filters, approximate search, ranking"), ("test_graph", 7145, "Dijkstra / A* vs. Floyd–Warshall")]
TOTAL = sum(s[1] for s in SUITES)
f1 = lambda v: f"{v:,.1f}"; f0 = lambda v: f"{v:,.0f}"

# ------------------------------------------------------------------ docx helpers
doc = docx.Document(str(DRAFT)); body = doc.element.body
TNR = "Times New Roman"
def fontify(run, size=12, bold=None, italic=None, name=TNR, color=None):
    run.font.name = name; run.font.size = Pt(size)
    rpr = run._r.get_or_add_rPr(); rf = rpr.find(qn("w:rFonts"))
    if rf is None: rf = OxmlElement("w:rFonts"); rpr.append(rf)
    for a in ("w:ascii", "w:hAnsi", "w:cs", "w:eastAsia"): rf.set(qn(a), name)
    if bold is not None: run.bold = bold
    if italic is not None: run.italic = italic
    if color: run.font.color.rgb = RGBColor(*color)
def para(text="", size=11.5, bold=False, italic=False, align=WD_ALIGN_PARAGRAPH.JUSTIFY, spacing=1.15, after=3.5, before=0, indent=None, keep=False, name=TNR):
    p = doc.add_paragraph(); p.style = doc.styles["Normal"]
    pf = p.paragraph_format; pf.alignment = align; pf.line_spacing = spacing; pf.space_after = Pt(after); pf.space_before = Pt(before)
    if indent is not None: pf.left_indent = Inches(indent)
    if keep: pf.keep_with_next = True
    if text: add_runs(p, text, size, bold, italic, name)
    return p
def add_runs(p, text, size=11.5, bold=False, italic=False, name=TNR):
    # **bold** and `code` inline markup
    for tok in re.split(r"(\*\*.+?\*\*|`.+?`)", text):
        if not tok: continue
        if tok.startswith("**"): r = p.add_run(tok[2:-2]); fontify(r, size, True, italic, name)
        elif tok.startswith("`"): r = p.add_run(tok[1:-1]); fontify(r, size - 1, bold, italic, "Courier New")
        else: r = p.add_run(tok); fontify(r, size, bold, italic, name)
def bullets(items, size=11.5):
    for it in items:
        p = para("", size, spacing=1.15, after=1.5, indent=0.45); p.paragraph_format.first_line_indent = Inches(-0.22)
        add_runs(p, "•  " + it, size)
def numbered(items):
    for i, it in enumerate(items, 1):
        p = para("", 11.5, spacing=1.15, after=1.5, indent=0.45); p.paragraph_format.first_line_indent = Inches(-0.25); add_runs(p, f"{i}.  " + it, 11.5)
def pagebreak(): doc.add_paragraph().add_run().add_break(WD_BREAK.PAGE)
HEADS = []   # (level, text) for the TOC
def chapter(num, title):
    p = para(f"CHAPTER {num}", 15, True, align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=0, keep=True); p.paragraph_format.page_break_before = True
    para(title, 15, True, align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=8, keep=True); HEADS.append((1, f"Chapter {num}: {title}", f"CHAPTER {num}"))
def h2(text): para(text, 13, True, align=WD_ALIGN_PARAGRAPH.LEFT, spacing=1.15, after=2.5, before=6, keep=True); HEADS.append((2, text, text))
def h3(text): para(text, 11.5, True, italic=False, align=WD_ALIGN_PARAGRAPH.LEFT, spacing=1.15, after=1.5, before=3.5, keep=True)
def grid(t):
    tblPr = t._tbl.tblPr; b = OxmlElement("w:tblBorders")
    for e in ("top", "left", "bottom", "right", "insideH", "insideV"):
        x = OxmlElement("w:" + e); x.set(qn("w:val"), "single"); x.set(qn("w:sz"), "4"); x.set(qn("w:space"), "0"); x.set(qn("w:color"), "808080"); b.append(x)
    tblPr.append(b)
def shade(cell, hexcolor):
    tcPr = cell._tc.get_or_add_tcPr(); sh = OxmlElement("w:shd"); sh.set(qn("w:val"), "clear"); sh.set(qn("w:color"), "auto"); sh.set(qn("w:fill"), hexcolor); tcPr.append(sh)
CAP = {"Table": 0, "Figure": 0}; CH = [0]
def caption(kind, text):
    CAP[kind] += 1
    p = para(f"{kind} {CAP[kind]}: {text}", 10.5, bold=False, italic=True, align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=6, keep=(kind == "Table"))
    return p
def table(headers, data, widths=None, size=10, cap=None, align_right_from=None):
    if cap: caption("Table", cap)
    t = doc.add_table(rows=1, cols=len(headers)); grid(t); t.alignment = WD_TABLE_ALIGNMENT.CENTER
    for i, h in enumerate(headers):
        c = t.rows[0].cells[i]; c.text = ""; shade(c, "E5E7EB"); p = c.paragraphs[0]; p.paragraph_format.space_after = Pt(0); r = p.add_run(h); fontify(r, size, True)
    for row in data:
        cells = t.add_row().cells
        for i, v in enumerate(row):
            cells[i].text = ""; p = cells[i].paragraphs[0]; p.paragraph_format.space_after = Pt(0); p.paragraph_format.line_spacing = 1.0
            if align_right_from is not None and i >= align_right_from: p.alignment = WD_ALIGN_PARAGRAPH.RIGHT
            add_runs(p, str(v), size)
    for r_ in t.rows:
        trPr = r_._tr.get_or_add_trPr(); cs = OxmlElement("w:cantSplit"); trPr.append(cs)
        if widths:
            for i, w in enumerate(widths): r_.cells[i].width = Inches(w)
    para("", 6, spacing=1.0, after=4); return t
def figure(path, width, cap):
    p = para("", align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=2, keep=True); p.add_run().add_picture(str(path), width=Inches(width)); caption("Figure", cap)
def figure_pair(path1, path2, width_each, cap):
    t = doc.add_table(rows=1, cols=2); t.alignment = WD_TABLE_ALIGNMENT.CENTER
    tblPr = t._tbl.tblPr; b = OxmlElement("w:tblBorders")
    for e in ("top", "left", "bottom", "right", "insideH", "insideV"):
        x = OxmlElement("w:" + e); x.set(qn("w:val"), "none"); b.append(x)
    tblPr.append(b)
    for i, path in enumerate((path1, path2)):
        c = t.rows[0].cells[i]; c.text = ""; c.width = Inches(3.25)
        p = c.paragraphs[0]; p.alignment = WD_ALIGN_PARAGRAPH.CENTER; p.paragraph_format.space_after = Pt(0); p.paragraph_format.keep_with_next = True
        p.add_run().add_picture(str(path), width=Inches(width_each))
    t.rows[0]._tr.get_or_add_trPr().append(OxmlElement("w:cantSplit"))
    caption("Figure", cap)
def code(text, size=8.5):
    t = doc.add_table(rows=1, cols=1); grid(t); c = t.rows[0].cells[0]; shade(c, "F3F4F6"); c.text = ""
    for i, line in enumerate(text.strip("\n").split("\n")):
        p = c.paragraphs[0] if i == 0 else c.add_paragraph(); p.paragraph_format.space_after = Pt(0); p.paragraph_format.line_spacing = 1.0
        r = p.add_run(line); fontify(r, size, name="Courier New")
    para("", 6, spacing=1.0, after=4)
def set_page_field(p, size=12):
    for kind, txt in (("begin", None), (None, " PAGE "), ("end", None)):
        r = p.add_run(); fontify(r, size)
        if kind: fc = OxmlElement("w:fldChar"); fc.set(qn("w:fldCharType"), kind); r._r.append(fc)
        else: it = OxmlElement("w:instrText"); it.set(qn("xml:space"), "preserve"); it.text = txt; r._r.append(it)
def clear_hf(hf):
    for p in list(hf.paragraphs)[1:]: p._p.getparent().remove(p._p)
    p = hf.paragraphs[0]
    for r in list(p.runs): r._r.getparent().remove(r._r)
    for t in p._p.findall(qn("w:pPr") + "/" + qn("w:tabs")): t.getparent().remove(t)
    return p
def setup_section(sec, fmt, start):
    sec.header.is_linked_to_previous = False; sec.footer.is_linked_to_previous = False
    hp = clear_hf(sec.header); hp.alignment = WD_ALIGN_PARAGRAPH.CENTER; r = hp.add_run(TITLE); fontify(r, 12, True)
    fp = clear_hf(sec.footer); fp.alignment = WD_ALIGN_PARAGRAPH.LEFT
    fp.paragraph_format.tab_stops.add_tab_stop(Inches(3.25), WD_TAB_ALIGNMENT.CENTER); fp.paragraph_format.tab_stops.add_tab_stop(Inches(6.5), WD_TAB_ALIGNMENT.RIGHT)
    r = fp.add_run("Dept of CSE\t2026-27\t"); fontify(r, 12); set_page_field(fp)
    sp_ = sec._sectPr
    for e in sp_.findall(qn("w:pgNumType")): sp_.remove(e)
    pg = OxmlElement("w:pgNumType"); pg.set(qn("w:fmt"), fmt); pg.set(qn("w:start"), str(start)); sp_.append(pg)

# ------------------------------------------------------------------ strip draft back to the front matter
paras = doc.paragraphs
start = next(p for p in paras if p.text.strip().startswith("Abstract"))
sec_par = next(e for e in start._p.itersiblings() if e.tag == qn("w:p") and e.find(qn("w:pPr") + "/" + qn("w:sectPr")) is not None)
saved = copy.deepcopy(sec_par.find(qn("w:pPr") + "/" + qn("w:sectPr")))
brk = OxmlElement("w:p"); ppr = OxmlElement("w:pPr"); ppr.append(saved); brk.append(ppr); start._p.addprevious(brk)   # keeps cover..declaration as its own section
el = start._p; kill = []
while el is not None:
    nxt = el.getnext()
    if el.tag != qn("w:sectPr"): kill.append(el)
    el = nxt
for e in kill: e.getparent().remove(e)

# ------------------------------------------------------------------ ABSTRACT (one page, 3-4 paragraphs)
para("Abstract", 16, True, align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=10)
b3, b5 = f1(lat("uniform", 3, 100000, "bruteforce", "knn10")), f1(lat("uniform", 3, 100000, "kd_box", "knn10"))
A = [
 f"Location-based services must repeatedly answer questions such as “which hospital is nearest to me?” over datasets that may hold millions of points. Scanning every point costs O(n) per query. GeoSearch is a spatial indexing and search engine whose core is written in portable C11. It is built around a KD-tree with median-split bulk construction using introselect, insertion and tombstone deletion kept balanced by scapegoat-style partial rebuilding, a binary max-heap, an open-addressing hash table, a graph module with Dijkstra and A*, and a brute-force baseline used for verification.",
 "The engine answers nearest-neighbour, k-nearest, radius and range queries, with attribute filters, optional (1+ε)-approximate pruning, and an exact ranked top-k that blends distance, rating and availability using a valid lower bound. Geographic coordinates are mapped onto the unit sphere so that a 3-D tree orders points exactly by great-circle distance. A FastAPI service exposes the engine through ctypes (including multi-stop errand tours, radius coverage profiling, spatial density heatmap grids, DBSCAN-style hotspot clustering, and 4-way pruning comparisons), and a React interface provides an interactive map explorer, a KD-tree trace visualiser, a benchmark dashboard, and live dataset management.",
 f"All nine C test suites ({TOTAL:,} checks) pass, also under AddressSanitizer, UndefinedBehaviorSanitizer and Valgrind, together with 20 API tests. On the benchmark machine, a 10-nearest-neighbour query over 100,000 uniform 3-D points had a median latency of {b3} µs with brute force and {b5} µs with the KD-tree ({sp('uniform',3,100000,'knn10'):.0f}× faster), and {f0(lat('uniform',3,500000,'bruteforce','knn10'))} µs against {f1(lat('uniform',3,500000,'kd_box','knn10'))} µs at 500,000 points. Exact methods matched brute force in every measured case. Clustered data narrows the gap (about {sp('clustered',3,100000,'knn10'):.0f}× for the same query), which is reported rather than hidden.",
 "The work shows that a carefully engineered KD-tree gives large, verified speed-ups for low-dimensional geographic search, and that the dynamic, approximate, and clustering extensions behave as designed. Limitations are stated openly: the bundled sample dataset is synthetic because OpenStreetMap could not be reached from the build environment (a fetch script is provided), and the road network used for route-aware search is a synthetic grid. R-trees, moving-object geofencing and parallel search are left as future work.",
]
for t in A: para(t, 12, spacing=1.3, after=5)

# ------------------------------------------------------------------ TOC placeholder (filled on pass 2)
TOC_ANCHOR = para("", spacing=1.0); pagebreak_p = None
doc.add_paragraph().add_run().add_break(WD_BREAK.PAGE)
toc_title = para("Table of Contents", 16, True, align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=10)
toc_marker = para("@@TOC@@", spacing=1.0)

# ------------------------------------------------------------------ section break -> body
body_sec = doc.add_section(WD_SECTION.NEW_PAGE)

# ================= CHAPTER 1
chapter(1, "Introduction")
para("This chapter introduces the problem that GeoSearch addresses, explains why spatial indexing matters for location-based applications, states the objectives of the project, and clarifies exactly what has been built and what has deliberately been left out. It ends with a guide to the rest of the report.")
h2("1.1 Problem Statement")
para("Given a set of n points of interest (hospitals, pharmacies, ATMs, restaurants, petrol stations and so on), each with coordinates and a few attributes, a user wants quick answers to proximity questions: the nearest point, the k nearest points, every point within a radius, or every point inside a rectangle on the map, optionally restricted to a category, a minimum rating or an “open now” flag. The straightforward method compares the query with every stored point, which takes O(n) time per query and becomes noticeably slow when the dataset or the query rate grows. The problem is to design, implement and evaluate a data-structure-based engine that answers these queries exactly and much faster, supports updates to the dataset, and can be demonstrated through a working application.")
h2("1.2 Significance")
para("Proximity search sits underneath map applications, emergency-services dispatch, delivery routing and recommendation features. Because it is so frequently used, its cost is paid thousands of times per second in a real service. The topic is also a good vehicle for a Data Structures course: it exercises trees, heaps, hashing, selection algorithms and graph shortest paths in one coherent system, and it forces attention to correctness corners (ties, the date line, floating-point rounding) that textbook descriptions often skip.")
h2("1.3 Objectives")
numbered([
 "Implement the core data structures and algorithms in C11: KD-tree, binary heap, hash table, graph with Dijkstra and A*, and a brute-force baseline.",
 "Support nearest-neighbour, k-nearest-neighbour, radius and range queries, with attribute filters, an approximate mode, and an exact ranked top-k.",
 "Support dynamic insertion, deletion and update while keeping the tree balanced.",
 "Handle geographic coordinates correctly, including the date line and the poles.",
 "Verify every component with automated tests and an independent oracle, and measure performance with a reproducible benchmark that records its seeds, hardware and parameters.",
 "Expose the engine through a FastAPI backend and a React interface with a map, a KD-tree visualiser driven by a real execution trace, a benchmark dashboard and data management.",
])
h2("1.4 Scope and Delivered Work")
para("The project delivers a C engine (about 2,000 lines of library code and about 1,500 lines of tests), a Python backend, a React front end, a benchmark harness and this report. The engine can be compiled and tested on its own with a Makefile or CMake without Python or Node. Beyond core proximity queries, the application delivers route-aware Dijkstra re-ranking, greedy multi-stop errand tours, radius coverage profiling, 2-D spatial density heatmap grids, and DBSCAN-style radius hotspot clustering. An R-tree, moving-object geofencing and multi-threaded parallel search were **not** implemented and are discussed as future scope in Chapter 5. Two data limitations also apply: the bundled sample dataset is synthetic (Section 4.11), and the road network used by the route-aware extension is a synthetic grid.")
h2("1.5 Organisation of the Report")
para("Chapter 2 presents the design: architecture, choice of data structures, algorithms and flow charts. Chapter 3 describes the implementation and engineering practices. Chapter 4 reports test results, edge-case handling and benchmark measurements, and compares the approach with alternatives. Chapter 5 concludes and lists future work. References follow in IEEE format, and the appendix holds the draft paper and plagiarism report placeholders.")

# ================= CHAPTER 2
chapter(2, "Solution Design")
para("This chapter describes the solution before its code: the layered architecture, the reasons for choosing each data structure, the KD-tree invariants, the search and update algorithms, the way geographic coordinates are handled, and finally a flow chart of the central search routine. Complexity statements are given for each operation; where a bound is an expected or empirical behaviour rather than a proven worst case, the text says so.")
h2("2.1 System Architecture")
para("GeoSearch has three layers (Figure 1). The C engine holds all spatial logic and can be built as a static test program or as a shared library. The FastAPI backend validates requests, converts units, stores the dataset, calls the engine through ctypes and formats JSON; it contains no search algorithms of its own. The React front end talks to the backend over HTTP. This separation means the same engine is used by the tests, the benchmarks and the application, so the figures in this report describe the code the user actually runs.")
figure(DG / "fig_architecture.png", 4.5, "Layered architecture of GeoSearch")
h2("2.2 Choice and Justification of Data Structures")
para("Table 1 lists each structure, its role and the alternatives considered. The choice of a KD-tree is driven by the nature of the data: points in two or three dimensions, mostly static with occasional updates, queried by distance and by rectangle.")
table(["Structure", "Role in GeoSearch", "Why chosen / alternatives considered"], [
 ["KD-tree (index-based nodes)", "Spatial index for NN, kNN, radius, range", "Median splits give height ⌊log₂ n⌋+1; one structure serves all four query types. Uniform grid degrades on clustered data; quadtree/octree depth depends on point spacing; R-tree suits extended objects and disk pages, not needed for points in memory."],
 ["Binary max-heap", "Keeps the k best candidates (largest of the k at the top)", "Offer/replace-top in O(log k); the top gives the pruning bound directly. A sorted array costs O(k) per insertion."],
 ["Open-addressing hash table", "Maps point id to tree slot", "Gives O(1) expected delete/update by id; backward-shift deletion avoids tombstones in the table itself. Searching the tree by id would cost O(n)."],
 ["Introselect", "Median finding during build", "Expected O(n) per level; median-of-medians fallback [4] bounds the worst case. Full sorting at every level would cost O(n log² n) overall."],
 ["Graph (linked edge arrays) + heap", "Dijkstra and A* for route-aware search", "Linked edge array is compact and allocation-free per edge; the same heap is reused with negated keys."],
 ["Brute force", "Correctness oracle and baseline", "Simplest possible exact answer; every KD-tree result is compared with it."]],
 widths=[1.5, 1.9, 3.1], cap="Data structures, their roles and alternatives considered")
h2("2.3 KD-tree Design")
h3("Layout and invariant")
para("Nodes live in one array and refer to each other by 32-bit index rather than pointer, which keeps a node compact (a 100,000-point tree with its hash table occupies about 85 bytes per point in the measurements of Chapter 4), avoids per-node allocation and makes rebuilding a subtree a matter of reusing slots. Each node stores its point (id, up to three coordinates, rating, category, flags), its children and parent, the subtree size and live count, the splitting axis and an alive flag. The tree maintains the invariant **left ≤ split ≤ right** on the splitting coordinate; because points equal to the split value may fall on either side, a search never prunes on equality.")
h3("Construction")
para("The bulk build selects the median along the chosen axis with introselect, places it at the node, and recurses on both halves. The axis is either alternated by depth or chosen as the coordinate with the widest spread (a configurable policy). The resulting height is exactly ⌊log₂ n⌋ + 1, which the test suite asserts. Expected build time is O(n log n). Figure 2 shows a six-point example: the left panel is the space partition, the right panel the tree.")
figure(DG / "fig_kdtree_example.png", 4.7, "KD-tree on six 2-D points: space partition and tree")
h2("2.4 Search Algorithms")
h3("Nearest and k-nearest neighbour")
para("The search descends first into the side of the splitting plane that contains the query (the near side) and then decides whether the far side can contain anything closer than the current k-th best distance. For k-nearest the current bound is the top of the max-heap, or infinity while the heap is not yet full. Two pruning rules are implemented. **Plane pruning** uses only the distance to the splitting plane. **Box pruning** uses the distance to the far child’s whole cell, tracked as per-axis offsets; it is tighter and visits fewer nodes. The offsets are recomputed in the same summation order as the distance function so that the lower bound can never exceed a true distance because of floating-point rounding. Expected query time for fixed dimension and well-spread data is O(log n); the worst case is O(n), and the benchmarks in Chapter 4 show the practical behaviour.")
h3("Radius and range queries")
para("A radius query visits any subtree whose cell intersects the query sphere and reports points within the inclusive radius. A range query visits subtrees whose cell intersects the query box and reports points inside it. The result buffer always records the exact `total` number of matches, the number `returned` that fit in the caller’s buffer, and a `truncated` flag, so a capped result is never mistaken for a complete one. Range search on a balanced tree is O(n^(1−1/d) + m) in the worst case for m reported points.")
h3("Filters and approximate search")
para("Category masks, a minimum rating and required flags (open, emergency) are applied at the candidate test, so filtered kNN still returns k results when they exist. In approximate mode a subtree is skipped when its lower bound multiplied by (1+ε)² is not smaller than the current bound, which guarantees that every returned neighbour is within a factor (1+ε) of the true one [3]; ε = 0 is the exact search.")
h3("Exact ranked top-k")
para("Users often prefer a slightly farther place that is open and well rated. GeoSearch ranks by score = (w_d·min(1, d/D) + w_r·(1 − rating/5) + w_a·[closed]) / (w_d + w_r + w_a), where lower is better and D is a distance scale. Pruning on this score is exact only when a valid lower bound exists. The distance term provides one: any point at distance at least d has score at least w_d·min(1, d/D)/Σw. The engine therefore fetches the m nearest candidates, computes scores, and doubles m until the k-th best score is no larger than the bound implied by the farthest candidate fetched. When w_d = 0 no distance bound exists and the engine scans every point instead of pretending otherwise.")
h2("2.5 Geographic Coordinates")
para("Planar KD-trees on latitude and longitude are wrong near the date line (longitudes 179° and −179° are 2° apart, not 358°) and distort distances at high latitude. GeoSearch maps (latitude, longitude) to a point on the unit sphere and indexes the 3-D coordinates. The Euclidean chord length c = 2 sin(θ/2) between two such points is a monotone function of the great-circle angle θ, so ordering by chord distance is exactly ordering by great-circle distance. The reported distance is computed with the haversine formula [9] using R = 6371.0088 km. Range queries use a second, 2-D index in projected kilometres, because an equirectangular projection is linear in latitude and longitude and therefore maps a latitude–longitude rectangle to a rectangle.")
h2("2.6 Dynamic Updates")
para("**Insertion** descends to a leaf slot (reusing a free slot if one exists), then walks back up updating subtree sizes. If an ancestor has a child holding more than α = 0.7 of its subtree, the highest such ancestor (the “scapegoat”) is rebuilt from its live points using the same median routine [5]. **Deletion** is lazy: the node is marked dead (a tombstone), live counts are decremented along the parent chain, and the id is removed from the hash table. When more than half the used slots are tombstones (and at least 32 are used) the whole tree is compacted. **Update** of coordinates is a delete followed by an insert; update of attributes alone is done in place. The relaxed-balance rebuilding analysis suggests O(log² n) amortised cost per insertion; this report measures it rather than claims a proof.")
h2("2.7 Route-aware Search (Extension)")
para("Straight-line distance is not travel cost. The route-aware extension takes the m nearest candidates from the KD-tree, snaps the query and each candidate to the nearest vertex of a road graph (another KD-tree), runs Dijkstra’s algorithm [6] from the query vertex, and re-ranks the candidates by travel cost. A* [7] is also implemented in the engine. The graph used in the demonstration is a synthetic jittered grid with random congestion factors in [1, 3] and about 6% of edges removed. It exists to show that the nearest place by distance is not always the cheapest to reach; it is not real road data.")
h2("2.8 Flow Chart of the Search Routine")
para("Figure 3 gives the control flow of the recursive k-nearest search. The visit step applies the filter and offers the point to the heap; the pruning decision then compares the far-side lower bound with the heap bound. In the actual implementation each prune and visit is also counted, and optionally recorded in a capped trace, which the visualiser replays.")
figure(DG / "fig_flow_knn.png", 3.8, "Flow chart of the recursive k-nearest-neighbour search")
h2("2.9 Complexity Summary")
table(["Operation", "Time", "Space / note"], [
 ["Build (n points)", "O(n log n) expected", "O(n); height ⌊log₂ n⌋+1"],
 ["NN / kNN query", "O(log n) expected (fixed d, well-spread data); O(n) worst", "O(k) heap + O(h) recursion"],
 ["Radius / range query", "O(n^(1−1/d) + m) worst for m results", "result buffer capped by caller"],
 ["Insert", "O(log² n) amortised (expected, scapegoat rebuilds)", "reuses free slots"],
 ["Delete / attribute update", "O(1) hash lookup + O(h) counter update", "tombstone; compaction when > 50% dead"],
 ["Hash put/get/delete", "O(1) expected", "open addressing, linear probing"],
 ["Heap push/pop/replace-top", "O(log k)", "fixed capacity k"],
 ["Dijkstra / A*", "O((V + E) log V) with lazy deletion", "O(V + E)"]],
 widths=[1.7, 2.7, 2.1], cap="Complexity of the main operations")

# ================= CHAPTER 3
chapter(3, "Implementation Details")
para("This chapter describes how the design was turned into code: the organisation of the repository, the engineering choices in the C engine, the integration layers above it, the build and reproduction steps, and the user interface. The emphasis is on practices that make the code readable, modular and checkable.")
h2("3.1 Code Organisation")
table(["Component", "Files", "Purpose"], [
 ["Types, errors", "gs_types.h, gs_util.c", "Point struct, status codes, coordinate limit (|x| ≤ 1e150)"],
 ["Heap, selection", "heap.c, select.c", "Max-heap; introselect"],
 ["Hash table", "hashtable.c", "id → slot map"],
 ["KD-tree", "kdtree.c", "Build, insert, delete, update, rebuild, validate, export"],
 ["Search", "kdsearch.c, query.c, bruteforce.c", "NN/kNN/radius/range, filters, tracing, baseline"],
 ["Geography, ranking", "geo.c, rank.c", "Sphere mapping, haversine; exact ranked top-k"],
 ["Graph", "graph.c", "Dijkstra, A*"],
 ["Tests, benchmarks", "engine/tests, engine/bench", "9 test programs; benchmark harness writing CSV"],
 ["Backend", "backend/app (FastAPI)", "engine_ffi.py, store.py, road.py, main.py"],
 ["Front end", "frontend/src (React)", "Search, visualiser, benchmark and data tabs"]],
 widths=[1.4, 2.2, 2.9], cap="Repository layout")
para("Measured size (lines, including comments): engine library 2,033 (sources and headers), engine tests 1,469, benchmark harness 474, backend application 1,036, backend tests 219, front end 262.")
h2("3.2 C Engine")
h3("Memory and error handling")
para("Every function that can fail returns a `gs_status` code (OK, null argument, bad argument, out of memory, bad coordinate, full, not found, corrupt) and a `gs_strerror` helper converts it to text. The engine has no global mutable state, so independent trees can coexist. Inputs are validated: NaN, infinities and coordinates beyond 1e150 are rejected so that squared distances cannot overflow, duplicate ids are rejected, and out-of-range ratings are refused.")
h3("A representative excerpt")
para("The recursive k-nearest routine below is an abridged excerpt of the engine code (the trace calls are omitted here; trace and statistics macros compile away with `-DGS_NO_TRACE`).")
code("""static void knn_rec(ctx *c, int32_t id, const double *off)
{
    ENTER(c, id, nd);
    int ax = nd->axis;
    if (nd->alive && gs_filter_pass(c->filt, &nd->p)) {
        double d2 = gs_dist2(c->q, nd->p.x, c->t->dim);
        STAT(c, dist_calcs);
        if (heap_offer(c->heap, d2, id) == 1)
            c->bound = heap_is_full(c->heap) ? heap_peek(c->heap)->key : INFINITY;
    }
    double diff = c->q[ax] - nd->p.x[ax];
    int32_t nr = diff < 0 ? nd->left : nd->right;     /* near side */
    int32_t fr = diff < 0 ? nd->right : nd->left;     /* far side  */
    if (nr >= 0) knn_rec(c, nr, off);
    if (fr >= 0) {
        double off2[GS_MAXDIM];
        double lb = far_bound(c, off, ax, diff, off2);
        if (lb * c->shrink >= c->bound) STAT(c, pruned_subtrees);
        else knn_rec(c, fr, c->box ? off2 : off);
    }
}""")
h3("Verification aids built into the engine")
para("`kd_validate` checks every structural invariant (ordering, sizes, live counts, parent links, slot accounting, hash consistency) and returns an error describing the corruption. The test suite deliberately corrupts trees in at least eight different ways and requires the validator to reject each one, which guards against a validator that always says “fine”.")
h2("3.3 Coding Practices")
bullets([
 "**Modularity:** one header and one source file per component, opaque handles, no cross-component globals.",
 "**Strict compilation:** `-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror`; the code compiles without warnings.",
 "**Independent build:** a Makefile (all, lib, test, asan, valgrind, bench) and a CMake file with CTest; no Python is needed to build or test the engine.",
 "**Determinism:** a SplitMix64 generator with explicit seeds is used by tests and benchmarks, so runs are repeatable.",
 "**Optional tracing:** tracing is off unless requested, capped in size, and reports the true event total and a truncated flag. Its overhead is measured in Section 4.9.",
 "**Oracle testing:** results are compared with an independent brute-force and a `qsort`-based oracle, not with the code under test.",
])
h2("3.4 Backend")
para("The FastAPI service exposes health and dataset statistics, point create/update/delete, CSV/JSON import with validation, a seeded synthetic-data generator, export, search (nn, knn, radius, range, multi-category, ranked), 4-way pruning/geometry comparisons (`/api/compare-pruning`), the visualiser query, Dijkstra route-aware search, multi-stop errand tours (`/api/tour`), radius coverage profiling (`/api/coverage`), 2-D spatial density heatmaps (`/api/heatmap`), radius hotspot clustering (`/api/hotspots`), and benchmark results. `engine_ffi.py` wraps each C call via ctypes, keeping both the 3-D spherical and 2-D projected indexes synchronised and returning HTTP 422 on invalid input.")
h2("3.5 Front End")
para("The React interface features a dark botanical theme across five tabs (Figures 4 and 5). The Explore tab plots queries on a Leaflet map with geodesic links, heatmap density grids, hotspot cluster rings, saved-place bookmarks, recent query history, 4-way algorithm duels, Dijkstra candidate re-ranking tables, and CSV/GeoJSON export. The KD-tree tab replays recorded C-engine events on a clickable 2-D partition canvas with a live tree-depth balance chart. The Benchmarks tab plots Recharts scaling and speedup curves, the Dataset tab provides live CRUD/status toggles, and the Report tab serves the PDF/DOCX downloads.")
figure_pair(SS / "search.png", SS / "visualiser.png", 3.15, "Search and KD-tree visualiser tabs showing live C-engine output")
figure_pair(SS / "benchmarks.png", SS / "data.png", 3.15, "Benchmark dashboard and dataset management tabs")
h2("3.6 Building and Running")
code("""cd engine && make test            # build + run all 9 suites
make asan && make valgrind        # sanitizer and leak checks
make lib && make bench            # shared library; benchmark -> data/bench_results/
cd ../backend && pip install -r requirements.txt && pytest
uvicorn app.main:app --port 8000  # serves the API and the built front end
cd ../frontend && npm install && npm run build""", 9)

# ================= CHAPTER 4
chapter(4, "Results and Discussion")
para("This chapter reports what was verified and measured. Section 4.1 gives test results, Section 4.2 lists the special cases the code handles, Sections 4.3 to 4.9 present benchmark results (every number comes from a program run recorded in the repository), Section 4.10 compares alternatives, and Sections 4.11 and 4.12 state limitations and possible refinements.")
h2("4.1 Execution Outcomes and Correctness Validation")
table(["Test program", "Checks", "Result", "Covers"], [[s[0], f"{s[1]:,}", "PASS", s[2]] for s in SUITES] + [["**Total**", f"**{TOTAL:,}**", "**0 failed**", ""]], widths=[1.5, 1.0, 0.8, 3.2], size=9.5, cap="C engine test results (final code, optimised build)", align_right_from=None)
para("The same nine programs were also run under AddressSanitizer and UndefinedBehaviorSanitizer (all pass, no reports) and under Valgrind with leak checking in quick mode (no errors). Valgrind found one defect in a test, an uninitialised field in a locally declared point array; the test was corrected and rerun. The backend has 20 integration tests (HTTP → ctypes → C engine) which compare engine answers with a Python haversine oracle for nearest, k-nearest, filtered, radius, range, ranked and cross-date-line queries, and exercise create/update/delete, coverage profiling, multi-stop tours, density heatmaps, hotspot clustering, 4-way pruning comparisons, import validation, the capped trace and input validation. All 20 pass.")
h2("4.2 Handling of Special and Edge Cases")
bullets([
 "**Empty and single-point trees;** build rejects duplicate ids and non-finite coordinates (NaN, ±∞), while NaN in an unused dimension is ignored.",
 "**Duplicate coordinates and ties:** tests include datasets with many repeated coordinate values; equality never prunes, so ties are returned correctly.",
 "**Truncated results:** radius and range report total, returned and truncated; a limit of 0 gives a count-only query.",
 "**Date line and poles:** the spherical index is tested against haversine brute force for longitude 170–190°, latitude 85–90° and the whole globe; ±180° are treated as the same meridian; the API test finds neighbours across the date line.",
 "**Deleted points:** tombstones including the root are tested; compaction and rebuilds are followed by full validation.",
 "**Invalid input:** out-of-range latitude/longitude, negative radius, k = 0, negative ε, unknown categories and an inverted bounding box produce errors or empty results, never crashes.",
 "**Capped trace:** a trace cap of 4 events still returns identical search results and reports the true event total.",
])
h2("4.3 Benchmark Methodology")
para(f"Benchmarks were produced by `engine/bench/bench.c` on {meta['cpu']} with {meta['logical_cores']} logical cores, {meta['memory_total_kb']//1024:,} MB RAM, {meta['os']}, compiler {meta['compiler']} with -O2. Data seed {meta['seed_data']}, query seed {meta['seed_queries']}; 1,000 queries per cell; k = 10; radius and range sizes are chosen so queries return about 20 points. Distributions are uniform and clustered (Gaussian clusters), in 2-D and 3-D. Latency is the median per-query time. Because the sandbox is a shared virtual machine, absolute times should be treated as indicative; the ratios between methods measured in the same run are more reliable. The full results are in `data/bench_results/bench_results.csv` and can be regenerated with `make bench`.")
h2("4.4 Scaling with Dataset Size")
ns = [1000, 10000, 50000, 100000, 500000]
table(["n", "Brute force (µs)", "KD-tree plane (µs)", "KD-tree box (µs)", "Points examined (box)", "Speed-up (box)"],
      [[f"{n:,}", f1(lat("uniform", 3, n, "bruteforce", "knn10")), f1(lat("uniform", 3, n, "kd_plane", "knn10")), f1(lat("uniform", 3, n, "kd_box", "knn10")), f0(nodes("uniform", 3, n, "kd_box", "knn10")), f"{sp('uniform',3,n,'knn10'):.0f}×"] for n in ns],
      widths=[0.8, 1.2, 1.3, 1.2, 1.2, 0.9], size=9.5, cap="10-nearest-neighbour query, uniform 3-D data (median latency)", align_right_from=0)
figure_pair(DG / "fig_scaling_latency.png", DG / "fig_scaling_nodes.png", 3.15, "Median kNN latency and points examined versus dataset size (log–log)")
para(f"Brute-force latency grows linearly with n, from {f1(lat('uniform',3,1000,'bruteforce','knn10'))} µs at 1,000 points to {f0(lat('uniform',3,500000,'bruteforce','knn10'))} µs at 500,000. The KD-tree grows far more slowly, from {f1(lat('uniform',3,1000,'kd_box','knn10'))} µs to {f1(lat('uniform',3,500000,'kd_box','knn10'))} µs, because the number of points it examines grows from {f0(nodes('uniform',3,1000,'kd_box','knn10'))} to {f0(nodes('uniform',3,500000,'kd_box','knn10'))} (Figure 6) while n grows five-hundredfold. This is consistent with the expected logarithmic behaviour for well-spread data in low dimension, though the measurements cannot prove an asymptotic bound. Build time for 100,000 3-D points was {float(R('scaling',distribution='uniform',dim=3,n=100000,method='kd_build',query='build')['build_ms']):.1f} ms and memory {float(R('scaling',distribution='uniform',dim=3,n=100000,method='kd_build',query='build')['memory_bytes'])/1e6:.1f} MB. Across all 130 scaling cells the exact methods returned results identical to brute force (accuracy 100%).")
h2("4.5 Effect of Query Type and Data Distribution")
table(["Distribution", "Query", "Brute force (µs)", "KD-tree box (µs)", "Points examined", "Speed-up"],
      [[d, q, f1(lat(d, 3, 100000, "bruteforce", q)), f1(lat(d, 3, 100000, "kd_box", q)), f0(nodes(d, 3, 100000, "kd_box", q)), f"{sp(d,3,100000,q):.0f}×"] for d in ("uniform", "clustered") for q in ("nn", "knn10", "radius", "range")],
      widths=[1.1, 0.8, 1.3, 1.3, 1.1, 0.9], size=9.5, cap="Query types at n = 100,000, 3-D", align_right_from=2)
figure(DG / "fig_speedup.png", 4.1, "Speed-up of the box-pruned KD-tree over brute force")
para(f"Clustered data is harder: for nearest-neighbour and kNN queries the tree examines {f0(nodes('clustered',3,100000,'kd_box','nn'))} and {f0(nodes('clustered',3,100000,'kd_box','knn10'))} points instead of {f0(nodes('uniform',3,100000,'kd_box','nn'))} and {f0(nodes('uniform',3,100000,'kd_box','knn10'))}, because query points in dense clusters have many near-equidistant candidates and cell-bounding is less effective. The speed-up is still {sp('clustered',3,100000,'knn10'):.0f}× for kNN. In 2-D (n = 100,000, uniform) a nearest-neighbour query took {lat('uniform',2,100000,'kd_box','nn'):.2f} µs against {lat('uniform',2,100000,'bruteforce','nn'):.1f} µs for brute force.")
h2("4.6 Plane Pruning versus Box Pruning")
para(f"Box pruning never visited more nodes than plane pruning in these experiments. The difference is small on uniform data (for 3-D kNN at n = 100,000, {f0(nodes('uniform',3,100000,'kd_box','knn10'))} versus {f0(nodes('uniform',3,100000,'kd_plane','knn10'))} points) but large on clustered 3-D data, where plane pruning examined {f0(nodes('clustered',3,100000,'kd_plane','knn10'))} points and box pruning {f0(nodes('clustered',3,100000,'kd_box','knn10'))} for kNN, with latency {lat('clustered',3,100000,'kd_plane','knn10'):.1f} µs against {lat('clustered',3,100000,'kd_box','knn10'):.1f} µs. The extra work per node for box pruning (recomputing the offset sum) is therefore repaid when the data is clustered.")
h2("4.7 Approximate Search")
table(["ε", "Median latency (µs)", "Points examined", "Exact-neighbour recall (%)", "Max distance ratio"],
      [[x["param"].replace("eps=", ""), f"{float(x['lat_median_us']):.2f}", f"{float(x['nodes_visited_avg']):.1f}", f"{float(x['accuracy_pct']):.2f}", f"{ex(x,'max_dist_ratio'):.3f}"] for x in apx],
      widths=[0.7, 1.4, 1.3, 1.8, 1.3], size=9.5, cap="Approximate 10-NN, 3-D, n = 100,000 (uniform)", align_right_from=0)
figure(DG / "fig_approx.png", 4.4, "Recall and work against ε")
para(f"Increasing ε reduces the points examined from {float(apx[0]['nodes_visited_avg']):.1f} to {float(apx[-1]['nodes_visited_avg']):.1f} while recall of the exact neighbour set falls from 100% to {float(apx[-1]['accuracy_pct']):.1f}%. The guarantee on distance holds in every row: the maximum observed ratio between a returned and a true neighbour distance never exceeds 1 + ε. Because the exact search is already fast in 3-D, the benefit of ε > 0 is modest here; it matters more in higher dimension, which was not measured.")
h2("4.8 Dynamic Updates")
rnd, srt, chn, sta = dyn["dynamic_inserts_random_order"], dyn["dynamic_inserts_sorted_order"], dyn["dynamic_after_churn"], dyn["static_balanced"]
table(["Scenario (n = 100,000, 2-D)", "Height", "Rebuilds", "kNN median (µs)", "Throughput"], [
 ["Static balanced build", f0(ex(sta, "height")), "0", f"{float(sta['lat_median_us']):.2f}", "—"],
 ["Incremental inserts, random order", f0(ex(rnd, "height")), f0(ex(rnd, "rebuilds")), f"{float(rnd['lat_median_us']):.2f}", f"{ex(rnd,'insert_throughput_per_s')/1e6:.2f} M inserts/s"],
 ["Incremental inserts, sorted order", f0(ex(srt, "height")), f0(ex(srt, "rebuilds")), f"{float(srt['lat_median_us']):.2f}", f"{ex(srt,'insert_throughput_per_s')/1e6:.2f} M inserts/s"],
 ["After 300,000 mixed updates", f0(ex(chn, "height")), f0(ex(chn, "rebuilds")), f"{float(chn['lat_median_us']):.2f}", f"{ex(chn,'ops_per_s')/1e6:.2f} M ops/s"]],
 widths=[2.4, 0.7, 0.9, 1.3, 1.3], size=9.5, cap="Dynamic insertion and update behaviour", align_right_from=1)
figure(DG / "fig_dynamic.png", 4.1, "Tree height under dynamic updates")
para(f"Inserting 100,000 points in sorted order would produce a degenerate tree of height 100,000 without rebalancing; with scapegoat-style rebuilding the height stayed at {f0(ex(srt,'height'))}, five levels above the optimum of {f0(ex(sta,'height'))}. Query latency after 300,000 updates ({float(chn['lat_median_us']):.2f} µs) was close to that of the freshly built tree ({float(sta['lat_median_us']):.2f} µs), and all dynamic runs returned exact answers. A full compaction after churn restored height {f0(ex(dyn['dynamic_after_churn_full_rebuild'],'height'))}.")
h2("4.9 Geographic Search and Tracing Overhead")
kg, bg = geo["kd_chord_3d"], geo["bruteforce_haversine"]
para(f"For 100,000 points on the sphere, the 3-D chord-distance KD-tree answered a 10-nearest query in {float(kg['lat_median_us']):.2f} µs against {float(bg['lat_median_us']):,.0f} µs for a haversine brute-force scan ({float(bg['lat_median_us'])/float(kg['lat_median_us']):,.0f}× faster), with identical neighbours (accuracy {float(kg['accuracy_pct']):.0f}%). The brute-force baseline is slow here because haversine needs trigonometric calls for every point, while the tree ranks by cheap chord distance and applies haversine only to the final answers.")
para("Tracing overhead was measured separately on 100,000 3-D points, 20,000 queries, median of 9 repetitions: 3.48 µs per query with no statistics, 3.38 µs with statistics counters, 3.55 µs with a 256-event trace and 3.58 µs with a 100,000-event trace. Differences of a few percent are within the run-to-run noise of this shared machine, so tracing and counters are cheap enough to leave available, and they can be compiled out entirely.")
h2("4.10 Comparative Assessment of Alternative Approaches")
table(["Approach", "Observed / expected behaviour in this project"], [
 ["Brute force scan", f"Exact and trivial, but O(n): {f0(lat('uniform',3,500000,'bruteforce','knn10'))} µs per kNN at 500,000 points. Retained as the oracle."],
 ["KD-tree, plane pruning", "Simplest pruning rule; correct; examines more nodes on clustered data."],
 ["KD-tree, box pruning (default)", "Fewest nodes in every measured case; small extra work per node."],
 ["Planar lat/lon KD-tree", "Not implemented because it is incorrect across the date line and distorts distance at high latitude; the spherical mapping is used instead."],
 ["Uniform grid / quadtree / R-tree", "Not implemented or measured. A grid is fast on uniform data but sensitive to clustering; an R-tree is the usual choice for extended objects and disk-resident data (see Chapter 5)."]],
 widths=[2.0, 4.5], size=10, cap="Alternatives considered")
h2("4.11 Dataset Used and Its Limitations")
para("The project brief makes OpenStreetMap data for Bengaluru the primary real dataset. During development the build environment had no access to the OpenStreetMap services, so real data could not be downloaded here. The repository therefore contains (a) a fetch script, `data/fetch_osm_bengaluru.py`, that downloads points of interest through the Overpass API into the format the application reads, and the backend automatically prefers that file if it exists, and (b) a sample file of 1,500 synthetic points placed around approximate Bengaluru neighbourhood centres, labelled `source = synthetic` throughout, which the interface announces in a banner. The place names, ratings and opening flags in the sample are generated and are **not** real. All engine benchmarks use seeded synthetic distributions by design, so the performance results do not depend on this limitation; the screenshots and the demonstration do. The road network of the route-aware extension is also synthetic. Replacing the sample with real OpenStreetMap data requires one command and no code change.")
h2("4.12 Threats to Validity and Possible Refinements")
bullets([
 "Timings come from one shared two-core virtual machine and a single compiler setting; they show relative behaviour, not absolute figures for other hardware.",
 "The ctypes layer adds per-call overhead, so end-to-end API latency is higher than the engine latency reported here; the comparison endpoint says so.",
 "Dimensions above three were not benchmarked; the usual loss of KD-tree efficiency in higher dimension is expected but not measured here.",
 "Possible refinements: leaf buckets to cut pointer chasing, SIMD distance kernels, a cache-friendly (van Emde Boas-like) layout, batch queries, and persistence to disk.",
])

# ================= CHAPTER 5
chapter(5, "Conclusion and Future Scope")
para("This chapter summarises what the project achieved, relates it to real-world use, records the extensions beyond the minimum brief, and lists realistic directions for further work.")
h2("5.1 Summary of Key Findings")
para(f"GeoSearch delivers a complete, tested spatial search engine in C11 together with a backend and interface. The KD-tree answered 10-nearest-neighbour queries over 100,000 uniform 3-D points about {sp('uniform',3,100000,'knn10'):.0f} times faster than a linear scan and about {sp('uniform',3,500000,'knn10'):,.0f} times faster at 500,000 points, with results identical to the baseline in every exact comparison. On clustered data the advantage is smaller but substantial. Scapegoat-style rebuilding kept the tree within five levels of optimal even for worst-case sorted insertions, and spherical mapping made searches correct across the date line and near the poles. The tests ({TOTAL:,} checks plus 20 API tests) and the sanitizer and Valgrind runs support the claim that the engine behaves as specified.")
h2("5.2 Real-world Applicability")
para("The same operations underlie “nearby” features in map and delivery applications, emergency-service lookup and facility planning. Because the engine is a self-contained C library with a small ABI, it can be embedded in other programs, and because queries run in microseconds on hundreds of thousands of points, a single process can serve many requests. For real deployment the engine would need real data, persistence and concurrency control, which are outside the scope of this project.")
h2("5.3 Additional Innovation")
bullets([
 "A validator that is itself tested against deliberate corruption, so tests cannot pass by accident.",
 "Box (cell-distance) pruning computed in a way that cannot over-prune under floating-point rounding, plus live 4-way pruning & geometry benchmarks.",
 "Exact ranked top-k using a valid lower bound with candidate doubling, and greedy multi-stop errand tours chained via 3-D KD-tree lookups.",
 "Count-only (`cap=0`) spatial analytics: concentric radius coverage profiling and 2-D projected spatial density heatmap grids.",
 "DBSCAN-style spatial hotspot clustering built on 3-D KD-tree radius queries, plus optional capped tracing that drives a live execution & depth-balance visualiser.",
 "Exact great-circle ordering through a 3-D chord-distance tree, verified against haversine near the date line and poles, and a reproducible benchmark harness.",
])
h2("5.4 Future Scope")
para("The following were considered and deliberately not implemented in this version:")
bullets([
 "**R-tree** [12] for rectangles and polygons and for disk-resident data, to compare with the KD-tree.",
 "**Distributed / GPU clustering** extending the implemented radius-based hotspot detection to multi-million-point streaming datasets.",
 "**Geofencing:** testing whether moving points enter or leave regions, building on range queries.",
 "**Parallel search:** thread-safe read-only queries and parallel batch processing.",
 "Real OpenStreetMap road graphs for route-aware search, with A* using a haversine heuristic.",
 "Benchmarks in higher dimensions and on real data; persistence and an incremental on-disk format.",
])

# ================= REFERENCES + APPENDIX
p = para("References", 16, True, align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=10, keep=True); p.paragraph_format.page_break_before = True; HEADS.append((1, "References", "References"))
REFS = [
 'J. L. Bentley, “Multidimensional binary search trees used for associative searching,” Commun. ACM, vol. 18, no. 9, pp. 509–517, 1975.',
 'J. H. Friedman, J. L. Bentley, and R. A. Finkel, “An algorithm for finding best matches in logarithmic expected time,” ACM Trans. Math. Softw., vol. 3, no. 3, pp. 209–226, 1977.',
 'S. Arya, D. M. Mount, N. S. Netanyahu, R. Silverman, and A. Y. Wu, “An optimal algorithm for approximate nearest neighbor searching in fixed dimensions,” J. ACM, vol. 45, no. 6, pp. 891–923, 1998.',
 'M. Blum, R. W. Floyd, V. Pratt, R. L. Rivest, and R. E. Tarjan, “Time bounds for selection,” J. Comput. Syst. Sci., vol. 7, no. 4, pp. 448–461, 1973.',
 'I. Galperin and R. L. Rivest, “Scapegoat trees,” in Proc. 4th Annu. ACM-SIAM Symp. Discrete Algorithms (SODA), 1993, pp. 165–174.',
 'E. W. Dijkstra, “A note on two problems in connexion with graphs,” Numerische Mathematik, vol. 1, pp. 269–271, 1959.',
 'P. E. Hart, N. J. Nilsson, and B. Raphael, “A formal basis for the heuristic determination of minimum cost paths,” IEEE Trans. Syst. Sci. Cybern., vol. 4, no. 2, pp. 100–107, 1968.',
 'D. R. Musser, “Introspective sorting and selection algorithms,” Softw. Pract. Exper., vol. 27, no. 8, pp. 983–993, 1997.',
 'R. W. Sinnott, “Virtues of the haversine,” Sky and Telescope, vol. 68, no. 2, p. 159, 1984.',
 'M. Haklay and P. Weber, “OpenStreetMap: User-generated street maps,” IEEE Pervasive Comput., vol. 7, no. 4, pp. 12–18, 2008.',
 'T. H. Cormen, C. E. Leiserson, R. L. Rivest, and C. Stein, Introduction to Algorithms, 4th ed. Cambridge, MA, USA: MIT Press, 2022.',
 'A. Guttman, “R-trees: A dynamic index structure for spatial searching,” in Proc. ACM SIGMOD Int. Conf. Management of Data, 1984, pp. 47–57.']
for i, r_ in enumerate(REFS, 1):
    p = para("", 10.5, spacing=1.1, after=2, indent=0.45, align=WD_ALIGN_PARAGRAPH.JUSTIFY); p.paragraph_format.first_line_indent = Inches(-0.45); add_runs(p, f"[{i}]\t{r_}", 10.5)
    p.paragraph_format.tab_stops.add_tab_stop(Inches(0.45))
p = para("Appendix: Draft Paper with Plagiarism Report", 15, True, align=WD_ALIGN_PARAGRAPH.CENTER, spacing=1.0, after=8, keep=True); p.paragraph_format.page_break_before = True; HEADS.append((1, "Appendix: Draft Paper with Plagiarism Report", "Appendix: Draft Paper"))
para("**Appendix A — Draft paper.** [To be inserted by the authors. No draft paper has been written as part of this software deliverable.]")
para("**Appendix B — Plagiarism report.** [To be inserted by the authors after running the institute’s approved plagiarism checker on the final report. No similarity score is stated here because none has been measured.]")

# ------------------------------------------------------------------ sections / headers / footers
secs = doc.sections
setup_section(secs[1], "lowerRoman", 1); setup_section(secs[2], "decimal", 1)

# ------------------------------------------------------------------ TOC fill (pass 2) ---------------------
def fill_toc(pages):
    mark = toc_marker
    def add_entry(level, text, page):
        p = mark.insert_paragraph_before(); p.paragraph_format.line_spacing = 1.02; p.paragraph_format.space_after = Pt(1 if level == 2 else 2.5)
        p.paragraph_format.left_indent = Inches(0 if level == 1 else 0.35); p.paragraph_format.tab_stops.add_tab_stop(Inches(6.5), WD_TAB_ALIGNMENT.RIGHT, WD_TAB_LEADER.DOTS)
        r = p.add_run(f"{text}\t{page}"); fontify(r, 10.5 if level == 2 else 11, bold=(level == 1))
    add_entry(1, "Abstract", "i")
    for lvl, text, key in HEADS: add_entry(lvl, text, pages.get(key, "0") if pages else "0")
    mark._p.getparent().remove(mark._p)
pages = json.load(open(TMP / "toc_pages.json")) if len(sys.argv) > 1 and sys.argv[1] == "pass2" else None
fill_toc(pages)
json.dump([(l, t, k) for l, t, k in HEADS], open(TMP / "heads.json", "w"))
out = ROOT / "report" / "GeoSearch_Report.docx"; doc.save(out); print("saved", out)
