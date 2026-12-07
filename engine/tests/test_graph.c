#include "graph.h"
#include "gs_rng.h"
#include "test_util.h"
#include <math.h>
#include <string.h>

typedef struct { const double *x, *y; int dst; } hctx;
static double euclid_h(const void *c, int v)
{ const hctx *h = c; return hypot(h->x[v] - h->x[h->dst], h->y[v] - h->y[h->dst]); }

static void test_random_vs_floyd(unsigned seed, int n, int m, int directed, int zero_w)
{
    gs_rng r; gs_rng_seed(&r, seed);
    gs_graph g; CHECK(graph_init(&g, n) == GS_OK);
    double *fw = malloc((size_t)n * n * sizeof *fw);
    for (int i = 0; i < n * n; i++) fw[i] = INFINITY;
    for (int i = 0; i < n; i++) fw[i * n + i] = 0;
    for (int e = 0; e < m; e++) {
        int u = (int)gs_rng_below(&r, (uint32_t)n), v = (int)gs_rng_below(&r, (uint32_t)n);
        double w = zero_w && gs_rng_below(&r, 4) == 0 ? 0.0 : gs_rng_range(&r, 0.1, 10);
        CHECK(graph_add_edge(&g, u, v, w, !directed) == GS_OK);
        if (w < fw[u * n + v]) fw[u * n + v] = w;
        if (!directed && w < fw[v * n + u]) fw[v * n + u] = w;
    }
    for (int k = 0; k < n; k++) for (int i = 0; i < n; i++) for (int j = 0; j < n; j++)
        if (fw[i * n + k] + fw[k * n + j] < fw[i * n + j]) fw[i * n + j] = fw[i * n + k] + fw[k * n + j];
    double *d = malloc((size_t)n * sizeof *d); int32_t *prev = malloc((size_t)n * sizeof *prev), *path = malloc((size_t)n * sizeof *path);
    for (int src = 0; src < n; src += (n > 40 ? 7 : 1)) {
        CHECK(graph_dijkstra(&g, src, d, prev) == GS_OK);
        int ok = 1;
        for (int v = 0; v < n; v++) {
            double a = d[v], b = fw[src * n + v];
            if (!(a == b || fabs(a - b) < 1e-9)) ok = 0;
            if (isfinite(a) && v != src) {                     /* predecessor tree consistent */
                int p = prev[v]; if (p < 0 || fabs(d[p] - a) > 10.0 + 1e-9) ok = 0;
            }
        }
        CHECK(ok);
        for (int dst = 0; dst < n; dst += (n > 40 ? 11 : 3)) {
            double dd; int len; int64_t vis;
            CHECK(graph_shortest_path(&g, src, dst, &dd, path, &len, &vis) == GS_OK);
            double ref = fw[src * n + dst];
            CHECK(dd == ref || fabs(dd - ref) < 1e-9);
            if (isfinite(ref)) { CHECK(len >= 1 && path[0] == src && path[len - 1] == dst); }
            else CHECK(len == 0 && isinf(dd));
        }
    }
    free(fw); free(d); free(prev); free(path); graph_free(&g); graph_free(&g);
}

static void test_astar_grid(void)
{
    int W = 60, H = 60, n = W * H;
    gs_rng r; gs_rng_seed(&r, 5);
    gs_graph g; graph_init(&g, n);
    double *x = malloc((size_t)n * sizeof *x), *y = malloc((size_t)n * sizeof *y);
    for (int i = 0; i < n; i++) { x[i] = i % W; y[i] = i / W; }
    for (int i = 0; i < n; i++) {
        if (i % W + 1 < W && gs_rng_below(&r, 10) > 0) graph_add_edge(&g, i, i + 1, gs_rng_range(&r, 1.0, 3.0), 1);   /* weight >= Euclid length => admissible */
        if (i / W + 1 < H && gs_rng_below(&r, 10) > 0) graph_add_edge(&g, i, i + W, gs_rng_range(&r, 1.0, 3.0), 1);
    }
    int32_t *path = malloc((size_t)n * sizeof *path); long long vd = 0, va = 0;
    for (int rep = 0; rep < 40; rep++) {
        int s = (int)gs_rng_below(&r, (uint32_t)n), t = (int)gs_rng_below(&r, (uint32_t)n);
        double d1, d2; int l1, l2; int64_t v1, v2; hctx hc = { x, y, t };
        CHECK(graph_shortest_path(&g, s, t, &d1, path, &l1, &v1) == GS_OK);
        CHECK(graph_astar(&g, s, t, euclid_h, &hc, &d2, path, &l2, &v2) == GS_OK);
        CHECK(d1 == d2 || fabs(d1 - d2) < 1e-9);                    /* same optimal cost */
        vd += v1; va += v2;
    }
    printf("  grid 60x60, 40 random routes: avg vertices expanded Dijkstra=%.0f  A*=%.0f\n", (double)vd / 40, (double)va / 40);
    CHECK(va < vd);
    free(x); free(y); free(path); graph_free(&g);
}

int main(void)
{
    gs_graph g;
    CHECK(graph_init(NULL, 3) == GS_ERR_NULL && graph_init(&g, -1) == GS_ERR_ARG);
    CHECK(graph_init(&g, 3) == GS_OK);
    CHECK(graph_add_edge(&g, 0, 3, 1, 0) == GS_ERR_ARG && graph_add_edge(&g, -1, 1, 1, 0) == GS_ERR_ARG);
    CHECK(graph_add_edge(&g, 0, 1, -1, 0) == GS_ERR_ARG && graph_add_edge(&g, 0, 1, __builtin_nan(""), 0) == GS_ERR_ARG);
    CHECK(graph_add_edge(&g, 0, 1, __builtin_inf(), 0) == GS_ERR_ARG);
    double d[3], dd; int32_t path[3]; int len;
    CHECK(graph_dijkstra(&g, 3, d, NULL) == GS_ERR_ARG && graph_dijkstra(NULL, 0, d, NULL) == GS_ERR_NULL);
    CHECK(graph_add_edge(&g, 0, 1, 2.5, 0) == GS_OK);
    CHECK(graph_shortest_path(&g, 0, 0, &dd, path, &len, NULL) == GS_OK && dd == 0 && len == 1 && path[0] == 0);   /* src == dst */
    CHECK(graph_shortest_path(&g, 1, 0, &dd, path, &len, NULL) == GS_OK && isinf(dd) && len == 0);              /* directed: unreachable */
    CHECK(graph_shortest_path(&g, 0, 2, &dd, path, &len, NULL) == GS_OK && isinf(dd) && len == 0);
    CHECK(graph_shortest_path(&g, 0, 5, &dd, path, &len, NULL) == GS_ERR_ARG);
    graph_free(&g);
    CHECK(graph_init(&g, 0) == GS_OK); graph_free(&g);

    test_random_vs_floyd(1, 8, 20, 0, 0);
    test_random_vs_floyd(2, 30, 80, 1, 0);        /* directed */
    test_random_vs_floyd(3, 120, 300, 0, 1);      /* zero-weight edges */
    test_random_vs_floyd(4, 200, 250, 1, 1);      /* sparse: many unreachable pairs */
    test_random_vs_floyd(5, 150, 2000, 0, 0);     /* dense with parallel edges / self loops */
    test_astar_grid();
    TEST_REPORT("test_graph");
}
