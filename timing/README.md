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
