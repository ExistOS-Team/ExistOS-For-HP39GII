"""Independent scalar oracle for the ARM926 transparent 6px text row kernel.

PYTHONPATH=build/arm-sim python3 -B tests/arm/text6.py System/sys.elf
Both the text string and the last framebuffer word end at an unmapped page.
"""
import random
import struct
import sys
from calc import Calc, FatFs, ENGINE


def verify(path):
    c = Calc(path, volume=FatFs(), ui=True)
    u, obj = c.u, ENGINE + 128
    fn = c.sym['_ZN10UI_Display9drawText6EiiihPKci']
    rng = random.Random(39256)
    buf_end, str_end = 0x4101000, 0x4201000
    for end in (buf_end, str_end):
        u.mem_map(end-4096, 4096)
    cases = 0
    for h, font in ((8, 'VGA_Ascii_5x8'), (12, 'orp_Ascii_6x12')):
        font = bytes(u.mem_read(c.sym[font], 95*h))
        for x in range(8):
            for ch in range(32, 128):
                # Include 2- and 3-letter tails, a partial last group and
                # a limit exactly at the final accessible text character.
                n = 2 + (ch % 7)
                chars = bytes([ch, 255, 65, 32, 47, 97, 34, 126][:n])
                raw = chars if (ch+x) & 1 else chars+b'\0'
                limit = n if len(raw) == n else 0x7fffffff
                s = str_end-len(raw)
                u.mem_write(s, raw)
                width = ((x + 24*((n+3)//4) + 7)//8)*8
                stride = width//2
                addr = buf_end - stride*h
                seed = rng.randbytes(stride*h + 32)
                u.mem_write(addr-32, seed)
                state = struct.pack('<I?3x12iI', addr, False, width, h, stride, 1,
                                    width, h, -1, -1, 0, 0, width-1, h-1, 0)
                u.mem_write(obj, state)
                ink = rng.randrange(256)
                expect = bytearray(seed)
                take = n - int(n % 4 == 1)
                for index, code in enumerate(chars[:take]):
                    base = ((code if code < 127 else 63) - 32)*h
                    for row in range(h):
                        for bit in range(6):
                            if font[base+row] & (128 >> bit):
                                col = x + index*6 + bit
                                pos = 32 + row*stride + col//2
                                shift = 4 if not col & 1 else 0
                                expect[pos] = (expect[pos] & ~(15 << shift)) | ((ink >> 4) << shift)
                got = c.call(fn, obj, x, 0, h, stack=struct.pack('<III', ink, s, limit))
                assert got == take and u.mem_read(addr-32, len(seed)) == expect, (x, ch, h, n)
                assert u.mem_read(obj, len(state)) == state and u.mem_read(s, len(raw)) == raw
                cases += 1
    print('PASS', cases, 'packed 4bpp runs: shifts 0..7, 8/12px, clipped tails, guards and exact bounds')


if __name__ == '__main__':
    for elf in sys.argv[1:]:
        verify(elf)
