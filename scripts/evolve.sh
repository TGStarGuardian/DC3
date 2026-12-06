#!/usr/bin/env bash
# Run the evolver on problem/ with everything it needs in place.
#   scripts/evolve.sh check
#   scripts/evolve.sh run    [--max-evaluations N]
#   scripts/evolve.sh resume runs/<run-id> [--max-evaluations N]
set -euo pipefail
cd "$(dirname "$0")/.."
export DC3_ROOT="$PWD"
[ -x .venv/bin/evolver ] || { python3 -m venv .venv && .venv/bin/pip install -q -e '.[test]'; }
third_party/fetch.sh > /dev/null
[ -f build/libsais.o ] || { mkdir -p build; gcc -O2 -c third_party/src/libsais/src/libsais.c \
    -Ithird_party/src/libsais/include -o build/libsais.o; }
[ -f corpus/data/dev/unary.16M ] || python3 corpus/make_dev.py
cmd=$1; shift
case "$cmd" in
    check)  exec .venv/bin/evolver check problem ;;
    run)    exec .venv/bin/evolver run problem --runs-dir runs --no-dashboard "$@" ;;
    resume) exec .venv/bin/evolver resume "$@" --no-dashboard ;;
    *) echo "unknown command $cmd" >&2; exit 2 ;;
esac
