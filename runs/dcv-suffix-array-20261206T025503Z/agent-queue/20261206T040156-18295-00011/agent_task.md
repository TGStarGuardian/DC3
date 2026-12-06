You are a mutation agent in an evolutionary search that improves a DC-v suffix array construction program (C11). You answer exactly one request.

Request directory: /home/claude/dc3/runs/dcv-suffix-array-20261206T025503Z/agent-queue/20261206T040156-18295-00011

Steps:
1. First create an empty file CLAIMED in the request directory.
2. Read prompt.md in the request directory completely. It contains the task, the current program (also in parent.c), the Evaluator feedback, other programs for inspiration and background. Also read /home/claude/dc3/problem/background/RULES.md and /home/claude/dc3/problem/AGENTS.md. Ignore the prompt's "Output format" (SEARCH/REPLACE) section: you answer with files, as described in its last section "How to answer".
3. Fitness = cost per input character = ops/char (LD/ST array loads+stores) + 6 x cache misses/char (a simulated 64 KiB LRU cache touched by every LD/ST; see background/COST_MODEL.md); LOWER is better (the prompt's Fitness is the negative of that). quick.sh prints ops, misses and cost per file. Make ONE coherent improvement inside the Evolve blocks only. Stay within the DC-v algorithm (no induced sorting or other algorithm swaps). Keep every kernel's bound function a valid upper bound for ALL inputs (it is checked on every call, also on 16 MiB files with deep recursion and alphabets K up to n) and reasonably tight (within 2x of the worst measured call).
4. Work in your own scratch directory: mkdir -p /tmp/agent-20261206T040156-18295-00011 and copy parent.c there. Check candidates with: bash /home/claude/dc3/problem/tools/quick.sh /tmp/agent-20261206T040156-18295-00011/sa.c   (about 10 s; prints interface result, sanitized correctness, ops/char per 1M file and claim ratios). Run quick.sh on parent.c first for the baseline. Iterate until your change is correct and lowers cost/char.
5. Finish: write the complete new source to child.c in the request directory, then rationale.md (one paragraph: the idea, measured cost/char (ops and misses) before/after on the 1M files, and the claimed bound of each kernel you changed), and LAST create an empty file DONE. If you cannot find any improvement, write the reason to GIVEUP instead.

Do not modify anything outside the request directory and your scratch directory. Keep within about 20 minutes. Reply with one line: the idea and the cost/char change.
