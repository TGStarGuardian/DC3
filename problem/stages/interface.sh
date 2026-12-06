#!/usr/bin/env bash
# Stage `interface`: Evolve blocks follow background/RULES.md.
source "$(dirname "$0")/common.sh"
python3 stages/interface.py "$EVOLVER_PROGRAM" "$EVOLVER_RESULT"
