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
    if (v == 3) {
        /* DC3 with packed digits, chosen by alphabet size against nR:
         *   P = 1: the whole triple is one digit (K1^3 <= 2 nR): one counting pass;
         *   P = 2: pair (T[i+1], T[i+2]) then T[i] (K1^2 <= 2 nR);
         *   otherwise the generic per-character passes below.
         * The packed first pass is fed by a sliding window over the text (1 load per text
         * character), so its digit costs no extra loads however many characters it holds. */
        uint32_t uK1 = (uint32_t)K1, u2nR = 2u * (uint32_t)nR;
        int P = 3;
        if (uK1 <= 900u && uK1 * uK1 * uK1 <= u2nR) P = 1;
        else if (uK1 <= 46340u && uK1 * uK1 <= u2nR) P = 2;
        if (P < 3) {
            int32_t B = P == 1 ? K1 * K1 * K1 : K1 * K1;    /* first-pass digit range */
            int32_t tot = P == 1 ? B : B + K1;              /* [B, B+K1): T[i] for pass 2 */
            int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
            for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
            {   /* histograms: window (a, b, c) = T[i..i+3) */
                int32_t a = LD(T, 0), b = LD(T, 1), im = 0;
                for (int32_t i = 0; i <= imax; i++) {
                    int32_t c = LD(T, i + 2);
                    if (im != 0) {
                        int32_t x = P == 1 ? (a * K1 + b) * K1 + c : b * K1 + c;
                        ST(cnt, x, LD(cnt, x) + 1);
                        if (P == 2) { x = B + a; ST(cnt, x, LD(cnt, x) + 1); }
                    }
                    a = b; b = c;
                    im++; if (im == 3) im = 0;
                }
            }
            {   int32_t sum = 0;
                for (int32_t c = 0; c < B; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
                sum = 0;
                for (int32_t c = B; c < tot; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
            }
            int32_t *dst = P == 1 ? S : tmp;
            {   /* first pass: enumerate the sample positions with the window */
                int32_t a = LD(T, 0), b = LD(T, 1), im = 0;
                for (int32_t i = 0; i <= imax; i++) {
                    int32_t c = LD(T, i + 2);
                    if (im != 0) {
                        int32_t x = P == 1 ? (a * K1 + b) * K1 + c : b * K1 + c;
                        int32_t p = LD(cnt, x);
                        ST(cnt, x, p + 1);
                        ST(dst, p, i);
                    }
                    a = b; b = c;
                    im++; if (im == 3) im = 0;
                }
            }
            if (P == 2) {   /* second pass on T[i], tmp -> S */
                for (int32_t q = 0; q < nR; q++) {
                    int32_t i = LD(tmp, q);
                    int32_t x = B + LD(T, i);
                    int32_t p = LD(cnt, x);
                    ST(cnt, x, p + 1);
                    ST(S, p, i);
                }
            }
            sa_free(cnt);
            return;
        }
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
    if (dc->v == 3) {
        /* same digit choice as the kernel (exact in double: K1^3 <= 7.29e8, 2 nR < 2^32) */
        double K1 = K + 1.0;
        /* nd D loads + two window sweeps over the text: imax + 3 <= n + 3 loads each */
        double fixed = dc->nd + 2.0 * (n + 3.0);
        if (K1 <= 900.0 && K1 * K1 * K1 <= 2.0 * nR)
            /* init + prefix of K1^3 counters; 2 (hist) + 3 (cnt ld/st, S st) per sample */
            return fixed + 3.0 * K1 * K1 * K1 + 5.0 * nR;
        if (K1 <= 46340.0 && K1 * K1 <= 2.0 * nR)
            /* init + prefix of K1^2 + K1 counters; 4 (two hists) + 3 (pass 1) + 5 (pass 2) */
            return fixed + 3.0 * (K1 * K1 + K1) + 12.0 * nR;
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
    int32_t name = 0, prev = -1;
    if (v == 3) {
        /* DC3: the previous tuple stays in locals, so each position loads its own 3
         * characters once; its R index is computed from off[0], off[1] (blk[1] = 0,
         * blk[2] = 1) instead of ridx (2 loads). Per position: 1 + 3 + 1 operations. */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        int32_t p0 = -1, p1 = -1, p2 = -1;
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(S, q);
            int32_t c0 = LD(T, i), c1 = LD(T, i + 1), c2 = LD(T, i + 2);
            if (c0 != p0 || c1 != p1 || c2 != p2) name++;
            ST(R, (i % 3 == 1 ? o0 : o1) + i / 3, name);
            p0 = c0; p1 = c1; p2 = c2;
        }
        return name;
    }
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
    if (dc->v == 3) return 2.0 + 5.0 * nR;   /* 2 off loads; per position 1 + 3 loads + 1 store */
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
    int32_t K1 = K + 1;
    int32_t m = 0;
    if (d == 0) {
        /* the class is part of the sample: its positions in rank order */
        for (int32_t i = r; i < n; i += v) if (i > last) { ST(out, m, i); m++; }
        for (int32_t q = 0; q < nR; q++) {
            int32_t j = LD(S, q);
            if (j % v == s && j < n) { ST(out, m, j); m++; }
        }
        return m;
    }
    /* d >= 1: collect (short suffixes first, then rank order of i + d) into the buffer
     * that makes the d LSD passes end in out, counting all d character histograms on the
     * way, so no pass needs a separate counting scan and there is no copy back. */
    uint32_t uK1 = (uint32_t)K1;
    if (d == 1 && (uint32_t)(n / v) + 1u <= 0xFFFFFFFFu / uK1) {
        /* one pass: collect into tmp the packed key (i / v) * K1 + T[i] (i = r mod v is
         * implied), so the distribution pass needs no text load. */
        int32_t *pk = tmp;
        int32_t *c1 = sa_alloc(K1, sizeof(int32_t));
        for (int32_t c = 0; c < K1; c++) ST(c1, c, 0);
        for (int32_t i = r; i < n; i += v) if (i + 1 > last) {
            int32_t c = LD(T, i);
            ST(pk, m, (int32_t)((uint32_t)(i / v) * uK1 + (uint32_t)c)); m++;
            ST(c1, c, LD(c1, c) + 1);
        }
        for (int32_t q = 0; q < nR; q++) {
            int32_t j = LD(S, q);
            if (j % v == s && j - 1 < n && j - 1 >= 0) {
                int32_t i = j - 1;
                int32_t c = LD(T, i);
                ST(pk, m, (int32_t)((uint32_t)(i / v) * uK1 + (uint32_t)c)); m++;
                ST(c1, c, LD(c1, c) + 1);
            }
        }
        {   int32_t sum = 0;
            for (int32_t c = 0; c < K1; c++) { int32_t t = LD(c1, c); ST(c1, c, sum); sum += t; }
        }
        for (int32_t q = 0; q < m; q++) {
            uint32_t x = (uint32_t)LD(pk, q);
            int32_t c = (int32_t)(x % uK1);
            int32_t i = (int32_t)(x / uK1) * v + r;
            int32_t p = LD(c1, c);
            ST(c1, c, p + 1);
            ST(out, p, i);
        }
        sa_free(c1);
        return m;
    }
    int32_t *cnt = sa_alloc((int32_t)d * K1, sizeof(int32_t));
    for (int32_t c = 0; c < d * K1; c++) ST(cnt, c, 0);
    int32_t *src = (d & 1) ? tmp : out, *dst = (d & 1) ? out : tmp;
    for (int32_t i = r; i < n; i += v) if (i + d > last) {
        ST(src, m, i); m++;
        for (int32_t l = 0; l < d; l++) { int32_t x = l * K1 + LD(T, i + l); ST(cnt, x, LD(cnt, x) + 1); }
    }
    for (int32_t q = 0; q < nR; q++) {
        int32_t j = LD(S, q);
        if (j % v == s && j - d < n && j - d >= 0) {
            int32_t i = j - d;
            ST(src, m, i); m++;
            for (int32_t l = 0; l < d; l++) { int32_t x = l * K1 + LD(T, i + l); ST(cnt, x, LD(cnt, x) + 1); }
        }
    }
    for (int32_t l = 0; l < d; l++) {
        int32_t sum = 0, base = l * K1;
        for (int32_t c = 0; c < K1; c++) { int32_t t = LD(cnt, base + c); ST(cnt, base + c, sum); sum += t; }
    }
    for (int32_t l = d - 1; l >= 0; l--) {
        int32_t base = l * K1;
        for (int32_t q = 0; q < m; q++) {
            int32_t i = LD(src, q);
            int32_t x = base + LD(T, i + l);
            int32_t p = LD(cnt, x);
            ST(cnt, x, p + 1);
            ST(dst, p, i);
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
    double m = (dc->n - r + v - 1) / v + 1.0;   /* >= class size */
    double d = dc->dr[r];
    /* 3 setup loads; nR loads of S; 1 store per element when collected;
     * d > 0: 3d per element (T load + count ld/st per character), d(K+1) inits and
     * 2d(K+1) prefix-sum ops, then d passes of 5 ops per element. */
    return 3.0 + nR + m + d * (8.0 * m + 3.0 * (K + 1.0));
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
        /* DC3: keep each class head and all of its comparison keys in locals, so every
         * comparison is free; only the advanced head is reloaded (at most 5 loads). */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        const int32_t *L0 = LD(lists, 0), *L1 = LD(lists, 1), *L2 = LD(lists, 2);
        int32_t m0 = LD(cnt, 0), m1 = LD(cnt, 1), m2 = LD(cnt, 2);
        int32_t p0 = 0, p1 = 0, p2 = 0;
        int32_t i0 = 0, a0 = 0, a1 = 0, r1 = 0, r2 = 0;   /* class 0 head */
        int32_t i1 = 0, b0 = 0, s0 = 0, s1 = 0;           /* class 1 head */
        int32_t i2 = 0, c0 = 0, c1 = 0, u0 = 0, u2 = 0;   /* class 2 head */
        if (p0 < m0) { i0 = LD(L0, 0); a0 = LD(T, i0); a1 = LD(T, i0 + 1);
            r1 = LD(rank, o0 + (i0 + 1) / 3); r2 = LD(rank, o1 + (i0 + 2) / 3); }
        if (p1 < m1) { i1 = LD(L1, 0); b0 = LD(T, i1);
            s0 = LD(rank, o0 + i1 / 3); s1 = LD(rank, o1 + (i1 + 1) / 3); }
        if (p2 < m2) { i2 = LD(L2, 0); c0 = LD(T, i2); c1 = LD(T, i2 + 1);
            u0 = LD(rank, o1 + i2 / 3); u2 = LD(rank, o0 + (i2 + 2) / 3); }
        for (int32_t k = 0; k < n; k++) {
            int best = -1;
            if (p0 < m0) best = 0;
            if (p1 < m1) {
                if (best < 0) best = 1;
                else if (b0 < a0 || (b0 == a0 && s1 < r1)) best = 1;
            }
            if (p2 < m2) {
                if (best < 0) best = 2;
                else if (best == 1) { if (u0 < s0) best = 2; }
                else if (c0 < a0 || (c0 == a0 && (c1 < a1 || (c1 == a1 && u2 < r2)))) best = 2;
            }
            if (best == 0) {
                ST(SA, k, i0); p0++;
                if (p0 < m0) { i0 = LD(L0, p0); a0 = LD(T, i0); a1 = LD(T, i0 + 1);
                    r1 = LD(rank, o0 + (i0 + 1) / 3); r2 = LD(rank, o1 + (i0 + 2) / 3); }
            } else if (best == 1) {
                ST(SA, k, i1); p1++;
                if (p1 < m1) { i1 = LD(L1, p1); b0 = LD(T, i1);
                    s0 = LD(rank, o0 + i1 / 3); s1 = LD(rank, o1 + (i1 + 1) / 3); }
            } else {
                ST(SA, k, i2); p2++;
                if (p2 < m2) { i2 = LD(L2, p2); c0 = LD(T, i2); c1 = LD(T, i2 + 1);
                    u0 = LD(rank, o1 + i2 / 3); u2 = LD(rank, o0 + (i2 + 2) / 3); }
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
    if (dc->v == 3) return 8.0 + 6.0 * n;   /* 8 setup loads; per output 1 store + <= 5 loads */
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
