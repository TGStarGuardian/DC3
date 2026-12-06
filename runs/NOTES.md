# Run log

Every Run directory holds its own records: every Program, prompt, agent request, child, rationale and Stage result, plus `run.sqlite` and `events.jsonl`. This file records what the records cannot show, which is human or orchestrator interventions.

## dcv-suffix-array-20261206T012612Z (pilot, 1 island)

- **Evaluations 1–3** were a smoke test of the agent loop. Requests 00000 and 00001 used the standard agent prompt. Request 00002 (child p00003) got one extra sentence from the orchestrator: it was told that the v=3 merge had already been improved and to pick a different kernel. From 00003 on, every request uses the fixed `scripts/agent_prompt.md`, filled in by `scripts/agent_requests.py`.
- **After evaluation 3**, `config.lock.toml` was repaired by hand: line `intervals = 3` was removed from feature `v`. A bug in the evolver had written both `intervals` and `boundaries`, so the locked config could not be loaded again. It is fixed in `evolver/config.py` and covered by a regression test. The Feature's meaning did not change: 3 bins from the boundaries.
- **Evaluations 28–39** (batch 4): child p00039 of request 20261206T024201-288-00009 packs `T[i]` together with a sample index into one 32-bit word when the packed value fits, which holds up to about n = 25M at K = 256. That is a word-RAM assumption the paper has to state (word ≥ log n + log σ bits). Above that size the code falls back to the unpacked path, and its bound accounts for that.
- **Run 1 ended after 39 evaluations** (best p00041: 73.4 ops/char). The first Vast.ai timings (timing/README.md) showed that cutting operations alone left the best program about 6% slower than the K–S DC3 baseline. The user chose to add a cache-miss term to the Fitness, so the evaluator changed, and Fitness values from run 1 cannot be compared with later ones.

## Run 2 (pilot, 1 island): Fitness = ops/char + 6 × simulated cache misses/char

- The cost model now has a second count. Every LD/ST also touches a simulated fully associative LRU cache of 1024 lines × 64 B, measured on the 1M dev files. λ = 6 comes from a rough least-squares fit to the 7600X timings of the run-1 seed and p00029; see background/COST_MODEL.md.
- **The seed of run 2 is run 1's best program (p00041)**, so the agents' run-1 gains carry over. The original seed is kept as `baselines/dcv_seed_run1.c`.
- **Counting-macro fix found while adding the cache model:** a first draft evaluated `&(a)[i]` twice, so nested `LD(LD(x, j), k)` was double-counted. The final macros use `__typeof__` (its operand is not evaluated) and count each access exactly once. Run-1 counts were not affected, because they used the old macros. The new macros reproduce the run-1 numbers exactly for the seed, p00029 and p00041.
- **Run 2, evaluations 1–12:** the cache term changed what agents do. They traded a few operations for fewer scattered accesses: sort_sample passes carry their digits with each record, deep recursion levels use MSD buckets, and naming is marked during the last radix pass. Best cost went from 166.0 to 137.1 (p00008).
- **Weaknesses in the claims check, found in run 2 (fix before the full run, because it needs a new frozen skeleton):**
  1. "Loose" is judged by the worst ops/bound ratio over all calls. A kernel with several paths can carry a very loose bound on one path while another path keeps the worst ratio at 1.00. Planned fix: judge looseness by total ops / total claimed bound per kernel.
  2. Some children tune thresholds to the simulated cache size. For example, one child switches paths at n ≥ 16384 because T no longer fits in 64 KiB. Such choices are machine parameters and must be reported as such.
- **Run 2, evaluations 25–36:** children combine kernels across lineages (the run-key merge, MSD and two-digit sorting, the pair probe). Several children carry data-adaptive heuristics with magic constants tuned on the dev corpus: a pair-diversity probe that switches above 2048 distinct pairs, a narrow-alphabet (≤ 20 symbols) remap, and a merge locality probe (64 heads within 48 positions). The official Pizza&Chili/Silesia run will show whether these generalise.
- **Skeleton issue found by an agent:** the `helpers` Evolve block sits after the kernels, so a helper cannot be called from a kernel without a prototype. Agents inline code instead. Fix for the full run: move the helpers block above the kernels.
