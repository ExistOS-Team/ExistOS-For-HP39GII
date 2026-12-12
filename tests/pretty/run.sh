#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test" "$tmp/FreeRTOS.h" "$tmp/SystemUI.h" "$tmp/UICore.h"; rmdir "$tmp"' EXIT
# The host test provides a recording display in place of the RTOS UI.
touch "$tmp/FreeRTOS.h" "$tmp/SystemUI.h" "$tmp/UICore.h"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -no-pie -I"$tmp" \
    -fsanitize=address,undefined -fno-sanitize-recover=all tests/pretty/pretty.cpp -o "$tmp/test"
ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0} "$tmp/test"
echo "pretty OK"
