"""Generate a text-only, post-CAS order for the pinned MicroPython archive.

Train on four scripts in python_workloads.TRAINING. Produce input with
-DHP39_PROFILE_VROM=ON -DHP39_FAST_VM=ON -DHP39_PROFILE_VM=OFF.
PYTHONPATH=tests/arm:build/arm-sim python3 -B tools/python_order.py sys.elf sys.map out.ld
"""
import argparse
from bisect import bisect_right
from collections import Counter
from fractions import Fraction
from pathlib import Path
import re

from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_READ
from python_app import PythonKeys
from python_workloads import CASES, TRAINING


def collect(elf, linkmap):
    exp = r'^ (\.[^ ]+?)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+([^\n]+)'
    sections = sorted((int(a, 16), int(n, 16), name.strip(), owner)
                      for name, a, n, owner in re.findall(exp, linkmap.read_text(), re.M)
                      if 'libmicropython_hp39.a(' in owner and name.startswith('.text.')
                      and 0x100000 <= int(a, 16) < 0x500000 and int(n, 16))
    if not sections:
        raise ValueError('no mapped MicroPython input sections')
    starts = [q[0] for q in sections]
    hits, masks = Counter(), Counter()
    for j, case in enumerate(TRAINING):
        src, expected = CASES[case]
        w = PythonKeys(elf, {'/a.py': src.encode()})
        w.tick('DOWN F5')
        counts = Counter()

        def block(u, addr, size, data):
            counts[addr] += 1

        def read(u, kind, addr, size, value, data):
            counts[addr] += 1

        for mode, fn in ((UC_HOOK_BLOCK, block), (UC_HOOK_MEM_READ, read)):
            w.u.hook_add(mode, fn, begin=starts[0], end=starts[-1] + sections[-1][1] - 1)
        w.u.ctl_flush_tb()
        assert w.execute() == expected
        w.finish()
        for addr, count in counts.items():
            i = bisect_right(starts, addr) - 1
            if i < 0:
                continue
            q = sections[i]
            if addr < q[0] + q[1] and re.fullmatch(r'\.text\.[a-zA-Z0-9_.$]+', q[2]):
                hits[q] += count
                masks[q] |= 1 << j

    def priority(q):
        return -bin(masks[q]).count('1'), masks[q], -Fraction(hits[q], q[1]), q[0]

    # Thumb-1 nlr_push includes a short R_ARM_THM_JUMP11 to nlr_push_tail.
    # Treat this as a pair, not two independently sortable functions.
    pair = ['.text.nlr_push_tail', '.text.nlr_push']
    names = list(dict.fromkeys(s[2] for s in sorted(hits, key=priority)))
    if not set(pair).issubset(names):
        raise ValueError('unexpected NLR path: inspect short branch placement')
    return pair + [n for n in names if n not in pair]


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for arg in ('elf', 'map', 'out'):
        p.add_argument(arg, type=Path)
    args = p.parse_args()
    names = collect(args.elf, args.map)
    args.out.write_text(''.join(f'        *libmicropython_hp39.a:*({n})\n' for n in names),
                        encoding='ascii')
    print('selected', len(names), 'MicroPython text sections from', TRAINING)
