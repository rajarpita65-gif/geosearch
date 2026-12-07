/* gs_rng.h - small deterministic PRNG (SplitMix64) shared by tests and
 * benchmarks so every experiment is reproducible from a recorded seed. */
#ifndef GS_RNG_H
#define GS_RNG_H

#include <stdint.h>

typedef struct { uint64_t s; } gs_rng;

static inline void gs_rng_seed(gs_rng *r, uint64_t seed) { r->s = seed; }

static inline uint64_t gs_rng_u64(gs_rng *r)
{
    uint64_t z = (r->s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

/* Uniform double in [0,1). */
static inline double gs_rng_double(gs_rng *r)
{
    return (double)(gs_rng_u64(r) >> 11) * (1.0 / 9007199254740992.0);
}

/* Uniform double in [lo,hi). */
static inline double gs_rng_range(gs_rng *r, double lo, double hi)
{
    return lo + (hi - lo) * gs_rng_double(r);
}

/* Uniform integer in [0,n), n>0 (modulo bias negligible for our n). */
static inline uint32_t gs_rng_below(gs_rng *r, uint32_t n)
{
    return (uint32_t)(gs_rng_u64(r) % n);
}

#endif /* GS_RNG_H */
