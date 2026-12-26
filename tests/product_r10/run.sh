#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
out="$tmp/test"
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
# Host-only: do not instrument the firmware or change the target arithmetic.
san="-fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer"
trap 'rm -f "$out" "$tmp/FreeRTOS.h" "$tmp/task.h" "$tmp/queue.h" "$tmp/semphr.h"; rmdir "$tmp"' EXIT
printf "typedef void *SemaphoreHandle_t;\n" > "$tmp/FreeRTOS.h"
touch "$tmp/task.h" "$tmp/queue.h" "$tmp/semphr.h"
"${CXX:-c++}" -std=c++17 -O2 -ffp-contract=off $san -I"$tmp" -ISystem -ISystem/graphics -ISystem/drivers -ISystem/filesystem -ISystem/applications/user/calc -ISystem/applications/user/workbench \
 tests/product_r10/product.cpp System/applications/user/calc/CalcLabCsv.cpp System/applications/user/calc/VerifiedCsv.cpp System/applications/user/calc/CalcTraceLine.cpp -o "$out"
"$out"
# Keep ODE's compact render samples independent of its binary64 endpoint.
"${CXX:-c++}" -std=c++17 -O2 -ffp-contract=off $san -ISystem -ISystem/graphics -ISystem/drivers -ISystem/applications/user/calc -ISystem/applications/user/workbench \
 tests/study/solver_r4.cpp -o "$out"
"$out"
