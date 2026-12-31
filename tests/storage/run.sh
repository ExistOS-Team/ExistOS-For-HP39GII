#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test" "$tmp/FreeRTOS.h" "$tmp/task.h" "$tmp/queue.h" "$tmp/semphr.h"; rmdir "$tmp"' EXIT
# Use the firmware's FatFs declarations and configuration without a scheduler.
echo 'typedef void *SemaphoreHandle_t;' > "$tmp/FreeRTOS.h"
touch "$tmp/task.h" "$tmp/queue.h" "$tmp/semphr.h"
calc=System/applications/user/calc
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -ISystem -I"$calc" tests/storage/storage.cpp "$calc/CalcStorage.cpp" -o "$tmp/test"
"$tmp/test"

"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -ISystem -ISystem/graphics tests/storage/file_ops.cpp -o "$tmp/test"
"$tmp/test"
echo 'PASS FileOps names, copies, collisions, move, short writes, close and cleanup'

"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -ISystem -ISystem/graphics tests/storage/file_places.cpp -o "$tmp/test"
"$tmp/test"

"${CXX:-c++}" -std=c++20 -O2 -Wall -Wno-misleading-indentation \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -ISystem -ISystem/filesystem -I"$calc" tests/storage/fit_selection.cpp "$calc/CalcStorage.cpp" -o "$tmp/test"
"$tmp/test"
