"""Select application functions using only opt55 training cases, never constants.

Usage: PYTHONPATH=tests/arm:build/arm-sim python3 -B tools/vrom_order.py \
    build/dot-hardened-opt55/evidence/sys-10.elf \
    build/dot-hardened-opt55/obj10/System/sys.map order-10.ld
"""
import argparse
from bisect import bisect_right
from collections import Counter
from fractions import Fraction
from pathlib import Path
import re

from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_READ
from vrom import Calc, JOBS


def collect(elf, linkmap):
    # Only explicitly named input sections from this ARM address space.
    pattern = r'^ (\.[^ ]+?)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+([^\n]+)'
    sections = sorted((int(a, 16), int(n, 16), name.strip())
                      for name, a, n, _ in re.findall(pattern, linkmap.read_text(), re.M)
                      if name.startswith(('.text', '.rodata', '.init', '.glue'))
                      and 0x100000 <= int(a, 16) < 0x500000 and int(n, 16))
    if not sections:
        raise ValueError('no mapped ARM input sections')
    starts = [s[0] for s in sections]
    hits, masks = Counter(), Counter()
    calc = Calc(elf)
    by_address = Counter()

    def observe(u, addr, size, extra):
        by_address[addr] += 1

    def observe_read(u, action, addr, size, value, extra):
        by_address[addr] += 1

    for mode, record in [(UC_HOOK_BLOCK, observe), (UC_HOOK_MEM_READ, observe_read)]:
        calc.u.hook_add(mode, record, begin=0x100000, end=0x4fffff)
    calc.u.ctl_flush_tb()
    for bit, job in enumerate(JOBS[-17:]):
        by_address.clear()
        calc.evaluate(job)
        for addr, count in by_address.items():
            i = bisect_right(starts, addr) - 1
            if i < 0:
                continue
            section = sections[i]
            start, size, name = section
            if start < 0x104000 or addr >= start + size or size > 32768:
                continue
            if re.fullmatch(r'\.text\.[a-zA-Z0-9_.$]+', name):
                hits[section] += count
                masks[section] |= 1 << bit

    def priority(section):
        # Fixed breadth, co-use, density, address; exact ratios for repeatable ties.
        return (-bin(masks[section]).count('1'), masks[section],
                -Fraction(hits[section], section[1]), section[0])

    names = list(dict.fromkeys(s[2] for s in sorted(hits, key=priority)))
    if not names or '.text.mp_div' in names:
        raise ValueError('invalid training input or pinned section order changed')
    return names


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('elf', 'map', 'out'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    order = collect(args.elf, args.map)
    args.out.write_text(''.join(f'        *({symbol})\n' for symbol in order), encoding='ascii')
    print('selected', len(order), 'text sections from 17 training cases:', args.out)
