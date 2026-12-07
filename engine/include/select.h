/* select.h - k-th order statistic on a gs_point array by one coordinate axis.
 *
 * Introselect: quickselect (median-of-3 pivot, 3-way partition so heavy
 * duplicates stay linear) that switches to a median-of-medians (BFPRT) pivot
 * if recursion makes too little progress. Worst case O(n), expected O(n).
 */
#ifndef GS_SELECT_H
#define GS_SELECT_H

#include "gs_types.h"

/* Rearranges a[0..n) in place so that, with key(p) = p.x[axis]:
 *     key(a[i]) <= key(a[k])  for i < k
 *     key(a[i]) >= key(a[k])  for i > k
 * i.e. a[k] is the element a full sort would place at index k.
 * Preconditions: 0 <= k < n, 0 <= axis < GS_MAXDIM, no NaN keys. */
gs_status gs_select(gs_point *a, int n, int k, int axis);

/* Same, but the quickselect phase gets `depth_limit` partition rounds before
 * falling back to median-of-medians. depth_limit == 0 forces the fallback
 * from the start (used by tests to exercise that path). */
gs_status gs_select_ex(gs_point *a, int n, int k, int axis, int depth_limit);

#endif /* GS_SELECT_H */
