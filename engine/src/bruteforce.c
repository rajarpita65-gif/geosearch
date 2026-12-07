#include "bruteforce.h"
#include "heap.h"

#include <math.h>

static gs_status check_common(const gs_point *pts, int n, int dim, const double *q)
{
    if (dim < 1 || dim > GS_MAXDIM || n < 0) return GS_ERR_ARG;
    if (n > 0 && !pts) return GS_ERR_NULL;
    if (!q) return GS_ERR_NULL;
    for (int d = 0; d < dim; d++)
        if (!isfinite(q[d]) || fabs(q[d]) > GS_COORD_LIMIT) return GS_ERR_COORD;
    return GS_OK;
}

static gs_status check_buf(const gs_result_buf *b)
{
    if (!b) return GS_ERR_NULL;
    if (b->cap < 0) return GS_ERR_ARG;
    if (b->cap > 0 && !b->hits) return GS_ERR_NULL;
    return GS_OK;
}

static void buf_begin(gs_result_buf *b) { b->returned = 0; b->total = 0; b->truncated = 0; }

static void buf_add(gs_result_buf *b, int32_t id, double d2)
{
    if (b->returned < b->cap) { b->hits[b->returned].id = id; b->hits[b->returned].dist2 = d2; b->returned++; }
    b->total++;
    b->truncated = b->total > b->returned;
}

gs_status bf_nn(const gs_point *pts, int n, int dim, const double *q,
                gs_hit *out, gs_stats *stats)
{
    gs_status s = check_common(pts, n, dim, q);
    if (s != GS_OK) return s;
    if (!out) return GS_ERR_NULL;
    if (stats) { stats->nodes_visited = n; stats->dist_calcs = n; stats->pruned_subtrees = 0; }
    if (n == 0) return GS_ERR_NOTFOUND;
    int best = 0; double bd = gs_dist2(q, pts[0].x, dim);
    for (int i = 1; i < n; i++) {
        double d = gs_dist2(q, pts[i].x, dim);
        if (d < bd) { bd = d; best = i; }
    }
    out->id = pts[best].id; out->dist2 = bd;
    return GS_OK;
}

gs_status bf_knn(const gs_point *pts, int n, int dim, const double *q, int k,
                 gs_hit *out, int *n_out, gs_stats *stats)
{
    gs_status s = check_common(pts, n, dim, q);
    if (s != GS_OK) return s;
    if (!out || !n_out) return GS_ERR_NULL;
    if (k < 1) return GS_ERR_ARG;
    if (stats) { stats->nodes_visited = n; stats->dist_calcs = n; stats->pruned_subtrees = 0; }
    *n_out = 0;
    if (n == 0) return GS_OK;
    gs_heap h;
    s = heap_init(&h, k < n ? k : n);
    if (s != GS_OK) return s;
    for (int i = 0; i < n; i++) heap_offer(&h, gs_dist2(q, pts[i].x, dim), i);
    int m = heap_size(&h);
    for (int i = m - 1; i >= 0; i--) {
        gs_heap_item it;
        heap_pop(&h, &it);
        out[i].id = pts[it.idx].id; out[i].dist2 = it.key;
    }
    heap_free(&h);
    gs_sort_hits(out, m);                 /* deterministic order among ties */
    *n_out = m;
    return GS_OK;
}

gs_status bf_radius(const gs_point *pts, int n, int dim, const double *q, double r,
                    gs_result_buf *buf, gs_stats *stats)
{
    gs_status s = check_common(pts, n, dim, q);
    if (s != GS_OK) return s;
    if ((s = check_buf(buf)) != GS_OK) return s;
    if (!isfinite(r) || r < 0) return GS_ERR_ARG;
    if (stats) { stats->nodes_visited = n; stats->dist_calcs = n; stats->pruned_subtrees = 0; }
    double r2 = r * r;
    buf_begin(buf);
    for (int i = 0; i < n; i++) {
        double d = gs_dist2(q, pts[i].x, dim);
        if (d <= r2) buf_add(buf, pts[i].id, d);
    }
    return GS_OK;
}

gs_status bf_range(const gs_point *pts, int n, int dim, const double *lo,
                   const double *hi, gs_result_buf *buf, gs_stats *stats)
{
    gs_status s = check_common(pts, n, dim, lo);
    if (s != GS_OK) return s;
    if (!hi) return GS_ERR_NULL;
    if ((s = check_buf(buf)) != GS_OK) return s;
    for (int d = 0; d < dim; d++)
        if (!isfinite(hi[d]) || fabs(hi[d]) > GS_COORD_LIMIT || lo[d] > hi[d]) return GS_ERR_ARG;
    if (stats) { stats->nodes_visited = n; stats->dist_calcs = 0; stats->pruned_subtrees = 0; }
    buf_begin(buf);
    for (int i = 0; i < n; i++) {
        int in = 1;
        for (int d = 0; d < dim; d++)
            if (pts[i].x[d] < lo[d] || pts[i].x[d] > hi[d]) { in = 0; break; }
        if (in) buf_add(buf, pts[i].id, 0.0);
    }
    return GS_OK;
}
