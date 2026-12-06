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
    int32_t imax = lo + v - 1, jend = imax + v;   /* text scans read T[0..jend) */
    int32_t K1 = K + 1;
    /* Radix digits are groups of g characters (key = base-(K+1) number), the largest g with
     * (K+1)^g <= nR, so the count arrays never exceed nR entries per digit. P = passes. */
    int32_t g = 1, Wg = K1, cap = nR;
    while (g < v && Wg <= cap / K1) { Wg *= K1; g++; }
    int32_t P = (v + g - 1) / g;
    int32_t sm = v - (P - 1) * g;                 /* size of the most significant group */
    int32_t Wm = 1; for (int32_t t = 0; t < sm; t++) Wm *= K1;
    int32_t Pg = 1; for (int32_t t = 1; t < g; t++) Pg *= K1;    /* K1^(g-1) */
    int32_t Pm = Wm / K1;                                        /* K1^(sm-1) */
    int32_t tot = (P - 1) * Wg + Wm;
    if (v == 3 && g == 1) {
        /* DC3 with single-character digits (large alphabet, i.e. recursion levels): the three
         * digit histograms (T[i], T[i+1], T[i+2] over sample i, i mod 3 in {1,2}) are sums of
         * two of the three per-residue character histograms H_r (text positions j < n with
         * j mod 3 == r): digit l = H_{(1+l)%3} + H_{(2+l)%3}. One text scan with one counter
         * update per position (3 ops/char) replaces 2 counter updates per (sample, digit)
         * (4 ops/char). j = 0 belongs to no valid digit and j = 1 only to digit 0; text
         * positions >= n are 0 and only fill bucket 0, whose size z_l is computed directly.
         * Layout: cn[3c + l]; the H_r are turned into prefix sums in place. */
        int32_t *cn = sa_alloc(3 * K1, sizeof(int32_t));
        for (int32_t c = 0; c < 3 * K1; c++) ST(cn, c, 0);
        int32_t t1 = n > 1 ? LD(T, 1) : -1;
        { int32_t jm = 2;
          for (int32_t j = 2; j < n; j++) {
              int32_t x = 3 * LD(T, j) + jm;
              ST(cn, x, LD(cn, x) + 1);
              jm++; if (jm == 3) jm = 0;
          } }
        int32_t s0 = 0, s1 = 0, s2 = 0;     /* bucket-0 sizes: samples i with i + l >= n */
        for (int32_t i = (n - 2 > 0 ? n - 2 : 0); i <= imax; i++) if (i % 3 != 0) {
            if (i >= n) s0++;
            if (i + 1 >= n) s1++;
            s2++;
        }
        for (int32_t c = 1; c < K1; c++) {
            int32_t h0 = LD(cn, 3 * c), h1 = LD(cn, 3 * c + 1), h2 = LD(cn, 3 * c + 2);
            ST(cn, 3 * c, s0); ST(cn, 3 * c + 1, s1); ST(cn, 3 * c + 2, s2);
            s0 += h1 + h2 + (c == t1); s1 += h2 + h0; s2 += h0 + h1;
        }
        /* pass 1 (T[i+2]) -> S, pass 2 (T[i+1]) -> tmp, pass 3 (T[i]) -> S */
        { int32_t im = 0;
          for (int32_t i = 0; i <= imax; i++) {
              if (im != 0) {
                  int32_t x = 3 * LD(T, i + 2) + 2;
                  int32_t p = LD(cn, x);
                  ST(cn, x, p + 1);
                  ST(S, p, i);
              }
              im++; if (im == 3) im = 0;
          } }
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(S, q);
            int32_t x = 3 * LD(T, i + 1) + 1;
            int32_t p = LD(cn, x);
            ST(cn, x, p + 1);
            ST(tmp, p, i);
        }
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(tmp, q);
            int32_t x = 3 * LD(T, i);
            int32_t p = LD(cn, x);
            ST(cn, x, p + 1);
            ST(S, p, i);
        }
        sa_free(cn);
        return;
    }
    int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
    for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
    /* group p (p = 0 least significant) covers characters [en_p - s_p, en_p), en_p = v - p*g;
     * its key for sample i is the rolling window of size s_p ending at text position i+en_p-1 */
    {
        int32_t wg = 0, wm = 0, jm = 0;
        for (int32_t j = 0; j < jend; j++) {
            int32_t c = LD(T, j);
            wg = (wg % Pg) * K1 + c;
            wm = (wm % Pm) * K1 + c;
            for (int32_t p = 0; p < P; p++) {
                int32_t en = v - p * g;
                int32_t i = j - en + 1;
                if (i < 0 || i > imax) continue;
                int32_t r = jm - en + 1; while (r < 0) r += v;
                if ((mask >> r) & 1u) {
                    int32_t x = p * Wg + (p == P - 1 ? wm : wg);
                    ST(cnt, x, LD(cnt, x) + 1);
                }
            }
            jm++; if (jm == v) jm = 0;
        }
    }
    { int32_t sum = 0, p = 0, e = (P == 1 ? Wm : Wg);
      for (int32_t c = 0; c < tot; c++) {
          if (c == e) { sum = 0; p++; e += (p == P - 1 ? Wm : Wg); }
          int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; } }
    /* LSD passes; the parity of P decides where the first pass writes, so the result ends in S */
    int32_t *dst = (P & 1) ? S : tmp, *src = (P & 1) ? tmp : S;
    {   /* first pass (least significant group): enumerate the sample positions directly */
        int32_t s0 = (P == 1 ? sm : g), P0 = (P == 1 ? Pm : Pg);
        if (jend / s0 < nR) {     /* rolling window over the text: one load per text position */
            int32_t w = 0, im = 0;
            for (int32_t j = 0; j < v - 1; j++) { int32_t c = LD(T, j); w = (w % P0) * K1 + c; }
            for (int32_t i = 0; i <= imax; i++) {
                int32_t c = LD(T, i + v - 1);
                w = (w % P0) * K1 + c;
                if ((mask >> im) & 1u) {
                    int32_t p = LD(cnt, w);
                    ST(cnt, w, p + 1);
                    ST(dst, p, i);
                }
                im++; if (im == v) im = 0;
            }
        } else {
            int32_t im = 0;
            for (int32_t i = 0; i <= imax; i++) {
                if ((mask >> im) & 1u) {
                    int32_t x = 0;
                    for (int32_t l = v - s0; l < v; l++) x = x * K1 + LD(T, i + l);
                    int32_t p = LD(cnt, x);
                    ST(cnt, x, p + 1);
                    ST(dst, p, i);
                }
                im++; if (im == v) im = 0;
            }
        }
    }
    for (int32_t p = 1; p < P; p++) {
        int32_t *t = src; src = dst; dst = t;
        int32_t en = v - p * g, st = en - (p == P - 1 ? sm : g), base = p * Wg;
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(src, q);
            int32_t x = 0;
            for (int32_t l = st; l < en; l++) x = x * K1 + LD(T, i + l);
            x += base;
            int32_t c = LD(cnt, x);
            ST(cnt, x, c + 1);
            ST(dst, c, i);
        }
    }
    sa_free(cnt);
/* EVOLVE-BLOCK-END */
}

/* Claimed upper bound on the operations of one sort_sample call (SA_NO_CLAIM if none). */
static double bound_sort_sample(const dc_t *dc) {
/* EVOLVE-BLOCK-START bound_sort_sample */
    int32_t n = dc->n, nR = dc->nR, K = dc->K, v = dc->v;
    int32_t lo = n - v + 1 > 0 ? n - v + 1 : 0;
    int32_t jend = lo + 2 * v - 1;
    int32_t K1 = K + 1, g = 1, Wg = K1;
    while (g < v && Wg <= nR / K1) { Wg *= K1; g++; }
    int32_t P = (v + g - 1) / g, sm = v - (P - 1) * g;
    double Wm = 1.0; for (int32_t t = 0; t < sm; t++) Wm *= K1;
    double tot = (P - 1.0) * Wg + Wm;
    int32_t s0 = (P == 1 ? sm : g);
    double R = nR;
    if (v == 3 && g == 1) {
        /* D loads; 3(K+1) zeroing stores; T[1]; scan of T[2..n): 3 per position;
         * prefix sums 6 per bucket c >= 1; pass 1: 4 per sample; passes 2, 3: 5 per sample */
        return dc->nd + 3.0 * K1 + 1.0 + 3.0 * n + 6.0 * K + 14.0 * R;
    }
    /* D loads; init + prefix sums of the counts; histogram scan (one text load per position,
     * 2 per (sample, digit)); first pass; later passes (src load, s_p text loads, 3) */
    double b = dc->nd + 3.0 * tot + jend + 2.0 * P * R;
    if (jend / s0 < nR) b += jend + 3.0 * R; else b += (s0 + 3.0) * R;
    b += (P - 1.0) * (4.0 * R) + (v - s0) * R;
    return b;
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
        /* DC3: block offsets in locals (no ridx); the previous tuple's characters are cached
         * in locals and characters are loaded lazily in order, so every character of every
         * tuple is loaded at most once (as current or as cached previous): <= 3 text loads
         * per sample position. */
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
    /* DC3: 2 offset loads; per sample 1 load of S, 1 store, and <= 3 text loads in total
     * (each tuple character is loaded at most once, as current or as cached previous) */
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
    if (v == 3) {
        /* DC3 as in Kärkkäinen-Sanders: the sample classes 1 and 2 are not split. Class 1's
         * list holds the whole sample (residues 1 and 2, positions < n) in rank order, which
         * is S itself; class 2 is left empty, and merge does a two-way merge of class 0
         * against the merged sample. Class 0 (d = 1) takes one counting pass on T[i] whose
         * histogram comes straight from the text and whose distribution is fused with the
         * scan of S (rank order of i + 1, short suffixes first), writing straight to out. */
        int32_t m = 0;
        if (r == 2) return 0;
        if (r == 1) {
            for (int32_t q = 0; q < nR; q++) {
                int32_t j = LD(S, q);
                if (j < n) { ST(out, m, j); m++; }
            }
            return m;
        }
        int32_t K1 = K + 1;
        int32_t last1 = LD(dc->last, 0);                 /* block 0 is residue 1 */
        int32_t *cnt = sa_alloc(K1, sizeof(int32_t));
        for (int32_t c = 0; c < K1; c++) ST(cnt, c, 0);
        for (int32_t i = 0; i < n; i += 3) { int32_t c = LD(T, i); ST(cnt, c, LD(cnt, c) + 1); }
        { int32_t sum = 0;
          for (int32_t c = 0; c < K1; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; } }
        for (int32_t i = 0; i < n; i += 3) if (i + 1 > last1) {
            int32_t c = LD(T, i), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(out, p, i); m++;
        }
        for (int32_t q = 0; q < nR; q++) {
            int32_t j = LD(S, q);
            if (j % 3 == 1 && j - 1 < n) {
                int32_t i = j - 1;
                int32_t c = LD(T, i), p = LD(cnt, c);
                ST(cnt, c, p + 1); ST(out, p, i); m++;
            }
        }
        sa_free(cnt);
        return m;
    }
    int32_t d = LD(dc->dr, r);
    int32_t s = (r + d) % v;
    int32_t last = LD(dc->last, LD(dc->blk, s));
    int32_t m = 0;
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
    if (dc->v == 3) {
        /* r = 2: nothing. r = 1: 1 load per S entry, 1 store per sample position < n.
         * r = 0 (m0 = ceil(n/3) elements): 1 load of last; 3 per bucket (zero, prefix sums);
         * histogram 3 per element; 1 load per S entry; distribution 4 per element. */
        double m0 = (double)((dc->n + 2) / 3);
        if (r == 2) return 1.0;
        if (r == 1) return 2.0 * nR;
        return 1.0 + 3.0 * (K + 1.0) + nR + 7.0 * m0;
    }
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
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
        /* DC3 two-way merge (Kärkkäinen-Sanders): lists[0] is class 0, lists[1] the whole
         * sample in rank order (sort_class leaves class 2 empty). Class-0 head i against
         * sample head j: j = 1 mod 3 -> (T[i], rank(i+1)) vs (T[j], rank(j+1));
         * j = 2 mod 3 -> (T[i], T[i+1], rank(i+2)) vs (T[j], T[j+1], rank(j+2)).
         * Keys are loaded lazily, at most once per head (flag bits), so a head that is
         * decided by its first character never loads ranks; once a list is exhausted the
         * other is copied with no key loads. */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        const int32_t *L0 = LD(lists, 0), *L1 = LD(lists, 1);
        int32_t m0 = LD(cnt, 0), m1 = LD(cnt, 1);
        int32_t p0 = 0, p1 = 0, k = 0;
        int32_t i = 0, a0 = 0, a1 = 0, r1 = 0, r2 = 0; uint32_t fi = 0;   /* class 0 head */
        int32_t j = 0, b0 = 0, b1 = 0, rj = 0; uint32_t fj = 0;           /* sample head */
        if (m0 > 0) i = LD(L0, 0);
        if (m1 > 0) j = LD(L1, 0);
        while (p0 < m0 && p1 < m1) {
            if (!(fi & 1u)) { a0 = LD(T, i); fi |= 1u; }
            if (!(fj & 1u)) { b0 = LD(T, j); fj |= 1u; }
            int less;                                   /* sample head j < class-0 head i? */
            if (b0 != a0) less = b0 < a0;
            else if (j % 3 == 1) {
                if (!(fj & 4u)) { rj = LD(rank, o1 + (j + 1) / 3); fj |= 4u; }
                if (!(fi & 4u)) { r1 = LD(rank, o0 + (i + 1) / 3); fi |= 4u; }
                less = rj < r1;
            } else {
                if (!(fj & 2u)) { b1 = LD(T, j + 1); fj |= 2u; }
                if (!(fi & 2u)) { a1 = LD(T, i + 1); fi |= 2u; }
                if (b1 != a1) less = b1 < a1;
                else {
                    if (!(fj & 4u)) { rj = LD(rank, o0 + (j + 2) / 3); fj |= 4u; }
                    if (!(fi & 8u)) { r2 = LD(rank, o1 + (i + 2) / 3); fi |= 8u; }
                    less = rj < r2;
                }
            }
            if (less) {
                ST(SA, k, j); k++; p1++; fj = 0;
                if (p1 < m1) j = LD(L1, p1);
            } else {
                ST(SA, k, i); k++; p0++; fi = 0;
                if (p0 < m0) i = LD(L0, p0);
            }
        }
        while (p0 < m0) { ST(SA, k, i); k++; p0++; if (p0 < m0) i = LD(L0, p0); }
        while (p1 < m1) { ST(SA, k, j); k++; p1++; if (p1 < m1) j = LD(L1, p1); }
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
        /* 6 setup loads; per output 1 store + 1 list load; keys loaded at most once per head:
         * class 0 has 4 (T[i], T[i+1], rank(i+1), rank(i+2)), a residue-1 sample head 2
         * (T[j], rank(j+1)), a residue-2 sample head 3 (T[j], T[j+1], rank(j+2)). */
        double n0 = (double)((dc->n + 2) / 3), n1 = (double)((dc->n + 1) / 3), n2 = (double)(dc->n / 3);
        return 6.0 + 2.0 * n + 4.0 * n0 + 2.0 * n1 + 3.0 * n2;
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
