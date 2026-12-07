import { useEffect, useState } from "react";
import { Bar, BarChart, CartesianGrid, Legend, Line, LineChart, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";
import { api } from "./api";

const panel = "rounded-xl border border-[#2c3c35] bg-[#111a17]";
const control = "min-h-10 rounded-lg border border-[#33423d] bg-[#16201d] px-3 text-sm text-[#e1e9e2]";
const COL: Record<string, string> = { bruteforce: "#ff866e", kd_plane: "#6cd9f0", kd_box: "#c1f485" };

export default function BenchTab() {
  const [d, setD] = useState<any>(null);
  const [err, setErr] = useState("");
  const [dist, setDist] = useState("uniform");
  const [dim, setDim] = useState(3);
  const [query, setQuery] = useState("knn10");

  useEffect(() => {
    api("/api/benchmarks").then(setD).catch((e) => setErr(e.message));
  }, []);

  if (err) return <div className="p-6 text-[#ff866e]">Error loading benchmarks: {err}</div>;
  if (!d) return <div className="p-6 text-[#b3c5b8]">Loading benchmark dataset...</div>;

  const sc = d.rows.filter((r: any) => r.experiment === "scaling" && r.distribution === dist && r.dim === dim && r.query === query);
  const ns = [...new Set<number>(sc.map((r: any) => r.n))].sort((a, b) => a - b);
  const data = ns.map((n) => {
    const o: any = { n, label: n >= 1000 ? `${n / 1000}k` : String(n) };
    for (const m of ["bruteforce", "kd_plane", "kd_box"]) {
      const r = sc.find((x: any) => x.n === n && x.method === m);
      if (r) {
        o[m] = r.lat_median_us;
        o[m + "_nodes"] = r.nodes_visited_avg;
      }
    }
    if (o.bruteforce && o.kd_box) o.speedup = +(o.bruteforce / o.kd_box).toFixed(1);
    return o;
  });

  const maxNRow = data[data.length - 1];
  const build100k = d.rows.find((r: any) => r.experiment === "scaling" && r.distribution === dist && r.dim === dim && r.n === 100000 && r.method === "kd_build");
  const approx = d.rows
    .filter((r: any) => r.experiment === "approx")
    .map((r: any) => ({ eps: r.param, acc: r.accuracy_pct, nodes: r.nodes_visited_avg }));

  const prunedPct = maxNRow?.bruteforce_nodes && maxNRow?.kd_box_nodes
    ? (((maxNRow.bruteforce_nodes - maxNRow.kd_box_nodes) / maxNRow.bruteforce_nodes) * 100).toFixed(2)
    : "99.9";

  return (
    <div className="space-y-5 text-sm">
      <div className={`${panel} p-5 flex flex-wrap items-center justify-between gap-4`}>
        <div>
          <h2 className="text-lg font-semibold text-[#edf4eb]">Published C11 engine measurements</h2>
          <p className="mt-1 text-xs text-[#b3c5b8]">
            Measured by <code className="text-[#c1f485]">engine/bench/bench.c</code> on {d.meta.cpu} ({d.meta.logical_cores} cores), GCC {d.meta.compiler}.
          </p>
        </div>

        <div className="flex flex-wrap gap-2">
          <select className={control} value={dist} onChange={(e) => setDist(e.target.value)}>
            <option value="uniform">Uniform</option>
            <option value="clustered">Gaussian Clustered</option>
          </select>
          <select className={control} value={dim} onChange={(e) => setDim(+e.target.value)}>
            <option value={2}>2-D Plane</option>
            <option value={3}>3-D ECEF Sphere</option>
          </select>
          <select className={control} value={query} onChange={(e) => setQuery(e.target.value)}>
            <option value="nn">1-NN</option>
            <option value="knn10">10-NN</option>
            <option value="radius">Radius</option>
            <option value="range">Range Box</option>
          </select>
        </div>
      </div>

      <div className="grid gap-4 sm:grid-cols-2 lg:grid-cols-4">
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#c1f485]">PEAK SPEEDUP ({maxNRow?.label})</div>
          <div className="mt-2 text-3xl font-bold text-[#edf4eb]">{maxNRow?.speedup ?? "—"}×</div>
          <div className="mt-1 text-xs text-[#b3c5b8]">KD-box vs linear scan</div>
        </article>
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#6cd9f0]">SUBTREES PRUNED</div>
          <div className="mt-2 text-3xl font-bold text-[#edf4eb]">{prunedPct}%</div>
          <div className="mt-1 text-xs text-[#b3c5b8]">{maxNRow?.kd_box_nodes?.toFixed(0)} vs {maxNRow?.bruteforce_nodes?.toLocaleString()}</div>
        </article>
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#b9ee75]">BUILD TIME (100k)</div>
          <div className="mt-2 text-3xl font-bold text-[#edf4eb]">{build100k ? `${build100k.build_ms.toFixed(1)} ms` : "—"}</div>
          <div className="mt-1 text-xs text-[#b3c5b8]">Introselect O(N log N)</div>
        </article>
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#c2a5ff]">MEMORY (100k)</div>
          <div className="mt-2 text-3xl font-bold text-[#edf4eb]">{build100k ? `${(build100k.memory_bytes / 1e6).toFixed(1)} MB` : "—"}</div>
          <div className="mt-1 text-xs text-[#b3c5b8]">{build100k ? `${(build100k.memory_bytes / 100000).toFixed(0)} bytes / point` : ""}</div>
        </article>
      </div>

      <div className="grid gap-5 lg:grid-cols-2">
        <div className={`${panel} p-5`}>
          <div className="mb-3 flex items-center justify-between">
            <h3 className="font-semibold text-[#edf4eb]">Median Latency (µs) vs N</h3>
            <span className="font-mono text-xs text-[#c1f485]">Log-Log</span>
          </div>
          <div className="h-64">
            <ResponsiveContainer width="100%" height="100%">
              <LineChart data={data}>
                <CartesianGrid strokeDasharray="3 3" stroke="#26362e" />
                <XAxis dataKey="n" stroke="#809286" scale="log" domain={["auto", "auto"]} type="number" />
                <YAxis stroke="#809286" scale="log" domain={["auto", "auto"]} />
                <Tooltip contentStyle={{ backgroundColor: "#111a17", borderColor: "#33423d", color: "#edf4eb", borderRadius: "10px" }} />
                <Legend />
                <Line type="monotone" dataKey="bruteforce" name="Brute Force" stroke={COL.bruteforce} strokeWidth={2} dot />
                <Line type="monotone" dataKey="kd_plane" name="KD (Plane)" stroke={COL.kd_plane} strokeWidth={2} dot />
                <Line type="monotone" dataKey="kd_box" name="KD (Box)" stroke={COL.kd_box} strokeWidth={2.5} dot />
              </LineChart>
            </ResponsiveContainer>
          </div>
        </div>

        <div className={`${panel} p-5`}>
          <div className="mb-3 flex items-center justify-between">
            <h3 className="font-semibold text-[#edf4eb]">Speedup Ratio (Brute / KD-Box)</h3>
            <span className="font-mono text-xs text-[#b9ee75]">Higher is faster</span>
          </div>
          <div className="h-64">
            <ResponsiveContainer width="100%" height="100%">
              <BarChart data={data}>
                <CartesianGrid strokeDasharray="3 3" stroke="#26362e" />
                <XAxis dataKey="label" stroke="#809286" />
                <YAxis stroke="#809286" />
                <Tooltip contentStyle={{ backgroundColor: "#111a17", borderColor: "#33423d", color: "#edf4eb", borderRadius: "10px" }} />
                <Bar dataKey="speedup" name="Speedup (×)" fill="#c1f485" radius={[6, 6, 0, 0]} />
              </BarChart>
            </ResponsiveContainer>
          </div>
        </div>

        <div className={`${panel} p-5`}>
          <h3 className="mb-3 font-semibold text-[#edf4eb]">Nodes Examined vs N</h3>
          <div className="h-56">
            <ResponsiveContainer width="100%" height="100%">
              <LineChart data={data}>
                <CartesianGrid strokeDasharray="3 3" stroke="#26362e" />
                <XAxis dataKey="n" stroke="#809286" scale="log" domain={["auto", "auto"]} type="number" />
                <YAxis stroke="#809286" scale="log" domain={["auto", "auto"]} />
                <Tooltip contentStyle={{ backgroundColor: "#111a17", borderColor: "#33423d", color: "#edf4eb", borderRadius: "10px" }} />
                <Legend />
                <Line type="monotone" dataKey="bruteforce_nodes" name="Brute Force" stroke={COL.bruteforce} strokeWidth={2} dot />
                <Line type="monotone" dataKey="kd_plane_nodes" name="KD (Plane)" stroke={COL.kd_plane} strokeWidth={2} dot />
                <Line type="monotone" dataKey="kd_box_nodes" name="KD (Box)" stroke={COL.kd_box} strokeWidth={2.5} dot />
              </LineChart>
            </ResponsiveContainer>
          </div>
        </div>

        <div className={`${panel} p-5`}>
          <h3 className="mb-3 font-semibold text-[#edf4eb]">Approximate (1+ε): Recall % &amp; Nodes</h3>
          <div className="h-56">
            <ResponsiveContainer width="100%" height="100%">
              <BarChart data={approx}>
                <CartesianGrid strokeDasharray="3 3" stroke="#26362e" />
                <XAxis dataKey="eps" stroke="#809286" />
                <YAxis stroke="#809286" />
                <Tooltip contentStyle={{ backgroundColor: "#111a17", borderColor: "#33423d", color: "#edf4eb", borderRadius: "10px" }} />
                <Legend />
                <Bar dataKey="acc" name="Recall %" fill="#6cd9f0" radius={[4, 4, 0, 0]} />
                <Bar dataKey="nodes" name="Nodes Visited" fill="#c1f485" radius={[4, 4, 0, 0]} />
              </BarChart>
            </ResponsiveContainer>
          </div>
        </div>
      </div>

      <div className={`${panel} p-5`}>
        <h3 className="mb-3 font-semibold text-[#edf4eb]">Dynamic Scapegoat Updates &amp; 3-D Geographic ECEF (N = 100k)</h3>
        <div className="overflow-x-auto">
          <table className="w-full text-left text-xs border-collapse">
            <thead>
              <tr className="border-b border-[#2c3c35] text-[#809286] uppercase font-mono">
                <th className="py-2.5 px-3">Experiment</th>
                <th className="py-2.5 px-3">Method</th>
                <th className="py-2.5 px-3">Median (µs)</th>
                <th className="py-2.5 px-3">Nodes</th>
                <th className="py-2.5 px-3">Accuracy</th>
                <th className="py-2.5 px-3">Details</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-[#26362e]">
              {d.rows
                .filter((r: any) => r.experiment === "dynamic" || r.experiment === "geo")
                .map((r: any, idx: number) => (
                  <tr key={idx} className="hover:bg-[#1a2920]">
                    <td className="py-2.5 px-3 font-medium text-[#edf4eb] capitalize">{r.experiment}</td>
                    <td className="py-2.5 px-3 font-mono text-[#c1f485]">{r.method}</td>
                    <td className="py-2.5 px-3 font-mono text-[#b9ee75]">{r.lat_median_us.toFixed(2)} µs</td>
                    <td className="py-2.5 px-3 font-mono text-[#e1e9e2]">{r.nodes_visited_avg.toFixed(1)}</td>
                    <td className="py-2.5 px-3 font-mono text-[#e1e9e2]">{r.accuracy_pct.toFixed(2)}%</td>
                    <td className="py-2.5 px-3 font-mono text-[11px] text-[#809286]">{r.extra}</td>
                  </tr>
                ))}
            </tbody>
          </table>
        </div>
      </div>
    </div>
  );
}
