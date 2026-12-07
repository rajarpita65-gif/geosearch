#include "geo.h"
#include "kdsearch.h"
#include "bruteforce.h"
#include "gs_rng.h"
#include "test_util.h"
#include <math.h>
#include <string.h>

#define NEAR(a, b, tol) (fabs((a) - (b)) <= (tol))
static const double PI = 3.14159265358979323846;

static void test_math(void)
{
    double R = GS_EARTH_RADIUS_KM, v[3];
    CHECK(NEAR(geo_haversine_km(0, 0, 0, 0), 0.0, 1e-12));
    CHECK(NEAR(geo_haversine_km(0, 0, 0, 90), PI * R / 2, 1e-6));
    CHECK(NEAR(geo_haversine_km(90, 0, -90, 0), PI * R, 1e-6));            /* pole to pole */
    CHECK(NEAR(geo_haversine_km(0, 0, 0, 180), PI * R, 1e-6));             /* antipodal */
    CHECK(NEAR(geo_haversine_km(0, 179.5, 0, -179.5), R * PI / 180.0, 1e-6)); /* across the date line: 1 degree */
    CHECK(NEAR(geo_haversine_km(10, 20, 30, 40), geo_haversine_km(30, 40, 10, 20), 1e-9)); /* symmetric */
    CHECK(NEAR(geo_haversine_km(89.9, 0, 89.9, 180), 2 * 0.1 * PI / 180.0 * R, 1e-6));   /* over the pole */

    CHECK(geo_to_xyz(12.97, 77.59, v) == GS_OK && NEAR(v[0] * v[0] + v[1] * v[1] + v[2] * v[2], 1.0, 1e-14));
    CHECK(geo_to_xyz(90.0001, 0, v) == GS_ERR_COORD && geo_to_xyz(0, 180.5, v) == GS_ERR_COORD);
    CHECK(geo_to_xyz(__builtin_nan(""), 0, v) == GS_ERR_COORD && geo_to_xyz(0, __builtin_inf(), v) == GS_ERR_COORD);
    CHECK(geo_to_xyz(0, 0, NULL) == GS_ERR_NULL);
    CHECK(geo_to_xyz(90, 0, v) == GS_OK && NEAR(v[2], 1.0, 1e-15));
    CHECK(geo_to_xyz(0, 180, v) == GS_OK && NEAR(v[0], -1.0, 1e-15) && NEAR(v[1], 0.0, 1e-15));
    CHECK(geo_to_xyz(0, -180, v) == GS_OK && NEAR(v[0], -1.0, 1e-15));    /* +-180 are the same point */

    CHECK(NEAR(geo_wrap_lon(190), -170, 1e-12) && NEAR(geo_wrap_lon(-190), 170, 1e-12));
    CHECK(NEAR(geo_wrap_lon(540), 180, 1e-12) && NEAR(geo_wrap_lon(0), 0, 1e-12) && NEAR(geo_wrap_lon(-180), -180, 1e-12));

    gs_rng r; gs_rng_seed(&r, 1);
    int ok = 1;
    for (int i = 0; i < 20000; i++) {                       /* lat/lon -> xyz -> lat/lon round trip */
        double lat = gs_rng_range(&r, -89.999, 89.999), lon = gs_rng_range(&r, -180, 180), la2, lo2;
        geo_to_xyz(lat, lon, v); geo_xyz_to_latlon(v, &la2, &lo2);
        if (!NEAR(lat, la2, 1e-9) || !NEAR(lon, lo2, 1e-9)) ok = 0;
        double km = gs_rng_range(&r, 0, PI * R);
        if (!NEAR(geo_chord_to_km(geo_km_to_chord(km)), km, 1e-6)) ok = 0;
    }
    CHECK(ok);
    CHECK(geo_km_to_chord(1e9) == 2.0 && geo_chord_to_km(5.0) == PI * R && geo_chord_to_km(-1) == 0.0);
    gs_point p; CHECK(geo_make_point(&p, 7, 10, 20, 4.0f, 3, 1) == GS_OK && p.id == 7 && p.cat == 3 && p.rating == 4.0f);
    CHECK(geo_make_point(&p, 7, 100, 20, 4.0f, 3, 1) == GS_ERR_COORD && geo_make_point(NULL, 1, 0, 0, 0, 0, 0) == GS_ERR_NULL);
}

/* 3-D chord index must reproduce great-circle ordering everywhere, including
 * the date line and the poles; a planar lat/lon index does not. */
static void test_index_vs_haversine(const char *name, double lat0, double lat1, double lon0, double lon1, int wrap_lon)
{
    gs_rng r; gs_rng_seed(&r, 99);
    int n = 3000; gs_point *pts = malloc((size_t)n * sizeof *pts);
    double *lat = malloc((size_t)n * sizeof *lat), *lon = malloc((size_t)n * sizeof *lon);
    gs_point *flat = malloc((size_t)n * sizeof *flat);
    for (int i = 0; i < n; i++) {
        lat[i] = gs_rng_range(&r, lat0, lat1);
        lon[i] = wrap_lon ? geo_wrap_lon(gs_rng_range(&r, lon0, lon1)) : gs_rng_range(&r, lon0, lon1);
        CHECK(geo_make_point(&pts[i], i, lat[i], lon[i], 0, 0, 0) == GS_OK);
        memset(&flat[i], 0, sizeof flat[i]); flat[i].id = i; flat[i].x[0] = lat[i]; flat[i].x[1] = lon[i];
    }
    gs_kdtree *t; CHECK(kd_build(&t, pts, n, 3, NULL) == GS_OK);
    int naive_wrong = 0, nq = 300;
    for (int qi = 0; qi < nq; qi++) {
        double qlat = gs_rng_range(&r, lat0, lat1), qlon = wrap_lon ? geo_wrap_lon(gs_rng_range(&r, lon0, lon1)) : gs_rng_range(&r, lon0, lon1);
        double qx[3]; CHECK(geo_to_xyz(qlat, qlon, qx) == GS_OK);
        /* ground truth: haversine over all points */
        int best = 0; double bk = 1e18;
        double *all = malloc((size_t)n * sizeof *all);
        for (int i = 0; i < n; i++) {
            all[i] = geo_haversine_km(qlat, qlon, lat[i], lon[i]);
            if (all[i] < bk) { bk = all[i]; best = i; }
        }
        gs_hit h; CHECK(kd_nn(t, qx, &h, NULL) == GS_OK);
        double lat_r, lon_r; geo_xyz_to_latlon(t->nodes[0].p.x, &lat_r, &lon_r); (void)lat_r; (void)lon_r;
        int32_t slot; CHECK(kd_find(t, h.id, &slot) == GS_OK);
        double pl, po; geo_xyz_to_latlon(t->nodes[slot].p.x, &pl, &po);
        double final_km = geo_haversine_km(qlat, qlon, pl, po);             /* final distance by haversine */
        CHECK(NEAR(final_km, bk, 1e-6));
        CHECK(NEAR(geo_chord2_to_km(h.dist2), bk, 1e-6));                   /* chord-derived distance agrees */
        /* kNN ordering == haversine ordering */
        gs_hit hits[8]; int m; CHECK(kd_knn(t, qx, 8, hits, &m, NULL) == GS_OK && m == 8);
        qsort(all, (size_t)n, sizeof *all, cmp_double);
        int ok = 1; for (int i = 0; i < 8; i++) if (!NEAR(geo_chord2_to_km(hits[i].dist2), all[i], 1e-6)) ok = 0;
        CHECK(ok);
        /* radius in km: count agrees except for boundary-rounding ties */
        double rkm = gs_rng_range(&r, 1, 2500);
        gs_result_buf b = { NULL, 0, 0, 0, 0 };
        CHECK(kd_radius(t, qx, geo_km_to_chord(rkm), &b, NULL) == GS_OK);
        int lo_c = 0, hi_c = 0;
        for (int i = 0; i < n; i++) { if (all[i] <= rkm - 1e-6) lo_c++; if (all[i] <= rkm + 1e-6) hi_c++; }
        CHECK(b.total >= lo_c && b.total <= hi_c);
        /* naive planar (lat,lon) index */
        gs_hit nh; double fq[3] = { qlat, qlon, 0 };
        CHECK(bf_nn(flat, n, 2, fq, &nh, NULL) == GS_OK);
        if (!NEAR(geo_haversine_km(qlat, qlon, lat[nh.id], lon[nh.id]), bk, 1e-6)) naive_wrong++;
        free(all); (void)best;
    }
    printf("  %-34s planar lat/lon NN wrong for %3d/%d queries; 3-D chord index wrong for 0\n", name, naive_wrong, nq);
    if (wrap_lon || lat1 >= 89) CHECK(naive_wrong > 0);        /* the failure mode must actually be demonstrated */
    kd_free(t); free(pts); free(lat); free(lon); free(flat);
}

int main(void)
{
    test_math();
    test_index_vs_haversine("Bengaluru region", 12.7, 13.2, 77.3, 77.9, 0);
    test_index_vs_haversine("Date line (lon 170..190)", -20, 20, 170, 190, 1);
    test_index_vs_haversine("Near north pole (lat 85..90)", 85, 90, -180, 180, 0);
    test_index_vs_haversine("Whole globe", -90, 90, -180, 180, 0);
    TEST_REPORT("test_geo");
}
