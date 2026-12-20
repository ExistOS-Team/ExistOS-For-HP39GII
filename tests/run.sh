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
for unit in complex slots worksheet curves geometry session measure controls assist transfers;do
    "${CXX:-c++}" -std=c++11 -O2 -ffp-contract=off -Wall -Wextra -Werror \
        -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
        -ISystem/applications/user/workbench -ISystem/graphics "tests/study/$unit.cpp" -o "$tmp/test"
    "$tmp/test"
done
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/drivers -ISystem/applications/user/python tests/study/python_lens.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/drivers -ISystem/graphics tests/study/home_deck.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem -ISystem/drivers -ISystem/graphics tests/study/file_spot.cpp -o "$tmp/test"
"$tmp/test"
"${CXX:-c++}" -std=c++11 -O2 -Wall -Wextra -Werror \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -ISystem/drivers -ISystem/applications/user/workbench tests/study/plot_region.cpp -o "$tmp/test"
"$tmp/test"
sh tests/vm/run.sh
sh tests/pretty/run.sh
sh tests/storage/run.sh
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
