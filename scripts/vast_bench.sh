#!/usr/bin/env bash
# On-start script for the Vast.ai timing machine (also runnable on any Linux box).
# Clones this repository at REF, builds every sorter plus each timing/programs/*.c, and prints
# one "RESULT {json}" line per (algorithm, file). Results are read back from the instance log.
#   REF=dev CORPUS=dev REPS=5 CORE=2 bash scripts/vast_bench.sh
set -uo pipefail
REF="${REF:-dev}"; CORPUS="${CORPUS:-dev}"; REPS="${REPS:-5}"; CORE="${CORE:-2}"
export DEBIAN_FRONTEND=noninteractive
command -v gcc >/dev/null && command -v git >/dev/null && command -v python3 >/dev/null || \
    { apt-get update -qq && apt-get install -y -qq build-essential git python3 util-linux curl >/dev/null; }
W=/root/dc3-bench; rm -rf "$W"
git clone -q --depth 1 --branch "$REF" https://github.com/TGStarGuardian/DC3 "$W" && cd "$W" || exit 1
echo "MACHINE $(python3 - <<'P'
import json, os, platform, subprocess
cpu = [l.split(':', 1)[1].strip() for l in open('/proc/cpuinfo') if l.startswith('model name')]
gov = ''
try: gov = open('/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor').read().strip()
except OSError: pass
print(json.dumps({"cpu": cpu[0] if cpu else '?', "logical_cpus": len(cpu), "kernel": platform.release(),
                  "governor": gov, "gcc": subprocess.run(['gcc', '-dumpfullversion'], capture_output=True, text=True).stdout.strip(),
                  "commit": subprocess.run(['git', 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip()}))
P
)"
case "$CORPUS" in
    dev) python3 corpus/make_dev.py >/dev/null; FILES=$(ls corpus/data/dev/*.16M) ;;
    official) bash corpus/fetch_official.sh >/dev/null; FILES=$(ls corpus/data/official/*) ;;
esac
progs=(timing/programs/*.c); [ -e "${progs[0]}" ] || progs=()
baselines/build.sh problem/src/sa.c "${progs[@]}" > build.log 2>&1 || { echo "BUILDFAIL"; tail -20 build.log; exit 1; }
grep '^dcv' build.log | sed 's/^/PROGRAM /'
for f in $FILES; do
    for a in $(build/bench list); do
        build/bench check "$a" "$f" > /dev/null || { echo "RESULT {\"algo\": \"$a\", \"file\": \"$(basename "$f")\", \"error\": \"wrong\"}"; continue; }
        r=$(taskset -c "$CORE" build/bench time "$a" "$f" "$REPS")
        echo "RESULT ${r%\}}, \"file\": \"$(basename "$f")\"}"
    done
done
echo "BENCH-DONE"
