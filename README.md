# DC3

Evolving low-constant suffix array construction by the difference-cover algorithm DC-v
(Kärkkäinen–Sanders–Burkhardt; DC3 is v = 3). Coding agents propose changes to the kernels of a
fixed DC-v skeleton; an evaluator checks correctness and counts operations under an explicit cost
model; the best programs are timed against the standard suffix sorters.

| Path | What |
|---|---|
| `problem/` | The evolved program (`src/sa.c`: frozen skeleton + Evolve blocks), harness, Evaluator stages, rules and background for agents |
| `problem/background/COST_MODEL.md` | The cost model: one operation = one array load or store (≤ 32 bits); Fitness definition |
| `problem/background/RULES.md` | What code inside Evolve blocks may do (enforced by `problem/stages/interface.py`) |
| `evolver/` | The evolutionary engine (AlphaEvolve-style); spec and ADRs in `docs/evolver/` |
| `evolver/agent_drop.py` | Backend in which coding agents, not API calls, write Proposals (ADR 0006) |
| `baselines/` | Clean-room DC3 in the Kärkkäinen–Sanders structure; timing harness for all sorters |
| `third_party/fetch.sh` | libsais and libdivsufsort at pinned commits (not vendored) |
| `corpus/make_dev.py` | Deterministic development corpus (18 files, 1 MiB and 16 MiB) |
| `runs/` | Evolution runs: every Program, prompt, rationale and Stage result |

## Reproduce

```
scripts/evolve.sh check                     # seed through every Stage
scripts/evolve.sh run --max-evaluations 200 # a Run; agents answer `evolver queue runs/<id> --pending`
baselines/build.sh problem/src/sa.c runs/<id>/best/source.c
build/bench time libsais corpus/data/dev/english.16M 5
```

Requires gcc, Python ≥ 3.11 and valgrind.

## Cost model in one paragraph

Every array access in the kernels goes through `LD`/`ST`; a build with `-DCOUNT_OPS` counts them.
Fitness is operations per input character (geometric mean over the dev corpus), lower is better.
Each kernel also returns a claimed upper bound on its own operations per call; the evaluator checks
the claim on every call, so the winning program arrives with the per-kernel bounds the paper proves.
Executed instructions (Cachegrind) are reported alongside, so savings in counted operations cannot
hide arbitrary uncounted work.

## License

MIT (see `LICENSE`). Third-party sorters are fetched, not redistributed: libsais (Apache-2.0),
libdivsufsort (MIT).
