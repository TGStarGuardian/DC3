#!/usr/bin/env bash
# Build the timing harness for every baseline and for a DC-v program.
#   baselines/build.sh [path/to/sa.c ...]     -> build/bench (all baselines + each given sa.c)
# Each sa.c is compiled with its symbols renamed (sa_build -> dcv_<k>_build).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
third_party/fetch.sh > /dev/null
B=build/bench.d; rm -rf "$B"; mkdir -p "$B/include"
DS=third_party/src/libdivsufsort
sed -e 's/@W64BIT@//g' -e 's/@INCFILE@/#include <inttypes.h>/' -e 's/@DIVSUFSORT_EXPORT@//' -e 's/@DIVSUFSORT_IMPORT@//' \
    -e 's/@SAUCHAR_TYPE@/uint8_t/' -e 's/@SAINT32_TYPE@/int32_t/' -e 's/@SAINDEX_TYPE@/int32_t/' \
    -e 's/@SAINT_PRId@/PRId32/' -e 's/@SAINDEX_PRId@/PRId32/' "$DS/include/divsufsort.h.cmake" > "$B/include/divsufsort.h"
cat > "$B/include/config.h" <<'H'
#define HAVE_INTTYPES_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_MEMORY_H 1
#define INLINE inline
#define PROJECT_VERSION_FULL "2.0.2-pinned"
H
OPT="-O3 -march=native -DNDEBUG"
CC="${CC:-gcc}"
for f in divsufsort sssort trsort utils; do
    $CC $OPT -DHAVE_CONFIG_H -I"$B/include" -I"$DS/include" -c "$DS/lib/$f.c" -o "$B/ds_$f.o"
done
$CC $OPT -c third_party/src/libsais/src/libsais.c -Ithird_party/src/libsais/include -o "$B/libsais.o"
$CC $OPT -std=c11 -c baselines/ks_dc3.c -o "$B/ks_dc3.o"
decls=""; table=""; k=0
for src in "$@"; do
    mkdir -p "$B/dcv$k"; cp problem/src/sa.h problem/src/opcount.h "$B/dcv$k/"
    sed "s/\bsa_build\b/dcv${k}_build/; s/\bsa_stats\b/dcv${k}_stats/g; s/\bsa_kernel_names\b/dcv${k}_kernel_names/g" "$src" > "$B/dcv$k/sa.c"
    $CC $OPT -std=c11 -I"$B/dcv$k" -Dsa_stats=dcv${k}_stats -Dsa_kernel_names=dcv${k}_kernel_names \
        -c "$B/dcv$k/sa.c" -o "$B/dcv$k.o"
    decls+="void dcv${k}_build(const uint8_t*, int32_t*, int32_t);"
    table+="{\"dcv$k\", dcv${k}_build},"
    echo "dcv$k = $src"
    k=$((k + 1))
done
printf '#include <stdint.h>\n%s\n#define DCV_TABLE %s\n' "$decls" "$table" > "$B/dcv_table.h"
$CC $OPT -std=c11 -I"$B" -I"$B/include" -Ithird_party/src/libsais/include baselines/bench.c "$B"/*.o -o build/bench
echo "built build/bench"
