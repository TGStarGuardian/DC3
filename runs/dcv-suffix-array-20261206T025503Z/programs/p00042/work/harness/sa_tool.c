#define _POSIX_C_SOURCE 200809L
/* sa_tool — FROZEN harness around sa_build().
 *
 *   sa_tool rand SEED COUNT MAXN     random texts of many shapes, each checked against libsais
 *   sa_tool check FILE [BYTES]       one file (optionally its first BYTES), checked against libsais
 *   sa_tool ops FILE [BYTES]         operation counts as JSON (needs a -DCOUNT_OPS build)
 *   sa_tool time FILE REPS [BYTES]   wall-clock seconds of sa_build, min and median over REPS
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/sa.h"
#include "libsais.h"

static uint8_t *read_file(const char *path, int64_t limit, int32_t *n_out) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    int64_t n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (limit > 0 && n > limit) n = limit;
    if (n >= INT32_MAX) { fprintf(stderr, "file too large\n"); exit(2); }
    uint8_t *t = malloc(n ? n : 1);
    if (n && fread(t, 1, n, f) != (size_t)n) { perror("read"); exit(2); }
    fclose(f);
    *n_out = (int32_t)n;
    return t;
}

static int check(const uint8_t *t, int32_t n, const char *what) {
    int32_t *a = malloc(sizeof(int32_t) * (n ? n : 1));
    int32_t *b = malloc(sizeof(int32_t) * (n ? n : 1));
    for (int32_t i = 0; i < n; i++) a[i] = -1;
    sa_build(t, a, n);
    if (n && libsais(t, b, n, 0, NULL) != 0) { fprintf(stderr, "libsais failed\n"); exit(2); }
    for (int32_t i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            printf("MISMATCH %s n=%d at SA[%d]: got %d, expected %d\n", what, n, i, a[i], b[i]);
            free(a); free(b);
            return 1;
        }
    }
    free(a); free(b);
    return 0;
}

static uint64_t rng = 88172645463325252ull;
static uint64_t next(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

static void gen(uint8_t *t, int32_t n, int shape) {
    int sigma = 1 + (int)(next() % 256);
    switch (shape) {
    case 0: for (int32_t i = 0; i < n; i++) t[i] = (uint8_t)(next() % sigma); break;           /* uniform */
    case 1: for (int32_t i = 0; i < n; i++) t[i] = (uint8_t)('a' + next() % 2); break;          /* binary */
    case 2: memset(t, 'a', n); break;                                                         /* unary */
    case 3: {                                                                                 /* periodic */
        int32_t p = 1 + (int32_t)(next() % 17);
        for (int32_t i = 0; i < n; i++) t[i] = (uint8_t)(i < p ? next() % 4 : t[i - p]);
        break; }
    case 4: {                                                                                 /* Fibonacci word */
        for (int32_t i = 0; i < n; i++) {
            double phi = 1.6180339887498949;
            int64_t x = (int64_t)((i + 2) / phi) - (int64_t)((i + 1) / phi);
            t[i] = x ? 'b' : 'a';
        }
        break; }
    case 5: {                                                                                 /* noisy repeats */
        int32_t p = 1 + (int32_t)(next() % 64);
        for (int32_t i = 0; i < n; i++)
            t[i] = (uint8_t)(i < p || next() % 50 == 0 ? next() % 4 : t[i - p]);
        break; }
    default: for (int32_t i = 0; i < n; i++) t[i] = (uint8_t)(next() % 256); break;
    }
}

static double now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static int cmpd(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: see source\n"); return 2; }
    const char *mode = argv[1];
    if (!strcmp(mode, "rand")) {
        rng ^= strtoull(argv[2], 0, 10) * 0x9E3779B97F4A7C15ull;
        int count = atoi(argv[3]);
        int32_t maxn = atoi(argv[4]);
        uint8_t *t = malloc(maxn + 1);
        for (int k = 0; k < count; k++) {
            int32_t n = (int32_t)(next() % (uint64_t)(maxn + 1));
            if (k < 64) n = k;                    /* all tiny lengths first */
            int shape = (int)(next() % 7);
            gen(t, n, shape);
            char what[64];
            snprintf(what, sizeof what, "rand#%d(shape %d)", k, shape);
            if (check(t, n, what)) return 1;
        }
        free(t);
        printf("ok %d random texts\n", count);
        return 0;
    }
    int32_t n;
    int64_t limit = 0;
    if (!strcmp(mode, "check")) {
        if (argc > 3) limit = atoll(argv[3]);
        uint8_t *t = read_file(argv[2], limit, &n);
        int bad = check(t, n, argv[2]);
        free(t);
        if (bad) return 1;
        printf("ok %s n=%d\n", argv[2], n);
        return 0;
    }
#ifdef COUNT_OPS
    if (!strcmp(mode, "ops")) {
        if (argc > 3) limit = atoll(argv[3]);
        uint8_t *t = read_file(argv[2], limit, &n);
        int32_t *sa = malloc(sizeof(int32_t) * (n ? n : 1));
        memset(&sa_stats, 0, sizeof sa_stats);
        extern int sa_cs_on;
        extern uint64_t sa_cs_touches, sa_cs_misses;
        void sa_cs_reset(void);
        sa_cs_on = getenv("SA_CACHESIM") != NULL;
        sa_cs_reset();
        sa_build(t, sa, n);
        uint64_t total = 0;
        for (int k = 0; k < SA_NKERNELS; k++) total += sa_stats.ops[k];
        extern uint64_t sa_ops_ld, sa_ops_st;
        printf("{\"n\": %d, \"ops\": %llu, \"loads\": %llu, \"stores\": %llu, \"kernel_ops\": %llu,"
               " \"peak_bytes\": %llu, \"max_depth\": %d, \"top_v\": %d, \"cache_misses\": %llu, \"kernels\": {",
               n, (unsigned long long)(sa_ops_ld + sa_ops_st), (unsigned long long)sa_ops_ld,
               (unsigned long long)sa_ops_st, (unsigned long long)total,
               (unsigned long long)sa_stats.peak_bytes, sa_stats.max_depth, sa_stats.top_v,
               (unsigned long long)(sa_cs_on ? sa_cs_misses : 0));
        for (int k = 0; k < SA_NKERNELS; k++)
            printf("%s\"%s\": {\"ops\": %llu, \"calls\": %llu, \"violations\": %llu, \"worst_ratio\": %.6f,"
                   " \"unclaimed\": %d}", k ? ", " : "", sa_kernel_names[k],
                   (unsigned long long)sa_stats.ops[k], (unsigned long long)sa_stats.calls[k],
                   (unsigned long long)sa_stats.violations[k], sa_stats.worst_ratio[k], sa_stats.unclaimed[k]);
        printf("}}\n");
        free(sa); free(t);
        return 0;
    }
#endif
    if (!strcmp(mode, "time")) {
        int reps = atoi(argv[3]);
        if (argc > 4) limit = atoll(argv[4]);
        uint8_t *t = read_file(argv[2], limit, &n);
        int32_t *sa = malloc(sizeof(int32_t) * (n ? n : 1));
        double *s = malloc(sizeof(double) * reps);
        for (int r = 0; r < reps; r++) { double t0 = now(); sa_build(t, sa, n); s[r] = now() - t0; }
        qsort(s, reps, sizeof(double), cmpd);
        printf("{\"n\": %d, \"min_s\": %.6f, \"median_s\": %.6f}\n", n, s[0], s[reps / 2]);
        free(s); free(sa); free(t);
        return 0;
    }
    fprintf(stderr, "unknown mode %s\n", mode);
    return 2;
}
