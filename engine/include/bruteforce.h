/* bruteforce.h - linear-scan reference implementations over a plain array.
 * They are the correctness oracle for the KD-tree AND the benchmark baseline.
 * Same result semantics as kdsearch.h. stats may be NULL. */
#ifndef GS_BRUTEFORCE_H
#define GS_BRUTEFORCE_H

#include "query.h"

gs_status bf_nn(const gs_point *pts, int n, int dim, const double *q,
                gs_hit *out, gs_stats *stats);                    /* NOTFOUND if n==0 */
gs_status bf_knn(const gs_point *pts, int n, int dim, const double *q, int k,
                 gs_hit *out, int *n_out, gs_stats *stats);       /* out holds >= k */
gs_status bf_radius(const gs_point *pts, int n, int dim, const double *q, double r,
                    gs_result_buf *buf, gs_stats *stats);          /* dist2 <= r^2 */
gs_status bf_range(const gs_point *pts, int n, int dim, const double *lo,
                   const double *hi, gs_result_buf *buf, gs_stats *stats); /* inclusive */

#endif
