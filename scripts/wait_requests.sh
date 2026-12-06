#!/usr/bin/env bash
# Block (up to ~9 min) until a Run has an unclaimed request or its evolver process exits.
# Prints the pending spawn prompts (JSON lines), or EXITED.
R=$1
for i in $(seq 1 54); do
    out=$(python3 "$(dirname "$0")/agent_requests.py" "$R")
    [ -n "$out" ] && { echo "$out"; exit 0; }
    pgrep -f "evolver (run|resume)" > /dev/null || { echo EXITED; exit 0; }
    sleep 10
done
echo WAITING
