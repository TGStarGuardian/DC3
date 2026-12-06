# Timing

- `programs/`: evolved programs to time (copied from `runs/*/programs/<id>/source.c`).
- `results/`: raw logs from `scripts/vast_bench.sh`. Each `RESULT {...}` line is one algorithm on one file: median and minimum seconds over the repetitions.
- `SPEND.md`: Vast.ai rentals and their cost.

## First run: 2026-12-06, Ryzen 5 7600X, dev 16M files, median seconds

| File | libsais | divsufsort | K–S DC3 | seed (dcv0) | p00029 (dcv1) | p00029 / K–S |
|---|---|---|---|---|---|---|
| dna | 0.205 | 0.588 | 2.325 | 5.900 | 2.358 | 1.01 |
| english | 0.215 | 0.432 | 2.577 | 5.570 | 2.718 | 1.05 |
| fibonacci | 0.183 | 0.687 | 1.540 | 5.320 | 1.626 | 1.06 |
| proteins | 0.253 | 0.686 | 2.395 | 5.793 | 2.444 | 1.02 |
| rand256 | 0.176 | 0.400 | 2.159 | 5.236 | 2.212 | 1.02 |
| rand4 | 0.214 | 0.638 | 2.040 | 5.643 | 2.035 | 1.00 |
| repetitive | 0.200 | 0.430 | 2.622 | 6.140 | 2.654 | 1.01 |
| sources | 0.195 | 0.366 | 2.475 | 5.271 | 2.616 | 1.06 |
| unary | 0.076 | 0.019 | 0.485 | 1.715 | 0.626 | 1.29 |
| **geomean** | **0.183** | **0.355** | **1.889** | **4.911** | **1.994** | **1.06** |

## Second run: 2026-12-06 03:38, same machine, dev 16M files, median seconds

dcv0 is the run-2 seed (= run-1 best p00041), dcv1 is p00029, dcv2 is p00041 again, and dcv3 is run-2 p00008. Run 2's Fitness includes the cache term.

| File | libsais | divsufsort | K–S DC3 | p00029 | p00041 | **r2 p00008** | p00008 / K–S |
|---|---|---|---|---|---|---|---|
| dna | 0.203 | 0.589 | 2.322 | 2.364 | 2.244 | **1.864** | 0.80 |
| english | 0.214 | 0.438 | 2.578 | 2.718 | 2.497 | **1.952** | 0.76 |
| fibonacci | 0.185 | 0.675 | 1.544 | 1.634 | 1.615 | **1.528** | 0.99 |
| proteins | 0.253 | 0.682 | 2.424 | 2.440 | 2.285 | **1.740** | 0.72 |
| rand256 | 0.176 | 0.401 | 2.139 | 2.185 | 2.036 | **1.459** | 0.68 |
| rand4 | 0.212 | 0.638 | 2.002 | 2.002 | 1.949 | **1.724** | 0.86 |
| repetitive | 0.197 | 0.432 | 2.604 | 2.653 | 2.491 | **2.146** | 0.82 |
| sources | 0.195 | 0.367 | 2.458 | 2.612 | 2.397 | **1.965** | 0.80 |
| unary | 0.077 | 0.023 | 0.473 | 0.615 | 0.520 | 0.514 | 1.09 |
| **geomean** | **0.182** | **0.364** | **1.878** | **1.985** | **1.851** | **1.554** | **0.83** |

Run-1 timings were reproduced within 1%. Adding the cache term to the Fitness turned "fewer operations" into actual speed: p00008 is 17% faster than K–S DC3 by geomean and wins on 8 of 9 files. It loses only on unary. libsais is still about 8.5× faster.

## Third run: 2026-12-06 05:00, same machine, dev 16M files, median seconds

| File | libsais | divsufsort | K–S DC3 | r2 p00008 | **r2 p00034** | p00034 / K–S |
|---|---|---|---|---|---|---|
| dna | 0.202 | 0.591 | 2.336 | 1.866 | **1.603** | 0.69 |
| english | 0.214 | 0.437 | 2.584 | 1.958 | **1.954** | 0.76 |
| fibonacci | 0.184 | 0.693 | 1.556 | 1.522 | **1.043** | 0.67 |
| proteins | 0.259 | 0.676 | 2.387 | 1.743 | **1.631** | 0.68 |
| rand256 | 0.177 | 0.398 | 2.141 | 1.459 | **1.395** | 0.65 |
| rand4 | 0.213 | 0.636 | 2.027 | 1.736 | **1.443** | 0.71 |
| repetitive | 0.197 | 0.430 | 2.620 | 2.142 | **2.063** | 0.79 |
| sources | 0.196 | 0.368 | 2.467 | 1.966 | **1.932** | 0.78 |
| unary | 0.077 | 0.014 | 0.483 | 0.523 | 0.489 | 1.01 |
| **geomean** | **0.183** | **0.344** | **1.887** | **1.558** | **1.402** | **0.74** |

p00034 (cost 119.9) is 26% faster than K–S DC3 by geomean. It is within 1% of K–S DC3 on unary and faster on every other file.
