/* sa.h — public interface. FROZEN. */
#ifndef SA_H
#define SA_H
#include <stdint.h>

/* Suffix array of text[0..n), bytes, 0 <= n < 2^31. SA receives n positions in lexicographic order. */
void sa_build(const uint8_t *text, int32_t *SA, int32_t n);

/* Instrumentation (meaningful only in a -DCOUNT_OPS build). */
#define SA_NKERNELS 4
extern const char *const sa_kernel_names[SA_NKERNELS];
typedef struct {
    uint64_t ops[SA_NKERNELS];         /* operations spent inside each kernel */
    uint64_t calls[SA_NKERNELS];
    uint64_t violations[SA_NKERNELS];  /* calls whose ops exceeded the kernel's claimed bound */
    double worst_ratio[SA_NKERNELS];   /* max over calls of ops / claimed bound */
    int unclaimed[SA_NKERNELS];        /* the kernel's bound function returned SA_NO_CLAIM */
    uint64_t peak_bytes, cur_bytes;
    int max_depth;
    int top_v;                         /* period chosen at recursion depth 0 */
} sa_stats_t;
extern sa_stats_t sa_stats;
#define SA_NO_CLAIM 1e300
#endif
