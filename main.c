#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <sched.h>
#include <time.h>

#include "mantis.h"

#define REPS 21

#ifndef ARENA_BYTES
#define ARENA_BYTES (200u * 1024u * 1024u)
#endif

#ifndef GLIBC_WARM_MIB
#define GLIBC_WARM_MIB 96
#endif

static double now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

static int cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(double *v, int n)
{
    qsort(v, n, sizeof(double), cmp);
    return v[n / 2];
}

static void row(const char *label, int n, double my, double lc)
{
    printf("%-26s x %6d | my: %7.1f ns | glibc: %7.1f ns | x%.2f\n", label, n, my, lc, lc / my);
}

static void section(const char *title)
{
    printf("\n--- %s ---\n", title);
    fflush(stdout);
}

static void pin_cpu(void)
{
    int c = sched_getcpu();
    if (c < 0)
        return;
    cpu_set_t s;
    CPU_ZERO(&s);
    CPU_SET(c, &s);
    if (sched_setaffinity(0, sizeof s, &s) == 0)
        printf("Process pinned to CPU core %d\n", c);
}

static void warm_glibc(int mib)
{
    int chunks = mib * 16;
    void **p = malloc(chunks * sizeof(void *));
    for (int i = 0; i < chunks; i++)
    {
        p[i] = malloc(65536);
        memset(p[i], 1, 65536);
    }
    for (int i = chunks - 1; i >= 0; i--)
        free(p[i]);
    free(p);
}

static void bench_alloc(int size, int n)
{
    void **a = malloc(n * sizeof(void *));
    double lc[REPS], my[REPS];
    int nulls = 0;
    char label[64];

    for (int r = 0; r < REPS; r++)
    {
        double t1 = now_ns();
        for (int i = 0; i < n; i++)
        {
            a[i] = malloc(size);
            __asm__ volatile("" : : "r"(a[i]) : "memory");
        }
        double t2 = now_ns();

        double t3 = now_ns();
        for (int i = 0; i < n; i++)
        {
            a[i] = mantalloc(size);
            __asm__ volatile("" : : "r"(a[i]) : "memory");
        }
        double t4 = now_ns();
        for (int i = 0; i < n; i++)
            if (!a[i])
                nulls++;

        lc[r] = (t2 - t1) / n;
        my[r] = (t4 - t3) / n;
    }

    snprintf(label, sizeof label, "alloc %d B", size);
    row(label, n, median(my, REPS), median(lc, REPS));
    if (nulls)
        printf("  mantalloc returned NULL %d times\n", nulls);
    free(a);
}

static void bench_free(int size, int n)
{
    void **a = malloc(n * sizeof(void *));
    double lc[REPS], my[REPS];
    char label[64];

    for (int i = 0; i < n; i++)
        a[i] = malloc(size);
    for (int i = 0; i < n; i++)
        free(a[i]);
    for (int i = 0; i < n; i++)
        a[i] = mantalloc(size);
    for (int i = 0; i < n; i++)
        mantfree(a[i]);

    for (int r = 0; r < REPS; r++)
    {
        for (int i = 0; i < n; i++)
            a[i] = malloc(size);
        double t1 = now_ns();
        for (int i = 0; i < n; i++)
            free(a[i]);
        double t2 = now_ns();

        for (int i = 0; i < n; i++)
            a[i] = mantalloc(size);
        double t3 = now_ns();
        for (int i = 0; i < n; i++)
            mantfree(a[i]);
        double t4 = now_ns();

        lc[r] = (t2 - t1) / n;
        my[r] = (t4 - t3) / n;
    }

    snprintf(label, sizeof label, "free %d B", size);
    row(label, n, median(my, REPS), median(lc, REPS));
    free(a);
}

static void bench_free_alternate(int size, int n)
{
    void **a = malloc(n * sizeof(void *));
    double lc_even[REPS], lc_odd[REPS], my_even[REPS], my_odd[REPS];
    char label[64];
    int half = n / 2;

    for (int i = 0; i < n; i++)
        a[i] = malloc(size);
    for (int i = 0; i < n; i++)
        free(a[i]);
    for (int i = 0; i < n; i++)
        a[i] = mantalloc(size);
    for (int i = 0; i < n; i++)
        mantfree(a[i]);

    for (int r = 0; r < REPS; r++)
    {
        for (int i = 0; i < n; i++)
            a[i] = malloc(size);
        double t1 = now_ns();
        for (int i = 0; i < n; i += 2)
            free(a[i]);
        double t2 = now_ns();
        for (int i = 1; i < n; i += 2)
            free(a[i]);
        double t3 = now_ns();

        for (int i = 0; i < n; i++)
            a[i] = mantalloc(size);
        double t4 = now_ns();
        for (int i = 0; i < n; i += 2)
            mantfree(a[i]);
        double t5 = now_ns();
        for (int i = 1; i < n; i += 2)
            mantfree(a[i]);
        double t6 = now_ns();

        lc_even[r] = (t2 - t1) / half;
        lc_odd[r] = (t3 - t2) / half;
        my_even[r] = (t5 - t4) / half;
        my_odd[r] = (t6 - t5) / half;
    }

    snprintf(label, sizeof label, "free %d B, even blocks", size);
    row(label, half, median(my_even, REPS), median(lc_even, REPS));
    snprintf(label, sizeof label, "free %d B, odd blocks", size);
    row(label, half, median(my_odd, REPS), median(lc_odd, REPS));
    free(a);
}

static void bench_alloc_holes(int size, int n)
{
    void **a = malloc(n * sizeof(void *));
    double lc[REPS], my[REPS];
    char label[64];
    int half = n / 2;

    for (int r = 0; r < REPS; r++)
    {
        for (int i = 0; i < n; i++)
            a[i] = malloc(size);
        for (int i = 0; i < n; i += 2)
            free(a[i]);
        double t1 = now_ns();
        for (int i = 0; i < n; i += 2)
        {
            a[i] = malloc(size);
            __asm__ volatile("" : : "r"(a[i]) : "memory");
        }
        double t2 = now_ns();
        for (int i = 0; i < n; i++)
            free(a[i]);

        for (int i = 0; i < n; i++)
            a[i] = mantalloc(size);
        for (int i = 0; i < n; i += 2)
            mantfree(a[i]);
        double t3 = now_ns();
        for (int i = 0; i < n; i += 2)
        {
            a[i] = mantalloc(size);
            __asm__ volatile("" : : "r"(a[i]) : "memory");
        }
        double t4 = now_ns();
        for (int i = 0; i < n; i++)
            mantfree(a[i]);

        lc[r] = (t2 - t1) / half;
        my[r] = (t4 - t3) / half;
    }

    snprintf(label, sizeof label, "alloc into holes %d B", size);
    row(label, half, median(my, REPS), median(lc, REPS));
    free(a);
}

static void sizes_cycle(int *s, int n)
{
    static const int pattern[] = {16, 100, 33, 1024, 64, 8800, 75, 200, 16, 500};
    for (int i = 0; i < n; i++)
        s[i] = pattern[i % 10];
}

static void sizes_random(int *s, int n, int max)
{
    unsigned x = 12345;
    for (int i = 0; i < n; i++)
    {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        s[i] = 1 + x % max;
    }
}

static void bench_mixed(const char *name, const int *sizes, int n)
{
    void **a = malloc(n * sizeof(void *));
    double lc[3][REPS], my[3][REPS];
    char label[64];

    for (int i = 0; i < n; i++)
        a[i] = malloc(sizes[i]);
    for (int i = 0; i < n; i++)
        free(a[i]);
    for (int i = 0; i < n; i++)
        a[i] = mantalloc(sizes[i]);
    for (int i = 0; i < n; i++)
        mantfree(a[i]);

    for (int r = 0; r < REPS; r++)
    {
        double t1 = now_ns();
        for (int i = 0; i < n; i++)
        {
            a[i] = malloc(sizes[i]);
            __asm__ volatile("" : : "r"(a[i]) : "memory");
        }
        double t2 = now_ns();
        for (int i = 0; i < n; i++)
            free(a[i]);
        double t3 = now_ns();
        for (int i = 0; i < n; i++)
            a[i] = malloc(sizes[i]);
        double t4 = now_ns();
        for (int i = n - 1; i >= 0; i--)
            free(a[i]);
        double t5 = now_ns();
        lc[0][r] = (t2 - t1) / n;
        lc[1][r] = (t3 - t2) / n;
        lc[2][r] = (t5 - t4) / n;

        double u1 = now_ns();
        for (int i = 0; i < n; i++)
        {
            a[i] = mantalloc(sizes[i]);
            __asm__ volatile("" : : "r"(a[i]) : "memory");
        }
        double u2 = now_ns();
        for (int i = 0; i < n; i++)
            mantfree(a[i]);
        double u3 = now_ns();
        for (int i = 0; i < n; i++)
            a[i] = mantalloc(sizes[i]);
        double u4 = now_ns();
        for (int i = n - 1; i >= 0; i--)
            mantfree(a[i]);
        double u5 = now_ns();
        my[0][r] = (u2 - u1) / n;
        my[1][r] = (u3 - u2) / n;
        my[2][r] = (u5 - u4) / n;
    }

    snprintf(label, sizeof label, "%s alloc", name);
    row(label, n, median(my[0], REPS), median(lc[0], REPS));
    snprintf(label, sizeof label, "%s free forward", name);
    row(label, n, median(my[1], REPS), median(lc[1], REPS));
    snprintf(label, sizeof label, "%s free reverse", name);
    row(label, n, median(my[2], REPS), median(lc[2], REPS));
    free(a);
}

static void bench_pair(int size, int n)
{
    double lc[REPS], my[REPS];
    char label[64];

    for (int r = 0; r < REPS; r++)
    {
        double t1 = now_ns();
        for (int i = 0; i < n; i++)
        {
            void *p = malloc(size);
            __asm__ volatile("" : "+r"(p) : : "memory");
            free(p);
        }
        double t2 = now_ns();

        double t3 = now_ns();
        for (int i = 0; i < n; i++)
        {
            void *p = mantalloc(size);
            __asm__ volatile("" : "+r"(p) : : "memory");
            mantfree(p);
        }
        double t4 = now_ns();

        lc[r] = (t2 - t1) / n;
        my[r] = (t4 - t3) / n;
    }

    snprintf(label, sizeof label, "malloc+free %d B", size);
    row(label, n, median(my, REPS), median(lc, REPS));
}

static int ptr_cmp(const void *a, const void *b)
{
    void *x = *(void *const *)a, *y = *(void *const *)b;
    return (x > y) - (x < y);
}

static size_t fill_until_null(int size, void ***out, size_t limit)
{
    size_t cap = 1024, n = 0;
    void **v = malloc(cap * sizeof(void *));
    while (n < limit)
    {
        void *p = mantalloc(size);
        if (!p)
            break;
        if (n == cap)
        {
            cap *= 2;
            v = realloc(v, cap * sizeof(void *));
        }
        v[n++] = p;
    }
    *out = v;
    return n;
}

static void count_hits(void **v, int step, size_t h, void **holes, size_t *hits, size_t *nulls)
{
    *hits = 0;
    *nulls = 0;
    for (size_t k = 0; k < h; k++)
    {
        void *p = v[step * k];
        if (!p)
            (*nulls)++;
        else if (bsearch(&p, holes, h, sizeof(void *), ptr_cmp))
            (*hits)++;
    }
}

static void test_arena_fill(int size, int step)
{
    size_t limit = (size_t)ARENA_BYTES / size * 2 + 16;
    void **v;
    size_t n = fill_until_null(size, &v, limit);

    printf("\n[arena, %d B blocks, freeing every %dth block]\n", size, step);
    printf("  Filled: %zu blocks, %.1f MiB of data\n", n, (double)n * size / (1024.0 * 1024.0));
    fflush(stdout);
    if (n >= limit)
    {
        printf("  !! NULL was not returned after %zu allocations: the arena exceeds ARENA_BYTES or has no boundary check\n", n);
        for (size_t i = 0; i < n; i++)
            mantfree(v[i]);
        free(v);
        return;
    }

    double fr[REPS], al[REPS];
    size_t h = 0;
    void **holes = malloc((n / step + 1) * sizeof(void *));

    double t0 = now_ns();
    for (size_t i = 0; i + 1 < n; i += step)
    {
        holes[h++] = v[i];
        mantfree(v[i]);
        v[i] = NULL;
    }
    double t1 = now_ns();
    if (h == 0)
    {
        printf("  Too few blocks for the test\n");
        for (size_t i = 0; i < n; i++)
            if (v[i])
                mantfree(v[i]);
        free(v);
        free(holes);
        return;
    }
    fr[0] = (t1 - t0) / h;
    qsort(holes, h, sizeof(void *), ptr_cmp);
    printf("  Freed: %zu blocks\n", h);

    if (step > 1)
    {
        void *big = mantalloc(2 * size);
        printf("  Request for %d B with isolated holes: %s\n", 2 * size,
               big ? "allocated (expected NULL)" : "NULL (as expected)");
        if (big)
            mantfree(big);
    }

    double t2 = now_ns();
    for (size_t k = 0; k < h; k++)
        v[step * k] = mantalloc(size);
    double t3 = now_ns();
    al[0] = (t3 - t2) / h;

    size_t hits, nulls;
    count_hits(v, step, h, holes, &hits, &nulls);
    printf("  Reused holes: %zu out of %zu, NULL: %zu -> %s\n",
           hits, h, nulls, (hits == h && nulls == 0) ? "OK" : "FAIL");

    void *extra = mantalloc(size);
    printf("  Extra allocation with a full arena: %s\n", extra ? "allocated -> FAIL" : "NULL -> OK");
    if (extra)
        mantfree(extra);

    for (int rep = 1; rep < REPS; rep++)
    {
        double a = now_ns();
        for (size_t k = 0; k < h; k++)
            if (v[step * k])
                mantfree(v[step * k]);
        double b = now_ns();
        for (size_t k = 0; k < h; k++)
            v[step * k] = mantalloc(size);
        double c = now_ns();
        fr[rep] = (b - a) / h;
        al[rep] = (c - b) / h;
    }
    count_hits(v, step, h, holes, &hits, &nulls);
    printf("  After %d free/alloc cycles: %zu out of %zu reused, NULL: %zu -> %s\n",
           REPS - 1, hits, h, nulls, (hits == h && nulls == 0) ? "OK" : "FAIL");
    printf("  Timing (median of %d runs, %zu blocks per run): free %.1f ns, alloc %.1f ns\n",
           REPS, h, median(fr, REPS), median(al, REPS));

    for (size_t i = 0; i < n; i++)
        if (v[i])
            mantfree(v[i]);
    free(v);
    free(holes);

    void **v2;
    size_t n2 = fill_until_null(size, &v2, limit);
    printf("  After freeing everything: %zu blocks (previously %zu) -> %s\n", n2, n, n2 == n ? "OK" : "FAIL");
    for (size_t i = 0; i < n2; i++)
        mantfree(v2[i]);
    free(v2);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    double start = now_ns();

    printf("================================================================\n");
    printf("WARNING: The tests take a while to run. This is normal.\n");
    printf("Each measurement is repeated %d times, and the median is used in the table,\n", REPS);
    printf("so a single run already provides stable results. There is no need\n");
    printf("to run the benchmark multiple times. It usually takes between 10 seconds\n");
    printf("and a couple of minutes, or longer on a slow machine. Do not interrupt\n");
    printf("the program until you see \"Done\".\n");
    printf("================================================================\n\n");

    mallopt(M_TRIM_THRESHOLD, 1 << 30);
    mallopt(M_TOP_PAD, 64 << 20);
    pin_cpu();
    printf("Warming up the glibc heap (%d MiB) to prevent page faults in both allocators...\n", GLIBC_WARM_MIB);
    warm_glibc(GLIBC_WARM_MIB);

    section("arena filling (the longest part: the entire arena is filled, followed by free/alloc cycles)");
    test_arena_fill(16, 2);
    test_arena_fill(64, 2);
    test_arena_fill(1024, 2);
    test_arena_fill(8800, 2);
    test_arena_fill(64, 4);

    section("sequential alloc, without free, fresh memory");
    bench_alloc(16, 2000);
    bench_alloc(33, 2000);
    bench_alloc(75, 2000);
    bench_alloc(64, 2000);
    bench_alloc(1024, 1000);
    bench_alloc(8800, 200);

    section("sequential free");
    bench_free(16, 10000);
    bench_free(24, 10000);
    bench_free(64, 10000);
    bench_free(89, 10000);
    bench_free(96, 10000);
    bench_free(1024, 5000);
    bench_free(8800, 1000);

    section("free every other block");
    bench_free_alternate(16, 10000);
    bench_free_alternate(64, 10000);
    bench_free_alternate(1024, 5000);
    bench_free_alternate(8800, 1000);

    section("alloc into freed holes");
    bench_alloc_holes(16, 10000);
    bench_alloc_holes(64, 10000);
    bench_alloc_holes(1024, 5000);
    bench_alloc_holes(8800, 1000);

    section("sequential allocations of different sizes");
    int sizes[10000];
    sizes_cycle(sizes, 10000);
    bench_mixed("16..8800 cycle", sizes, 10000);
    sizes_random(sizes, 10000, 2000);
    bench_mixed("random 1..2000", sizes, 10000);

    section("malloc+free pair");
    bench_pair(16, 1000000);
    bench_pair(64, 1000000);
    bench_pair(1024, 1000000);

    printf("\nDone in %.0f s\n", (now_ns() - start) / 1e9);
    return 0;
}