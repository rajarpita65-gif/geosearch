#include "hashtable.h"
#include "gs_rng.h"
#include "test_util.h"
#include <string.h>

/* Random put/get/del sequences against a dense-array model; small key range
 * forces collisions, clustering and many backward-shift deletions. */
static void model_test(unsigned seed, int keyrange, int ops)
{
    gs_rng r; gs_rng_seed(&r, seed);
    int32_t *model = malloc((size_t)keyrange * sizeof *model);   /* -1 = absent */
    for (int i = 0; i < keyrange; i++) model[i] = -1;
    gs_hash h; CHECK(ht_init(&h, 4) == GS_OK);
    uint32_t count = 0;
    for (int i = 0; i < ops; i++) {
        int32_t key = (int32_t)gs_rng_below(&r, (uint32_t)keyrange) - keyrange / 4;   /* includes negatives */
        int idx = key + keyrange / 4;
        int op = (int)gs_rng_below(&r, 10);
        if (op < 5) {                                   /* put */
            int32_t v = (int32_t)gs_rng_below(&r, 1000000);
            CHECK(ht_put(&h, key, v) == GS_OK);
            if (model[idx] < 0) count++;
            model[idx] = v;
        } else if (op < 8) {                            /* delete */
            int had = model[idx] >= 0;
            CHECK(ht_del(&h, key) == had);
            if (had) { model[idx] = -1; count--; }
        } else {                                        /* get */
            int32_t v = -5;
            int found = ht_get(&h, key, &v);
            CHECK(found == (model[idx] >= 0));
            if (found) CHECK(v == model[idx]);
        }
        CHECK(h.count == count);
    }
    int ok = 1;                                         /* full sweep at the end */
    for (int i = 0; i < keyrange; i++) {
        int32_t v = -5;
        int found = ht_get(&h, i - keyrange / 4, &v);
        if (found != (model[i] >= 0) || (found && v != model[i])) ok = 0;
    }
    CHECK(ok);
    ht_free(&h); ht_free(&h); free(model);
}

int main(void)
{
    gs_hash h;
    CHECK(ht_init(NULL, 8) == GS_ERR_NULL);
    CHECK(ht_init(&h, 0) == GS_OK && h.cap >= 8);
    CHECK(ht_put(&h, INT32_MIN, 1) == GS_ERR_ARG);        /* reserved key */
    CHECK(!ht_get(&h, 5, NULL) && !ht_del(&h, 5));
    CHECK(ht_put(&h, 5, 50) == GS_OK && ht_put(&h, 5, 51) == GS_OK && h.count == 1);
    int32_t v; CHECK(ht_get(&h, 5, &v) && v == 51);
    CHECK(ht_get(&h, 5, NULL));
    CHECK(ht_del(&h, 5) && !ht_del(&h, 5) && h.count == 0);
    for (int i = 0; i < 100000; i++) CHECK(ht_put(&h, i * 7 - 300000, i) == GS_OK);   /* forces growth */
    CHECK(h.count == 100000 && h.cap >= 200000);
    int ok = 1;
    for (int i = 0; i < 100000; i++) { if (!ht_get(&h, i * 7 - 300000, &v) || v != i) ok = 0; }
    CHECK(ok);
    ht_free(&h); ht_free(NULL);
    CHECK(h.keys == NULL && ht_memory(&h) == 0);

    model_test(1, 16, 20000);       /* extremely dense: heavy collisions */
    model_test(2, 100, 50000);
    model_test(3, 5000, 100000);
    model_test(4, 200000, 100000);
    TEST_REPORT("test_hash");
}
