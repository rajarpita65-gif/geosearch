#include "rank.h"
#include "kdsearch.h"

#include <math.h>
#include <stdlib.h>

static gs_status check_w(const gs_rank_weights *w)
{
    if (!w) return GS_ERR_NULL;
    if (!isfinite(w->w_dist) || !isfinite(w->w_rating) || !isfinite(w->w_avail) ||
        w->w_dist < 0 || w->w_rating < 0 || w->w_avail < 0 ||
        w->w_dist + w->w_rating + w->w_avail <= 0 || !(w->dist_scale > 0) || !isfinite(w->dist_scale))
        return GS_ERR_ARG;
    return GS_OK;
}

double rank_score(const gs_rank_weights *w, double dist, const gs_point *p)
{
    double dn = dist / w->dist_scale; if (dn > 1.0) dn = 1.0;
    double rn = 1.0 - (double)p->rating / 5.0; if (rn < 0) rn = 0; if (rn > 1) rn = 1;
    double an = (p->flags & GS_FLAG_OPEN) ? 0.0 : 1.0;
    return (w->w_dist * dn + w->w_rating * rn + w->w_avail * an) / (w->w_dist + w->w_rating + w->w_avail);
}

static int cmp_ranked(const void *a, const void *b)
{
    const gs_ranked *x = a, *y = b;
    if (x->score != y->score) return x->score < y->score ? -1 : 1;
    return (x->id > y->id) - (x->id < y->id);
}

gs_status kd_rank_topk(const gs_kdtree *t, const double *q, int k, const gs_rank_weights *w,
                       const gs_filter *filter, gs_ranked *out, int *n_out, int *fetched)
{
    if (!t || !q || !out || !n_out) return GS_ERR_NULL;
    gs_status s = check_w(w);
    if (s != GS_OK) return s;
    if (k < 1) return GS_ERR_ARG;
    *n_out = 0;
    int live = kd_live_count(t);
    if (live == 0) { if (fetched) *fetched = 0; return GS_OK; }
    double wsum = w->w_dist + w->w_rating + w->w_avail;

    int m = (int64_t)k * 4 < live ? k * 4 : live;
    if (w->w_dist == 0.0) m = live;                    /* no distance bound: must see everything */
    gs_query_opts o = { GS_PRUNE_BOX, NULL, NULL, filter, 0.0 };
    for (;;) {
        gs_hit *h = malloc((size_t)m * sizeof *h);
        gs_ranked *r = malloc((size_t)m * sizeof *r);
        if (!h || !r) { free(h); free(r); return GS_ERR_NOMEM; }
        int got = 0;
        s = kd_knn(t, q, m, h, &got, &o);
        if (s != GS_OK) { free(h); free(r); return s; }
        for (int i = 0; i < got; i++) {
            int32_t slot; kd_find(t, h[i].id, &slot);
            r[i].id = h[i].id; r[i].dist2 = h[i].dist2;
            r[i].score = rank_score(w, sqrt(h[i].dist2), &t->nodes[slot].p);
        }
        qsort(r, (size_t)got, sizeof *r, cmp_ranked);
        int kk = k < got ? k : got;
        int exhausted = got < m || m >= live;           /* every candidate point has been seen */
        double dm = got > 0 ? sqrt(h[got - 1].dist2) : 0.0;
        double bound = w->w_dist * (dm / w->dist_scale > 1.0 ? 1.0 : dm / w->dist_scale) / wsum;
        if (exhausted || (kk == k && r[k - 1].score <= bound)) {
            for (int i = 0; i < kk; i++) out[i] = r[i];
            *n_out = kk;
            if (fetched) *fetched = got;
            free(h); free(r);
            return GS_OK;
        }
        free(h); free(r);
        m = (int64_t)m * 2 < live ? m * 2 : live;
    }
}
