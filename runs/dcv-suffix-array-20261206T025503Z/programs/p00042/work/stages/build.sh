#!/usr/bin/env bash
# Stage `build`: three binaries. Compiler messages become Feedback.
source "$(dirname "$0")/common.sh"
CFLAGS="-std=c11 -pedantic-errors -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Werror=implicit-function-declaration
        -Werror=incompatible-pointer-types -Werror=int-conversion -Werror=return-type -I$LIBSAIS/include"
OBJ="$ROOT/build/libsais.o"
gcc $CFLAGS -O2 -o sa_rel  src/sa.c harness/sa_tool.c "$OBJ"
gcc $CFLAGS -O2 -DCOUNT_OPS -o sa_ops src/sa.c src/cachesim.c harness/sa_tool.c "$OBJ"
gcc $CFLAGS -O1 -g -DCOUNT_OPS -fsanitize=address,undefined -fno-sanitize-recover=all \
    -o sa_asan src/sa.c src/cachesim.c harness/sa_tool.c "$OBJ"
echo '{"passed": true}' > "$EVOLVER_RESULT"
