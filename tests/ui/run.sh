#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'python3 -c "import shutil,sys;shutil.rmtree(sys.argv[1])" "$tmp"' EXIT
printf '%s\n' '#pragma once' 'typedef void *SemaphoreHandle_t; inline void vPortFree(void *) {}' > "$tmp/FreeRTOS.h"
touch "$tmp"/task.h "$tmp"/queue.h "$tmp"/semphr.h "$tmp"/SystemUI.h "$tmp"/SystemFs.h "$tmp"/sys_llapi.h
calc=System/applications/user/calc
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
"${CXX:-c++}" -DLCD_PIX_W=256 -DLCD_PIX_H=127 -DHP39_WORKBENCH_SPLIT=1 -DDATUM_SESSION_HOST_TEST=1 -std=c++20 -O2 -Wall -Wextra -ffp-contract=off -ffunction-sections -fdata-sections \
  -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -Wl,--gc-sections \
  -I"$tmp" -ISystem -ISystem/core -ISystem/graphics -ISystem/drivers -I"$calc" \
  tests/ui/ui.cpp System/graphics/DatumChrome.cpp System/graphics/DatumNavigation.cpp System/graphics/DatumMenu.cpp System/graphics/DatumForm.cpp System/graphics/DatumRaster.cpp System/graphics/DatumPackedInk.cpp "$calc/CalcSession.cpp" "$calc/CalcTraceLine.cpp" "$calc/../workbench/WorkbenchRef.cpp" "$calc/../workbench/WorkbenchSolver.cpp" "$calc/../workbench/WorkbenchEvaluate.cpp" "$calc/../workbench/WorkbenchProbSys.cpp" "$calc/GraphForm.cpp" "$calc/CalcCatalog.cpp" "$calc/CalcHistoryCodec.cpp" "$calc/CalcResponseBridge.cpp" "$calc/CalcPlotPaper.cpp" "$calc/CalcGraphMenu.cpp" "$calc/CalcPretty.cpp" "$calc/CalcNaturalEdit.cpp" "$calc/CalcNaturalView.cpp" -o "$tmp/test"
/usr/bin/python3 -B tests/ui/host_cases.py "$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -ISystem/applications/user -ISystem/drivers tests/ui/key_legends.cpp -o "$tmp/key-legends"
"$tmp/key-legends"
# Packed spans: the transfer must see the completed draw, including odd nibbles.
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -fno-sanitize-recover=all \
  -fsanitize=address,undefined -ISystem/graphics -ISystem/drivers \
  tests/ui/bands.cpp -o "$tmp/test"
"$tmp/test"
# Target ABI and replaced system routes require the external offline ARM QA
# package and Unicorn simulator; opt in explicitly via HP39_RUN_ARM_CONTRACTS=1.
if [ -z "${HP39_UI_CASE:-}" ]; then
    if [ "${HP39_RUN_ARM_CONTRACTS:-0}" = "1" ]; then
        /usr/bin/python3 -Bu tests/ui/arm_contract.py "${HP39_UI_EVIDENCE:-$tmp/linked-arm}"
    else
        echo "SKIP arm_contract.py (offline ARM QA package not enabled; set HP39_RUN_ARM_CONTRACTS=1 HP39_TEST_PACKAGE=...)"
    fi
fi
