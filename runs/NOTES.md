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
