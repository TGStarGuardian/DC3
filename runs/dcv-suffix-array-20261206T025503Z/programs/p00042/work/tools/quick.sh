#!/usr/bin/env bash
# Quick self-check for agents: build FILE.c (a full sa.c), run the interface rules, 300 random
# texts and the 1M dev files under ASan, and print ops/char, cache misses/char, cost (= ops + 6 x misses)
# per 1M dev file and the claim ratios.
#   bash problem/tools/quick.sh path/to/child.c
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
F="$(realpath "$1")"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
cp -r "$ROOT/problem/src" "$ROOT/problem/harness" "$W/"; cp "$F" "$W/src/sa.c"
LS="$ROOT/third_party/src/libsais"
CF="-std=c11 -pedantic-errors -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Werror=incompatible-pointer-types -I$LS/include"
python3 "$ROOT/problem/stages/interface.py" "$W/src/sa.c" "$W/if.json"; python3 -c "import json;d=json.load(open('$W/if.json'));print('interface:',d['feedback']);exit(0 if d['passed'] else 1)"
gcc $CF -O1 -g -DCOUNT_OPS -fsanitize=address,undefined -fno-sanitize-recover=all -o "$W/a" "$W/src/sa.c" "$W/src/cachesim.c" "$W/harness/sa_tool.c" "$ROOT/build/libsais.o"
gcc $CF -O2 -DCOUNT_OPS -o "$W/o" "$W/src/sa.c" "$W/src/cachesim.c" "$W/harness/sa_tool.c" "$ROOT/build/libsais.o"
"$W/a" rand 99 300 3000
for f in "$ROOT"/corpus/data/dev/*.1M; do "$W/a" check "$f" > /dev/null || { echo "WRONG on $f"; exit 1; }; done
for f in "$ROOT"/corpus/data/dev/*.1M; do
  SA_CACHESIM=1 "$W/o" ops "$f" | python3 -c "import json,sys; d=json.load(sys.stdin); print(f\"{'$(basename $f)':16} {d['ops']/d['n']:8.2f} ops/char  {d['cache_misses']/d['n']:6.2f} misses/char  cost {d['ops']/d['n']+6*d['cache_misses']/d['n']:8.2f}  peak {d['peak_bytes']/d['n']:.1f} B/char  \" + ', '.join(f\"{k} {x['ops']/d['n']:.1f} (ratio {x['worst_ratio']:.2f}{' VIOLATED' if x['violations'] else ''})\" for k,x in d['kernels'].items()))"
done
