#include "kdsearch.h"
#include "bruteforce.h"
#include "rank.h"
#include "gs_rng.h"
#include "test_util.h"
#include <math.h>
#include <string.h>

static gs_point *gen(int n, int dim, gs_rng *r)
{
    gs_point *p = calloc((size_t)n, sizeof *p);
    for (int i = 0; i < n; i++) {
        p[i].id = i + 100;
        for (int d = 0; d < dim; d++) p[i].x[d] = gs_rng_range(r, -100, 100);
        p[i].rating = (float)gs_rng_below(r, 51) / 10.0f;               /* 0.0 .. 5.0 */
        p[i].cat = (uint8_t)gs_rng_below(r, 6);
        p[i].flags = (uint8_t)gs_rng_below(r, 4);                        /* open / emergency bits */
    }
    return p;
}

static gs_filter rnd_filter(gs_rng *r)
{
    gs_filter f; memset(&f, 0, sizeof f);
    if (gs_rng_below(r, 2)) f.cat_mask = (uint32_t)(1u + gs_rng_below(r, 63));
    f.min_rating = (float)gs_rng_below(r, 45) / 10.0f;
    f.require_flags = (uint8_t)gs_rng_below(r, 4);
    return f;
}

static int subset(const gs_point *p, int n, const gs_filter *f, gs_point *out)
{
    int m = 0;
    for (int i = 0; i < n; i++) if (gs_filter_pass(f, &p[i])) out[m++] = p[i];
    return m;
}

static void test_filters(void)
{
    gs_rng r; gs_rng_seed(&r, 11);
    gs_filter any = { 0, -1.0f, 0 };
    gs_point probe = { 1, {0, 0, 0}, 2.0f, 40, 0 };
    CHECK(gs_filter_pass(NULL, &probe) && gs_filter_pass(&any, &probe));
    gs_filter cm = { 1u << 3, 0, 0 }; CHECK(!gs_filter_pass(&cm, &probe));          /* category >= 32 with a mask */
    for (int dim = 1; dim <= 3; dim++) {
        int n = 2000; gs_point *p = gen(n, dim, &r), *sub = malloc((size_t)n * sizeof *sub);
        gs_kdtree *t; CHECK(kd_build(&t, p, n, dim, NULL) == GS_OK);
        for (int rep = 0; rep < 60; rep++) {
            gs_filter f = rnd_filter(&r); int m = subset(p, n, &f, sub);
            double q[3] = {0, 0, 0}; for (int d = 0; d < dim; d++) q[d] = gs_rng_range(&r, -120, 120);
            gs_query_opts o = { (gs_prune_mode)(rep % 2), NULL, NULL, &f, 0.0 };
            gs_hit a, b; gs_status s1 = kd_nn(t, q, &a, &o), s2 = bf_nn(sub, m, dim, q, &b, NULL);
            CHECK(s1 == s2); if (s1 == GS_OK) CHECK(a.dist2 == b.dist2);
            gs_hit ha[15], hb[15]; int na, nb;
            CHECK(kd_knn(t, q, 15, ha, &na, &o) == GS_OK && bf_knn(sub, m, dim, q, 15, hb, &nb, NULL) == GS_OK && na == nb);
            int ok = 1; for (int i = 0; i < na; i++) if (ha[i].dist2 != hb[i].dist2) ok = 0; CHECK(ok);
            gs_result_buf r1 = { NULL, 0, 0, 0, 0 }, r2 = { NULL, 0, 0, 0, 0 };
            double rad = gs_rng_range(&r, 0, 80);
            CHECK(kd_radius(t, q, rad, &r1, &o) == GS_OK && bf_radius(sub, m, dim, q, rad, &r2, NULL) == GS_OK && r1.total == r2.total);
            double lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0}; for (int d = 0; d < dim; d++) { lo[d] = q[d] - 40; hi[d] = q[d] + 40; }
            CHECK(kd_range(t, lo, hi, &r1, &o) == GS_OK && bf_range(sub, m, dim, lo, hi, &r2, NULL) == GS_OK && r1.total == r2.total);
        }
        kd_free(t); free(p); free(sub);
    }
}

static void test_approximate(void)
{
    gs_rng r; gs_rng_seed(&r, 21);
    int n = 20000; gs_point *p = gen(n, 3, &r);
    gs_kdtree *t; CHECK(kd_build(&t, p, n, 3, NULL) == GS_OK);
    double q0[3] = {0, 0, 0}; gs_hit h; int m;
    gs_query_opts bad = { GS_PRUNE_BOX, NULL, NULL, NULL, -0.1 };
    CHECK(kd_nn(t, q0, &h, &bad) == GS_ERR_ARG && kd_knn(t, q0, 3, &h, &m, &bad) == GS_ERR_ARG);
    bad.eps = __builtin_nan(""); CHECK(kd_nn(t, q0, &h, &bad) == GS_ERR_ARG);
    double epss[] = { 0.0, 0.1, 0.5, 1.0, 3.0 };
    printf("  approximate kNN (k=10, n=%d, 3D, 300 queries): eps | avg nodes visited | exact-neighbour recall | worst ratio dist/exact\n", n);
    for (unsigned ei = 0; ei < 5; ei++) {
        double eps = epss[ei]; long long vis = 0; int found = 0, total = 0; double worst = 1.0;
        for (int qi = 0; qi < 300; qi++) {
            double q[3]; for (int d = 0; d < 3; d++) q[d] = gs_rng_range(&r, -100, 100);
            gs_stats st; gs_query_opts o = { GS_PRUNE_BOX, &st, NULL, NULL, eps };
            gs_hit ha[10], hb[10]; int na, nb;
            CHECK(kd_knn(t, q, 10, ha, &na, &o) == GS_OK && bf_knn(p, n, 3, q, 10, hb, &nb, NULL) == GS_OK && na == 10 && nb == 10);
            vis += st.nodes_visited;
            for (int i = 0; i < 10; i++) {
                double ratio = hb[i].dist2 > 0 ? sqrt(ha[i].dist2 / hb[i].dist2) : 1.0;
                CHECK(ratio <= 1.0 + eps + 1e-12);                     /* the (1+eps) guarantee, per rank */
                if (ratio > worst) worst = ratio;
                total++;
                for (int j = 0; j < 10; j++) if (ha[i].id == hb[j].id) { found++; break; }
            }
            if (eps == 0.0) { int ok = 1; for (int i = 0; i < 10; i++) if (ha[i].dist2 != hb[i].dist2) ok = 0; CHECK(ok); }
        }
        printf("    eps=%.1f | %8.1f | %5.1f%% | %.3f\n", eps, (double)vis / 300, 100.0 * found / total, worst);
    }
    gs_result_buf b1 = { NULL, 0, 0, 0, 0 }, b2 = { NULL, 0, 0, 0, 0 };           /* radius ignores eps */
    gs_query_opts oe = { GS_PRUNE_BOX, NULL, NULL, NULL, 2.0 };
    CHECK(kd_radius(t, q0, 30, &b1, &oe) == GS_OK && kd_radius(t, q0, 30, &b2, NULL) == GS_OK && b1.total == b2.total);
    kd_free(t); free(p);
}

static void test_ranking(void)
{
    gs_rng r; gs_rng_seed(&r, 31);
    int n = 3000; gs_point *p = gen(n, 2, &r);
    gs_kdtree *t; CHECK(kd_build(&t, p, n, 2, NULL) == GS_OK);
    gs_point *sub = malloc((size_t)n * sizeof *sub);
    long long fetched_sum = 0; int runs = 0;
    for (int rep = 0; rep < 150; rep++) {
        gs_rank_weights w = { gs_rng_range(&r, 0, 1), gs_rng_range(&r, 0, 1), gs_rng_range(&r, 0, 1), gs_rng_range(&r, 5, 400) };
        if (rep % 10 == 0) w.w_dist = 0.0;                      /* no distance bound: must scan everything */
        if (rep % 10 == 1) { w.w_rating = 0; w.w_avail = 0; w.w_dist = 1; }  /* pure distance == kNN */
        if (w.w_dist + w.w_rating + w.w_avail <= 0) w.w_dist = 1;
        gs_filter f = rnd_filter(&r); int use_f = rep % 3 == 0;
        int ns = subset(p, n, use_f ? &f : &(gs_filter){0, -1.0f, 0}, sub);
        double q[3] = {gs_rng_range(&r, -150, 150), gs_rng_range(&r, -150, 150), 0};
        int k = 1 + (int)gs_rng_below(&r, 12);
        gs_ranked out[12]; int no, fetched = 0;
        CHECK(kd_rank_topk(t, q, k, &w, use_f ? &f : NULL, out, &no, &fetched) == GS_OK);
        /* reference: score every candidate, sort, take k */
        double *sc = malloc((size_t)(ns ? ns : 1) * sizeof *sc);
        for (int i = 0; i < ns; i++) sc[i] = rank_score(&w, sqrt(gs_dist2(q, sub[i].x, 2)), &sub[i]);
        qsort(sc, (size_t)ns, sizeof *sc, cmp_double);
        int want = k < ns ? k : ns;
        CHECK(no == want);
        int ok = 1; for (int i = 0; i < no; i++) if (out[i].score != sc[i]) ok = 0;
        CHECK(ok);
        for (int i = 1; i < no; i++) CHECK(out[i - 1].score <= out[i].score);
        if (w.w_dist > 0) { fetched_sum += fetched; runs++; }
        free(sc);
    }
    printf("  exact ranked top-k: avg candidates fetched = %.1f of %d points (distance bound stopped retrieval early)\n",
           (double)fetched_sum / runs, n);
    CHECK((double)fetched_sum / runs < n / 2.0);
    gs_ranked o1[3]; int no; double q[3] = {0, 0, 0};
    gs_rank_weights bad1 = { 0, 0, 0, 10 }, bad2 = { 1, 0, 0, 0 }, bad3 = { -1, 1, 0, 10 }, ok1 = { 1, 1, 1, 10 };
    CHECK(kd_rank_topk(t, q, 3, &bad1, NULL, o1, &no, NULL) == GS_ERR_ARG && kd_rank_topk(t, q, 3, &bad2, NULL, o1, &no, NULL) == GS_ERR_ARG);
    CHECK(kd_rank_topk(t, q, 3, &bad3, NULL, o1, &no, NULL) == GS_ERR_ARG && kd_rank_topk(t, q, 0, &ok1, NULL, o1, &no, NULL) == GS_ERR_ARG);
    CHECK(kd_rank_topk(NULL, q, 3, &ok1, NULL, o1, &no, NULL) == GS_ERR_NULL && kd_rank_topk(t, q, 3, NULL, NULL, o1, &no, NULL) == GS_ERR_NULL);
    /* the nearest point is not always the best: a far, well-rated, open point can outrank a near, poor, closed one */
    gs_point two[2] = { {1, {1, 0, 0}, 0.5f, 0, 0}, {2, {5, 0, 0}, 5.0f, 0, GS_FLAG_OPEN} };
    gs_kdtree *t2; CHECK(kd_build(&t2, two, 2, 2, NULL) == GS_OK);
    gs_rank_weights wr = { 0.2, 0.5, 0.3, 100 };
    gs_ranked rk[2]; gs_hit nn; kd_nn(t2, q, &nn, NULL);
    CHECK(kd_rank_topk(t2, q, 2, &wr, NULL, rk, &no, NULL) == GS_OK && nn.id == 1 && rk[0].id == 2);
    kd_free(t2);
    free(sub); kd_free(t); free(p);
}

int main(void)
{
    test_filters();
    test_approximate();
    test_ranking();
    TEST_REPORT("test_features");
}
