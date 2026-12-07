#include "kdsearch.h"
#include "bruteforce.h"
#include "gs_rng.h"
#include "test_util.h"
#include <math.h>
#include <string.h>

static int floor_log2(int n) { int l = 0; while (n > 1) { n >>= 1; l++; } return l; }

/* mirror of the live point set, kept by the test with plain arrays */
typedef struct { gs_point *p; int n, cap; } mirror;
static void m_add(mirror *m, const gs_point *p)
{
    if (m->n == m->cap) { m->cap = m->cap ? m->cap * 2 : 64; m->p = realloc(m->p, (size_t)m->cap * sizeof *m->p); }
    m->p[m->n++] = *p;
}
static int m_find(const mirror *m, int32_t id) { for (int i = 0; i < m->n; i++) if (m->p[i].id == id) return i; return -1; }
static void m_del(mirror *m, int i) { m->p[i] = m->p[--m->n]; }

static gs_point rnd_point(gs_rng *r, int32_t id, int dim, int style)
{
    gs_point p; memset(&p, 0, sizeof p);
    p.id = id;
    for (int d = 0; d < dim; d++) {
        if (style == 0)      p.x[d] = gs_rng_range(r, -100, 100);
        else if (style == 1) p.x[d] = (double)gs_rng_below(r, 6);        /* many duplicate coords */
        else                 p.x[d] = d == 0 ? id * 0.001 : 0.0;       /* sorted line: worst case */
    }
    p.rating = (float)gs_rng_range(r, 0, 5); p.cat = (uint8_t)gs_rng_below(r, 4); p.flags = (uint8_t)gs_rng_below(r, 2);
    return p;
}

/* Compare tree answers with brute force over the mirror. */
static void compare(const gs_kdtree *t, const mirror *m, int dim, gs_rng *r)
{
    gs_kd_info info;
    CHECK(kd_validate(t, &info) == GS_OK);
    CHECK(kd_live_count(t) == m->n && info.live == m->n);
    double q[3] = {0, 0, 0};
    for (int d = 0; d < dim; d++) q[d] = gs_rng_range(r, -110, 110);
    gs_hit a, b; int na, nb;
    gs_hit ha[20], hb[20];
    gs_status s1 = kd_nn(t, q, &a, NULL), s2 = bf_nn(m->p, m->n, dim, q, &b, NULL);
    CHECK(s1 == s2);
    if (s1 == GS_OK) CHECK(a.dist2 == b.dist2);
    CHECK(kd_knn(t, q, 7, ha, &na, NULL) == GS_OK && bf_knn(m->p, m->n, dim, q, 7, hb, &nb, NULL) == GS_OK && na == nb);
    int ok = 1; for (int i = 0; i < na; i++) if (ha[i].dist2 != hb[i].dist2) ok = 0;
    CHECK(ok);
    gs_result_buf r1 = { NULL, 0, 0, 0, 0 }, r2 = { NULL, 0, 0, 0, 0 };
    double rad = gs_rng_range(r, 0, 60);
    CHECK(kd_radius(t, q, rad, &r1, NULL) == GS_OK && bf_radius(m->p, m->n, dim, q, rad, &r2, NULL) == GS_OK);
    CHECK(r1.total == r2.total);
    double lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
    for (int d = 0; d < dim; d++) { lo[d] = q[d] - 30; hi[d] = q[d] + 30; }
    CHECK(kd_range(t, lo, hi, &r1, NULL) == GS_OK && bf_range(m->p, m->n, dim, lo, hi, &r2, NULL) == GS_OK);
    CHECK(r1.total == r2.total);
}

static void test_args(void)
{
    gs_kdtree *t; gs_point a = { 1, {1, 2, 0} }, b = { 2, {3, 4, 0} };
    CHECK(kd_build(&t, NULL, 0, 2, NULL) == GS_OK);
    CHECK(kd_insert(NULL, &a) == GS_ERR_NULL && kd_insert(t, NULL) == GS_ERR_NULL);
    CHECK(kd_insert(t, &a) == GS_OK && kd_insert(t, &b) == GS_OK);
    CHECK(kd_insert(t, &a) == GS_ERR_ARG);                         /* duplicate id */
    gs_point bad = { 3, {__builtin_nan(""), 0, 0} };
    CHECK(kd_insert(t, &bad) == GS_ERR_COORD);
    gs_point big = { 3, {1e200, 0, 0} }; CHECK(kd_insert(t, &big) == GS_ERR_COORD);
    gs_point rt = { 3, {0, 0, 0}, __builtin_nanf("") }; CHECK(kd_insert(t, &rt) == GS_ERR_ARG);
    gs_point res = { INT32_MIN, {0, 0, 0} }; CHECK(kd_insert(t, &res) == GS_ERR_ARG);
    CHECK(kd_delete(t, 99) == GS_ERR_NOTFOUND && kd_delete(NULL, 1) == GS_ERR_NULL);
    CHECK(kd_delete(t, 1) == GS_OK && kd_delete(t, 1) == GS_ERR_NOTFOUND);   /* double delete */
    CHECK(kd_live_count(t) == 1 && kd_validate(t, NULL) == GS_OK);
    double nx[3] = {9, 9, 0}, nan3[3] = {0, __builtin_nan(""), 0};
    CHECK(kd_update(t, 77, nx) == GS_ERR_NOTFOUND && kd_update(t, 2, nan3) == GS_ERR_COORD);
    CHECK(kd_live_count(t) == 1 && kd_find(t, 2, NULL) == GS_OK);           /* failed update changed nothing */
    CHECK(kd_update(t, 2, nx) == GS_OK && kd_find(t, 2, NULL) == GS_OK && kd_live_count(t) == 1);
    CHECK(kd_set_attrs(t, 2, 4.5f, 3, 1) == GS_OK && kd_set_attrs(t, 55, 1, 1, 1) == GS_ERR_NOTFOUND);
    int32_t slot; CHECK(kd_find(t, 2, &slot) == GS_OK && t->nodes[slot].p.rating == 4.5f && t->nodes[slot].p.x[0] == 9);
    CHECK(kd_find(t, 1, NULL) == GS_ERR_NOTFOUND);                          /* deleted id is gone */
    CHECK(kd_delete(t, 2) == GS_OK && kd_live_count(t) == 0 && kd_validate(t, NULL) == GS_OK);
    CHECK(kd_insert(t, &a) == GS_OK && kd_live_count(t) == 1 && kd_validate(t, NULL) == GS_OK);   /* reuse after empty */
    kd_free(t);

    gs_point dup[2] = { {5, {0, 0, 0}}, {5, {1, 1, 0}} };               /* duplicate ids rejected at build */
    CHECK(kd_build(&t, dup, 2, 2, NULL) == GS_ERR_ARG && t == NULL);
    gs_kd_config bc = { GS_SPLIT_ALTERNATE, 0.4, 0.5 };
    CHECK(kd_build(&t, NULL, 0, 2, &bc) == GS_ERR_ARG);
    bc.alpha = 0.7; bc.tomb_frac = 1.5; CHECK(kd_build(&t, NULL, 0, 2, &bc) == GS_ERR_ARG);
}

/* Sorted insertions would make a naive BST a linked list (height n). */
static void test_sorted_inserts(void)
{
    gs_rng r; gs_rng_seed(&r, 5);
    for (int dim = 1; dim <= 3; dim++) {
        gs_kdtree *t; CHECK(kd_build(&t, NULL, 0, dim, NULL) == GS_OK);
        int n = 20000; mirror m = {0};
        for (int i = 0; i < n; i++) {
            gs_point p = rnd_point(&r, i, dim, 2);
            CHECK(kd_insert(t, &p) == GS_OK); m_add(&m, &p);
        }
        gs_kd_info info; CHECK(kd_validate(t, &info) == GS_OK);
        double bound = 2.2 * floor_log2(n) + 4;       /* alpha=0.7: height <= log_{1/0.7}(n) ~ 1.94*log2(n) */
        CHECK(info.height <= bound);
        printf("  sorted inserts dim=%d n=%d: height=%d (limit %.0f, naive BST would be %d), rebuilds=%lld\n",
               dim, n, info.height, bound, n, (long long)t->rebuilds);
        for (int i = 0; i < 5; i++) compare(t, &m, dim, &r);
        free(m.p); kd_free(t);
    }
}

/* Long random mixes of insert/delete/update/root-deletion checked against brute force. */
static void test_random_mix(unsigned seed, int dim, int style, int ops, double alpha, double tomb)
{
    gs_rng r; gs_rng_seed(&r, seed);
    gs_kd_config cfg = { GS_SPLIT_ALTERNATE, alpha, tomb };
    int n0 = 300; gs_point *init = malloc((size_t)n0 * sizeof *init); mirror m = {0};
    int32_t next_id = 0;
    for (int i = 0; i < n0; i++) { init[i] = rnd_point(&r, next_id++, dim, style); m_add(&m, &init[i]); }
    gs_kdtree *t; CHECK(kd_build(&t, init, n0, dim, &cfg) == GS_OK);
    free(init);
    int validate_every = 250;
    for (int op = 0; op < ops; op++) {
        int k = (int)gs_rng_below(&r, 100);
        if (k < 40 || m.n == 0) {                                   /* insert */
            gs_point p = rnd_point(&r, next_id++, dim, style);
            CHECK(kd_insert(t, &p) == GS_OK); m_add(&m, &p);
        } else if (k < 70) {                                        /* delete random */
            int i = (int)gs_rng_below(&r, (uint32_t)m.n);
            CHECK(kd_delete(t, m.p[i].id) == GS_OK); m_del(&m, i);
        } else if (k < 75) {                                        /* delete the current ROOT point */
            if (t->root >= 0 && t->nodes[t->root].alive) {   /* root may already be a tombstone */
                int32_t rid = t->nodes[t->root].p.id;
                CHECK(kd_delete(t, rid) == GS_OK);
                int i = m_find(&m, rid); CHECK(i >= 0); if (i >= 0) m_del(&m, i);
            }
        } else if (k < 90) {                                        /* move a point */
            int i = (int)gs_rng_below(&r, (uint32_t)m.n);
            gs_point np = rnd_point(&r, m.p[i].id, dim, style);
            CHECK(kd_update(t, m.p[i].id, np.x) == GS_OK);
            for (int d = 0; d < dim; d++) m.p[i].x[d] = np.x[d];
        } else {                                                    /* delete a missing id */
            CHECK(kd_delete(t, next_id + 1000) == GS_ERR_NOTFOUND);
        }
        if (op % validate_every == 0) compare(t, &m, dim, &r);
    }
    compare(t, &m, dim, &r);
    /* id lookup agrees with the mirror for every live point */
    int ok = 1;
    for (int i = 0; i < m.n; i++) {
        int32_t s; if (kd_find(t, m.p[i].id, &s) != GS_OK || t->nodes[s].p.id != m.p[i].id) ok = 0;
    }
    CHECK(ok);
    free(m.p); kd_free(t);
}

/* Mass deletion must trigger compaction (tombstones dropped, slots recycled). */
static void test_compaction(void)
{
    gs_rng r; gs_rng_seed(&r, 77);
    int n = 4000; gs_point *p = malloc((size_t)n * sizeof *p); mirror m = {0};
    for (int i = 0; i < n; i++) { p[i] = rnd_point(&r, i, 2, 0); m_add(&m, &p[i]); }
    gs_kdtree *t; CHECK(kd_build(&t, p, n, 2, NULL) == GS_OK);
    int64_t rb0 = t->rebuilds;
    for (int i = 0; i < 3600; i++) { CHECK(kd_delete(t, i) == GS_OK); int j = m_find(&m, i); m_del(&m, j); }
    CHECK(kd_live_count(t) == 400 && t->rebuilds > rb0);
    int32_t used = t->n_nodes - t->n_free;
    CHECK(used < 2 * 400 + 40);                       /* tombstones were compacted away */
    printf("  after deleting 3600/4000: live=%d, nodes in tree=%d, free slots=%d, rebuilds=%lld\n",
           kd_live_count(t), used, t->n_free, (long long)t->rebuilds);
    compare(t, &m, 2, &r);
    for (int i = 0; i < 3000; i++) { gs_point q = rnd_point(&r, 100000 + i, 2, 0); CHECK(kd_insert(t, &q) == GS_OK); m_add(&m, &q); }
    CHECK(t->n_nodes <= n + 100);                     /* freed slots were reused, no unbounded growth */
    compare(t, &m, 2, &r);
    for (int i = 0; i < m.n; ) { CHECK(kd_delete(t, m.p[i].id) == GS_OK); m_del(&m, i); }   /* delete everything */
    CHECK(kd_live_count(t) == 0 && kd_validate(t, NULL) == GS_OK);
    double q[3] = {0, 0, 0}; gs_hit h;
    CHECK(kd_nn(t, q, &h, NULL) == GS_ERR_NOTFOUND);
    free(p); free(m.p); kd_free(t);
}

/* The validator must catch dynamic-structure corruption too. */
static void test_validator_dynamic(void)
{
    gs_rng r; gs_rng_seed(&r, 9);
    gs_kdtree *t; CHECK(kd_build(&t, NULL, 0, 2, NULL) == GS_OK);
    for (int i = 0; i < 500; i++) { gs_point p = rnd_point(&r, i, 2, 0); CHECK(kd_insert(t, &p) == GS_OK); }
    for (int i = 0; i < 50; i++) CHECK(kd_delete(t, i * 3) == GS_OK);
    CHECK(kd_validate(t, NULL) == GS_OK);
    int32_t L = t->nodes[t->root].left;
    int32_t save = t->nodes[L].parent; t->nodes[L].parent = L;
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT); t->nodes[L].parent = save;
    int32_t s; CHECK(kd_find(t, t->nodes[L].p.id, &s) == GS_OK || !t->nodes[L].alive);
    uint32_t c = t->ids.count; t->ids.count++; CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT); t->ids.count = c;
    int32_t id = 1; if (t->nodes[t->root].p.id == 1) id = 2;
    int32_t slot; CHECK(kd_find(t, id, &slot) == GS_OK);
    CHECK(ht_put(&t->ids, id, (slot + 1) % t->n_nodes) == GS_OK);            /* hash points to wrong node */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    CHECK(ht_put(&t->ids, id, slot) == GS_OK && kd_validate(t, NULL) == GS_OK);
    t->n_free++; CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT); t->n_free--;
    CHECK(kd_validate(t, NULL) == GS_OK);
    kd_free(t);
}

int main(void)
{
    test_args();
    test_sorted_inserts();
    test_compaction();
    test_validator_dynamic();
    for (int dim = 1; dim <= 3; dim++)
        for (int style = 0; style < 2; style++) {
            test_random_mix(100u + (unsigned)(dim * 10 + style), dim, style, 6000, 0.0, 0.0);
            test_random_mix(200u + (unsigned)(dim * 10 + style), dim, style, 6000, 0.55, 0.2);   /* aggressive rebuilding */
            test_random_mix(300u + (unsigned)(dim * 10 + style), dim, style, 6000, 0.95, 1.0);   /* lazy rebuilding */
        }
    TEST_REPORT("test_dynamic");
}
