#!/usr/bin/env python3
"""Compare two linked ARM centered/clipped label paths with an exact pixel gate."""
import hashlib
import struct
import sys
from calc import Calc, FatFs, ENGINE
from unicorn import UC_HOOK_CODE

BASE, FB, STRING = ENGINE + 128, 0x4100000, 0x4200000
CENTER = '_ZN10UI_Display18draw_text_centeredEiiihhsPKc'
CLIPPED = '_ZN10UI_Display17draw_text_clippedEiiihhsPKc'
CASES = [
    ('ascii-full', 200, 'Find roots'),
    ('ascii-clipped', 60, 'First page of the text preview'),
    ('cjk-short', 200, '\x1f输入方式'),
    ('cjk-clipped', 80, '\x1f使用左右键切换，按 F5 打开'),
    ('long-mixed', 48, '\x1fSHIFT+F4 展开' * 48),
]

def run(path):
    c = Calc(path, volume=FatFs(), ui=True)
    u = c.u
    u.mem_map(FB, 0x4000)
    u.mem_map(STRING, 4096)
    counts = []
    for mode in (CENTER, CLIPPED):
        if mode not in c.sym:
            continue
        for name, w, text in CASES:
            u.mem_write(STRING, text.encode() + b'\0')
            u.mem_write(FB, b'\xff' * 16128)
            u.mem_write(BASE, struct.pack('<I?3x12iI', FB, False, 256, 126, 128,
                          1, 256, 126, -1, -1, 0, 0, 255, 125, 0))
            insns = 0
            def tick(*_):
                nonlocal insns
                insns += 1
            hook = u.hook_add(UC_HOOK_CODE, tick)
            u.ctl_flush_tb()
            c.call(c.sym[mode], BASE, 5, 37, w, stack=struct.pack('<IIII',12,0,0xffffffff,STRING))
            u.hook_del(hook)
            counts.append((mode, name, insns, hashlib.sha256(u.mem_read(FB,16128)).hexdigest()))
    return counts

if __name__ == '__main__':
    old,new=map(run,sys.argv[1:3])
    for a,b in zip(old,new,strict=True):
        assert a[:2]==b[:2] and a[3]==b[3], (a,b)
        print(a[0][15:35], a[1], a[2], '->', b[2], f'{100*(b[2]/a[2]-1):+.2f}%')
