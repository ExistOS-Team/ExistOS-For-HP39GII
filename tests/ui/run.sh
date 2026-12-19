#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test" "$tmp"/*.h; rmdir "$tmp"' EXIT
printf '%s\n' '#pragma once' 'typedef void *SemaphoreHandle_t; inline void vPortFree(void *) {}' > "$tmp/FreeRTOS.h"
touch "$tmp"/task.h "$tmp"/queue.h "$tmp"/semphr.h "$tmp"/SystemUI.h "$tmp"/SystemFs.h "$tmp"/sys_llapi.h
calc=System/applications/user/calc
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
"${CXX:-c++}" -DLCD_PIX_W=256 -std=c++20 -O2 -Wall -Wextra -ffp-contract=off -ffunction-sections -fdata-sections \
  -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -Wl,--gc-sections \
  -I"$tmp" -ISystem -ISystem/core -ISystem/graphics -ISystem/drivers -I"$calc" \
  tests/ui/ui.cpp "$calc/CalcCatalog.cpp" "$calc/CalcPretty.cpp" "$calc/CalcNaturalEdit.cpp" "$calc/CalcNaturalView.cpp" -o "$tmp/test"
"$tmp/test"
# Packed spans: the transfer must see the completed draw, including odd nibbles.
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -fno-sanitize-recover=all \
  -fsanitize=address,undefined -ISystem/graphics -ISystem/drivers \
  tests/ui/bands.cpp -o "$tmp/test"
"$tmp/test"
