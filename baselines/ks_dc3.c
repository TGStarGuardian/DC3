/* ks_dc3.c — DC3 in the structure of Kärkkäinen and Sanders (ICALP 2003), written from the
 * paper's description (clean-room; not a copy of the paper's listing). Plain C, uninstrumented.
 * Baseline for time and instruction counts.
 *
 * s[0..n) over 1..K with s[n] = s[n+1] = s[n+2] = 0; SA receives the n positions.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static int leq2(int32_t a1, int32_t a2, int32_t b1, int32_t b2) {
    return a1 < b1 || (a1 == b1 && a2 <= b2);
}
static int leq3(int32_t a1, int32_t a2, int32_t a3, int32_t b1, int32_t b2, int32_t b3) {
    return a1 < b1 || (a1 == b1 && leq2(a2, a3, b2, b3));
}

/* stable sort of a[0..m) into b by key r[a[i]], keys in 0..K */
static void radix_pass(const int32_t *a, int32_t *b, const int32_t *r, int32_t m, int32_t K) {
    int32_t *c = calloc((size_t)K + 1, sizeof(int32_t));
    for (int32_t i = 0; i < m; i++) c[r[a[i]]]++;
    for (int32_t i = 0, sum = 0; i <= K; i++) { int32_t t = c[i]; c[i] = sum; sum += t; }
    for (int32_t i = 0; i < m; i++) b[c[r[a[i]]]++] = a[i];
    free(c);
}

static void dc3(const int32_t *s, int32_t *SA, int32_t n, int32_t K) {
    int32_t n0 = (n + 2) / 3, n1 = (n + 1) / 3, n2 = n / 3, n02 = n0 + n2;
    int32_t *s12 = malloc(sizeof(int32_t) * (n02 + 3));
    int32_t *SA12 = malloc(sizeof(int32_t) * (n02 + 3));
    int32_t *s0 = malloc(sizeof(int32_t) * (n0 ? n0 : 1));
    int32_t *SA0 = malloc(sizeof(int32_t) * (n0 ? n0 : 1));
    s12[n02] = s12[n02 + 1] = s12[n02 + 2] = 0;
    SA12[n02] = SA12[n02 + 1] = SA12[n02 + 2] = 0;

    /* positions i mod 3 != 0; one dummy mod-1 position when n0 > n1 */
    for (int32_t i = 0, j = 0; i < n + (n0 - n1); i++) if (i % 3 != 0) s12[j++] = i;

    /* LSD radix sort of the mod-1/2 triples */
    radix_pass(s12, SA12, s + 2, n02, K);
    radix_pass(SA12, s12, s + 1, n02, K);
    radix_pass(s12, SA12, s, n02, K);

    /* names */
    int32_t name = 0, c0 = -1, c1 = -1, c2 = -1;
    for (int32_t i = 0; i < n02; i++) {
        int32_t p = SA12[i];
        if (s[p] != c0 || s[p + 1] != c1 || s[p + 2] != c2) { name++; c0 = s[p]; c1 = s[p + 1]; c2 = s[p + 2]; }
        if (p % 3 == 1) s12[p / 3] = name; else s12[p / 3 + n0] = name;
    }
    if (name < n02) {
        dc3(s12, SA12, n02, name);
        for (int32_t i = 0; i < n02; i++) s12[SA12[i]] = i + 1;
    } else {
        for (int32_t i = 0; i < n02; i++) SA12[s12[i] - 1] = i;
    }

    /* mod-0 suffixes: by their mod-1 successor's rank, then by first character */
    for (int32_t i = 0, j = 0; i < n02; i++) if (SA12[i] < n0) s0[j++] = 3 * SA12[i];
    radix_pass(s0, SA0, s, n0, K);

    /* merge */
#define GETI() (SA12[t] < n0 ? SA12[t] * 3 + 1 : (SA12[t] - n0) * 3 + 2)
    for (int32_t p = 0, t = n0 - n1, k = 0; k < n; k++) {
        int32_t i = GETI();
        int32_t j = SA0[p];
        int less = SA12[t] < n0
            ? leq2(s[i], s12[SA12[t] + n0], s[j], s12[j / 3])
            : leq3(s[i], s[i + 1], s12[SA12[t] - n0 + 1], s[j], s[j + 1], s12[j / 3 + n0]);
        if (less) {
            SA[k] = i; t++;
            if (t == n02) for (k++; p < n0; p++, k++) SA[k] = SA0[p];
        } else {
            SA[k] = j; p++;
            if (p == n0) for (k++; t < n02; t++, k++) SA[k] = GETI();
        }
    }
#undef GETI
    free(s12); free(SA12); free(s0); free(SA0);
}

void ks_dc3_build(const uint8_t *text, int32_t *SA, int32_t n) {
    if (n <= 0) return;
    if (n == 1) { SA[0] = 0; return; }
    int32_t *s = malloc(sizeof(int32_t) * ((size_t)n + 3));
    for (int32_t i = 0; i < n; i++) s[i] = (int32_t)text[i] + 1;
    s[n] = s[n + 1] = s[n + 2] = 0;
    dc3(s, SA, n, 256);
    free(s);
}
