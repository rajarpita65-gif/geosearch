# Algorithms (implemented so far)

## Binary max-heap (`heap.c`)
Array heap, root = largest key. Holds the k best kNN candidates; root = current worst.
Push/pop/replace-top O(log k); peek O(1); heapify (Floyd) O(n); `heap_offer` = bounded-k insert, O(log k).

## Introselect (`select.c`)
k-th element by one axis. Median-of-3 pivot, Dutch-flag 3-way partition (all-equal input is one pass),
depth budget 2·⌊log2 n⌋+2 rounds, then median-of-medians (groups of 5) pivot, which guarantees ≥30% discard per round.
Expected O(n), worst case O(n). Range ≤16 finished by insertion sort.

## KD-tree construction (`kdtree.c`)
Recursively: pick axis (depth mod dim, or widest extent), select the median, store it in the node, recurse on the lower
and upper halves. Subtree sizes differ by ≤1 ⇒ height = ⌊log2 n⌋+1. Cost T(n)=2T(n/2)+O(n) = O(n log n); space O(n).
With WIDEST policy each level also scans the subset for extents (still O(n) per level).
Ordering invariant: left ≤ split ≤ right (duplicates may be on both sides ⇒ searches never prune on equality).
`kd_validate` audits reachability, ordering (via inherited bounding boxes), size/live counters, axis range in O(n).

## Search (`kdsearch.c`, baseline `bruteforce.c`)
Distances are squared Euclidean. Each query = recursive branch-and-bound: test the node's point, descend into the child
on the query's side (near), then into the other (far) only if a **lower bound** on the distance to that child can still
beat the current bound.
- **Plane pruning:** lower bound = (q[axis] − split)². **Box pruning:** lower bound = squared distance to the child's whole
  cell, tracked as per-axis offsets and recomputed each step in the same summation order as `gs_dist2`, so in floating point
  it never exceeds the true distance of any point in the cell (monotone rounding) — pruning stays exact.
- **NN / kNN:** bound = best (NN) or worst of a size-k max-heap (kNN, ∞ until full). Prune far child if lb ≥ bound
  (a tie cannot strictly improve). **Radius:** bound = r², prune if lb > r² (inclusive radius). **Range:** descend left if
  lo[axis] ≤ split, right if hi[axis] ≥ split (matches the left ≤ split ≤ right invariant).
- **Tombstones:** dead points are never returned but keep partitioning; subtrees with `live == 0` are skipped.
- **Radius/range output:** `total` is exact even when the buffer is too small; `returned = min(total, cap)`;
  `truncated = total > returned`; cap 0 gives count-only. Kept hits = first in traversal order.
- **Complexity** (balanced tree, n points, k results, m matches): NN/kNN expected O(log n + k) node visits for in-domain
  queries in low dimension, worst case O(n); radius/range O(√n + m) in 2D (O(n^(1−1/d) + m) in d dimensions), worst O(n);
  heap work O(log k) per accepted candidate. Brute force: O(n) (+O(log k) per accepted for kNN).
- **Limit (documented, measured):** plane-only pruning degrades for queries far outside the data (below).
- **Numeric guard:** coordinates must satisfy |x| ≤ 1e150 so squared distances cannot overflow.
