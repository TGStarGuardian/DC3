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
