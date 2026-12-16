"""Test linked ARM System memcpy & memmove across all alignments, overlaps and ABI.

Checks exact copied bytes, untouched sentinels, returned pointer, and zero-length
no-dereference behavior on the linked System ELF.
"""
import argparse
from calc import Calc, ENGINE
from unicorn import UC_HOOK_CODE

BASE = ENGINE + 0xA000
PAD = 8192
SRC_OFF = 256
DST_OFF = 4352
PATTERN = bytes((k * 41 + 23) & 255 for k in range(PAD))


def check_memcpy(c, soff, doff, size):
    u = c.u
    u.mem_write(BASE, PATTERN)
    src = BASE + soff
    dst = BASE + doff
    assert c.call(c.sym['memcpy'], dst, src, size) == dst
    expected = PATTERN[:doff] + PATTERN[soff:soff + size] + PATTERN[doff + size:]
    actual = bytes(u.mem_read(BASE, PAD))
    assert actual == expected, ('memcpy', soff, doff, size)


def check_memmove(c, soff, doff, size):
    u = c.u
    u.mem_write(BASE, PATTERN)
    src = BASE + soff
    dst = BASE + doff
    assert c.call(c.sym['memmove'], dst, src, size) == dst
    expected = PATTERN[:doff] + PATTERN[soff:soff + size] + PATTERN[doff + size:]
    actual = bytes(u.mem_read(BASE, PAD))
    assert actual == expected, ('memmove', soff, doff, size)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('elf')
    args = p.parse_args()
    c = Calc(args.elf)
    cases = 0

    # Exhaustive alignment matrix (0..3) x (0..3) across small & medium sizes
    for sa in range(4):
        for da in range(4):
            for n in list(range(0, 66)) + [95, 96, 97, 127, 128, 129, 255, 1023, 1024, 1025, 2049, 3071]:
                check_memcpy(c, SRC_OFF + sa, DST_OFF + da, n)
                cases += 1

    # Overlapping memmove: forward (dst < src), backward (dst > src), identical (dst == src)
    for sa in range(4):
        for delta in (-64, -17, -4, -3, -1, 0, 1, 2, 3, 4, 7, 15, 16, 17, 31, 32, 63):
            for n in (0, 1, 2, 3, 4, 7, 8, 15, 16, 17, 31, 32, 33, 64, 127, 257, 1025):
                soff = 1024 + sa
                doff = soff + delta
                check_memmove(c, soff, doff, n)
                cases += 1

    # Zero-length must never dereference unmapped pointers
    for fn in ('memcpy', 'memmove'):
        for ptr in (0, 0x123, 0xffffff00):
            assert c.call(c.sym[fn], ptr, 0xdeadbeef, 0) == ptr
            cases += 1

    # Measure dynamic instruction count for 1 KiB aligned & unaligned copy
    count = 0
    def step(*unused):
        nonlocal count
        count += 1
    c.u.hook_add(UC_HOOK_CODE, step)
    c.u.ctl_flush_tb()
    costs = {}
    for sa, da in ((0, 0), (1, 1), (0, 1), (3, 2)):
        count = 0
        check_memcpy(c, SRC_OFF + sa, DST_OFF + da, 1024)
        costs[(sa, da)] = count

    print('PASS memcpy/memmove', cases, 'cases; 1KiB insns:', costs)


if __name__ == '__main__':
    main()
