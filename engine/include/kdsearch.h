/* kdsearch.h - KD-tree queries (branch-and-bound).
 *
 * All distances are Euclidean in the tree's coordinate space (the geographic
 * layer will map lat/lon to unit-sphere XYZ and convert km <-> chord later).
 * Tombstoned (alive==0) points are never returned but still partition space;
 * subtrees with live==0 are skipped.
 *
 * Pruning never discards on equality of a lower bound with the current bound
 * unless that cannot change the answer, so ties and duplicates are handled.
 * kNN/NN: when several points tie at the k-th distance, which of them is
 * returned is unspecified, but the returned distances are always exact.
 *
 * Common errors: GS_ERR_NULL (NULL tree/query/out), GS_ERR_COORD (query not
 * finite or |x| > GS_COORD_LIMIT), GS_ERR_ARG (k<1, bad radius, bad box,
 * bad buffer).  `opts` may be NULL.  If opts->stats / opts->trace are given
 * they are reset at the start of the call.
 */
#ifndef GS_KDSEARCH_H
#define GS_KDSEARCH_H

#include "kdtree.h"
#include "query.h"

/* Nearest live point. GS_ERR_NOTFOUND if the tree has no live points.
 * O(log n) expected, O(n) worst case. */
gs_status kd_nn(const gs_kdtree *t, const double *q, gs_hit *out,
                const gs_query_opts *opts);

/* k nearest live points, ascending by (dist2, id). out must hold k entries;
 * *n_out = min(k, live). Uses a bounded max-heap: O(log n + k) expected
 * node work, O(log k) per accepted candidate. */
gs_status kd_knn(const gs_kdtree *t, const double *q, int k, gs_hit *out,
                 int *n_out, const gs_query_opts *opts);

/* All live points with dist2 <= r^2 (r finite, >= 0). Fills buf per
 * gs_result_buf; total is always exact even when the buffer is too small
 * (the traversal then continues counting). Output order: traversal order. */
gs_status kd_radius(const gs_kdtree *t, const double *q, double r,
                    gs_result_buf *buf, const gs_query_opts *opts);

/* All live points with lo[d] <= x[d] <= hi[d] for every d < dim
 * (finite, lo <= hi). hit.dist2 = 0. Orthogonal range search:
 * O(sqrt(n) + m) for 2D balanced trees. prune mode is ignored. */
gs_status kd_range(const gs_kdtree *t, const double *lo, const double *hi,
                   gs_result_buf *buf, const gs_query_opts *opts);

#endif
