#!/usr/bin/env bash
# Stage `cachegrind`: executed instructions per character inside sa_build (every instruction,
# not only loads and stores), on the 1M dev files.
source "$(dirname "$0")/common.sh"
python3 stages/cachegrind.py ./sa_rel "$DEV" "$EVOLVER_RESULT"
