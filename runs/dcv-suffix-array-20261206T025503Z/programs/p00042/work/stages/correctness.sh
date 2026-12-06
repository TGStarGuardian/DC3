#!/usr/bin/env bash
# Stage `correctness`: compare with libsais on random texts (ASan/UBSan build) and the whole dev corpus.
source "$(dirname "$0")/common.sh"
fail() { python3 -c 'import json,sys; json.dump({"passed": False, "feedback": sys.argv[1][-1900:]}, open(sys.argv[2], "w"))' "$1" "$EVOLVER_RESULT"; exit 0; }
out=$(ASAN_OPTIONS=detect_leaks=1 ./sa_asan rand "1${EVOLVER_ATTEMPT}" 1500 3000 2>&1) || fail "random texts (sanitized build): $out"
out=$(ASAN_OPTIONS=detect_leaks=1 ./sa_asan rand "2${EVOLVER_ATTEMPT}" 40 100000 2>&1) || fail "random texts (sanitized build): $out"
for f in "$DEV"/*.1M; do
    out=$(./sa_asan check "$f" 2>&1) || fail "$(basename "$f") (sanitized build): $out"
done
for f in "$DEV"/*.16M; do
    out=$(./sa_rel check "$f" 2>&1) || fail "$(basename "$f"): $out"
done
echo '{"passed": true, "feedback": "matches libsais on random texts and the dev corpus"}' > "$EVOLVER_RESULT"
