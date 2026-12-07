# Testing (actual runs, gcc 13.3.0, Ubuntu 24.04, flags: -std=c11 -O2 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror)
| Suite | Checks | Result | ASan+UBSan | Valgrind (leak-check=full) |
|---|---|---|---|---|
| test_heap | 39,571 | pass | clean | clean |
| test_select | 1,854 | pass | clean | clean |
| test_kdtree_build | 2,747 | pass | clean | clean |
| test_search | 2,674,427 (full) / 2,175,146 (`quick`, used for Valgrind) | pass | clean | clean (quick mode) |
Informational build times (-O2, 3D uniform): 100k pts 29.9 ms, 500k pts 178.5 ms (single run; not a benchmark).

## Search tests (test_search.c)
KD-tree (both split policies × both prune modes, dims 1–3, n ∈ {0,1,2,3,10,100,1000,3000}; uniform, grid (heavy ties),
duplicates, all-identical, constant-axis data; queries on/near points, in-domain, 1e5 away) and the brute-force baseline are
each compared with an independent oracle (full sort of all distances). Checked: NN, kNN (k ∈ {1,2,5,17,n,n+5}), radius
(r from 0 to 1e9, buffer caps 0/1/total−1/total/total+10: total/returned/truncated exact), range (degenerate, normal, all-covering,
count-only), invalid arguments, empty tree, inclusive-radius boundary, tombstoned trees (random 40%/95%, whole subtree, alternate,
all dead), trace consistency (VISIT/PRUNE counts = stats; capped trace is an exact prefix; results identical with tracing on/off).

## Informational measurements (single machine, not the benchmark suite)
Environment: Intel Xeon @ 2.10 GHz, 2 vCPU VM, gcc 13.3.0, `-O2`, Ubuntu 24.04.

NN, n = 20,000, 2D uniform, 200 queries per row — average nodes visited (brute force examines all 20,000):
| Query location | Plane pruning | Box pruning |
|---|---|---|
| inside data region | 20.7 | 20.3 |
| far outside (1e3–1e5 away) | 18,805.5 | 603.5 |
Plane-only pruning degenerates to nearly a full scan for far-away queries; box (cell-distance) pruning does not. This is a genuine
finding for the report's "standard vs bounding-box pruning" comparison.

Cost of optional instrumentation (`make overhead`; kNN k=10, n=100,000 3D, 20,000 queries, seed 12345, 9 repetitions, median):
| Configuration | µs/query |
|---|---|
| plain (no stats, no trace) | 3.48 |
| stats counters on | 3.57 |
| trace cap = 256 | 3.58 |
| trace cap = 100,000 | 3.95 |
| plain, tracing compiled out (`-DGS_NO_TRACE`) | 3.32 |
| stats on, tracing compiled out | 3.20 |
The disabled-trace branch costs about 5% against a build with the code removed, but the compiled-out build's own two rows differ
by 4% in the opposite direction, so on this shared 2-vCPU VM that figure is within run-to-run noise. Actively recording up to
100,000 events costs about 13%. The formal benchmark will use `opts = NULL` or stats-only; trace is for the visualiser.
