# Vast.ai spend (cap: $20)

| Instance | Machine | Rate | Started (UTC) | Stopped (UTC) | Approx. cost | What |
|---|---|---|---|---|---|---|
| 64332110 | AMD Ryzen 5 7600X, Sweden (offer 64135053) | $0.155/h + storage | 2026-12-06 02:27 | 2026-12-06 02:50 | ~$0.07 | First timing run: 5 sorters × 9 dev 16M files, 5 reps, pinned to core 2 |

Notes: the container reports the `powersave` frequency governor, and the container cannot change it. Timings are medians of 5 runs after one warm-up.
| 64332110 | same | $0.155/h + storage | 2026-12-06 03:38 | 2026-12-06 03:57 | ~$0.05 | Second timing run: + p00041 (run-1 best) and run-2 p00008 |
| 64332110 | same | $0.155/h + storage | 2026-12-06 05:00 | 2026-12-06 05:17 | ~$0.05 | Third timing run: + run-2 p00034 |

Running total: about $0.17 of $20, plus a few cents of storage while the instance is stopped.
