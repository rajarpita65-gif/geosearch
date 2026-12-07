/* kdtree.h - generic (1..GS_MAXDIM)-dimensional KD-tree, static + dynamic.
 *
 * Storage: one contiguous node array; children/parent are int32 indices
 * (-1 = none). Each node embeds its point. A hash table maps point id -> node.
 *
 * Ordering invariant (checked by kd_validate):
 *     every point in left(node)  has x[axis] <= node.x[axis]
 *     every point in right(node) has x[axis] >= node.x[axis]
 * Equal keys may be on BOTH sides, so searches never prune on equality.
 *
 * Per-node counters (kept consistent by every mutating operation):
 *     size = nodes in subtree incl. tombstoned ones
 *     live = non-deleted points in subtree
 *
 * Dynamic operations:
 *   insert : leaf insertion; then the HIGHEST ancestor whose heavier child
 *            holds more than alpha*size is rebuilt from its live points by
 *            median construction (scapegoat-style).  Height stays O(log n).
 *   delete : tombstone (alive=0, id removed from hash, live counters fixed).
 *            When tombstones exceed tomb_frac of all nodes the whole tree is
 *            rebuilt without them (slots are recycled through a free list).
 *   update : delete + insert under the same id.
 */
#ifndef GS_KDTREE_H
#define GS_KDTREE_H

#include "gs_types.h"
#include "hashtable.h"

typedef enum {
    GS_SPLIT_ALTERNATE = 0, /* axis = depth mod dim (classic)                  */
    GS_SPLIT_WIDEST    = 1  /* axis with the largest extent in the subset      */
} gs_split_policy;

typedef struct {
    gs_split_policy split;
    double alpha;      /* weight-balance factor, 0.5 < alpha < 1; 0 = default 0.7 */
    double tomb_frac;  /* compact when dead/used > tomb_frac, in (0,1]; 0 = default 0.5 */
} gs_kd_config;

typedef struct {
    gs_point p;
    int32_t  left, right, parent;   /* node indices, -1 = none */
    int32_t  size, live;
    int8_t   axis;
    uint8_t  alive;                 /* 0 = tombstone */
} gs_node;

typedef struct {
    gs_node     *nodes;
    int32_t      n_nodes;   /* high-water mark of slots ever used         */
    int32_t      cap;       /* allocated node slots                       */
    int32_t      root;      /* -1 when empty                              */
    int32_t      free_head; /* free-slot list (linked through .left)      */
    int32_t      n_free;
    int          dim;
    gs_kd_config cfg;
    gs_hash      ids;       /* id -> node slot (live points only)         */
    int64_t      rebuilds;  /* number of subtree/whole-tree rebuilds done */
} gs_kdtree;

typedef struct {
    int32_t n_nodes;        /* nodes reachable from the root (incl. tombstones) */
    int32_t live;
    int32_t height;         /* nodes on the longest root-leaf path; 0 if empty */
} gs_kd_info;

gs_kd_config kd_default_config(void);

/* Balanced median-based construction (O(n log n), space O(n)).
 *   pts : n input points (not modified); ids must be unique
 *   dim : 1..GS_MAXDIM;  cfg : NULL = defaults
 * On failure *out = NULL.
 * Errors: GS_ERR_NULL, GS_ERR_ARG (dim, n, duplicate id, bad config/rating),
 *         GS_ERR_COORD (NaN/inf/|x|>GS_COORD_LIMIT), GS_ERR_NOMEM. */
gs_status kd_build(gs_kdtree **out, const gs_point *pts, int n, int dim,
                   const gs_kd_config *cfg);

void    kd_free(gs_kdtree *t);                    /* NULL-safe */
int32_t kd_live_count(const gs_kdtree *t);        /* live points, O(1) */
size_t  kd_memory_bytes(const gs_kdtree *t);      /* struct + nodes + hash */

/* Id lookup, O(1) expected. Returns the node slot or GS_ERR_NOTFOUND. */
gs_status kd_find(const gs_kdtree *t, int32_t id, int32_t *slot);

/* Dynamic operations. Amortised O(log n) for insert/delete (rebuilds are
 * paid for by the imbalance they remove). Errors: GS_ERR_ARG on duplicate id
 * (insert), GS_ERR_NOTFOUND (delete/update missing id), GS_ERR_COORD. */
gs_status kd_insert(gs_kdtree *t, const gs_point *p);
gs_status kd_delete(gs_kdtree *t, int32_t id);
gs_status kd_update(gs_kdtree *t, int32_t id, const double *new_x);  /* move a point */
gs_status kd_set_attrs(gs_kdtree *t, int32_t id, float rating, uint8_t cat, uint8_t flags);

/* Rebuild the whole tree from live points (drops tombstones). O(n log n). */
gs_status kd_rebuild_all(gs_kdtree *t);

/* ---- read-only accessors / export (used by the FFI layer and the visualiser) ---- */
typedef struct {
    int32_t slot, id, left, right, parent;
    int8_t  axis;
    uint8_t alive;
    double  x[GS_MAXDIM];
} gs_export_node;

int       kd_dim(const gs_kdtree *t);
int64_t   kd_rebuild_count(const gs_kdtree *t);
int32_t   kd_free_slots(const gs_kdtree *t);
int32_t   kd_root(const gs_kdtree *t);
/* Copies up to cap nodes in pre-order from the root into out; *n = number written
 * (tree size may exceed cap: then GS_ERR_FULL and only cap nodes are written). */
gs_status kd_export(const gs_kdtree *t, gs_export_node *out, int cap, int *n);
/* Copy the stored point of a live id. */
gs_status kd_get_point(const gs_kdtree *t, int32_t id, gs_point *out);

/* Full structural audit, O(n): reachability (no cycles / shared / orphan
 * nodes), parent links, ordering invariant, size & live counters, axis
 * range, free list, and hash-table agreement (every live id maps to its
 * node, hash count == live count). Depth above 4096 = corruption. */
gs_status kd_validate(const gs_kdtree *t, gs_kd_info *info);

#endif /* GS_KDTREE_H */
