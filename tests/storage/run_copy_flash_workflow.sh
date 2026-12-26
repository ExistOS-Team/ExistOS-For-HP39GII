#!/bin/sh
# Run against the checked-out source, or set BASELINE_ROOT to a second tree.
# A caller-supplied build directory keeps the artifacts and measurements.
set -eu
repo=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
build=${1:?Usage: sh tests/storage/run_copy_flash_workflow.sh OUTPUT_DIR}
mkdir -p "$build"
build=$(CDPATH= cd -- "$build" && pwd)
printf 'typedef void *SemaphoreHandle_t;\n' > "$build/FreeRTOS.h"
touch "$build/task.h" "$build/queue.h" "$build/semphr.h"
for unit in ff ffunicode; do
    "${CC:-cc}" -O2 -I"$build" -I"$repo/System/filesystem/fatfs" \
        -c "$repo/System/filesystem/fatfs/$unit.c" -o "$build/$unit.o"
done
run_case() {
    version=$1
    source=$2
    "${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
        -I"$build" -I"$source/System" -I"$source/System/graphics" \
        "$repo/tests/storage/copy_flash_workflow.cpp" "$build/ff.o" "$build/ffunicode.o" \
        -o "$build/copy-$version"
    "$build/copy-$version" >"$build/copy-$version.txt"
    tail -n 1 "$build/copy-$version.txt"
}
if [ -n "${BASELINE_ROOT:-}" ]; then run_case baseline "$BASELINE_ROOT"; fi
run_case candidate "$repo"
