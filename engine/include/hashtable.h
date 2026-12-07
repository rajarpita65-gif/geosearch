/* hashtable.h - open-addressing hash table, int32 key -> int32 value.
 * Linear probing, power-of-two capacity, multiplicative hash, load <= 1/2,
 * backward-shift deletion (no tombstones, so probe chains never degrade).
 * Used for O(1) expected id -> KD-tree node lookup. Key INT32_MIN is reserved. */
#ifndef GS_HASHTABLE_H
#define GS_HASHTABLE_H

#include "gs_types.h"

typedef struct {
    int32_t *keys, *vals;
    uint32_t cap, count;
} gs_hash;

gs_status ht_init(gs_hash *h, uint32_t min_cap);
void      ht_free(gs_hash *h);                              /* NULL-safe */
gs_status ht_put(gs_hash *h, int32_t key, int32_t val);     /* insert or overwrite; O(1) amortised */
int       ht_get(const gs_hash *h, int32_t key, int32_t *val); /* 1 if found; O(1) expected */
int       ht_del(gs_hash *h, int32_t key);                  /* 1 if removed; O(1) expected */
size_t    ht_memory(const gs_hash *h);

#endif
