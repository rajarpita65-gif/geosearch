#include "kdsearch.h"
#include "heap.h"

#include <math.h>
#include <string.h>

typedef struct {
    const gs_kdtree *t;
    const double    *q;       /* query point (NN/kNN/radius)           */
    const double    *lo, *hi; /* query box   (range)                   */
    int              box;     /* 1 = cell-distance pruning             */
    gs_stats        *st;
    gs_trace        *tr;
    const gs_filter *filt;
    double           shrink;  /* (1+eps)^2: prune when lb*shrink >= bound (NN/kNN) */
    double           bound;   /* NN: best dist2; kNN: worst dist2 in heap
                                 (INF until full); radius: r^2          */
    int32_t          best;    /* NN: best node                         */
    gs_heap         *heap;    /* kNN                                    */
    gs_result_buf   *buf;     /* radius / range                         */
} ctx;

#define STAT(c, f) do { if ((c)->st) (c)->st->f++; } while (0)

#ifdef GS_NO_TRACE            /* compile tracing out entirely (overhead test) */
#define TRACE(c, ty, node, ax, v, b) ((void)0)
#else
static void tr_push(gs_trace *tr, gs_event_type ty, int32_t node, int ax, double v, double b)
{
    tr->total++;
    if (tr->count < tr->cap) {
        gs_trace_event *e = &tr->ev[tr->count++];
        e->node = node; e->value = v; e->bound = b;
        e->type = (uint8_t)ty; e->axis = (int8_t)ax;
    } else {
        tr->truncated = 1;
    }
}
#define TRACE(c, ty, node, ax, v, b) \
    do { if ((c)->tr) tr_push((c)->tr, (ty), (node), (ax), (v), (b)); } while (0)
#endif

/* Lower bound on dist2 from q to every point of the far child.
 * PLANE mode: distance to the splitting plane only.
 * BOX mode  : distance to the child's whole cell, tracked via per-axis
 *             offsets (off); recomputed from scratch (no incremental drift),
 *             in the same summation order as gs_dist2, so the bound never
 *             exceeds a true distance even in floating point. */
static inline double far_bound(const ctx *c, const double *off, int ax, double diff,
                               double *off_out)
{
    if (!c->box) return diff * diff;
    double s = 0.0;
    for (int d = 0; d < c->t->dim; d++) {
        off_out[d] = (d == ax) ? diff : off[d];
        s += off_out[d] * off_out[d];
    }
    return s;
}

static gs_status check_query(const gs_kdtree *t, const double *q)
{
    if (!t || !q) return GS_ERR_NULL;
    for (int d = 0; d < t->dim; d++)
        if (!isfinite(q[d]) || fabs(q[d]) > GS_COORD_LIMIT) return GS_ERR_COORD;
    return GS_OK;
}

static gs_status check_opts(const gs_query_opts *o)
{
    if (o && (!isfinite(o->eps) || o->eps < 0.0 || o->eps > 1e6)) return GS_ERR_ARG;
    return GS_OK;
}

static void ctx_init(ctx *c, const gs_kdtree *t, const gs_query_opts *o)
{
    memset(c, 0, sizeof *c);
    c->t = t;
    if (o) {
        c->box = o->prune == GS_PRUNE_BOX;
        c->st = o->stats; c->tr = o->trace; c->filt = o->filter;
        c->shrink = (1.0 + o->eps) * (1.0 + o->eps);
    } else {
        c->shrink = 1.0;
    }
    if (c->st) memset(c->st, 0, sizeof *c->st);
    if (c->tr) gs_trace_reset(c->tr);
    c->bound = INFINITY; c->best = -1;
}

/* Common prologue of a visit: skip dead subtrees, count the visit. */
#define ENTER(c, id, nd)                                                        \
    const gs_node *nd = &(c)->t->nodes[id];                                     \
    if (nd->live == 0) {                                                        \
        STAT(c, pruned_subtrees);                                               \
        TRACE(c, GS_EV_PRUNE, id, nd->axis, 0.0, (c)->bound);                   \
        return;                                                                 \
    }                                                                           \
    STAT(c, nodes_visited)

/* ------------------------------------------------------------------- NN */
static void nn_rec(ctx *c, int32_t id, const double *off)
{
    ENTER(c, id, nd);
    int ax = nd->axis;
    if (nd->alive && gs_filter_pass(c->filt, &nd->p)) {
        double d2 = gs_dist2(c->q, nd->p.x, c->t->dim);
        STAT(c, dist_calcs);
        TRACE(c, GS_EV_VISIT, id, ax, d2, c->bound);
        if (d2 < c->bound) {
            c->bound = d2; c->best = id;
            TRACE(c, GS_EV_ACCEPT, id, ax, d2, c->bound);
        }
    } else {
        TRACE(c, GS_EV_VISIT, id, ax, -1.0, c->bound);
    }
    double diff = c->q[ax] - nd->p.x[ax];
    int32_t nr = diff < 0 ? nd->left : nd->right;
    int32_t fr = diff < 0 ? nd->right : nd->left;
    if (nr >= 0) nn_rec(c, nr, off);
    if (fr >= 0) {
        double off2[GS_MAXDIM];
        double lb = far_bound(c, off, ax, diff, off2);
        if (lb * c->shrink >= c->bound) {     /* cannot (strictly / by factor 1+eps) improve */
            STAT(c, pruned_subtrees);
            TRACE(c, GS_EV_PRUNE, fr, c->t->nodes[fr].axis, lb, c->bound);
        } else {
            nn_rec(c, fr, c->box ? off2 : off);
        }
    }
}

gs_status kd_nn(const gs_kdtree *t, const double *q, gs_hit *out, const gs_query_opts *o)
{
    gs_status s = check_query(t, q);
    if (s != GS_OK) return s;
    if (!out) return GS_ERR_NULL;
    if ((s = check_opts(o)) != GS_OK) return s;
    ctx c; ctx_init(&c, t, o); c.q = q;
    double off[GS_MAXDIM] = {0, 0, 0};
    if (t->root >= 0) nn_rec(&c, t->root, off);
    if (c.best < 0) return GS_ERR_NOTFOUND;
    out->id = t->nodes[c.best].p.id; out->dist2 = c.bound;
    return GS_OK;
}

/* ------------------------------------------------------------------ kNN */
static void knn_rec(ctx *c, int32_t id, const double *off)
{
    ENTER(c, id, nd);
    int ax = nd->axis;
    if (nd->alive && gs_filter_pass(c->filt, &nd->p)) {
        double d2 = gs_dist2(c->q, nd->p.x, c->t->dim);
        STAT(c, dist_calcs);
        TRACE(c, GS_EV_VISIT, id, ax, d2, c->bound);
        if (heap_offer(c->heap, d2, id) == 1) {
            c->bound = heap_is_full(c->heap) ? heap_peek(c->heap)->key : INFINITY;
            TRACE(c, GS_EV_ACCEPT, id, ax, d2, c->bound);
        }
    } else {
        TRACE(c, GS_EV_VISIT, id, ax, -1.0, c->bound);
    }
    double diff = c->q[ax] - nd->p.x[ax];
    int32_t nr = diff < 0 ? nd->left : nd->right;
    int32_t fr = diff < 0 ? nd->right : nd->left;
    if (nr >= 0) knn_rec(c, nr, off);
    if (fr >= 0) {
        double off2[GS_MAXDIM];
        double lb = far_bound(c, off, ax, diff, off2);
        if (lb * c->shrink >= c->bound) {
            STAT(c, pruned_subtrees);
            TRACE(c, GS_EV_PRUNE, fr, c->t->nodes[fr].axis, lb, c->bound);
        } else {
            knn_rec(c, fr, c->box ? off2 : off);
        }
    }
}

gs_status kd_knn(const gs_kdtree *t, const double *q, int k, gs_hit *out, int *n_out,
                 const gs_query_opts *o)
{
    gs_status s = check_query(t, q);
    if (s != GS_OK) return s;
    if (!out || !n_out) return GS_ERR_NULL;
    if (k < 1) return GS_ERR_ARG;
    if ((s = check_opts(o)) != GS_OK) return s;
    ctx c; ctx_init(&c, t, o); c.q = q;
    *n_out = 0;
    int live = kd_live_count(t);
    if (live == 0) return GS_OK;
    gs_heap h;
    if ((s = heap_init(&h, k < live ? k : live)) != GS_OK) return s;
    c.heap = &h;
    double off[GS_MAXDIM] = {0, 0, 0};
    knn_rec(&c, t->root, off);
    int m = heap_size(&h);
    for (int i = m - 1; i >= 0; i--) {
        gs_heap_item it;
        heap_pop(&h, &it);
        out[i].id = t->nodes[it.idx].p.id; out[i].dist2 = it.key;
    }
    heap_free(&h);
    gs_sort_hits(out, m);
    *n_out = m;
    return GS_OK;
}

/* --------------------------------------------------------------- radius */
static void buf_begin(gs_result_buf *b) { b->returned = 0; b->total = 0; b->truncated = 0; }
static void buf_add(gs_result_buf *b, int32_t id, double d2)
{
    if (b->returned < b->cap) { b->hits[b->returned].id = id; b->hits[b->returned].dist2 = d2; b->returned++; }
    b->total++;
    b->truncated = b->total > b->returned;
}
static gs_status check_buf(const gs_result_buf *b)
{
    if (!b) return GS_ERR_NULL;
    if (b->cap < 0) return GS_ERR_ARG;
    if (b->cap > 0 && !b->hits) return GS_ERR_NULL;
    return GS_OK;
}

static void radius_rec(ctx *c, int32_t id, const double *off)
{
    ENTER(c, id, nd);
    int ax = nd->axis;
    if (nd->alive && gs_filter_pass(c->filt, &nd->p)) {
        double d2 = gs_dist2(c->q, nd->p.x, c->t->dim);
        STAT(c, dist_calcs);
        TRACE(c, GS_EV_VISIT, id, ax, d2, c->bound);
        if (d2 <= c->bound) {
            buf_add(c->buf, nd->p.id, d2);
            TRACE(c, GS_EV_ACCEPT, id, ax, d2, c->bound);
        }
    } else {
        TRACE(c, GS_EV_VISIT, id, ax, -1.0, c->bound);
    }
    double diff = c->q[ax] - nd->p.x[ax];
    int32_t nr = diff < 0 ? nd->left : nd->right;
    int32_t fr = diff < 0 ? nd->right : nd->left;
    if (nr >= 0) radius_rec(c, nr, off);
    if (fr >= 0) {
        double off2[GS_MAXDIM];
        double lb = far_bound(c, off, ax, diff, off2);
        if (lb > c->bound) {                  /* inclusive radius: keep lb == r^2 */
            STAT(c, pruned_subtrees);
            TRACE(c, GS_EV_PRUNE, fr, c->t->nodes[fr].axis, lb, c->bound);
        } else {
            radius_rec(c, fr, c->box ? off2 : off);
        }
    }
}

gs_status kd_radius(const gs_kdtree *t, const double *q, double r, gs_result_buf *buf,
                    const gs_query_opts *o)
{
    gs_status s = check_query(t, q);
    if (s != GS_OK) return s;
    if ((s = check_buf(buf)) != GS_OK) return s;
    if (!isfinite(r) || r < 0) return GS_ERR_ARG;
    ctx c; ctx_init(&c, t, o); c.q = q; c.buf = buf; c.bound = r * r;
    buf_begin(buf);
    double off[GS_MAXDIM] = {0, 0, 0};
    if (t->root >= 0) radius_rec(&c, t->root, off);
    return GS_OK;
}

/* ---------------------------------------------------------------- range */
static void range_rec(ctx *c, int32_t id)
{
    ENTER(c, id, nd);
    int ax = nd->axis, dim = c->t->dim;
    double split = nd->p.x[ax];
    int in = nd->alive && gs_filter_pass(c->filt, &nd->p);
    for (int d = 0; d < dim && in; d++)
        if (nd->p.x[d] < c->lo[d] || nd->p.x[d] > c->hi[d]) in = 0;
    TRACE(c, GS_EV_VISIT, id, ax, in ? 0.0 : -1.0, 0.0);
    if (in) { buf_add(c->buf, nd->p.id, 0.0); TRACE(c, GS_EV_ACCEPT, id, ax, 0.0, 0.0); }

    /* left holds x[ax] <= split, right holds x[ax] >= split (inclusive) */
    if (nd->left >= 0) {
        if (c->lo[ax] <= split) range_rec(c, nd->left);
        else { STAT(c, pruned_subtrees);
               TRACE(c, GS_EV_PRUNE, nd->left, c->t->nodes[nd->left].axis, c->lo[ax] - split, 0.0); }
    }
    if (nd->right >= 0) {
        if (c->hi[ax] >= split) range_rec(c, nd->right);
        else { STAT(c, pruned_subtrees);
               TRACE(c, GS_EV_PRUNE, nd->right, c->t->nodes[nd->right].axis, split - c->hi[ax], 0.0); }
    }
}

gs_status kd_range(const gs_kdtree *t, const double *lo, const double *hi,
                   gs_result_buf *buf, const gs_query_opts *o)
{
    gs_status s = check_query(t, lo);
    if (s != GS_OK) return s;
    if (!hi) return GS_ERR_NULL;
    if ((s = check_buf(buf)) != GS_OK) return s;
    for (int d = 0; d < t->dim; d++)
        if (!isfinite(hi[d]) || fabs(hi[d]) > GS_COORD_LIMIT || lo[d] > hi[d]) return GS_ERR_ARG;
    ctx c; ctx_init(&c, t, o); c.lo = lo; c.hi = hi; c.buf = buf;
    buf_begin(buf);
    if (t->root >= 0) range_rec(&c, t->root);
    return GS_OK;
}
