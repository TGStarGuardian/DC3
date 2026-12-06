#!/usr/bin/env bash
# Fetch the baseline suffix sorters at pinned commits into third_party/src/ (not committed).
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p src
fetch() {  # name url commit
    local name=$1 url=$2 commit=$3
    if [ -d "src/$name/.git" ] && [ "$(git -C "src/$name" rev-parse HEAD)" = "$commit" ]; then return; fi
    rm -rf "src/$name"
    git clone -q "$url" "src/$name"
    git -C "src/$name" -c advice.detachedHead=false checkout -q "$commit"
}
fetch libsais       https://github.com/IlyaGrebnov/libsais    9dfb327003f4fd62a649ff31e5538e7f7b734cba   # Apache-2.0
fetch libdivsufsort https://github.com/y-256/libdivsufsort    5f60d6f026c30fb4ac296f696b3c8b0eb71bd428   # MIT
echo "third_party: ok"
