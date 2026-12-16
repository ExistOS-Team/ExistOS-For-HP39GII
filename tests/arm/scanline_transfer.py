#!/usr/bin/env python3
"""Exercise linked framebuffer transfers, slender fills, clipping and dirty bounds.

An independent byte model checks each successful operation as well as declines
and no-ops. The display is borrowed inside a nested frame, including guards.
"""
import argparse
import random
import struct
from calc import Calc, FatFs, ENGINE

MOVE = '_ZN10UI_Display13moveScanlinesEiii'
BOX = '_ZN10UI_Display8draw_boxEmmmmss'


def verify(path):
    rng = random.Random(92639)
    c = Calc(path, volume=FatFs(), ui=True)
    obj, arena = ENGINE + 128, ENGINE + 512
    data = struct.Struct('<I?3x12iI')
    assert data.size == 60
    slab = bytes(rng.randrange(256) for _ in range(128 * 127 + 96))
    transfers = refused = bands = 0

    def check(width, height, off, clip, op, args):
        nonlocal transfers, refused, bands
        stride = (width + 1)//2
        pre = 32 + off
        ref = bytearray(slab[:pre + stride*height + 32])
        bounds = width, height, -1, -1
        seed = data.pack(arena + pre, False, width, height, stride, 1,
                         *bounds, *clip, 0)
        c.u.mem_write(obj, seed)
        c.u.mem_write(arena, bytes(ref))
        if op == MOVE:
            src, dst, n = args
            accept = (clip[0] == 0 and clip[2] == width - 1 and n > 0
                      and min(src, dst) >= clip[1] and max(src, dst) + n <= clip[3] + 1)
            returned = c.call(c.sym[MOVE], obj, *(a & 0xffffffff for a in args))
            assert returned == accept, (width, height, off, clip, args, returned)
            if accept and src != dst:
                a, b = pre + src * stride, pre + dst * stride
                ref[b:b+n*stride] = ref[a:a+n*stride]
                bounds = 0, dst, width-1, dst+n-1
            transfers += 1
            refused += not accept
        else:
            x, y, w, h, color = args
            c.call(c.sym[BOX], obj, x & 0xffffffff, y & 0xffffffff,
                   (x+w-1) & 0xffffffff, stack=struct.pack('<iii', y+h-1, -1, color))
            left, top = max(x, clip[0]), max(y, clip[1])
            right, bottom = min(x+w-1, clip[2]), min(y+h-1, clip[3])
            if left <= right and top <= bottom:
                bounds = left, top, right, bottom
                for row in range(top, bottom+1):
                    for col in range(left, right+1):
                        i = pre + row*stride + col//2
                        if col & 1:
                            ref[i] = (ref[i] & 240) | (color >> 4)
                        else:
                            ref[i] = (ref[i] & 15) | (color & 240)
            bands += 1
        expect = seed[:24] + struct.pack('<4i', *bounds) + seed[40:]
        assert c.u.mem_read(obj, data.size) == expect, (op, args, clip, bounds)
        assert c.u.mem_read(arena, len(ref)) == ref, (op, args, clip, off, width)

    full = (0, 0, 255, 126)
    for src, dst in [(0, 1), (1, 0), (0, 8), (8, 0), (17, 25), (25, 17),
                     (40, 40), (0, 126), (126, 0)]:
        for n in (0, -1, 1, 7, 8, 16, 64, 88, 127 - max(src, dst), 128):
            check(256, 127, 0, full, MOVE, (src, dst, n))
    for i in range(1800):
        width = (256, 248, 255, 251, 37, 5, 2, 1, 16)[i % 9]
        h = rng.randrange(24, 128)
        a, b = rng.randrange(4), h-1-rng.randrange(4)
        n = rng.randrange(1, b - a + 2)
        x, y = rng.randrange(a, b - n + 2), rng.randrange(a, b - n + 2)
        clip = 0, a, width-1, b
        if i % 7 == 0:
            clip = 1, a, width-1, b
        if i % 11 == 0:
            clip = 0, a, width-2, b
        if i % 13 == 0:
            x = a - 1
        if i % 17 == 0:
            y = b - n + 2
        check(width, h, i & 3, clip, MOVE, (x, y, n))

    # At least one tall rectangle for every pair of end nibbles, including
    # both masks in *one* word and opposing masks on adjacent words.
    for x in range(8):
        for w in range(1, 19):
            for h in (1, 3, 4, 6, 90):
                for x0 in (x, 224 + x):
                    check(256, 127, 0, full, BOX, (x0, 13, w, h, rng.randrange(256)))
    for i in range(1024):
        width = (256, 255, 248, 64)[i % 4]
        x, y = rng.randrange(-4, width + 1), rng.randrange(-3, 128)
        clip = rng.randrange(7), rng.randrange(10), width-1-rng.randrange(9), 126-rng.randrange(10)
        check(width, 127, (i // 4) % 4, clip, BOX,
              (x, y, rng.randrange(1, 22), rng.randrange(1, 100), rng.randrange(256)))
    print('PASS %d row moves (%d declines) and %d slim bands; bytes, guards and dirty bounds'
          % (transfers, refused, bands))


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('elf')
    verify(ap.parse_args().elf)
