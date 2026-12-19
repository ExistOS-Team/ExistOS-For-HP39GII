#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test"; rmdir "$tmp"' EXIT
calc=System/applications/user/calc
"${CXX:-c++}" -DLCD_PIX_W=256 -std=c++17 -O2 -Wall -Wextra -Werror -fno-sanitize-recover=all \
    -fsanitize=address,undefined -include cstdlib \
    '-DvPortFree=std::free' -ISystem/graphics -ISystem/drivers -I"$calc" \
    tests/ui/natural_view.cpp "$calc/CalcNaturalView.cpp" "$calc/CalcNaturalEdit.cpp" -o "$tmp/test"
"$tmp/test"
