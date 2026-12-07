import { useEffect, useState, useMemo } from "react";
import { MapContainer, TileLayer, CircleMarker, Popup, Polyline, Circle, Rectangle, Tooltip, useMapEvents, useMap } from "react-leaflet";
import { api } from "./api";
import { IconSearch, IconZap, IconRoute, IconRadar, IconCompass, IconPlus } from "./Icons";

const CATEGORIES: Record<string, { label: string; color: string }> = {
  hospital: { label: "Hospital", color: "#ff866e" },
  restaurant: { label: "Restaurant", color: "#fbbf24" },
  atm: { label: "ATM", color: "#b9ee75" },
  pharmacy: { label: "Pharmacy", color: "#6cd9f0" },
  petrol: { label: "Petrol", color: "#c2a5ff" },
  education: { label: "Education", color: "#2dd4bf" },
  emergency: { label: "Emergency", color: "#fb7185" },
};

const LANDMARKS = [
  { name: "MG Road", lat: 12.9716, lon: 77.5946 },
  { name: "Koramangala", lat: 12.9352, lon: 77.6245 },
  { name: "Indiranagar", lat: 12.9784, lon: 77.6408 },
  { name: "Whitefield", lat: 12.9698, lon: 77.7500 },
  { name: "Jayanagar", lat: 12.9308, lon: 77.5838 },
];

const TILE_LAYERS = {
  dark: {
    label: "Dark",
    url: "https://{s}.basemaps.cartocdn.com/dark_all/{z}/{x}/{y}{r}.png",
    attr: "&copy; OpenStreetMap &copy; CARTO",
  },
  light: {
    label: "Streets",
    url: "https://{s}.basemaps.cartocdn.com/rastertiles/voyager/{z}/{x}/{y}{r}.png",
    attr: "&copy; OpenStreetMap &copy; CARTO",
  },
  osm: {
    label: "OSM",
    url: "https://tile.openstreetmap.org/{z}/{x}/{y}.png",
    attr: "&copy; OpenStreetMap contributors",
  },
} as const;

type PanelMode = "search" | "tour" | "coverage" | "hotspots";
type HistoryItem = { id: number; label: string; lat: number; lon: number; type: string; us: number; hits: number };

const panel = "rounded-xl border border-[#2c3c35] bg-[#111a17]";
const control = "min-h-10 rounded-lg border border-[#33423d] bg-[#16201d] px-3 text-sm text-[#e1e9e2] hover:border-[#4b6158] focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-[#c1f485]";

function MapEvents({ onPick, flyTarget }: { onPick: (lat: number, lon: number) => void; flyTarget: [number, number] | null }) {
  const map = useMap();
  useMapEvents({
    click: (e) => onPick(e.latlng.lat, e.latlng.lng),
  });
  useEffect(() => {
    if (flyTarget) {
      map.flyTo(flyTarget, Math.max(map.getZoom(), 14), { duration: 0.55 });
    }
  }, [flyTarget, map]);
  return null;
}

export default function SearchTab() {
  const [panelMode, setPanelMode] = useState<PanelMode>("search");
  const [q, setQ] = useState({ lat: 12.9716, lon: 77.5946 });
  const [flyTarget, setFlyTarget] = useState<[number, number] | null>(null);

  // Spatial Search params
  const [type, setType] = useState("knn");
  const [mode, setMode] = useState<"geo" | "plane">("geo");
  const [prune, setPrune] = useState<"box" | "plane">("box");
  const [k, setK] = useState(5);
  const [radius, setRadius] = useState(2.5);
  const [cats, setCats] = useState<string[]>([]);
  const [minRating, setMinRating] = useState(0);
  const [openOnly, setOpenOnly] = useState(false);
  const [emergencyOnly, setEmergencyOnly] = useState(false);
  const [eps, setEps] = useState(0);
  const [w, setW] = useState({ d: 0.5, r: 0.3, a: 0.2 });

  // Saved / selected places
  const [saved, setSaved] = useState<number[]>([]);
  const [onlySaved, setOnlySaved] = useState(false);
  const [selectedPoi, setSelectedPoi] = useState<any>(null);

  // Tour, Coverage, Hotspots, Heatmap params
  const [tourCats, setTourCats] = useState<string[]>(["atm", "pharmacy", "hospital", "restaurant"]);
  const [tourOpenOnly, setTourOpenOnly] = useState(false);
  const [covRadii, setCovRadii] = useState<number[]>([0.5, 1.0, 2.0, 5.0]);
  const [hsEpsKm, setHsEpsKm] = useState(0.7);
  const [hsMinPts, setHsMinPts] = useState(8);
  const [showHeatmap, setShowHeatmap] = useState(false);
  const [heatmap, setHeatmap] = useState<any>(null);

  // Map & UI state
  const [tileStyle, setTileStyle] = useState<keyof typeof TILE_LAYERS>("dark");
  const [showAllPois, setShowAllPois] = useState(true);
  const [showSpider, setShowSpider] = useState(true);
  const [allPois, setAllPois] = useState<any[]>([]);
  const [poiQuery, setPoiQuery] = useState("");
  const [hoveredId, setHoveredId] = useState<number | null>(null);
  const [addOpen, setAddOpen] = useState(false);
  const [newPoi, setNewPoi] = useState({ name: "", category: "restaurant", rating: "4.5", open: true, emergency: false });
  const [history, setHistory] = useState<HistoryItem[]>([]);

  // Results
  const [res, setRes] = useState<any>(null);
  const [cmpDuel, setCmpDuel] = useState<any>(null);
  const [route, setRoute] = useState<any>(null);
  const [tour, setTour] = useState<any>(null);
  const [cov, setCov] = useState<any>(null);
  const [hotspots, setHotspots] = useState<any>(null);
  const [loading, setLoading] = useState(false);
  const [err, setErr] = useState("");
  const [stats, setStats] = useState<any>(null);

  const loadDataset = () => {
    api("/api/dataset/stats").then(setStats).catch(() => {});
    api("/api/points?limit=2000").then((d) => setAllPois(d.points || [])).catch(() => {});
  };

  const fetchHeatmap = async (center = q) => {
    try {
      const hm = await api("/api/heatmap", {
        lat: center.lat,
        lon: center.lon,
        span_km: 10.0,
        grid: 6,
        categories: cats,
        open_only: openOnly,
      });
      setHeatmap(hm);
    } catch {
      // ignore background heatmap failure
    }
  };

  const runSearch = async (override?: { lat: number; lon: number }, overrideType?: string, overrideCats?: string[]) => {
    const p = override ?? q;
    const qType = overrideType ?? type;
    const qCats = overrideCats ?? cats;
    setErr("");
    setCmpDuel(null);
    setLoading(true);
    try {
      const body: any = {
        type: qType,
        lat: p.lat,
        lon: p.lon,
        k,
        radius_km: radius,
        categories: qCats,
        min_rating: minRating,
        open_only: openOnly,
        emergency_only: emergencyOnly,
        mode,
        prune,
        eps,
        w_dist: w.d,
        w_rating: w.r,
        w_avail: w.a,
      };
      if (qType === "range") {
        const dl = radius / 111.0;
        body.south = p.lat - dl;
        body.north = p.lat + dl;
        body.west = p.lon - dl;
        body.east = p.lon + dl;
      }
      const data = await api("/api/search", body);
      setRes(data);
      setHistory((prev) => [
        {
          id: Date.now(),
          label: `${qType.toUpperCase()} (${p.lat.toFixed(3)}, ${p.lon.toFixed(3)})`,
          lat: p.lat,
          lon: p.lon,
          type: qType,
          us: data.engine_us || 0,
          hits: data.total ?? (data.results?.length || 0),
        },
        ...prev.slice(0, 5),
      ]);
      if (showHeatmap) fetchHeatmap(p);
    } catch (e: any) {
      setErr(e.message);
    } finally {
      setLoading(false);
    }
  };

  const runTour = async (override?: { lat: number; lon: number }) => {
    const p = override ?? q;
    if (!tourCats.length) {
      setErr("Select at least one errand category for the tour.");
      return;
    }
    setErr("");
    setLoading(true);
    try {
      setTour(await api("/api/tour", { lat: p.lat, lon: p.lon, categories: tourCats, open_only: tourOpenOnly }));
    } catch (e: any) {
      setErr(e.message);
    } finally {
      setLoading(false);
    }
  };

  const runCoverage = async (override?: { lat: number; lon: number }) => {
    const p = override ?? q;
    setErr("");
    setLoading(true);
    try {
      setCov(await api("/api/coverage", { lat: p.lat, lon: p.lon, radii_km: covRadii }));
    } catch (e: any) {
      setErr(e.message);
    } finally {
      setLoading(false);
    }
  };

  const runHotspots = async () => {
    setErr("");
    setLoading(true);
    try {
      setHotspots(await api("/api/hotspots", { eps_km: hsEpsKm, min_pts: hsMinPts, categories: cats, max_clusters: 12 }));
    } catch (e: any) {
      setErr(e.message);
    } finally {
      setLoading(false);
    }
  };

  useEffect(() => {
    loadDataset();
    runSearch({ lat: 12.9716, lon: 77.5946 }, "knn", []);
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  useEffect(() => {
    if (showHeatmap) fetchHeatmap();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [showHeatmap]);

  const runCompareDuel = async () => {
    setErr("");
    setLoading(true);
    try {
      setCmpDuel(await api("/api/compare-pruning", { lat: q.lat, lon: q.lon, k, repeat: 20 }));
    } catch (e: any) {
      setErr(e.message);
    } finally {
      setLoading(false);
    }
  };

  const runRouteAware = async () => {
    setErr("");
    setLoading(true);
    try {
      setRoute(
        await api("/api/route-aware", {
          lat: q.lat,
          lon: q.lon,
          k: Math.max(5, k),
          categories: cats,
          min_rating: minRating,
          open_only: openOnly,
          emergency_only: emergencyOnly,
        })
      );
    } catch (e: any) {
      setErr(e.message);
    } finally {
      setLoading(false);
    }
  };

  const handleQuickAdd = async () => {
    if (!newPoi.name.trim()) {
      setErr("Enter a name for the new POI.");
      return;
    }
    setErr("");
    setLoading(true);
    try {
      await api("/api/points", {
        name: newPoi.name.trim(),
        category: newPoi.category,
        lat: q.lat,
        lon: q.lon,
        rating: newPoi.rating === "" ? null : +newPoi.rating,
        open: newPoi.open,
        emergency: newPoi.emergency,
      });
      setAddOpen(false);
      setNewPoi({ name: "", category: "restaurant", rating: "4.5", open: true, emergency: false });
      loadDataset();
      runSearch();
    } catch (e: any) {
      setErr(e.message);
    } finally {
      setLoading(false);
    }
  };

  const handleLocateMe = () => {
    if (!navigator.geolocation) {
      setErr("Browser geolocation unavailable.");
      return;
    }
    navigator.geolocation.getCurrentPosition(
      (pos) => jumpTo(pos.coords.latitude, pos.coords.longitude),
      () => setErr("Location permission denied or unavailable.")
    );
  };

  const handleMapPick = (lat: number, lon: number) => {
    setQ({ lat, lon });
    if (panelMode === "tour") runTour({ lat, lon });
    else if (panelMode === "coverage") runCoverage({ lat, lon });
    else if (panelMode === "hotspots") runHotspots();
    else runSearch({ lat, lon });
  };

  const jumpTo = (lat: number, lon: number, overrideType?: string) => {
    setQ({ lat, lon });
    setFlyTarget([lat, lon]);
    if (overrideType) setType(overrideType);
    if (panelMode === "tour") runTour({ lat, lon });
    else if (panelMode === "coverage") runCoverage({ lat, lon });
    else runSearch({ lat, lon }, overrideType);
  };

  const resetAll = () => {
    const base = { lat: 12.9716, lon: 77.5946 };
    setPanelMode("search");
    setQ(base);
    setFlyTarget([base.lat, base.lon]);
    setType("knn");
    setK(5);
    setCats([]);
    setMinRating(0);
    setOpenOnly(false);
    setEmergencyOnly(false);
    setOnlySaved(false);
    setEps(0);
    setCmpDuel(null);
    setRoute(null);
    setSelectedPoi(null);
    runSearch(base, "knn", []);
  };

  const toggleCategory = (cat: string) => {
    setCats(cats.includes(cat) ? cats.filter((c) => c !== cat) : [...cats, cat]);
  };

  const toggleTourCat = (cat: string) => {
    setTourCats(tourCats.includes(cat) ? tourCats.filter((c) => c !== cat) : [...tourCats, cat]);
  };

  const toggleSave = (id: number) => {
    setSaved((s) => (s.includes(id) ? s.filter((x) => x !== id) : [...s, id]));
  };

  const rawResultList = useMemo(() => {
    if (!res) return [];
    if (res.results) return res.results;
    if (res.by_category) return Object.values(res.by_category).filter(Boolean) as any[];
    return [];
  }, [res]);

  const resultList = useMemo(() => {
    if (!onlySaved) return rawResultList;
    return rawResultList.filter((r: any) => saved.includes(r.id));
  }, [rawResultList, onlySaved, saved]);

  const resultIds = useMemo(() => new Set(resultList.map((r: any) => r.id)), [resultList]);

  const exportCsv = () => {
    const lines = ["Rank,Name,Category,Distance_km,Rating,Open,Lat,Lon\n"];
    resultList.forEach((r: any, idx: number) => {
      lines.push(`${idx + 1},"${String(r.name).replace(/"/g, '""')}",${r.category},${r.distance_km?.toFixed(4)},${r.rating ?? ""},${r.open},${r.lat},${r.lon}\n`);
    });
    const url = URL.createObjectURL(new Blob(lines, { type: "text/csv" }));
    const a = document.createElement("a");
    a.href = url;
    a.download = "geosearch-results.csv";
    a.click();
    URL.revokeObjectURL(url);
  };

  const exportGeoJson = () => {
    const fc = {
      type: "FeatureCollection",
      features: resultList.map((r: any, idx: number) => ({
        type: "Feature",
        geometry: { type: "Point", coordinates: [r.lon, r.lat] },
        properties: { rank: idx + 1, id: r.id, name: r.name, category: r.category, distance_km: r.distance_km, rating: r.rating, open: r.open },
      })),
    };
    const url = URL.createObjectURL(new Blob([JSON.stringify(fc, null, 2)], { type: "application/geo+json" }));
    const a = document.createElement("a");
    a.href = url;
    a.download = "geosearch-results.geojson";
    a.click();
    URL.revokeObjectURL(url);
  };

  const poiSuggestions = useMemo(() => {
    const s = poiQuery.trim().toLowerCase();
    if (!s) return [];
    return allPois.filter((p) => p.name.toLowerCase().includes(s) || p.category.toLowerCase().includes(s)).slice(0, 6);
  }, [poiQuery, allPois]);

  const rangeBounds = useMemo(() => {
    if (panelMode !== "search" || type !== "range") return null;
    const dl = radius / 111.0;
    return [
      [q.lat - dl, q.lon - dl],
      [q.lat + dl, q.lon + dl],
    ] as [[number, number], [number, number]];
  }, [panelMode, type, q, radius]);

  const accessScore = useMemo(() => {
    if (!cov?.radii?.length) return null;
    const r2 = cov.radii.find((x: any) => x.radius_km >= 2) || cov.radii[cov.radii.length - 1];
    const bc = r2.by_category || {};
    const essentials = ["hospital", "pharmacy", "atm", "restaurant", "petrol", "education"];
    const covered = essentials.filter((c) => (bc[c] || 0) > 0).length;
    return Math.min(100, Math.round((covered / essentials.length) * 60 + Math.min(40, Math.round(r2.total * 0.45))));
  }, [cov]);

  const prunePct = useMemo(() => {
    if (!res?.stats) return null;
    const v = res.stats.nodes_visited || 0;
    const pr = res.stats.pruned_subtrees || 0;
    return v + pr > 0 ? ((pr / (v + pr)) * 100).toFixed(1) : "0.0";
  }, [res]);

  return (
    <div className="grid items-start gap-5 xl:grid-cols-[minmax(0,1fr)_365px]">
      {/* Main Left Column */}
      <div className="grid min-w-0 gap-5">
        {/* Map Section Card */}
        <section className={`${panel} overflow-hidden`} aria-label="Spatial map">
          <div className="flex flex-wrap items-center justify-between gap-3 border-b border-[#2c3c35] px-5 py-3.5">
            <div className="flex items-center gap-3">
              <h2 className="font-semibold text-[#edf4eb]">
                Bengaluru <span className="ml-1.5 font-normal text-[#b3c5b8]">/ interactive KD-tree map</span>
              </h2>
              <span className="font-mono text-xs text-[#c1f485]">{(stats?.count ?? 1500).toLocaleString()} POIs</span>
            </div>

            <div className="flex flex-wrap items-center gap-2">
              <div className="relative">
                <div className="flex items-center gap-1.5 rounded-lg border border-[#33423d] bg-[#16201d] px-2.5 py-1.5">
                  <IconSearch className="w-3.5 h-3.5 text-[#809286]" />
                  <input
                    value={poiQuery}
                    onChange={(e) => setPoiQuery(e.target.value)}
                    placeholder="Find POI..."
                    className="w-36 bg-transparent text-xs text-[#edf4eb] placeholder:text-[#809286] outline-none"
                  />
                </div>
                {poiSuggestions.length > 0 && (
                  <div className="absolute right-0 top-9 z-[1200] w-72 rounded-xl border border-[#33423d] bg-[#111a17] py-1 shadow-2xl">
                    {poiSuggestions.map((p) => (
                      <button
                        key={p.id}
                        onClick={() => {
                          setPoiQuery("");
                          setSelectedPoi(p);
                          jumpTo(p.lat, p.lon);
                        }}
                        className="flex w-full items-center justify-between gap-2 px-3 py-2 text-left text-xs hover:bg-[#1a2920]"
                      >
                        <span className="truncate font-medium text-[#edf4eb]">{p.name}</span>
                        <span className="shrink-0 rounded bg-[#16201d] px-1.5 py-0.5 font-mono text-[10px] capitalize text-[#c1f485]">
                          {p.category}
                        </span>
                      </button>
                    ))}
                  </div>
                )}
              </div>

              <button
                onClick={handleLocateMe}
                className="flex items-center gap-1 rounded-lg border border-[#33423d] bg-[#16201d] px-2.5 py-1.5 text-xs font-medium text-[#b3c5b8] hover:text-[#c1f485]"
              >
                <IconCompass className="w-3.5 h-3.5" />
                <span>Locate</span>
              </button>

              <button
                onClick={() => setAddOpen(!addOpen)}
                className="flex items-center gap-1 rounded-lg border border-[#354b37] bg-[#243625] px-2.5 py-1.5 text-xs font-semibold text-[#c1f485] hover:bg-[#2d442e]"
              >
                <IconPlus className="w-3.5 h-3.5" />
                <span>Add POI</span>
              </button>

              <div className="flex rounded-lg border border-[#33423d] bg-[#16201d] p-0.5">
                {(Object.keys(TILE_LAYERS) as (keyof typeof TILE_LAYERS)[]).map((key) => (
                  <button
                    key={key}
                    onClick={() => setTileStyle(key)}
                    className={`rounded-md px-2 py-1 text-[11px] font-medium transition ${
                      tileStyle === key ? "bg-[#243625] text-[#c1f485]" : "text-[#809286] hover:text-[#edf4eb]"
                    }`}
                  >
                    {TILE_LAYERS[key].label}
                  </button>
                ))}
              </div>
            </div>
          </div>

          {addOpen && (
            <div className="border-b border-[#2c3c35] bg-[#16201d] px-5 py-3 text-xs">
              <div className="flex flex-wrap items-center gap-2">
                <span className="font-mono text-[#c1f485]">
                  + Pin ({q.lat.toFixed(4)}, {q.lon.toFixed(4)})
                </span>
                <input
                  placeholder="Place name"
                  className="rounded-lg border border-[#33423d] bg-[#111a17] px-2.5 py-1.5 text-[#edf4eb] w-48"
                  value={newPoi.name}
                  onChange={(e) => setNewPoi({ ...newPoi, name: e.target.value })}
                />
                <select
                  className="rounded-lg border border-[#33423d] bg-[#111a17] px-2.5 py-1.5 text-[#edf4eb]"
                  value={newPoi.category}
                  onChange={(e) => setNewPoi({ ...newPoi, category: e.target.value })}
                >
                  {Object.entries(CATEGORIES).map(([c, info]) => (
                    <option key={c} value={c}>{info.label}</option>
                  ))}
                </select>
                <input
                  type="number"
                  step="0.1"
                  min="0"
                  max="5"
                  className="w-20 rounded-lg border border-[#33423d] bg-[#111a17] px-2 py-1.5 font-mono text-[#edf4eb]"
                  value={newPoi.rating}
                  onChange={(e) => setNewPoi({ ...newPoi, rating: e.target.value })}
                />
                <button
                  onClick={handleQuickAdd}
                  disabled={loading}
                  className="rounded-lg bg-[#c1f485] px-3 py-1.5 font-semibold text-[#14210e] hover:bg-[#d2f99f]"
                >
                  Insert into KD-Tree
                </button>
                <button onClick={() => setAddOpen(false)} className="text-[#809286] hover:text-[#edf4eb] px-2">
                  Cancel
                </button>
              </div>
            </div>
          )}

          <div className="relative h-[470px] w-full">
            <MapContainer center={[q.lat, q.lon]} zoom={13} className="h-full w-full z-0">
              <TileLayer attribution={TILE_LAYERS[tileStyle].attr} url={TILE_LAYERS[tileStyle].url} />
              <MapEvents onPick={handleMapPick} flyTarget={flyTarget} />

              {/* Spatial Density Heatmap Grid (2D KD-tree range count) */}
              {showHeatmap &&
                heatmap?.cells?.map((cell: any, idx: number) => {
                  const ratio = heatmap.max_count ? cell.count / heatmap.max_count : 0;
                  const fill = ratio > 0.65 ? "#ff866e" : ratio > 0.35 ? "#fbbf24" : "#c1f485";
                  return (
                    <Rectangle
                      key={`hm-${idx}`}
                      bounds={[[cell.south, cell.west], [cell.north, cell.east]]}
                      pathOptions={{
                        color: "#2c3c35",
                        weight: 0.7,
                        fillColor: fill,
                        fillOpacity: cell.count === 0 ? 0.02 : 0.1 + ratio * 0.38,
                      }}
                    >
                      <Tooltip direction="center" className="!text-[10px] !font-mono">
                        {cell.count} POIs
                      </Tooltip>
                    </Rectangle>
                  );
                })}

              {showAllPois &&
                allPois.map((p) => {
                  if (resultIds.has(p.id)) return null;
                  const c = CATEGORIES[p.category]?.color || "#809286";
                  return (
                    <CircleMarker
                      key={`bg-${p.id}`}
                      center={[p.lat, p.lon]}
                      radius={2.8}
                      pathOptions={{ color: c, fillColor: c, fillOpacity: 0.35, weight: 0 }}
                    />
                  );
                })}

              {panelMode === "search" && (type === "radius" || type === "multi") && (
                <Circle
                  center={[q.lat, q.lon]}
                  radius={radius * 1000}
                  pathOptions={{ color: "#c1f485", fillColor: "#c1f485", fillOpacity: 0.08, weight: 1.5, dashArray: "5 6" }}
                />
              )}

              {rangeBounds && (
                <Rectangle
                  bounds={rangeBounds}
                  pathOptions={{ color: "#c1f485", fillColor: "#c1f485", fillOpacity: 0.08, weight: 1.5, dashArray: "5 6" }}
                />
              )}

              {panelMode === "coverage" &&
                cov?.radii?.map((r: any, idx: number) => (
                  <Circle
                    key={`cov-${r.radius_km}`}
                    center={[q.lat, q.lon]}
                    radius={r.radius_km * 1000}
                    pathOptions={{
                      color: ["#b9ee75", "#6cd9f0", "#c2a5ff", "#ff866e"][idx % 4],
                      fillColor: ["#b9ee75", "#6cd9f0", "#c2a5ff", "#ff866e"][idx % 4],
                      fillOpacity: 0.06,
                      weight: 1.5,
                      dashArray: "4 5",
                    }}
                  />
                ))}

              {panelMode === "hotspots" &&
                hotspots?.clusters?.map((cl: any) => {
                  const catInfo = CATEGORIES[cl.dominant_category] || { label: cl.dominant_category, color: "#c1f485" };
                  return (
                    <Circle
                      key={`cl-${cl.id}`}
                      center={[cl.lat, cl.lon]}
                      radius={cl.radius_km * 1000}
                      pathOptions={{
                        color: catInfo.color,
                        fillColor: catInfo.color,
                        fillOpacity: 0.18,
                        weight: 2,
                      }}
                    >
                      <Tooltip permanent direction="center" className="!text-[10px] !font-mono !font-bold">
                        C#{cl.id} · {cl.count} POIs
                      </Tooltip>
                    </Circle>
                  );
                })}

              {panelMode === "search" &&
                showSpider &&
                resultList.slice(0, 25).map((r: any) => {
                  const isHover = hoveredId === r.id || selectedPoi?.id === r.id;
                  return (
                    <Polyline
                      key={`sp-${r.id}`}
                      positions={[[q.lat, q.lon], [r.lat, r.lon]]}
                      pathOptions={{
                        color: "#c1f485",
                        weight: isHover ? 2.4 : 1.1,
                        opacity: isHover ? 0.85 : 0.3,
                        dashArray: "4 5",
                      }}
                    />
                  );
                })}

              {panelMode === "tour" && tour?.path?.length > 1 && (
                <>
                  <Polyline positions={tour.path} pathOptions={{ color: "#6cd9f0", weight: 6, opacity: 0.2 }} />
                  <Polyline positions={tour.path} pathOptions={{ color: "#6cd9f0", weight: 2.5, opacity: 0.95, dashArray: "7 6" }} />
                  {tour.stops?.map((s: any) => {
                    const catInfo = CATEGORIES[s.category] || { label: s.category, color: "#6cd9f0" };
                    return (
                      <CircleMarker
                        key={`tour-${s.id}`}
                        center={[s.lat, s.lon]}
                        radius={9}
                        pathOptions={{ color: "#0a110e", fillColor: catInfo.color, fillOpacity: 0.96, weight: 2.5 }}
                      >
                        <Tooltip permanent direction="top" offset={[0, -8]} className="!text-[10px] !font-mono !font-bold">
                          #{s.step} {catInfo.label}
                        </Tooltip>
                      </CircleMarker>
                    );
                  })}
                </>
              )}

              {route?.path?.length > 1 && (
                <>
                  <Polyline positions={route.path} pathOptions={{ color: "#b9ee75", weight: 6, opacity: 0.2 }} />
                  <Polyline positions={route.path} pathOptions={{ color: "#b9ee75", weight: 3, opacity: 0.95 }} />
                </>
              )}

              {panelMode === "search" &&
                resultList.map((r: any, idx: number) => {
                  const catInfo = CATEGORIES[r.category] || { label: r.category, color: "#c1f485" };
                  const isActive = hoveredId === r.id || selectedPoi?.id === r.id;
                  return (
                    <CircleMarker
                      key={r.id}
                      center={[r.lat, r.lon]}
                      radius={isActive ? 10 : idx === 0 ? 8.5 : 6.5}
                      eventHandlers={{
                        mouseover: () => setHoveredId(r.id),
                        mouseout: () => setHoveredId(null),
                        click: () => setSelectedPoi(r),
                      }}
                      pathOptions={{
                        color: isActive ? "#c1f485" : "#101814",
                        fillColor: catInfo.color,
                        fillOpacity: 0.96,
                        weight: isActive ? 2.5 : 2,
                      }}
                    >
                      <Popup>
                        <div className="min-w-[190px] space-y-1 p-1 text-xs">
                          <div className="font-semibold text-[#edf4eb]">
                            #{idx + 1} {r.name}
                          </div>
                          <div className="flex items-center gap-2 text-[11px] text-[#b3c5b8]">
                            <span className="capitalize font-semibold" style={{ color: catInfo.color }}>
                              {catInfo.label}
                            </span>
                            <span>•</span>
                            <span className="font-mono">{r.distance_km?.toFixed(3)} km</span>
                          </div>
                          <div className="flex items-center justify-between pt-1 text-[11px]">
                            {r.rating ? <span className="text-[#fbbf24]">★ {r.rating}</span> : <span className="text-[#809286]">—</span>}
                            <span className={r.open ? "text-[#b9ee75]" : "text-[#ff866e]"}>{r.open ? "Open" : "Closed"}</span>
                          </div>
                        </div>
                      </Popup>
                    </CircleMarker>
                  );
                })}

              {/* Query Origin Crosshair */}
              <CircleMarker center={[q.lat, q.lon]} radius={13} pathOptions={{ color: "#c1f485", fillColor: "#0a110e", fillOpacity: 0.5, weight: 2 }} />
              <CircleMarker center={[q.lat, q.lon]} radius={4} pathOptions={{ color: "#c1f485", fillColor: "#c1f485", fillOpacity: 1, weight: 1 }} />
            </MapContainer>
          </div>

          <div className="flex flex-wrap items-center justify-between gap-3 border-t border-[#2c3c35] px-5 py-3.5 text-xs text-[#b3c5b8]">
            <div className="flex flex-wrap gap-x-4 gap-y-1.5">
              {Object.entries(CATEGORIES).map(([key, info]) => (
                <span key={key} className="flex items-center gap-2">
                  <span className="size-2.5 rounded-full" style={{ backgroundColor: info.color }} />
                  {info.label}
                </span>
              ))}
            </div>
            <div className="flex flex-wrap items-center gap-4">
              <label className="flex items-center gap-1.5 cursor-pointer">
                <input type="checkbox" checked={showHeatmap} onChange={(e) => setShowHeatmap(e.target.checked)} className="accent-[#c1f485]" />
                <span className={showHeatmap ? "text-[#c1f485] font-semibold" : ""}>Heatmap Grid</span>
              </label>
              <label className="flex items-center gap-1.5 cursor-pointer">
                <input type="checkbox" checked={showAllPois} onChange={(e) => setShowAllPois(e.target.checked)} className="accent-[#c1f485]" />
                <span>All POIs</span>
              </label>
              <label className="flex items-center gap-1.5 cursor-pointer">
                <input type="checkbox" checked={showSpider} onChange={(e) => setShowSpider(e.target.checked)} className="accent-[#c1f485]" />
                <span>Links</span>
              </label>
            </div>
          </div>
        </section>

        {/* Results / Tour / Coverage / Hotspots Section Card */}
        <section className={`${panel} p-5`}>
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div>
              <h2 className="font-semibold text-[#edf4eb]">
                {panelMode === "tour"
                  ? "Errand tour itinerary"
                  : panelMode === "coverage"
                  ? "Area coverage profile"
                  : panelMode === "hotspots"
                  ? "DBSCAN spatial hotspots"
                  : "Search results"}
                {panelMode === "search" && (
                  <span className="ml-2.5 font-mono text-sm text-[#c1f485]" aria-live="polite">
                    {resultList.length} matches {res?.engine_us ? `· ${res.engine_us.toFixed(0)} µs` : ""}
                  </span>
                )}
              </h2>
              {panelMode === "search" && res?.stats && (
                <p className="mt-1 font-mono text-xs text-[#809286]">
                  Index: {res.index} · Visited {res.stats.nodes_visited} · Pruned {res.stats.pruned_subtrees} ({prunePct}%) · Dist calcs {res.stats.dist_calcs}
                </p>
              )}
            </div>
            <div className="flex gap-2">
              <button className={control} onClick={exportCsv}>
                ↓ Export CSV
              </button>
              <button className={control} onClick={exportGeoJson}>
                ↓ GeoJSON
              </button>
            </div>
          </div>

          {/* 4-Way Pruning & Geometry Duel */}
          {cmpDuel && panelMode === "search" && (
            <div className="mt-4 rounded-lg border border-[#354b37] bg-[#16201d] p-4 space-y-2">
              <div className="flex items-center justify-between">
                <span className="font-mono text-xs text-[#c1f485]">4-WAY PRUNING &amp; GEOMETRY BENCHMARK (k={cmpDuel.k}, n={cmpDuel.n})</span>
              </div>
              <div className="overflow-x-auto">
                <table className="w-full text-left text-xs">
                  <thead className="border-b border-[#2c3c35] font-mono text-[#809286]">
                    <tr>
                      <th className="py-1.5">Method</th>
                      <th className="py-1.5 text-right">Median (µs)</th>
                      <th className="py-1.5 text-right">Visited</th>
                      <th className="py-1.5 text-right">Dist Calcs</th>
                      <th className="py-1.5 text-right">Pruned</th>
                      <th className="py-1.5 text-right">Speedup</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-[#26362e] font-mono">
                    {cmpDuel.methods?.map((m: any) => (
                      <tr key={m.key}>
                        <td className="py-1.5 font-sans font-medium text-[#edf4eb]">{m.label}</td>
                        <td className="py-1.5 text-right text-[#b9ee75]">{m.median_us.toFixed(1)}</td>
                        <td className="py-1.5 text-right text-[#e1e9e2]">{m.nodes_visited}</td>
                        <td className="py-1.5 text-right text-[#6cd9f0]">{m.dist_calcs}</td>
                        <td className="py-1.5 text-right text-[#b3c5b8]">{m.pruned_subtrees}</td>
                        <td className="py-1.5 text-right text-[#c1f485] font-bold">{m.speedup}×</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            </div>
          )}

          {/* Full Dijkstra Road-Route Candidate Re-Ranking */}
          {route && panelMode === "search" && (
            <div className="mt-4 rounded-lg border border-[#354b37] bg-[#16201d] p-4 text-xs space-y-2.5">
              <div className="flex flex-wrap items-center justify-between gap-2">
                <span className="font-mono text-[#c1f485]">DIJKSTRA ROAD-GRAPH RE-RANKING ({route.road_graph?.nodes} nodes)</span>
                <span className="font-semibold text-[#edf4eb]">
                  Congestion changes #1 winner:{" "}
                  <span className={route.route_changes_winner ? "text-[#fbbf24]" : "text-[#b9ee75]"}>{route.route_changes_winner ? "Yes" : "No"}</span>
                </span>
              </div>
              <div className="overflow-x-auto">
                <table className="w-full text-left text-xs">
                  <thead className="border-b border-[#2c3c35] font-mono text-[#809286]">
                    <tr>
                      <th className="py-1">Candidate</th>
                      <th className="py-1 text-right">Air Rank</th>
                      <th className="py-1 text-right">Air (km)</th>
                      <th className="py-1 text-right">Route Rank</th>
                      <th className="py-1 text-right">Route Cost</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-[#26362e]">
                    {route.results?.slice(0, 5).map((rr: any) => (
                      <tr key={rr.id}>
                        <td className="py-1.5 font-medium text-[#edf4eb]">{rr.name}</td>
                        <td className="py-1.5 text-right font-mono text-[#809286]">#{rr.straight_rank}</td>
                        <td className="py-1.5 text-right font-mono text-[#b3c5b8]">{rr.straight_km?.toFixed(2)}</td>
                        <td className="py-1.5 text-right font-mono text-[#c1f485]">#{rr.route_rank ?? "—"}</td>
                        <td className="py-1.5 text-right font-mono text-[#b9ee75]">{rr.route_cost ? rr.route_cost.toFixed(2) : "∞"}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            </div>
          )}

          {panelMode === "search" && (
            <>
              {history.length > 1 && (
                <div className="mt-3 flex flex-wrap items-center gap-1.5 text-[11px]">
                  <span className="font-mono text-[#809286]">RECENT:</span>
                  {history.slice(0, 5).map((h) => (
                    <button
                      key={h.id}
                      onClick={() => jumpTo(h.lat, h.lon, h.type)}
                      className="rounded-md border border-[#33423d] bg-[#16201d] px-2 py-0.5 font-mono text-[#b3c5b8] hover:border-[#c1f485]/60 hover:text-[#c1f485]"
                    >
                      {h.label} · {h.us.toFixed(0)}µs
                    </button>
                  ))}
                </div>
              )}
              <ul className="mt-4 divide-y divide-[#2c3c35]">
                {resultList.map((r: any, i: number) => {
                  const catInfo = CATEGORIES[r.category] || { label: r.category, color: "#c1f485" };
                  return (
                    <li key={r.id}>
                      <button
                        aria-pressed={selectedPoi?.id === r.id}
                        onMouseEnter={() => setHoveredId(r.id)}
                        onMouseLeave={() => setHoveredId(null)}
                        onClick={() => {
                          setSelectedPoi(r);
                          setFlyTarget([r.lat, r.lon]);
                        }}
                        className={`flex min-h-14 w-full items-center gap-3 rounded-md px-2.5 text-left text-sm transition ${
                          selectedPoi?.id === r.id ? "bg-[#243625]/70" : "hover:bg-[#1a2920]"
                        }`}
                      >
                        <span className="font-mono text-[#c1f485]">{String(i + 1).padStart(2, "0")}</span>
                        <span className="size-2.5 shrink-0 rounded-full" style={{ backgroundColor: catInfo.color }} />
                        <span className="grow min-w-0">
                          <span className="block truncate font-medium text-[#edf4eb]">{r.name}</span>
                          <span className="block text-xs text-[#b3c5b8]">
                            {catInfo.label} {r.rating ? `· ★ ${r.rating}` : ""} ·{" "}
                            <span className={r.open ? "text-[#b9ee75]" : "text-[#ff866e]"}>{r.open ? "Open" : "Closed"}</span>
                          </span>
                        </span>
                        <span className="shrink-0 font-mono text-xs text-[#edf4eb]">{r.distance_km?.toFixed(2)} km</span>
                      </button>
                    </li>
                  );
                })}
              </ul>
              {!resultList.length && (
                <p className="py-5 text-sm text-[#b3c5b8]">No matches. Broaden your query, adjust filters, or uncheck “Saved only”.</p>
              )}
            </>
          )}

          {panelMode === "tour" && tour && (
            <div className="mt-4 space-y-3">
              <div className="flex flex-wrap items-center justify-between rounded-lg border border-[#33423d] bg-[#16201d] px-4 py-3 text-sm">
                <span>Total itinerary distance: <b className="font-mono text-[#c1f485]">{tour.total_km?.toFixed(2)} km</b></span>
                <span className="font-mono text-xs text-[#b3c5b8]">{tour.stops?.length} stops · {tour.engine_us?.toFixed(0)} µs</span>
              </div>
              <ul className="divide-y divide-[#2c3c35]">
                {tour.stops?.map((s: any) => (
                  <li key={s.id}>
                    <button
                      onClick={() => setFlyTarget([s.lat, s.lon])}
                      className="flex min-h-14 w-full items-center gap-3 rounded-md px-2.5 text-left text-sm hover:bg-[#1a2920]"
                    >
                      <span className="font-mono text-[#6cd9f0]">0{s.step}</span>
                      <span className="grow">
                        <span className="block font-medium text-[#edf4eb]">{s.name}</span>
                        <span className="block text-xs capitalize text-[#b3c5b8]">{s.category}</span>
                      </span>
                      <span className="font-mono text-xs text-[#b3c5b8]">
                        +{s.leg_km.toFixed(2)} km (tot {s.cumulative_km.toFixed(2)} km)
                      </span>
                    </button>
                  </li>
                ))}
              </ul>
            </div>
          )}

          {panelMode === "coverage" && cov && (
            <div className="mt-4 space-y-3">
              {accessScore !== null && (
                <div className="flex items-center justify-between rounded-lg border border-[#354b37] bg-[#16201d] px-4 py-3">
                  <div>
                    <div className="font-mono text-xs text-[#c1f485]">SERVICE ACCESS SCORE</div>
                    <div className="text-2xl font-bold text-[#edf4eb]">{accessScore} / 100</div>
                  </div>
                  <div className="font-mono text-xs text-[#b3c5b8]">C KD-tree cap=0 · {cov.engine_us?.toFixed(0)} µs</div>
                </div>
              )}
              <div className="grid gap-3 sm:grid-cols-2">
                {cov.radii?.map((r: any) => (
                  <div key={r.radius_km} className="rounded-lg border border-[#33423d] bg-[#16201d] p-3.5 text-xs space-y-2">
                    <div className="flex items-center justify-between font-semibold text-[#edf4eb]">
                      <span>Within {r.radius_km} km</span>
                      <span className="font-mono text-[#c1f485]">{r.total} POIs</span>
                    </div>
                    <div className="space-y-1">
                      {Object.entries(r.by_category || {}).map(([c, cnt]) => {
                        const info = CATEGORIES[c] || { label: c, color: "#809286" };
                        const pct = r.total ? Math.round(((cnt as number) / r.total) * 100) : 0;
                        return (
                          <div key={c} className="flex items-center gap-2">
                            <span className="w-20 text-[#b3c5b8]">{info.label}</span>
                            <div className="h-1.5 flex-1 rounded-full bg-[#0a110e] overflow-hidden">
                              <div className="h-full rounded-full" style={{ width: `${pct}%`, backgroundColor: info.color }} />
                            </div>
                            <span className="w-7 text-right font-mono text-[#e1e9e2]">{cnt as number}</span>
                          </div>
                        );
                      })}
                    </div>
                  </div>
                ))}
              </div>
            </div>
          )}

          {panelMode === "hotspots" && hotspots && (
            <div className="mt-4 space-y-3">
              <div className="flex flex-wrap items-center justify-between rounded-lg border border-[#354b37] bg-[#16201d] px-4 py-3 text-xs">
                <span>Detected <b className="font-mono text-[#c1f485]">{hotspots.total_clusters}</b> density hotspots ({hotspots.noise_count} noise pts)</span>
                <span className="font-mono text-[#b3c5b8]">{(hotspots.engine_us / 1000).toFixed(2)} ms</span>
              </div>
              <div className="grid gap-3 sm:grid-cols-2">
                {hotspots.clusters?.map((cl: any) => {
                  const info = CATEGORIES[cl.dominant_category] || { label: cl.dominant_category, color: "#c1f485" };
                  return (
                    <button
                      key={cl.id}
                      onClick={() => setFlyTarget([cl.lat, cl.lon])}
                      className="rounded-lg border border-[#33423d] bg-[#16201d] p-3 text-left text-xs hover:border-[#c1f485]/60 space-y-1"
                    >
                      <div className="flex items-center justify-between">
                        <span className="font-mono font-bold text-[#c1f485]">Cluster #{cl.id} · {cl.count} POIs</span>
                        <span className="capitalize font-semibold" style={{ color: info.color }}>{info.label}</span>
                      </div>
                      <div className="font-mono text-[11px] text-[#b3c5b8]">
                        Spread {cl.radius_km} km {cl.avg_rating ? `· ★ ${cl.avg_rating}` : ""}
                      </div>
                      <div className="truncate text-[#809286]">{cl.sample_names?.join(", ")}</div>
                    </button>
                  );
                })}
              </div>
            </div>
          )}
        </section>
      </div>

      {/* Right Sidebar */}
      <aside className="grid gap-5">
        <section className={`${panel} p-5`}>
          <div className="flex items-center justify-between">
            <h2 className="text-lg font-semibold text-[#edf4eb]">Query builder</h2>
            <button onClick={resetAll} className="text-xs font-mono text-[#c1f485] hover:underline">
              ↺ Reset
            </button>
          </div>
          <p className="mb-4 mt-1 text-xs text-[#b3c5b8]">Click the map to set your search origin.</p>

          <div className="mb-4 grid grid-cols-4 gap-1 rounded-lg border border-[#33423d] bg-[#16201d] p-1">
            {[
              { id: "search", label: "Search" },
              { id: "tour", label: "Tour" },
              { id: "coverage", label: "Cover" },
              { id: "hotspots", label: "Clusters" },
            ].map((m) => (
              <button
                key={m.id}
                onClick={() => setPanelMode(m.id as PanelMode)}
                className={`rounded-md py-1.5 text-[11px] font-semibold transition ${
                  panelMode === m.id ? "bg-[#243625] text-[#c1f485]" : "text-[#b3c5b8] hover:text-[#edf4eb]"
                }`}
              >
                {m.label}
              </button>
            ))}
          </div>

          {panelMode === "search" && (
            <div className="grid gap-3.5 text-sm">
              <label className="grid gap-1.5">
                <span className="text-xs text-[#b3c5b8]">Query type</span>
                <select className={control} value={type} onChange={(e) => setType(e.target.value)}>
                  <option value="knn">K-nearest (k-NN)</option>
                  <option value="nn">Single nearest (1-NN)</option>
                  <option value="radius">Radius search</option>
                  <option value="range">Range bounding box</option>
                  <option value="multi">Multi-category</option>
                  <option value="ranked">Ranked multi-criteria</option>
                </select>
              </label>

              <div className="grid grid-cols-2 gap-3">
                {(type === "knn" || type === "ranked") && (
                  <label className="grid gap-1.5">
                    <span className="text-xs text-[#b3c5b8]">Neighbours (k)</span>
                    <input type="number" min={1} max={100} className={`${control} w-full font-mono`} value={k} onChange={(e) => setK(Math.max(1, +e.target.value))} />
                  </label>
                )}

                {(type === "radius" || type === "range" || type === "multi") && (
                  <label className="grid gap-1.5">
                    <span className="text-xs text-[#b3c5b8]">Radius / half-box (km)</span>
                    <input type="number" min={0.2} max={50} step={0.5} className={`${control} w-full font-mono`} value={radius} onChange={(e) => setRadius(Math.max(0.2, +e.target.value))} />
                  </label>
                )}

                <label className="grid gap-1.5">
                  <span className="text-xs text-[#b3c5b8]">Min rating</span>
                  <input type="number" min={0} max={5} step={0.5} className={`${control} w-full font-mono`} value={minRating} onChange={(e) => setMinRating(+e.target.value)} />
                </label>

                <label className="grid gap-1.5">
                  <span className="text-xs text-[#b3c5b8]">Index geometry</span>
                  <select className={control} value={mode} onChange={(e) => setMode(e.target.value as any)}>
                    <option value="geo">3D ECEF Sphere</option>
                    <option value="plane">2D Plane</option>
                  </select>
                </label>

                <label className="grid gap-1.5">
                  <span className="text-xs text-[#b3c5b8]">Pruning rule</span>
                  <select className={control} value={prune} onChange={(e) => setPrune(e.target.value as any)}>
                    <option value="box">Bounding Box</option>
                    <option value="plane">Hyperplane</option>
                  </select>
                </label>

                <label className="grid gap-1.5">
                  <span className="text-xs text-[#b3c5b8]">Approx (1+ε)</span>
                  <input type="number" min={0} max={5} step={0.2} className={`${control} w-full font-mono`} value={eps} onChange={(e) => setEps(Math.max(0, +e.target.value))} />
                </label>
              </div>

              {type === "ranked" && (
                <div className="rounded-lg border border-[#33423d] bg-[#16201d] p-3 space-y-2">
                  <div className="font-mono text-[11px] text-[#c1f485]">RANKING WEIGHTS</div>
                  <div className="grid grid-cols-3 gap-2">
                    {[
                      { k: "d", label: "Dist" },
                      { k: "r", label: "Rating" },
                      { k: "a", label: "Open" },
                    ].map((item) => (
                      <label key={item.k} className="grid gap-1 text-xs text-[#b3c5b8]">
                        <span>{item.label}</span>
                        <input
                          type="number"
                          step={0.1}
                          min={0}
                          className="rounded-md border border-[#33423d] bg-[#111a17] px-2 py-1 font-mono text-xs text-[#edf4eb]"
                          value={w[item.k as keyof typeof w]}
                          onChange={(e) => setW({ ...w, [item.k]: +e.target.value })}
                        />
                      </label>
                    ))}
                  </div>
                </div>
              )}

              <div>
                <div className="mb-1.5 flex items-center justify-between text-xs text-[#b3c5b8]">
                  <span>Categories</span>
                  {cats.length > 0 && (
                    <button onClick={() => setCats([])} className="text-[#c1f485] hover:underline">Clear</button>
                  )}
                </div>
                <div className="flex flex-wrap gap-1.5">
                  {Object.entries(CATEGORIES).map(([cat, info]) => {
                    const active = cats.includes(cat);
                    return (
                      <button
                        key={cat}
                        onClick={() => toggleCategory(cat)}
                        className={`flex items-center gap-1.5 rounded-lg border px-2.5 py-1 text-xs font-medium transition ${
                          active ? "border-[#c1f485] bg-[#243625] text-[#c1f485]" : "border-[#33423d] bg-[#16201d] text-[#b3c5b8] hover:text-[#edf4eb]"
                        }`}
                      >
                        <span className="size-2 rounded-full" style={{ backgroundColor: info.color }} />
                        {info.label}
                      </button>
                    );
                  })}
                </div>
              </div>

              <div className="grid grid-cols-2 gap-3">
                <label className="grid gap-1 text-xs text-[#b3c5b8]">
                  Origin LAT
                  <input type="number" step={0.001} className={`${control} w-full font-mono text-xs`} value={q.lat} onChange={(e) => setQ({ ...q, lat: +e.target.value })} />
                </label>
                <label className="grid gap-1 text-xs text-[#b3c5b8]">
                  Origin LON
                  <input type="number" step={0.001} className={`${control} w-full font-mono text-xs`} value={q.lon} onChange={(e) => setQ({ ...q, lon: +e.target.value })} />
                </label>
              </div>

              <div className="flex flex-wrap gap-x-4 gap-y-2 text-xs text-[#b3c5b8]">
                <label className="flex items-center gap-2 cursor-pointer">
                  <input type="checkbox" checked={openOnly} onChange={(e) => setOpenOnly(e.target.checked)} className="size-4 accent-[#c1f485]" />
                  Open only
                </label>
                <label className="flex items-center gap-2 cursor-pointer">
                  <input type="checkbox" checked={emergencyOnly} onChange={(e) => setEmergencyOnly(e.target.checked)} className="size-4 accent-[#ff866e]" />
                  Emergency
                </label>
                <label className="flex items-center gap-2 cursor-pointer">
                  <input type="checkbox" checked={onlySaved} onChange={(e) => setOnlySaved(e.target.checked)} className="size-4 accent-[#c1f485]" />
                  Saved only ({saved.length})
                </label>
              </div>

              <div className="flex flex-wrap gap-1 pt-1">
                {LANDMARKS.map((lm) => (
                  <button
                    key={lm.name}
                    onClick={() => jumpTo(lm.lat, lm.lon)}
                    className="rounded-md border border-[#33423d] bg-[#16201d] px-2 py-1 text-[11px] text-[#b3c5b8] hover:border-[#c1f485]/60 hover:text-[#c1f485]"
                  >
                    {lm.name}
                  </button>
                ))}
              </div>

              {err && <div className="rounded-lg border border-[#ff866e]/40 bg-[#ff866e]/10 p-2.5 text-xs text-[#ff866e]">{err}</div>}

              <button
                onClick={() => runSearch()}
                disabled={loading}
                className="min-h-11 w-full rounded-lg bg-[#c1f485] px-4 text-sm font-bold text-[#14210e] hover:bg-[#d2f99f] transition flex items-center justify-center gap-2"
              >
                <IconSearch className="w-4 h-4" />
                <span>{loading ? "Searching..." : "Run spatial query"}</span>
              </button>

              <div className="grid grid-cols-2 gap-2">
                <button onClick={runCompareDuel} disabled={loading} className={`${control} flex items-center justify-center gap-1.5 text-xs font-semibold`}>
                  <IconZap className="w-3.5 h-3.5 text-[#c1f485]" />
                  4-Way Duel
                </button>
                <button onClick={runRouteAware} disabled={loading} className={`${control} flex items-center justify-center gap-1.5 text-xs font-semibold`}>
                  <IconRoute className="w-3.5 h-3.5 text-[#6cd9f0]" />
                  Route-Aware
                </button>
              </div>
            </div>
          )}

          {panelMode === "tour" && (
            <div className="grid gap-4 text-sm">
              <p className="text-xs leading-relaxed text-[#b3c5b8]">
                Select categories to visit; the 3D KD-tree chains a greedy nearest-neighbour multi-stop itinerary.
              </p>
              <div className="flex flex-wrap gap-1.5">
                {Object.entries(CATEGORIES).map(([cat, info]) => {
                  const active = tourCats.includes(cat);
                  return (
                    <button
                      key={cat}
                      onClick={() => toggleTourCat(cat)}
                      className={`flex items-center gap-1.5 rounded-lg border px-2.5 py-1.5 text-xs font-medium ${
                        active ? "border-[#6cd9f0] bg-[#172c33] text-[#6cd9f0]" : "border-[#33423d] bg-[#16201d] text-[#b3c5b8]"
                      }`}
                    >
                      <span className="size-2 rounded-full" style={{ backgroundColor: info.color }} />
                      {info.label}
                    </button>
                  );
                })}
              </div>
              <label className="flex items-center gap-2 text-xs text-[#b3c5b8] cursor-pointer">
                <input type="checkbox" checked={tourOpenOnly} onChange={(e) => setTourOpenOnly(e.target.checked)} className="size-4 accent-[#c1f485]" />
                Include only Open POIs
              </label>
              <button
                onClick={() => runTour()}
                disabled={loading}
                className="min-h-11 w-full rounded-lg bg-[#c1f485] px-4 text-sm font-bold text-[#14210e] hover:bg-[#d2f99f] flex items-center justify-center gap-2"
              >
                <IconRoute className="w-4 h-4" />
                <span>{loading ? "Planning..." : "Plan optimal tour"}</span>
              </button>
            </div>
          )}

          {panelMode === "coverage" && (
            <div className="grid gap-4 text-sm">
              <p className="text-xs leading-relaxed text-[#b3c5b8]">
                Profiles service density across concentric rings using count-only C KD-tree radius sweeps (<code className="text-[#c1f485]">cap=0</code>).
              </p>
              <div className="grid grid-cols-2 gap-2">
                {[
                  { label: "Walkable (0.5–5 km)", val: [0.5, 1.0, 2.0, 5.0] },
                  { label: "Citywide (1–10 km)", val: [1.0, 3.0, 6.0, 10.0] },
                ].map((p) => (
                  <button
                    key={p.label}
                    onClick={() => setCovRadii(p.val)}
                    className={`min-h-10 rounded-lg border px-2.5 text-xs font-medium ${
                      covRadii[0] === p.val[0] ? "border-[#c1f485] bg-[#243625] text-[#c1f485]" : "border-[#33423d] bg-[#16201d] text-[#b3c5b8]"
                    }`}
                  >
                    {p.label}
                  </button>
                ))}
              </div>
              <button
                onClick={() => runCoverage()}
                disabled={loading}
                className="min-h-11 w-full rounded-lg bg-[#c1f485] px-4 text-sm font-bold text-[#14210e] hover:bg-[#d2f99f] flex items-center justify-center gap-2"
              >
                <IconRadar className="w-4 h-4" />
                <span>{loading ? "Profiling..." : "Analyse coverage"}</span>
              </button>
            </div>
          )}

          {panelMode === "hotspots" && (
            <div className="grid gap-4 text-sm">
              <p className="text-xs leading-relaxed text-[#b3c5b8]">
                DBSCAN-style spatial clustering powered by C 3-D KD-tree radius queries to identify dense POI hubs.
              </p>
              <div className="grid grid-cols-2 gap-3">
                <label className="grid gap-1 text-xs text-[#b3c5b8]">
                  Eps radius (km)
                  <input type="number" min={0.1} max={5} step={0.1} className={`${control} font-mono`} value={hsEpsKm} onChange={(e) => setHsEpsKm(+e.target.value)} />
                </label>
                <label className="grid gap-1 text-xs text-[#b3c5b8]">
                  Min points
                  <input type="number" min={3} max={50} className={`${control} font-mono`} value={hsMinPts} onChange={(e) => setHsMinPts(+e.target.value)} />
                </label>
              </div>
              <button
                onClick={runHotspots}
                disabled={loading}
                className="min-h-11 w-full rounded-lg bg-[#c1f485] px-4 text-sm font-bold text-[#14210e] hover:bg-[#d2f99f]"
              >
                {loading ? "Clustering..." : "Detect hotspot clusters"}
              </button>
            </div>
          )}
        </section>

        {/* Place Details Card */}
        <section className={`${panel} p-5`}>
          <h2 className="font-semibold text-[#edf4eb]">{selectedPoi?.name ?? "Place details"}</h2>
          {selectedPoi ? (
            <>
              <p className="my-3 text-sm text-[#b3c5b8]">
                <span className="capitalize">{selectedPoi.category}</span> · {selectedPoi.distance_km?.toFixed(2) ?? "0.00"} km from origin
                {selectedPoi.rating ? ` · ★ ${selectedPoi.rating}` : ""}
              </p>
              <button
                className={control}
                aria-pressed={saved.includes(selectedPoi.id)}
                onClick={() => toggleSave(selectedPoi.id)}
              >
                {saved.includes(selectedPoi.id) ? "Remove saved place" : "Save place"}
              </button>
            </>
          ) : (
            <p className="mt-2 text-sm text-[#b3c5b8]">Select a marker or result row to inspect and bookmark a place.</p>
          )}
        </section>

        <p className="px-1 text-xs leading-relaxed text-[#809286]">
          {stats?.dataset_note ?? "All spatial queries run inside the compiled C11 KD-tree engine via FastAPI ctypes FFI."}
        </p>
      </aside>
    </div>
  );
}
