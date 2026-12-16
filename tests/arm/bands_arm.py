"""Differential ARM 4bpp probe, with a retained original empty-clip witness."""
import argparse
import random
import struct

from calc import Calc, ENGINE, FatFs

RECT = '_ZN10UI_Display15draw_round_rectEiiiiss'
BOX = '_ZN10UI_Display8draw_boxEmmmmss'
LINE = '_ZN10UI_Display10draw_hlineEiiih'


def verify(elf, previous):
    c = Calc(elf, volume=FatFs(), ui=True)
    rng = random.Random(0x77D3)
    # Non-owning display in an outer beginFrame. Verify raw bytes including
    # row padding, both nibble orders and both guards, plus pre-flush bounds.
    obj = ENGINE + 128
    start = ENGINE + 512
    data = struct.Struct('<I?3x12iI')
    assert data.size == 60

    def check(i, name, width, height, x, y, w, h, border, fill, clip, offset=0):
        stride = (width + 1) // 2
        old_bounds = width, height, -1, -1
        blank = 24 + offset
        ref = bytearray([0x55 if i < 0 else rng.randrange(256)]) * (stride * height + 56)
        if i >= 0:
            for _ in range(12):
                ref[blank + rng.randrange(stride * height)] = rng.randrange(256)
        seed = data.pack(start + blank, False, width, height, stride, 1,
                         *old_bounds, *clip, 0)
        c.u.mem_write(obj, seed)
        c.u.mem_write(start, bytes(ref))
        rx, by = x + w - 1, y + h - 1
        if name == RECT:
            args = x, y, w, h, border, fill
        elif name == BOX:
            args = ((x, y, rx, by) if i % 2 else (rx, by, x, y)) + (border, fill)
        else:
            assert name == LINE and h == 1 and fill >= 0
            args = ((x, rx) if i % 2 else (rx, x)) + (y, fill)
        c.call(c.sym[name], obj, *(a & 0xffffffff for a in args[:3]),
               stack=struct.pack('<' + 'i' * len(args[3:]), *args[3:]))
        left, top = max(x, clip[0]), max(y, clip[1])
        right, bottom = min(rx, clip[2]), min(by, clip[3])
        bounds = old_bounds
        if left <= right and top <= bottom and w > 0 and h > 0:
            bounds = left, top, right, bottom
            corners = name == RECT and w >= 3 and h >= 3
            for row in range(top, bottom + 1):
                edge_y = row in (y, by)
                for col in range(left, right + 1):
                    edge_x = col in (x, rx)
                    if corners and edge_x and edge_y:
                        continue
                    color = border if border != -1 and (edge_x or edge_y) else fill
                    if color == -1:
                        continue
                    j = blank + stride * row + col // 2
                    ref[j] = ((ref[j] & 240) | (color >> 4) if col & 1
                              else (ref[j] & 15) | (color & 240))
        if i < 0:
            j = blank + 4 * stride + 2
            if previous:
                ref[j] = 0x5f
            print('Empty clip transfer suppressed, byte %02x' % c.u.mem_read(start + j, 1)[0])
        actual = c.u.mem_read(start, len(ref))
        expect = seed[:24] + struct.pack('<4i', *bounds) + seed[40:]
        assert c.u.mem_read(obj, data.size) == expect, (i, name, args, clip, bounds)
        assert actual == ref, (i, name, args, clip,
                               next(k for k, vals in enumerate(zip(actual, ref)) if vals[0] != vals[1]))

    check(-1, LINE, 256, 127, 0, 4, 252, 1, -1, 255, (5, 0, 4, 126))
    if previous:
        return
    for i in range(2048):
        width = (256, 251, 248, 256)[i % 4]
        height = 127
        name = (RECT, BOX, LINE)[i % 3]
        x, y = rng.randrange(-20, width + 8), rng.randrange(-10, height + 5)
        w, h = rng.randrange(1, width + 20), rng.randrange(1, height + 20)
        l, t = rng.randrange(25), rng.randrange(16)
        r, b = width - 1 - rng.randrange(22), height - 1 - rng.randrange(17)
        if i % 5 == 0:
            l, t, r, b = 0, 0, width - 1, height - 1
        if i % 7 == 0:
            r = l - 1
        if i % 11 == 0:
            b = t - 1
        if i % 13 == 0:
            x = y = 0
            w, h = width, height
        if i % 17 == 0:
            w = (1, 2, 3)[(i // 17) % 3]
        if name == RECT:
            if i % 19 == 0:
                x = y = 1
                w = h = 2147483647
            if i % 23 == 0:
                x = y = -2147483648
                w = h = 2147483647
            if i % 29 == 0:
                w = i % 5 - 2
        border = rng.randrange(256) if i % 5 else -1
        fill = rng.randrange(256) if i % 6 else -1
        if name == LINE:
            h, border, fill = 1, -1, rng.randrange(256)
        check(i, name, width, height, x, y, w, h, border, fill,
              (l, t, r, b), (i // 4) % 4)
    print('PASS: 2048 clipped ARM shapes and original empty-clip witness')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--previous', action='store_true')
    ns = p.parse_args()
    verify(ns.elf, ns.previous)
