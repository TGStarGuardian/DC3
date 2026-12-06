"""Stage `cachegrind` (see stages/cachegrind.sh). Usage: cachegrind.py SA_REL DEV_DIR RESULT_JSON
Score ir_per_char: geometric mean over a subset of 1M dev files of instructions executed by
sa_build per character (process total minus the same process on a 1-byte text). A secondary Score and Feature: it sees work the cost model does not count.
"""
import json
import math
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

FILES = ["english", "dna", "rand256", "repetitive", "unary"]


def main():
    exe, dev, result = sys.argv[1], Path(sys.argv[2]), sys.argv[3]
    logsum, rows = 0.0, []

    def instructions(f, limit):
        with tempfile.TemporaryDirectory() as td:
            out = os.path.join(td, "cg.out")
            p = subprocess.run(["valgrind", "--tool=cachegrind", "--cache-sim=no",
                                f"--cachegrind-out-file={out}", exe, "time", str(f), "1", str(limit)],
                               capture_output=True, text=True, timeout=1200)
            if p.returncode != 0:
                raise RuntimeError(p.stderr[-1500:])
            summary = [l for l in open(out) if l.startswith("summary:")][0]
            return int(re.findall(r"\d+", summary)[0])

    for name in FILES:
        f = dev / f"{name}.1M"
        n = f.stat().st_size
        try:
            # whole process minus the same process on a 1-byte text: what sa_build executes
            ir = instructions(f, n) - instructions(f, 1)
        except RuntimeError as e:
            json.dump({"passed": False, "feedback": str(e)}, open(result, "w"))
            return
        logsum += math.log(ir / n)
        rows.append(f"{name}.1M {ir / n:.1f} instr/char")
    gm = math.exp(logsum / len(FILES))
    json.dump({"passed": True, "scores": {"ir_per_char": gm},
               "feedback": f"instructions/char geometric mean {gm:.1f}: " + "; ".join(rows)}, open(result, "w"))


if __name__ == "__main__":
    main()
