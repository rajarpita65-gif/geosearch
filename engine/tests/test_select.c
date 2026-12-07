#include "select.h"
#include "gs_rng.h"
#include "test_util.h"
#include <string.h>

/* Verify the gs_select postcondition against a qsort reference. */
static int verify(const gs_point *orig, const gs_point *a, int n, int k, int axis)
{
    double *ref = malloc((size_t)n * sizeof *ref), *got = malloc((size_t)n * sizeof *got);
    long long sum_o = 0, sum_a = 0;
    for (int i = 0; i < n; i++) {
        ref[i] = orig[i].x[axis]; got[i] = a[i].x[axis];
        sum_o += orig[i].id; sum_a += a[i].id;
    }
    qsort(ref, (size_t)n, sizeof *ref, cmp_double);
    int ok = a[k].x[axis] == ref[k] && sum_o == sum_a;       /* right value, ids kept */
    for (int i = 0; i < k && ok; i++) ok = a[i].x[axis] <= a[k].x[axis];
    for (int i = k + 1; i < n && ok; i++) ok = a[i].x[axis] >= a[k].x[axis];
    qsort(got, (size_t)n, sizeof *got, cmp_double);           /* multiset preserved */
    for (int i = 0; i < n && ok; i++) ok = got[i] == ref[i];
    free(ref); free(got);
    return ok;
}

enum { RANDOM, SORTED, REVERSED, ALL_EQUAL, FEW_VALUES, ORGAN_PIPE, SAWTOOTH };

static void fill(gs_point *p, int n, int kind, gs_rng *r)
{
    for (int i = 0; i < n; i++) {
        double v;
        switch (kind) {
        case SORTED:     v = i; break;
        case REVERSED:   v = n - i; break;
        case ALL_EQUAL:  v = 7.5; break;
        case FEW_VALUES: v = gs_rng_below(r, 3); break;
        case ORGAN_PIPE: v = i < n / 2 ? i : n - i; break;
        case SAWTOOTH:   v = i % 50; break;
        default:         v = gs_rng_range(r, -1000, 1000);
        }
        p[i].id = i; p[i].x[0] = v; p[i].x[1] = -v * 0.5 + gs_rng_double(r); p[i].x[2] = 0;
    }
}

static void run_case(int n, int kind, int depth_limit, unsigned seed)
{
    gs_rng r; gs_rng_seed(&r, seed);
    gs_point *p = malloc((size_t)n * sizeof *p), *o = malloc((size_t)n * sizeof *o);
    fill(p, n, kind, &r);
    memcpy(o, p, (size_t)n * sizeof *p);
    int ks[4] = { 0, n / 2, n - 1, (int)gs_rng_below(&r, (uint32_t)n) };
    for (int t = 0; t < 4; t++) {
        memcpy(p, o, (size_t)n * sizeof *p);
        int axis = t % 2;
        CHECK(gs_select_ex(p, n, ks[t], axis, depth_limit) == GS_OK);
        CHECK(verify(o, p, n, ks[t], axis));
    }
    free(p); free(o);
}

int main(void)
{
    gs_point pt = {0, {0, 0, 0}};
    CHECK(gs_select(NULL, 5, 0, 0) == GS_ERR_NULL);
    CHECK(gs_select(&pt, 0, 0, 0) == GS_ERR_ARG);
    CHECK(gs_select(&pt, 1, 1, 0) == GS_ERR_ARG);
    CHECK(gs_select(&pt, 1, -1, 0) == GS_ERR_ARG);
    CHECK(gs_select(&pt, 1, 0, 3) == GS_ERR_ARG);
    CHECK(gs_select(&pt, 1, 0, 0) == GS_OK);

    int sizes[] = { 1, 2, 3, 5, 15, 16, 17, 31, 100, 1001, 20000 };
    for (unsigned s = 0; s < sizeof sizes / sizeof *sizes; s++)
        for (int kind = RANDOM; kind <= SAWTOOTH; kind++) {
            run_case(sizes[s], kind, 2 * 14 + 2, 11 + s);   /* normal introselect   */
            run_case(sizes[s], kind, 0, 31 + s);            /* forced median-of-medians */
            run_case(sizes[s], kind, 1, 51 + s);            /* mid-run fallback     */
        }
    TEST_REPORT("test_select");
}
