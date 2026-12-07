#include "kdsearch.h"
#include "bruteforce.h"
#include "gs_rng.h"
#include "test_util.h"
#include <math.h>
#include <string.h>

typedef enum { K_UNIFORM, K_GRID, K_DUPS, K_ALLSAME, K_CONSTAXIS, K_NKINDS } kind_t;

static gs_point *gen(int n, int dim, kind_t kind, gs_rng *r)
{
    gs_point *p = calloc((size_t)(n ? n : 1), sizeof *p);
    for (int i = 0; i < n; i++) {
        p[i].id = i * 3 + 1;                      /* ids are NOT array indices */
        for (int d = 0; d < dim; d++) {
            double v;
            switch (kind) {
            case K_GRID:      v = (double)gs_rng_below(r, 8); break;           /* many ties */
            case K_DUPS:      v = (double)(gs_rng_below(r, 5) * 10) - 20; break;/* few distinct, negative */
            case K_ALLSAME:   v = -7.0; break;
            case K_CONSTAXIS: v = d == 0 ? 3.0 : gs_rng_range(r, -100, 100); break;
            default:          v = gs_rng_range(r, -200, 200);
            }
            p[i].x[d] = v;
        }
    }
    return p;
}

static void make_query(double *q, const gs_point *pts, int n, int dim, gs_rng *r)
{
    int mode = (int)gs_rng_below(r, 4);
    for (int d = 0; d < GS_MAXDIM; d++) q[d] = 0;
    if (mode == 0 && n > 0) {                       /* on / next to a data point */
        const gs_point *p = &pts[gs_rng_below(r, (uint32_t)n)];
        for (int d = 0; d < dim; d++) q[d] = p->x[d] + (double)((int)gs_rng_below(r, 3) - 1) * (gs_rng_below(r, 2) ? 1.0 : 0.0);
    } else if (mode == 1) {                         /* far outside */
        for (int d = 0; d < dim; d++) q[d] = gs_rng_range(r, -1e5, 1e5);
    } else {
        for (int d = 0; d < dim; d++) q[d] = gs_rng_range(r, -250, 250);
    }
}

/* id -> point lookup (linear; ids unique) */
static const gs_point *find_pt(const gs_point *pts, int n, int id)
{
    for (int i = 0; i < n; i++) if (pts[i].id == id) return &pts[i];
    return NULL;
}

/* Independent oracle: full sort of all distances (no heap, no pruning). */
static void oracle_dists(const gs_point *pts, int n, int dim, const double *q, double *d2)
{
    for (int i = 0; i < n; i++) d2[i] = gs_dist2(q, pts[i].x, dim);
    qsort(d2, (size_t)n, sizeof *d2, cmp_double);
}

/* Compare one engine (tree or brute force) against the oracle for all four queries. */
static void check_one(const gs_kdtree *t, const gs_point *pts, int n, int dim,
                      const double *q, gs_rng *r, const gs_query_opts *opts, int use_tree)
{
    double *od = malloc((size_t)(n ? n : 1) * sizeof *od);
    oracle_dists(pts, n, dim, q, od);
    gs_hit *hits = malloc((size_t)(n + 16) * sizeof *hits);
    gs_hit hit;

    /* ---- NN ---- */
    gs_status s = use_tree ? kd_nn(t, q, &hit, opts) : bf_nn(pts, n, dim, q, &hit, NULL);
    if (n == 0) CHECK(s == GS_ERR_NOTFOUND);
    else {
        CHECK(s == GS_OK && hit.dist2 == od[0]);
        const gs_point *p = find_pt(pts, n, hit.id);
        CHECK(p && gs_dist2(q, p->x, dim) == hit.dist2);
    }

    /* ---- kNN ---- */
    int ks[] = { 1, 2, 5, 17, n, n + 5 };
    for (int ki = 0; ki < 6; ki++) {
        int k = ks[ki]; if (k < 1) continue;
        int m = -1;
        s = use_tree ? kd_knn(t, q, k, hits, &m, opts) : bf_knn(pts, n, dim, q, k, hits, &m, NULL);
        int want = k < n ? k : n;
        CHECK(s == GS_OK && m == want);
        int ok = (m == want);
        for (int i = 0; i < m && ok; i++) {
            const gs_point *p = find_pt(pts, n, hits[i].id);
            ok = p && gs_dist2(q, p->x, dim) == hits[i].dist2 && hits[i].dist2 == od[i];
            if (i > 0 && ok) ok = hits[i - 1].dist2 <= hits[i].dist2 && hits[i - 1].id != hits[i].id;
        }
        CHECK(ok);
    }

    /* ---- radius, incl. buffer sizes ---- */
    double radii[] = { 0.0, 0.5, 1.0, 3.0, 10.0, 50.0, 1e3, 1e9 };
    for (int ri = 0; ri < 8; ri++) {
        double rad = radii[ri], r2 = rad * rad;
        int expect = 0;
        for (int i = 0; i < n; i++) if (od[i] <= r2) expect++;
        int caps[] = { 0, 1, expect - 1, expect, expect + 10 };
        for (int ci = 0; ci < 5; ci++) {
            int cap = caps[ci]; if (cap < 0) continue;
            gs_result_buf b = { cap ? hits : NULL, cap, -9, -9, 7 };
            s = use_tree ? kd_radius(t, q, rad, &b, opts) : bf_radius(pts, n, dim, q, rad, &b, NULL);
            int ret = expect < cap ? expect : cap;
            CHECK(s == GS_OK && b.total == expect && b.returned == ret);
            CHECK(b.truncated == (expect > cap ? 1 : 0));
            int ok = 1;                                  /* subset, unique, within radius */
            for (int i = 0; i < b.returned && ok; i++) {
                const gs_point *p = find_pt(pts, n, hits[i].id);
                ok = p && gs_dist2(q, p->x, dim) == hits[i].dist2 && hits[i].dist2 <= r2;
                for (int j = 0; j < i && ok; j++) ok = hits[j].id != hits[i].id;
            }
            CHECK(ok);
        }
    }

    /* ---- range ---- */
    for (int bi = 0; bi < 4; bi++) {
        double lo[GS_MAXDIM] = {0}, hi[GS_MAXDIM] = {0};
        for (int d = 0; d < dim; d++) {
            double a = q[d], b2;
            if (bi == 0) b2 = a;                                   /* degenerate box */
            else if (bi == 1) b2 = a + gs_rng_range(r, 0, 60);
            else if (bi == 2) { a = -1e6; b2 = 1e6; }              /* everything */
            else b2 = a + gs_rng_range(r, 0, 5);
            lo[d] = a < b2 ? a : b2; hi[d] = a < b2 ? b2 : a;
        }
        int expect = 0;
        for (int i = 0; i < n; i++) {
            int in = 1;
            for (int d = 0; d < dim; d++) if (pts[i].x[d] < lo[d] || pts[i].x[d] > hi[d]) in = 0;
            expect += in;
        }
        gs_hit *big = malloc((size_t)(n + 1) * sizeof *big);
        gs_result_buf b = { big, n + 1, 0, 0, 0 };
        s = use_tree ? kd_range(t, lo, hi, &b, opts) : bf_range(pts, n, dim, lo, hi, &b, NULL);
        CHECK(s == GS_OK && b.total == expect && b.returned == expect && !b.truncated);
        int ok = 1;
        for (int i = 0; i < b.returned && ok; i++) {
            const gs_point *p = find_pt(pts, n, big[i].id);
            ok = p != NULL;
            for (int d = 0; d < dim && ok; d++) ok = p->x[d] >= lo[d] && p->x[d] <= hi[d];
            for (int j = 0; j < i && ok; j++) ok = big[j].id != big[i].id;
        }
        CHECK(ok);
        gs_result_buf small = { NULL, 0, 0, 0, 0 };               /* count-only */
        s = use_tree ? kd_range(t, lo, hi, &small, opts) : bf_range(pts, n, dim, lo, hi, &small, NULL);
        CHECK(s == GS_OK && small.total == expect && small.returned == 0 && small.truncated == (expect > 0));
        free(big);
    }
    free(od); free(hits);
}

static void test_args(void)
{
    gs_point pts[3] = { {10, {0, 0, 0}}, {11, {1, 1, 0}}, {12, {5, 5, 0}} };
    gs_kdtree *t; CHECK(kd_build(&t, pts, 3, 2, NULL) == GS_OK);
    double q[3] = {0.5, 0.5, 0}, nanq[3] = {0, __builtin_nan(""), 0}, farq[3] = {1e200, 0, 0};
    gs_hit h[4]; int m; gs_result_buf b = { h, 4, 0, 0, 0 };
    CHECK(kd_nn(NULL, q, h, NULL) == GS_ERR_NULL && kd_nn(t, NULL, h, NULL) == GS_ERR_NULL);
    CHECK(kd_nn(t, q, NULL, NULL) == GS_ERR_NULL);
    CHECK(kd_nn(t, nanq, h, NULL) == GS_ERR_COORD && kd_nn(t, farq, h, NULL) == GS_ERR_COORD);
    CHECK(kd_knn(t, q, 0, h, &m, NULL) == GS_ERR_ARG && kd_knn(t, q, -2, h, &m, NULL) == GS_ERR_ARG);
    CHECK(kd_knn(t, q, 1, NULL, &m, NULL) == GS_ERR_NULL && kd_knn(t, q, 1, h, NULL, NULL) == GS_ERR_NULL);
    CHECK(kd_knn(t, nanq, 1, h, &m, NULL) == GS_ERR_COORD);
    CHECK(kd_radius(t, q, -1, &b, NULL) == GS_ERR_ARG && kd_radius(t, q, __builtin_nan(""), &b, NULL) == GS_ERR_ARG);
    CHECK(kd_radius(t, q, __builtin_inf(), &b, NULL) == GS_ERR_ARG);
    CHECK(kd_radius(t, q, 1, NULL, NULL) == GS_ERR_NULL);
    gs_result_buf bad1 = { NULL, 4, 0, 0, 0 }, bad2 = { h, -1, 0, 0, 0 };
    CHECK(kd_radius(t, q, 1, &bad1, NULL) == GS_ERR_NULL && kd_radius(t, q, 1, &bad2, NULL) == GS_ERR_ARG);
    double lo[3] = {0, 0, 0}, hi[3] = {1, 1, 0}, inv[3] = {-1, 5, 0};
    CHECK(kd_range(t, lo, hi, &b, NULL) == GS_OK && b.total == 2);
    CHECK(kd_range(t, hi, lo, &b, NULL) == GS_ERR_ARG);            /* lo > hi */
    CHECK(kd_range(t, lo, inv, &b, NULL) == GS_ERR_ARG);           /* hi[0] < lo[0] */
    CHECK(kd_range(t, lo, NULL, &b, NULL) == GS_ERR_NULL);
    CHECK(bf_nn(pts, 3, 4, q, h, NULL) == GS_ERR_ARG && bf_knn(pts, 3, 2, q, 0, h, &m, NULL) == GS_ERR_ARG);
    /* radius exactly on a point: inclusive */
    double q2[3] = {3, 0, 0}; gs_point two[2] = { {1, {0, 0, 0}}, {2, {6, 0, 0}} };
    kd_free(t); CHECK(kd_build(&t, two, 2, 2, NULL) == GS_OK);
    CHECK(kd_radius(t, q2, 3.0, &b, NULL) == GS_OK && b.total == 2);       /* both at exactly 3 */
    CHECK(kd_radius(t, q2, 2.999999, &b, NULL) == GS_OK && b.total == 0);
    kd_free(t);
    /* empty tree */
    CHECK(kd_build(&t, NULL, 0, 2, NULL) == GS_OK);
    CHECK(kd_nn(t, q, h, NULL) == GS_ERR_NOTFOUND);
    CHECK(kd_knn(t, q, 3, h, &m, NULL) == GS_OK && m == 0);
    CHECK(kd_radius(t, q, 5, &b, NULL) == GS_OK && b.total == 0 && b.returned == 0 && !b.truncated);
    CHECK(kd_range(t, lo, hi, &b, NULL) == GS_OK && b.total == 0);
    kd_free(t);
}

/* ---- tombstones: set alive=0 by hand, repair counters, compare with live subset ---- */
static void recount(gs_kdtree *t, int32_t id)
{
    if (id < 0) return;
    gs_node *nd = &t->nodes[id];
    recount(t, nd->left); recount(t, nd->right);
    nd->live = (nd->alive ? 1 : 0) + (nd->left >= 0 ? t->nodes[nd->left].live : 0)
                                  + (nd->right >= 0 ? t->nodes[nd->right].live : 0);
}
static void kill_node(gs_kdtree *t, int32_t i)      /* tombstone + keep hash in sync */
{
    if (t->nodes[i].alive) { t->nodes[i].alive = 0; ht_del(&t->ids, t->nodes[i].p.id); }
}
static void kill_subtree(gs_kdtree *t, int32_t id)
{
    if (id < 0) return;
    kill_node(t, id); kill_subtree(t, t->nodes[id].left); kill_subtree(t, t->nodes[id].right);
}

static void test_tombstones(void)
{
    gs_rng r; gs_rng_seed(&r, 4242);
    for (int dim = 1; dim <= 3; dim++)
        for (int variant = 0; variant < 4; variant++) {
            int n = 1500;
            gs_point *pts = gen(n, dim, variant == 3 ? K_GRID : K_UNIFORM, &r);
            gs_kdtree *t; CHECK(kd_build(&t, pts, n, dim, NULL) == GS_OK);
            if (variant == 0) { for (int i = 0; i < n; i++) if (gs_rng_below(&r, 100) < 40) kill_node(t, i); }
            else if (variant == 1) { kill_subtree(t, t->nodes[t->root].left); }
            else if (variant == 2) { for (int i = 0; i < n; i++) if (gs_rng_below(&r, 100) < 95) kill_node(t, i); }
            else { for (int i = 0; i < n; i += 2) kill_node(t, i); }
            recount(t, t->root);
            CHECK(kd_validate(t, NULL) == GS_OK);
            gs_point *live = malloc((size_t)n * sizeof *live); int nl = 0;
            for (int i = 0; i < n; i++) if (t->nodes[i].alive) live[nl++] = t->nodes[i].p;
            CHECK(nl == kd_live_count(t));
            for (int pm = 0; pm < 2; pm++) {
                gs_query_opts o = { (gs_prune_mode)pm, NULL, NULL };
                for (int qi = 0; qi < 25; qi++) {
                    double q[3]; make_query(q, pts, n, dim, &r);
                    check_one(t, live, nl, dim, q, &r, &o, 1);
                }
            }
            free(live); kd_free(t); free(pts);
        }
    /* everything dead */
    gs_point *pts = gen(100, 2, K_UNIFORM, &r);
    gs_kdtree *t; CHECK(kd_build(&t, pts, 100, 2, NULL) == GS_OK);
    kill_subtree(t, t->root); recount(t, t->root);
    CHECK(kd_validate(t, NULL) == GS_OK && kd_live_count(t) == 0);
    double q[3] = {0, 0, 0}; gs_hit h[3]; int m = 5; gs_result_buf b = { h, 3, 0, 0, 0 };
    gs_stats st; gs_query_opts o = { GS_PRUNE_PLANE, &st, NULL };
    CHECK(kd_nn(t, q, h, &o) == GS_ERR_NOTFOUND && st.nodes_visited == 0 && st.pruned_subtrees == 1);
    CHECK(kd_knn(t, q, 3, h, &m, NULL) == GS_OK && m == 0);
    CHECK(kd_radius(t, q, 1e6, &b, NULL) == GS_OK && b.total == 0);
    kd_free(t); free(pts);
}

static int same_hits(const gs_hit *a, const gs_hit *b, int n)   /* field-wise: structs have padding */
{
    for (int i = 0; i < n; i++) if (a[i].id != b[i].id || a[i].dist2 != b[i].dist2) return 0;
    return 1;
}
static int same_event(const gs_trace_event *a, const gs_trace_event *b)
{
    return a->node == b->node && a->value == b->value && a->bound == b->bound &&
           a->type == b->type && a->axis == b->axis;
}

/* ---- statistics and trace ---- */
static void test_stats_and_trace(void)
{
    gs_rng r; gs_rng_seed(&r, 31337);
    int n = 20000;
    gs_point *pts = gen(n, 2, K_UNIFORM, &r);
    gs_kdtree *t; CHECK(kd_build(&t, pts, n, 2, NULL) == GS_OK);
    /* in-domain (inside the data's bounding box) vs far-away queries, reported separately */
    long long vis[2][2] = {{0, 0}, {0, 0}};            /* [far][mode] */
    int nq[2] = {0, 0};
    for (int qi = 0; qi < 400; qi++) {
        int far = qi % 2;
        double q[3] = {0, 0, 0};
        for (int d = 0; d < 2; d++) q[d] = far ? gs_rng_range(&r, 1e3, 1e5) : gs_rng_range(&r, -200, 200);
        gs_stats sp, sb, sbf; gs_hit a, b, c;
        gs_query_opts op = { GS_PRUNE_PLANE, &sp, NULL }, ob = { GS_PRUNE_BOX, &sb, NULL };
        CHECK(kd_nn(t, q, &a, &op) == GS_OK && kd_nn(t, q, &b, &ob) == GS_OK);
        CHECK(bf_nn(pts, n, 2, q, &c, &sbf) == GS_OK);
        CHECK(a.dist2 == c.dist2 && b.dist2 == c.dist2);
        CHECK(sbf.dist_calcs == n && sbf.nodes_visited == n);
        CHECK(sb.nodes_visited <= sp.nodes_visited);       /* box bound is never weaker */
        CHECK(sp.dist_calcs <= sp.nodes_visited && sb.dist_calcs <= sb.nodes_visited);
        vis[far][0] += sp.nodes_visited; vis[far][1] += sb.nodes_visited; nq[far]++;
    }
    CHECK(vis[0][0] / nq[0] < n / 100);                    /* in-domain: <1% of a linear scan  */
    CHECK(vis[1][1] / nq[1] < n / 20 && vis[1][1] < vis[1][0]);   /* far away: box << plane */
    printf("  NN n=%d 2D avg nodes visited (brute force = %d):\n"
           "    in-domain queries : plane=%.1f  box=%.1f\n"
           "    far-away queries  : plane=%.1f  box=%.1f\n", n, n,
           (double)vis[0][0] / nq[0], (double)vis[0][1] / nq[0],
           (double)vis[1][0] / nq[1], (double)vis[1][1] / nq[1]);

    /* trace consistency + cap behaviour + identical results with/without tracing */
    for (int qi = 0; qi < 20; qi++) {
        double q[3]; make_query(q, pts, n, 2, &r);
        gs_hit plain[10], traced[10], capped[10]; int m1, m2, m3;
        gs_trace big, tiny; gs_stats st;
        CHECK(gs_trace_init(&big, 100000) == GS_OK && gs_trace_init(&tiny, 7) == GS_OK);
        gs_query_opts ob = { GS_PRUNE_BOX, &st, &big }, ot = { GS_PRUNE_BOX, NULL, &tiny };
        CHECK(kd_knn(t, q, 10, plain, &m1, NULL) == GS_OK);
        CHECK(kd_knn(t, q, 10, traced, &m2, &ob) == GS_OK);
        CHECK(kd_knn(t, q, 10, capped, &m3, &ot) == GS_OK);
        CHECK(m1 == 10 && m2 == 10 && m3 == 10);
        CHECK(same_hits(plain, traced, 10) && same_hits(plain, capped, 10));
        long long visits = 0, prunes = 0, accepts = 0;
        for (int i = 0; i < big.count; i++) {
            visits += big.ev[i].type == GS_EV_VISIT; prunes += big.ev[i].type == GS_EV_PRUNE;
            accepts += big.ev[i].type == GS_EV_ACCEPT;
        }
        CHECK(!big.truncated && big.count == big.total);
        CHECK(visits == st.nodes_visited && prunes == st.pruned_subtrees && accepts >= 10);
        CHECK(tiny.count == 7 && tiny.truncated == 1 && tiny.total == big.total);
        for (int i = 0; i < tiny.count; i++)                    /* prefix of the full trace */
            CHECK(same_event(&tiny.ev[i], &big.ev[i]));
        gs_trace_free(&big); gs_trace_free(&tiny); gs_trace_free(&big);
    }
    gs_trace bad; CHECK(gs_trace_init(&bad, 0) == GS_ERR_ARG && gs_trace_init(NULL, 5) == GS_ERR_NULL);
    gs_trace_free(NULL);
    kd_free(t); free(pts);
}

int main(int argc, char **argv)
{
    int quick = argc > 1 && strcmp(argv[1], "quick") == 0;   /* smaller sizes, for Valgrind */
    test_args();

    gs_rng r; gs_rng_seed(&r, 20261122);
    int sizes[] = { 0, 1, 2, 3, 10, 100, 1000, 3000 };
    for (unsigned si = 0; si < (quick ? 6u : sizeof sizes / sizeof *sizes); si++)
        for (int dim = 1; dim <= 3; dim++)
            for (int kind = 0; kind < K_NKINDS; kind++) {
                int n = sizes[si];
                gs_point *pts = gen(n, dim, (kind_t)kind, &r);
                for (int pol = 0; pol < 2; pol++) {
                    gs_kd_config cfg = { (gs_split_policy)pol };
                    gs_kdtree *t; CHECK(kd_build(&t, pts, n, dim, &cfg) == GS_OK);
                    int nq = n > 1000 ? 12 : 30;
                    for (int qi = 0; qi < nq; qi++) {
                        double q[3]; make_query(q, pts, n, dim, &r);
                        check_one(NULL, pts, n, dim, q, &r, NULL, 0);          /* brute force vs oracle */
                        for (int pm = 0; pm < 2; pm++) {
                            gs_query_opts o = { (gs_prune_mode)pm, NULL, NULL };
                            check_one(t, pts, n, dim, q, &r, &o, 1);           /* KD-tree vs oracle     */
                        }
                    }
                    kd_free(t);
                }
                free(pts);
            }
    test_tombstones();
    test_stats_and_trace();
    TEST_REPORT("test_search");
}
