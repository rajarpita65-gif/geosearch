/* heap.h - fixed-capacity binary MAX-heap keyed by distance.
 *
 * Used to hold the k best (smallest-distance) candidates during kNN search:
 * the root is always the current WORST candidate, so it can be inspected in
 * O(1) and replaced in O(log k).
 */
#ifndef GS_HEAP_H
#define GS_HEAP_H

#include "gs_types.h"

typedef struct {
    double  key; /* distance (or squared distance) */
    int32_t idx; /* payload: node / point index     */
} gs_heap_item;

typedef struct {
    gs_heap_item *a;
    int           size;
    int           cap;
} gs_heap;

/* O(cap) memory. cap must be >= 1. */
gs_status heap_init(gs_heap *h, int cap);
void      heap_free(gs_heap *h);          /* NULL-safe, idempotent */
void      heap_clear(gs_heap *h);         /* O(1), keeps storage   */

static inline int heap_size(const gs_heap *h)    { return h->size; }
static inline int heap_is_full(const gs_heap *h) { return h->size == h->cap; }
static inline int heap_is_empty(const gs_heap *h){ return h->size == 0; }

/* O(1). Returns NULL when empty. */
const gs_heap_item *heap_peek(const gs_heap *h);

/* O(log n). GS_ERR_FULL if size==cap, GS_ERR_ARG if key is NaN. */
gs_status heap_push(gs_heap *h, double key, int32_t idx);

/* O(log n). Removes the maximum. GS_ERR_NOTFOUND if empty. */
gs_status heap_pop(gs_heap *h, gs_heap_item *out);

/* O(log n). Overwrites the root with (key,idx) and restores order -
 * cheaper than pop+push. GS_ERR_NOTFOUND if empty. */
gs_status heap_replace_top(gs_heap *h, double key, int32_t idx);

/* kNN primitive. If not full: push, return 1. If full and key < root key:
 * replace root, return 1. Otherwise discard, return 0. Negative on error. */
int heap_offer(gs_heap *h, double key, int32_t idx);

/* Bottom-up heapify (Floyd), O(n): replaces contents with items[0..n). */
gs_status heap_heapify(gs_heap *h, const gs_heap_item *items, int n);

/* Test/debug helper: 1 if max-heap property holds, else 0. O(n). */
int heap_is_valid(const gs_heap *h);

#endif /* GS_HEAP_H */
