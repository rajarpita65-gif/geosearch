# GeoSearch — 2D/3D KD-Tree Spatial Search & Route Engine

GeoSearch is a full-stack spatial indexing and proximity search engine powered by a custom **C11 KD-Tree core** (`engine/`), wrapped by a **FastAPI** backend (`backend/`) via `ctypes`, and visualized in a **React + Leaflet + Recharts** interface (`frontend/`).

## Quick Start

### Windows (One-Click)
Run **`run.bat`** from the project root. On a fresh clone, it automatically creates `backend/.venv`, installs Python requirements, builds `frontend/dist`, launches FastAPI on port `8001`, and opens `http://127.0.0.1:8001`.

### Manual Setup (Windows / Linux / macOS)

1. **C Engine (optional if using prebuilt `engine/build/libgeosearch.*`):**
   ```bash
   cd engine && make test && make lib
   ```
2. **Frontend Build:**
   ```bash
   cd frontend
   npm install --legacy-peer-deps
   npm run build
   ```
3. **Backend + UI Server:**
   ```bash
   cd backend
   python -m venv .venv
   # Windows: .venv\Scripts\python.exe -m pip install -r requirements.txt
   # Linux/macOS: .venv/bin/pip install -r requirements.txt
   uvicorn app.main:app --host 127.0.0.1 --port 8001
   ```
   Open **http://127.0.0.1:8001** in your browser.

## Key Features

- **Explore Tab:** `1-NN`, `k-NN`, `Radius`, `Range Box`, `Multi-Category`, and `Ranked Multi-Criteria` queries over **3-D Unit-Sphere ECEF** and **2-D Projected Plane** KD-trees (`Box` vs `Hyperplane` pruning, `(1+ε)` approximation), plus **Multi-Stop Errand Tour** (`/api/tour`), **Coverage Profiler** (`/api/coverage`), **DBSCAN Hotspot Clustering** (`/api/hotspots`), **Spatial Density Heatmap Grid** (`/api/heatmap`), **4-Way Pruning & Geometry Duel** (`/api/compare-pruning`), **Dijkstra Road-Route Re-Ranking** (`/api/route-aware`), Bookmarks, Recent History, and CSV / GeoJSON export.
- **KD-tree Tab:** Interactive click-to-move 2-D space partition visualiser replaying real C traversal events plus a live Tree Depth Balance chart.
- **Benchmarks Tab:** Scaling latency, speedup ratio, nodes examined, approximate recall, and dynamic Scapegoat metrics.
- **Dataset Tab:** Live tree height/rebuilds monitor, category chart, CRUD / Open-Closed toggling, synthetic generator, and CSV/JSON import/export.
- **Report Tab:** 24-page RVCE engineering report ([GeoSearch_Report.pdf](report/GeoSearch_Report.pdf) & [GeoSearch_Report.docx](report/GeoSearch_Report.docx)).

## Tests

```bash
cd backend
pytest
```
