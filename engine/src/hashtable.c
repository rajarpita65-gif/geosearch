#include "hashtable.h"

#include <stdlib.h>

#define EMPTY INT32_MIN

static uint32_t home(const gs_hash *h, int32_t key)
{
    uint32_t x = (uint32_t)key * 2654435761u;
    uint32_t lg = 0;
    for (uint32_t c = h->cap; c > 1; c >>= 1) lg++;
    return x >> (32 - lg);
}

gs_status ht_init(gs_hash *h, uint32_t min_cap)
{
    if (!h) return GS_ERR_NULL;
    h->keys = h->vals = NULL; h->cap = h->count = 0;
    uint32_t cap = 8;
    while (cap < min_cap && cap < (1u << 30)) cap <<= 1;
    h->keys = malloc((size_t)cap * sizeof *h->keys);
    h->vals = malloc((size_t)cap * sizeof *h->vals);
    if (!h->keys || !h->vals) { free(h->keys); free(h->vals); h->keys = h->vals = NULL; return GS_ERR_NOMEM; }
    for (uint32_t i = 0; i < cap; i++) h->keys[i] = EMPTY;
    h->cap = cap;
    return GS_OK;
}

void ht_free(gs_hash *h)
{
    if (!h) return;
    free(h->keys); free(h->vals);
    h->keys = h->vals = NULL; h->cap = h->count = 0;
}

static gs_status grow(gs_hash *h)
{
    gs_hash n;
    gs_status s = ht_init(&n, h->cap * 2);
    if (s != GS_OK) return s;
    for (uint32_t i = 0; i < h->cap; i++)
        if (h->keys[i] != EMPTY) ht_put(&n, h->keys[i], h->vals[i]);
    ht_free(h);
    *h = n;
    return GS_OK;
}

gs_status ht_put(gs_hash *h, int32_t key, int32_t val)
{
    if (!h || !h->keys) return GS_ERR_NULL;
    if (key == EMPTY) return GS_ERR_ARG;
    uint32_t mask = h->cap - 1, i = home(h, key);
    while (h->keys[i] != EMPTY) {
        if (h->keys[i] == key) { h->vals[i] = val; return GS_OK; }
        i = (i + 1) & mask;
    }
    if ((h->count + 1) * 2 > h->cap) {
        gs_status s = grow(h);
        if (s != GS_OK) return s;
        return ht_put(h, key, val);
    }
    h->keys[i] = key; h->vals[i] = val; h->count++;
    return GS_OK;
}

int ht_get(const gs_hash *h, int32_t key, int32_t *val)
{
    if (!h || !h->keys || key == EMPTY) return 0;
    uint32_t mask = h->cap - 1, i = home(h, key);
    while (h->keys[i] != EMPTY) {
        if (h->keys[i] == key) { if (val) *val = h->vals[i]; return 1; }
        i = (i + 1) & mask;
    }
    return 0;
}

int ht_del(gs_hash *h, int32_t key)
{
    if (!h || !h->keys || key == EMPTY) return 0;
    uint32_t mask = h->cap - 1, i = home(h, key);
    while (h->keys[i] != key) {
        if (h->keys[i] == EMPTY) return 0;
        i = (i + 1) & mask;
    }
    uint32_t j = i;                              /* backward-shift deletion */
    for (;;) {
        j = (j + 1) & mask;
        if (h->keys[j] == EMPTY) break;
        uint32_t k = home(h, h->keys[j]);
        int movable = (i <= j) ? (k <= i || k > j) : (k <= i && k > j);
        if (movable) { h->keys[i] = h->keys[j]; h->vals[i] = h->vals[j]; i = j; }
    }
    h->keys[i] = EMPTY;
    h->count--;
    return 1;
}

size_t ht_memory(const gs_hash *h)
{
    return h ? (size_t)h->cap * 2 * sizeof(int32_t) : 0;
}
