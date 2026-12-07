import { useEffect, useState, useMemo } from "react";
import { Bar, BarChart, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";
import { api } from "./api";
import { IconDownload } from "./Icons";

const panel = "rounded-xl border border-[#2c3c35] bg-[#111a17]";
const control = "min-h-10 rounded-lg border border-[#33423d] bg-[#16201d] px-3 text-sm text-[#e1e9e2] focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-[#c1f485]";

export default function DataTab() {
  const [s, setS] = useState<any>(null);
  const [msg, setMsg] = useState("");
  const [pts, setPts] = useState<any[]>([]);
  const [loading, setLoading] = useState(false);
  const [searchTerm, setSearchTerm] = useState("");
  const [selectedCat, setSelectedCat] = useState("all");

  const [f, setF] = useState({ name: "", category: "atm", lat: 12.9716, lon: 77.5946, rating: "4.2", open: true, emergency: false });
  const [syn, setSyn] = useState({ n: 5000, seed: 42, lat: 12.9716, lon: 77.5946, spread_km: 15.0 });

  const load = async () => {
    try {
      setS(await api("/api/dataset/stats"));
      setPts((await api("/api/points?limit=2000")).points);
    } catch (e: any) {
      setMsg("Error: " + e.message);
    }
  };

  useEffect(() => {
    load();
  }, []);

  const wrap = async (fn: () => Promise<any>) => {
    setLoading(true);
    setMsg("");
    try {
      const r = await fn();
      setMsg(typeof r === "object" ? JSON.stringify(r) : String(r));
    } catch (e: any) {
      setMsg("Error: " + e.message);
    } finally {
      setLoading(false);
      load();
    }
  };

  const upload = (file: File) => {
    const rd = new FileReader();
    rd.onload = () =>
      wrap(() =>
        api("/api/dataset/import", {
          format: file.name.endsWith(".json") ? "json" : "csv",
          content: String(rd.result),
          replace: false,
        })
      );
    rd.readAsText(file);
  };

  const catChartData = useMemo(() => {
    if (!s?.by_category) return [];
    return Object.entries(s.by_category).map(([name, count]) => ({ name, count: count as number }));
  }, [s]);

  const optimalHeight = s?.count ? Math.floor(Math.log2(s.count)) + 1 : 0;

  const filteredPts = useMemo(() => {
    return pts
      .filter((p) => {
        const matchesCat = selectedCat === "all" || p.category.toLowerCase() === selectedCat.toLowerCase();
        const matchesSearch =
          searchTerm === "" ||
          p.name.toLowerCase().includes(searchTerm.toLowerCase()) ||
          p.category.toLowerCase().includes(searchTerm.toLowerCase());
        return matchesCat && matchesSearch;
      })
      .slice(0, 150);
  }, [pts, selectedCat, searchTerm]);

  return (
    <div className="grid gap-5 lg:grid-cols-12 text-sm">
      <div className="lg:col-span-5 space-y-5">
        {s && (
          <section className={`${panel} p-5 space-y-4`}>
            <div className="flex items-center justify-between">
              <h2 className="font-semibold text-[#edf4eb]">KD-tree &amp; dataset health</h2>
              <span className="font-mono text-xs text-[#c1f485]">{s.count?.toLocaleString()} POIs</span>
            </div>

            <div className="grid grid-cols-3 gap-2.5 text-center text-xs">
              <div className="rounded-lg border border-[#33423d] bg-[#16201d] p-2.5">
                <div className="text-[#809286]">Height</div>
                <div className="mt-1 font-mono text-base font-bold text-[#c1f485]">
                  {s.geo_index?.height} <span className="text-[11px] font-normal text-[#809286]">/{optimalHeight}</span>
                </div>
              </div>
              <div className="rounded-lg border border-[#33423d] bg-[#16201d] p-2.5">
                <div className="text-[#809286]">Rebuilds</div>
                <div className="mt-1 font-mono text-base font-bold text-[#6cd9f0]">{s.geo_index?.rebuilds ?? 0}</div>
              </div>
              <div className="rounded-lg border border-[#33423d] bg-[#16201d] p-2.5">
                <div className="text-[#809286]">Memory</div>
                <div className="mt-1 font-mono text-base font-bold text-[#edf4eb]">{((s.geo_index?.memory_bytes || 0) / 1024).toFixed(1)} KB</div>
              </div>
            </div>

            {catChartData.length > 0 && (
              <div className="h-32">
                <ResponsiveContainer width="100%" height="100%">
                  <BarChart data={catChartData}>
                    <XAxis dataKey="name" tick={{ fontSize: 10, fill: "#b3c5b8" }} stroke="#33423d" />
                    <YAxis tick={{ fontSize: 10, fill: "#b3c5b8" }} stroke="#33423d" width={30} />
                    <Tooltip contentStyle={{ backgroundColor: "#111a17", borderColor: "#33423d", color: "#edf4eb", borderRadius: "8px", fontSize: "12px" }} />
                    <Bar dataKey="count" name="POIs" fill="#c1f485" radius={[4, 4, 0, 0]} />
                  </BarChart>
                </ResponsiveContainer>
              </div>
            )}
          </section>
        )}

        <section className={`${panel} p-5 space-y-3`}>
          <h2 className="font-semibold text-[#edf4eb]">Insert point of interest</h2>
          <div className="grid grid-cols-2 gap-3 text-xs">
            <label className="grid gap-1 text-[#b3c5b8]">
              Name
              <input className={control} placeholder="e.g. Apollo Hospital" value={f.name} onChange={(e) => setF({ ...f, name: e.target.value })} />
            </label>
            <label className="grid gap-1 text-[#b3c5b8]">
              Category
              <select className={control} value={f.category} onChange={(e) => setF({ ...f, category: e.target.value })}>
                <option value="hospital">Hospital</option>
                <option value="restaurant">Restaurant</option>
                <option value="atm">ATM</option>
                <option value="pharmacy">Pharmacy</option>
                <option value="petrol">Petrol</option>
                <option value="education">Education</option>
                <option value="emergency">Emergency</option>
              </select>
            </label>
            <label className="grid gap-1 text-[#b3c5b8]">
              Latitude
              <input type="number" step="0.001" className={`${control} font-mono`} value={f.lat} onChange={(e) => setF({ ...f, lat: +e.target.value })} />
            </label>
            <label className="grid gap-1 text-[#b3c5b8]">
              Longitude
              <input type="number" step="0.001" className={`${control} font-mono`} value={f.lon} onChange={(e) => setF({ ...f, lon: +e.target.value })} />
            </label>
            <label className="grid gap-1 text-[#b3c5b8]">
              Rating (0-5)
              <input type="number" step="0.1" max="5" min="0" className={`${control} font-mono`} value={f.rating} onChange={(e) => setF({ ...f, rating: e.target.value })} />
            </label>
            <div className="flex items-center gap-3 pt-4 text-[#b3c5b8]">
              <label className="flex items-center gap-1.5 cursor-pointer">
                <input type="checkbox" checked={f.open} onChange={(e) => setF({ ...f, open: e.target.checked })} className="size-4 accent-[#c1f485]" />
                <span>Open</span>
              </label>
              <label className="flex items-center gap-1.5 cursor-pointer">
                <input type="checkbox" checked={f.emergency} onChange={(e) => setF({ ...f, emergency: e.target.checked })} className="size-4 accent-[#ff866e]" />
                <span>Emergency</span>
              </label>
            </div>
          </div>
          <button onClick={() => wrap(() => api("/api/points", { ...f, rating: f.rating === "" ? null : +f.rating }))} disabled={loading} className="min-h-11 w-full rounded-lg bg-[#c1f485] text-sm font-bold text-[#14210e] hover:bg-[#d2f99f]">
            Insert into KD-tree
          </button>
        </section>

        <section className={`${panel} p-5 space-y-3`}>
          <h2 className="font-semibold text-[#edf4eb]">Synthetic dataset generator</h2>
          <div className="grid grid-cols-3 gap-2 text-xs">
            <label className="grid gap-1 text-[#b3c5b8]">
              Points (N)
              <input type="number" className={`${control} font-mono`} value={syn.n} onChange={(e) => setSyn({ ...syn, n: +e.target.value })} />
            </label>
            <label className="grid gap-1 text-[#b3c5b8]">
              Seed
              <input type="number" className={`${control} font-mono`} value={syn.seed} onChange={(e) => setSyn({ ...syn, seed: +e.target.value })} />
            </label>
            <label className="grid gap-1 text-[#b3c5b8]">
              Spread (km)
              <input type="number" className={`${control} font-mono`} value={syn.spread_km} onChange={(e) => setSyn({ ...syn, spread_km: +e.target.value })} />
            </label>
          </div>
          <div className="flex gap-2">
            <button onClick={() => wrap(() => api("/api/dataset/synthetic", { ...syn, replace: true }))} disabled={loading} className={`${control} flex-1 font-semibold text-[#c1f485]`}>
              Generate
            </button>
            <button onClick={() => wrap(() => api("/api/dataset/reset", {}))} disabled={loading} className={control}>
              Reset sample
            </button>
          </div>
        </section>

        <div className={`${panel} p-4 flex items-center justify-between text-xs`}>
          <label className={`${control} inline-flex items-center cursor-pointer`}>
            <span>Import CSV / JSON</span>
            <input type="file" accept=".csv,.json" className="hidden" onChange={(e) => e.target.files?.[0] && upload(e.target.files[0])} />
          </label>
          <a href="/api/dataset/export" download="geosearch_dataset.csv" className={`${control} inline-flex items-center gap-1.5`}>
            <IconDownload className="w-3.5 h-3.5 text-[#c1f485]" /> Export CSV
          </a>
        </div>

        {msg && <div className="rounded-lg border border-[#33423d] bg-[#16201d] p-3 font-mono text-xs break-all text-[#c1f485]">{msg}</div>}
      </div>

      <section className={`lg:col-span-7 ${panel} p-5 flex flex-col h-[760px]`}>
        <div className="flex flex-wrap items-center justify-between gap-2 mb-3">
          <div>
            <h2 className="font-semibold text-[#edf4eb]">Indexed locations</h2>
            <span className="text-xs text-[#809286]">Showing up to 150 matching POIs</span>
          </div>
          <div className="flex gap-2">
            <input placeholder="Filter by name..." className={control} value={searchTerm} onChange={(e) => setSearchTerm(e.target.value)} />
            <select className={control} value={selectedCat} onChange={(e) => setSelectedCat(e.target.value)}>
              <option value="all">All categories</option>
              <option value="hospital">Hospital</option>
              <option value="restaurant">Restaurant</option>
              <option value="atm">ATM</option>
              <option value="pharmacy">Pharmacy</option>
              <option value="petrol">Petrol</option>
              <option value="education">Education</option>
              <option value="emergency">Emergency</option>
            </select>
          </div>
        </div>

        <div className="flex-1 overflow-y-auto rounded-lg border border-[#2c3c35]">
          <table className="w-full text-left text-xs border-collapse">
            <thead className="sticky top-0 border-b border-[#2c3c35] bg-[#16201d] font-mono text-[#809286]">
              <tr>
                <th className="py-2.5 px-3">ID</th>
                <th className="py-2.5 px-3">Name</th>
                <th className="py-2.5 px-3">Category</th>
                <th className="py-2.5 px-3">Coords</th>
                <th className="py-2.5 px-3">Status</th>
                <th className="py-2.5 px-3 text-right">Action</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-[#26362e]">
              {filteredPts.map((p) => (
                <tr key={p.id} className="hover:bg-[#1a2920]">
                  <td className="py-2.5 px-3 font-mono text-[#809286]">{p.id}</td>
                  <td className="py-2.5 px-3 font-medium text-[#edf4eb]">{p.name}</td>
                  <td className="py-2.5 px-3">
                    <span className="capitalize rounded border border-[#33423d] bg-[#16201d] px-2 py-0.5 text-[11px] text-[#b3c5b8]">{p.category}</span>
                  </td>
                  <td className="py-2.5 px-3 font-mono text-[#b3c5b8]">
                    {p.lat.toFixed(4)}, {p.lon.toFixed(4)}
                  </td>
                  <td className="py-2.5 px-3">
                    <button
                      onClick={() => wrap(() => api(`/api/points/${p.id}`, { open: !p.open }, "PATCH"))}
                      className={`rounded px-2 py-0.5 font-mono text-[11px] ${p.open ? "bg-[#243625] text-[#c1f485]" : "bg-[#2e1c1b] text-[#ff866e]"}`}
                    >
                      {p.open ? "Open" : "Closed"}
                    </button>
                  </td>
                  <td className="py-2.5 px-3 text-right">
                    <button onClick={() => wrap(() => api(`/api/points/${p.id}`, undefined, "DELETE"))} className="font-semibold text-[#ff866e] hover:underline px-2">
                      Delete
                    </button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </section>
    </div>
  );
}
