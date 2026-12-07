#include "query.h"

#include <stdlib.h>
#include <string.h>

gs_status gs_trace_init(gs_trace *t, int32_t cap)
{
    if (!t) return GS_ERR_NULL;
    memset(t, 0, sizeof *t);
    if (cap < 1) return GS_ERR_ARG;
    t->ev = malloc((size_t)cap * sizeof *t->ev);
    if (!t->ev) return GS_ERR_NOMEM;
    t->cap = cap;
    return GS_OK;
}

void gs_trace_free(gs_trace *t)
{
    if (!t) return;
    free(t->ev);
    memset(t, 0, sizeof *t);
}

void gs_trace_reset(gs_trace *t)
{
    if (!t) return;
    t->count = 0; t->total = 0; t->truncated = 0;
}

static int cmp_hit(const void *a, const void *b)
{
    const gs_hit *x = a, *y = b;
    if (x->dist2 != y->dist2) return x->dist2 < y->dist2 ? -1 : 1;
    return (x->id > y->id) - (x->id < y->id);
}

void gs_sort_hits(gs_hit *h, int n)
{
    if (h && n > 1) qsort(h, (size_t)n, sizeof *h, cmp_hit);
}
