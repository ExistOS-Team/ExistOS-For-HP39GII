#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test"; rmdir "$tmp"' EXIT
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
for test in slab rref plot history stats; do
    "${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined \
        -fno-sanitize-recover=all "tests/$test/$test.cpp" -o "$tmp/test"
    "$tmp/test"
    echo "$test OK"
done
tests/vm/run.sh
tests/pretty/run.sh
tests/storage/run.sh
tests/ui/run.sh
