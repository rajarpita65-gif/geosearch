# GeoSearch – Project Status
Complete (tested): C engine (KD-tree, heap, hash, introselect, scapegoat dynamic ops, filters, approx, geo, ranked, graph/Dijkstra/A*, brute force); 9 C suites (3,609,193 checks) pass incl. ASan/UBSan/Valgrind; FastAPI backend (16 pytest pass); React frontend (builds, screenshots in docs/screenshots); full benchmark (data/bench_results); report (report/GeoSearch_Report.docx + .pdf).
Not implemented: R-tree, clustering, geofencing, parallel search (listed as future scope).
Known limitations: sample data is SYNTHETIC (OSM unreachable in build env; run `python data/fetch_osm_bengaluru.py`); road graph is a synthetic grid; map tiles need internet; Appendix (draft paper, plagiarism report) and guide name left for students; frontend not covered by automated tests.
Run: `cd engine && make test && make lib && make bench`; `cd backend && pytest && uvicorn app.main:app`; `cd frontend && npm run build`.
