/* bench.c - reproducible benchmark suite for the GeoSearch engine.
 *
 *   ./bench <output_dir> [quick]
 *
 * Writes <output_dir>/bench_results.csv and <output_dir>/bench_meta.json.
 * Every number comes from executing the C engine here; nothing is estimated.
 * Reproducibility: all randomness derives from the seeds recorded in the
 * metadata; hardware/compiler/flags/repetitions/query counts are recorded.
 *
 * Experiments
 *   scaling   : brute force vs KD-tree (plane / box pruning), NN, kNN(10), radius,
 *               range; 2D and 3D; uniform and clustered data; n = 1k..500k
 *   approx    : exact vs approximate kNN (eps sweep) - speed, recall, max distance ratio
 *   dynamic   : static balanced build vs incremental inserts (random / sorted order)
 *               vs after heavy churn (insert+delete): height, build time, query cost
 *   geo       : 3-D unit-sphere chord index vs brute-force haversine
 */
#define _POSIX_C_SOURCE 200809L
#include "kdsearch.h"
#include "bruteforce.h"
#include "geo.h"
#include "heap.h"
#include "gs_rng.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/utsname.h>

#ifndef GS_BUILD_FLAGS
#define GS_BUILD_FLAGS "unknown"
#endif

#define DOMAIN 1000.0
#define SEED_DATA  20261122ULL
#define SEED_QUERY 424242ULL
#define NQ 1000          /* queries per measurement */
#define KNN_K 10
#define TARGET_HITS 20   /* radius/range chosen to return ~20 points on average */

static FILE *csv;
static int quick;

static double now_ns(void)
{
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}
static int cmpd(const void *a, const void *b)
{ double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

typedef struct { double mean, median, p95; } lat_stats;
static lat_stats summarise(double *v, int n)       /* sorts v */
{
    qsort(v, (size_t)n, sizeof *v, cmpd);
    double s = 0; for (int i = 0; i < n; i++) s += v[i];
    lat_stats r = { s / n, (n % 2) ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]), v[(int)(0.95 * (n - 1))] };
    return r;
}

/* ---------------------------------------------------------------- data */
static gs_point *gen_points(int n, int dim, int clustered, uint64_t seed)
{
    gs_rng r; gs_rng_seed(&r, seed);
    gs_point *p = calloc((size_t)n, sizeof *p);
    double cx[20][3];
    for (int c = 0; c < 20; c++) for (int d = 0; d < 3; d++) cx[c][d] = gs_rng_range(&r, 100, DOMAIN - 100);
    for (int i = 0; i < n; i++) {
        p[i].id = i; p[i].rating = (float)gs_rng_range(&r, 0, 5); p[i].cat = (uint8_t)gs_rng_below(&r, 8); p[i].flags = 1;
        int c = (int)gs_rng_below(&r, 20);
        for (int d = 0; d < dim; d++) {
            double v;
            if (!clustered) v = gs_rng_range(&r, 0, DOMAIN);
            else {                                   /* Gaussian cluster via Box-Muller, clamped to the domain */
                double u1 = gs_rng_double(&r) + 1e-12, u2 = gs_rng_double(&r);
                v = cx[c][d] + 30.0 * sqrt(-2.0 * log(u1)) * cos(2.0 * 3.14159265358979323846 * u2);
                v = v < 0 ? 0 : (v > DOMAIN ? DOMAIN : v);
            }
            p[i].x[d] = v;
        }
    }
    return p;
}

static double unit_ball(int dim) { return dim == 2 ? 3.14159265358979323846 : 4.0 / 3.0 * 3.14159265358979323846; }

/* ---------------------------------------------------- one query kind */
enum { M_BF = 0, M_PLANE = 1, M_BOX = 2 };
enum { Q_NN = 0, Q_KNN = 1, Q_RADIUS = 2, Q_RANGE = 3 };
static const char *MN[] = { "bruteforce", "kd_plane", "kd_box" };
static const char *QN[] = { "nn", "knn10", "radius", "range" };

typedef struct {
    const gs_kdtree *t; const gs_point *pts; int n, dim;
    double radius, half;                /* radius search radius; range half-side */
} ctxb;

static gs_hit g_hits[8192];

/* Returns a signature of the answer (distance / sum of distances / count). */
static double run_query(const ctxb *c, int method, int qt, const double *q, gs_stats *st)
{
    gs_query_opts o = { method == M_BOX ? GS_PRUNE_BOX : GS_PRUNE_PLANE, st, NULL, NULL, 0.0 };
    gs_hit h; int m = 0;
    gs_result_buf b = { g_hits, 8192, 0, 0, 0 };
    double lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
    switch (qt) {
    case Q_NN:
        if (method == M_BF) bf_nn(c->pts, c->n, c->dim, q, &h, st); else kd_nn(c->t, q, &h, &o);
        return h.dist2;
    case Q_KNN: {
        gs_hit hh[KNN_K];
        if (method == M_BF) bf_knn(c->pts, c->n, c->dim, q, KNN_K, hh, &m, st); else kd_knn(c->t, q, KNN_K, hh, &m, &o);
        double s = 0; for (int i = 0; i < m; i++) s += hh[i].dist2; return s;
    }
    case Q_RADIUS:
        if (method == M_BF) bf_radius(c->pts, c->n, c->dim, q, c->radius, &b, st); else kd_radius(c->t, q, c->radius, &b, &o);
        return b.total;
    default:
        for (int d = 0; d < c->dim; d++) { lo[d] = q[d] - c->half; hi[d] = q[d] + c->half; }
        if (method == M_BF) bf_range(c->pts, c->n, c->dim, lo, hi, &b, st); else kd_range(c->t, lo, hi, &b, &o);
        return b.total;
    }
}

static void csv_row(const char *exp, const char *dist, int dim, int n, const char *method, const char *qt,
                    const char *param, int reps, int nq, double build_ms, lat_stats l, double nodes,
                    double dcalcs, double pruned, size_t mem, double acc, const char *extra)
{
    fprintf(csv, "%s,%s,%d,%d,%s,%s,%s,%d,%d,%.4f,%.4f,%.4f,%.4f,%.2f,%.2f,%.2f,%zu,%.3f,%s\n",
            exp, dist, dim, n, method, qt, param, reps, nq, build_ms, l.mean / 1e3, l.median / 1e3, l.p95 / 1e3,
            nodes, dcalcs, pruned, mem, acc, extra);
    fflush(csv);
}

static double build_median_ms(const gs_point *p, int n, int dim, int reps, gs_kdtree **keep)
{
    double v[9]; if (reps > 9) reps = 9;
    for (int i = 0; i < reps; i++) {
        gs_kdtree *t; double t0 = now_ns();
        if (kd_build(&t, p, n, dim, NULL) != GS_OK) { fprintf(stderr, "build failed\n"); exit(1); }
        v[i] = (now_ns() - t0) / 1e6;
        if (i == reps - 1 && keep) *keep = t; else kd_free(t);
    }
    qsort(v, (size_t)reps, sizeof *v, cmpd);
    return v[reps / 2];
}

static double *make_queries(int dim, uint64_t seed)
{
    gs_rng r; gs_rng_seed(&r, seed);
    double *q = calloc((size_t)NQ * 3, sizeof *q);
    for (int i = 0; i < NQ; i++) for (int d = 0; d < dim; d++) q[i * 3 + d] = gs_rng_range(&r, 0, DOMAIN);
    return q;
}

/* ------------------------------------------------------------ scaling */
static void exp_scaling(int n, int dim, int clustered, int reps)
{
    const char *dname = clustered ? "clustered" : "uniform";
    printf("scaling: n=%d dim=%d %s\n", n, dim, dname);
    gs_point *p = gen_points(n, dim, clustered, SEED_DATA + (uint64_t)(n + dim));
    gs_kdtree *t; int build_reps = n >= 100000 ? 3 : 5;
    double build_ms = build_median_ms(p, n, dim, build_reps, &t);
    double *q = make_queries(dim, SEED_QUERY + (uint64_t)dim);
    ctxb c = { t, p, n, dim, 0, 0 };
    c.radius = DOMAIN * pow((double)TARGET_HITS / ((double)n * unit_ball(dim)), 1.0 / dim);
    c.half   = 0.5 * DOMAIN * pow((double)TARGET_HITS / (double)n, 1.0 / dim);
    double *samples = malloc((size_t)NQ * (size_t)reps * sizeof *samples);
    double *bf_sig = malloc(NQ * sizeof *bf_sig), *sig = malloc(NQ * sizeof *sig);
    char param[64];
    csv_row("scaling", dname, dim, n, "kd_build", "build", "-", build_reps, 0, build_ms, (lat_stats){0, 0, 0}, 0, 0, 0,
            kd_memory_bytes(t), 100.0, "build_ms_is_median");
    for (int qt = 0; qt < 4; qt++) {
        for (int m = 0; m < 3; m++) {
            for (int rep = 0; rep < reps; rep++)
                for (int i = 0; i < NQ; i++) {
                    double t0 = now_ns();
                    double s = run_query(&c, m, qt, &q[i * 3], NULL);
                    samples[rep * NQ + i] = now_ns() - t0;
                    if (rep == 0) sig[i] = s;
                }
            lat_stats ls = summarise(samples, NQ * reps);
            gs_stats st, tot = {0, 0, 0};                    /* separate, untimed counting pass */
            for (int i = 0; i < NQ; i++) { run_query(&c, m, qt, &q[i * 3], &st); tot.nodes_visited += st.nodes_visited; tot.dist_calcs += st.dist_calcs; tot.pruned_subtrees += st.pruned_subtrees; }
            if (m == M_BF) memcpy(bf_sig, sig, NQ * sizeof *sig);
            int bad = 0; for (int i = 0; i < NQ; i++) if (sig[i] != bf_sig[i]) bad++;
            snprintf(param, sizeof param, "%s", qt == Q_RADIUS ? "r~20hits" : qt == Q_RANGE ? "box~20hits" : qt == Q_KNN ? "k=10" : "-");
            csv_row("scaling", dname, dim, n, MN[m], QN[qt], param, reps, NQ, 0, ls, (double)tot.nodes_visited / NQ,
                    (double)tot.dist_calcs / NQ, (double)tot.pruned_subtrees / NQ,
                    m == M_BF ? (size_t)n * sizeof(gs_point) : kd_memory_bytes(t), 100.0 * (NQ - bad) / NQ, "-");
        }
    }
    free(samples); free(bf_sig); free(sig); free(q); kd_free(t); free(p);
}

/* ------------------------------------------------------------- approx */
static void exp_approx(int n)
{
    int dim = 3, reps = 3;
    printf("approx: n=%d\n", n);
    gs_point *p = gen_points(n, dim, 0, SEED_DATA + 7);
    gs_kdtree *t; double bms = build_median_ms(p, n, dim, 3, &t);
    double *q = make_queries(dim, SEED_QUERY + 77);
    gs_hit (*exact)[KNN_K] = malloc((size_t)NQ * sizeof *exact);
    for (int i = 0; i < NQ; i++) { int m; bf_knn(p, n, dim, &q[i * 3], KNN_K, exact[i], &m, NULL); }
    double epss[] = { 0.0, 0.1, 0.25, 0.5, 1.0, 2.0 };
    double *samples = malloc((size_t)NQ * (size_t)reps * sizeof *samples);
    for (unsigned e = 0; e < 6; e++) {
        gs_query_opts o = { GS_PRUNE_BOX, NULL, NULL, NULL, epss[e] };
        for (int rep = 0; rep < reps; rep++)
            for (int i = 0; i < NQ; i++) {
                gs_hit h[KNN_K]; int m; double t0 = now_ns();
                kd_knn(t, &q[i * 3], KNN_K, h, &m, &o);
                samples[rep * NQ + i] = now_ns() - t0;
            }
        lat_stats ls = summarise(samples, NQ * reps);
        long long vis = 0, dc = 0, pr = 0; int found = 0; double worst = 1.0;
        for (int i = 0; i < NQ; i++) {
            gs_stats st; gs_query_opts os = o; os.stats = &st;
            gs_hit h[KNN_K]; int m;
            kd_knn(t, &q[i * 3], KNN_K, h, &m, &os);
            vis += st.nodes_visited; dc += st.dist_calcs; pr += st.pruned_subtrees;
            for (int a = 0; a < KNN_K; a++) {
                for (int b = 0; b < KNN_K; b++) if (h[a].id == exact[i][b].id) { found++; break; }
                double ratio = exact[i][a].dist2 > 0 ? sqrt(h[a].dist2 / exact[i][a].dist2) : 1.0;
                if (ratio > worst) worst = ratio;
            }
        }
        char param[32], extra[64]; snprintf(param, sizeof param, "eps=%.2f", epss[e]);
        snprintf(extra, sizeof extra, "max_dist_ratio=%.4f", worst);
        csv_row("approx", "uniform", dim, n, "kd_box", "knn10", param, reps, NQ, bms, ls, (double)vis / NQ, (double)dc / NQ,
                (double)pr / NQ, kd_memory_bytes(t), 100.0 * found / (NQ * KNN_K), extra);
    }
    free(samples); free(exact); free(q); kd_free(t); free(p);
}

/* ------------------------------------------------------------ dynamic */
static void dyn_query_row(const char *label, const gs_kdtree *t, double build_ms, const gs_point *live, int nlive,
                          const double *q, const char *extra)
{
    int reps = 3; double *samples = malloc((size_t)NQ * reps * sizeof *samples);
    for (int rep = 0; rep < reps; rep++)
        for (int i = 0; i < NQ; i++) {
            gs_hit h[KNN_K]; int m; gs_query_opts o = { GS_PRUNE_BOX, NULL, NULL, NULL, 0.0 };
            double t0 = now_ns(); kd_knn(t, &q[i * 2], KNN_K, h, &m, &o); samples[rep * NQ + i] = now_ns() - t0;
        }
    lat_stats ls = summarise(samples, NQ * reps);
    long long vis = 0, dc = 0, pr = 0; int bad = 0;
    for (int i = 0; i < NQ; i++) {
        gs_stats st; gs_query_opts o = { GS_PRUNE_BOX, &st, NULL, NULL, 0.0 };
        gs_hit h[KNN_K], r[KNN_K]; int m, m2;
        kd_knn(t, &q[i * 2], KNN_K, h, &m, &o);
        vis += st.nodes_visited; dc += st.dist_calcs; pr += st.pruned_subtrees;
        bf_knn(live, nlive, 2, &q[i * 2], KNN_K, r, &m2, NULL);
        if (m != m2) bad++; else for (int a = 0; a < m; a++) if (h[a].dist2 != r[a].dist2) { bad++; break; }
    }
    gs_kd_info info; kd_validate(t, &info);
    char ex[160]; snprintf(ex, sizeof ex, "height=%d;rebuilds=%lld;%s", info.height, (long long)t->rebuilds, extra);
    csv_row("dynamic", "uniform", 2, nlive, label, "knn10", "k=10", reps, NQ, build_ms, ls, (double)vis / NQ, (double)dc / NQ,
            (double)pr / NQ, kd_memory_bytes(t), 100.0 * (NQ - bad) / NQ, ex);
    free(samples);
}

static void exp_dynamic(int n)
{
    printf("dynamic: n=%d\n", n);
    gs_point *p = gen_points(n, 2, 0, SEED_DATA + 99);
    double *q = make_queries(2, SEED_QUERY + 99);
    gs_kdtree *t; double ms = build_median_ms(p, n, 2, 3, &t);
    dyn_query_row("static_balanced", t, ms, p, n, q, "built_by=median_bulk");
    kd_free(t);

    /* incremental, random order */
    gs_kdtree *d; kd_build(&d, NULL, 0, 2, NULL);
    double t0 = now_ns();
    for (int i = 0; i < n; i++) kd_insert(d, &p[i]);
    ms = (now_ns() - t0) / 1e6;
    char ex[96]; snprintf(ex, sizeof ex, "insert_throughput_per_s=%.0f", n / (ms / 1e3));
    dyn_query_row("dynamic_inserts_random_order", d, ms, p, n, q, ex);
    kd_free(d);

    /* incremental, sorted order (worst case for an unbalanced BST) */
    gs_point *srt = malloc((size_t)n * sizeof *srt); memcpy(srt, p, (size_t)n * sizeof *srt);
    for (int i = 0; i < n; i++) { srt[i].x[0] = (double)i * (DOMAIN / n); }
    kd_build(&d, NULL, 0, 2, NULL);
    t0 = now_ns();
    for (int i = 0; i < n; i++) kd_insert(d, &srt[i]);
    ms = (now_ns() - t0) / 1e6;
    snprintf(ex, sizeof ex, "insert_throughput_per_s=%.0f;naive_bst_height=%d", n / (ms / 1e3), n);
    dyn_query_row("dynamic_inserts_sorted_order", d, ms, srt, n, q, ex);
    kd_free(d); free(srt);

    /* churn: start from the static tree, then delete 50% and insert as many new points, 3 rounds */
    kd_build(&d, p, n, 2, NULL);
    gs_point *live = malloc((size_t)n * 2 * sizeof *live); memcpy(live, p, (size_t)n * sizeof *live); int nl = n;
    gs_rng r; gs_rng_seed(&r, 5150); int32_t next_id = n; double churn_ms = 0; long long ops = 0;
    for (int round = 0; round < 3; round++) {
        t0 = now_ns();
        for (int i = 0; i < n / 2; i++) {
            int j = (int)gs_rng_below(&r, (uint32_t)nl);
            kd_delete(d, live[j].id); live[j] = live[--nl]; ops++;
            gs_point np = p[i % n]; np.id = next_id++; np.x[0] = gs_rng_range(&r, 0, DOMAIN); np.x[1] = gs_rng_range(&r, 0, DOMAIN);
            kd_insert(d, &np); live[nl++] = np; ops++;
        }
        churn_ms += (now_ns() - t0) / 1e6;
    }
    snprintf(ex, sizeof ex, "update_ops=%lld;ops_per_s=%.0f;n_free_slots=%d", ops, (double)ops / (churn_ms / 1e3), d->n_free);
    dyn_query_row("dynamic_after_churn", d, churn_ms, live, nl, q, ex);
    kd_rebuild_all(d);
    dyn_query_row("dynamic_after_churn_full_rebuild", d, 0, live, nl, q, "compaction=rebuild_all");
    kd_free(d); free(live); free(q); free(p);
}

/* ---------------------------------------------------------------- geo */
static void exp_geo(int n)
{
    printf("geo: n=%d\n", n);
    gs_rng r; gs_rng_seed(&r, SEED_DATA + 4242);
    gs_point *p = calloc((size_t)n, sizeof *p); double *lat = malloc((size_t)n * sizeof *lat), *lon = malloc((size_t)n * sizeof *lon);
    for (int i = 0; i < n; i++) {
        lat[i] = asin(gs_rng_range(&r, -1, 1)) * 180.0 / 3.14159265358979323846;      /* uniform on the sphere */
        lon[i] = gs_rng_range(&r, -180, 180);
        geo_make_point(&p[i], i, lat[i], lon[i], 3, 0, 1);
    }
    gs_kdtree *t; double bms = build_median_ms(p, n, 3, 3, &t);
    double (*qq)[3] = malloc(NQ * sizeof *qq); double *qlat = malloc(NQ * sizeof *qlat), *qlon = malloc(NQ * sizeof *qlon);
    for (int i = 0; i < NQ; i++) { qlat[i] = asin(gs_rng_range(&r, -1, 1)) * 180.0 / 3.14159265358979323846; qlon[i] = gs_rng_range(&r, -180, 180); geo_to_xyz(qlat[i], qlon[i], qq[i]); }
    int reps = 3; double *s1 = malloc((size_t)NQ * reps * sizeof *s1), *s2 = malloc((size_t)NQ * reps * sizeof *s2);
    int bad = 0; double ref[NQ][KNN_K];
    for (int rep = 0; rep < reps; rep++)
        for (int i = 0; i < NQ; i++) {
            gs_hit h[KNN_K]; int m; double t0 = now_ns();
            kd_knn(t, qq[i], KNN_K, h, &m, NULL);
            double dt1 = now_ns() - t0; s1[rep * NQ + i] = dt1;
            gs_heap hp; heap_init(&hp, KNN_K);
            t0 = now_ns();
            for (int j = 0; j < n; j++) heap_offer(&hp, geo_haversine_km(qlat[i], qlon[i], lat[j], lon[j]), j);
            s2[rep * NQ + i] = now_ns() - t0;
            if (rep == 0) {                                   /* accuracy: chord-index distances vs haversine ground truth */
                for (int a = KNN_K - 1; a >= 0; a--) { gs_heap_item it; heap_pop(&hp, &it); ref[i][a] = it.key; }
                for (int a = 0; a < m; a++) if (fabs(geo_chord2_to_km(h[a].dist2) - ref[i][a]) > 1e-6) { bad++; break; }
            }
            heap_free(&hp);
        }
    gs_stats st, tot = {0, 0, 0};
    for (int i = 0; i < NQ; i++) { gs_hit h[KNN_K]; int m; gs_query_opts o = { GS_PRUNE_PLANE, &st, NULL, NULL, 0.0 }; kd_knn(t, qq[i], KNN_K, h, &m, &o); tot.nodes_visited += st.nodes_visited; tot.dist_calcs += st.dist_calcs; tot.pruned_subtrees += st.pruned_subtrees; }
    lat_stats a = summarise(s1, NQ * reps), b = summarise(s2, NQ * reps);
    csv_row("geo", "sphere_uniform", 3, n, "kd_chord_3d", "knn10", "k=10", reps, NQ, bms, a, (double)tot.nodes_visited / NQ, (double)tot.dist_calcs / NQ, (double)tot.pruned_subtrees / NQ, kd_memory_bytes(t), 100.0 * (NQ - bad) / NQ, "accuracy_vs=haversine_bruteforce");
    csv_row("geo", "sphere_uniform", 3, n, "bruteforce_haversine", "knn10", "k=10", reps, NQ, 0, b, n, n, 0, (size_t)n * 2 * sizeof(double), 100.0, "ground_truth");
    free(s1); free(s2); free(qq); free(qlat); free(qlon); free(lat); free(lon); kd_free(t); free(p);
}

/* ----------------------------------------------------------- metadata */
static void write_meta(const char *path, int quick_mode)
{
    FILE *f = fopen(path, "w"); if (!f) return;
    struct utsname u; uname(&u);
    char cpu[256] = "unknown", line[512]; int cores = (int)sysconf(_SC_NPROCESSORS_ONLN); long memkb = 0;
    FILE *ci = fopen("/proc/cpuinfo", "r");
    if (ci) { while (fgets(line, sizeof line, ci)) if (!strncmp(line, "model name", 10)) { char *c = strchr(line, ':'); if (c) { snprintf(cpu, sizeof cpu, "%s", c + 2); cpu[strcspn(cpu, "\n")] = 0; } break; } fclose(ci); }
    FILE *mi = fopen("/proc/meminfo", "r");
    if (mi) { if (fgets(line, sizeof line, mi)) sscanf(line, "MemTotal: %ld kB", &memkb); fclose(mi); }
    time_t now = time(NULL); char ts[64]; strftime(ts, sizeof ts, "%Y-%m-%dT%H:%M:%SZ", gmtime(&now));
    fprintf(f, "{\n  \"timestamp_utc\": \"%s\",\n  \"cpu\": \"%s\",\n  \"logical_cores\": %d,\n  \"memory_total_kb\": %ld,\n"
               "  \"os\": \"%s %s %s\",\n  \"compiler\": \"%s\",\n  \"compile_flags\": \"%s\",\n"
               "  \"seed_data\": %llu,\n  \"seed_queries\": %llu,\n  \"queries_per_measurement\": %d,\n"
               "  \"knn_k\": %d,\n  \"radius_range_target_hits\": %d,\n  \"domain\": %.1f,\n"
               "  \"timing\": \"CLOCK_MONOTONIC per query; reps repeat the full query set; stats over all samples\",\n"
               "  \"counters\": \"nodes/dist calcs/pruned measured in a separate untimed pass\",\n"
               "  \"quick_mode\": %s,\n  \"single_threaded\": true\n}\n",
            ts, cpu, cores, memkb, u.sysname, u.release, u.machine, __VERSION__, GS_BUILD_FLAGS,
            (unsigned long long)SEED_DATA, (unsigned long long)SEED_QUERY, NQ, KNN_K, TARGET_HITS, DOMAIN,
            quick_mode ? "true" : "false");
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: %s <output_dir> [quick]\n", argv[0]); return 1; }
    quick = argc > 2 && !strcmp(argv[2], "quick");
    char path[512];
    snprintf(path, sizeof path, "%s/bench_meta.json", argv[1]); write_meta(path, quick);
    snprintf(path, sizeof path, "%s/bench_results.csv", argv[1]);
    csv = fopen(path, "w"); if (!csv) { perror("csv"); return 1; }
    fprintf(csv, "experiment,distribution,dim,n,method,query,param,reps,queries,build_ms,lat_mean_us,lat_median_us,lat_p95_us,"
                 "nodes_visited_avg,dist_calcs_avg,pruned_avg,memory_bytes,accuracy_pct,extra\n");
    int sizes_full[] = { 1000, 10000, 50000, 100000, 500000 }, sizes_quick[] = { 1000, 10000 };
    int *sizes = quick ? sizes_quick : sizes_full, ns = quick ? 2 : 5;
    for (int dim = 2; dim <= 3; dim++)
        for (int i = 0; i < ns; i++) exp_scaling(sizes[i], dim, 0, 5);
    for (int dim = 2; dim <= 3; dim++) {
        exp_scaling(quick ? 10000 : 10000, dim, 1, 5);
        if (!quick) exp_scaling(100000, dim, 1, 5);
    }
    exp_approx(quick ? 10000 : 100000);
    exp_dynamic(quick ? 5000 : 100000);
    exp_geo(quick ? 10000 : 100000);
    fclose(csv);
    printf("done\n");
    return 0;
}
