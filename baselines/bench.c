/* bench — wall-clock timing of every suffix sorter on one file.
 *   bench list
 *   bench time ALGO FILE REPS [BYTES]   -> JSON: min and median seconds (after one warm-up)
 *   bench check ALGO FILE [BYTES]       -> exit 0 if ALGO agrees with libsais
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "libsais.h"
#include "divsufsort.h"
#include "dcv_table.h"

void ks_dc3_build(const uint8_t *, int32_t *, int32_t);
static void run_libsais(const uint8_t *t, int32_t *sa, int32_t n) { if (libsais(t, sa, n, 0, NULL)) abort(); }
static void run_divsufsort(const uint8_t *t, int32_t *sa, int32_t n) { if (divsufsort(t, sa, n)) abort(); }

typedef struct { const char *name; void (*fn)(const uint8_t *, int32_t *, int32_t); } algo_t;
static const algo_t ALGOS[] = {{"libsais", run_libsais}, {"divsufsort", run_divsufsort},
                               {"ks_dc3", ks_dc3_build}, DCV_TABLE {NULL, NULL}};

static double now(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

static uint8_t *read_file(const char *path, long limit, int32_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); long m = ftell(f); fseek(f, 0, SEEK_SET);
    if (limit > 0 && m > limit) m = limit;
    uint8_t *t = malloc(m ? m : 1);
    if (m && fread(t, 1, m, f) != (size_t)m) exit(2);
    fclose(f); *n = (int32_t)m; return t;
}

int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "list")) { for (const algo_t *a = ALGOS; a->name; a++) puts(a->name); return 0; }
    if (argc < 4) { fprintf(stderr, "usage: bench list | time ALGO FILE REPS [BYTES] | check ALGO FILE [BYTES]\n"); return 2; }
    const algo_t *a = ALGOS;
    while (a->name && strcmp(a->name, argv[2])) a++;
    if (!a->name) { fprintf(stderr, "unknown algorithm %s\n", argv[2]); return 2; }
    int timing = !strcmp(argv[1], "time");
    long limit = argc > (timing ? 5 : 4) ? atol(argv[timing ? 5 : 4]) : 0;
    int32_t n; uint8_t *t = read_file(argv[3], limit, &n);
    int32_t *sa = malloc(sizeof(int32_t) * (n ? n : 1));
    if (!timing) {
        int32_t *ref = malloc(sizeof(int32_t) * (n ? n : 1));
        a->fn(t, sa, n); run_libsais(t, ref, n);
        for (int32_t i = 0; i < n; i++) if (sa[i] != ref[i]) { printf("MISMATCH at %d\n", i); return 1; }
        printf("ok\n"); return 0;
    }
    int reps = atoi(argv[4]);
    double *s = malloc(sizeof(double) * reps);
    a->fn(t, sa, n);                                   /* warm-up */
    for (int r = 0; r < reps; r++) { double t0 = now(); a->fn(t, sa, n); s[r] = now() - t0; }
    qsort(s, reps, sizeof(double), cmpd);
    printf("{\"algo\": \"%s\", \"n\": %d, \"reps\": %d, \"min_s\": %.6f, \"median_s\": %.6f}\n",
           a->name, n, reps, s[0], s[reps / 2]);
    return 0;
}
