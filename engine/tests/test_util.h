/* Minimal test harness: CHECK() counts failures, TEST_REPORT() sets exit code. */
#ifndef GS_TEST_UTIL_H
#define GS_TEST_UTIL_H
#include <stdio.h>
#include <stdlib.h>

static int g_checks = 0, g_failed = 0;

#define CHECK(c) do { g_checks++; if (!(c)) { g_failed++; \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define TEST_REPORT(name) do { \
    printf("%-18s %5d checks, %d failed -> %s\n", name, g_checks, g_failed, \
           g_failed ? "FAIL" : "PASS"); return g_failed ? 1 : 0; } while (0)

__attribute__((unused)) static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
#endif
