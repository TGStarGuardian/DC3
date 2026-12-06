/* opcount.h — the cost model. FROZEN: not part of any Evolve block.
 *
 * Cost model (see docs/COST_MODEL.md): one operation = one load or one store of an array
 * element. Every array access in sa.c goes through LD / ST, and the interface stage rejects any
 * other way of touching memory inside an Evolve block ([ ], unary *, pointer casts, mem*()).
 * Element types are at most 32 bits wide, so one operation moves at most one 32-bit word.
 *
 * Built with -DCOUNT_OPS the macros count; otherwise they compile to plain accesses.
 * A counting build can also simulate a cache (sa_cs_on): see background/COST_MODEL.md.
 */
#ifndef OPCOUNT_H
#define OPCOUNT_H
#include <stdint.h>

#ifdef COUNT_OPS
extern uint64_t sa_ops_ld, sa_ops_st;
/* Cache model (second cost measure): a fully associative LRU cache of SA_CS_LINES lines of
 * SA_CS_LINE bytes. Every LD / ST touches it; a touch of a line not in the cache is a miss.
 * Off unless the harness turns it on (it is slow). */
extern int sa_cs_on;
void sa_cs_touch(const void *addr);
static inline void *sa_cs_pass(const void *p) { if (sa_cs_on) sa_cs_touch(p); return (void *)p; }
/* &(a)[i] is evaluated exactly once (the __typeof__ operand is not evaluated), so nested
 * LD(LD(x, j), k) counts each load once. */
#define LD(a, i) (sa_ops_ld++, *(__typeof__(&(a)[i]))sa_cs_pass(&(a)[i]))
#define ST(a, i, x) (sa_ops_st++, *(__typeof__(&(a)[i]))sa_cs_pass(&(a)[i]) = (x))
#define OPS_NOW() (sa_ops_ld + sa_ops_st)
#else
#define LD(a, i) ((a)[i])
#define ST(a, i, x) ((a)[i] = (x))
#define OPS_NOW() ((uint64_t)0)
#endif

#endif
