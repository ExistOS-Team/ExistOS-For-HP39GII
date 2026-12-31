#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test"; rmdir "$tmp"' EXIT
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
for test in slab rref plot history stats arithmetic; do
    "${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Werror -fsanitize=address,undefined \
        -fno-sanitize-recover=all "tests/$test/$test.cpp" -o "$tmp/test"
    "$tmp/test"
    echo "$test OK"
done
mp=System/third_party/micropython
"${CC:-cc}" -std=gnu11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I"$mp" -isystem "$mp/vendor" tests/python_core/word.c -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/applications/user/workbench tests/study/study.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/applications/user/workbench tests/study/equations.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/applications/user/workbench tests/study/chance.cpp -o "$tmp/test"
"$tmp/test"
for unit in complex slots complex_import curves geometry measure controls assist transfers;do
    extra=
    if [ "$unit" = controls ]; then extra="System/graphics/DatumNavigation.cpp"; fi
    "${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Werror \
        -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
        -ISystem/applications/user/workbench -ISystem/graphics "tests/study/$unit.cpp" $extra -o "$tmp/test"
    "$tmp/test"
done
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem -ISystem/drivers -ISystem/applications/user/python tests/study/python_lens.cpp System/graphics/DatumNavigation.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/drivers -ISystem/graphics tests/study/home_deck.cpp System/graphics/DatumNavigation.cpp -o "$tmp/test"
"$tmp/test"
printf '%s\n' '#pragma once' 'inline void vPortFree(void *) {}' > "$tmp/FreeRTOS.h"
printf '%s\n' '#pragma once' '#define LCD_PIX_W 256' '#define LCD_PIX_H 127' > "$tmp/SystemUI.h"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$tmp" -ISystem/drivers -ISystem/graphics \
    tests/host/test_datum_wave2a.cpp System/graphics/DatumChrome.cpp System/graphics/DatumNavigation.cpp \
    System/graphics/DatumMenu.cpp System/graphics/DatumForm.cpp System/graphics/DatumRaster.cpp -o "$tmp/test"
"$tmp/test"
rm -f "$tmp/FreeRTOS.h" "$tmp/SystemUI.h"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem -ISystem/drivers -ISystem/graphics tests/study/file_spot.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -DEXISTOS_UI_ZH -ISystem/graphics tests/host/file_read_window.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/drivers -ISystem/applications/user/workbench tests/study/plot_region.cpp -o "$tmp/test"
"$tmp/test"
sh tests/vm/run.sh
sh tests/pretty/run.sh
sh tests/storage/run.sh
calc=System/applications/user/calc
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$calc" tests/host/test_history_card_codec.cpp "$calc/CalcHistoryCodec.cpp" -o "$tmp/test"
"$tmp/test"
echo "History card codec and exact 2D/3D routing OK"
"${CXX:-c++}" -std=c++17 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
    -DDATUM_SESSION_HOST_TEST -ISystem -ISystem/filesystem/fatfs \
    tests/host/test_datum_session.cpp "$calc/CalcSession.cpp" -o "$tmp/test"
"$tmp/test"
sh tests/ui/run.sh
sh tests/ui/run_natural_view.sh
calc=System/applications/user/calc
for unit in natural_edit equation; do
    extra=
    if [ "$unit" = natural_edit ]; then extra="$calc/CalcNaturalEdit.cpp"; fi
    "${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        "tests/host/test_calc_$unit.cpp" $extra -o "$tmp/test"
    "$tmp/test"
    echo "calc $unit OK"
done
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror -Wno-unused-function \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -I"$calc" -ISystem/drivers -ISystem tests/plot/literal_folding.cpp -o "$tmp/test"
"$tmp/test"

# Mixed chart and engineering workbench numeric regressions.
sh tests/run_workbench.sh

# R10 finite CSV, divider, tangent/normal geometry and ODE representation fences.
sh tests/product_r10/run.sh
