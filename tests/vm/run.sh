#!/bin/sh
set -eu
cd "$(dirname "$0")/../../OSLoader"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/pager"; rmdir "$tmp"' EXIT
# The pager stores physical addresses in uint32_t. Place static buffers below 4 GiB.
# Match ARM926EJ-S MiniLZO byte accesses on hosts that allow unaligned loads.
${CC:-cc} -DLZO_CFG_NO_UNALIGNED=1 -std=gnu11 -O2 -fno-pie -no-pie -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -fno-sanitize-recover=all -Wl,--gc-sections \
    -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast \
    -I.. -IConfig -IScheduler/include -IInclude -IHAL -IVmMgr -ILowLevelAPI -I. -IComponent3rd/dhara \
    ../tests/vm/pager.c VmMgr/mapList.c VmMgr/minilzo.c VmMgr/tlsf/tlsf.c -o "$tmp/pager"
ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0} "$tmp/pager"
