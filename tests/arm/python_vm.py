"""Checked QSTR hints and VM dispatch on the linked ARM image.

Direct ABI checks compare slots and bytes to the retained upstream
implementation. Script checks use the real desktop, F5, output and restart;
only time/keys, storage, LCD and task scheduling are substituted.
"""
import argparse
from hashlib import sha256
from pathlib import Path
import struct

from unicorn import UC_HOOK_CODE
from calc import Calc, word
from python_app import PythonKeys


def abi(path):
    c = Calc(path)
    u, sym = c.u, c.sym
    if 'hp39_map_uncached' not in sym:
        print('SKIP slot ABI: plain VM')
        return
    # Internal QSTR IDs 1..180 are from the pinned static pool. No fake
    # pointers, GC, or rehash here; the script suite covers real allocations.
    c.call(sym['qstr_init'])
    fast, plain = sym['mp_map_lookup'], sym['hp39_map_uncached']
    counts = dict(operations=0, hits=0, high=0, deletions=0, mixed=0)
    calls = 0

    def fallback(uc, pc, size, data):
        nonlocal calls
        calls += 1

    u.hook_add(UC_HOOK_CODE, fallback, begin=plain & ~1, end=plain & ~1)
    base = 0x4000000
    u.mem_map(base, 0x4000)
    table = base + 0x100
    u.ctl_flush_tb()

    def compare(index, kind, expected=None):
        nonlocal calls
        alloc = c.read32(base + 4)
        length = table - base + 8 * alloc + 16
        before = bytes(u.mem_read(base, length))
        calls = 0
        a = c.call(fast, base, index, kind)
        hit = calls == 0
        after = bytes(u.mem_read(base, length))
        u.mem_write(base, before)
        b = c.call(plain, base, index, kind)
        assert a == b and after == bytes(u.mem_read(base, length)), (alloc, index, kind)
        if expected is not None:
            assert a == expected, (alloc, index, kind, a, expected)
        if a:
            assert table <= a < table + 8 * alloc and (a - table) % 8 == 0
            if a >= table + 8 * 256:
                counts['high'] += 1
                assert not hit
        if kind == 2 or before[0] & 7 != 1 or index & 7 != 2:
            assert not hit
        counts['operations'] += 1
        counts['hits'] += int(hit)
        counts['mixed'] += int(before[0] & 1 == 0)
        counts['deletions'] += int(kind == 2)
        return a

    def reset(alloc, flags=1, used=0):
        u.mem_write(base, struct.pack('<III', flags | (used << 3), alloc,
                                      table if alloc else 0))
        u.mem_write(table, b'\0' * (8 * alloc) + b'\xa5' * 16)

    def key(n):
        return (n << 3) | 2

    reset(0)
    compare(key(1), 0, 0)
    compare(key(1), 2, 0)
    # Overlapping low four ID bits, alternating valid/stale hints, shrink
    # after growth, recycled table memory and slots too wide for one byte.
    order = [key(1 + (i * 37) % 180) for i in range(180)]
    for alloc in (4, 17, 59, 127, 223, 293, 389, 521, 12, 2):
        reset(alloc)
        used = order[:min(len(order), alloc - 1)]
        ptrs = {}
        for i, item in enumerate(used):
            ptr = ptrs[item] = compare(item, 1)
            u.mem_write(ptr + 4, word(2 * i + 1))
            compare(item, 0, ptr)
            compare(item, 1, ptr)
        for item in reversed(used):
            compare(item, 0, ptrs[item])
        for item in used[::3]:
            compare(item, 2, ptrs[item])
            compare(item, 0, 0)
        for item in used[::3]:
            compare(item, 1)
        assert c.read32(base) >> 3 == len(used)
    # Ordered constants can contain duplicate keys. Only the first should win.
    reset(4, 7, 4)
    for i, q in enumerate((1, 2, 1, 3)):
        u.mem_write(table + 8 * i, struct.pack('<II', key(q), 1 + 2 * i))
    compare(key(1), 0, table)
    compare(key(4), 0, 0)
    reset(17)
    compare(key(17), 1)
    compare(35, 1)
    for item in (35, key(17), 3, key(1)):
        compare(item, 0)
        compare(item, 1)
        compare(item, 2)
    assert counts['high'] > 100 and counts['hits'] > 1000
    assert counts['mixed'] >= 10 and counts['deletions'] >= 200
    print('PASS slot ABI vs upstream', counts)


def examples():
    yield 'growth', (
        'import gc\n' + ''.join('q%d=%d\n' % (i, i + 1) for i in range(76)) +
        ''.join('del q%d\n' % i for i in range(0, 76, 3)) +
        'gc.collect()\n' +
        ''.join('q%d=-%d\n' % (i, i + 1) for i in range(0, 76, 3)) +
        'print(q1,q3,q17,q18,q35,q52,q75)\n'), b'2 -4 18 -19 36 53 -76'
    yield 'objects', (
        'class C:\n x=5\n'
        'a=C()\nb=C()\na.x=4\nb.x=9\ns=0\n'
        'for j in range(50):\n s+=a.x+b.x\n'
        'del a.x\nprint(s,a.x,b.x)\n'), b'650 5 9'
    yield 'mixed', (
        'd={"aa":11,2:22,"ab":33}\n'
        'k="a"\nd[k+"a"]=44\nd[True]=55\n'
        'del d[2]\nprint(len(d),d[1],d["aa"],d["ab"])\n'), b'3 55 44 33'
    yield 'missing', (
        'x=42\ndel x\ns=1\n'
        'try:\n s=x\nexcept NameError:\n s=7\n'
        'x=31\nprint(s,x)\n'), b'7 31'
    yield 'reclaim', (
        'import gc\ns=0\n'
        'for j in range(8):\n'
        ' d={}\n for i in range(128):\n  d[i]=i+j\n'
        ' s+=d[127]\n del d\n gc.collect()\nprint(s)\n'), b'1044'
    yield 'exception', (
        'def f():\n x=1\n try:\n  raise ValueError()\n'
        ' except ValueError:\n  x+=2\n finally:\n  x*=3\n return x\n'
        'print(f())\n'), b'9'
    yield 'retry', (
        's=19\ntry:\n d=[0]*100000\nexcept MemoryError:\n s+=23\n'
        'print(s)\n'), b'42'


def scripts(path):
    result = []
    for name, code, expected in examples():
        w = PythonKeys(path, {'/a.py': code.encode()})
        w.tick('DOWN F5')
        polls = 0

        def hook(uc, pc, sz, data):
            nonlocal polls
            polls += 1

        addr = w.c.sym['hp39_mpy_checkpoint'] & ~1
        w.u.hook_add(UC_HOOK_CODE, hook, begin=addr, end=addr)
        w.u.ctl_flush_tb()
        for cycle in range(2):
            if cycle:
                w.tick('F5')
            before = polls
            out = w.execute()
            assert out == expected, (name, cycle, out, expected)
            assert polls > before
            result.append((name, out, polls - before, sha256(w.frames[-1]).hexdigest()))
        assert result[-1] == result[-2]
        print('PASS', name, result[-1][2], 'polls', *w.finish(), 'stack')
    return result


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    args = p.parse_args()
    abi(args.elf)
    new = scripts(args.elf)
    if args.baseline:
        assert new == scripts(args.baseline)
        print('PASS baseline polls, output and identical frames:', len(new))
