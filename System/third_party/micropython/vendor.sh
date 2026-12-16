#!/bin/sh
# Usage: ./vendor.sh /path/to/v1.28.0.tar.gz [destination]
# Official archive: https://codeload.github.com/micropython/micropython/tar.gz/refs/tags/v1.28.0
set -eu
cd "$(dirname "$0")"
archive=$(realpath "${1:?path to upstream v1.28.0 archive required}")
dest=$(realpath -m "${2:-vendor}")
printf '%s  %s\n' 1e77eb4450ce06098e6c8dba2dce1b2a4d885c24b74a2ba950dde3a1394d4ff6 "$archive" | sha256sum -c
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT HUP INT TERM
tar -xf "$archive" -C "$stage"
root="$stage/micropython-1.28.0"
patch -d "$root" -p1 < hp39-guards.patch
patch -d "$root" -p1 < hp39-parser.patch
patch -d "$root" --fuzz=0 -p1 < hp39-first.patch
mkdir "$root/hp39_embed"
cp mpconfigport.h "$root/hp39_embed"
cat > "$root/hp39_embed/Makefile" <<'MAKE'
MICROPYTHON_TOP = ..
include ../ports/embed/embed.mk
MAKE
LC_ALL=C SOURCE_DATE_EPOCH=1775433600 make -C "$root/hp39_embed" -j1
mkdir -p "$dest"
cp -R "$root/hp39_embed/micropython_embed/." "$dest/"
cp "$root/LICENSE" "$dest/LICENSE"
# modbuiltins.c includes the control-code header even for a port-provided
# mp_hal_readline. No upstream console/editor implementation is linked.
mkdir -p "$dest/shared/readline"
cp "$root/shared/readline/readline.h" "$dest/shared/readline/readline.h"
# Only the HAL header/config are used. The replacement HP39 port does not
# use upstream's stdio HAL or embed API with its unbounded abort handler.
rm -f "$dest/port/embed_util.c" "$dest/port/mphalport.c" "$dest/port/micropython_embed.h"
