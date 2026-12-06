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
    int32_t n = dc->n, nR = dc->nR, K = dc->K, v = dc->v, nd = dc->nd;
    /* sample positions are exactly the i in [0, imax] with (i mod v) in D */
    uint32_t mask = 0;
    for (int b = 0; b < nd; b++) mask |= 1u << LD(dc->D, b);
    int32_t lo = n - v + 1 > 0 ? n - v + 1 : 0;
    int32_t imax = lo + v - 1;
    int32_t K1 = K + 1;
    if (v == 3 && K1 <= 46340 && K1 * K1 <= nR) {
        /* DC3 with a small alphabet: two LSD passes, first on the pair (T[i+1], T[i+2]) as one
         * key in [0, K1^2), then on T[i]. Both histograms come from one scan of the text. */
        int32_t P = K1 * K1;
        int32_t *cp = sa_alloc(P + K1, sizeof(int32_t));   /* [0,P) pairs, [P,P+K1) chars */
        for (int32_t c = 0; c < P + K1; c++) ST(cp, c, 0);
        int32_t prev = 0, jm = 0;
        for (int32_t j = 0; j <= imax + 2; j++) {
            int32_t c = LD(T, j);
            if (j <= imax && jm != 0) ST(cp, P + c, LD(cp, P + c) + 1);       /* char 0 of j */
            if (j >= 2) {                                                     /* pair of j-2 */
                int32_t i = j - 2, rm = jm - 2; if (rm < 0) rm += 3;
                if (i <= imax && rm != 0) { int32_t x = prev * K1 + c; ST(cp, x, LD(cp, x) + 1); }
            }
            prev = c;
            jm++; if (jm == 3) jm = 0;
        }
        int32_t sum = 0;
        for (int32_t c = 0; c < P; c++) { int32_t t = LD(cp, c); ST(cp, c, sum); sum += t; }
        sum = 0;
        for (int32_t c = P; c < P + K1; c++) { int32_t t = LD(cp, c); ST(cp, c, sum); sum += t; }
        int32_t im = 0;
        for (int32_t i = 0; i <= imax; i++) {
            if (im != 0) {
                int32_t x = LD(T, i + 1) * K1 + LD(T, i + 2);
                int32_t p = LD(cp, x);
                ST(cp, x, p + 1);
                ST(tmp, p, i);
            }
            im++; if (im == 3) im = 0;
        }
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(tmp, q);
            int32_t x = P + LD(T, i);
            int32_t p = LD(cp, x);
            ST(cp, x, p + 1);
            ST(S, p, i);
        }
        sa_free(cp);
        return;
    }
    /* all v histograms in one scan of the text: T[j] is character l of sample position j - l */
    int32_t *cnt = sa_alloc((int32_t)v * K1, sizeof(int32_t));
    for (int32_t c = 0; c < v * K1; c++) ST(cnt, c, 0);
    int32_t jm = 0;
    for (int32_t j = 0; j <= imax + v - 1; j++) {
        int32_t c = LD(T, j);
        for (int32_t l = 0; l < v; l++) {
            int32_t i = j - l;
            if (i < 0) break;
            int32_t r = jm - l; if (r < 0) r += v;
            if (i <= imax && ((mask >> r) & 1u)) {
                int32_t x = l * K1 + c;
                ST(cnt, x, LD(cnt, x) + 1);
            }
        }
        jm++; if (jm == v) jm = 0;
    }
    for (int32_t l = 0; l < v; l++) {
        int32_t sum = 0, base = l * K1;
        for (int32_t c = 0; c < K1; c++) { int32_t t = LD(cnt, base + c); ST(cnt, base + c, sum); sum += t; }
    }
    /* LSD passes; v is odd, so starting into S leaves the result in S without a copy back */
    int32_t *dst = (v & 1) ? S : tmp, *src = (v & 1) ? tmp : S;
    {   /* first pass (character v-1): enumerate the sample positions directly */
        int32_t base = (v - 1) * K1;
        int32_t im = 0;
        for (int32_t i = 0; i <= imax; i++) {
            if ((mask >> im) & 1u) {
                int32_t x = base + LD(T, i + v - 1);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1);
                ST(dst, p, i);
            }
            im++; if (im == v) im = 0;
        }
    }
    for (int32_t l = v - 2; l >= 0; l--) {
        int32_t *t = src; src = dst; dst = t;
        int32_t base = l * K1;
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(src, q);
            int32_t x = base + LD(T, i + l);
            int32_t p = LD(cnt, x);
            ST(cnt, x, p + 1);
            ST(dst, p, i);
        }
    }
    if (dst != S) for (int32_t q = 0; q < nR; q++) ST(S, q, LD(dst, q));
    sa_free(cnt);
/* EVOLVE-BLOCK-END */
}

/* Claimed upper bound on the operations of one sort_sample call (SA_NO_CLAIM if none). */
static double bound_sort_sample(const dc_t *dc) {
/* EVOLVE-BLOCK-START bound_sort_sample */
    double n = dc->n, nR = dc->nR, K = dc->K, v = dc->v;
    if (dc->v == 3 && dc->K + 1 <= 46340 && (dc->K + 1) * (dc->K + 1) <= dc->nR) {
        /* D loads + text scan (n + 3 loads: j = 0..imax+2, imax <= n) + 2 increments (2 ops) per sample position +
         * init and prefix sums of K1^2 + K1 counters + pair pass (5/elem) + char pass (5/elem) */
        double K1 = K + 1.0;
        return dc->nd + (n + 3.0) + 4.0 * nR + 3.0 * (K1 * K1 + K1) + 10.0 * nR;
    }
    /* D loads + histogram scan (<= n + 2v text loads, 2 per (sample position, character))
     * + init and prefix sums of v count arrays + first pass (4/elem) + v-1 passes (5/elem) */
    return dc->nd + (n + 2.0 * v) + 2.0 * v * nR + 3.0 * v * (K + 1.0)
         + 4.0 * nR + 5.0 * (v - 1.0) * nR + 2.0 * nR;
/* EVOLVE-BLOCK-END */
}

/* Given S (sample positions in tuple order), write into R[ridx(i)] the name of each sample
 * position i: 1 + the number of distinct tuples smaller than its tuple. Return the number of
 * distinct names. */
static int32_t name_sample(const dc_t *dc, const int32_t *S, int32_t *R) {
/* EVOLVE-BLOCK-START name_sample */
    const int32_t *T = dc->T;
    int32_t nR = dc->nR, v = dc->v;
    if (v == 3) {
        /* DC3: block offsets in locals (no ridx), previous tuple's characters cached in
         * locals and loaded lazily in order, so each character of each tuple is loaded at
         * most once (as current or as cached previous): <= 3 text loads per sample. */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        int32_t name = 0, prev = 0, q0 = 0, q1 = 0, q2 = 0, kq = 0;
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(S, q);
            int32_t c0 = LD(T, i), c1 = 0, c2 = 0, k = 1;
            int diff = 1;
            if (q > 0) {
                diff = c0 != q0;
                if (!diff) {
                    c1 = LD(T, i + 1); k = 2;
                    if (kq < 2) q1 = LD(T, prev + 1);
                    diff = c1 != q1;
                    if (!diff) {
                        c2 = LD(T, i + 2); k = 3;
                        if (kq < 3) q2 = LD(T, prev + 2);
                        diff = c2 != q2;
                    }
                }
            }
            if (diff) name++;
            ST(R, (i % 3 == 1 ? o0 : o1) + i / 3, name);
            prev = i; q0 = c0; q1 = c1; q2 = c2; kq = k;
        }
        return name;
    }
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
    /* DC3: 2 offset loads; per sample 1 load of S, 1 store, <= 3 text loads in total */
    if (dc->v == 3) return 2.0 + 5.0 * nR;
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
    int32_t K1 = K + 1;
    int32_t d = LD(dc->dr, r);
    int32_t s = (r + d) % v;
    int32_t last = LD(dc->last, LD(dc->blk, s));
    int32_t m = 0;
    if (d == 0) {
        /* residue in the cover: the class is the sample of residue r in rank order */
        for (int32_t i = r; i < n; i += v) if (i > last) { ST(out, m, i); m++; }
        for (int32_t q = 0; q < nR; q++) {
            int32_t j = LD(S, q);
            if (j % v == s && j < n) { ST(out, m, j); m++; }
        }
        return m;
    }
    /* d >= 1: the class is all i = r, r+v, ... < n. All d digit histograms come from one
     * sweep over the class positions (no list loads), and the first radix pass (digit d-1)
     * is fused with the gather: it distributes straight from the scan of S (rank order of
     * i + d, short suffixes first), so the gathered list is never stored. The parity of d
     * decides where the first pass writes, so the last pass lands in out (no copy back). */
    int32_t *cnt = sa_alloc(d * K1, sizeof(int32_t));
    for (int32_t c = 0; c < d * K1; c++) ST(cnt, c, 0);
    for (int32_t i = r; i < n; i += v)
        for (int32_t l = 0; l < d; l++) { int32_t c = l * K1 + LD(T, i + l); ST(cnt, c, LD(cnt, c) + 1); }
    for (int32_t l = 0; l < d; l++) {
        int32_t sum = 0;
        for (int32_t c = l * K1; c < (l + 1) * K1; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
    }
    int32_t *dst = (d & 1) ? out : tmp, *other = (d & 1) ? tmp : out;
    {
        int32_t base = (d - 1) * K1, ld = d - 1;
        for (int32_t i = r; i < n; i += v) if (i + d > last) {
            int32_t c = base + LD(T, i + ld), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(dst, p, i); m++;
        }
        for (int32_t q = 0; q < nR; q++) {
            int32_t j = LD(S, q);
            if (j % v == s && j - d < n && j - d >= 0) {
                int32_t i = j - d;
                int32_t c = base + LD(T, i + ld), p = LD(cnt, c);
                ST(cnt, c, p + 1); ST(dst, p, i); m++;
            }
        }
    }
    int32_t *src = dst; dst = other;
    for (int32_t l = d - 2; l >= 0; l--) {
        int32_t base = l * K1;
        for (int32_t q = 0; q < m; q++) {
            int32_t i = LD(src, q);
            int32_t c = base + LD(T, i + l), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(dst, p, i);
        }
        int32_t *t = src; src = dst; dst = t;
    }
    sa_free(cnt);
    return m;
/* EVOLVE-BLOCK-END */
}

static double bound_sort_class(const dc_t *dc, int r) {
/* EVOLVE-BLOCK-START bound_sort_class */
    double v = dc->v, nR = dc->nR, K = dc->K;
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
    /* 3 setup loads, 1 load per S entry; d == 0: 1 store per output.
     * d >= 1: zero + prefix sums 3 per bucket per digit; histogram 3 per element per digit;
     * fused first pass 4 per element; each later pass 5 per element. */
    if (d == 0) return 3.0 + nR + m;
    return 3.0 + nR + 3.0 * d * (K + 1.0) + m * (3.0 * d + 4.0 + 5.0 * (d - 1.0));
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
        /* DC3 merge with lazily loaded keys. Each class head keeps its comparison keys in
         * locals; a key is loaded only the first time a comparison needs it (flag bits), so
         * every key of every head is loaded at most once. Comparisons look at characters
         * first and fall back to ranks only on ties (valid: ranks order the sample suffixes,
         * and equal leading characters keep that order). */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        const int32_t *L0 = LD(lists, 0), *L1 = LD(lists, 1), *L2 = LD(lists, 2);
        int32_t m0 = LD(cnt, 0), m1 = LD(cnt, 1), m2 = LD(cnt, 2);
        int32_t p0 = 0, p1 = 0, p2 = 0;
        int32_t i0 = 0, a0 = 0, a1 = 0, r1 = 0, r2 = 0; uint32_t f0 = 0; /* class 0 head */
        int32_t i1 = 0, b0 = 0, s0 = 0, s1 = 0;         uint32_t f1 = 0; /* class 1 head */
        int32_t i2 = 0, c0 = 0, c1 = 0, u0 = 0, u2 = 0; uint32_t f2 = 0; /* class 2 head */
        if (m0 > 0) i0 = LD(L0, 0);
        if (m1 > 0) i1 = LD(L1, 0);
        if (m2 > 0) i2 = LD(L2, 0);
        for (int32_t k = 0; k < n; k++) {
            int best = -1;
            if (p0 < m0) best = 0;
            if (p1 < m1) {
                if (best < 0) best = 1;
                else {   /* is class-1 head < class-0 head? (l = 1) */
                    if (!(f1 & 1u)) { b0 = LD(T, i1); f1 |= 1u; }
                    if (!(f0 & 1u)) { a0 = LD(T, i0); f0 |= 1u; }
                    int less;
                    if (b0 != a0) less = b0 < a0;
                    else {
                        if (!(f1 & 4u)) { s1 = LD(rank, o1 + (i1 + 1) / 3); f1 |= 4u; }
                        if (!(f0 & 4u)) { r1 = LD(rank, o0 + (i0 + 1) / 3); f0 |= 4u; }
                        less = s1 < r1;
                    }
                    if (less) best = 1;
                }
            }
            if (p2 < m2) {
                if (best < 0) best = 2;
                else if (best == 1) {   /* class 2 vs class 1: first character, then rank (l = 0) */
                    if (!(f2 & 1u)) { c0 = LD(T, i2); f2 |= 1u; }
                    if (!(f1 & 1u)) { b0 = LD(T, i1); f1 |= 1u; }
                    int less;
                    if (c0 != b0) less = c0 < b0;
                    else {
                        if (!(f2 & 4u)) { u0 = LD(rank, o1 + i2 / 3); f2 |= 4u; }
                        if (!(f1 & 2u)) { s0 = LD(rank, o0 + i1 / 3); f1 |= 2u; }
                        less = u0 < s0;
                    }
                    if (less) best = 2;
                } else {                /* class 2 vs class 0 (l = 2) */
                    if (!(f2 & 1u)) { c0 = LD(T, i2); f2 |= 1u; }
                    if (!(f0 & 1u)) { a0 = LD(T, i0); f0 |= 1u; }
                    int less;
                    if (c0 != a0) less = c0 < a0;
                    else {
                        if (!(f2 & 2u)) { c1 = LD(T, i2 + 1); f2 |= 2u; }
                        if (!(f0 & 2u)) { a1 = LD(T, i0 + 1); f0 |= 2u; }
                        if (c1 != a1) less = c1 < a1;
                        else {
                            if (!(f2 & 8u)) { u2 = LD(rank, o0 + (i2 + 2) / 3); f2 |= 8u; }
                            if (!(f0 & 8u)) { r2 = LD(rank, o1 + (i0 + 2) / 3); f0 |= 8u; }
                            less = u2 < r2;
                        }
                    }
                    if (less) best = 2;
                }
            }
            if (best == 0) {
                ST(SA, k, i0); p0++; f0 = 0;
                if (p0 < m0) i0 = LD(L0, p0);
            } else if (best == 1) {
                ST(SA, k, i1); p1++; f1 = 0;
                if (p1 < m1) i1 = LD(L1, p1);
            } else {
                ST(SA, k, i2); p2++; f2 = 0;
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
    if (dc->v == 3) {
        /* 8 setup loads; per output 1 store + 1 list load; each head's keys are loaded at
         * most once: class 0 has 4 (a0, a1, r1, r2), class 1 has 3 (b0, s0, s1), class 2 has
         * 4 (c0, c1, u0, u2). Class sizes are ceil(n/3), ceil((n-1)/3), ceil((n-2)/3). */
        double n0 = (double)((dc->n + 2) / 3), n1 = (double)((dc->n + 1) / 3), n2 = (double)(dc->n / 3);
        return 8.0 + 2.0 * n + 4.0 * n0 + 3.0 * n1 + 4.0 * n2;
    }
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
