#include "select.h"

#define SMALL_RANGE 16

static inline void swp(gs_point *a, gs_point *b)
{
    gs_point t = *a; *a = *b; *b = t;
}

static void insertion_sort(gs_point *a, int lo, int hi, int axis) /* inclusive */
{
    for (int i = lo + 1; i <= hi; i++) {
        gs_point t = a[i];
        int j = i - 1;
        while (j >= lo && a[j].x[axis] > t.x[axis]) { a[j + 1] = a[j]; j--; }
        a[j + 1] = t;
    }
}

static void select_rec(gs_point *a, int lo, int hi, int k, int axis, int depth);

/* Median-of-medians pivot value for a[lo..hi] (inclusive). Permutes a. */
static double mom_pivot(gs_point *a, int lo, int hi, int axis)
{
    int n = hi - lo + 1, m = 0;
    for (int g = lo; g <= hi; g += 5) {
        int ge = g + 4 < hi ? g + 4 : hi;
        insertion_sort(a, g, ge, axis);
        swp(&a[lo + m], &a[g + (ge - g) / 2]);   /* group median -> front */
        m++;
    }
    (void)n;
    if (m > 1) select_rec(a, lo, lo + m - 1, lo + (m - 1) / 2, axis, 0);
    return a[lo + (m - 1) / 2].x[axis];
}

static void select_rec(gs_point *a, int lo, int hi, int k, int axis, int depth)
{
    while (hi - lo >= SMALL_RANGE) {
        double pv;
        if (depth > 0) {                           /* median of three */
            int mid = lo + (hi - lo) / 2;
            double x = a[lo].x[axis], y = a[mid].x[axis], z = a[hi].x[axis];
            pv = (x < y) ? ((y < z) ? y : (x < z ? z : x))
                         : ((x < z) ? x : (y < z ? z : y));
            depth--;
        } else {                                   /* guaranteed-progress pivot */
            pv = mom_pivot(a, lo, hi, axis);
        }

        /* Dutch-flag 3-way partition: [lo,lt) < pv, [lt,gt] == pv, (gt,hi] > pv */
        int lt = lo, i = lo, gt = hi;
        while (i <= gt) {
            double v = a[i].x[axis];
            if (v < pv)      swp(&a[lt++], &a[i++]);
            else if (v > pv) swp(&a[i], &a[gt--]);
            else             i++;
        }
        if (k < lt)      hi = lt - 1;
        else if (k > gt) lo = gt + 1;
        else             return;                   /* k lies in the == block */
    }
    insertion_sort(a, lo, hi, axis);
}

gs_status gs_select_ex(gs_point *a, int n, int k, int axis, int depth_limit)
{
    if (!a) return GS_ERR_NULL;
    if (n < 1 || k < 0 || k >= n || axis < 0 || axis >= GS_MAXDIM || depth_limit < 0)
        return GS_ERR_ARG;
    select_rec(a, 0, n - 1, k, axis, depth_limit);
    return GS_OK;
}

gs_status gs_select(gs_point *a, int n, int k, int axis)
{
    int lg = 0;
    for (int t = n; t > 1; t >>= 1) lg++;
    return gs_select_ex(a, n, k, axis, 2 * lg + 2);
}
