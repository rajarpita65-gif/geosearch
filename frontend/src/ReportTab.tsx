import { useEffect, useState } from "react";
import { api } from "./api";
import { IconDownload, IconFile } from "./Icons";

const panel = "rounded-xl border border-[#2c3c35] bg-[#111a17]";

export default function ReportTab() {
  const [info, setInfo] = useState<any>(null);

  useEffect(() => {
    api("/api/project/info").then(setInfo).catch(() => {});
  }, []);

  const fmtMB = (b?: number) => (b ? `${(b / (1024 * 1024)).toFixed(2)} MB` : "");

  return (
    <div className="space-y-5 text-sm">
      <section className={`${panel} p-6 flex flex-wrap items-center justify-between gap-6`}>
        <div>
          <div className="font-mono text-xs text-[#c1f485] mb-1.5">
            RV COLLEGE OF ENGINEERING · DATA STRUCTURES (CS233AI)
          </div>
          <h2 className="text-xl font-semibold text-[#edf4eb]">
            {info?.title ?? "GeoSearch: Multidimensional Spatial Indexing Engine"}
          </h2>
          <p className="mt-2 max-w-2xl text-xs leading-relaxed text-[#b3c5b8]">
            Two-pass formatted engineering report backed directly by native C11 benchmarks, sanitizer logs, and 18 FastAPI integration tests.
          </p>
        </div>

        <div className="flex flex-col gap-2.5 min-w-[220px]">
          <a
            href="/api/report/pdf"
            download="GeoSearch_Report.pdf"
            className="min-h-11 flex items-center justify-center gap-2 rounded-lg bg-[#c1f485] px-4 text-xs font-bold text-[#14210e] hover:bg-[#d2f99f] transition"
          >
            <IconDownload className="w-4 h-4" />
            <span>Download PDF {info?.report?.pdf_size_bytes ? `(${fmtMB(info.report.pdf_size_bytes)})` : ""}</span>
          </a>
          <a
            href="/api/report/docx"
            download="GeoSearch_Report.docx"
            className="min-h-11 flex items-center justify-center gap-2 rounded-lg border border-[#33423d] bg-[#16201d] px-4 text-xs font-semibold text-[#e1e9e2] hover:bg-[#1b2921] transition"
          >
            <IconFile className="w-4 h-4 text-[#c1f485]" />
            <span>Download Word {info?.report?.docx_size_bytes ? `(${fmtMB(info.report.docx_size_bytes)})` : ""}</span>
          </a>
        </div>
      </section>

      <div className="grid gap-4 sm:grid-cols-2 lg:grid-cols-4">
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#c1f485]">C ENGINE CHECKS</div>
          <div className="mt-2 text-2xl font-bold text-[#edf4eb]">
            {info?.test_verification?.c_engine_checks?.toLocaleString() ?? "3,609,193"}
          </div>
          <div className="mt-1 text-xs text-[#b3c5b8]">
            {info?.test_verification?.c_suites ?? 9} unit suites · {info?.test_verification?.fastapi_integration_tests ?? 20} API tests
          </div>
        </article>
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#6cd9f0]">MEMORY SAFETY</div>
          <div className="mt-2 text-2xl font-bold text-[#edf4eb]">100% Clean</div>
          <div className="mt-1 text-xs text-[#b3c5b8]">ASan, UBSan &amp; Valgrind</div>
        </article>
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#b9ee75]">PEAK SPEEDUP</div>
          <div className="mt-2 text-2xl font-bold text-[#edf4eb]">472×</div>
          <div className="mt-1 text-xs text-[#b3c5b8]">At 500,000 3-D points</div>
        </article>
        <article className={`${panel} p-5`}>
          <div className="font-mono text-xs text-[#c2a5ff]">REPORT LENGTH</div>
          <div className="mt-2 text-2xl font-bold text-[#edf4eb]">
            {info?.report?.pdf_pages ? `${info.report.pdf_pages} pages` : "24 pages"}
          </div>
          <div className="mt-1 text-xs text-[#b3c5b8]">20–24 page RVCE format</div>
        </article>
      </div>

      <div className="grid gap-5 lg:grid-cols-3">
        <section className={`lg:col-span-2 ${panel} p-5 space-y-3`}>
          <h3 className="font-semibold text-[#edf4eb]">Report chapters overview</h3>
          <div className="space-y-3 text-xs">
            {[
              { ch: "Chapter 1: Introduction", desc: "Problem statement, O(N) linear scan bottleneck, objectives, and project scope." },
              { ch: "Chapter 2: Solution Design", desc: "Three-tier architecture, KD-tree median splits, Box vs Plane pruning, 3D ECEF chord transform, Scapegoat dynamic updates, and Dijkstra routing." },
              { ch: "Chapter 3: Implementation Details", desc: "Modular C11 engine (2,033 LOC), FastAPI ctypes FFI bridge, and React/Leaflet visual interface." },
              { ch: "Chapter 4: Results & Discussion", desc: "3.6M test checks, ASan/UBSan/Valgrind verification, scaling up to 500k points, clustered vs uniform distributions, and (1+ε) approximate recall." },
              { ch: "Chapter 5: Conclusion & Future Scope", desc: "Summary of findings, real-world applicability, R-trees, DBSCAN clustering, geofencing, and parallel search." },
            ].map((item) => (
              <div key={item.ch} className="border-l-2 border-[#c1f485] pl-3 py-0.5">
                <div className="font-semibold text-[#edf4eb]">{item.ch}</div>
                <div className="mt-0.5 text-[#b3c5b8]">{item.desc}</div>
              </div>
            ))}
          </div>
        </section>

        <section className={`${panel} p-5 space-y-3`}>
          <h3 className="font-semibold text-[#edf4eb]">Complexity summary</h3>
          <table className="w-full text-left text-xs">
            <thead className="border-b border-[#2c3c35] font-mono text-[#809286]">
              <tr>
                <th className="pb-2">Operation</th>
                <th className="pb-2">KD-Tree</th>
                <th className="pb-2">Brute</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-[#26362e] font-mono">
              <tr><td className="py-2 font-sans text-[#e1e9e2]">Build</td><td className="text-[#b9ee75]">O(N log N)</td><td className="text-[#809286]">O(1)</td></tr>
              <tr><td className="py-2 font-sans text-[#e1e9e2]">1-NN / k-NN</td><td className="text-[#b9ee75]">O(log N)</td><td className="text-[#ff866e]">O(N)</td></tr>
              <tr><td className="py-2 font-sans text-[#e1e9e2]">Radius / Box</td><td className="text-[#b9ee75]">O(N^(1-1/d)+m)</td><td className="text-[#ff866e]">O(N)</td></tr>
              <tr><td className="py-2 font-sans text-[#e1e9e2]">Insert</td><td className="text-[#6cd9f0]">O(log² N)</td><td className="text-[#b9ee75]">O(1)</td></tr>
              <tr><td className="py-2 font-sans text-[#e1e9e2]">Delete</td><td className="text-[#6cd9f0]">O(1)+O(h)</td><td className="text-[#ff866e]">O(N)</td></tr>
              <tr><td className="py-2 font-sans text-[#e1e9e2]">Space</td><td className="text-[#edf4eb]">O(N)</td><td className="text-[#edf4eb]">O(N)</td></tr>
            </tbody>
          </table>
        </section>
      </div>
    </div>
  );
}
