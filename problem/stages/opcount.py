"""Stage `opcount` (see stages/opcount.sh). Usage: opcount.py SA_OPS DEV_DIR RESULT_JSON

Scores
  ops_per_char         geometric mean over the dev files of operations / n   (lower is better)
  misses_per_char      geometric mean over the 1M dev files of simulated cache misses / n
                       (fully associative LRU, 1024 lines x 64 B; see background/COST_MODEL.md)
  cost_per_char        ops_per_char + LAMBDA * misses_per_char
  fitness_cost         cost_per_char * (1 + 0.01 * (unclaimed + loose))        (the Fitness)
  fitness_ops          ops_per_char * (1 + 0.01 * (unclaimed + loose))        (run-1 Fitness, kept for comparison)
  unclaimed, loose     kernels with no claimed bound / with a bound more than 2x the worst measured call
  peak_bytes_per_char  largest peak memory / n over the dev files
  top_v                period chosen at the top level
A claimed bound below a measured call fails the stage.
"""
import json
import math
import os
import subprocess
import sys
from pathlib import Path

PEAK_LIMIT = 40.0          # bytes per input character
LAMBDA = 6.0               # operations per cache miss; least-squares fit to Ryzen 5 7600X timings (timing/README.md)


def main():
    exe, dev, result = sys.argv[1], Path(sys.argv[2]), sys.argv[3]
    files = sorted(dev.glob("*.1M")) + sorted(dev.glob("*.16M"))
    rows, logsum, peak, top_v = [], 0.0, 0.0, 0
    misslog, nmiss = 0.0, 0
    kern = {}
    violations = []
    for f in files:
        env = dict(os.environ)
        sim = f.name.endswith(".1M")
        if sim:
            env["SA_CACHESIM"] = "1"
        p = subprocess.run([exe, "ops", str(f)], capture_output=True, text=True, timeout=1200, env=env)
        if p.returncode != 0:
            json.dump({"passed": False, "feedback": f"{f.name}: exit {p.returncode}\n{p.stderr[-1500:]}"},
                      open(result, "w"))
            return
        d = json.loads(p.stdout)
        n = d["n"]
        opc = d["ops"] / n
        logsum += math.log(opc)
        if sim:
            misslog += math.log(max(d["cache_misses"], 1) / n)
            nmiss += 1
        peak = max(peak, d["peak_bytes"] / n)
        top_v = d["top_v"]
        parts = []
        for k, x in d["kernels"].items():
            a = kern.setdefault(k, {"worst": 0.0, "unclaimed": 0, "ops": 0.0})
            a["worst"] = max(a["worst"], x["worst_ratio"])
            a["unclaimed"] |= x["unclaimed"]
            a["ops"] += x["ops"] / n / len(files)
            if x["violations"]:
                violations.append(f"{f.name}: {k} exceeded its claimed bound in {x['violations']} of "
                                  f"{x['calls']} calls (worst ops/bound = {x['worst_ratio']:.3f})")
            parts.append(f"{k} {x['ops'] / n:.1f}")
        mc = f", {d['cache_misses'] / n:.2f} misses/char" if sim else ""
        rows.append(f"{f.name:16} {opc:8.2f} ops/char{mc} (depth {d['max_depth']}; {', '.join(parts)})")
    gm = math.exp(logsum / len(files))
    mpc = math.exp(misslog / nmiss)
    cost = gm + LAMBDA * mpc
    unclaimed = sum(a["unclaimed"] for a in kern.values())
    loose = sum(1 for a in kern.values() if not a["unclaimed"] and a["worst"] < 0.5)
    penalty = 1 + 0.01 * (unclaimed + loose)
    fitness = gm * penalty
    claims = "; ".join(f"{k}: " + ("no claim" if a["unclaimed"] else f"worst ops/bound {a['worst']:.3f}")
                       for k, a in kern.items())
    mean_k = ", ".join(f"{k} {a['ops']:.1f}" for k, a in kern.items())
    fb = (f"cost/char {cost:.3f} = ops {gm:.3f} + {LAMBDA:g} x cache misses {mpc:.3f} (geometric means)\n"
          f"ops per kernel (mean): {mean_k}\n"
          f"claims: {claims}\npeak memory {peak:.1f} bytes/char (limit {PEAK_LIMIT:g})\n" + "\n".join(rows))
    passed = not violations and peak <= PEAK_LIMIT
    if violations:
        fb = "CLAIMED BOUND VIOLATED:\n" + "\n".join(violations[:10]) + "\n" + fb
    if peak > PEAK_LIMIT:
        fb = f"PEAK MEMORY {peak:.1f} bytes/char exceeds {PEAK_LIMIT:g}\n" + fb
    json.dump({"passed": passed, "feedback": fb[-1990:],
               "scores": {"fitness_cost": cost * penalty, "cost_per_char": cost, "misses_per_char": mpc,
                          "fitness_ops": fitness, "ops_per_char": gm, "unclaimed": unclaimed,
                          "loose": loose, "peak_bytes_per_char": peak, "top_v": top_v}},
              open(result, "w"))


if __name__ == "__main__":
    main()
