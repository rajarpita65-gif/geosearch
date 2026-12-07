/* query.h - types shared by every search routine (brute force and KD-tree). */
#ifndef GS_QUERY_H
#define GS_QUERY_H

#include "gs_types.h"

/* One result. dist2 = SQUARED Euclidean distance in the index's coordinate
 * space (range queries set it to 0). */
typedef struct { int32_t id; double dist2; } gs_hit;

/* Work counters for one query (zeroed at query start). */
typedef struct {
    int64_t nodes_visited;    /* nodes entered                              */
    int64_t dist_calcs;       /* point-to-query distances computed          */
    int64_t pruned_subtrees;  /* non-empty subtrees skipped without entry   */
} gs_stats;

/* ---- optional, capped execution trace (for the visualiser) ------------ */
typedef enum {
    GS_EV_VISIT  = 0, /* node entered.  value = dist2 to its point (-1 if tombstone) */
    GS_EV_ACCEPT = 1, /* point entered the candidate set / result. value = dist2     */
    GS_EV_PRUNE  = 2  /* subtree skipped. value = lower bound used, bound = limit    */
} gs_event_type;

typedef struct {
    int32_t node;     /* node index in the tree (pruned child for PRUNE) */
    double  value;
    double  bound;    /* current worst candidate dist2 / radius^2 (INF if none yet) */
    uint8_t type;
    int8_t  axis;     /* split axis of `node` */
} gs_trace_event;

typedef struct {
    gs_trace_event *ev;
    int32_t  cap;       /* maximum events stored (configurable)           */
    int32_t  count;     /* events stored                                  */
    int64_t  total;     /* events that occurred (>= count)                */
    uint8_t  truncated; /* 1 if total > cap                               */
} gs_trace;

gs_status gs_trace_init(gs_trace *t, int32_t cap);  /* cap >= 1 */
void      gs_trace_free(gs_trace *t);               /* NULL-safe */
void      gs_trace_reset(gs_trace *t);

/* ---- per-query options (NULL = defaults, no stats, no trace) ----------- */
typedef enum {
    GS_PRUNE_PLANE = 0, /* skip far child if (distance to splitting plane)^2 is too big */
    GS_PRUNE_BOX   = 1  /* skip if (distance to the child's whole cell)^2 is too big     */
} gs_prune_mode;

/* Attribute filter applied to candidate points (exact: filtered points are
 * simply never accepted; spatial pruning is unchanged). */
typedef struct {
    uint32_t cat_mask;       /* bit c set = category c allowed; 0 = any category */
    float    min_rating;     /* accept rating >= min_rating                       */
    uint8_t  require_flags;  /* every bit set here must be set in point.flags     */
} gs_filter;

static inline int gs_filter_pass(const gs_filter *f, const gs_point *p)
{
    if (!f) return 1;
    if (f->cat_mask && (p->cat >= 32 || !((f->cat_mask >> p->cat) & 1u))) return 0;
    return p->rating >= f->min_rating && (p->flags & f->require_flags) == f->require_flags;
}

typedef struct {
    gs_prune_mode prune;
    gs_stats     *stats;  /* NULL = don't count (fastest) */
    gs_trace     *trace;  /* NULL = don't trace  (fastest) */
    const gs_filter *filter; /* NULL = no attribute filtering */
    double        eps;    /* NN/kNN approximation: result distances are within a
                             factor (1+eps) of exact; 0 = exact. Radius/range ignore it. */
} gs_query_opts;

/* ---- result buffer for unbounded-size answers (radius / range) ---------
 * Caller fills hits/cap (cap may be 0 with hits NULL for count-only).
 * The engine fills:
 *   total     - number of matches that EXIST (always exact)
 *   returned  - number written to hits (= min(total, cap))
 *   truncated - 1 iff the buffer was too small (total > returned)
 * Which matches are kept when truncated is traversal order (unspecified). */
typedef struct {
    gs_hit  *hits;
    int32_t  cap;
    int32_t  returned;
    int32_t  total;
    uint8_t  truncated;
} gs_result_buf;

/* Sort ascending by (dist2, id). */
void gs_sort_hits(gs_hit *h, int n);

static inline double gs_dist2(const double *a, const double *b, int dim)
{
    double s = 0.0;
    for (int d = 0; d < dim; d++) { double t = a[d] - b[d]; s += t * t; }
    return s;
}

#endif /* GS_QUERY_H */
