/* sa.c — suffix array construction by the difference-cover algorithm DC-v
 * (Kärkkäinen, Sanders and Burkhardt; DC3 is the case v = 3).
 *
 * Code outside the EVOLVE-BLOCKs is the frozen skeleton: sample -> sort sample -> name ->
 * recurse if names repeat -> sort each residue class -> merge. The kernels inside the blocks
 * may change; their signatures may not. Rules for code inside blocks: background/RULES.md.
 *
 * Conventions
 *   T      text over the integer alphabet 1..K; T[n..n+PAD) are 0 (end of text, smallest).
 *   v      the period, one of 3, 7, 13; D the difference cover modulo v.
 *   sample positions i with i mod v in D and 0 <= i <= last[b] for their block b, where
 *          last[b] = the smallest position of residue D[b] that is >= n - v + 1. The v-tuple
 *          T[i..i+v) of last[b] is the only one in its block that contains a 0.
 *   R      reduced string: block b (residue D[b]) lists the names of its sample positions in
 *          increasing order; R index of sample position i is off[blk[i mod v]] + i / v.
 *   rank   indexed by R index; rank 1..nR orders the sample suffixes.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "sa.h"
#include "opcount.h"

#define MAXV 13
#define PAD 16

#ifdef COUNT_OPS
uint64_t sa_ops_ld, sa_ops_st;
#endif
sa_stats_t sa_stats;
const char *const sa_kernel_names[SA_NKERNELS] = {"sort_sample", "name_sample", "sort_class", "merge"};

typedef struct {
    const int32_t *T;
    int32_t n, K;
    int v, nd;
    int32_t D[MAXV];          /* difference cover, increasing */
    int32_t blk[MAXV];        /* blk[r] = b if D[b] == r, else -1 */
    int32_t dr[MAXV];         /* dr[r] = least l >= 0 with (r + l) mod v in D */
    int32_t dl[MAXV * MAXV];  /* dl[r*v+s] = least l >= 0 with (r+l) mod v and (s+l) mod v in D */
    int32_t off[MAXV + 1];    /* start of block b in R; off[nd] = nR */
    int32_t last[MAXV];       /* last sample position of block b */
    int32_t nR;
} dc_t;

/* ---- memory: every allocation goes through here (peak memory is a pass/fail limit) ---- */
typedef struct { uint64_t bytes; } sa_hdr_t;
static void *sa_alloc(int64_t count, int64_t elem_size) {
    uint64_t bytes = (uint64_t)(count > 0 ? count : 1) * (uint64_t)elem_size;
    sa_hdr_t *h = (sa_hdr_t *)malloc(sizeof(sa_hdr_t) + bytes);
    if (!h) abort();
    h->bytes = bytes;
    sa_stats.cur_bytes += bytes;
    if (sa_stats.cur_bytes > sa_stats.peak_bytes) sa_stats.peak_bytes = sa_stats.cur_bytes;
    return (void *)(h + 1);
}
static void sa_free(void *p) {
    if (!p) return;
    sa_hdr_t *h = (sa_hdr_t *)p - 1;
    sa_stats.cur_bytes -= h->bytes;
    free(h);
}

/* R index of sample position i (frozen helper, counted) */
static inline int32_t ridx(const dc_t *dc, int32_t i) {
    return LD(dc->off, LD(dc->blk, i % dc->v)) + i / dc->v;
}
/* sample position of R index k (frozen helper, counted) */
static inline int32_t rpos(const dc_t *dc, int32_t k) {
    int b = dc->nd - 1;
    while (LD(dc->off, b) > k) b--;
    return LD(dc->D, b) + dc->v * (k - LD(dc->off, b));
}

/* ============================== kernels ============================== */


/* Period for this level of recursion: 3, 7 or 13 (anything else means 3). */
static int choose_v(int32_t n, int32_t K, int depth) {
/* EVOLVE-BLOCK-START choose_v */
    (void)n; (void)K; (void)depth;
    return 3;
/* EVOLVE-BLOCK-END */
}

/* Whether to solve this level with base_case (honoured only for n <= 256). */
static int use_base_case(int32_t n, int32_t K, int depth) {
/* EVOLVE-BLOCK-START use_base_case */
    (void)K; (void)depth;
    return n <= 16;
/* EVOLVE-BLOCK-END */
}

/* Suffix array of a short text T[0..n) (alphabet 1..K, T[n..n+PAD) = 0). */
static void base_case(const int32_t *T, int32_t n, int32_t K, int32_t *SA) {
/* EVOLVE-BLOCK-START base_case */
    (void)K;
    /* insertion sort of suffixes, compared character by character */
    for (int32_t i = 0; i < n; i++) {
        int32_t x = i;
        int32_t j = i;
        while (j > 0) {
            int32_t y = LD(SA, j - 1);
            int32_t a = 0, b = 0, t = 0;
            for (;;) {
                a = LD(T, x + t);
                b = LD(T, y + t);
                if (a != b || a == 0) break;
                t++;
            }
            if (a < b) { ST(SA, j, y); j--; } else break;
        }
        ST(SA, j, x);
    }
/* EVOLVE-BLOCK-END */
}

/* Sort all nR sample positions by their v-tuples T[i..i+v). On return S[0..nR) holds the
 * positions in tuple order (ties in any order). tmp has room for nR entries. */
static void sort_sample(const dc_t *dc, int32_t *S, int32_t *tmp) {
/* EVOLVE-BLOCK-START sort_sample */
    const int32_t *T = dc->T;
    int32_t nR = dc->nR, K = dc->K, v = dc->v;
    if (v == 3) {
        /* DC3: LSD radix sort on packed digits. w characters form one digit while
         * (K+1)^w <= nR; P = ceil(3/w) passes, pass 0 takes the low g0 characters.
         * All P histograms are counted in one sliding-window sweep over the text (one load
         * per text character), pass 0 enumerates the sample positions directly (no init of
         * S), and the pass parity makes the last pass land in S (no copy back). */
        int32_t K1 = K + 1;
        int32_t w = 1, B = K1;
        while (w < 3 && B <= nR / K1) { B *= K1; w++; }
        int32_t P = (3 + w - 1) / w;
        int32_t g0 = 3 - (P - 1) * w;
        int32_t B0 = 1;
        for (int32_t t = 0; t < g0; t++) B0 *= K1;
        int32_t tot = B0 + (P - 1) * B;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* histogram sweep: window (c0, c1, c2) = T[i..i+3) */
        {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2);
            int32_t rho = 0;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                int32_t hi = 3, base = 0;
                for (int32_t p = 0; p < P; p++) {
                    int32_t g = p == 0 ? g0 : w, lo = hi - g, x = 0;
                    for (int32_t l = lo; l < hi; l++) x = x * K1 + (l == 0 ? c0 : l == 1 ? c1 : c2);
                    x += base;
                    ST(cnt, x, LD(cnt, x) + 1);
                    base += p == 0 ? B0 : B;
                    hi = lo;
                }
            }
        }
        {   /* exclusive prefix sums, each pass's range separately */
            int32_t base = 0;
            for (int32_t p = 0; p < P; p++) {
                int32_t Bg = p == 0 ? B0 : B, sum = 0;
                for (int32_t c = 0; c < Bg; c++) { int32_t t = LD(cnt, base + c); ST(cnt, base + c, sum); sum += t; }
                base += Bg;
            }
        }
        int32_t *dst = (P & 1) ? S : tmp, *src = (P & 1) ? tmp : S;
        /* pass 0: characters [3 - g0, 3), straight from the sample positions */
        if (g0 == 1) {
            for (int32_t i = 1; i <= last0; i += 3) {
                int32_t c = LD(T, i + 2), p = LD(cnt, c);
                ST(cnt, c, p + 1); ST(dst, p, i);
            }
            for (int32_t i = 2; i <= last1; i += 3) {
                int32_t c = LD(T, i + 2), p = LD(cnt, c);
                ST(cnt, c, p + 1); ST(dst, p, i);
            }
        } else {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2);
            int32_t rho = 0;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                int32_t x = 0;
                for (int32_t l = 3 - g0; l < 3; l++) x = x * K1 + (l == 0 ? c0 : l == 1 ? c1 : c2);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1); ST(dst, p, i);
            }
        }
        {
            int32_t hi = 3 - g0, base = B0;
            for (int32_t p = 1; p < P; p++) {
                int32_t *t = src; src = dst; dst = t;
                int32_t lo = hi - w;
                for (int32_t q = 0; q < nR; q++) {
                    int32_t i = LD(src, q), x = 0;
                    for (int32_t l = lo; l < hi; l++) x = x * K1 + LD(T, i + l);
                    x += base;
                    int32_t y = LD(cnt, x);
                    ST(cnt, x, y + 1); ST(dst, y, i);
                }
                base += B; hi = lo;
            }
        }
        sa_free(cnt);
        return;
    }
    int32_t k = 0;
    for (int b = 0; b < dc->nd; b++) {
        int32_t last = LD(dc->last, b);
        for (int32_t i = LD(dc->D, b); i <= last; i += v) { ST(S, k, i); k++; }
    }
    int32_t *cnt = sa_alloc(K + 1, sizeof(int32_t));
    int32_t *src = S, *dst = tmp;
    for (int32_t l = v - 1; l >= 0; l--) {               /* LSD radix sort, one pass per character */
        for (int32_t c = 0; c <= K; c++) ST(cnt, c, 0);
        for (int32_t q = 0; q < nR; q++) {
            int32_t c = LD(T, LD(src, q) + l);
            ST(cnt, c, LD(cnt, c) + 1);
        }
        int32_t sum = 0;
        for (int32_t c = 0; c <= K; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(src, q);
            int32_t c = LD(T, i + l);
            int32_t p = LD(cnt, c);
            ST(cnt, c, p + 1);
            ST(dst, p, i);
        }
        int32_t *t = src; src = dst; dst = t;
    }
    if (src != S) for (int32_t q = 0; q < nR; q++) ST(S, q, LD(src, q));
    sa_free(cnt);
/* EVOLVE-BLOCK-END */
}

/* Claimed upper bound on the operations of one sort_sample call (SA_NO_CLAIM if none). */
static double bound_sort_sample(const dc_t *dc) {
/* EVOLVE-BLOCK-START bound_sort_sample */
    double nR = dc->nR, K = dc->K, v = dc->v;
    if (dc->v == 3) {
        /* sweep and pass-0 window: <= n + 4 text loads each (sample positions are <= n + 1);
         * per sample position 2 ops per histogram; per count bucket 1 init + 2 prefix ops;
         * pass 0: 4 ops per position (g0 = 1) or 3 + window; later passes 4 + w each. */
        double K1 = K + 1.0, w = 1, B = K1;
        while (w < 3 && B * K1 <= nR) { B *= K1; w++; }
        double P = 1;
        while (P * w < 3) P++;
        double g0 = 3 - (P - 1) * w, B0 = 1;
        for (double t = 0; t < g0; t++) B0 *= K1;
        double sweep = dc->n + 4.0;
        double pass0 = g0 == 1 ? 4.0 * nR : sweep + 3.0 * nR;
        return 2.0 + sweep + 2.0 * P * nR + 3.0 * (B0 + (P - 1) * B) + pass0
             + (P - 1) * (4.0 + w) * nR;
    }
    return 3.0 * nR + 2.0 * dc->nd + v * (9.0 * nR + 3.0 * (K + 1.0)) + 2.0 * nR;
/* EVOLVE-BLOCK-END */
}

/* Given S (sample positions in tuple order), write into R[ridx(i)] the name of each sample
 * position i: 1 + the number of distinct tuples smaller than its tuple. Return the number of
 * distinct names. */
static int32_t name_sample(const dc_t *dc, const int32_t *S, int32_t *R) {
/* EVOLVE-BLOCK-START name_sample */
    const int32_t *T = dc->T;
    int32_t nR = dc->nR, v = dc->v;
    int32_t name = 0, prev = -1;
    for (int32_t q = 0; q < nR; q++) {
        int32_t i = LD(S, q);
        int diff = (prev < 0);
        for (int32_t l = 0; l < v && !diff; l++) diff = LD(T, i + l) != LD(T, prev + l);
        if (diff) name++;
        ST(R, ridx(dc, i), name);
        prev = i;
    }
    return name;
/* EVOLVE-BLOCK-END */
}

static double bound_name_sample(const dc_t *dc) {
/* EVOLVE-BLOCK-START bound_name_sample */
    double nR = dc->nR, v = dc->v;
    return nR * (1.0 + 2.0 * v + 3.0);
/* EVOLVE-BLOCK-END */
}

/* Sort the positions i of residue r (0 <= i < n, i mod v == r) by the key
 * (T[i..i+d), rank of sample position i+d), d = dr[r]; a suffix shorter than d needs no rank.
 * S holds all sample positions in rank order, rank[k] the rank (1..nR) of R index k.
 * Write the sorted positions to out and return how many there are. tmp has room for
 * that many entries. */
static int32_t sort_class(const dc_t *dc, int r, const int32_t *S, const int32_t *rank,
                          int32_t *out, int32_t *tmp) {
/* EVOLVE-BLOCK-START sort_class */
    (void)rank;
    const int32_t *T = dc->T;
    int32_t n = dc->n, v = dc->v, nR = dc->nR, K = dc->K;
    int32_t d = LD(dc->dr, r);
    int32_t s = (r + d) % v;
    int32_t last = LD(dc->last, LD(dc->blk, s));
    int32_t m = 0;
    if (d == 1) {
        /* One character, then the rank of i+1: bucket the class by T[i] with counts taken
         * straight from the text, then fill each bucket in the rank order of i+1 by scanning
         * S once (suffixes without a sample successor go first in their bucket). No staging
         * list, no second pass, no copy back. */
        int32_t *cnt = sa_alloc(K + 1, sizeof(int32_t));
        for (int32_t c = 0; c <= K; c++) ST(cnt, c, 0);
        for (int32_t i = r; i < n; i += v) { int32_t c = LD(T, i); ST(cnt, c, LD(cnt, c) + 1); m++; }
        int32_t sum = 0;
        for (int32_t c = 0; c <= K; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        for (int32_t i = r; i < n; i += v) if (i + 1 > last) {
            int32_t c = LD(T, i), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(out, p, i);
        }
        for (int32_t q = 0; q < nR; q++) {
            int32_t j = LD(S, q);
            if (j % v == s && j - 1 < n && j - 1 >= 0) {
                int32_t i = j - 1, c = LD(T, i), p = LD(cnt, c);
                ST(cnt, c, p + 1); ST(out, p, i);
            }
        }
        sa_free(cnt);
        return m;
    }
    /* suffixes shorter than d: their first d characters decide, so they go first */
    for (int32_t i = r; i < n; i += v) if (i + d > last) { ST(out, m, i); m++; }
    /* the rest in the rank order of i + d */
    for (int32_t q = 0; q < nR; q++) {
        int32_t j = LD(S, q);
        if (j % v == s && j - d < n && j - d >= 0) { ST(out, m, j - d); m++; }
    }
    if (d == 0) return m;
    int32_t *cnt = sa_alloc(K + 1, sizeof(int32_t));
    int32_t *src = out, *dst = tmp;
    for (int32_t l = d - 1; l >= 0; l--) {
        for (int32_t c = 0; c <= K; c++) ST(cnt, c, 0);
        for (int32_t q = 0; q < m; q++) { int32_t c = LD(T, LD(src, q) + l); ST(cnt, c, LD(cnt, c) + 1); }
        int32_t sum = 0;
        for (int32_t c = 0; c <= K; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        for (int32_t q = 0; q < m; q++) {
            int32_t i = LD(src, q);
            int32_t c = LD(T, i + l);
            int32_t p = LD(cnt, c);
            ST(cnt, c, p + 1);
            ST(dst, p, i);
        }
        int32_t *t = src; src = dst; dst = t;
    }
    if (src != out) for (int32_t q = 0; q < m; q++) ST(out, q, LD(src, q));
    sa_free(cnt);
    return m;
/* EVOLVE-BLOCK-END */
}

static double bound_sort_class(const dc_t *dc, int r) {
/* EVOLVE-BLOCK-START bound_sort_class */
    double v = dc->v, nR = dc->nR, K = dc->K;
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
    /* d = 1: 3 setup loads, 3 per count bucket (init + prefix), 3 per class member for the
     * text histogram, 1 per sample entry scanned, 4 per member placed. */
    if (dc->dr[r] == 1) return 3.0 + 3.0 * (K + 1.0) + 7.0 * m + nR;
    return 4.0 + 2.0 * m + 2.0 * nR + d * (9.0 * m + 3.0 * (K + 1.0)) + 2.0 * m;
/* EVOLVE-BLOCK-END */
}

/* Merge the v sorted residue classes into SA[0..n). lists[r] has cnt[r] positions of residue r.
 * Two suffixes i, j compare by (T[i..i+l), rank of i+l) against (T[j..j+l), rank of j+l) with
 * l = dl[(i mod v)*v + (j mod v)]; the rank is needed only if the characters tie. */
static void merge_classes(const dc_t *dc, int32_t *const *lists, const int32_t *cnt,
                          const int32_t *rank, int32_t *SA) {
/* EVOLVE-BLOCK-START merge */
    const int32_t *T = dc->T;
    int32_t n = dc->n, v = dc->v;
    if (v == 3) {
        /* DC3 tournament with lazily loaded keys. Classes 1 and 2 are both in the sample, so
         * they compare by their own ranks alone (l = 0); the winner then meets class 0, whose
         * comparison loads characters first and ranks only on a tie. Every key of a head is
         * loaded at most once (cached until the head advances; -1 = not loaded yet). */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        const int32_t *L0 = LD(lists, 0), *L1 = LD(lists, 1), *L2 = LD(lists, 2);
        int32_t m0 = LD(cnt, 0), m1 = LD(cnt, 1), m2 = LD(cnt, 2);
        int32_t p0 = 0, p1 = 0, p2 = 0;
        int32_t i0 = 0, a0 = -1, a1 = -1, r1 = -1, r2 = -1;   /* class 0 head and its keys */
        int32_t i1 = 0, q1 = -1, b0 = -1, s1 = -1;            /* class 1 head */
        int32_t i2 = 0, q2 = -1, c0 = -1, c1 = -1, u2 = -1;   /* class 2 head */
        if (m0 > 0) i0 = LD(L0, 0);
        if (m1 > 0) i1 = LD(L1, 0);
        if (m2 > 0) i2 = LD(L2, 0);
        for (int32_t k = 0; k < n; k++) {
            int sb = 0;                                 /* smaller sample head: 1, 2 or none */
            if (p1 < m1 && p2 < m2) {
                if (q1 < 0) q1 = LD(rank, o0 + i1 / 3);
                if (q2 < 0) q2 = LD(rank, o1 + i2 / 3);
                sb = q1 < q2 ? 1 : 2;
            } else if (p1 < m1) sb = 1;
            else if (p2 < m2) sb = 2;
            int best = sb;
            if (p0 < m0) {
                if (sb == 0) best = 0;
                else {
                    if (a0 < 0) a0 = LD(T, i0);
                    if (sb == 1) {
                        if (b0 < 0) b0 = LD(T, i1);
                        if (a0 != b0) best = a0 < b0 ? 0 : 1;
                        else {
                            if (r1 < 0) r1 = LD(rank, o0 + (i0 + 1) / 3);
                            if (s1 < 0) s1 = LD(rank, o1 + (i1 + 1) / 3);
                            best = r1 < s1 ? 0 : 1;
                        }
                    } else {
                        if (c0 < 0) c0 = LD(T, i2);
                        if (a0 != c0) best = a0 < c0 ? 0 : 2;
                        else {
                            if (a1 < 0) a1 = LD(T, i0 + 1);
                            if (c1 < 0) c1 = LD(T, i2 + 1);
                            if (a1 != c1) best = a1 < c1 ? 0 : 2;
                            else {
                                if (r2 < 0) r2 = LD(rank, o1 + (i0 + 2) / 3);
                                if (u2 < 0) u2 = LD(rank, o0 + (i2 + 2) / 3);
                                best = r2 < u2 ? 0 : 2;
                            }
                        }
                    }
                }
            }
            if (best == 0) {
                ST(SA, k, i0); p0++;
                a0 = a1 = r1 = r2 = -1;
                if (p0 < m0) i0 = LD(L0, p0);
            } else if (best == 1) {
                ST(SA, k, i1); p1++;
                q1 = b0 = s1 = -1;
                if (p1 < m1) i1 = LD(L1, p1);
            } else {
                ST(SA, k, i2); p2++;
                q2 = c0 = c1 = u2 = -1;
                if (p2 < m2) i2 = LD(L2, p2);
            }
        }
        return;
    }
    int32_t *pos = sa_alloc(v, sizeof(int32_t));
    for (int32_t r = 0; r < v; r++) ST(pos, r, 0);
    for (int32_t k = 0; k < n; k++) {
        int32_t best = -1, bi = 0;
        for (int32_t r = 0; r < v; r++) {
            int32_t p = LD(pos, r);
            if (p >= LD(cnt, r)) continue;
            int32_t i = LD(LD(lists, r), p);
            if (best < 0) { best = r; bi = i; continue; }
            int32_t l = LD(dc->dl, r * v + best);
            int less = 0, t = 0;
            for (; t < l; t++) {
                int32_t a = LD(T, i + t), b = LD(T, bi + t);
                if (a != b) { less = a < b; break; }
            }
            if (t == l) less = LD(rank, ridx(dc, i + l)) < LD(rank, ridx(dc, bi + l));
            if (less) { best = r; bi = i; }
        }
        ST(SA, k, bi);
        ST(pos, best, LD(pos, best) + 1);
    }
    sa_free(pos);
/* EVOLVE-BLOCK-END */
}

static double bound_merge(const dc_t *dc) {
/* EVOLVE-BLOCK-START bound_merge */
    double n = dc->n, v = dc->v;
    /* DC3: 8 setup loads; per output 1 store + 1 list load + keys loaded at most once:
     * class 0 <= 4 (T[i], T[i+1], 2 ranks), class 1 <= 3, class 2 <= 4. With
     * m0 <= (n+2)/3, m1 <= (n+1)/3, m2 <= n/3: 8 + 6 m0 + 5 m1 + 6 m2. */
    if (dc->v == 3) return 8.0 + (6.0 * (n + 2.0) + 5.0 * (n + 1.0) + 6.0 * n) / 3.0;
    return 2.0 * v + n * (3.0 + v * (3.0 + 1.0 + 2.0 * v + 6.0));
/* EVOLVE-BLOCK-END */
}

/* EVOLVE-BLOCK-START helpers */
/* (new static helper functions may go here) */
/* EVOLVE-BLOCK-END */

/* ============================== skeleton (frozen) ============================== */

static const int32_t COVER3[] = {1, 2}, COVER7[] = {1, 2, 4}, COVER13[] = {1, 2, 4, 10};

#ifdef COUNT_OPS
static void record(int k, uint64_t ops, double bound) {
    sa_stats.ops[k] += ops;
    sa_stats.calls[k]++;
    if (bound >= SA_NO_CLAIM) { sa_stats.unclaimed[k] = 1; return; }
    double ratio = bound > 0 ? (double)ops / bound : (ops ? 1e9 : 0);
    if (ratio > sa_stats.worst_ratio[k]) sa_stats.worst_ratio[k] = ratio;
    if ((double)ops > bound) sa_stats.violations[k]++;
}
#define KCALL(k, call, bound) do { uint64_t b_ = OPS_NOW(); call; uint64_t o_ = OPS_NOW() - b_; \
    double bd_ = (bound); record(k, o_, bd_); } while (0)
#else
#define KCALL(k, call, bound) do { call; } while (0)
#endif

static void setup(dc_t *dc, const int32_t *T, int32_t n, int32_t K, int v) {
    const int32_t *cover = v == 13 ? COVER13 : v == 7 ? COVER7 : COVER3;
    dc->T = T; dc->n = n; dc->K = K; dc->v = v;
    dc->nd = v == 13 ? 4 : v == 7 ? 3 : 2;
    for (int r = 0; r < v; r++) ST(dc->blk, r, -1);
    for (int b = 0; b < dc->nd; b++) { ST(dc->D, b, LD(cover, b)); ST(dc->blk, LD(cover, b), b); }
    for (int r = 0; r < v; r++) {
        int l = 0;
        while (LD(dc->blk, (r + l) % v) < 0) l++;
        ST(dc->dr, r, l);
        for (int s = 0; s < v; s++) {
            int m = 0;
            while (LD(dc->blk, (r + m) % v) < 0 || LD(dc->blk, (s + m) % v) < 0) m++;
            ST(dc->dl, r * v + s, m);
        }
    }
    int32_t lo = n - v + 1 > 0 ? n - v + 1 : 0, total = 0;
    for (int b = 0; b < dc->nd; b++) {
        int32_t d = LD(dc->D, b);
        int32_t lastb = lo + (((d - lo) % v) + v) % v;
        ST(dc->last, b, lastb);
        ST(dc->off, b, total);
        total += lastb / v + 1;      /* positions d, d+v, ..., lastb */
    }
    ST(dc->off, dc->nd, total);
    dc->nR = total;
}

static void dcv(const int32_t *T, int32_t n, int32_t K, int32_t *SA, int depth) {
    if (depth > sa_stats.max_depth) sa_stats.max_depth = depth;
    if (n <= 0) return;
    if (n == 1) { ST(SA, 0, 0); return; }
    if (n <= 256 && use_base_case(n, K, depth)) { base_case(T, n, K, SA); return; }
    int v = choose_v(n, K, depth);
    if (v != 3 && v != 7 && v != 13) v = 3;
    if (depth == 0) sa_stats.top_v = v;
    dc_t dc;
    setup(&dc, T, n, K, v);
    int32_t nR = dc.nR;

    int32_t *S = sa_alloc(nR, sizeof(int32_t));
    int32_t *R = sa_alloc((int64_t)nR + PAD, sizeof(int32_t));
    {
        int32_t *tmp = sa_alloc(nR, sizeof(int32_t));
        KCALL(0, sort_sample(&dc, S, tmp), bound_sort_sample(&dc));
        sa_free(tmp);
    }
    int32_t names = 0;
    KCALL(1, names = name_sample(&dc, S, R), bound_name_sample(&dc));
    for (int32_t k = nR; k < nR + PAD; k++) ST(R, k, 0);
    if (names < nR) {                       /* names repeat: rank the sample recursively */
        int32_t *SAR = S;                   /* S is free now; reuse it for the reduced suffix array */
        dcv(R, nR, names, SAR, depth + 1);
        for (int32_t k = 0; k < nR; k++) {  /* R becomes rank, S the sample in rank order */
            int32_t x = LD(SAR, k);
            ST(R, x, k + 1);
        }
        for (int32_t k = 0; k < nR; k++) ST(S, k, rpos(&dc, LD(SAR, k)));
    }
    int32_t *rank = R;                      /* names are ranks when all distinct */

    int32_t *buf = sa_alloc(n, sizeof(int32_t));
    int32_t *tmp = sa_alloc(n / v + 2, sizeof(int32_t));
    int32_t *lists[MAXV];
    int32_t cnt[MAXV];
    int32_t used = 0;
    for (int r = 0; r < v; r++) {
        ST(lists, r, buf + used);
        int32_t m = 0;
        KCALL(2, m = sort_class(&dc, r, S, rank, buf + used, tmp), bound_sort_class(&dc, r));
        ST(cnt, r, m);
        used += m;
    }
    sa_free(tmp);
    sa_free(S);
    KCALL(3, merge_classes(&dc, lists, cnt, rank, SA), bound_merge(&dc));
    sa_free(buf);
    sa_free(R);
}

void sa_build(const uint8_t *text, int32_t *SA, int32_t n) {
    int32_t *T = sa_alloc((int64_t)n + PAD, sizeof(int32_t));
    for (int32_t i = 0; i < n; i++) ST(T, i, (int32_t)LD(text, i) + 1);
    for (int32_t i = n; i < n + PAD; i++) ST(T, i, 0);
    dcv(T, n, 256, SA, 0);
    sa_free(T);
}
