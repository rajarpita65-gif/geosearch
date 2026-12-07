#include "kdtree.h"
#include "select.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_VALID_DEPTH 4096

gs_kd_config kd_default_config(void)
{
    gs_kd_config c;
    c.split = GS_SPLIT_ALTERNATE; c.alpha = 0.7; c.tomb_frac = 0.5;
    return c;
}

static gs_status check_point(const gs_point *p, int dim)
{
    if (p->id == INT32_MIN) return GS_ERR_ARG;
    if (p->rating != p->rating) return GS_ERR_ARG;
    for (int d = 0; d < dim; d++)
        if (!isfinite(p->x[d]) || fabs(p->x[d]) > GS_COORD_LIMIT) return GS_ERR_COORD;
    return GS_OK;
}

static gs_point normalised(const gs_point *p, int dim)
{
    gs_point q = *p;
    for (int d = dim; d < GS_MAXDIM; d++) q.x[d] = 0.0;
    return q;
}

/* ------------------------------------------------------------------ build */

static int choose_axis(const gs_kdtree *t, const gs_point *w, int lo, int hi, int depth)
{
    if (t->cfg.split == GS_SPLIT_ALTERNATE) return depth % t->dim;
    double mn[GS_MAXDIM], mx[GS_MAXDIM];
    for (int d = 0; d < t->dim; d++) mn[d] = mx[d] = w[lo].x[d];
    for (int i = lo + 1; i < hi; i++)
        for (int d = 0; d < t->dim; d++) {
            if (w[i].x[d] < mn[d]) mn[d] = w[i].x[d];
            if (w[i].x[d] > mx[d]) mx[d] = w[i].x[d];
        }
    int best = 0;
    for (int d = 1; d < t->dim; d++)
        if (mx[d] - mn[d] > mx[best] - mn[best]) best = d;
    return best;
}

/* Builds the subtree over w[lo..hi) and returns its root slot. Median goes to
 * the node; |left| and |right| differ by <= 1. Slots come from `slots[]`
 * (consumed in order via *spos) when given (rebuild), else fresh ones
 * (t->n_nodes++, initial build). `depth` selects the axis for the alternating
 * policy; rebuilds pass the old subtree root's axis so the pattern continues. */
static int32_t build_rec(gs_kdtree *t, gs_point *w, int lo, int hi, int depth,
                         int32_t parent, const int32_t *slots, int *spos)
{
    if (lo >= hi) return -1;
    int axis = choose_axis(t, w, lo, hi, depth);
    int mid  = lo + (hi - lo) / 2;
    gs_select(w + lo, hi - lo, mid - lo, axis);

    int32_t id = slots ? slots[(*spos)++] : t->n_nodes++;
    gs_node *nd = &t->nodes[id];
    nd->p = w[mid]; nd->axis = (int8_t)axis; nd->alive = 1;
    nd->size = hi - lo; nd->live = hi - lo; nd->parent = parent;
    int32_t l = build_rec(t, w, lo, mid, depth + 1, id, slots, spos);
    int32_t r = build_rec(t, w, mid + 1, hi, depth + 1, id, slots, spos);
    t->nodes[id].left = l; t->nodes[id].right = r;
    return id;
}

gs_status kd_build(gs_kdtree **out, const gs_point *pts, int n, int dim,
                   const gs_kd_config *cfg)
{
    if (!out) return GS_ERR_NULL;
    *out = NULL;
    if (dim < 1 || dim > GS_MAXDIM || n < 0) return GS_ERR_ARG;
    if (n > 0 && !pts) return GS_ERR_NULL;
    gs_kd_config c = cfg ? *cfg : kd_default_config();
    if (c.alpha == 0.0) c.alpha = 0.7;
    if (c.tomb_frac == 0.0) c.tomb_frac = 0.5;
    if ((c.split != GS_SPLIT_ALTERNATE && c.split != GS_SPLIT_WIDEST) ||
        !(c.alpha > 0.5 && c.alpha < 1.0) || !(c.tomb_frac > 0.0 && c.tomb_frac <= 1.0))
        return GS_ERR_ARG;
    for (int i = 0; i < n; i++) {
        gs_status s = check_point(&pts[i], dim);
        if (s != GS_OK) return s;
    }

    gs_kdtree *t = calloc(1, sizeof *t);
    if (!t) return GS_ERR_NOMEM;
    t->dim = dim; t->cfg = c; t->root = -1; t->free_head = -1;
    if (ht_init(&t->ids, (uint32_t)n * 2u) != GS_OK) { free(t); return GS_ERR_NOMEM; }
    for (int i = 0; i < n; i++) {                       /* ids must be unique */
        if (ht_get(&t->ids, pts[i].id, NULL)) { kd_free(t); return GS_ERR_ARG; }
        if (ht_put(&t->ids, pts[i].id, -1) != GS_OK) { kd_free(t); return GS_ERR_NOMEM; }
    }
    int32_t cap = n > 0 ? n : 1;
    t->nodes = malloc((size_t)cap * sizeof *t->nodes);
    gs_point *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (!t->nodes || (n > 0 && !w)) { free(w); kd_free(t); return GS_ERR_NOMEM; }
    t->cap = cap;
    if (n > 0) {
        for (int i = 0; i < n; i++) w[i] = normalised(&pts[i], dim);
        t->root = build_rec(t, w, 0, n, 0, -1, NULL, NULL);
        for (int32_t i = 0; i < t->n_nodes; i++) ht_put(&t->ids, t->nodes[i].p.id, i);
    }
    free(w);
    *out = t;
    return GS_OK;
}

void kd_free(gs_kdtree *t)
{
    if (!t) return;
    ht_free(&t->ids);
    free(t->nodes);
    free(t);
}

int32_t kd_live_count(const gs_kdtree *t)
{
    return (t && t->root >= 0) ? t->nodes[t->root].live : 0;
}

size_t kd_memory_bytes(const gs_kdtree *t)
{
    return t ? sizeof *t + (size_t)t->cap * sizeof *t->nodes + ht_memory(&t->ids) : 0;
}

gs_status kd_find(const gs_kdtree *t, int32_t id, int32_t *slot)
{
    if (!t) return GS_ERR_NULL;
    int32_t s;
    if (!ht_get(&t->ids, id, &s)) return GS_ERR_NOTFOUND;
    if (slot) *slot = s;
    return GS_OK;
}

/* ---------------------------------------------------------------- dynamic */

static void free_slot(gs_kdtree *t, int32_t s)
{
    gs_node *n = &t->nodes[s];
    n->left = t->free_head; n->right = n->parent = -1;
    n->size = n->live = 0; n->alive = 0;
    t->free_head = s; t->n_free++;
}

static int32_t alloc_slot(gs_kdtree *t)
{
    if (t->free_head >= 0) {
        int32_t s = t->free_head;
        t->free_head = t->nodes[s].left; t->n_free--;
        return s;
    }
    if (t->n_nodes == t->cap) {
        if (t->cap > INT32_MAX / 2) return -1;
        int32_t nc = t->cap < 8 ? 16 : t->cap * 2;
        gs_node *nn = realloc(t->nodes, (size_t)nc * sizeof *nn);
        if (!nn) return -1;
        t->nodes = nn; t->cap = nc;
    }
    return t->n_nodes++;
}

/* Rebuild the subtree rooted at r from its live points, recycling its slots. */
static gs_status rebuild_subtree(gs_kdtree *t, int32_t r)
{
    int32_t total = t->nodes[r].size, nlive = t->nodes[r].live;
    int32_t *slots = malloc((size_t)total * sizeof *slots);
    int32_t *stack = malloc((size_t)total * sizeof *stack);
    gs_point *w = malloc((size_t)(nlive > 0 ? nlive : 1) * sizeof *w);
    if (!slots || !stack || !w) { free(slots); free(stack); free(w); return GS_ERR_NOMEM; }

    int ns = 0, sp = 0, m = 0;
    stack[sp++] = r;
    while (sp > 0 && ns < total) {
        int32_t s = stack[--sp];
        const gs_node *nd = &t->nodes[s];
        slots[ns++] = s;
        if (nd->alive && m < nlive) w[m++] = nd->p;
        if (nd->left  >= 0 && sp < total) stack[sp++] = nd->left;
        if (nd->right >= 0 && sp < total) stack[sp++] = nd->right;
    }
    free(stack);
    if (ns != total || m != nlive) { free(slots); free(w); return GS_ERR_CORRUPT; }

    int32_t p = t->nodes[r].parent;
    int base_axis = t->nodes[r].axis;
    int spos = 0;
    int32_t nr = m > 0 ? build_rec(t, w, 0, m, base_axis, p, slots, &spos) : -1;
    for (int k = spos; k < total; k++) free_slot(t, slots[k]);

    if (p < 0) t->root = nr;
    else if (t->nodes[p].left == r) t->nodes[p].left = nr;
    else t->nodes[p].right = nr;
    for (int32_t a = p; a >= 0; a = t->nodes[a].parent) t->nodes[a].size -= total - m;
    for (int k = 0; k < spos; k++) ht_put(&t->ids, t->nodes[slots[k]].p.id, slots[k]);
    t->rebuilds++;
    free(slots); free(w);
    return GS_OK;
}

gs_status kd_rebuild_all(gs_kdtree *t)
{
    if (!t) return GS_ERR_NULL;
    return t->root < 0 ? GS_OK : rebuild_subtree(t, t->root);
}

gs_status kd_insert(gs_kdtree *t, const gs_point *p)
{
    if (!t || !p) return GS_ERR_NULL;
    gs_status s = check_point(p, t->dim);
    if (s != GS_OK) return s;
    if (ht_get(&t->ids, p->id, NULL)) return GS_ERR_ARG;          /* duplicate id */

    int32_t slot = alloc_slot(t);
    if (slot < 0) return GS_ERR_NOMEM;
    if ((s = ht_put(&t->ids, p->id, slot)) != GS_OK) { free_slot(t, slot); return s; }
    gs_node *n = &t->nodes[slot];
    n->p = normalised(p, t->dim);
    n->left = n->right = n->parent = -1;
    n->size = n->live = 1; n->alive = 1; n->axis = 0;
    if (t->root < 0) { t->root = slot; return GS_OK; }

    int32_t cur = t->root;
    for (;;) {                                  /* descend; ties go right */
        gs_node *nd = &t->nodes[cur];
        int ax = nd->axis;
        int32_t *child = n->p.x[ax] < nd->p.x[ax] ? &nd->left : &nd->right;
        if (*child < 0) { *child = slot; n->parent = cur; n->axis = (int8_t)((ax + 1) % t->dim); break; }
        cur = *child;
    }
    int32_t scapegoat = -1;                     /* highest unbalanced ancestor */
    for (int32_t a = n->parent; a >= 0; a = t->nodes[a].parent) {
        gs_node *an = &t->nodes[a];
        an->size++; an->live++;
        int32_t ls = an->left  >= 0 ? t->nodes[an->left].size  : 0;
        int32_t rs = an->right >= 0 ? t->nodes[an->right].size : 0;
        if ((double)(ls > rs ? ls : rs) > t->cfg.alpha * (double)an->size) scapegoat = a;
    }
    return scapegoat >= 0 ? rebuild_subtree(t, scapegoat) : GS_OK;
}

gs_status kd_delete(gs_kdtree *t, int32_t id)
{
    if (!t) return GS_ERR_NULL;
    int32_t slot;
    if (!ht_get(&t->ids, id, &slot)) return GS_ERR_NOTFOUND;
    t->nodes[slot].alive = 0;
    ht_del(&t->ids, id);
    for (int32_t a = slot; a >= 0; a = t->nodes[a].parent) t->nodes[a].live--;
    int32_t used = t->n_nodes - t->n_free, dead = used - kd_live_count(t);
    if (used >= 32 && (double)dead > t->cfg.tomb_frac * (double)used) return kd_rebuild_all(t);
    return GS_OK;
}

gs_status kd_update(gs_kdtree *t, int32_t id, const double *new_x)
{
    if (!t || !new_x) return GS_ERR_NULL;
    int32_t slot;
    if (!ht_get(&t->ids, id, &slot)) return GS_ERR_NOTFOUND;
    gs_point p = t->nodes[slot].p;
    for (int d = 0; d < t->dim; d++) p.x[d] = new_x[d];
    gs_status s = check_point(&p, t->dim);               /* validate before touching the tree */
    if (s != GS_OK) return s;
    if ((s = kd_delete(t, id)) != GS_OK) return s;
    return kd_insert(t, &p);
}

gs_status kd_set_attrs(gs_kdtree *t, int32_t id, float rating, uint8_t cat, uint8_t flags)
{
    if (!t) return GS_ERR_NULL;
    if (rating != rating) return GS_ERR_ARG;
    int32_t slot;
    if (!ht_get(&t->ids, id, &slot)) return GS_ERR_NOTFOUND;
    t->nodes[slot].p.rating = rating; t->nodes[slot].p.cat = cat; t->nodes[slot].p.flags = flags;
    return GS_OK;
}

/* ----------------------------------------------------------------- export */

int     kd_dim(const gs_kdtree *t)           { return t ? t->dim : 0; }
int64_t kd_rebuild_count(const gs_kdtree *t) { return t ? t->rebuilds : 0; }
int32_t kd_free_slots(const gs_kdtree *t)    { return t ? t->n_free : 0; }
int32_t kd_root(const gs_kdtree *t)          { return t ? t->root : -1; }

gs_status kd_export(const gs_kdtree *t, gs_export_node *out, int cap, int *n)
{
    if (!t || !out || !n) return GS_ERR_NULL;
    *n = 0;
    if (cap < 0 || t->root < 0) return cap < 0 ? GS_ERR_ARG : GS_OK;
    int32_t *stack = malloc((size_t)(t->n_nodes ? t->n_nodes : 1) * sizeof *stack);
    if (!stack) return GS_ERR_NOMEM;
    int sp = 0, truncated = 0;
    stack[sp++] = t->root;
    while (sp > 0) {
        int32_t s = stack[--sp];
        const gs_node *nd = &t->nodes[s];
        if (*n >= cap) { truncated = 1; break; }
        gs_export_node *e = &out[(*n)++];
        e->slot = s; e->id = nd->p.id; e->left = nd->left; e->right = nd->right; e->parent = nd->parent;
        e->axis = nd->axis; e->alive = nd->alive;
        for (int d = 0; d < GS_MAXDIM; d++) e->x[d] = nd->p.x[d];
        if (nd->right >= 0) stack[sp++] = nd->right;
        if (nd->left  >= 0) stack[sp++] = nd->left;
    }
    free(stack);
    return truncated ? GS_ERR_FULL : GS_OK;
}

gs_status kd_get_point(const gs_kdtree *t, int32_t id, gs_point *out)
{
    if (!t || !out) return GS_ERR_NULL;
    int32_t s;
    if (!ht_get(&t->ids, id, &s)) return GS_ERR_NOTFOUND;
    *out = t->nodes[s].p;
    return GS_OK;
}

/* --------------------------------------------------------------- validate */

typedef struct {
    const gs_kdtree *t;
    uint8_t *seen;
    int32_t  reached;
    int32_t  height;
} vctx;

static int validate_rec(vctx *c, int32_t id, int32_t parent, int depth,
                        const double *lo, const double *hi,
                        int32_t *size_out, int32_t *live_out)
{
    const gs_kdtree *t = c->t;
    if (id < 0 || id >= t->n_nodes) return 0;
    if (depth > MAX_VALID_DEPTH) return 0;
    if (c->seen[id]) return 0;                       /* cycle or shared node */
    c->seen[id] = 1;
    c->reached++;
    if (depth + 1 > c->height) c->height = depth + 1;

    const gs_node *nd = &t->nodes[id];
    if (nd->parent != parent) return 0;
    if (nd->axis < 0 || nd->axis >= t->dim) return 0;
    for (int d = 0; d < t->dim; d++) {
        double v = nd->p.x[d];
        if (!isfinite(v) || v < lo[d] || v > hi[d]) return 0;
    }
    if (nd->alive > 1) return 0;
    if (nd->alive) {                                 /* hash must map id -> this node */
        int32_t s;
        if (!ht_get(&t->ids, nd->p.id, &s) || s != id) return 0;
    }

    int32_t ls = 0, ll = 0, rs = 0, rl = 0;
    double blo[GS_MAXDIM], bhi[GS_MAXDIM];
    if (nd->left >= 0) {
        memcpy(blo, lo, sizeof blo); memcpy(bhi, hi, sizeof bhi);
        bhi[nd->axis] = nd->p.x[nd->axis];
        if (!validate_rec(c, nd->left, id, depth + 1, blo, bhi, &ls, &ll)) return 0;
    } else if (nd->left != -1) return 0;
    if (nd->right >= 0) {
        memcpy(blo, lo, sizeof blo); memcpy(bhi, hi, sizeof bhi);
        blo[nd->axis] = nd->p.x[nd->axis];
        if (!validate_rec(c, nd->right, id, depth + 1, blo, bhi, &rs, &rl)) return 0;
    } else if (nd->right != -1) return 0;

    int32_t size = 1 + ls + rs;
    int32_t live = (nd->alive ? 1 : 0) + ll + rl;
    if (nd->size != size || nd->live != live) return 0;
    *size_out = size; *live_out = live;
    return 1;
}

gs_status kd_validate(const gs_kdtree *t, gs_kd_info *info)
{
    if (!t) return GS_ERR_NULL;
    if (info) memset(info, 0, sizeof *info);
    if (t->dim < 1 || t->dim > GS_MAXDIM || t->n_nodes < 0 || t->n_nodes > t->cap ||
        t->n_free < 0 || t->n_free > t->n_nodes)
        return GS_ERR_CORRUPT;
    uint8_t *seen = calloc((size_t)(t->n_nodes ? t->n_nodes : 1), 1);
    if (!seen) return GS_ERR_NOMEM;

    int32_t sz = 0, lv = 0;
    vctx c = { t, seen, 0, 0 };
    int ok = 1;
    if (t->root >= 0) {
        if (t->root >= t->n_nodes) ok = 0;
        else {
            double lo[GS_MAXDIM], hi[GS_MAXDIM];
            for (int d = 0; d < GS_MAXDIM; d++) { lo[d] = -INFINITY; hi[d] = INFINITY; }
            ok = validate_rec(&c, t->root, -1, 0, lo, hi, &sz, &lv);
        }
    } else if (t->root != -1) ok = 0;

    if (ok) {                                         /* free list: disjoint from the tree */
        int32_t cnt = 0;
        for (int32_t s = t->free_head; s != -1 && ok; s = t->nodes[s].left) {
            if (s < 0 || s >= t->n_nodes || seen[s] || ++cnt > t->n_free) ok = 0;
            else seen[s] = 2;
        }
        ok = ok && cnt == t->n_free && c.reached + t->n_free == t->n_nodes;
    }
    ok = ok && (int32_t)t->ids.count == lv;           /* hash holds exactly the live ids */
    free(seen);
    if (!ok) return GS_ERR_CORRUPT;
    if (info) { info->n_nodes = sz; info->live = lv; info->height = c.height; }
    return GS_OK;
}
