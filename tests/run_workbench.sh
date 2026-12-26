#!/bin/sh
# Two host-only normal-use numeric gates. Not a real device benchmark.
set -eu
cd "$(dirname "$0")/.."
d=$(mktemp -d); trap 'rm -f "$d/test"; rmdir "$d"' EXIT
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
wb=System/applications/user/workbench
cxx=${CXX:-c++}
"$cxx" -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -Werror \
  -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
  -I"$wb" tests/host/test_study_engineering.cpp System/graphics/DatumNavigation.cpp -o "$d/test"
"$d/test"
"$cxx" -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -Werror -Wno-unused-function \
  -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
  -ISystem/applications/user/calc -ISystem/drivers -ISystem tests/plot/mixed_layers.cpp System/applications/user/calc/GraphForm.cpp -o "$d/test"
"$d/test"

# Atlas: finite repeat measurements, independent scatter coordinate oracle,
# and repeated layer types/capacity. No CAS persistence or device access.
for unit in tests/host/test_data_measurement.cpp tests/plot/data_overlay_independent.cpp tests/plot/atlas_mixed_capacity.cpp; do
  extra=
  if [ "$unit" = tests/plot/atlas_mixed_capacity.cpp ]; then extra="System/applications/user/calc/GraphForm.cpp"; fi
  "$cxx" -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -Werror -Wno-unused-function \
    -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all \
    -I"$wb" -ISystem/applications/user/calc -ISystem/drivers -ISystem "$unit" $extra -o "$d/test"
  "$d/test"
done
