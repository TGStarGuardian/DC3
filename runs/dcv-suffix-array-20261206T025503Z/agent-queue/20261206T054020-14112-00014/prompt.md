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
(3, 7 or 13) evolve. Fitness is the cost per input character: array loads and stores plus 6x the
misses of a simulated 64 KiB LRU cache (geometric means over the dev corpus). A paper-style proof
must later bound the operations: every kernel states a claimed upper bound on its own operations,
checked on every call.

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
- **misses_per_char**: simulated cache misses divided by n, as a geometric mean over the 9 files of 1 MiB. Every `LD`/`ST` touches a model cache: fully associative, LRU, 1024 lines of 64 bytes (64 KiB). A touch of a line not in the cache is a miss. Sequential scans miss once per 16 int32 elements. Scattered accesses into an array much larger than the cache miss almost every time.
- **cost_per_char** = ops_per_char + 6 × misses_per_char. The factor 6 comes from a least-squares fit of time ≈ a·ops + b·misses to Ryzen 5 7600X timings. The fit is rough: errors are often around ±30%. It still says one miss costs about as much as 6 operations.
- **Fitness** = cost_per_char × (1 + 0.01 × (kernels without a claim + kernels with a loose claim)). Lower is better. Claimed bounds still cover operations only; misses are measured, not claimed.
- **Where the operations go in the seed (v = 3, random bytes)**: about 116 ops/char in total. sort_sample takes 39, name_sample 9, sort_class 13 and merge 48. Repetitive texts recurse about 12 levels deep and need about 213 ops/char.

Ideas that usually pay off in this model (fewer operations, and fewer scattered accesses to large arrays):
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
Fitness: -128.946 (1.29× vs the Seed, fitness_cost = 128.946)

Scores:
- cost_per_char = 128.946
- fitness_cost = 128.946
- fitness_ops = 63.4058
- ir_per_char = 412.278
- loose = 0
- misses_per_char = 10.9234
- ops_per_char = 63.4058
- peak_bytes_per_char = 19.9957
- top_v = 3
- unclaimed = 0

Evaluator feedback:
- [interface] interface rules ok
- [correctness] matches libsais on random texts and the dev corpus
- [opcount] nglish.1M          78.51 ops/char, 16.07 misses/char (depth 7; sort_sample 33.2, name_sample 3.8, sort_class 15.4, merge 10.0)
fibonacci.1M        69.54 ops/char, 10.84 misses/char (depth 11; sort_sample 25.9, name_sample 4.0, sort_class 13.1, merge 9.8)
proteins.1M         55.73 ops/char, 12.26 misses/char (depth 2; sort_sample 25.1, name_sample 2.8, sort_class 10.5, merge 6.9)
rand256.1M          43.65 ops/char, 10.72 misses/char (depth 1; sort_sample 17.7, name_sample 2.2, sort_class 9.2, merge 7.6)
rand4.1M            49.93 ops/char, 10.39 misses/char (depth 2; sort_sample 19.9, name_sample 2.8, sort_class 9.8, merge 7.1)
repetitive.1M       79.59 ops/char, 16.63 misses/char (depth 8; sort_sample 33.9, name_sample 3.9, sort_class 14.8, merge 10.6)
sources.1M          77.98 ops/char, 15.34 misses/char (depth 6; sort_sample 33.8, name_sample 3.8, sort_class 14.8, merge 10.0)
unary.1M            67.75 ops/char, 2.97 misses/char (depth 12; sort_sample 24.0, name_sample 4.0, sort_class 13.0, merge 9.9)
dna.16M             58.85 ops/char (depth 3; sort_sample 23.9, name_sample 3.2, sort_class 11.3, merge 7.8)
english.16M         78.87 ops/char (depth 7; sort_sample 33.9, name_sample 3.8, sort_class 15.2, merge 9.8)
fibonacci.16M       68.37 ops/char (depth 14; sort_sample 24.5, name_sample 4.0, sort_class 13.1, merge 9.9)
proteins.16M        55.12 ops/char (depth 2; sort_sample 24.6, name_sample 2.8, sort_class 10.5, merge 6.8)
rand256.16M         41.03 ops/char (depth 1; sort_sample 17.5, name_sample 2.2, sort_class 8.7, merge 5.7)
rand4.16M           51.00 ops/char (depth 2; sort_sample 21.5, name_sample 2.8, sort_class 9.2, merge 7.2)
repetitive.16M      80.87 ops/char (depth 8; sort_sample 35.6, name_sample 3.9, sort_class 13.8, merge 11.1)
sources.16M         82.93 ops/char (depth 9; sort_sample 36.9, name_sample 3.9, sort_class 15.2, merge 10.2)
unary.16M           66.79 ops/char (depth 15; sort_sample 23.1, name_sample 4.0, sort_class 13.0, merge 9.8)
- [cachegrind] instructions/char geometric mean 412.3: english.1M 464.1 instr/char; dna.1M 401.2 instr/char; rand256.1M 266.1 instr/char; repetitive.1M 486.7 instr/char; unary.1M 494.0 instr/char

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
    int32_t nR = dc->nR, K = dc->K, v = dc->v, nd = dc->nd;
    int32_t K1 = K + 1;
    /* pack w characters into one radix digit while (K+1)^w buckets stay <= nR */
    int32_t w = 1, B = K1;
    while (w < v && B <= nR / K1) { B *= K1; w++; }
    int32_t P = (v + w - 1) / w;                        /* number of passes */
    if (v == 3 && P == 3 && nR / 8 <= K1) {
        /* Large alphabet (nR <= 8 (K+1) + 7; deep recursion levels, where names are nearly
         * distinct): MSD instead of three LSD passes. One counting sort by the first
         * character T[i] (histogram and distribution both sweep the sample in text order),
         * then each bucket with >= 2 entries is refined by (T[i+1], T[i+2]) with a small
         * comparison sort. Most buckets are tiny, so the two LSD passes that gather T at
         * random positions and scatter into K-sized histograms and S (about 3 cache misses
         * per sample each) are replaced by a few cheap, mostly local comparisons. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        int32_t *cnt = sa_alloc(K1, sizeof(int32_t));
        for (int32_t c = 0; c < K1; c++) ST(cnt, c, 0);
        for (int32_t i = 1; i <= imax; i += 3) {
            if (i <= last0) { int32_t c = LD(T, i); ST(cnt, c, LD(cnt, c) + 1); }
            if (i + 1 <= last1) { int32_t c = LD(T, i + 1); ST(cnt, c, LD(cnt, c) + 1); }
        }
        { int32_t sum = 0;
          for (int32_t c = 0; c < K1; c++) { int32_t t = LD(cnt, c); ST(cnt, c, ~sum); sum += t; } }
        /* name flags (bit 31 of S, set iff the tuple differs from the previous entry's, read
         * by name_sample): bucket starts are complemented, so the first entry placed in a
         * bucket gets the flag at no extra operation; that settles every singleton bucket.
         * Larger buckets are sorted with flags masked off, then flagged by one scan. */
        for (int32_t i = 1; i <= imax; i += 3) {
            if (i <= last0) { int32_t c = LD(T, i), p = LD(cnt, c), f = 0; if (p < 0) { p = ~p; f = -2147483647 - 1; }
                              ST(cnt, c, p + 1); ST(S, p, i | f); }
            if (i + 1 <= last1) { int32_t c = LD(T, i + 1), p = LD(cnt, c), f = 0; if (p < 0) { p = ~p; f = -2147483647 - 1; }
                                  ST(cnt, c, p + 1); ST(S, p, (i + 1) | f); }
        }
        { int32_t st = 0;
          for (int32_t c = 0; c < K1; c++) {
              int32_t e = LD(cnt, c);
              if (e < 0) e = ~e;                  /* empty bucket: start still complemented */
              if (e - st >= 2) {
                  /* sort S[st..e) by (T[x+1], T[x+2]): insertion sort on runs of INS, then
                   * bottom-up merges (S <-> tmp, copied back if the level count is odd);
                   * second characters are loaded only when first ones tie */
                  int32_t s = st;
                  int32_t INS = 8;
                  for (int32_t r = s; r < e; r += INS) {
                      int32_t re = r + INS < e ? r + INS : e;
                      for (int32_t a = r + 1; a < re; a++) {
                          int32_t x = (LD(S, a) & 2147483647), x1 = LD(T, x + 1), x2 = 0, kx = 0;
                          int32_t j = a;
                          while (j > r) {
                              int32_t y = (LD(S, j - 1) & 2147483647), y1 = LD(T, y + 1);
                              if (y1 < x1) break;
                              if (y1 == x1) {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (LD(T, y + 2) <= x2) break;
                              }
                              ST(S, j, y); j--;
                          }
                          if (j != a) ST(S, j, x);
                      }
                  }
                  int32_t *src = S, *dst = tmp;
                  for (int32_t wd = INS; wd < e - s; wd *= 2) {
                      for (int32_t lo = s; lo < e; lo += 2 * wd) {
                          int32_t mid = lo + wd < e ? lo + wd : e, hi = mid + wd < e ? mid + wd : e;
                          int32_t p = lo, q = mid, k = lo;
                          int32_t x = 0, x1 = 0, x2 = 0, kx = 0, y = 0, y1 = 0, y2 = 0, ky = 0;
                          if (p < mid) { x = (LD(src, p) & 2147483647); x1 = LD(T, x + 1); }
                          if (q < hi) { y = (LD(src, q) & 2147483647); y1 = LD(T, y + 1); }
                          while (p < mid && q < hi) {
                              int yl;
                              if (y1 != x1) yl = y1 < x1;
                              else {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (!ky) { y2 = LD(T, y + 2); ky = 1; }
                                  yl = y2 < x2;
                              }
                              if (yl) {
                                  ST(dst, k, y); k++; q++; ky = 0;
                                  if (q < hi) { y = (LD(src, q) & 2147483647); y1 = LD(T, y + 1); }
                              } else {
                                  ST(dst, k, x); k++; p++; kx = 0;
                                  if (p < mid) { x = (LD(src, p) & 2147483647); x1 = LD(T, x + 1); }
                              }
                          }
                          while (p < mid) { ST(dst, k, x); k++; p++; if (p < mid) x = (LD(src, p) & 2147483647); }
                          while (q < hi) { ST(dst, k, y); k++; q++; if (q < hi) y = (LD(src, q) & 2147483647); }
                      }
                      int32_t *t = src; src = dst; dst = t;
                  }
                  if (src != S) for (int32_t k = s; k < e; k++) ST(S, k, LD(src, k));
                  /* flag scan: entry k is new iff (T[x+1], T[x+2]) differs from its predecessor's
                   * (the first characters tie in a bucket); second characters loaded lazily,
                   * each at most once; a store only where the stored flag is wrong */
                  int32_t pv = 0, p1 = 0, p2 = 0, kp = 0;
                  for (int32_t k = s; k < e; k++) {
                      int32_t y = LD(S, k), x = y & 2147483647, x1 = LD(T, x + 1), x2 = 0, kx = 0;
                      int isnew = 1;
                      if (k > s && x1 == p1) {
                          x2 = LD(T, x + 2); kx = 1;
                          if (!kp) p2 = LD(T, pv + 2);
                          isnew = x2 != p2;
                      }
                      if (isnew != (y < 0)) ST(S, k, isnew ? x | (-2147483647 - 1) : x);
                      pv = x; p1 = x1; p2 = x2; kp = kx;
                  }
              }
              st = e;
          } }
        sa_free(cnt);
        return;
    }
    if (v == 3 && P == 3) {
        /* DC3 with one character per digit. The three digit multisets {T[i+l] : i sample}
         * are unions of two residue classes of text positions: l = 2 takes residues 0, 1;
         * l = 1 residues 2, 0; l = 0 residues 1, 2. So one sweep over T[1..n) with one
         * histogram per residue (H0, H1, H2) gives all three pass histograms, and one sweep
         * over the buckets turns them into the three bucket-start arrays in place.
         * Corrections are free arithmetic: positions >= n hold 0 (counted by z_l), and
         * position 1 (residue 1) is not in the l = 2 multiset. */
        int32_t n = dc->n;
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        /* Name flags: bit 31 of each S entry is set iff its tuple differs from the previous
         * entry's (it starts a new name), so name_sample loads no text. Pass l = 2: an entry
         * is new iff it is the first placed in its bucket (bucket starts are stored
         * complemented). Later passes count the previous pass's flags in a group counter g;
         * next to each bucket counter sits the group of the last entry placed there, and an
         * entry is new iff that differs from its own group. Layout: pass l = 2 at c, pass
         * l = 1 at K1 + 2c, pass l = 0 at 3 K1 + 2c (last group at +1). */
        int32_t tot = 5 * K1, A1 = K1, A0 = 3 * K1;
        int32_t HI = -2147483647 - 1, LO = 2147483647;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        ST(cnt, 0, -1);                                 /* ~0: bucket 0 of pass l = 2 starts at 0 */
        {
            int32_t a = 1;
            for (int32_t j = 1; j < n; j++) {
                int32_t t = LD(T, j);
                int32_t c = a == 0 ? t : a == 1 ? A1 + 2 * t : A0 + 2 * t;
                ST(cnt, c, LD(cnt, c) + 1);
                a++; if (a == 3) a = 0;
            }
        }
        int32_t z2 = 0, z1 = 0, z0 = 0;    /* sample i with i + l >= n */
        for (int32_t i = last0; i >= 1; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        for (int32_t i = last1; i >= 2; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        int32_t t1 = LD(T, 1);
        {
            int32_t s2 = z2, s1 = z1, s0 = z0;
            for (int32_t c = 1; c <= K; c++) {
                int32_t h0 = LD(cnt, c), h1 = LD(cnt, A1 + 2 * c), h2 = LD(cnt, A0 + 2 * c);
                ST(cnt, c, ~s2); ST(cnt, A1 + 2 * c, s1); ST(cnt, A0 + 2 * c, s0);
                s2 += h0 + h1 - (c == t1); s1 += h2 + h0; s0 += h1 + h2;
            }
        }
        /* pass l = 2 straight from the sample positions into S */
        for (int32_t i = 1; i <= last0; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c), f = 0;
            if (p < 0) { p = ~p; f = HI; }
            ST(cnt, c, p + 1); ST(S, p, i | f);
        }
        for (int32_t i = 2; i <= last1; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c), f = 0;
            if (p < 0) { p = ~p; f = HI; }
            ST(cnt, c, p + 1); ST(S, p, i | f);
        }
        {
            int32_t g = 0;
            for (int32_t q = 0; q < nR; q++) {         /* l = 1: S -> tmp */
                int32_t x = LD(S, q);
                if (x < 0) g++;
                int32_t i = x & LO;
                int32_t c = A1 + 2 * LD(T, i + 1), p = LD(cnt, c), lg = LD(cnt, c + 1);
                ST(cnt, c, p + 1);
                if (lg != g) { ST(cnt, c + 1, g); i |= HI; }
                ST(tmp, p, i);
            }
        }
        {
            int32_t g = 0;
            for (int32_t q = 0; q < nR; q++) {         /* l = 0: tmp -> S */
                int32_t x = LD(tmp, q);
                if (x < 0) g++;
                int32_t i = x & LO;
                int32_t c = A0 + 2 * LD(T, i), p = LD(cnt, c), lg = LD(cnt, c + 1);
                ST(cnt, c, p + 1);
                if (lg != g) { ST(cnt, c + 1, g); i |= HI; }
                ST(S, p, i);
            }
        }
        sa_free(cnt);
        return;
    }
    if (v == 3) {
        /* DC3 with P <= 2 passes (pass 0 takes T[i+2] if P == 2, the whole tuple if P == 1;
         * pass 1 the pair T[i..i+2)). Both histograms come from one sliding-window sweep
         * over the text, which loads each character once instead of once per tuple. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* name flags in bit 31 of S as in the P == 3 path: the first pass's bucket starts are
         * complemented (first placed = new); with P == 2 the last pass's counters sit at
         * K1 + 2x with the group of the last entry placed there at K1 + 2x + 1 */
        int32_t HI = -2147483647 - 1, LO = 2147483647;
        int32_t B0 = P == 1 ? B : K1;
        int32_t tot = P == 1 ? B : K1 + 2 * B;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                if (P == 1) {
                    int32_t x = (c0 * K1 + c1) * K1 + c2;
                    ST(cnt, x, LD(cnt, x) + 1);
                } else {
                    ST(cnt, c2, LD(cnt, c2) + 1);
                    int32_t x = K1 + 2 * (c0 * K1 + c1);
                    ST(cnt, x, LD(cnt, x) + 1);
                }
            }
        }
        {
            int32_t sum = 0;
            for (int32_t c = 0; c < B0; c++) { int32_t t = LD(cnt, c); ST(cnt, c, ~sum); sum += t; }
            sum = 0;
            for (int32_t c = B0; c < tot; c += 2) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        }
        if (P == 1) {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                int32_t x = (c0 * K1 + c1) * K1 + c2;
                int32_t p = LD(cnt, x), f = 0;
                if (p < 0) { p = ~p; f = HI; }
                ST(cnt, x, p + 1); ST(S, p, i | f);
            }
        } else {
            for (int32_t i = 1; i <= last0; i += 3) {
                int32_t c = LD(T, i + 2), p = LD(cnt, c), f = 0;
                if (p < 0) { p = ~p; f = HI; }
                ST(cnt, c, p + 1); ST(tmp, p, i | f);
            }
            for (int32_t i = 2; i <= last1; i += 3) {
                int32_t c = LD(T, i + 2), p = LD(cnt, c), f = 0;
                if (p < 0) { p = ~p; f = HI; }
                ST(cnt, c, p + 1); ST(tmp, p, i | f);
            }
            int32_t g = 0;
            for (int32_t q = 0; q < nR; q++) {
                int32_t xi = LD(tmp, q);
                if (xi < 0) g++;
                int32_t i = xi & LO;
                int32_t x = K1 + 2 * (LD(T, i) * K1 + LD(T, i + 1));
                int32_t p = LD(cnt, x), lg = LD(cnt, x + 1);
                ST(cnt, x, p + 1);
                if (lg != g) { ST(cnt, x + 1, g); i |= HI; }
                ST(S, p, i);
            }
        }
        sa_free(cnt);
        return;
    }
    int32_t *cnt = sa_alloc(B, sizeof(int32_t));
    int32_t *src = S, *dst = (P & 1) ? S : tmp;        /* parity: the last pass lands in S */
    int32_t hi = v;                                     /* group covers characters [lo, hi) */
    for (int32_t p = 0; p < P; p++) {
        int32_t g = (p == 0) ? v - (P - 1) * w : w;
        int32_t lo = hi - g;
        int32_t Bg = 1;
        for (int32_t t = 0; t < g; t++) Bg *= K1;
        for (int32_t c = 0; c < Bg; c++) ST(cnt, c, 0);
        /* histogram straight from the sample positions (order does not matter) */
        for (int b = 0; b < nd; b++) {
            int32_t last = LD(dc->last, b);
            for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                ST(cnt, c, LD(cnt, c) + 1);
            }
        }
        int32_t sum = 0;
        for (int32_t c = 0; c < Bg; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        if (p == 0) {
            for (int b = 0; b < nd; b++) {
                int32_t last = LD(dc->last, b);
                for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                    int32_t c = 0;
                    for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                    int32_t q = LD(cnt, c);
                    ST(cnt, c, q + 1);
                    ST(dst, q, i);
                }
            }
        } else {
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(src, q);
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                int32_t x = LD(cnt, c);
                ST(cnt, c, x + 1);
                ST(dst, x, i);
            }
        }
        src = dst; dst = (dst == S) ? tmp : S;
        hi = lo;
    }
    sa_free(cnt);
/* EVOLVE-BLOCK-END */
}

/* Claimed upper bound on the operations of one sort_sample call (SA_NO_CLAIM if none). */
static double bound_sort_sample(const dc_t *dc) {
/* EVOLVE-BLOCK-START bound_sort_sample */
    double nR = dc->nR, K1 = dc->K + 1.0, v = dc->v, nd = dc->nd;
    double w = 1, B = K1;
    while (w < v && B * K1 <= nR) { B *= K1; w++; }
    double P = 1;
    while (P * w < v) P++;
    if (dc->v == 3 && P == 3 && (double)(dc->nR / 8) <= K1) {
        /* MSD path: 2 last loads; K1 zero stores, 2 K1 prefix sums, K1 bucket-end loads;
         * histogram 3 and distribution 4 per sample. Refinement, per element of a bucket:
         * insertion sort of a run of m <= 8 costs <= (m-1) (3 key loads + 1 store) plus
         * <= m(m-1)/2 comparisons of 4 ops (load y, T[y+1], T[y+2], store), i.e.
         * (m-1)(2m+4)/m <= 18 per element; each merge level 4 per element (list load,
         * T[x+1], T[x+2], store), levels <= L = #{t >= 0 : 8 * 2^t < nR}; copy back 2; flag scan 4 (list load,
         * T[x+1], T[x+2] each loaded at most once, <= 1 store). */
        double L = 0, wd = 8;
        while (wd < nR) { wd *= 2; L++; }
        return 2.0 + 4.0 * K1 + nR * (31.0 + 4.0 * L);
    }
    if (dc->v == 3 && P == 3) {
        /* 2 last loads + 5K1 + 1 init + 3 per text position in [1, n) + 1 (T[1])
         * + 6 per bucket 1..K + per sample 4 (pass l = 2) and 7 + 7 (later passes: list,
         * text, counter, last group loads; counter, <= 1 group and list stores) */
        double n = dc->n, K = dc->K;
        return 4.0 + 5.0 * K1 + 3.0 * (n - 1.0) + 6.0 * K + 18.0 * nR;
    }
    if (dc->v == 3) {
        /* P <= 2: 2 last loads; init, then 2 per bucket for prefix sums (tot buckets);
         * sweep <= n + 3 text loads (sample positions are <= n + 1) and 2 per histogram per
         * sample. P == 1: a second sweep, 3 per sample. P == 2: 4 per sample (pass 0) and
         * 6 per sample (pass 1). */
        double n = dc->n;
        if (P == 1) return 2.0 + 3.0 * B + 2.0 * (n + 3.0) + 5.0 * nR;
        /* P == 2: init K1 + 2B, prefix sums 2 (K1 + B); per sample 4 (histograms), 4 (pass 0)
         * and 8 (pass 1: list, 2 text, counter, group loads; counter, <= 1 group, S stores) */
        return 2.0 + 3.0 * K1 + 4.0 * B + (n + 3.0) + 16.0 * nR;
    }
    double g0 = v - (P - 1) * w, B0 = 1;
    for (double t = 0; t < g0; t++) B0 *= K1;
    /* per element: count (w+2) and distribute (w+3, +1 for loading src after pass 1) per pass */
    return nR * (2.0 * v + 5.0 * P + (P - 1.0)) + 3.0 * (B0 + (P - 1.0) * B) + 2.0 * nd * (P + 1.0);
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
        /* every DC3 path of sort_sample flags new tuples in bit 31 of S, so names are
         * prefix counts of the flags: one load of S and one store per sample */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        int32_t name = 0;
        for (int32_t q = 0; q < nR; q++) {
            int32_t x = LD(S, q);
            if (x < 0) name++;
            int32_t i = x & 2147483647;
            ST(R, (i % 3 == 1 ? o0 : o1) + i / 3, name);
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
    /* DC3 (flags in S): 2 offset loads, then per sample 1 load of S and 1 store */
    if (dc->v == 3) return 2.0 + 2.0 * nR;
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
                int32_t j = LD(S, q) & 2147483647;      /* strip sort_sample's name flag */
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
            int32_t j = LD(S, q) & 2147483647;
            if (j % 3 == 1 && j - 1 < n) {
                int32_t i = j - 1;
                int32_t c = LD(T, i), p = LD(cnt, c);
                ST(cnt, c, p + 1); ST(out, p, i); m++;
            }
        }
        sa_free(cnt);
        return m;
    }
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
        /* Run keys: both lists are in suffix order, so their first characters, and their
         * character pairs (T[x], T[x+1]), are non-decreasing. On large texts with a small
         * alphabet each list is a few long runs of equal keys. At the start of a run its key
         * is loaded once and the run end is found by galloping + binary search over the list
         * (O(log) probes per run), so heads inside a run load no characters at all (T[i] and,
         * with pair keys, T[i+1]: scattered accesses that almost always miss). Pair keys
         * (w = 2) when (K+1)^2 <= n / 64, else single characters (w = 1). */
        int32_t K1 = dc->K + 1;
        int32_t w = 0;
        if (n >= 16384 && K1 <= n / 8) w = (K1 <= 46340 && K1 * K1 <= n / 4) ? 2 : 1;
        int32_t ea = 0, eb = 0;                         /* current run ends */
        if (m0 > 0) i = LD(L0, 0);
        if (m1 > 0) j = LD(L1, 0);
        while (p0 < m0 && p1 < m1) {
            if (w) {
                if (p0 == ea) {
                    a0 = LD(T, i); if (w == 2) a1 = LD(T, i + 1);
                    {   /* run end: galloping (probes p0+1, +2, +4, ...) then binary search; for a
                     * run of length len <= 2 ceil(log2 len) + 1 probes of 1 + w loads */
                    int32_t lo = p0, hi = m0, step = 1;
                    for (;;) {
                        if (step >= m0 - lo) break;
                        int32_t q = lo + step, x = LD(L0, q);
                        if (LD(T, x) != a0 || (w == 2 && LD(T, x + 1) != a1)) { hi = q; break; }
                        lo = q; step *= 2;
                    }
                    while (hi - lo > 1) {
                        int32_t mid = lo + (hi - lo) / 2, x = LD(L0, mid);
                        if (LD(T, x) == a0 && (w != 2 || LD(T, x + 1) == a1)) lo = mid; else hi = mid;
                    }
                    ea = hi;
                    }
                }
                if (p1 == eb) {
                    b0 = LD(T, j); if (w == 2) b1 = LD(T, j + 1);
                    {   /* run end: galloping (probes p1+1, +2, +4, ...) then binary search; for a
                     * run of length len <= 2 ceil(log2 len) + 1 probes of 1 + w loads */
                    int32_t lo = p1, hi = m1, step = 1;
                    for (;;) {
                        if (step >= m1 - lo) break;
                        int32_t q = lo + step, x = LD(L1, q);
                        if (LD(T, x) != b0 || (w == 2 && LD(T, x + 1) != b1)) { hi = q; break; }
                        lo = q; step *= 2;
                    }
                    while (hi - lo > 1) {
                        int32_t mid = lo + (hi - lo) / 2, x = LD(L1, mid);
                        if (LD(T, x) == b0 && (w != 2 || LD(T, x + 1) == b1)) lo = mid; else hi = mid;
                    }
                    eb = hi;
                    }
                }
            } else {
                if (!(fi & 1u)) { a0 = LD(T, i); fi |= 1u; }
                if (!(fj & 1u)) { b0 = LD(T, j); fj |= 1u; }
            }
            int less;                                   /* sample head j < class-0 head i? */
            if (b0 != a0) less = b0 < a0;
            else if (j % 3 == 1) {
                if (!(fj & 4u)) { rj = LD(rank, o1 + (j + 1) / 3); fj |= 4u; }
                if (!(fi & 4u)) { r1 = LD(rank, o0 + (i + 1) / 3); fi |= 4u; }
                less = rj < r1;
            } else {
                if (w != 2) {
                    if (!(fj & 2u)) { b1 = LD(T, j + 1); fj |= 2u; }
                    if (!(fi & 2u)) { a1 = LD(T, i + 1); fi |= 2u; }
                }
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
        /* 6 setup loads; per output 1 store + 1 list load; keys loaded at most once per head
         * (plain path):
         * class 0 has 4 (T[i], T[i+1], rank(i+1), rank(i+2)), a residue-1 sample head 2
         * (T[j], rank(j+1)), a residue-2 sample head 3 (T[j], T[j+1], rank(j+2)). */
        double n0 = (double)((dc->n + 2) / 3), n1 = (double)((dc->n + 1) / 3), n2 = (double)(dc->n / 3);
        double K1 = dc->K + 1.0;
        if (dc->n >= 16384 && dc->K + 1 <= dc->n / 8) {
            /* run keys of w characters: heads load no characters (class 0: rank(i+1),
             * rank(i+2) and, if w == 1, T[i+1]; residue-1 sample head: rank(j+1); residue-2:
             * rank(j+2) and, if w == 1, T[j+1]). A list of m entries has at most
             * R = min(m, #keys) runs (#keys = K for w = 1, K (K+1) for w = 2: first characters
             * are >= 1); per run w key loads and <= 2 floor(log2 len) + 1 probes of 1 + w loads
             * (galloping matches at offsets 2^k - 1 <= len - 1, one mismatch, then a binary
             * search over 2^k). As log2 is concave and the run lengths sum to m, the probes of a
             * list total <= R (2 log2(m / R) + 1) <= R (2 t + 1) with R 2^t >= m. */
            double w = (dc->K + 1 <= 46340 && (dc->K + 1) * (dc->K + 1) <= dc->n / 4) ? 2.0 : 1.0;
            double keys = w == 2.0 ? (K1 - 1.0) * K1 : K1 - 1.0;
            double runs = 0;
            for (int l = 0; l < 2; l++) {
                double m = l == 0 ? n0 : n1 + n2;
                double R = keys < m ? keys : m, t = 0, pw = R;
                if (R < 1.0) continue;
                while (pw < m) { pw *= 2; t++; }
                runs += R * (w + (1.0 + w) * (2.0 * t + 1.0));
            }
            return 6.0 + 2.0 * n + (4.0 - w) * n0 + 1.0 * n1 + (3.0 - w) * n2 + runs;
        }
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
```

# Other programs, for inspiration (do not copy blindly)

## Program p00044
Fitness: -116.271 (1.43× vs the Seed, fitness_cost = 116.271)

Key scores: cost_per_char = 116.271; fitness_cost = 116.271; fitness_ops = 64.4175; ir_per_char = 457.389; loose = 0; misses_per_char = 8.6423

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
    int32_t nR = dc->nR, K = dc->K, v = dc->v, nd = dc->nd;
    int32_t K1 = K + 1;
    /* pack w characters into one radix digit while (K+1)^w buckets stay <= nR */
    int32_t w = 1, B = K1;
    while (w < v && B <= nR / K1) {
        /* DC3: one pass over a whole-triple key is taken only while its tagged bucket array
         * (2 (K+1)^3 words) stays near cache size; beyond that every histogram update, bucket
         * cursor and scattered store into S misses (about 3 misses per sample), and two
         * key-carrying passes (T[i+2], then the pair) are cheaper. */
        if (v == 3 && w == 2 && B > 65536 / K1) break;
        B *= K1; w++;
    }
    int32_t P = (v + w - 1) / w;                        /* number of passes */
    if (v == 3 && P == 3 && nR / 8 <= K1) {
        /* Large alphabet (nR <= 8 (K+1) + 7; deep recursion levels, where names are nearly
         * distinct): MSD instead of three LSD passes. One counting sort by the first
         * character T[i] (histogram and distribution both sweep the sample in text order),
         * then each bucket with >= 2 entries is refined by (T[i+1], T[i+2]) with a small
         * comparison sort. Most buckets are tiny, so the two LSD passes that gather T at
         * random positions and scatter into K-sized histograms and S (about 3 cache misses
         * per sample each) are replaced by a few cheap, mostly local comparisons. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* Names this large make cnt[T[i]] and the scatter into S cache misses (about 3 per
         * sample). For 2^14 <= K < 2^18 the first-character sort is instead an LSD radix
         * sort on the two halves of T[i] (<= 512 buckets each): pass 0 streams (i, T[i]) pairs
         * into a pair buffer, pass 1 streams them into S. Both passes write into <= 512
         * sequential streams that stay in cache. Pass 1 tags an entry whose T[i] equals its
         * predecessor's as -i (per high bucket, the low digit last put there), so the
         * buckets of equal first characters are the runs of tagged entries. */
        int32_t kb = 0;
        while (kb < 31 && (K >> kb) > 0) kb++;
        int two = kb > 14 && kb <= 18;
        int32_t wb = (kb + 1) / 2, W = (int32_t)1 << wb, M = W - 1;
        int32_t *cnt;
        if (two) {
            cnt = sa_alloc(3 * W, sizeof(int32_t));
            for (int32_t c = 0; c < 3 * W; c++) ST(cnt, c, 0);
            for (int32_t i = 1; i <= imax; i++) {
                if (i % 3 == 0 || (i % 3 == 1 ? i > last0 : i > last1)) continue;
                int32_t c = LD(T, i), lo = c & M, h = W + (c >> wb);
                ST(cnt, lo, LD(cnt, lo) + 1); ST(cnt, h, LD(cnt, h) + 1);
            }
            { int32_t s0 = 0, s1 = 0;
              for (int32_t c = 0; c < W; c++) {
                  int32_t t0 = LD(cnt, c), t1 = LD(cnt, W + c);
                  ST(cnt, c, s0); ST(cnt, W + c, s1); s0 += t0; s1 += t1;
              } }
            int32_t *pr = sa_alloc(nR, 2 * sizeof(int32_t));
            for (int32_t i = 1; i <= imax; i++) {
                if (i % 3 == 0 || (i % 3 == 1 ? i > last0 : i > last1)) continue;
                int32_t c = LD(T, i), lo = c & M, p = LD(cnt, lo);
                ST(cnt, lo, p + 1); ST(pr, 2 * p, i); ST(pr, 2 * p + 1, c);
            }
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(pr, 2 * q), c = LD(pr, 2 * q + 1);
                int32_t h = c >> wb, p = LD(cnt, W + h), lo = (c & M) + 1;
                ST(cnt, W + h, p + 1);
                if (LD(cnt, 2 * W + h) == lo) i = -i; else ST(cnt, 2 * W + h, lo);
                ST(S, p, i);
            }
            sa_free(pr);
        } else {
            /* First-character bucketing by linked lists instead of a counting sort: cnt
             * holds pairs (count, head) per character. One sweep over the sample in text
             * order pushes each position onto its bucket (the old head goes to nx, indexed by
             * the sample's text-order index, so nx is written sequentially); one sweep over
             * the buckets then writes S sequentially, following nx only inside buckets with
             * >= 2 entries. Names are nearly distinct here, so this replaces three random
             * accesses per sample (histogram, bucket cursor, scattered S store) by one.
             * cnt[c] is then rewritten to the end of bucket c (c <= 2c: no unread pair is
             * overwritten). */
            cnt = sa_alloc(2 * K1, sizeof(int32_t));
            int32_t *nx = sa_alloc(2 * (imax / 3) + 2, sizeof(int32_t));
            for (int32_t c = 0; c < K1; c++) ST(cnt, 2 * c, 0);
            for (int32_t i = 1; i <= imax; i += 3) {
                int32_t k = 2 * (i / 3);
                if (i <= last0) {
                    int32_t c = LD(T, i), m = LD(cnt, 2 * c);
                    if (m) ST(nx, k, LD(cnt, 2 * c + 1));
                    ST(cnt, 2 * c + 1, i); ST(cnt, 2 * c, m + 1);
                }
                if (i + 1 <= last1) {
                    int32_t c = LD(T, i + 1), m = LD(cnt, 2 * c);
                    if (m) ST(nx, k + 1, LD(cnt, 2 * c + 1));
                    ST(cnt, 2 * c + 1, i + 1); ST(cnt, 2 * c, m + 1);
                }
            }
            { int32_t pos = 0;
              for (int32_t c = 0; c < K1; c++) {
                  int32_t m = LD(cnt, 2 * c);
                  if (m) {
                      int32_t x = LD(cnt, 2 * c + 1);
                      for (int32_t t = 0; t < m; t++) {
                          ST(S, pos, x); pos++;
                          if (t + 1 < m) x = LD(nx, 2 * (x / 3) + (x % 3 == 2));
                      }
                  }
                  ST(cnt, c, pos);
              } }
            sa_free(nx);
        }
        { int32_t st = 0, c = 0;
          while (st < nR) {
              int32_t e;
              if (two) {
                  e = st + 1;
                  while (e < nR) { int32_t y = LD(S, e); if (y >= 0) break; ST(S, e, -y); e++; }
              } else { e = LD(cnt, c); c++; }
              if (e - st == 2) {
                  /* a pair: one comparison sorts and tags it (second characters only on a
                   * tie of the first ones) */
                  int32_t x = LD(S, st), y = LD(S, st + 1);
                  int32_t x1 = LD(T, x + 1), y1 = LD(T, y + 1);
                  if (x1 != y1) {
                      if (y1 < x1) { ST(S, st, y); ST(S, st + 1, x); }
                  } else {
                      int32_t x2 = LD(T, x + 2), y2 = LD(T, y + 2);
                      if (y2 < x2) { ST(S, st, y); ST(S, st + 1, x); }
                      else if (y2 == x2) ST(S, st + 1, -y);
                  }
              } else if (e - st >= 3) {
                  /* sort S[st..e) by (T[x+1], T[x+2]): insertion sort on runs of INS, then
                   * bottom-up merges (S <-> tmp, copied back if the level count is odd);
                   * second characters are loaded only when first ones tie */
                  int32_t s = st;
                  int32_t INS = 8;
                  for (int32_t r = s; r < e; r += INS) {
                      int32_t re = r + INS < e ? r + INS : e;
                      for (int32_t a = r + 1; a < re; a++) {
                          int32_t x = LD(S, a), x1 = LD(T, x + 1), x2 = 0, kx = 0;
                          int32_t j = a;
                          while (j > r) {
                              int32_t y = LD(S, j - 1), y1 = LD(T, y + 1);
                              if (y1 < x1) break;
                              if (y1 == x1) {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (LD(T, y + 2) <= x2) break;
                              }
                              ST(S, j, y); j--;
                          }
                          if (j != a) ST(S, j, x);
                      }
                  }
                  int32_t *src = S, *dst = tmp;
                  for (int32_t wd = INS; wd < e - s; wd *= 2) {
                      for (int32_t lo = s; lo < e; lo += 2 * wd) {
                          int32_t mid = lo + wd < e ? lo + wd : e, hi = mid + wd < e ? mid + wd : e;
                          int32_t p = lo, q = mid, k = lo;
                          int32_t x = 0, x1 = 0, x2 = 0, kx = 0, y = 0, y1 = 0, y2 = 0, ky = 0;
                          if (p < mid) { x = LD(src, p); x1 = LD(T, x + 1); }
                          if (q < hi) { y = LD(src, q); y1 = LD(T, y + 1); }
                          while (p < mid && q < hi) {
                              int yl;
                              if (y1 != x1) yl = y1 < x1;
                              else {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (!ky) { y2 = LD(T, y + 2); ky = 1; }
                                  yl = y2 < x2;
                              }
                              if (yl) {
                                  ST(dst, k, y); k++; q++; ky = 0;
                                  if (q < hi) { y = LD(src, q); y1 = LD(T, y + 1); }
                              } else {
                                  ST(dst, k, x); k++; p++; kx = 0;
                                  if (p < mid) { x = LD(src, p); x1 = LD(T, x + 1); }
                              }
                          }
                          while (p < mid) { ST(dst, k, x); k++; p++; if (p < mid) x = LD(src, p); }
                          while (q < hi) { ST(dst, k, y); k++; q++; if (q < hi) y = LD(src, q); }
                      }
                      int32_t *t = src; src = dst; dst = t;
                  }
                  if (src != S) for (int32_t k = s; k < e; k++) ST(S, k, LD(src, k));
                  /* tag for name_sample: a sample whose tuple equals its predecessor's is
                   * stored as -i (keys were just touched by the sort: mostly cache hits) */
                  { int32_t y = LD(S, s), p1 = LD(T, y + 1), p2 = LD(T, y + 2);
                    for (int32_t k = s + 1; k < e; k++) {
                        y = LD(S, k);
                        int32_t y1 = LD(T, y + 1), y2 = LD(T, y + 2);
                        if (y1 == p1 && y2 == p2) ST(S, k, -y);
                        p1 = y1; p2 = y2;
                    } }
              }
              st = e;
          } }
        sa_free(cnt);
        return;
    }
    if (v == 3 && P == 3) {
        /* DC3 with one character per digit. The three digit multisets {T[i+l] : i sample}
         * are unions of two residue classes of text positions: l = 2 takes residues 0, 1;
         * l = 1 residues 2, 0; l = 0 residues 1, 2. So one sweep over T[1..n) with one
         * histogram per residue (H0, H1, H2) gives all three pass histograms, and one sweep
         * over the buckets turns them into the three bucket-start arrays in place.
         * Corrections are free arithmetic: positions >= n hold 0 (counted by z_l), and
         * position 1 (residue 1) is not in the l = 2 multiset. */
        int32_t n = dc->n;
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        /* cnt layout: [0, K1) pass l = 2 bucket starts; passes l = 1 and l = 0 use pairs
         * (bucket start, group tag of the last entry put there) at K1 + 2c and 3K1 + 2c.
         * The tags mark entries whose key so far equals their predecessor's (stored as -i),
         * so in S a sample whose tuple equals its predecessor's is -i and name_sample needs
         * no text loads. */
        int32_t K3 = 3 * K1, tot = 5 * K1;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        /* The three residue histograms are counted in a separate compact array h3[3t + a]
         * (the three counts of one character share a cache line), so the text sweep touches
         * one line per character instead of three lines spread over the 5 (K+1) words of cnt.
         * cnt then needs zeroing only in its tag slots and the c = 0 bucket starts; the prefix
         * sweep reads h3 and writes the bucket starts of cnt. */
        int32_t *h3 = sa_alloc(3 * K1, sizeof(int32_t));
        for (int32_t c = 0; c < 3 * K1; c++) ST(h3, c, 0);
        for (int32_t c = 0; c < K1; c++) { ST(cnt, K1 + 2 * c + 1, 0); ST(cnt, K3 + 2 * c + 1, 0); }
        ST(cnt, 0, 0); ST(cnt, K1, 0); ST(cnt, K3, 0);
        {
            int32_t a = 1;
            for (int32_t j = 1; j < n; j++) {
                int32_t c = 3 * LD(T, j) + a;
                ST(h3, c, LD(h3, c) + 1);
                a++; if (a == 3) a = 0;
            }
        }
        int32_t z2 = 0, z1 = 0, z0 = 0;    /* sample i with i + l >= n */
        for (int32_t i = last0; i >= 1; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        for (int32_t i = last1; i >= 2; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        int32_t t1 = LD(T, 1);
        {
            int32_t s2 = z2, s1 = z1, s0 = z0;
            for (int32_t c = 1; c <= K; c++) {
                int32_t h0 = LD(h3, 3 * c), h1 = LD(h3, 3 * c + 1), h2 = LD(h3, 3 * c + 2);
                ST(cnt, c, s2); ST(cnt, K1 + 2 * c, s1); ST(cnt, K3 + 2 * c, s0);
                s2 += h0 + h1 - (c == t1); s1 += h2 + h0; s0 += h1 + h2;
            }
        }
        sa_free(h3);
        if (nR >= 16384) {
            /* Key carrying (large levels, where gathering T at scattered sample positions
             * misses): pass l = 2 slides a window over the text in text order and writes
             * (i, T[i+1], T[i]) triples into A; pass l = 1 reads its digit from A
             * sequentially and writes (i or -i, T[i]) pairs into Bq; pass l = 0 reads Bq.
             * No pass gathers T at scattered positions. */
            int32_t imax = last0 > last1 ? last0 : last1;
            if (K1 <= 46340) {
                /* (K+1)^2 <= 2^31 - 1: the two carried characters pack into one word
                 * T[i+1] K1 + T[i], so A holds pairs (8 bytes per entry instead of 12):
                 * one store fewer in pass l = 2, one load fewer in pass l = 1, and fewer
                 * cache lines streamed and scattered into. */
                int32_t *A = sa_alloc(nR, 2 * sizeof(int32_t));
                {
                    int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
                    for (int32_t i = 1; i <= imax; i++) {
                        c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                        rho++; if (rho == 3) rho = 0;
                        if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                        int32_t p = LD(cnt, c2);
                        ST(cnt, c2, p + 1);
                        ST(A, 2 * p, i); ST(A, 2 * p + 1, c1 * K1 + c0);
                    }
                }
                int32_t *Bq = sa_alloc(nR, 2 * sizeof(int32_t));
                {                                       /* l = 1: A -> Bq */
                    int32_t g2 = 0, e = LD(cnt, 0);
                    for (int32_t q = 0; q < nR; q++) {
                        while (q >= e) { g2++; e = LD(cnt, g2); }
                        int32_t i = LD(A, 2 * q), y = LD(A, 2 * q + 1);
                        int32_t c = K1 + 2 * (y / K1), p = LD(cnt, c);
                        ST(cnt, c, p + 1);
                        if (LD(cnt, c + 1) == g2 + 1) i = -i; else ST(cnt, c + 1, g2 + 1);
                        ST(Bq, 2 * p, i); ST(Bq, 2 * p + 1, y % K1);
                    }
                }
                sa_free(A);
                {                                       /* l = 0: Bq -> S */
                    int32_t g = 0;
                    for (int32_t q = 0; q < nR; q++) {
                        int32_t i = LD(Bq, 2 * q);
                        if (i > 0) g++; else i = -i;
                        int32_t c = K3 + 2 * LD(Bq, 2 * q + 1), p = LD(cnt, c);
                        ST(cnt, c, p + 1);
                        if (LD(cnt, c + 1) == g) i = -i; else ST(cnt, c + 1, g);
                        ST(S, p, i);
                    }
                }
                sa_free(Bq);
                sa_free(cnt);
                return;
            }
            int32_t *A = sa_alloc(nR, 3 * sizeof(int32_t));
            {
                int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
                for (int32_t i = 1; i <= imax; i++) {
                    c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                    rho++; if (rho == 3) rho = 0;
                    if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                    int32_t p = LD(cnt, c2);
                    ST(cnt, c2, p + 1);
                    ST(A, 3 * p, i); ST(A, 3 * p + 1, c1); ST(A, 3 * p + 2, c0);
                }
            }
            int32_t *Bq = sa_alloc(nR, 2 * sizeof(int32_t));
            {                                           /* l = 1: A -> Bq */
                int32_t g2 = 0, e = LD(cnt, 0);
                for (int32_t q = 0; q < nR; q++) {
                    while (q >= e) { g2++; e = LD(cnt, g2); }
                    int32_t i = LD(A, 3 * q);
                    int32_t c = K1 + 2 * LD(A, 3 * q + 1), p = LD(cnt, c);
                    ST(cnt, c, p + 1);
                    if (LD(cnt, c + 1) == g2 + 1) i = -i; else ST(cnt, c + 1, g2 + 1);
                    ST(Bq, 2 * p, i); ST(Bq, 2 * p + 1, LD(A, 3 * q + 2));
                }
            }
            sa_free(A);
            {                                           /* l = 0: Bq -> S */
                int32_t g = 0;
                for (int32_t q = 0; q < nR; q++) {
                    int32_t i = LD(Bq, 2 * q);
                    if (i > 0) g++; else i = -i;
                    int32_t c = K3 + 2 * LD(Bq, 2 * q + 1), p = LD(cnt, c);
                    ST(cnt, c, p + 1);
                    if (LD(cnt, c + 1) == g) i = -i; else ST(cnt, c + 1, g);
                    ST(S, p, i);
                }
            }
            sa_free(Bq);
            sa_free(cnt);
            return;
        }
        /* pass l = 2 straight from the sample positions into S */
        for (int32_t i = 1; i <= last0; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(S, p, i);
        }
        for (int32_t i = 2; i <= last1; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(S, p, i);
        }
        {                                               /* l = 1: S -> tmp */
            /* cnt[c] now ends bucket c of pass l = 2, so a cursor gives the group T[i+2] */
            int32_t g2 = 0, e = LD(cnt, 0);
            for (int32_t q = 0; q < nR; q++) {
                while (q >= e) { g2++; e = LD(cnt, g2); }
                int32_t i = LD(S, q);
                int32_t c = K1 + 2 * LD(T, i + 1), p = LD(cnt, c);
                ST(cnt, c, p + 1);
                if (LD(cnt, c + 1) == g2 + 1) i = -i; else ST(cnt, c + 1, g2 + 1);
                ST(tmp, p, i);
            }
        }
        {                                               /* l = 0: tmp -> S */
            int32_t g = 0;                              /* group of (T[i+1], T[i+2]) in tmp */
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(tmp, q);
                if (i > 0) g++; else i = -i;
                int32_t c = K3 + 2 * LD(T, i), p = LD(cnt, c);
                ST(cnt, c, p + 1);
                if (LD(cnt, c + 1) == g) i = -i; else ST(cnt, c + 1, g);
                ST(S, p, i);
            }
        }
        sa_free(cnt);
        return;
    }
    if (v == 3) {
        /* DC3 with P <= 2 passes (pass 0 takes T[i+2] if P == 2, the whole tuple if P == 1;
         * pass 1 the pair T[i..i+2)). Both histograms come from one sliding-window sweep
         * over the text, which loads each character once instead of once per tuple. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* Narrow character range (e.g. the byte text of DNA, 'A'..'T'): if all characters lie
         * in [mn, mn + 19], shifting them to 1..20 (0 stays the terminator) makes the whole
         * triple one digit of <= 21^3 buckets, so P == 2 becomes P == 1. The range check
         * sweeps the text and stops as soon as the range exceeds the limit, so on wide
         * alphabets it costs only a few loads. */
        int32_t sh = 0;
        if (P == 2) {
            int32_t n = dc->n, mn = LD(T, 0), mx = mn, ok = 1;
            for (int32_t j = 1; j < n; j++) {
                int32_t c = LD(T, j);
                if (c < mn) mn = c;
                if (c > mx) mx = c;
                if (mx - mn > 19) { ok = 0; break; }
            }
            int32_t Kc = mx - mn + 2;
            if (ok && Kc * Kc * Kc <= nR && Kc * Kc * Kc <= 65536) { sh = mn - 1; K1 = Kc; B = Kc * Kc * Kc; P = 1; }
        }
        /* the last pass's buckets are pairs (bucket start, tag of the last entry put there),
         * so a sample whose tuple equals its predecessor's in S is stored as -i */
        int32_t B0 = P == 1 ? 0 : K1;
        int32_t tot = P == 1 ? 2 * B : K1 + 2 * B;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            if (c1) c1 -= sh;
            if (c2) c2 -= sh;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2); if (c2) c2 -= sh;
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                if (P == 1) {
                    int32_t x = 2 * ((c0 * K1 + c1) * K1 + c2);
                    ST(cnt, x, LD(cnt, x) + 1);
                } else {
                    ST(cnt, c2, LD(cnt, c2) + 1);
                    int32_t x = K1 + 2 * (c0 * K1 + c1);
                    ST(cnt, x, LD(cnt, x) + 1);
                }
            }
        }
        {
            int32_t sum = 0;
            for (int32_t c = 0; c < B0; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
            sum = 0;
            for (int32_t c = B0; c < tot; c += 2) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        }
        if (P == 1) {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            if (c1) c1 -= sh;
            if (c2) c2 -= sh;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2); if (c2) c2 -= sh;
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                int32_t x = 2 * ((c0 * K1 + c1) * K1 + c2);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1);
                if (LD(cnt, x + 1)) ST(S, p, -i); else { ST(cnt, x + 1, 1); ST(S, p, i); }
            }
        } else {
            /* Key carrying: pass 0 runs the same sliding window over the text (in text
             * order, so T is streamed) and writes each sample with its pass-1 digit,
             * (i, T[i] K1 + T[i+1]), into a pair list; pass 1 reads the digit from that list
             * sequentially instead of gathering T[i], T[i+1] at scattered positions (about
             * one cache miss per sample on large texts). */
            (void)tmp;
            int32_t *pr = sa_alloc(nR, 2 * sizeof(int32_t));
            {
                int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
                for (int32_t i = 1; i <= imax; i++) {
                    c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                    rho++; if (rho == 3) rho = 0;
                    if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                    int32_t p = LD(cnt, c2);
                    ST(cnt, c2, p + 1); ST(pr, 2 * p, i); ST(pr, 2 * p + 1, c0 * K1 + c1);
                }
            }
            /* cnt[c] now ends bucket c of pass 0, so a cursor gives the group T[i+2] */
            int32_t g2 = 0, e = LD(cnt, 0);
            for (int32_t q = 0; q < nR; q++) {
                while (q >= e) { g2++; e = LD(cnt, g2); }
                int32_t i = LD(pr, 2 * q);
                int32_t x = K1 + 2 * LD(pr, 2 * q + 1);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1);
                if (LD(cnt, x + 1) == g2 + 1) i = -i; else ST(cnt, x + 1, g2 + 1);
                ST(S, p, i);
            }
            sa_free(pr);
        }
        sa_free(cnt);
        return;
    }
    int32_t *cnt = sa_alloc(B, sizeof(int32_t));
    int32_t *src = S, *dst = (P & 1) ? S : tmp;        /* parity: the last pass lands in S */
    int32_t hi = v;                                     /* group covers characters [lo, hi) */
    for (int32_t p = 0; p < P; p++) {
        int32_t g = (p == 0) ? v - (P - 1) * w : w;
        int32_t lo = hi - g;
        int32_t Bg = 1;
        for (int32_t t = 0; t < g; t++) Bg *= K1;
        for (int32_t c = 0; c < Bg; c++) ST(cnt, c, 0);
        /* histogram straight from the sample positions (order does not matter) */
        for (int b = 0; b < nd; b++) {
            int32_t last = LD(dc->last, b);
            for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                ST(cnt, c, LD(cnt, c) + 1);
            }
        }
        int32_t sum = 0;
        for (int32_t c = 0; c < Bg; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        if (p == 0) {
            for (int b = 0; b < nd; b++) {
                int32_t last = LD(dc->last, b);
                for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                    int32_t c = 0;
                    for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                    int32_t q = LD(cnt, c);
                    ST(cnt, c, q + 1);
                    ST(dst, q, i);
                }
            }
        } else {
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(src, q);
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                int32_t x = LD(cnt, c);
                ST(cnt, c, x + 1);
                ST(dst, x, i);
            }
        }
        src = dst; dst = (dst == S) ? tmp : S;
        hi = lo;
    }
    sa_free(cnt);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START bound_sort_sample */
    double nR = dc->nR, K1 = dc->K + 1.0, v = dc->v, nd = dc->nd;
    double w = 1, B = K1;
    while (w < v && B * K1 <= nR) {
        if (dc->v == 3 && w == 2 && B * K1 > 65536) break;    /* as in sort_sample */
        B *= K1; w++;
    }
    double P = 1;
    while (P * w < v) P++;
    if (dc->v == 3 && P == 3 && (double)(dc->nR / 8) <= K1) {
        /* MSD path: 2 last loads; K1 zero stores, 2 K1 prefix sums, K1 bucket-end loads;
         * (the counting-sort variant below). Refinement, per element of a bucket:
         * insertion sort of a run of m <= 8 costs <= (m-1) (3 key loads + 1 store) plus
         * <= m(m-1)/2 comparisons of 4 ops (load y, T[y+1], T[y+2], store), i.e.
         * (m-1)(2m+4)/m <= 18 per element; each merge level 4 per element (list load,
         * T[x+1], T[x+2], store), levels <= L = #{t >= 0 : 8 * 2^t < nR}; copy back 2. */
        double L = 0, wd = 8;
        while (wd < nR) { wd *= 2; L++; }
        /* tagging right after each bucket's sort: <= 4 per element (S, T[x+1], T[x+2],
         * tag store) */
        double kb = 0;
        while (kb < 31 && (double)(dc->K >> (int)kb) > 0) kb++;
        if (kb > 14 && kb <= 18) {
            /* two-digit first-character sort: 3W zero stores, 4W prefix sums; per sample
             * histogram 5, pass 0 5, pass 1 <= 7, run scan <= 2 (load, un-tag store) in
             * place of histogram 3 + distribution 4 */
            double W = 1; for (double t = 0; t < (kb + 1) / 2 - 0.5; t++) W *= 2;
            return 2.0 + 7.0 * W + nR * (43.0 + 4.0 * L);
        }
        /* linked-list first-character bucketing: K1 zero stores; push sweep <= 6 per
         * sample (T[i], count, old head, nx store, head and count stores); bucket sweep
         * <= 3 per bucket (count, head, end store) + 2 per sample (S store, nx load) */
        return 2.0 + 5.0 * K1 + nR * (32.0 + 4.0 * L);
    }
    if (dc->v == 3 && P == 3) {
        /* 2 last loads + 3K1 init + 3 per text position in [1, n) + 1 (T[1])
         * + 6 per bucket 1..K + per sample 4 (pass l = 2) and 5 + 5 (later passes) */
        double n = dc->n, K = dc->K;
        /* tagged pair buckets: init 5 K1; cursor <= K1 + 1 loads; passes l = 1 and l = 0
         * cost 7 per sample (tag load + <= 1 tag store) */
        /* key carrying (nR >= 16384): window sweep <= n + 3 loads; pass l = 2 5 per sample,
         * l = 1 9, l = 0 7 (in place of 4 + 7 + 7) */
        /* compact residue histogram h3: the 5 K1 zero stores become 3 K1 (h3) + 2 K1 (tags)
         * + 3 (c = 0 bucket starts) */
        /* packed carried pair (K1 <= 46340): pass l = 2 4 per sample, l = 1 8 */
        if (dc->nR >= 16384)
            return 7.0 + 6.0 * K1 + 3.0 * (n - 1.0) + 6.0 * K + (n + 3.0)
                   + (dc->K + 1 <= 46340 ? 19.0 : 21.0) * nR;
        return 7.0 + 6.0 * K1 + 3.0 * (n - 1.0) + 6.0 * K + 18.0 * nR;
    }
    if (dc->v == 3) {
        /* P <= 2: 2 last loads; init, then 2 per bucket for prefix sums (tot buckets);
         * sweep <= n + 3 text loads (sample positions are <= n + 1) and 2 per histogram per
         * sample. P == 1: a second sweep, 3 per sample. P == 2: 4 per sample (pass 0) and
         * 6 per sample (pass 1). */
        double n = dc->n;
        /* tagged last-pass buckets: init 2B, prefix sums 2 per bucket; tag load + <= 1 tag
         * store per sample; P == 2 cursor <= K1 + 1 loads */
        if (P == 1) return 2.0 + 4.0 * B + 2.0 * (n + 3.0) + 7.0 * nR;
        /* P == 2 adds the range check, <= n text loads. If it succeeds the P == 1 path runs
         * with Bc = Kc^3 <= nR buckets: 2 + 4 Bc + 2 (n + 3) + 7 nR <= 2 + 2 (n + 3) + 11 nR,
         * which is below the P == 2 cost below (nR >= 1); otherwise the P == 2 path runs. */
        return n + 3.0 + 4.0 * K1 + 4.0 * B + 2.0 * (n + 3.0) + 16.0 * nR;
    }
    double g0 = v - (P - 1) * w, B0 = 1;
    for (double t = 0; t < g0; t++) B0 *= K1;
    /* per element: count (w+2) and distribute (w+3, +1 for loading src after pass 1) per pass */
    return nR * (2.0 * v + 5.0 * P + (P - 1.0)) + 3.0 * (B0 + (P - 1.0) * B) + 2.0 * nd * (P + 1.0);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START name_sample */
    const int32_t *T = dc->T;
    int32_t nR = dc->nR, v = dc->v;
    if (v == 3) {
        /* DC3: sort_sample stores a sample whose tuple equals its predecessor's as -i, so
         * naming needs no text loads; R offsets of the two blocks in locals (no ridx). */
        (void)T;
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        int32_t name = 0;
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(S, q);
            if (i < 0) i = -i; else name++;
            ST(R, (i % 3 == 1 ? o0 : o1) + i / 3, name);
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

/* EVOLVE-BLOCK-START bound_name_sample */
    double nR = dc->nR, v = dc->v;
    /* DC3: 2 offset loads; per sample 1 load of S and 1 store (equal tuples are tagged) */
    if (dc->v == 3) return 2.0 + 2.0 * nR;
    return nR * (1.0 + 2.0 * v + 3.0);
/* EVOLVE-BLOCK-END */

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
        int32_t m0 = (n + 2) / 3;
        int32_t nb = 0;                                  /* K < 2^nb */
        while (nb < 31 && (K >> nb) != 0) nb++;
        int32_t bw = nb / 2, hb = nb - bw;                /* low / high digit bits */
        if (nb > 10 && nb <= 20 && K1 >= m0 / 4 && ((n - 1) >> (31 - hb)) == 0) {
            /* Large alphabet (deep recursion levels, names nearly distinct): the K-sized
             * count array is touched at random (histogram, cursor per element: about 3 cache
             * misses per element, plus 3 (K+1) ops to zero it and take prefix sums). Instead
             * two LSD passes on T[i] split into a low digit of bw bits and a high digit of
             * hb bits (at most 2^10 buckets each, cache resident). Both histograms come from
             * one sequential sweep over class 0. The low pass is fused with the scan of S
             * (rank order of i + 1, short suffixes first) and writes (i << hb) | high digit
             * into tmp (fits in 31 bits), so the high pass reads its digit sequentially. */
            int32_t NL = 1 << bw, NH = (K >> bw) + 1, msk = NL - 1, hm = (1 << hb) - 1;
            int32_t *cnt = sa_alloc(NL + NH, sizeof(int32_t));
            for (int32_t c = 0; c < NL + NH; c++) ST(cnt, c, 0);
            for (int32_t i = 0; i < n; i += 3) {
                int32_t c = LD(T, i), x = c & msk, y = NL + (c >> bw);
                ST(cnt, x, LD(cnt, x) + 1);
                ST(cnt, y, LD(cnt, y) + 1);
            }
            { int32_t sum = 0;
              for (int32_t c = 0; c < NL; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
              sum = 0;
              for (int32_t c = NL; c < NL + NH; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; } }
            for (int32_t i = 0; i < n; i += 3) if (i + 1 > last1) {
                int32_t c = LD(T, i), x = c & msk, p = LD(cnt, x);
                ST(cnt, x, p + 1); ST(tmp, p, (i << hb) | (c >> bw)); m++;
            }
            for (int32_t q = 0; q < nR; q++) {
                int32_t j = LD(S, q);
                if (j % 3 == 1 && j - 1 < n) {
                    int32_t i = j - 1;
                    int32_t c = LD(T, i), x = c & msk, p = LD(cnt, x);
                    ST(cnt, x, p + 1); ST(tmp, p, (i << hb) | (c >> bw)); m++;
                }
            }
            for (int32_t q = 0; q < m; q++) {
                int32_t e = LD(tmp, q), y = NL + (e & hm), p = LD(cnt, y);
                ST(cnt, y, p + 1); ST(out, p, e >> hb);
            }
            sa_free(cnt);
            return m;
        }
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

/* EVOLVE-BLOCK-START bound_sort_class */
    double v = dc->v, nR = dc->nR, K = dc->K;
    if (dc->v == 3) {
        /* r = 2: nothing. r = 1: 1 load per S entry, 1 store per sample position < n.
         * r = 0 (m0 = ceil(n/3) elements): 1 load of last; 3 per bucket (zero, prefix sums);
         * histogram 3 per element; 1 load per S entry; distribution 4 per element. */
        double m0 = (double)((dc->n + 2) / 3);
        if (r == 2) return 1.0;
        if (r == 1) return 2.0 * nR;
        {   /* large-alphabet path (same condition): 1 load of last; zero + prefix sums 3 per
             * bucket (2^bw + (K >> bw) + 1 buckets); histogram 5 per element (T[i], two
             * cursor loads and stores); 1 load per S entry; low pass 4 per element (T[i],
             * cursor load/store, tmp store); high pass 4 per element (tmp load, cursor
             * load/store, out store). */
            int32_t Kc = dc->K, nb = 0;
            while (nb < 31 && (Kc >> nb) != 0) nb++;
            int32_t bw = nb / 2, hb = nb - bw;
            if (nb > 10 && nb <= 20 && Kc + 1 >= (dc->n + 2) / 3 / 4 && ((dc->n - 1) >> (31 - hb)) == 0) {
                double NB = (double)(1 << bw) + (double)(Kc >> bw) + 1.0;
                return 1.0 + 3.0 * NB + nR + 13.0 * m0;
            }
        }
        return 1.0 + 3.0 * (K + 1.0) + nR + 7.0 * m0;
    }
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
    /* 3 setup loads, 1 load per S entry; d == 0: 1 store per output.
     * d >= 1: zero + prefix sums 3 per bucket per digit; histogram 3 per element per digit;
     * fused first pass 4 per element; each later pass 5 per element. */
    if (d == 0) return 3.0 + nR + m;
    return 3.0 + nR + 3.0 * d * (K + 1.0) + m * (3.0 * d + 4.0 + 5.0 * (d - 1.0));
/* EVOLVE-BLOCK-END */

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
        /* Run keys: both lists are in suffix order, so their first characters, and their
         * character pairs (T[x], T[x+1]), are non-decreasing. On large texts with a small
         * alphabet each list is a few long runs of equal keys. At the start of a run its key
         * is loaded once and the run end is found by galloping + binary search over the list
         * (O(log) probes per run), so heads inside a run load no characters at all (T[i] and,
         * with pair keys, T[i+1]: scattered accesses that almost always miss). Pair keys
         * (w = 2) when (K+1)^2 <= n / 64, else single characters (w = 1). */
        int32_t K1 = dc->K + 1;
        int32_t w = 0;
        if (n >= 16384 && K1 <= n / 8) w = (K1 <= 46340 && K1 * K1 <= n / 4) ? 2 : 1;
        int32_t ea = 0, eb = 0;                         /* current run ends */
        if (m0 > 0) i = LD(L0, 0);
        if (m1 > 0) j = LD(L1, 0);
        while (p0 < m0 && p1 < m1) {
            if (w) {
                if (p0 == ea) {
                    a0 = LD(T, i); if (w == 2) a1 = LD(T, i + 1);
                    {   /* run end: galloping (probes p0+1, +2, +4, ...) then binary search; for a
                     * run of length len <= 2 ceil(log2 len) + 1 probes of 1 + w loads */
                    int32_t lo = p0, hi = m0, step = 1;
                    for (;;) {
                        if (step >= m0 - lo) break;
                        int32_t q = lo + step, x = LD(L0, q);
                        if (LD(T, x) != a0 || (w == 2 && LD(T, x + 1) != a1)) { hi = q; break; }
                        lo = q; step *= 2;
                    }
                    while (hi - lo > 1) {
                        int32_t mid = lo + (hi - lo) / 2, x = LD(L0, mid);
                        if (LD(T, x) == a0 && (w != 2 || LD(T, x + 1) == a1)) lo = mid; else hi = mid;
                    }
                    ea = hi;
                    }
                }
                if (p1 == eb) {
                    b0 = LD(T, j); if (w == 2) b1 = LD(T, j + 1);
                    {   /* run end: galloping (probes p1+1, +2, +4, ...) then binary search; for a
                     * run of length len <= 2 ceil(log2 len) + 1 probes of 1 + w loads */
                    int32_t lo = p1, hi = m1, step = 1;
                    for (;;) {
                        if (step >= m1 - lo) break;
                        int32_t q = lo + step, x = LD(L1, q);
                        if (LD(T, x) != b0 || (w == 2 && LD(T, x + 1) != b1)) { hi = q; break; }
                        lo = q; step *= 2;
                    }
                    while (hi - lo > 1) {
                        int32_t mid = lo + (hi - lo) / 2, x = LD(L1, mid);
                        if (LD(T, x) == b0 && (w != 2 || LD(T, x + 1) == b1)) lo = mid; else hi = mid;
                    }
                    eb = hi;
                    }
                }
            } else {
                if (!(fi & 1u)) { a0 = LD(T, i); fi |= 1u; }
                if (!(fj & 1u)) { b0 = LD(T, j); fj |= 1u; }
            }
            int less;                                   /* sample head j < class-0 head i? */
            if (b0 != a0) less = b0 < a0;
            else if (j % 3 == 1) {
                if (!(fj & 4u)) { rj = LD(rank, o1 + (j + 1) / 3); fj |= 4u; }
                if (!(fi & 4u)) { r1 = LD(rank, o0 + (i + 1) / 3); fi |= 4u; }
                less = rj < r1;
            } else {
                if (w != 2) {
                    if (!(fj & 2u)) { b1 = LD(T, j + 1); fj |= 2u; }
                    if (!(fi & 2u)) { a1 = LD(T, i + 1); fi |= 2u; }
                }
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

/* EVOLVE-BLOCK-START bound_merge */
    double n = dc->n, v = dc->v;
    if (dc->v == 3) {
        /* 6 setup loads; per output 1 store + 1 list load; keys loaded at most once per head
         * (plain path):
         * class 0 has 4 (T[i], T[i+1], rank(i+1), rank(i+2)), a residue-1 sample head 2
         * (T[j], rank(j+1)), a residue-2 sample head 3 (T[j], T[j+1], rank(j+2)). */
        double n0 = (double)((dc->n + 2) / 3), n1 = (double)((dc->n + 1) / 3), n2 = (double)(dc->n / 3);
        double K1 = dc->K + 1.0;
        if (dc->n >= 16384 && dc->K + 1 <= dc->n / 8) {
            /* run keys of w characters: heads load no characters (class 0: rank(i+1),
             * rank(i+2) and, if w == 1, T[i+1]; residue-1 sample head: rank(j+1); residue-2:
             * rank(j+2) and, if w == 1, T[j+1]). A list of m entries has at most
             * R = min(m, #keys) runs (#keys = K for w = 1, K (K+1) for w = 2: first characters
             * are >= 1); per run w key loads and <= 2 floor(log2 len) + 1 probes of 1 + w loads
             * (galloping matches at offsets 2^k - 1 <= len - 1, one mismatch, then a binary
             * search over 2^k). As log2 is concave and the run lengths sum to m, the probes of a
             * list total <= R (2 log2(m / R) + 1) <= R (2 t + 1) with R 2^t >= m. */
            double w = (dc->K + 1 <= 46340 && (dc->K + 1) * (dc->K + 1) <= dc->n / 4) ? 2.0 : 1.0;
            double keys = w == 2.0 ? (K1 - 1.0) * K1 : K1 - 1.0;
            double runs = 0;
            for (int l = 0; l < 2; l++) {
                double m = l == 0 ? n0 : n1 + n2;
                double R = keys < m ? keys : m, t = 0, pw = R;
                if (R < 1.0) continue;
                while (pw < m) { pw *= 2; t++; }
                runs += R * (w + (1.0 + w) * (2.0 * t + 1.0));
            }
            return 6.0 + 2.0 * n + (4.0 - w) * n0 + 1.0 * n1 + (3.0 - w) * n2 + runs;
        }
        return 6.0 + 2.0 * n + 4.0 * n0 + 2.0 * n1 + 3.0 * n2;
    }
    return 2.0 * v + n * (3.0 + v * (3.0 + 1.0 + 2.0 * v + 6.0));
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START helpers */
/* (new static helper functions may go here) */
/* EVOLVE-BLOCK-END */

```

## Program p00023
Fitness: -131.734 (1.26× vs the Seed, fitness_cost = 131.734)

Key scores: cost_per_char = 131.734; fitness_cost = 131.734; fitness_ops = 68.0363; ir_per_char = 431.633; loose = 0; misses_per_char = 10.6163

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
    int32_t nR = dc->nR, K = dc->K, v = dc->v, nd = dc->nd;
    int32_t K1 = K + 1;
    /* pack w characters into one radix digit while (K+1)^w buckets stay <= nR */
    int32_t w = 1, B = K1;
    while (w < v && B <= nR / K1) { B *= K1; w++; }
    int32_t P = (v + w - 1) / w;                        /* number of passes */
    if (v == 3 && P == 3 && nR / 8 <= K1) {
        /* Large alphabet (nR <= 8 (K+1) + 7; deep recursion levels, where names are nearly
         * distinct): MSD instead of three LSD passes. One counting sort by the first
         * character T[i] (histogram and distribution both sweep the sample in text order),
         * then each bucket with >= 2 entries is refined by (T[i+1], T[i+2]) with a small
         * comparison sort. Most buckets are tiny, so the two LSD passes that gather T at
         * random positions and scatter into K-sized histograms and S (about 3 cache misses
         * per sample each) are replaced by a few cheap, mostly local comparisons. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* Names this large make cnt[T[i]] and the scatter into S cache misses (about 3 per
         * sample). For 2^14 <= K < 2^18 the first-character sort is instead an LSD radix
         * sort on the two halves of T[i] (<= 512 buckets each): pass 0 streams (i, T[i]) pairs
         * into a pair buffer, pass 1 streams them into S. Both passes write into <= 512
         * sequential streams that stay in cache. Pass 1 tags an entry whose T[i] equals its
         * predecessor's as -i (per high bucket, the low digit last put there), so the
         * buckets of equal first characters are the runs of tagged entries. */
        int32_t kb = 0;
        while (kb < 31 && (K >> kb) > 0) kb++;
        int two = kb > 14 && kb <= 18;
        int32_t wb = (kb + 1) / 2, W = (int32_t)1 << wb, M = W - 1;
        int32_t *cnt;
        if (two) {
            cnt = sa_alloc(3 * W, sizeof(int32_t));
            for (int32_t c = 0; c < 3 * W; c++) ST(cnt, c, 0);
            for (int32_t i = 1; i <= imax; i++) {
                if (i % 3 == 0 || (i % 3 == 1 ? i > last0 : i > last1)) continue;
                int32_t c = LD(T, i), lo = c & M, h = W + (c >> wb);
                ST(cnt, lo, LD(cnt, lo) + 1); ST(cnt, h, LD(cnt, h) + 1);
            }
            { int32_t s0 = 0, s1 = 0;
              for (int32_t c = 0; c < W; c++) {
                  int32_t t0 = LD(cnt, c), t1 = LD(cnt, W + c);
                  ST(cnt, c, s0); ST(cnt, W + c, s1); s0 += t0; s1 += t1;
              } }
            int32_t *pr = sa_alloc(nR, 2 * sizeof(int32_t));
            for (int32_t i = 1; i <= imax; i++) {
                if (i % 3 == 0 || (i % 3 == 1 ? i > last0 : i > last1)) continue;
                int32_t c = LD(T, i), lo = c & M, p = LD(cnt, lo);
                ST(cnt, lo, p + 1); ST(pr, 2 * p, i); ST(pr, 2 * p + 1, c);
            }
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(pr, 2 * q), c = LD(pr, 2 * q + 1);
                int32_t h = c >> wb, p = LD(cnt, W + h), lo = (c & M) + 1;
                ST(cnt, W + h, p + 1);
                if (LD(cnt, 2 * W + h) == lo) i = -i; else ST(cnt, 2 * W + h, lo);
                ST(S, p, i);
            }
            sa_free(pr);
        } else {
            cnt = sa_alloc(K1, sizeof(int32_t));
            for (int32_t c = 0; c < K1; c++) ST(cnt, c, 0);
            for (int32_t i = 1; i <= imax; i += 3) {
                if (i <= last0) { int32_t c = LD(T, i); ST(cnt, c, LD(cnt, c) + 1); }
                if (i + 1 <= last1) { int32_t c = LD(T, i + 1); ST(cnt, c, LD(cnt, c) + 1); }
            }
            { int32_t sum = 0;
              for (int32_t c = 0; c < K1; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; } }
            for (int32_t i = 1; i <= imax; i += 3) {
                if (i <= last0) { int32_t c = LD(T, i), p = LD(cnt, c); ST(cnt, c, p + 1); ST(S, p, i); }
                if (i + 1 <= last1) { int32_t c = LD(T, i + 1), p = LD(cnt, c); ST(cnt, c, p + 1); ST(S, p, i + 1); }
            }
}
        { int32_t st = 0, c = 0;
          while (st < nR) {
              int32_t e;
              if (two) {
                  e = st + 1;
                  while (e < nR) { int32_t y = LD(S, e); if (y >= 0) break; ST(S, e, -y); e++; }
              } else { e = LD(cnt, c); c++; }
              if (e - st >= 2) {
                  /* sort S[st..e) by (T[x+1], T[x+2]): insertion sort on runs of INS, then
                   * bottom-up merges (S <-> tmp, copied back if the level count is odd);
                   * second characters are loaded only when first ones tie */
                  int32_t s = st;
                  int32_t INS = 8;
                  for (int32_t r = s; r < e; r += INS) {
                      int32_t re = r + INS < e ? r + INS : e;
                      for (int32_t a = r + 1; a < re; a++) {
                          int32_t x = LD(S, a), x1 = LD(T, x + 1), x2 = 0, kx = 0;
                          int32_t j = a;
                          while (j > r) {
                              int32_t y = LD(S, j - 1), y1 = LD(T, y + 1);
                              if (y1 < x1) break;
                              if (y1 == x1) {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (LD(T, y + 2) <= x2) break;
                              }
                              ST(S, j, y); j--;
                          }
                          if (j != a) ST(S, j, x);
                      }
                  }
                  int32_t *src = S, *dst = tmp;
                  for (int32_t wd = INS; wd < e - s; wd *= 2) {
                      for (int32_t lo = s; lo < e; lo += 2 * wd) {
                          int32_t mid = lo + wd < e ? lo + wd : e, hi = mid + wd < e ? mid + wd : e;
                          int32_t p = lo, q = mid, k = lo;
                          int32_t x = 0, x1 = 0, x2 = 0, kx = 0, y = 0, y1 = 0, y2 = 0, ky = 0;
                          if (p < mid) { x = LD(src, p); x1 = LD(T, x + 1); }
                          if (q < hi) { y = LD(src, q); y1 = LD(T, y + 1); }
                          while (p < mid && q < hi) {
                              int yl;
                              if (y1 != x1) yl = y1 < x1;
                              else {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (!ky) { y2 = LD(T, y + 2); ky = 1; }
                                  yl = y2 < x2;
                              }
                              if (yl) {
                                  ST(dst, k, y); k++; q++; ky = 0;
                                  if (q < hi) { y = LD(src, q); y1 = LD(T, y + 1); }
                              } else {
                                  ST(dst, k, x); k++; p++; kx = 0;
                                  if (p < mid) { x = LD(src, p); x1 = LD(T, x + 1); }
                              }
                          }
                          while (p < mid) { ST(dst, k, x); k++; p++; if (p < mid) x = LD(src, p); }
                          while (q < hi) { ST(dst, k, y); k++; q++; if (q < hi) y = LD(src, q); }
                      }
                      int32_t *t = src; src = dst; dst = t;
                  }
                  if (src != S) for (int32_t k = s; k < e; k++) ST(S, k, LD(src, k));
                  /* tag for name_sample: a sample whose tuple equals its predecessor's is
                   * stored as -i (keys were just touched by the sort: mostly cache hits) */
                  { int32_t y = LD(S, s), p1 = LD(T, y + 1), p2 = LD(T, y + 2);
                    for (int32_t k = s + 1; k < e; k++) {
                        y = LD(S, k);
                        int32_t y1 = LD(T, y + 1), y2 = LD(T, y + 2);
                        if (y1 == p1 && y2 == p2) ST(S, k, -y);
                        p1 = y1; p2 = y2;
                    } }
              }
              st = e;
          } }
        sa_free(cnt);
        return;
    }
    if (v == 3 && P == 3) {
        /* DC3 with one character per digit. The three digit multisets {T[i+l] : i sample}
         * are unions of two residue classes of text positions: l = 2 takes residues 0, 1;
         * l = 1 residues 2, 0; l = 0 residues 1, 2. So one sweep over T[1..n) with one
         * histogram per residue (H0, H1, H2) gives all three pass histograms, and one sweep
         * over the buckets turns them into the three bucket-start arrays in place.
         * Corrections are free arithmetic: positions >= n hold 0 (counted by z_l), and
         * position 1 (residue 1) is not in the l = 2 multiset. */
        int32_t n = dc->n;
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        /* cnt layout: [0, K1) pass l = 2 bucket starts; passes l = 1 and l = 0 use pairs
         * (bucket start, group tag of the last entry put there) at K1 + 2c and 3K1 + 2c.
         * The tags mark entries whose key so far equals their predecessor's (stored as -i),
         * so in S a sample whose tuple equals its predecessor's is -i and name_sample needs
         * no text loads. */
        int32_t K3 = 3 * K1, tot = 5 * K1;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        {
            int32_t a = 1;
            for (int32_t j = 1; j < n; j++) {
                int32_t t = LD(T, j);
                int32_t c = a == 0 ? t : a == 1 ? K1 + 2 * t : K3 + 2 * t;
                ST(cnt, c, LD(cnt, c) + 1);
                a++; if (a == 3) a = 0;
            }
        }
        int32_t z2 = 0, z1 = 0, z0 = 0;    /* sample i with i + l >= n */
        for (int32_t i = last0; i >= 1; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        for (int32_t i = last1; i >= 2; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        int32_t t1 = LD(T, 1);
        {
            int32_t s2 = z2, s1 = z1, s0 = z0;
            for (int32_t c = 1; c <= K; c++) {
                int32_t h0 = LD(cnt, c), h1 = LD(cnt, K1 + 2 * c), h2 = LD(cnt, K3 + 2 * c);
                ST(cnt, c, s2); ST(cnt, K1 + 2 * c, s1); ST(cnt, K3 + 2 * c, s0);
                s2 += h0 + h1 - (c == t1); s1 += h2 + h0; s0 += h1 + h2;
            }
        }
        if (nR >= 16384) {
            /* Key carrying (large levels, where gathering T at scattered sample positions
             * misses): pass l = 2 slides a window over the text in text order and writes
             * (i, T[i+1], T[i]) triples into A; pass l = 1 reads its digit from A
             * sequentially and writes (i or -i, T[i]) pairs into Bq; pass l = 0 reads Bq.
             * No pass gathers T at scattered positions. */
            int32_t imax = last0 > last1 ? last0 : last1;
            int32_t *A = sa_alloc(nR, 3 * sizeof(int32_t));
            {
                int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
                for (int32_t i = 1; i <= imax; i++) {
                    c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                    rho++; if (rho == 3) rho = 0;
                    if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                    int32_t p = LD(cnt, c2);
                    ST(cnt, c2, p + 1);
                    ST(A, 3 * p, i); ST(A, 3 * p + 1, c1); ST(A, 3 * p + 2, c0);
                }
            }
            int32_t *Bq = sa_alloc(nR, 2 * sizeof(int32_t));
            {                                           /* l = 1: A -> Bq */
                int32_t g2 = 0, e = LD(cnt, 0);
                for (int32_t q = 0; q < nR; q++) {
                    while (q >= e) { g2++; e = LD(cnt, g2); }
                    int32_t i = LD(A, 3 * q);
                    int32_t c = K1 + 2 * LD(A, 3 * q + 1), p = LD(cnt, c);
                    ST(cnt, c, p + 1);
                    if (LD(cnt, c + 1) == g2 + 1) i = -i; else ST(cnt, c + 1, g2 + 1);
                    ST(Bq, 2 * p, i); ST(Bq, 2 * p + 1, LD(A, 3 * q + 2));
                }
            }
            sa_free(A);
            {                                           /* l = 0: Bq -> S */
                int32_t g = 0;
                for (int32_t q = 0; q < nR; q++) {
                    int32_t i = LD(Bq, 2 * q);
                    if (i > 0) g++; else i = -i;
                    int32_t c = K3 + 2 * LD(Bq, 2 * q + 1), p = LD(cnt, c);
                    ST(cnt, c, p + 1);
                    if (LD(cnt, c + 1) == g) i = -i; else ST(cnt, c + 1, g);
                    ST(S, p, i);
                }
            }
            sa_free(Bq);
            sa_free(cnt);
            return;
        }
        /* pass l = 2 straight from the sample positions into S */
        for (int32_t i = 1; i <= last0; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(S, p, i);
        }
        for (int32_t i = 2; i <= last1; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(S, p, i);
        }
        {                                               /* l = 1: S -> tmp */
            /* cnt[c] now ends bucket c of pass l = 2, so a cursor gives the group T[i+2] */
            int32_t g2 = 0, e = LD(cnt, 0);
            for (int32_t q = 0; q < nR; q++) {
                while (q >= e) { g2++; e = LD(cnt, g2); }
                int32_t i = LD(S, q);
                int32_t c = K1 + 2 * LD(T, i + 1), p = LD(cnt, c);
                ST(cnt, c, p + 1);
                if (LD(cnt, c + 1) == g2 + 1) i = -i; else ST(cnt, c + 1, g2 + 1);
                ST(tmp, p, i);
            }
        }
        {                                               /* l = 0: tmp -> S */
            int32_t g = 0;                              /* group of (T[i+1], T[i+2]) in tmp */
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(tmp, q);
                if (i > 0) g++; else i = -i;
                int32_t c = K3 + 2 * LD(T, i), p = LD(cnt, c);
                ST(cnt, c, p + 1);
                if (LD(cnt, c + 1) == g) i = -i; else ST(cnt, c + 1, g);
                ST(S, p, i);
            }
        }
        sa_free(cnt);
        return;
    }
    if (v == 3) {
        /* DC3 with P <= 2 passes (pass 0 takes T[i+2] if P == 2, the whole tuple if P == 1;
         * pass 1 the pair T[i..i+2)). Both histograms come from one sliding-window sweep
         * over the text, which loads each character once instead of once per tuple. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* the last pass's buckets are pairs (bucket start, tag of the last entry put there),
         * so a sample whose tuple equals its predecessor's in S is stored as -i */
        int32_t B0 = P == 1 ? 0 : K1;
        int32_t tot = P == 1 ? 2 * B : K1 + 2 * B;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                if (P == 1) {
                    int32_t x = 2 * ((c0 * K1 + c1) * K1 + c2);
                    ST(cnt, x, LD(cnt, x) + 1);
                } else {
                    ST(cnt, c2, LD(cnt, c2) + 1);
                    int32_t x = K1 + 2 * (c0 * K1 + c1);
                    ST(cnt, x, LD(cnt, x) + 1);
                }
            }
        }
        {
            int32_t sum = 0;
            for (int32_t c = 0; c < B0; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
            sum = 0;
            for (int32_t c = B0; c < tot; c += 2) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        }
        if (P == 1) {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                int32_t x = 2 * ((c0 * K1 + c1) * K1 + c2);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1);
                if (LD(cnt, x + 1)) ST(S, p, -i); else { ST(cnt, x + 1, 1); ST(S, p, i); }
            }
        } else {
            /* Key carrying: pass 0 runs the same sliding window over the text (in text
             * order, so T is streamed) and writes each sample with its pass-1 digit,
             * (i, T[i] K1 + T[i+1]), into a pair list; pass 1 reads the digit from that list
             * sequentially instead of gathering T[i], T[i+1] at scattered positions (about
             * one cache miss per sample on large texts). */
            (void)tmp;
            int32_t *pr = sa_alloc(nR, 2 * sizeof(int32_t));
            {
                int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
                for (int32_t i = 1; i <= imax; i++) {
                    c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                    rho++; if (rho == 3) rho = 0;
                    if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                    int32_t p = LD(cnt, c2);
                    ST(cnt, c2, p + 1); ST(pr, 2 * p, i); ST(pr, 2 * p + 1, c0 * K1 + c1);
                }
            }
            /* cnt[c] now ends bucket c of pass 0, so a cursor gives the group T[i+2] */
            int32_t g2 = 0, e = LD(cnt, 0);
            for (int32_t q = 0; q < nR; q++) {
                while (q >= e) { g2++; e = LD(cnt, g2); }
                int32_t i = LD(pr, 2 * q);
                int32_t x = K1 + 2 * LD(pr, 2 * q + 1);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1);
                if (LD(cnt, x + 1) == g2 + 1) i = -i; else ST(cnt, x + 1, g2 + 1);
                ST(S, p, i);
            }
            sa_free(pr);
        }
        sa_free(cnt);
        return;
    }
    int32_t *cnt = sa_alloc(B, sizeof(int32_t));
    int32_t *src = S, *dst = (P & 1) ? S : tmp;        /* parity: the last pass lands in S */
    int32_t hi = v;                                     /* group covers characters [lo, hi) */
    for (int32_t p = 0; p < P; p++) {
        int32_t g = (p == 0) ? v - (P - 1) * w : w;
        int32_t lo = hi - g;
        int32_t Bg = 1;
        for (int32_t t = 0; t < g; t++) Bg *= K1;
        for (int32_t c = 0; c < Bg; c++) ST(cnt, c, 0);
        /* histogram straight from the sample positions (order does not matter) */
        for (int b = 0; b < nd; b++) {
            int32_t last = LD(dc->last, b);
            for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                ST(cnt, c, LD(cnt, c) + 1);
            }
        }
        int32_t sum = 0;
        for (int32_t c = 0; c < Bg; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        if (p == 0) {
            for (int b = 0; b < nd; b++) {
                int32_t last = LD(dc->last, b);
                for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                    int32_t c = 0;
                    for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                    int32_t q = LD(cnt, c);
                    ST(cnt, c, q + 1);
                    ST(dst, q, i);
                }
            }
        } else {
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(src, q);
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                int32_t x = LD(cnt, c);
                ST(cnt, c, x + 1);
                ST(dst, x, i);
            }
        }
        src = dst; dst = (dst == S) ? tmp : S;
        hi = lo;
    }
    sa_free(cnt);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START bound_sort_sample */
    double nR = dc->nR, K1 = dc->K + 1.0, v = dc->v, nd = dc->nd;
    double w = 1, B = K1;
    while (w < v && B * K1 <= nR) { B *= K1; w++; }
    double P = 1;
    while (P * w < v) P++;
    if (dc->v == 3 && P == 3 && (double)(dc->nR / 8) <= K1) {
        /* MSD path: 2 last loads; K1 zero stores, 2 K1 prefix sums, K1 bucket-end loads;
         * histogram 3 and distribution 4 per sample. Refinement, per element of a bucket:
         * insertion sort of a run of m <= 8 costs <= (m-1) (3 key loads + 1 store) plus
         * <= m(m-1)/2 comparisons of 4 ops (load y, T[y+1], T[y+2], store), i.e.
         * (m-1)(2m+4)/m <= 18 per element; each merge level 4 per element (list load,
         * T[x+1], T[x+2], store), levels <= L = #{t >= 0 : 8 * 2^t < nR}; copy back 2. */
        double L = 0, wd = 8;
        while (wd < nR) { wd *= 2; L++; }
        /* tagging right after each bucket's sort: <= 4 per element (S, T[x+1], T[x+2],
         * tag store) */
        double kb = 0;
        while (kb < 31 && (double)(dc->K >> (int)kb) > 0) kb++;
        if (kb > 14 && kb <= 18) {
            /* two-digit first-character sort: 3W zero stores, 4W prefix sums; per sample
             * histogram 5, pass 0 5, pass 1 <= 7, run scan <= 2 (load, un-tag store) in
             * place of histogram 3 + distribution 4 */
            double W = 1; for (double t = 0; t < (kb + 1) / 2 - 0.5; t++) W *= 2;
            return 2.0 + 7.0 * W + nR * (43.0 + 4.0 * L);
        }
        return 2.0 + 4.0 * K1 + nR * (31.0 + 4.0 * L);
    }
    if (dc->v == 3 && P == 3) {
        /* 2 last loads + 3K1 init + 3 per text position in [1, n) + 1 (T[1])
         * + 6 per bucket 1..K + per sample 4 (pass l = 2) and 5 + 5 (later passes) */
        double n = dc->n, K = dc->K;
        /* tagged pair buckets: init 5 K1; cursor <= K1 + 1 loads; passes l = 1 and l = 0
         * cost 7 per sample (tag load + <= 1 tag store) */
        /* key carrying (nR >= 16384): window sweep <= n + 3 loads; pass l = 2 5 per sample,
         * l = 1 9, l = 0 7 (in place of 4 + 7 + 7) */
        if (dc->nR >= 16384) return 4.0 + 6.0 * K1 + 3.0 * (n - 1.0) + 6.0 * K + (n + 3.0) + 21.0 * nR;
        return 4.0 + 6.0 * K1 + 3.0 * (n - 1.0) + 6.0 * K + 18.0 * nR;
    }
    if (dc->v == 3) {
        /* P <= 2: 2 last loads; init, then 2 per bucket for prefix sums (tot buckets);
         * sweep <= n + 3 text loads (sample positions are <= n + 1) and 2 per histogram per
         * sample. P == 1: a second sweep, 3 per sample. P == 2: 4 per sample (pass 0) and
         * 6 per sample (pass 1). */
        double n = dc->n;
        /* tagged last-pass buckets: init 2B, prefix sums 2 per bucket; tag load + <= 1 tag
         * store per sample; P == 2 cursor <= K1 + 1 loads */
        if (P == 1) return 2.0 + 4.0 * B + 2.0 * (n + 3.0) + 7.0 * nR;
        return 3.0 + 4.0 * K1 + 4.0 * B + 2.0 * (n + 3.0) + 16.0 * nR;
    }
    double g0 = v - (P - 1) * w, B0 = 1;
    for (double t = 0; t < g0; t++) B0 *= K1;
    /* per element: count (w+2) and distribute (w+3, +1 for loading src after pass 1) per pass */
    return nR * (2.0 * v + 5.0 * P + (P - 1.0)) + 3.0 * (B0 + (P - 1.0) * B) + 2.0 * nd * (P + 1.0);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START name_sample */
    const int32_t *T = dc->T;
    int32_t nR = dc->nR, v = dc->v;
    if (v == 3) {
        /* DC3: sort_sample stores a sample whose tuple equals its predecessor's as -i, so
         * naming needs no text loads; R offsets of the two blocks in locals (no ridx). The
         * tags exist only if names repeat, and then S is overwritten by the recursion. */
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        int32_t name = 0;
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(S, q);
            if (i < 0) i = -i; else name++;
            ST(R, (i % 3 == 1 ? o0 : o1) + i / 3, name);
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

/* EVOLVE-BLOCK-START bound_name_sample */
    double nR = dc->nR, v = dc->v;
    /* DC3: 2 offset loads; per sample 1 load of S, 1 store, and <= 3 text loads in total
     * (each tuple character is loaded at most once, as current or as cached previous) */
    if (dc->v == 3) return 2.0 + 2.0 * nR;
    return nR * (1.0 + 2.0 * v + 3.0);
/* EVOLVE-BLOCK-END */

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
        /* bucket starts are stored as -start-1 until the first entry lands there, and that
         * entry is stored as -i-1: merge then knows T[i] is constant until the next tagged
         * entry and loads T[i] only once per first-character bucket (no extra operations) */
        { int32_t sum = 0;
          for (int32_t c = 0; c < K1; c++) { int32_t t = LD(cnt, c); ST(cnt, c, -sum - 1); sum += t; } }
        for (int32_t i = 0; i < n; i += 3) if (i + 1 > last1) {
            int32_t c = LD(T, i), p = LD(cnt, c), x = i;
            if (p < 0) { p = -p - 1; x = -i - 1; }
            ST(cnt, c, p + 1); ST(out, p, x); m++;
        }
        for (int32_t q = 0; q < nR; q++) {
            int32_t j = LD(S, q);
            if (j % 3 == 1 && j - 1 < n) {
                int32_t i = j - 1, x = i;
                int32_t c = LD(T, i), p = LD(cnt, c);
                if (p < 0) { p = -p - 1; x = -i - 1; }
                ST(cnt, c, p + 1); ST(out, p, x); m++;
            }
        }
        sa_free(cnt);
        return m;
    }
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
    /* 3 setup loads, 1 load per S entry; d == 0: 1 store per output.
     * d >= 1: zero + prefix sums 3 per bucket per digit; histogram 3 per element per digit;
     * fused first pass 4 per element; each later pass 5 per element. */
    if (d == 0) return 3.0 + nR + m;
    return 3.0 + nR + 3.0 * d * (K + 1.0) + m * (3.0 * d + 4.0 + 5.0 * (d - 1.0));
/* EVOLVE-BLOCK-END */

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
        /* class-0 entries stored as -i-1 start a new first-character bucket (sort_class):
         * T[i] is loaded only there, otherwise a0 carries over from the previous head */
        if (m0 > 0) { i = LD(L0, 0); if (i < 0) { i = -i - 1; fi = 1u; } }
        if (m1 > 0) j = LD(L1, 0);
        while (p0 < m0 && p1 < m1) {
            if (fi & 1u) { a0 = LD(T, i); fi &= ~1u; }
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
                if (p0 < m0) { i = LD(L0, p0); if (i < 0) { i = -i - 1; fi = 1u; } }
            }
        }
        while (p0 < m0) { ST(SA, k, i); k++; p0++; if (p0 < m0) { i = LD(L0, p0); if (i < 0) i = -i - 1; } }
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

/* EVOLVE-BLOCK-START bound_merge */
    double n = dc->n, v = dc->v;
    if (dc->v == 3) {
        /* 6 setup loads; per output 1 store + 1 list load; keys loaded at most once per head:
         * class 0 has <= 3 (T[i+1], rank(i+1), rank(i+2)) plus T[i] (see below), a residue-1 sample head 2
         * (T[j], rank(j+1)), a residue-2 sample head 3 (T[j], T[j+1], rank(j+2)). */
        double n0 = (double)((dc->n + 2) / 3), n1 = (double)((dc->n + 1) / 3), n2 = (double)(dc->n / 3);
        /* T[i] of a class-0 head is loaded only at a tagged entry (the first of its
         * first-character bucket), so at most min(n0, K) times in total */
        double K = dc->K, t0 = K < n0 ? K : n0;
        return 6.0 + 2.0 * n + 3.0 * n0 + t0 + 2.0 * n1 + 3.0 * n2;
    }
    return 2.0 * v + n * (3.0 + v * (3.0 + 1.0 + 2.0 * v + 6.0));
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START helpers */
/* (new static helper functions may go here) */
/* EVOLVE-BLOCK-END */

```

## Program p00042
Fitness: -117.808 (1.41× vs the Seed, fitness_cost = 117.808)

Key scores: cost_per_char = 117.808; fitness_cost = 117.808; fitness_ops = 63.3481; ir_per_char = 447.519; loose = 0; misses_per_char = 9.0767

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
    int32_t nR = dc->nR, K = dc->K, v = dc->v, nd = dc->nd;
    int32_t K1 = K + 1;
    /* pack w characters into one radix digit while (K+1)^w buckets stay <= nR */
    int32_t w = 1, B = K1;
    while (w < v && B <= nR / K1) { B *= K1; w++; }
    int32_t P = (v + w - 1) / w;                        /* number of passes */
    if (v == 3 && P == 3 && nR / 8 <= K1) {
        /* Large alphabet (nR <= 8 (K+1) + 7; deep recursion levels, where names are nearly
         * distinct): MSD instead of three LSD passes. One counting sort by the first
         * character T[i] (histogram and distribution both sweep the sample in text order),
         * then each bucket with >= 2 entries is refined by (T[i+1], T[i+2]) with a small
         * comparison sort. Most buckets are tiny, so the two LSD passes that gather T at
         * random positions and scatter into K-sized histograms and S (about 3 cache misses
         * per sample each) are replaced by a few cheap, mostly local comparisons. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* Names this large make cnt[T[i]] and the scatter into S cache misses (about 3 per
         * sample). For 2^14 <= K < 2^18 the first-character sort is instead an LSD radix
         * sort on the two halves of T[i] (<= 512 buckets each): pass 0 streams (i, T[i]) pairs
         * into a pair buffer, pass 1 streams them into S. Both passes write into <= 512
         * sequential streams that stay in cache. Pass 1 tags an entry whose T[i] equals its
         * predecessor's as -i (per high bucket, the low digit last put there), so the
         * buckets of equal first characters are the runs of tagged entries. */
        int32_t kb = 0;
        while (kb < 31 && (K >> kb) > 0) kb++;
        int two = kb > 14 && kb <= 18;
        int32_t wb = (kb + 1) / 2, W = (int32_t)1 << wb, M = W - 1;
        int32_t *cnt;
        if (two) {
            cnt = sa_alloc(3 * W, sizeof(int32_t));
            for (int32_t c = 0; c < 3 * W; c++) ST(cnt, c, 0);
            for (int32_t i = 1; i <= imax; i++) {
                if (i % 3 == 0 || (i % 3 == 1 ? i > last0 : i > last1)) continue;
                int32_t c = LD(T, i), lo = c & M, h = W + (c >> wb);
                ST(cnt, lo, LD(cnt, lo) + 1); ST(cnt, h, LD(cnt, h) + 1);
            }
            { int32_t s0 = 0, s1 = 0;
              for (int32_t c = 0; c < W; c++) {
                  int32_t t0 = LD(cnt, c), t1 = LD(cnt, W + c);
                  ST(cnt, c, s0); ST(cnt, W + c, s1); s0 += t0; s1 += t1;
              } }
            int32_t *pr = sa_alloc(nR, 2 * sizeof(int32_t));
            for (int32_t i = 1; i <= imax; i++) {
                if (i % 3 == 0 || (i % 3 == 1 ? i > last0 : i > last1)) continue;
                int32_t c = LD(T, i), lo = c & M, p = LD(cnt, lo);
                ST(cnt, lo, p + 1); ST(pr, 2 * p, i); ST(pr, 2 * p + 1, c);
            }
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(pr, 2 * q), c = LD(pr, 2 * q + 1);
                int32_t h = c >> wb, p = LD(cnt, W + h), lo = (c & M) + 1;
                ST(cnt, W + h, p + 1);
                if (LD(cnt, 2 * W + h) == lo) i = -i; else ST(cnt, 2 * W + h, lo);
                ST(S, p, i);
            }
            sa_free(pr);
        } else {
            /* First-character bucketing by linked lists instead of a counting sort: cnt
             * holds pairs (count, head) per character. One sweep over the sample in text
             * order pushes each position onto its bucket (the old head goes to nx, indexed by
             * the sample's text-order index, so nx is written sequentially); one sweep over
             * the buckets then writes S sequentially, following nx only inside buckets with
             * >= 2 entries. Names are nearly distinct here, so this replaces three random
             * accesses per sample (histogram, bucket cursor, scattered S store) by one.
             * cnt[c] is then rewritten to the end of bucket c (c <= 2c: no unread pair is
             * overwritten). */
            cnt = sa_alloc(2 * K1, sizeof(int32_t));
            int32_t *nx = sa_alloc(2 * (imax / 3) + 2, sizeof(int32_t));
            for (int32_t c = 0; c < K1; c++) ST(cnt, 2 * c, 0);
            for (int32_t i = 1; i <= imax; i += 3) {
                int32_t k = 2 * (i / 3);
                if (i <= last0) {
                    int32_t c = LD(T, i), m = LD(cnt, 2 * c);
                    if (m) ST(nx, k, LD(cnt, 2 * c + 1));
                    ST(cnt, 2 * c + 1, i); ST(cnt, 2 * c, m + 1);
                }
                if (i + 1 <= last1) {
                    int32_t c = LD(T, i + 1), m = LD(cnt, 2 * c);
                    if (m) ST(nx, k + 1, LD(cnt, 2 * c + 1));
                    ST(cnt, 2 * c + 1, i + 1); ST(cnt, 2 * c, m + 1);
                }
            }
            { int32_t pos = 0;
              for (int32_t c = 0; c < K1; c++) {
                  int32_t m = LD(cnt, 2 * c);
                  if (m) {
                      int32_t x = LD(cnt, 2 * c + 1);
                      for (int32_t t = 0; t < m; t++) {
                          ST(S, pos, x); pos++;
                          if (t + 1 < m) x = LD(nx, 2 * (x / 3) + (x % 3 == 2));
                      }
                  }
                  ST(cnt, c, pos);
              } }
            sa_free(nx);
        }
        { int32_t st = 0, c = 0;
          while (st < nR) {
              int32_t e;
              if (two) {
                  e = st + 1;
                  while (e < nR) { int32_t y = LD(S, e); if (y >= 0) break; ST(S, e, -y); e++; }
              } else { e = LD(cnt, c); c++; }
              if (e - st == 2) {
                  /* a pair: one comparison sorts and tags it (second characters only on a
                   * tie of the first ones) */
                  int32_t x = LD(S, st), y = LD(S, st + 1);
                  int32_t x1 = LD(T, x + 1), y1 = LD(T, y + 1);
                  if (x1 != y1) {
                      if (y1 < x1) { ST(S, st, y); ST(S, st + 1, x); }
                  } else {
                      int32_t x2 = LD(T, x + 2), y2 = LD(T, y + 2);
                      if (y2 < x2) { ST(S, st, y); ST(S, st + 1, x); }
                      else if (y2 == x2) ST(S, st + 1, -y);
                  }
              } else if (e - st >= 3) {
                  /* sort S[st..e) by (T[x+1], T[x+2]): insertion sort on runs of INS, then
                   * bottom-up merges (S <-> tmp, copied back if the level count is odd);
                   * second characters are loaded only when first ones tie */
                  int32_t s = st;
                  int32_t INS = 8;
                  for (int32_t r = s; r < e; r += INS) {
                      int32_t re = r + INS < e ? r + INS : e;
                      for (int32_t a = r + 1; a < re; a++) {
                          int32_t x = LD(S, a), x1 = LD(T, x + 1), x2 = 0, kx = 0;
                          int32_t j = a;
                          while (j > r) {
                              int32_t y = LD(S, j - 1), y1 = LD(T, y + 1);
                              if (y1 < x1) break;
                              if (y1 == x1) {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (LD(T, y + 2) <= x2) break;
                              }
                              ST(S, j, y); j--;
                          }
                          if (j != a) ST(S, j, x);
                      }
                  }
                  int32_t *src = S, *dst = tmp;
                  for (int32_t wd = INS; wd < e - s; wd *= 2) {
                      for (int32_t lo = s; lo < e; lo += 2 * wd) {
                          int32_t mid = lo + wd < e ? lo + wd : e, hi = mid + wd < e ? mid + wd : e;
                          int32_t p = lo, q = mid, k = lo;
                          int32_t x = 0, x1 = 0, x2 = 0, kx = 0, y = 0, y1 = 0, y2 = 0, ky = 0;
                          if (p < mid) { x = LD(src, p); x1 = LD(T, x + 1); }
                          if (q < hi) { y = LD(src, q); y1 = LD(T, y + 1); }
                          while (p < mid && q < hi) {
                              int yl;
                              if (y1 != x1) yl = y1 < x1;
                              else {
                                  if (!kx) { x2 = LD(T, x + 2); kx = 1; }
                                  if (!ky) { y2 = LD(T, y + 2); ky = 1; }
                                  yl = y2 < x2;
                              }
                              if (yl) {
                                  ST(dst, k, y); k++; q++; ky = 0;
                                  if (q < hi) { y = LD(src, q); y1 = LD(T, y + 1); }
                              } else {
                                  ST(dst, k, x); k++; p++; kx = 0;
                                  if (p < mid) { x = LD(src, p); x1 = LD(T, x + 1); }
                              }
                          }
                          while (p < mid) { ST(dst, k, x); k++; p++; if (p < mid) x = LD(src, p); }
                          while (q < hi) { ST(dst, k, y); k++; q++; if (q < hi) y = LD(src, q); }
                      }
                      int32_t *t = src; src = dst; dst = t;
                  }
                  if (src != S) for (int32_t k = s; k < e; k++) ST(S, k, LD(src, k));
                  /* tag for name_sample: a sample whose tuple equals its predecessor's is
                   * stored as -i (keys were just touched by the sort: mostly cache hits) */
                  { int32_t y = LD(S, s), p1 = LD(T, y + 1), p2 = LD(T, y + 2);
                    for (int32_t k = s + 1; k < e; k++) {
                        y = LD(S, k);
                        int32_t y1 = LD(T, y + 1), y2 = LD(T, y + 2);
                        if (y1 == p1 && y2 == p2) ST(S, k, -y);
                        p1 = y1; p2 = y2;
                    } }
              }
              st = e;
          } }
        sa_free(cnt);
        return;
    }
    if (v == 3 && P == 3) {
        /* DC3 with one character per digit. The three digit multisets {T[i+l] : i sample}
         * are unions of two residue classes of text positions: l = 2 takes residues 0, 1;
         * l = 1 residues 2, 0; l = 0 residues 1, 2. So one sweep over T[1..n) with one
         * histogram per residue (H0, H1, H2) gives all three pass histograms, and one sweep
         * over the buckets turns them into the three bucket-start arrays in place.
         * Corrections are free arithmetic: positions >= n hold 0 (counted by z_l), and
         * position 1 (residue 1) is not in the l = 2 multiset. */
        int32_t n = dc->n;
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        /* cnt layout: [0, K1) pass l = 2 bucket starts; passes l = 1 and l = 0 use pairs
         * (bucket start, group tag of the last entry put there) at K1 + 2c and 3K1 + 2c.
         * The tags mark entries whose key so far equals their predecessor's (stored as -i),
         * so in S a sample whose tuple equals its predecessor's is -i and name_sample needs
         * no text loads. */
        int32_t K3 = 3 * K1, tot = 5 * K1;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        {
            int32_t a = 1;
            for (int32_t j = 1; j < n; j++) {
                int32_t t = LD(T, j);
                int32_t c = a == 0 ? t : a == 1 ? K1 + 2 * t : K3 + 2 * t;
                ST(cnt, c, LD(cnt, c) + 1);
                a++; if (a == 3) a = 0;
            }
        }
        int32_t z2 = 0, z1 = 0, z0 = 0;    /* sample i with i + l >= n */
        for (int32_t i = last0; i >= 1; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        for (int32_t i = last1; i >= 2; i -= 3) { if (i + 2 < n) break; z2++; if (i + 1 >= n) z1++; if (i >= n) z0++; }
        int32_t t1 = LD(T, 1);
        {
            int32_t s2 = z2, s1 = z1, s0 = z0;
            for (int32_t c = 1; c <= K; c++) {
                int32_t h0 = LD(cnt, c), h1 = LD(cnt, K1 + 2 * c), h2 = LD(cnt, K3 + 2 * c);
                ST(cnt, c, s2); ST(cnt, K1 + 2 * c, s1); ST(cnt, K3 + 2 * c, s0);
                s2 += h0 + h1 - (c == t1); s1 += h2 + h0; s0 += h1 + h2;
            }
        }
        if (nR >= 16384) {
            /* Key carrying (large levels, where gathering T at scattered sample positions
             * misses): pass l = 2 slides a window over the text in text order and writes
             * (i, T[i+1], T[i]) triples into A; pass l = 1 reads its digit from A
             * sequentially and writes (i or -i, T[i]) pairs into Bq; pass l = 0 reads Bq.
             * No pass gathers T at scattered positions. */
            int32_t imax = last0 > last1 ? last0 : last1;
            int32_t *A = sa_alloc(nR, 3 * sizeof(int32_t));
            {
                int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
                for (int32_t i = 1; i <= imax; i++) {
                    c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                    rho++; if (rho == 3) rho = 0;
                    if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                    int32_t p = LD(cnt, c2);
                    ST(cnt, c2, p + 1);
                    ST(A, 3 * p, i); ST(A, 3 * p + 1, c1); ST(A, 3 * p + 2, c0);
                }
            }
            int32_t *Bq = sa_alloc(nR, 2 * sizeof(int32_t));
            {                                           /* l = 1: A -> Bq */
                int32_t g2 = 0, e = LD(cnt, 0);
                for (int32_t q = 0; q < nR; q++) {
                    while (q >= e) { g2++; e = LD(cnt, g2); }
                    int32_t i = LD(A, 3 * q);
                    int32_t c = K1 + 2 * LD(A, 3 * q + 1), p = LD(cnt, c);
                    ST(cnt, c, p + 1);
                    if (LD(cnt, c + 1) == g2 + 1) i = -i; else ST(cnt, c + 1, g2 + 1);
                    ST(Bq, 2 * p, i); ST(Bq, 2 * p + 1, LD(A, 3 * q + 2));
                }
            }
            sa_free(A);
            {                                           /* l = 0: Bq -> S */
                int32_t g = 0;
                for (int32_t q = 0; q < nR; q++) {
                    int32_t i = LD(Bq, 2 * q);
                    if (i > 0) g++; else i = -i;
                    int32_t c = K3 + 2 * LD(Bq, 2 * q + 1), p = LD(cnt, c);
                    ST(cnt, c, p + 1);
                    if (LD(cnt, c + 1) == g) i = -i; else ST(cnt, c + 1, g);
                    ST(S, p, i);
                }
            }
            sa_free(Bq);
            sa_free(cnt);
            return;
        }
        /* pass l = 2 straight from the sample positions into S */
        for (int32_t i = 1; i <= last0; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(S, p, i);
        }
        for (int32_t i = 2; i <= last1; i += 3) {
            int32_t c = LD(T, i + 2), p = LD(cnt, c);
            ST(cnt, c, p + 1); ST(S, p, i);
        }
        {                                               /* l = 1: S -> tmp */
            /* cnt[c] now ends bucket c of pass l = 2, so a cursor gives the group T[i+2] */
            int32_t g2 = 0, e = LD(cnt, 0);
            for (int32_t q = 0; q < nR; q++) {
                while (q >= e) { g2++; e = LD(cnt, g2); }
                int32_t i = LD(S, q);
                int32_t c = K1 + 2 * LD(T, i + 1), p = LD(cnt, c);
                ST(cnt, c, p + 1);
                if (LD(cnt, c + 1) == g2 + 1) i = -i; else ST(cnt, c + 1, g2 + 1);
                ST(tmp, p, i);
            }
        }
        {                                               /* l = 0: tmp -> S */
            int32_t g = 0;                              /* group of (T[i+1], T[i+2]) in tmp */
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(tmp, q);
                if (i > 0) g++; else i = -i;
                int32_t c = K3 + 2 * LD(T, i), p = LD(cnt, c);
                ST(cnt, c, p + 1);
                if (LD(cnt, c + 1) == g) i = -i; else ST(cnt, c + 1, g);
                ST(S, p, i);
            }
        }
        sa_free(cnt);
        return;
    }
    if (v == 3) {
        /* DC3 with P <= 2 passes (pass 0 takes T[i+2] if P == 2, the whole tuple if P == 1;
         * pass 1 the pair T[i..i+2)). Both histograms come from one sliding-window sweep
         * over the text, which loads each character once instead of once per tuple. */
        int32_t last0 = LD(dc->last, 0), last1 = LD(dc->last, 1);
        int32_t imax = last0 > last1 ? last0 : last1;
        /* Narrow character range (e.g. the byte text of DNA, 'A'..'T'): if all characters lie
         * in [mn, mn + 19], shifting them to 1..20 (0 stays the terminator) makes the whole
         * triple one digit of <= 21^3 buckets, so P == 2 becomes P == 1. The range check
         * sweeps the text and stops as soon as the range exceeds the limit, so on wide
         * alphabets it costs only a few loads. */
        int32_t sh = 0;
        if (P == 2) {
            int32_t n = dc->n, mn = LD(T, 0), mx = mn, ok = 1;
            for (int32_t j = 1; j < n; j++) {
                int32_t c = LD(T, j);
                if (c < mn) mn = c;
                if (c > mx) mx = c;
                if (mx - mn > 19) { ok = 0; break; }
            }
            int32_t Kc = mx - mn + 2;
            if (ok && Kc * Kc * Kc <= nR) { sh = mn - 1; K1 = Kc; B = Kc * Kc * Kc; P = 1; }
        }
        /* the last pass's buckets are pairs (bucket start, tag of the last entry put there),
         * so a sample whose tuple equals its predecessor's in S is stored as -i */
        int32_t B0 = P == 1 ? 0 : K1;
        int32_t tot = P == 1 ? 2 * B : K1 + 2 * B;
        int32_t *cnt = sa_alloc(tot, sizeof(int32_t));
        for (int32_t c = 0; c < tot; c++) ST(cnt, c, 0);
        {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            if (c1) c1 -= sh;
            if (c2) c2 -= sh;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2); if (c2) c2 -= sh;
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                if (P == 1) {
                    int32_t x = 2 * ((c0 * K1 + c1) * K1 + c2);
                    ST(cnt, x, LD(cnt, x) + 1);
                } else {
                    ST(cnt, c2, LD(cnt, c2) + 1);
                    int32_t x = K1 + 2 * (c0 * K1 + c1);
                    ST(cnt, x, LD(cnt, x) + 1);
                }
            }
        }
        {
            int32_t sum = 0;
            for (int32_t c = 0; c < B0; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
            sum = 0;
            for (int32_t c = B0; c < tot; c += 2) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        }
        if (P == 1) {
            int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
            if (c1) c1 -= sh;
            if (c2) c2 -= sh;
            for (int32_t i = 1; i <= imax; i++) {
                c0 = c1; c1 = c2; c2 = LD(T, i + 2); if (c2) c2 -= sh;
                rho++; if (rho == 3) rho = 0;
                if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                int32_t x = 2 * ((c0 * K1 + c1) * K1 + c2);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1);
                if (LD(cnt, x + 1)) ST(S, p, -i); else { ST(cnt, x + 1, 1); ST(S, p, i); }
            }
        } else {
            /* Key carrying: pass 0 runs the same sliding window over the text (in text
             * order, so T is streamed) and writes each sample with its pass-1 digit,
             * (i, T[i] K1 + T[i+1]), into a pair list; pass 1 reads the digit from that list
             * sequentially instead of gathering T[i], T[i+1] at scattered positions (about
             * one cache miss per sample on large texts). */
            (void)tmp;
            int32_t *pr = sa_alloc(nR, 2 * sizeof(int32_t));
            {
                int32_t c0 = 0, c1 = LD(T, 1), c2 = LD(T, 2), rho = 0;
                for (int32_t i = 1; i <= imax; i++) {
                    c0 = c1; c1 = c2; c2 = LD(T, i + 2);
                    rho++; if (rho == 3) rho = 0;
                    if (rho == 0 || (rho == 1 ? i > last0 : i > last1)) continue;
                    int32_t p = LD(cnt, c2);
                    ST(cnt, c2, p + 1); ST(pr, 2 * p, i); ST(pr, 2 * p + 1, c0 * K1 + c1);
                }
            }
            /* cnt[c] now ends bucket c of pass 0, so a cursor gives the group T[i+2] */
            int32_t g2 = 0, e = LD(cnt, 0);
            for (int32_t q = 0; q < nR; q++) {
                while (q >= e) { g2++; e = LD(cnt, g2); }
                int32_t i = LD(pr, 2 * q);
                int32_t x = K1 + 2 * LD(pr, 2 * q + 1);
                int32_t p = LD(cnt, x);
                ST(cnt, x, p + 1);
                if (LD(cnt, x + 1) == g2 + 1) i = -i; else ST(cnt, x + 1, g2 + 1);
                ST(S, p, i);
            }
            sa_free(pr);
        }
        sa_free(cnt);
        return;
    }
    int32_t *cnt = sa_alloc(B, sizeof(int32_t));
    int32_t *src = S, *dst = (P & 1) ? S : tmp;        /* parity: the last pass lands in S */
    int32_t hi = v;                                     /* group covers characters [lo, hi) */
    for (int32_t p = 0; p < P; p++) {
        int32_t g = (p == 0) ? v - (P - 1) * w : w;
        int32_t lo = hi - g;
        int32_t Bg = 1;
        for (int32_t t = 0; t < g; t++) Bg *= K1;
        for (int32_t c = 0; c < Bg; c++) ST(cnt, c, 0);
        /* histogram straight from the sample positions (order does not matter) */
        for (int b = 0; b < nd; b++) {
            int32_t last = LD(dc->last, b);
            for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                ST(cnt, c, LD(cnt, c) + 1);
            }
        }
        int32_t sum = 0;
        for (int32_t c = 0; c < Bg; c++) { int32_t t = LD(cnt, c); ST(cnt, c, sum); sum += t; }
        if (p == 0) {
            for (int b = 0; b < nd; b++) {
                int32_t last = LD(dc->last, b);
                for (int32_t i = LD(dc->D, b); i <= last; i += v) {
                    int32_t c = 0;
                    for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                    int32_t q = LD(cnt, c);
                    ST(cnt, c, q + 1);
                    ST(dst, q, i);
                }
            }
        } else {
            for (int32_t q = 0; q < nR; q++) {
                int32_t i = LD(src, q);
                int32_t c = 0;
                for (int32_t l = lo; l < hi; l++) c = c * K1 + LD(T, i + l);
                int32_t x = LD(cnt, c);
                ST(cnt, c, x + 1);
                ST(dst, x, i);
            }
        }
        src = dst; dst = (dst == S) ? tmp : S;
        hi = lo;
    }
    sa_free(cnt);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START bound_sort_sample */
    double nR = dc->nR, K1 = dc->K + 1.0, v = dc->v, nd = dc->nd;
    double w = 1, B = K1;
    while (w < v && B * K1 <= nR) { B *= K1; w++; }
    double P = 1;
    while (P * w < v) P++;
    if (dc->v == 3 && P == 3 && (double)(dc->nR / 8) <= K1) {
        /* MSD path: 2 last loads; K1 zero stores, 2 K1 prefix sums, K1 bucket-end loads;
         * (the counting-sort variant below). Refinement, per element of a bucket:
         * insertion sort of a run of m <= 8 costs <= (m-1) (3 key loads + 1 store) plus
         * <= m(m-1)/2 comparisons of 4 ops (load y, T[y+1], T[y+2], store), i.e.
         * (m-1)(2m+4)/m <= 18 per element; each merge level 4 per element (list load,
         * T[x+1], T[x+2], store), levels <= L = #{t >= 0 : 8 * 2^t < nR}; copy back 2. */
        double L = 0, wd = 8;
        while (wd < nR) { wd *= 2; L++; }
        /* tagging right after each bucket's sort: <= 4 per element (S, T[x+1], T[x+2],
         * tag store) */
        double kb = 0;
        while (kb < 31 && (double)(dc->K >> (int)kb) > 0) kb++;
        if (kb > 14 && kb <= 18) {
            /* two-digit first-character sort: 3W zero stores, 4W prefix sums; per sample
             * histogram 5, pass 0 5, pass 1 <= 7, run scan <= 2 (load, un-tag store) in
             * place of histogram 3 + distribution 4 */
            double W = 1; for (double t = 0; t < (kb + 1) / 2 - 0.5; t++) W *= 2;
            return 2.0 + 7.0 * W + nR * (43.0 + 4.0 * L);
        }
        /* linked-list first-character bucketing: K1 zero stores; push sweep <= 6 per
         * sample (T[i], count, old head, nx store, head and count stores); bucket sweep
         * <= 3 per bucket (count, head, end store) + 2 per sample (S store, nx load) */
        return 2.0 + 5.0 * K1 + nR * (32.0 + 4.0 * L);
    }
    if (dc->v == 3 && P == 3) {
        /* 2 last loads + 3K1 init + 3 per text position in [1, n) + 1 (T[1])
         * + 6 per bucket 1..K + per sample 4 (pass l = 2) and 5 + 5 (later passes) */
        double n = dc->n, K = dc->K;
        /* tagged pair buckets: init 5 K1; cursor <= K1 + 1 loads; passes l = 1 and l = 0
         * cost 7 per sample (tag load + <= 1 tag store) */
        /* key carrying (nR >= 16384): window sweep <= n + 3 loads; pass l = 2 5 per sample,
         * l = 1 9, l = 0 7 (in place of 4 + 7 + 7) */
        if (dc->nR >= 16384) return 4.0 + 6.0 * K1 + 3.0 * (n - 1.0) + 6.0 * K + (n + 3.0) + 21.0 * nR;
        return 4.0 + 6.0 * K1 + 3.0 * (n - 1.0) + 6.0 * K + 18.0 * nR;
    }
    if (dc->v == 3) {
        /* P <= 2: 2 last loads; init, then 2 per bucket for prefix sums (tot buckets);
         * sweep <= n + 3 text loads (sample positions are <= n + 1) and 2 per histogram per
         * sample. P == 1: a second sweep, 3 per sample. P == 2: 4 per sample (pass 0) and
         * 6 per sample (pass 1). */
        double n = dc->n;
        /* tagged last-pass buckets: init 2B, prefix sums 2 per bucket; tag load + <= 1 tag
         * store per sample; P == 2 cursor <= K1 + 1 loads */
        if (P == 1) return 2.0 + 4.0 * B + 2.0 * (n + 3.0) + 7.0 * nR;
        /* P == 2 adds the range check, <= n text loads. If it succeeds the P == 1 path runs
         * with Bc = Kc^3 <= nR buckets: 2 + 4 Bc + 2 (n + 3) + 7 nR <= 2 + 2 (n + 3) + 11 nR,
         * which is below the P == 2 cost below (nR >= 1); otherwise the P == 2 path runs. */
        return n + 3.0 + 4.0 * K1 + 4.0 * B + 2.0 * (n + 3.0) + 16.0 * nR;
    }
    double g0 = v - (P - 1) * w, B0 = 1;
    for (double t = 0; t < g0; t++) B0 *= K1;
    /* per element: count (w+2) and distribute (w+3, +1 for loading src after pass 1) per pass */
    return nR * (2.0 * v + 5.0 * P + (P - 1.0)) + 3.0 * (B0 + (P - 1.0) * B) + 2.0 * nd * (P + 1.0);
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START name_sample */
    const int32_t *T = dc->T;
    int32_t nR = dc->nR, v = dc->v;
    if (v == 3) {
        /* DC3: sort_sample stores a sample whose tuple equals its predecessor's as -i, so
         * naming needs no text loads; R offsets of the two blocks in locals (no ridx). */
        (void)T;
        int32_t o0 = LD(dc->off, 0), o1 = LD(dc->off, 1);
        int32_t name = 0;
        for (int32_t q = 0; q < nR; q++) {
            int32_t i = LD(S, q);
            if (i < 0) i = -i; else name++;
            ST(R, (i % 3 == 1 ? o0 : o1) + i / 3, name);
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

/* EVOLVE-BLOCK-START bound_name_sample */
    double nR = dc->nR, v = dc->v;
    /* DC3: 2 offset loads; per sample 1 load of S and 1 store (equal tuples are tagged) */
    if (dc->v == 3) return 2.0 + 2.0 * nR;
    return nR * (1.0 + 2.0 * v + 3.0);
/* EVOLVE-BLOCK-END */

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
        if (K1 >= (n + 2) / 3) {
            /* Large alphabet (deep levels, names nearly distinct): the counting pass misses
             * about four times per element (histogram, T[i] gathered in rank order, bucket
             * cursor, scattered store into out). Instead, bucket class 0 by T[i] with linked
             * lists in text order (T streamed, nx written sequentially; one random access to
             * the head array per element), sweep the heads writing out sequentially, and sort
             * only buckets with >= 2 entries by rank(i+1) (keys gathered once into tmp).
             * S is not scanned at all. */
            int32_t o0 = LD(dc->off, 0);
            int32_t *hd = sa_alloc(K1, sizeof(int32_t));
            int32_t *nx = sa_alloc((n + 2) / 3, sizeof(int32_t));
            for (int32_t c = 0; c < K1; c++) ST(hd, c, 0);
            for (int32_t i = 0, k = 0; i < n; i += 3, k++) {
                int32_t c = LD(T, i);
                ST(nx, k, LD(hd, c)); ST(hd, c, i + 1);
            }
            for (int32_t c = 0; c < K1; c++) {
                int32_t h = LD(hd, c);
                if (!h) continue;
                int32_t st = m, i = h - 1;
                h = LD(nx, i / 3); ST(out, m, i); m++;
                if (h) {
                    ST(tmp, st, i + 1 > last1 ? 0 : LD(rank, o0 + (i + 1) / 3));
                    while (h) {
                        i = h - 1; h = LD(nx, i / 3);
                        ST(out, m, i); ST(tmp, m, i + 1 > last1 ? 0 : LD(rank, o0 + (i + 1) / 3)); m++;
                    }
                    /* sort the pairs (tmp[q], out[q]), q in [st, m), by key: insertion sort on
                     * runs of 8, then bottom-up merges through scratch pairs (values copied back
                     * after an odd number of levels; keys are not needed afterwards) */
                    for (int32_t ra = st; ra < m; ra += 8) {
                        int32_t re = ra + 8 < m ? ra + 8 : m;
                        for (int32_t a = ra + 1; a < re; a++) {
                            int32_t kx = LD(tmp, a), x = LD(out, a), j = a;
                            while (j > ra) {
                                int32_t ky = LD(tmp, j - 1);
                                if (ky <= kx) break;
                                ST(tmp, j, ky); ST(out, j, LD(out, j - 1)); j--;
                            }
                            if (j != a) { ST(tmp, j, kx); ST(out, j, x); }
                        }
                    }
                    int32_t len = m - st;
                    if (len > 8) {
                        int32_t *ak = sa_alloc(len, sizeof(int32_t)), *av = sa_alloc(len, sizeof(int32_t));
                        int32_t *sk = tmp, *sv = out, *dk = ak, *dv = av, so = st, dof = 0;
                        for (int32_t wd = 8; wd < len; wd *= 2) {
                            for (int32_t lo = 0; lo < len; lo += 2 * wd) {
                                int32_t mid = lo + wd < len ? lo + wd : len, hi = mid + wd < len ? mid + wd : len;
                                int32_t p = lo, q = mid, k = lo, kp = 0, kq = 0;
                                if (p < mid) kp = LD(sk, so + p);
                                if (q < hi) kq = LD(sk, so + q);
                                while (p < mid || q < hi) {
                                    if (p >= mid || (q < hi && kq < kp)) {
                                        ST(dk, dof + k, kq); ST(dv, dof + k, LD(sv, so + q)); k++; q++;
                                        if (q < hi) kq = LD(sk, so + q);
                                    } else {
                                        ST(dk, dof + k, kp); ST(dv, dof + k, LD(sv, so + p)); k++; p++;
                                        if (p < mid) kp = LD(sk, so + p);
                                    }
                                }
                            }
                            int32_t *t = sk; sk = dk; dk = t; t = sv; sv = dv; dv = t;
                            int32_t o = so; so = dof; dof = o;
                        }
                        if (sv != out) for (int32_t q = 0; q < len; q++) ST(out, st + q, LD(sv, q));
                        sa_free(av); sa_free(ak);
                    }
                }
            }
            sa_free(nx);
            sa_free(hd);
            return m;
        }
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

/* EVOLVE-BLOCK-START bound_sort_class */
    double v = dc->v, nR = dc->nR, K = dc->K;
    if (dc->v == 3) {
        /* r = 2: nothing. r = 1: 1 load per S entry, 1 store per sample position < n.
         * r = 0 (m0 = ceil(n/3) elements): 1 load of last; 3 per bucket (zero, prefix sums);
         * histogram 3 per element; 1 load per S entry; distribution 4 per element. */
        double m0 = (double)((dc->n + 2) / 3);
        if (r == 2) return 1.0;
        if (r == 1) return 2.0 * nR;
        if (dc->K + 1 >= (dc->n + 2) / 3) {
            /* linked-list path: 2 setup loads; K1 head inits + K1 head loads; per element push 4
             * (T[i], old head, nx store, head store), sweep 2 (nx load, out store), key 2 (rank
             * load, tmp store); sort of a bucket of len entries: insertion on runs of m <= 8
             * costs (m-1)(2m+5) <= 19 m (per insert 2 loads, 1 stopping key load, 4 per shift,
             * 2 final stores); each merge level 4 per element (key load, key store, value load,
             * value store), at most L levels with 8 2^L >= m0 >= len; value copy back 2. */
            double L = 0, wd = 8;
            while (wd < m0) { wd *= 2; L++; }
            return 2.0 + 2.0 * (K + 1.0) + m0 * (29.0 + 4.0 * L);
        }
        return 1.0 + 3.0 * (K + 1.0) + nR + 7.0 * m0;
    }
    double m = (dc->n - r + v - 1) / v + 1.0;
    double d = dc->dr[r];
    /* 3 setup loads, 1 load per S entry; d == 0: 1 store per output.
     * d >= 1: zero + prefix sums 3 per bucket per digit; histogram 3 per element per digit;
     * fused first pass 4 per element; each later pass 5 per element. */
    if (d == 0) return 3.0 + nR + m;
    return 3.0 + nR + 3.0 * d * (K + 1.0) + m * (3.0 * d + 4.0 + 5.0 * (d - 1.0));
/* EVOLVE-BLOCK-END */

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
        /* Run keys: both lists are in suffix order, so their first characters, and their
         * character pairs (T[x], T[x+1]), are non-decreasing. On large texts with a small
         * alphabet each list is a few long runs of equal keys. At the start of a run its key
         * is loaded once and the run end is found by galloping + binary search over the list
         * (O(log) probes per run), so heads inside a run load no characters at all (T[i] and,
         * with pair keys, T[i+1]: scattered accesses that almost always miss). Pair keys
         * (w = 2) when (K+1)^2 <= n / 64, else single characters (w = 1). */
        int32_t K1 = dc->K + 1;
        int32_t w = 0;
        if (n >= 16384 && K1 <= n / 8) w = (K1 <= 46340 && K1 * K1 <= n / 4) ? 2 : 1;
        int32_t ea = 0, eb = 0;                         /* current run ends */
        if (m0 > 0) i = LD(L0, 0);
        if (m1 > 0) j = LD(L1, 0);
        while (p0 < m0 && p1 < m1) {
            if (w) {
                if (p0 == ea) {
                    a0 = LD(T, i); if (w == 2) a1 = LD(T, i + 1);
                    {   /* run end: galloping (probes p0+1, +2, +4, ...) then binary search; for a
                     * run of length len <= 2 ceil(log2 len) + 1 probes of 1 + w loads */
                    int32_t lo = p0, hi = m0, step = 1;
                    for (;;) {
                        if (step >= m0 - lo) break;
                        int32_t q = lo + step, x = LD(L0, q);
                        if (LD(T, x) != a0 || (w == 2 && LD(T, x + 1) != a1)) { hi = q; break; }
                        lo = q; step *= 2;
                    }
                    while (hi - lo > 1) {
                        int32_t mid = lo + (hi - lo) / 2, x = LD(L0, mid);
                        if (LD(T, x) == a0 && (w != 2 || LD(T, x + 1) == a1)) lo = mid; else hi = mid;
                    }
                    ea = hi;
                    }
                }
                if (p1 == eb) {
                    b0 = LD(T, j); if (w == 2) b1 = LD(T, j + 1);
                    {   /* run end: galloping (probes p1+1, +2, +4, ...) then binary search; for a
                     * run of length len <= 2 ceil(log2 len) + 1 probes of 1 + w loads */
                    int32_t lo = p1, hi = m1, step = 1;
                    for (;;) {
                        if (step >= m1 - lo) break;
                        int32_t q = lo + step, x = LD(L1, q);
                        if (LD(T, x) != b0 || (w == 2 && LD(T, x + 1) != b1)) { hi = q; break; }
                        lo = q; step *= 2;
                    }
                    while (hi - lo > 1) {
                        int32_t mid = lo + (hi - lo) / 2, x = LD(L1, mid);
                        if (LD(T, x) == b0 && (w != 2 || LD(T, x + 1) == b1)) lo = mid; else hi = mid;
                    }
                    eb = hi;
                    }
                }
            } else {
                if (!(fi & 1u)) { a0 = LD(T, i); fi |= 1u; }
                if (!(fj & 1u)) { b0 = LD(T, j); fj |= 1u; }
            }
            int less;                                   /* sample head j < class-0 head i? */
            if (b0 != a0) less = b0 < a0;
            else if (j % 3 == 1) {
                if (!(fj & 4u)) { rj = LD(rank, o1 + (j + 1) / 3); fj |= 4u; }
                if (!(fi & 4u)) { r1 = LD(rank, o0 + (i + 1) / 3); fi |= 4u; }
                less = rj < r1;
            } else {
                if (w != 2) {
                    if (!(fj & 2u)) { b1 = LD(T, j + 1); fj |= 2u; }
                    if (!(fi & 2u)) { a1 = LD(T, i + 1); fi |= 2u; }
                }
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

/* EVOLVE-BLOCK-START bound_merge */
    double n = dc->n, v = dc->v;
    if (dc->v == 3) {
        /* 6 setup loads; per output 1 store + 1 list load; keys loaded at most once per head
         * (plain path):
         * class 0 has 4 (T[i], T[i+1], rank(i+1), rank(i+2)), a residue-1 sample head 2
         * (T[j], rank(j+1)), a residue-2 sample head 3 (T[j], T[j+1], rank(j+2)). */
        double n0 = (double)((dc->n + 2) / 3), n1 = (double)((dc->n + 1) / 3), n2 = (double)(dc->n / 3);
        double K1 = dc->K + 1.0;
        if (dc->n >= 16384 && dc->K + 1 <= dc->n / 8) {
            /* run keys of w characters: heads load no characters (class 0: rank(i+1),
             * rank(i+2) and, if w == 1, T[i+1]; residue-1 sample head: rank(j+1); residue-2:
             * rank(j+2) and, if w == 1, T[j+1]). A list of m entries has at most
             * R = min(m, #keys) runs (#keys = K for w = 1, K (K+1) for w = 2: first characters
             * are >= 1); per run w key loads and <= 2 floor(log2 len) + 1 probes of 1 + w loads
             * (galloping matches at offsets 2^k - 1 <= len - 1, one mismatch, then a binary
             * search over 2^k). As log2 is concave and the run lengths sum to m, the probes of a
             * list total <= R (2 log2(m / R) + 1) <= R (2 t + 1) with R 2^t >= m. */
            double w = (dc->K + 1 <= 46340 && (dc->K + 1) * (dc->K + 1) <= dc->n / 4) ? 2.0 : 1.0;
            double keys = w == 2.0 ? (K1 - 1.0) * K1 : K1 - 1.0;
            double runs = 0;
            for (int l = 0; l < 2; l++) {
                double m = l == 0 ? n0 : n1 + n2;
                double R = keys < m ? keys : m, t = 0, pw = R;
                if (R < 1.0) continue;
                while (pw < m) { pw *= 2; t++; }
                runs += R * (w + (1.0 + w) * (2.0 * t + 1.0));
            }
            return 6.0 + 2.0 * n + (4.0 - w) * n0 + 1.0 * n1 + (3.0 - w) * n2 + runs;
        }
        return 6.0 + 2.0 * n + 4.0 * n0 + 2.0 * n1 + 3.0 * n2;
    }
    return 2.0 * v + n * (3.0 + v * (3.0 + 1.0 + 2.0 * v + 6.0));
/* EVOLVE-BLOCK-END */

/* EVOLVE-BLOCK-START helpers */
/* (new static helper functions may go here) */
/* EVOLVE-BLOCK-END */

```

# Task
Look for the single biggest bottleneck and remove it.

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
