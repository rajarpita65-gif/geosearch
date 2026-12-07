import { useState, useEffect } from "react";
import SearchTab from "./SearchTab";
import VizTab from "./VizTab";
import BenchTab from "./BenchTab";
import DataTab from "./DataTab";
import ReportTab from "./ReportTab";
import { api } from "./api";
import { IconDownload } from "./Icons";

const TABS = {
  Explore: {
    label: "Explore",
    title: "Spatial explorer",
    desc: "Find nearby places, test spatial queries, plan multi-stop tours, and inspect C11 KD-tree telemetry.",
    component: SearchTab,
  },
  Visualizer: {
    label: "KD-tree",
    title: "KD-tree traversal",
    desc: "Step through real splitting planes, bounding-box pruning events, and nodes visited by your query.",
    component: VizTab,
  },
  Benchmarks: {
    label: "Benchmarks",
    title: "Engine benchmarks",
    desc: "Compare published scaling, speedup, approximate recall, and dynamic Scapegoat measurements.",
    component: BenchTab,
  },
  Data: {
    label: "Dataset",
    title: "Dataset studio",
    desc: "Inspect live KD-tree balance, insert or edit locations, generate synthetic data, and import or export CSV.",
    component: DataTab,
  },
  Report: {
    label: "Report",
    title: "Project report",
    desc: "Download the formatted RVCE report (PDF & Word) and review verified algorithm & test summaries.",
    component: ReportTab,
  },
} as const;

type TabKey = keyof typeof TABS;

export default function App() {
  const [activeTab, setActiveTab] = useState<TabKey>("Explore");
  const [health, setHealth] = useState<any>(null);

  useEffect(() => {
    api("/api/health").then(setHealth).catch(() => {});
  }, [activeTab]);

  const current = TABS[activeTab];
  const ActiveComponent = current.component;

  return (
    <div className="min-h-screen bg-[#0a110e] text-[#edf4eb] [color-scheme:dark] [&_:is(button,a,select,input):focus-visible]:outline-2 [&_:is(button,a,select,input):focus-visible]:outline-offset-2 [&_:is(button,a,select,input):focus-visible]:outline-[#c1f485]">
      <header className="border-b border-[#26362e] bg-[#101814] sticky top-0 z-[1100]">
        <div className="mx-auto flex max-w-[1500px] flex-wrap items-center justify-between gap-x-8 gap-y-2 px-5 py-3 lg:px-9">
          <div className="flex items-center gap-3">
            <span className="grid size-10 place-items-center rounded-xl bg-[#c1f485] text-[#14210e] shadow-sm">
              <svg width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" aria-hidden="true">
                <circle cx="12" cy="12" r="7" />
                <circle cx="12" cy="12" r="2" />
                <path d="M12 1v5m0 12v5M1 12h5m12 0h5" />
              </svg>
            </span>
            <span className="text-xl font-bold tracking-tight text-[#edf4eb]">GeoSearch</span>
          </div>

          <nav aria-label="Workspace" className="flex flex-wrap gap-1">
            {(Object.keys(TABS) as TabKey[]).map((key) => {
              const active = activeTab === key;
              return (
                <button
                  key={key}
                  aria-pressed={active}
                  onClick={() => setActiveTab(key)}
                  className={`min-h-11 rounded-lg px-4 text-sm font-semibold transition ${
                    active ? "bg-[#243625] text-[#c1f485]" : "text-[#b3c5b8] hover:bg-[#1b2921] hover:text-[#edf4eb]"
                  }`}
                >
                  {TABS[key].label}
                </button>
              );
            })}
          </nav>

          <div className="flex items-center gap-2.5">
            <span className="rounded-full border border-[#354b37] bg-[#111a17] px-3 py-1.5 font-mono text-xs text-[#c1f485]">
              ● C11 ENGINE {health?.points ? `· ${health.points.toLocaleString()} POIs` : ""}
            </span>
            <a
              href="/api/report/pdf"
              download="GeoSearch_Report.pdf"
              className="hidden sm:inline-flex min-h-10 items-center gap-1.5 rounded-lg border border-[#33423d] bg-[#16201d] px-3 text-xs font-semibold text-[#e1e9e2] hover:bg-[#1b2921] hover:border-[#c1f485]/60 transition"
            >
              <IconDownload className="w-3.5 h-3.5 text-[#c1f485]" />
              <span>Report PDF</span>
            </a>
          </div>
        </div>
      </header>

      <main className="mx-auto max-w-[1500px] px-5 py-7 lg:px-9">
        <div className="mb-6 flex flex-wrap items-end justify-between gap-4">
          <div>
            <p className="mb-1.5 font-mono text-xs tracking-[.16em] text-[#c1f485]">SPATIAL SEARCH LAB</p>
            <h1 className="text-3xl lg:text-4xl font-semibold tracking-tight text-[#edf4eb]">{current.title}</h1>
            <p className="mt-1.5 text-sm text-[#b3c5b8]">{current.desc}</p>
          </div>
        </div>

        <ActiveComponent />
      </main>
    </div>
  );
}
