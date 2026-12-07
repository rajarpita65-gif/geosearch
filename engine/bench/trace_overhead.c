/* trace_overhead.c - does optional tracing/stat-counting slow normal queries?
 * Measures kNN(k=10) latency over fixed queries in 4 configurations:
 *   plain (opts=NULL) | stats only | trace cap=256 | trace cap=100000
 * Build once normally and once with -DGS_NO_TRACE (tracing compiled out) to
 * compare "plain" against a binary that has no trace code at all.
 * Reproducibility: seed, n, dim, k, queries, repetitions are printed. */
#define _POSIX_C_SOURCE 199309L
#include "kdsearch.h"
#include "gs_rng.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define N 100000
#define DIM 3
#define NQ 20000
#define K 10
#define REPS 9
#define SEED 12345ULL

static double now_ms(void)
{
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}
static int cmpd(const void *a, const void *b)
{ double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

int main(void)
{
    gs_rng r; gs_rng_seed(&r, SEED);
    gs_point *pts = malloc(N * sizeof *pts);
    for (int i = 0; i < N; i++) { pts[i].id = i; for (int d = 0; d < DIM; d++) pts[i].x[d] = gs_rng_range(&r, 0, 1000); }
    static double qs[NQ][3];
    for (int i = 0; i < NQ; i++) for (int d = 0; d < DIM; d++) qs[i][d] = gs_rng_range(&r, 0, 1000);
    gs_kdtree *t; if (kd_build(&t, pts, N, DIM, NULL) != GS_OK) return 1;

    gs_trace small, big; gs_trace_init(&small, 256); gs_trace_init(&big, 100000);
    gs_stats st;
    gs_query_opts cfgs[4] = {
        { GS_PRUNE_BOX, NULL, NULL }, { GS_PRUNE_BOX, &st, NULL },
        { GS_PRUNE_BOX, NULL, &small }, { GS_PRUNE_BOX, NULL, &big } };
    const char *names[4] = { "plain (opts: no stats, no trace)", "stats counters on", "trace cap=256", "trace cap=100000" };
    printf("seed=%llu n=%d dim=%d k=%d queries=%d repetitions=%d (median reported)\n"
#ifdef GS_NO_TRACE
           "build: -DGS_NO_TRACE (trace code compiled out)\n",
#else
           "build: tracing compiled in\n",
#endif
           (unsigned long long)SEED, N, DIM, K, NQ, REPS);
    double sink = 0;
    for (int c = 0; c < 4; c++) {
#ifdef GS_NO_TRACE
        if (c >= 2) break;
#endif
        double ms[REPS];
        for (int rep = 0; rep < REPS; rep++) {
            gs_hit out[K]; int m;
            double t0 = now_ms();
            for (int i = 0; i < NQ; i++) { kd_knn(t, qs[i], K, out, &m, &cfgs[c]); sink += out[0].dist2; }
            ms[rep] = now_ms() - t0;
        }
        qsort(ms, REPS, sizeof *ms, cmpd);
        printf("  %-34s median %.1f ms  (%.2f us/query)\n", names[c], ms[REPS / 2], ms[REPS / 2] * 1e3 / NQ);
    }
    if (sink < 0) printf("%f\n", sink);
    gs_trace_free(&small); gs_trace_free(&big); kd_free(t); free(pts);
    return 0;
}
