"""Check ARM soft-float clipping work and the actual 4bpp output.

Usage: python3 -B tests/arm/segments.py baseline.elf candidate.elf [more.elf ...]
Same dependencies as calc.py. Calls the linked segment renderer directly;
this is not whole-frame, hardware or elapsed-time profiling.
"""
import hashlib
import math
import random
import struct
import sys

from unicorn import UC_HOOK_BLOCK
from calc import Calc, TEXT, ENGINE


def segments():
    # Four full-width curves, followed by clipping, corner and tie cases.
    for c in range(4):
        for i in range(255):
            yield (i / 255 * 13 - 6.5, math.sin(i * 0.04 + c) * 2,
                   (i + 1) / 255 * 13 - 6.5, math.sin((i + 1) * 0.04 + c) * 2,
                   (0, 68, 119, 153)[c])
    rng = random.Random(39)
    for k in range(1024):
        x0, x1 = rng.uniform(-10, 10), rng.uniform(-10, 10)
        y0, y1 = rng.uniform(-4, 4), rng.uniform(-4, 4)
        if k % 7 == 0:
            x0 = x1
        if k % 9 == 0:
            y1 = y0
        if k % 11 == 0:
            x0, y0 = -6.5, 2.5
        if k % 13 == 0:
            x1, y1 = 6.5, -2.5
        yield x0, y0, x1, y1, k % 255


def run(path):
    calc = Calc(path)
    u = calc.u
    addresses = [v for k, v in calc.sym.items()
                 if k.startswith('_ZN12_GLOBAL__N_1L22drawClippedMathSegmentE')]
    assert len(addresses) == 1, addresses
    div = calc.sym['__aeabi_ddiv'] & ~1
    blocks = divs = 0

    def block(uc, address, size, data):
        nonlocal blocks, divs
        blocks += 1
        divs += address == div

    u.hook_add(UC_HOOK_BLOCK, block)
    u.ctl_flush_tb()  # include soft-float blocks previously translated during CAS init
    # 32-bit UI_Display field layout, in a batch, viewport clipped to the plot.
    fb = ENGINE + 0x8000
    u.mem_write(TEXT, struct.pack('<I?3x12iI', fb, False, 256, 127, 128, 1, 256,
                                  127, -1, -1, 0, 14, 255, 111, 0))
    blank = b'\xff' * (256 * 127 // 2)
    digest = hashlib.sha256()
    covered = 0
    for i, (x0, y0, x1, y1, color) in enumerate(segments(), 1):
        u.mem_write(fb, blank)
        lo, hi = struct.unpack('<II', struct.pack('<d', x0))
        stack = struct.pack('<9dII', y0, x1, y1, -6.5, 6.5, -2.5, 2.5,
                            255 / 13.0, 97 / 5.0, color, 1)
        calc.call(addresses[0], TEXT, 0, lo, hi, stack=stack)
        pixels = u.mem_read(fb, len(blank))
        covered += pixels != blank
        digest.update(pixels)
        if i in (1020, 2044):
            print(path, i, 'segments:', blocks, 'translated blocks,', divs,
                  'software divisions,', covered, 'nonempty')
            if i == 1020:
                assert covered == i
    return digest.hexdigest()


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    outputs = [run(path) for path in sys.argv[1:]]
    assert len(set(outputs)) == 1, outputs
    print('PASS per-segment 4bpp output SHA-256', outputs[0])
