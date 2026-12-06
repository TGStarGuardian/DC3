# Sourced by every stage. DC3_ROOT is the repository root (set by scripts/evolve.sh).
set -euo pipefail
ROOT="${DC3_ROOT:?DC3_ROOT must point at the repository root}"
DEV="$ROOT/corpus/data/dev"
LIBSAIS="$ROOT/third_party/src/libsais"
