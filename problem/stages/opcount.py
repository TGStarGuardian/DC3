"""Stage `opcount` (see stages/opcount.sh). Usage: opcount.py SA_OPS DEV_DIR RESULT_JSON

Scores
  ops_per_char         geometric mean over the dev files of operations / n   (lower is better)
  fitness_ops          ops_per_char * (1 + 0.01 * (unclaimed + loose))         (the Fitness)
  unclaimed, loose     kernels with no claimed bound / with a bound more than 2x the worst measured call
  peak_bytes_per_char  largest peak memory / n over the dev files
  top_v                period chosen at the top level
A claimed bound below a measured call fails the stage.
"""
import json
import math
import subprocess
import sys
from pathlib import Path

PEAK_LIMIT = 40.0          # bytes per input character


def main():
    exe, dev, result = sys.argv[1], Path(sys.argv[2]), sys.argv[3]
    files = sorted(dev.glob("*.1M")) + sorted(dev.glob("*.16M"))
    rows, logsum, peak, top_v = [], 0.0, 0.0, 0
    kern = {}
    violations = []
    for f in files:
        p = subprocess.run([exe, "ops", str(f)], capture_output=True, text=True, timeout=1200)
        if p.returncode != 0:
            json.dump({"passed": False, "feedback": f"{f.name}: exit {p.returncode}\n{p.stderr[-1500:]}"},
                      open(result, "w"))
            return
        d = json.loads(p.stdout)
        n = d["n"]
        opc = d["ops"] / n
        logsum += math.log(opc)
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
        rows.append(f"{f.name:16} {opc:8.2f} ops/char (depth {d['max_depth']}; {', '.join(parts)})")
    gm = math.exp(logsum / len(files))
    unclaimed = sum(a["unclaimed"] for a in kern.values())
    loose = sum(1 for a in kern.values() if not a["unclaimed"] and a["worst"] < 0.5)
    fitness = gm * (1 + 0.01 * (unclaimed + loose))
    claims = "; ".join(f"{k}: " + ("no claim" if a["unclaimed"] else f"worst ops/bound {a['worst']:.3f}")
                       for k, a in kern.items())
    mean_k = ", ".join(f"{k} {a['ops']:.1f}" for k, a in kern.items())
    fb = (f"ops/char geometric mean {gm:.3f} (mean per kernel: {mean_k})\n"
          f"claims: {claims}\npeak memory {peak:.1f} bytes/char (limit {PEAK_LIMIT:g})\n" + "\n".join(rows))
    passed = not violations and peak <= PEAK_LIMIT
    if violations:
        fb = "CLAIMED BOUND VIOLATED:\n" + "\n".join(violations[:10]) + "\n" + fb
    if peak > PEAK_LIMIT:
        fb = f"PEAK MEMORY {peak:.1f} bytes/char exceeds {PEAK_LIMIT:g}\n" + fb
    json.dump({"passed": passed, "feedback": fb[-1990:],
               "scores": {"fitness_ops": fitness, "ops_per_char": gm, "unclaimed": unclaimed,
                          "loose": loose, "peak_bytes_per_char": peak, "top_v": top_v}},
              open(result, "w"))


if __name__ == "__main__":
    main()
