#include "heap.h"
#include "gs_rng.h"
#include "test_util.h"

static void test_basic(void)
{
    gs_heap h;
    CHECK(heap_init(NULL, 4) == GS_ERR_NULL);
    CHECK(heap_init(&h, 0) == GS_ERR_ARG);
    CHECK(heap_init(&h, -3) == GS_ERR_ARG);
    CHECK(heap_init(&h, 3) == GS_OK);
    CHECK(heap_is_empty(&h) && heap_peek(&h) == NULL);
    gs_heap_item it;
    CHECK(heap_pop(&h, &it) == GS_ERR_NOTFOUND);
    CHECK(heap_replace_top(&h, 1.0, 1) == GS_ERR_NOTFOUND);
    CHECK(heap_push(&h, 2.0, 20) == GS_OK);
    CHECK(heap_peek(&h)->idx == 20);
    CHECK(heap_push(&h, 5.0, 50) == GS_OK);
    CHECK(heap_push(&h, 1.0, 10) == GS_OK);
    CHECK(heap_is_full(&h));
    CHECK(heap_push(&h, 0.5, 5) == GS_ERR_FULL);
    CHECK(heap_push(&h, __builtin_nan(""), 1) != GS_OK);
    CHECK(heap_peek(&h)->key == 5.0 && heap_peek(&h)->idx == 50);
    CHECK(heap_pop(&h, &it) == GS_OK && it.key == 5.0);
    CHECK(heap_pop(&h, &it) == GS_OK && it.key == 2.0);
    CHECK(heap_pop(&h, &it) == GS_OK && it.key == 1.0);
    CHECK(heap_is_empty(&h));
    heap_free(&h); heap_free(&h); heap_free(NULL);   /* idempotent / NULL-safe */
    CHECK(h.a == NULL);
}

static void test_single_and_cap1(void)
{
    gs_heap h; CHECK(heap_init(&h, 1) == GS_OK);
    CHECK(heap_offer(&h, 3.0, 1) == 1);
    CHECK(heap_offer(&h, 4.0, 2) == 0);           /* worse than root: rejected */
    CHECK(heap_offer(&h, 3.0, 3) == 0);           /* tie: not strictly better  */
    CHECK(heap_offer(&h, 1.0, 4) == 1);
    CHECK(heap_peek(&h)->idx == 4 && heap_size(&h) == 1);
    heap_free(&h);
}

static void test_sorted_extraction(unsigned seed, int n, int keyrange)
{
    gs_rng r; gs_rng_seed(&r, seed);
    gs_heap h; CHECK(heap_init(&h, n) == GS_OK);
    double *ref = malloc((size_t)n * sizeof *ref);
    for (int i = 0; i < n; i++) {
        double k = keyrange > 0 ? (double)gs_rng_below(&r, (uint32_t)keyrange)
                                : gs_rng_range(&r, -1e6, 1e6);
        ref[i] = k;
        CHECK(heap_push(&h, k, i) == GS_OK);
        if (i % 97 == 0) CHECK(heap_is_valid(&h));
    }
    CHECK(heap_is_valid(&h));
    qsort(ref, (size_t)n, sizeof *ref, cmp_double);
    int ok = 1;
    for (int i = n - 1; i >= 0; i--) {
        gs_heap_item it;
        if (heap_pop(&h, &it) != GS_OK || it.key != ref[i]) { ok = 0; break; }
    }
    CHECK(ok && heap_is_empty(&h));
    heap_free(&h); free(ref);
}

/* heap_offer with capacity k must keep exactly the k smallest keys. */
static void test_bounded_k_smallest(unsigned seed, int n, int k, int keyrange)
{
    gs_rng r; gs_rng_seed(&r, seed);
    gs_heap h; CHECK(heap_init(&h, k) == GS_OK);
    double *ref = malloc((size_t)n * sizeof *ref);
    for (int i = 0; i < n; i++) {
        double key = keyrange > 0 ? (double)gs_rng_below(&r, (uint32_t)keyrange)
                                  : gs_rng_range(&r, 0, 1000);
        ref[i] = key;
        CHECK(heap_offer(&h, key, i) >= 0);
    }
    CHECK(heap_is_valid(&h));
    qsort(ref, (size_t)n, sizeof *ref, cmp_double);
    int kk = n < k ? n : k;
    CHECK(heap_size(&h) == kk);
    int ok = 1;
    for (int i = kk - 1; i >= 0; i--) {
        gs_heap_item it;
        if (heap_pop(&h, &it) != GS_OK || it.key != ref[i]) { ok = 0; break; }
    }
    CHECK(ok);
    heap_free(&h); free(ref);
}

static void test_replace_and_heapify(void)
{
    gs_rng r; gs_rng_seed(&r, 99);
    gs_heap h; CHECK(heap_init(&h, 500) == GS_OK);
    gs_heap_item items[500];
    for (int i = 0; i < 500; i++) { items[i].key = gs_rng_range(&r, -50, 50); items[i].idx = i; }
    CHECK(heap_heapify(&h, items, 500) == GS_OK);
    CHECK(heap_size(&h) == 500 && heap_is_valid(&h));
    double mx = items[0].key;
    for (int i = 1; i < 500; i++) if (items[i].key > mx) mx = items[i].key;
    CHECK(heap_peek(&h)->key == mx);
    for (int i = 0; i < 200; i++) {
        CHECK(heap_replace_top(&h, gs_rng_range(&r, -50, 50), 1000 + i) == GS_OK);
        CHECK(heap_is_valid(&h));
    }
    CHECK(heap_heapify(&h, items, 501) == GS_ERR_ARG);      /* > cap */
    CHECK(heap_heapify(&h, items, -1) == GS_ERR_ARG);
    CHECK(heap_heapify(&h, NULL, 3) == GS_ERR_NULL);
    CHECK(heap_heapify(&h, NULL, 0) == GS_OK && heap_is_empty(&h));
    items[3].key = __builtin_nan("");
    CHECK(heap_heapify(&h, items, 10) == GS_ERR_ARG);
    heap_clear(&h); CHECK(heap_is_empty(&h));
    heap_free(&h);
}

int main(void)
{
    test_basic();
    test_single_and_cap1();
    test_sorted_extraction(1, 1, 0);
    test_sorted_extraction(2, 2, 0);
    test_sorted_extraction(3, 1000, 0);
    test_sorted_extraction(4, 5000, 5);     /* heavy duplicates */
    test_sorted_extraction(5, 3000, 1);     /* all equal        */
    test_bounded_k_smallest(6, 10000, 1, 0);
    test_bounded_k_smallest(7, 10000, 10, 0);
    test_bounded_k_smallest(8, 10000, 100, 7);
    test_bounded_k_smallest(9, 5, 10, 0);   /* fewer items than k */
    test_replace_and_heapify();
    TEST_REPORT("test_heap");
}
