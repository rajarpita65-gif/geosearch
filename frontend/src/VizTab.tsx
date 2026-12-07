import { useMemo, useState, useEffect, useRef } from "react";
import { api } from "./api";

const panel = "rounded-xl border border-[#2c3c35] bg-[#111a17]";
const control = "min-h-10 rounded-lg border border-[#33423d] bg-[#16201d] px-3 text-sm text-[#e1e9e2] hover:border-[#4b6158] focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-[#c1f485]";

export default function VizTab() {
  const [type, setType] = useState("knn");
  const [k, setK] = useState(5);
  const [prune, setPrune] = useState("box");
  const [eps, setEps] = useState(0);
  const [cat, setCat] = useState("");
  const [lat, setLat] = useState(12.9716);
  const [lon, setLon] = useState(77.5946);
  const [radius, setRadius] = useState(1.5);
  const [cap] = useState(5000);
  const [d, setD] = useState<any>(null);
  const [step, setStep] = useState(0);
  const [isPlaying, setIsPlaying] = useState(false);
  const [speed, setSpeed] = useState(90);
  const [err, setErr] = useState("");
  const svgRef = useRef<SVGSVGElement | null>(null);

  const run = async (overrideLat?: number, overrideLon?: number, overridePrune?: string) => {
    const qLat = overrideLat ?? lat;
    const qLon = overrideLon ?? lon;
    const qPrune = overridePrune ?? prune;
    setErr("");
    setIsPlaying(false);
    try {
      const r = await api("/api/viz/query", {
        lat: qLat,
        lon: qLon,
        type,
        k,
        radius_km: radius,
        prune: qPrune,
        eps,
        trace_cap: cap,
        categories: cat ? [cat] : [],
      });
      setD(r);
      setStep(r.events.length);
    } catch (e: any) {
      setErr(e.message);
    }
  };

  useEffect(() => {
    run();
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  useEffect(() => {
    let timer: any = null;
    if (isPlaying && d?.events?.length) {
      timer = setInterval(() => {
        setStep((prev) => {
          if (prev >= d.events.length) {
            setIsPlaying(false);
            return prev;
          }
          return prev + 1;
        });
      }, speed);
    }
    return () => clearInterval(timer);
  }, [isPlaying, d, speed]);

  const geom = useMemo(() => {
    if (!d?.nodes?.length) return null;
    const xs = d.nodes.map((n: any) => n.x_km);
    const ys = d.nodes.map((n: any) => n.y_km);
    const x0 = Math.min(...xs, d.query.x_km);
    const x1 = Math.max(...xs, d.query.x_km);
    const y0 = Math.min(...ys, d.query.y_km);
    const y1 = Math.max(...ys, d.query.y_km);
    const W = 820, H = 500, pad = 30;
    const sx = (x: number) => pad + ((x - x0) / (x1 - x0 || 1)) * (W - 2 * pad);
    const sy = (y: number) => H - pad - ((y - y0) / (y1 - y0 || 1)) * (H - 2 * pad);
    const invX = (px: number) => x0 + ((px - pad) / (W - 2 * pad)) * (x1 - x0 || 1);
    const invY = (py: number) => y0 + ((H - pad - py) / (H - 2 * pad)) * (y1 - y0 || 1);

    const bySlot: Record<number, any> = {};
    d.nodes.forEach((n: any) => (bySlot[n.slot] = n));
    const lines: any[] = [];
    const depthCounts: Record<number, number> = {};
    const walk = (slot: number, bx0: number, bx1: number, by0: number, by1: number, depth: number) => {
      if (slot < 0 || !bySlot[slot]) return;
      depthCounts[depth] = (depthCounts[depth] || 0) + 1;
      const n = bySlot[slot];
      if (n.axis === 0) {
        lines.push({ slot, axis: 0, depth, x1: n.x_km, y1: by0, x2: n.x_km, y2: by1 });
        walk(n.left, bx0, n.x_km, by0, by1, depth + 1);
        walk(n.right, n.x_km, bx1, by0, by1, depth + 1);
      } else {
        lines.push({ slot, axis: 1, depth, x1: bx0, y1: n.y_km, x2: bx1, y2: n.y_km });
        walk(n.left, bx0, bx1, by0, n.y_km, depth + 1);
        walk(n.right, bx0, bx1, n.y_km, by1, depth + 1);
      }
    };
    walk(d.root_slot ?? d.nodes[0].slot, x0, x1, y0, y1, 0);
    const depths = Object.entries(depthCounts).map(([dp, cnt]) => ({ depth: Number(dp), count: cnt })).sort((a, b) => a.depth - b.depth);
    return { sx, sy, invX, invY, W, H, lines, bySlot, depths };
  }, [d]);

  const handleSvgClick = (e: React.MouseEvent<SVGSVGElement>) => {
    if (!geom || !svgRef.current) return;
    const rect = svgRef.current.getBoundingClientRect();
    const px = ((e.clientX - rect.left) / rect.width) * geom.W;
    const py = ((e.clientY - rect.top) / rect.height) * geom.H;
    const lat0 = 12.9716;
    const newLat = +(geom.invY(py) / 111.32).toFixed(4);
    const newLon = +(geom.invX(px) / (111.32 * Math.cos((lat0 * Math.PI) / 180))).toFixed(4);
    if (Math.abs(newLat) <= 89 && Math.abs(newLon) <= 179) {
      setLat(newLat);
      setLon(newLon);
      run(newLat, newLon);
    }
  };

  const state = useMemo(() => {
    const visited = new Set<number>();
    const accepted = new Set<number>();
    const pruned = new Set<number>();
    if (d) {
      d.events.slice(0, step).forEach((e: any) => {
        if (e.type === "visit") visited.add(e.node);
        else if (e.type === "accept") accepted.add(e.node);
        else pruned.add(e.node);
      });
    }
    return { visited, accepted, pruned };
  }, [d, step]);

  const currentEvent = d?.events?.[step - 1];
  const pruneRatio = d?.stats
    ? (((d.stats.pruned_subtrees || 0) / Math.max(1, (d.stats.nodes_visited || 0) + (d.stats.pruned_subtrees || 0))) * 100).toFixed(1)
    : "0.0";

  return (
    <div className="grid items-start gap-5 xl:grid-cols-[minmax(0,1fr)_360px]">
      <div className="grid min-w-0 gap-5">
        <section className={`${panel} overflow-hidden`}>
          <div className="flex flex-wrap items-center justify-between gap-2 border-b border-[#2c3c35] px-5 py-3.5">
            <h2 className="font-semibold text-[#edf4eb]">
              2-D space partition <span className="ml-2 font-normal text-[#b3c5b8]">/ click canvas to move query</span>
            </h2>
            <span className="font-mono text-xs text-[#c1f485]">{d?.sample_size ?? 400} SAMPLED NODES</span>
          </div>

          {geom && (
            <svg ref={svgRef} viewBox={`0 0 ${geom.W} ${geom.H}`} onClick={handleSvgClick} className="block w-full cursor-crosshair bg-[#17231f]">
              {geom.lines.map((l: any) => (
                <line
                  key={`${l.slot}-${l.axis}-${l.depth}`}
                  x1={geom.sx(l.x1)}
                  y1={geom.sy(l.y1)}
                  x2={geom.sx(l.x2)}
                  y2={geom.sy(l.y2)}
                  stroke={l.axis === 0 ? "#6cd9f0" : "#c1f485"}
                  strokeWidth={Math.max(0.7, 2 - l.depth * 0.2)}
                  strokeOpacity={Math.max(0.2, 0.72 - l.depth * 0.08)}
                />
              ))}

              {d.nodes.map((n: any) => {
                const isAcc = state.accepted.has(n.slot);
                const isVis = state.visited.has(n.slot);
                const isPrun = state.pruned.has(n.slot);
                const isCur = currentEvent?.node === n.slot;
                const color = isAcc ? "#b9ee75" : isVis ? "#6cd9f0" : "#5e7266";
                const cx = geom.sx(n.x_km);
                const cy = geom.sy(n.y_km);
                return (
                  <g key={n.slot}>
                    {isCur && <circle cx={cx} cy={cy} r={11} fill="none" stroke="#c1f485" strokeWidth={2} />}
                    <circle cx={cx} cy={cy} r={isAcc ? 6.5 : isVis ? 4 : 2.6} fill={color} stroke={isAcc ? "#0a110e" : undefined} strokeWidth={1.5} />
                    {isPrun && (
                      <text x={cx - 4} y={cy + 4} fill="#ff866e" fontSize={11} fontWeight="bold">
                        ✕
                      </text>
                    )}
                  </g>
                );
              })}

              <circle cx={geom.sx(d.query.x_km)} cy={geom.sy(d.query.y_km)} r={12} fill="#0a110e" fillOpacity={0.55} stroke="#c1f485" strokeWidth={2} />
              <circle cx={geom.sx(d.query.x_km)} cy={geom.sy(d.query.y_km)} r={3.5} fill="#c1f485" />
            </svg>
          )}

          <div className="flex flex-wrap gap-x-6 gap-y-2 border-t border-[#2c3c35] px-5 py-3.5 text-xs text-[#b3c5b8]">
            <span className="flex items-center gap-2"><span className="size-2.5 rounded-full bg-[#6cd9f0]" /> Visited</span>
            <span className="flex items-center gap-2"><span className="size-2.5 rounded-full bg-[#b9ee75]" /> Accepted</span>
            <span className="flex items-center gap-1.5 font-bold text-[#ff866e]">✕ Pruned</span>
            <span className="flex items-center gap-2"><span className="h-0.5 w-3.5 bg-[#6cd9f0]" /> X-split</span>
            <span className="flex items-center gap-2"><span className="h-0.5 w-3.5 bg-[#c1f485]" /> Y-split</span>
          </div>
        </section>

        {d && (
          <section className={`${panel} p-5`}>
            <div className="flex flex-wrap items-center justify-between gap-3">
              <div>
                <h2 className="font-semibold text-[#edf4eb]">Traversal replay</h2>
                <p className="mt-1 font-mono text-xs text-[#b3c5b8]">
                  Step {step} / {d.events.length} · Visited {d.stats.nodes_visited} · Pruned {d.stats.pruned_subtrees} ({pruneRatio}% saved)
                </p>
              </div>
              <div className="flex items-center gap-1.5">
                {[180, 90, 30].map((s) => (
                  <button
                    key={s}
                    onClick={() => setSpeed(s)}
                    className={`rounded-md px-2.5 py-1 font-mono text-xs ${speed === s ? "bg-[#243625] text-[#c1f485]" : "bg-[#16201d] text-[#b3c5b8]"}`}
                  >
                    {s === 180 ? "0.5×" : s === 90 ? "1×" : "3×"}
                  </button>
                ))}
              </div>
            </div>

            <input type="range" min={0} max={d.events.length} value={step} onChange={(e) => setStep(+e.target.value)} className="my-4 w-full accent-[#c1f485]" />

            <div className="flex flex-wrap gap-2">
              <button onClick={() => setStep(0)} className={control}>Start</button>
              <button onClick={() => setStep(Math.max(0, step - 1))} className={control}>Previous node</button>
              <button
                onClick={() => {
                  if (!isPlaying && step >= d.events.length) setStep(0);
                  setIsPlaying(!isPlaying);
                }}
                className="min-h-10 rounded-lg bg-[#c1f485] px-4 text-sm font-bold text-[#14210e] hover:bg-[#d2f99f]"
              >
                {isPlaying ? "Pause" : "Play trace"}
              </button>
              <button onClick={() => setStep(Math.min(d.events.length, step + 1))} className={control}>Next node</button>
              <button onClick={() => setStep(d.events.length)} className={control}>End</button>
            </div>
          </section>
        )}
      </div>

      <aside className="grid gap-5">
        <section className={`${panel} p-5 space-y-3.5 text-sm`}>
          <h2 className="text-lg font-semibold text-[#edf4eb]">Trace parameters</h2>
          <div className="grid grid-cols-2 gap-3">
            <label className="grid gap-1 text-xs text-[#b3c5b8]">
              Query type
              <select className={control} value={type} onChange={(e) => setType(e.target.value)}>
                <option value="knn">k-NN</option>
                <option value="nn">1-NN</option>
                <option value="radius">Radius</option>
              </select>
            </label>
            <label className="grid gap-1 text-xs text-[#b3c5b8]">
              Category
              <select className={control} value={cat} onChange={(e) => setCat(e.target.value)}>
                <option value="">All POIs</option>
                <option value="hospital">Hospital</option>
                <option value="restaurant">Restaurant</option>
                <option value="atm">ATM</option>
                <option value="pharmacy">Pharmacy</option>
              </select>
            </label>
            <label className="grid gap-1 text-xs text-[#b3c5b8]">
              k
              <input type="number" min={1} max={20} className={`${control} w-full font-mono`} value={k} onChange={(e) => setK(+e.target.value)} />
            </label>
            <label className="grid gap-1 text-xs text-[#b3c5b8]">
              Radius (km)
              <input type="number" step={0.5} className={`${control} w-full font-mono`} value={radius} onChange={(e) => setRadius(+e.target.value)} />
            </label>
            <label className="grid gap-1 text-xs text-[#b3c5b8]">
              Pruning rule
              <select className={control} value={prune} onChange={(e) => setPrune(e.target.value)}>
                <option value="box">Bounding Box</option>
                <option value="plane">Hyperplane</option>
              </select>
            </label>
            <label className="grid gap-1 text-xs text-[#b3c5b8]">
              Approx ε
              <input type="number" min={0} max={5} step={0.2} className={`${control} w-full font-mono`} value={eps} onChange={(e) => setEps(Math.max(0, +e.target.value))} />
            </label>
          </div>
          <button onClick={() => run()} className="min-h-11 w-full rounded-lg bg-[#c1f485] text-sm font-bold text-[#14210e] hover:bg-[#d2f99f]">
            Run C trace
          </button>
          {err && <div className="rounded-lg border border-[#ff866e]/40 bg-[#ff866e]/10 p-2 text-xs text-[#ff866e]">{err}</div>}
        </section>

        {currentEvent && (
          <section className={`${panel} p-5 space-y-2 text-xs font-mono`}>
            <div className="text-[#c1f485]">ACTIVE EVENT</div>
            <div className="flex items-center justify-between text-sm text-[#edf4eb]">
              <span className={currentEvent.type === "accept" ? "text-[#b9ee75]" : currentEvent.type === "visit" ? "text-[#6cd9f0]" : "text-[#ff866e]"}>
                {currentEvent.type.toUpperCase()}
              </span>
              <span>Node #{currentEvent.node}</span>
              {currentEvent.axis >= 0 && <span className="text-[#b3c5b8]">Split {currentEvent.axis === 0 ? "X" : "Y"}</span>}
            </div>
          </section>
        )}

        {geom && geom.depths.length > 0 && (
          <section className={`${panel} p-5 space-y-2.5 text-xs`}>
            <div className="flex items-center justify-between">
              <span className="font-mono text-[#c1f485]">TREE DEPTH BALANCE</span>
              <span className="font-mono text-[#b3c5b8]">Height {geom.depths.length}</span>
            </div>
            <div className="space-y-1">
              {geom.depths.map((dp: any) => {
                const maxNodes = Math.max(...geom.depths.map((x: any) => x.count));
                return (
                  <div key={dp.depth} className="flex items-center gap-2 font-mono text-[11px]">
                    <span className="w-7 text-[#809286]">L{dp.depth}</span>
                    <div className="h-1.5 flex-1 rounded-full bg-[#0a110e] overflow-hidden">
                      <div className="h-full rounded-full bg-[#6cd9f0]" style={{ width: `${(dp.count / maxNodes) * 100}%` }} />
                    </div>
                    <span className="w-8 text-right text-[#e1e9e2]">{dp.count}</span>
                  </div>
                );
              })}
            </div>
          </section>
        )}
      </aside>
    </div>
  );
}
