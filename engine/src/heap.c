#include "heap.h"

#include <stdlib.h>
#include <string.h>

gs_status heap_init(gs_heap *h, int cap)
{
    if (!h) return GS_ERR_NULL;
    h->a = NULL; h->size = 0; h->cap = 0;
    if (cap < 1) return GS_ERR_ARG;
    h->a = malloc((size_t)cap * sizeof *h->a);
    if (!h->a) return GS_ERR_NOMEM;
    h->cap = cap;
    return GS_OK;
}

void heap_free(gs_heap *h)
{
    if (!h) return;
    free(h->a);
    h->a = NULL; h->size = 0; h->cap = 0;
}

void heap_clear(gs_heap *h) { if (h) h->size = 0; }

const gs_heap_item *heap_peek(const gs_heap *h)
{
    return (h && h->size > 0) ? &h->a[0] : NULL;
}

static void sift_up(gs_heap *h, int i)
{
    gs_heap_item it = h->a[i];
    while (i > 0) {
        int p = (i - 1) / 2;
        if (h->a[p].key >= it.key) break;
        h->a[i] = h->a[p];
        i = p;
    }
    h->a[i] = it;
}

static void sift_down(gs_heap *h, int i)
{
    gs_heap_item it = h->a[i];
    int n = h->size;
    for (;;) {
        int c = 2 * i + 1;
        if (c >= n) break;
        if (c + 1 < n && h->a[c + 1].key > h->a[c].key) c++;
        if (h->a[c].key <= it.key) break;
        h->a[i] = h->a[c];
        i = c;
    }
    h->a[i] = it;
}

gs_status heap_push(gs_heap *h, double key, int32_t idx)
{
    if (!h || !h->a) return GS_ERR_NULL;
    if (key != key) return GS_ERR_ARG;          /* NaN would break ordering */
    if (h->size == h->cap) return GS_ERR_FULL;
    h->a[h->size].key = key;
    h->a[h->size].idx = idx;
    sift_up(h, h->size++);
    return GS_OK;
}

gs_status heap_pop(gs_heap *h, gs_heap_item *out)
{
    if (!h || !h->a) return GS_ERR_NULL;
    if (h->size == 0) return GS_ERR_NOTFOUND;
    if (out) *out = h->a[0];
    h->a[0] = h->a[--h->size];
    if (h->size > 1) sift_down(h, 0);
    return GS_OK;
}

gs_status heap_replace_top(gs_heap *h, double key, int32_t idx)
{
    if (!h || !h->a) return GS_ERR_NULL;
    if (key != key) return GS_ERR_ARG;
    if (h->size == 0) return GS_ERR_NOTFOUND;
    h->a[0].key = key;
    h->a[0].idx = idx;
    sift_down(h, 0);
    return GS_OK;
}

int heap_offer(gs_heap *h, double key, int32_t idx)
{
    if (!h || !h->a) return GS_ERR_NULL;
    if (key != key) return GS_ERR_ARG;
    if (h->size < h->cap) return heap_push(h, key, idx) == GS_OK ? 1 : GS_ERR_ARG;
    if (key < h->a[0].key) {
        h->a[0].key = key;
        h->a[0].idx = idx;
        sift_down(h, 0);
        return 1;
    }
    return 0;
}

gs_status heap_heapify(gs_heap *h, const gs_heap_item *items, int n)
{
    if (!h || !h->a || (!items && n > 0)) return GS_ERR_NULL;
    if (n < 0 || n > h->cap) return GS_ERR_ARG;
    for (int i = 0; i < n; i++)
        if (items[i].key != items[i].key) return GS_ERR_ARG;
    if (n > 0) memcpy(h->a, items, (size_t)n * sizeof *items);
    h->size = n;
    for (int i = n / 2 - 1; i >= 0; i--) sift_down(h, i);
    return GS_OK;
}

int heap_is_valid(const gs_heap *h)
{
    if (!h) return 0;
    for (int i = 1; i < h->size; i++)
        if (h->a[(i - 1) / 2].key < h->a[i].key) return 0;
    return 1;
}
