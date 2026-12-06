/* opcount.h — the cost model. FROZEN: not part of any Evolve block.
 *
 * Cost model (see docs/COST_MODEL.md): one operation = one load or one store of an array
 * element. Every array access in sa.c goes through LD / ST, and the interface stage rejects any
 * other way of touching memory inside an Evolve block ([ ], unary *, pointer casts, mem*()).
 * Element types are at most 32 bits wide, so one operation moves at most one 32-bit word.
 *
 * Built with -DCOUNT_OPS the macros count; otherwise they compile to plain accesses.
 */
#ifndef OPCOUNT_H
#define OPCOUNT_H
#include <stdint.h>

#ifdef COUNT_OPS
extern uint64_t sa_ops_ld, sa_ops_st;
#define LD(a, i) (sa_ops_ld++, (a)[i])
#define ST(a, i, x) (sa_ops_st++, (a)[i] = (x))
#define OPS_NOW() (sa_ops_ld + sa_ops_st)
#else
#define LD(a, i) ((a)[i])
#define ST(a, i, x) ((a)[i] = (x))
#define OPS_NOW() ((uint64_t)0)
#endif

#endif
