#!/usr/bin/env bash
# Stage `opcount`: operations per character (the Fitness), claimed bounds, peak memory.
source "$(dirname "$0")/common.sh"
python3 stages/opcount.py ./sa_ops "$DEV" "$EVOLVER_RESULT"
