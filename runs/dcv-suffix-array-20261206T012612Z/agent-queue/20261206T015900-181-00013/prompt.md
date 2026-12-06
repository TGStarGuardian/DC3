You are an expert performance engineer taking part in an automated evolutionary search for faster code.
Each answer you give is applied to a program, checked for correctness and benchmarked by an automated Evaluator.

Rules:
- You may change only the code inside the Evolve blocks (between the EVOLVE-BLOCK-START and EVOLVE-BLOCK-END marker lines). Everything else is fixed, including the marker lines.
- The program must stay correct: a change that breaks the build or the correctness checks is discarded.
- Fitness is derived from the Evaluator's Scores; higher Fitness is better.
- Prefer one coherent, well-motivated idea per answer over many unrelated tweaks.

Output format:
Answer with one or more SEARCH/REPLACE edits, exactly in this form:

<<<<<<< SEARCH
exact lines copied from the current program (inside one Evolve block)
=======
the lines that replace them
>>>>>>> REPLACE

Each SEARCH text must appear exactly once in the program, lie entirely inside one Evolve block
and must not include the EVOLVE-BLOCK marker lines. Edits are applied in order.

# Problem: dcv-suffix-array
Suffix array construction by the difference-cover algorithm DC-v (Kärkkäinen-Sanders-Burkhardt;
DC3 is v = 3), single-threaded C11, byte input, n < 2^31. The skeleton (sample -> sort sample ->
name -> recurse -> sort residue classes -> merge) is fixed; the kernels and the period v
(3, 7 or 13) evolve. Fitness is the number of array loads and stores per input character
(geometric mean over the dev corpus), which a paper-style proof must later bound: every kernel
states a claimed upper bound on its own operations, checked on every call.

# Background
## background/RULES.md
# Rules for code inside Evolve blocks

Checked by the `interface` stage (stages/interface.py); a violation rejects the Program.

**Kernel blocks** (`choose_v`, `use_base_case`, `base_case`, `sort_sample`, `name_sample`, `sort_class`, `merge`, `helpers`):

- Touch memory only with `LD(a, i)` (load `a[i]`) and `ST(a, i, x)` (store `a[i] = x`). Each one is one operation.
  The following are not allowed: `[ ]`, unary `*`, pointer casts, `void *`, `union`, and `mem*`/`str*` and other library calls.
- Element types are at most 32 bits wide: `int32_t`, `uint32_t`, `int16_t`, `uint8_t`, … These are not allowed: `int64_t`, `long`, `size_t`, `float`, `double`.
- No state survives between calls: no `static` variables, no file-scope variables, no `extern`.
- The only calls allowed are `LD`, `ST`, `sa_alloc(count, elem_size)`, `sa_free(p)`, `ridx(dc, i)`, `rpos(dc, k)`, the kernels themselves, `dcv` and functions you define in the `helpers` block (`static` / `static inline` functions only).
- Free everything you allocate. Peak memory may not exceed 40 bytes per input character.
- No preprocessor lines (`#`).

**Bound blocks** (`bound_sort_sample`, `bound_name_sample`, `bound_sort_class`, `bound_merge`):

- Return a claimed upper bound on the operations (`LD` + `ST`, including those in helpers and allocation bookkeeping) of **one** call of the kernel. It is a function of the call's parameters (`dc->n`, `dc->nR`, `dc->K`, `dc->v`, `dc->nd`, `r`, ...). Use plain arithmetic; no calls.
- The bound is checked on every call of every dev-corpus run. If measured operations exceed it, the Program fails.
- Returning `SA_NO_CLAIM` costs 1 % of Fitness. A bound more than 2× the worst measured call is "loose" and also costs 1 %.
- The bound must be an upper bound you could prove for *all* inputs, not a fit to the corpus. The paper will prove these bounds.

**Semantics.** Stay within the difference-cover algorithm: sort the sample by v-tuples, name, sort each residue class by (first d characters, rank of the sample suffix d later), and merge. Do not replace a kernel with a different suffix sorting algorithm (for example induced sorting). The proof covers DC-v only.


## background/COST_MODEL.md
# Cost model and Fitness

- **Operation**: one load or one store of one array element of at most 32 bits, through `LD` / `ST`. Arithmetic, comparisons and branches on values in local variables are free in this model. They are still measured by the secondary Score `ir_per_char` (instructions executed, from Cachegrind), which is a Feature, so do not trade huge amounts of arithmetic for small savings in memory operations.
- **ops_per_char**: total operations (the frozen skeleton included) divided by n, as a geometric mean over 18 dev files. There are 9 families (english, C sources, dna, proteins, repetitive, iid over 4 and over 256 symbols, Fibonacci word, unary), each at 1 MiB and 16 MiB.
- **Fitness** = ops_per_char × (1 + 0.01 × (kernels without a claim + kernels with a loose claim)). Lower is better.
- **Where the operations go in the seed (v = 3, random bytes)**: about 116 ops/char in total. sort_sample takes 39, name_sample 9, sort_class 13 and merge 48. Repetitive texts recurse about 12 levels deep and need about 213 ops/char.

Ideas that usually pay off in this model:
- fewer radix passes, for example by sorting pairs or triples of small characters in one pass;
- avoiding the copy back after an odd number of passes;
- fusing naming with the last radix pass;
- a better merge, for example a loser tree, or exploiting the fact that, in DC3, residue 0 needs to be compared only once against the merged sample;
- cheaper rank lookups (`ridx` costs 2 loads);
- choosing v per recursion level;
- reusing buffers, which saves the stores spent initialising count arrays.


## background/DCV.md
# DC-v in brief

**Difference cover.** A difference cover D modulo v is a set such that every residue is a difference of two members of D. This code uses D3 = {1, 2}, D7 = {1, 2, 4} and D13 = {1, 2, 4, 10}. For any i and j, `l = dl[(i mod v)*v + (j mod v)] < v` is the least l with i+l and j+l both in the sample. Suffixes i and j therefore compare by their first l characters, then by the ranks of the sample suffixes i+l and j+l.

**Sample.** The sample positions are i with i mod v in D, up to `last[b]` for each block b. `last[b]` is the first position of that residue at or after n - v + 1. Its v-tuple is the only one in its block that contains the terminator 0. That makes the names of different blocks' ends unique, so the reduced string's suffixes never compare across block boundaries.

**Recursion.** When the names repeat, R (the names, block by block) is suffix-sorted recursively. Its alphabet is 1..names. The recursion depth is O(log n), and the sizes shrink by a factor of |D|/v (2/3, 3/7 or 4/13).

**Residue classes.** For residue r, d = dr[r] is the least l with r+l in D. Class r is sorted by (T[i..i+d), rank(i+d)):
- the sample-ordered list gives the rank order;
- then d stable passes over the characters;
- suffixes shorter than d (i + d > last) need no rank and go first.

**Merge.** The v sorted classes are merged with the comparator above.

The skeleton is in src/sa.c below the kernels; read it.

# Current program (the one to improve)
Fitness: -98.522 (1.8× vs the Seed, fitness_ops = 98.522)

Scores:
- fitness_ops = 98.522
- ir_per_char = 685.711
- loose = 0
- ops_per_char = 98.522
- peak_bytes_per_char = 22.5026
- top_v = 3
- unclaimed = 0

Evaluator feedback:
- [interface] interface rules ok
- [correctness] matches libsais on random texts and the dev corpus
- [opcount] (limit 40)
dna.1M              93.96 ops/char (depth 3; sort_sample 37.8, name_sample 14.5, sort_class 17.2, merge 11.9)
english.1M         117.49 ops/char (depth 7; sort_sample 50.1, name_sample 16.1, sort_class 22.1, merge 13.0)
fibonacci.1M       115.77 ops/char (depth 11; sort_sample 43.1, name_sample 19.7, sort_class 20.0, merge 16.1)
proteins.1M         82.15 ops/char (depth 2; sort_sample 34.3, name_sample 12.1, sort_class 15.4, merge 10.0)
rand256.1M          66.44 ops/char (depth 1; sort_sample 29.8, name_sample 9.2, sort_class 13.1, merge 7.4)
rand4.1M            81.00 ops/char (depth 2; sort_sample 32.1, name_sample 13.1, sort_class 14.7, merge 10.7)
repetitive.1M      117.13 ops/char (depth 8; sort_sample 48.2, name_sample 17.1, sort_class 21.6, merge 13.8)
sources.1M         114.31 ops/char (depth 6; sort_sample 48.1, name_sample 16.1, sort_class 21.4, merge 13.0)
unary.1M           116.18 ops/char (depth 12; sort_sample 42.9, name_sample 19.9, sort_class 19.9, merge 16.7)
dna.16M             93.57 ops/char (depth 3; sort_sample 37.2, name_sample 14.7, sort_class 17.0, merge 12.1)
english.16M        117.12 ops/char (depth 7; sort_sample 49.5, name_sample 16.3, sort_class 22.0, merge 13.2)
fibonacci.16M      116.41 ops/char (depth 14; sort_sample 43.1, name_sample 19.9, sort_class 20.0, merge 16.4)
proteins.16M        82.63 ops/char (depth 2; sort_sample 34.3, name_sample 12.5, sort_class 15.4, merge 10.2)
rand256.16M         65.00 ops/char (depth 1; sort_sample 28.3, name_sample 9.5, sort_class 12.6, merge 7.7)
rand4.16M           79.44 ops/char (depth 2; sort_sample 30.4, name_sample 13.4, sort_class 14.1, merge 11.1)
repetitive.16M     115.27 ops/char (depth 8; sort_sample 45.3, name_sample 18.2, sort_class 20.6, merge 14.7)
sources.16M        119.21 ops/char (depth 9; sort_sample 49.6, name_sample 17.1, sort_class 22.1, merge 13.8)
unary.16M          116.37 ops/char (depth 15; sort_sample 43.0, name_sample 20.0, sort_class 20.0, merge 16.5)
- [cachegrind] instructions/char geometric mean 685.7: english.1M 781.5 instr/char; dna.1M 654.8 instr/char; rand256.1M 448.2 instr/char; repetitive.1M 792.9 instr/char; unary.1M 833.6 instr/char

Evolve blocks: choose_v, use_base_case, base_case, sort_sample, bound_sort_sample, name_sample, bound_name_sample, sort_class, bound_sort_class, merge, bound_merge, helpers

```c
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
```

# Other programs, for inspiration (do not copy blindly)

## Program p00003
Fitness: -163.154 (1.09× vs the Seed, fitness_ops = 163.154)

Key scores: fitness_ops = 163.154; ir_per_char = 846.301; loose = 0; ops_per_char = 163.154; peak_bytes_per_char = 22.5026; top_v = 3

```c
/* EVOLVE-BLOCK-START choose_v */
    (void)n; (void)K; (void)depth;
    return 3;
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START use_base_case */
    (void)K; (void)depth;
    return n <= 16;
/* EVOLVE-BLOCK-END */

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

/* EVOLVE-BLOCK-START sort_sample */
    const int32_t *T = dc->T;
    int32_t n = dc->n, nR = dc->nR, K = dc->K, v = dc->v, nd = dc->nd;
    /* sample positions are exactly the i in [0, imax] with (i mod v) in D */
    uint32_t mask = 0;
    for (int b = 0; b < nd; b++) mask |= 1u << LD(dc->D, b);
    int32_t lo = n - v + 1 > 0 ? n - v + 1 : 0;
    int32_t imax = lo + v - 1;
    int32_t K1 = K + 1;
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

/* EVOLVE-BLOCK-START bound_sort_sample */
    double n = dc->n, nR = dc->nR, K = dc->K, v = dc->v;
    /* D loads + histogram scan (<= n + 2v text loads, 2 per (sample position, character))
     * + init and prefix sums of v count arrays + first pass (4/elem) + v-1 passes (5/elem) */
    return dc->nd + (n + 2.0 * v) + 2.0 * v * nR + 3.0 * v * (K + 1.0)
         + 4.0 * nR + 5.0 * (v - 1.0) * nR + 2.0 * nR;
/* EVOLVE-BLOCK-END */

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

/* EVOLVE-BLOCK-START bound_name_sample */
    double nR = dc->nR, v = dc->v;
    return nR * (1.0 + 2.0 * v + 3.0);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START sort_class */
    (void)rank;
    const int32_t *T = dc->T;
    int32_t n = dc->n, v = dc->v, nR = dc->nR, K = dc->K;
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

/* EVOLVE-BLOCK-START bound_sort_class */
    double v = dc->v, nR = dc->nR, K = dc->K;
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
    return 4.0 + 2.0 * m + 2.0 * nR + d * (9.0 * m + 3.0 * (K + 1.0)) + 2.0 * m;
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START merge */
    const int32_t *T = dc->T;
    int32_t n = dc->n, v = dc->v;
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

/* EVOLVE-BLOCK-START bound_merge */
    double n = dc->n, v = dc->v;
    return 2.0 * v + n * (3.0 + v * (3.0 + 1.0 + 2.0 * v + 6.0));
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START helpers */
/* (new static helper functions may go here) */
/* EVOLVE-BLOCK-END */

```

## Program p00011
Fitness: -91.4797 (1.94× vs the Seed, fitness_ops = 91.4797)

Key scores: fitness_ops = 91.4797; ir_per_char = 716.006; loose = 0; ops_per_char = 91.4797; peak_bytes_per_char = 22.5026; top_v = 3

```c
/* EVOLVE-BLOCK-START choose_v */
    (void)n; (void)K; (void)depth;
    return 3;
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START use_base_case */
    (void)K; (void)depth;
    return n <= 16;
/* EVOLVE-BLOCK-END */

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
    /* D loads; init + prefix sums of the counts; histogram scan (one text load per position,
     * 2 per (sample, digit)); first pass; later passes (src load, s_p text loads, 3) */
    double b = dc->nd + 3.0 * tot + jend + 2.0 * P * R;
    if (jend / s0 < nR) b += jend + 3.0 * R; else b += (s0 + 3.0) * R;
    b += (P - 1.0) * (4.0 * R) + (v - s0) * R;
    return b;
/* EVOLVE-BLOCK-END */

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

/* EVOLVE-BLOCK-START bound_name_sample */
    double nR = dc->nR, v = dc->v;
    return nR * (1.0 + 2.0 * v + 3.0);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START sort_class */
    (void)rank;
    const int32_t *T = dc->T;
    int32_t n = dc->n, v = dc->v, nR = dc->nR, K = dc->K;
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

/* EVOLVE-BLOCK-START bound_sort_class */
    double v = dc->v, nR = dc->nR, K = dc->K;
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
    return 4.0 + 2.0 * m + 2.0 * nR + d * (9.0 * m + 3.0 * (K + 1.0)) + 2.0 * m;
/* EVOLVE-BLOCK-END */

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

/* EVOLVE-BLOCK-START bound_merge */
    double n = dc->n, v = dc->v;
    if (dc->v == 3) return 8.0 + 6.0 * n;   /* 8 setup loads; per output 1 store + <= 5 loads */
    return 2.0 * v + n * (3.0 + v * (3.0 + 1.0 + 2.0 * v + 6.0));
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START helpers */
/* (new static helper functions may go here) */
/* EVOLVE-BLOCK-END */

```

## Program p00012
Fitness: -93.4676 (1.9× vs the Seed, fitness_ops = 93.4676)

Key scores: fitness_ops = 93.4676; ir_per_char = 607.806; loose = 0; ops_per_char = 93.4676; peak_bytes_per_char = 22.5026; top_v = 3

```c
/* EVOLVE-BLOCK-START choose_v */
    (void)n; (void)K; (void)depth;
    return 3;
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START use_base_case */
    (void)K; (void)depth;
    return n <= 16;
/* EVOLVE-BLOCK-END */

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

/* EVOLVE-BLOCK-START sort_sample */
    const int32_t *T = dc->T;
    int32_t n = dc->n, nR = dc->nR, K = dc->K, v = dc->v, nd = dc->nd;
    /* sample positions are exactly the i in [0, imax] with (i mod v) in D */
    uint32_t mask = 0;
    for (int b = 0; b < nd; b++) mask |= 1u << LD(dc->D, b);
    int32_t lo = n - v + 1 > 0 ? n - v + 1 : 0;
    int32_t imax = lo + v - 1;
    int32_t K1 = K + 1;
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

/* EVOLVE-BLOCK-START bound_sort_sample */
    double n = dc->n, nR = dc->nR, K = dc->K, v = dc->v;
    /* D loads + histogram scan (<= n + 2v text loads, 2 per (sample position, character))
     * + init and prefix sums of v count arrays + first pass (4/elem) + v-1 passes (5/elem) */
    return dc->nd + (n + 2.0 * v) + 2.0 * v * nR + 3.0 * v * (K + 1.0)
         + 4.0 * nR + 5.0 * (v - 1.0) * nR + 2.0 * nR;
/* EVOLVE-BLOCK-END */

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

/* EVOLVE-BLOCK-START bound_name_sample */
    double nR = dc->nR, v = dc->v;
    if (dc->v == 3) return 2.0 + 5.0 * nR;   /* 2 off loads; per position 1 + 3 loads + 1 store */
    return nR * (1.0 + 2.0 * v + 3.0);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START sort_class */
    (void)rank;
    const int32_t *T = dc->T;
    int32_t n = dc->n, v = dc->v, nR = dc->nR, K = dc->K;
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

/* EVOLVE-BLOCK-START bound_sort_class */
    double v = dc->v, nR = dc->nR, K = dc->K;
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
    return 4.0 + 2.0 * m + 2.0 * nR + d * (9.0 * m + 3.0 * (K + 1.0)) + 2.0 * m;
/* EVOLVE-BLOCK-END */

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

/* EVOLVE-BLOCK-START bound_merge */
    double n = dc->n, v = dc->v;
    if (dc->v == 3) return 8.0 + 6.0 * n;   /* 8 setup loads; per output 1 store + <= 5 loads */
    return 2.0 * v + n * (3.0 + v * (3.0 + 1.0 + 2.0 * v + 6.0));
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START helpers */
/* (new static helper functions may go here) */
/* EVOLVE-BLOCK-END */

```

# Task
Consider a different algorithm or a restructuring of the computation, not just micro-optimizations.

Propose one change that improves Fitness. Explain the idea in one paragraph, then give the edits in the required format.

# How to answer (you are a coding agent, not a chat model)
This section replaces the "Output format" above: you answer with files, not with edits in text.
You may read files, edit, compile and run commands. Work in a scratch directory of your own;
the Parent's full source is `parent.c` in this request directory, and the Problem directory
(build scripts, Evaluator stages, harness, background) is `/home/claude/dc3/problem`.

1. Copy `parent.c` to your scratch directory and make ONE coherent improvement, changing only
   the bodies of Evolve blocks (never the EVOLVE-BLOCK marker lines or code outside blocks).
2. Check your change before answering, using the Problem's quick tools if it has them
   (see `/home/claude/dc3/problem/AGENTS.md`).
3. Write the complete new source to `child.c` in this request directory, then `rationale.md`
   (one paragraph: the idea and why it should improve Fitness), then create an empty file `DONE`.
   If you cannot find an improvement, write the reason to `GIVEUP` instead.
