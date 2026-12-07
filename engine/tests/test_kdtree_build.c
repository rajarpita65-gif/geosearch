#define _POSIX_C_SOURCE 199309L
#include "kdtree.h"
#include "gs_rng.h"
#include "test_util.h"
#include <math.h>
#include <string.h>
#include <time.h>

static double now_ms(void)
{
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}

static int floor_log2(int n) { int l = 0; while (n > 1) { n >>= 1; l++; } return l; }

/* Every node: |size(left)-size(right)| <= 1  (perfect median split). */
static int balanced(const gs_kdtree *t, int32_t id)
{
    if (id < 0) return 1;
    const gs_node *nd = &t->nodes[id];
    int ls = nd->left >= 0 ? t->nodes[nd->left].size : 0;
    int rs = nd->right >= 0 ? t->nodes[nd->right].size : 0;
    return abs(ls - rs) <= 1 && balanced(t, nd->left) && balanced(t, nd->right);
}

/* Tree holds each input point exactly once (ids are 0..n-1, coords match). */
static int same_points(const gs_kdtree *t, const gs_point *in, int n, int dim)
{
    char *seen = calloc((size_t)n + 1, 1);
    int ok = t->n_nodes == n;
    for (int i = 0; i < t->n_nodes && ok; i++) {
        const gs_point *p = &t->nodes[i].p;
        if (p->id < 0 || p->id >= n || seen[p->id]) { ok = 0; break; }
        seen[p->id] = 1;
        for (int d = 0; d < dim; d++) if (p->x[d] != in[p->id].x[d]) ok = 0;
    }
    free(seen);
    return ok;
}

typedef enum { U_RANDOM, U_SORTED, U_GRID, U_ALL_SAME, U_ONE_AXIS_CONST } dist_t;

static gs_point *gen(int n, int dim, dist_t kind, unsigned seed)
{
    gs_rng r; gs_rng_seed(&r, seed);
    gs_point *p = calloc((size_t)(n ? n : 1), sizeof *p);
    int side = (int)ceil(pow(n, 1.0 / dim)) + 1;
    for (int i = 0; i < n; i++) {
        p[i].id = i;
        for (int d = 0; d < dim; d++) {
            double v;
            switch (kind) {
            case U_SORTED:  v = i + d; break;
            case U_GRID:    v = (double)((i / (d == 0 ? 1 : d == 1 ? side : side * side)) % side); break;
            case U_ALL_SAME:v = -3.25; break;
            case U_ONE_AXIS_CONST: v = d == 0 ? 42.0 : gs_rng_range(&r, -500, 500); break;
            default:        v = gs_rng_range(&r, -180, 180);   /* negatives included */
            }
            p[i].x[d] = v;
        }
    }
    return p;
}

static void build_and_audit(int n, int dim, dist_t kind, gs_split_policy pol, unsigned seed)
{
    gs_point *in = gen(n, dim, kind, seed);
    gs_point *copy = malloc((size_t)(n ? n : 1) * sizeof *in);
    memcpy(copy, in, (size_t)n * sizeof *in);
    gs_kd_config cfg = { pol };
    gs_kdtree *t = NULL;
    CHECK(kd_build(&t, in, n, dim, &cfg) == GS_OK && t != NULL);
    CHECK(memcmp(copy, in, (size_t)n * sizeof *in) == 0);       /* input untouched */
    gs_kd_info info;
    CHECK(kd_validate(t, &info) == GS_OK);
    CHECK(info.n_nodes == n && info.live == n && kd_live_count(t) == n);
    CHECK(balanced(t, t->root));
    if (n > 0) CHECK(info.height == floor_log2(n) + 1);         /* optimal height */
    CHECK(same_points(t, in, n, dim));
    if (pol == GS_SPLIT_ALTERNATE && n > 0) CHECK(t->nodes[t->root].axis == 0);
    kd_free(t); free(in); free(copy);
}

static void test_edge_cases(void)
{
    gs_kdtree *t = (gs_kdtree *)1;
    gs_point p[2] = { {0, {1, 2, 3}}, {1, {-1, -2, -3}} };
    gs_kd_info info;

    /* empty tree */
    CHECK(kd_build(&t, NULL, 0, 2, NULL) == GS_OK && t && t->root == -1);
    CHECK(kd_validate(t, &info) == GS_OK && info.n_nodes == 0 && info.height == 0);
    CHECK(kd_live_count(t) == 0);
    kd_free(t);

    /* single node */
    CHECK(kd_build(&t, p, 1, 3, NULL) == GS_OK);
    CHECK(kd_validate(t, &info) == GS_OK && info.height == 1 && info.n_nodes == 1);
    kd_free(t);

    /* invalid arguments: *out must end up NULL */
    t = (gs_kdtree *)1;
    CHECK(kd_build(NULL, p, 2, 2, NULL) == GS_ERR_NULL);
    CHECK(kd_build(&t, NULL, 2, 2, NULL) == GS_ERR_NULL && t == NULL);
    CHECK(kd_build(&t, p, 2, 0, NULL) == GS_ERR_ARG && t == NULL);
    CHECK(kd_build(&t, p, 2, GS_MAXDIM + 1, NULL) == GS_ERR_ARG && t == NULL);
    CHECK(kd_build(&t, p, -1, 2, NULL) == GS_ERR_ARG && t == NULL);
    gs_kd_config bad = { (gs_split_policy)9 };
    CHECK(kd_build(&t, p, 2, 2, &bad) == GS_ERR_ARG && t == NULL);

    gs_point q[2] = { {0, {1, 2, 3}}, {1, {0, 0, 0}} };
    q[1].x[1] = __builtin_nan("");
    CHECK(kd_build(&t, q, 2, 2, NULL) == GS_ERR_COORD && t == NULL);
    q[1].x[1] = INFINITY;
    CHECK(kd_build(&t, q, 2, 2, NULL) == GS_ERR_COORD && t == NULL);
    q[1].x[1] = -INFINITY;
    CHECK(kd_build(&t, q, 2, 2, NULL) == GS_ERR_COORD && t == NULL);
    q[1].x[1] = 1e200;                                   /* finite but beyond limit */
    CHECK(kd_build(&t, q, 2, 2, NULL) == GS_ERR_COORD && t == NULL);
    q[1].x[1] = 0; q[1].x[2] = __builtin_nan("");       /* NaN in an IGNORED dim */
    CHECK(kd_build(&t, q, 2, 2, NULL) == GS_OK && t);
    CHECK(t->nodes[0].p.x[2] == 0 && t->nodes[1].p.x[2] == 0);   /* normalised to 0 */
    kd_free(t);
    kd_free(NULL);

    CHECK(kd_validate(NULL, NULL) == GS_ERR_NULL);
    CHECK(strcmp(gs_strerror(GS_ERR_COORD), "invalid coordinate (NaN/inf)") == 0);
}

static void test_widest_axis(void)
{
    gs_rng r; gs_rng_seed(&r, 5);
    gs_point p[200]; memset(p, 0, sizeof p);
    for (int axis = 0; axis < 3; axis++) {
        for (int i = 0; i < 200; i++) {
            p[i].id = i;
            for (int d = 0; d < 3; d++)
                p[i].x[d] = gs_rng_range(&r, 0, d == axis ? 1000 : 1);
        }
        gs_kd_config c = { GS_SPLIT_WIDEST };
        gs_kdtree *t;
        CHECK(kd_build(&t, p, 200, 3, &c) == GS_OK);
        CHECK(t->nodes[t->root].axis == axis);
        CHECK(kd_validate(t, NULL) == GS_OK);
        kd_free(t);
    }
}

/* The validator must reject every kind of corruption (guards against a
 * vacuous validator that would make all other tests meaningless). */
static void test_validator_detects_corruption(void)
{
    gs_point *in = gen(1000, 2, U_RANDOM, 77);
    gs_kdtree *t; CHECK(kd_build(&t, in, 1000, 2, NULL) == GS_OK);
    CHECK(kd_validate(t, NULL) == GS_OK);
    gs_node *root = &t->nodes[t->root];
    int32_t L = root->left;
    gs_node save;

    save = t->nodes[L];                           /* ordering violated */
    t->nodes[L].p.x[root->axis] = root->p.x[root->axis] + 1.0;
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    t->nodes[L] = save; CHECK(kd_validate(t, NULL) == GS_OK);

    save = *root; root->size += 1;                /* wrong size */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    *root = save; CHECK(kd_validate(t, NULL) == GS_OK);

    save = *root; root->live -= 1;                /* wrong live count */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    *root = save;

    save = t->nodes[L]; t->nodes[L].alive = 0;    /* tombstone w/o counter update */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    t->nodes[L] = save;

    save = t->nodes[L]; t->nodes[L].left = t->root;   /* cycle */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    t->nodes[L] = save;

    save = t->nodes[L]; t->nodes[L].right = 5000;     /* dangling index */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    t->nodes[L] = save;

    save = *root; root->right = -1;                   /* orphaned subtree */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    *root = save;

    save = *root; root->axis = 5;                     /* axis out of range */
    CHECK(kd_validate(t, NULL) == GS_ERR_CORRUPT);
    *root = save;

    CHECK(kd_validate(t, NULL) == GS_OK);             /* fully restored */
    kd_free(t); free(in);
}

int main(void)
{
    test_edge_cases();
    test_widest_axis();
    test_validator_detects_corruption();

    int sizes[] = { 1, 2, 3, 4, 7, 8, 15, 16, 17, 100, 1000, 12345 };
    for (unsigned s = 0; s < sizeof sizes / sizeof *sizes; s++)
        for (int dim = 1; dim <= 3; dim++)
            for (int k = 0; k < 5; k++)
                for (int pol = 0; pol < 2; pol++)
                    build_and_audit(sizes[s], dim, (dist_t)k, (gs_split_policy)pol, 100 + s);

    /* large builds: correctness asserted, time printed (informational only) */
    int big[] = { 100000, 500000 };
    for (int i = 0; i < 2; i++) {
        gs_point *in = gen(big[i], 3, U_RANDOM, 2024);
        gs_kdtree *t; double t0 = now_ms();
        CHECK(kd_build(&t, in, big[i], 3, NULL) == GS_OK);
        double ms = now_ms() - t0;
        gs_kd_info info;
        CHECK(kd_validate(t, &info) == GS_OK && info.height == floor_log2(big[i]) + 1);
        CHECK(balanced(t, t->root));
        printf("  build n=%d dim=3: %.1f ms, height=%d, tree memory=%zu KiB\n",
               big[i], ms, info.height, kd_memory_bytes(t) / 1024);
        kd_free(t); free(in);
    }
    TEST_REPORT("test_kdtree_build");
}
