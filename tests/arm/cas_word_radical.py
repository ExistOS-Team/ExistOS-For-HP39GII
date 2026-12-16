#!/usr/bin/env python3
"""Exact 32-bit radical split and power checks through the linked ARM routines and Calc worker."""
import argparse
import gc
import random
import struct
from pathlib import Path

from calc import ENGINE
from cas_abort_store import A, B, observe
from cas_root_scope import Calc, ev, FatFs
from unicorn import UC_HOOK_CODE

SPLIT = '_ZN4giac13hp39SplitWordEjRjS0_'
POWER = '_ZN4giacL13hp39PowerWordEjRj'
LIMIT = 1 << 31


def targets():
    powers = {}
    for e in range(3, 32):
        a = 2
        while a**e <= LIMIT:
            powers.setdefault(a**e, (e, a))
            a += 1
    assert len(powers) == 1602
    special = [1, 2, 3, 4, 5, 7, 11, 13, 127, 1289, 1290, 1291, 1297, 9973, 10007, 46340, 46341]
    tests = set(range(1, 256))
    for n in special:
        for x in (n, n*n, n*n*n):
            for factor in (1, 2, 3, 5, 7, 1291, 10007):
                if 0 < x*factor <= LIMIT:
                    tests.add(x*factor)
    for n in [*powers, *(1 << i for i in range(32))]:
        tests.update(x for x in (n-1, n, n+1) if 0 < x <= LIMIT)
    rng = random.Random(390162)
    tests.update(rng.randrange(1, LIMIT+1) for _ in range(1200))
    return powers, sorted(tests)


def check(path):
    c = Calc(path)
    p = ENGINE+0x7200
    calls = []
    def record(_emu, _address, _size, name):
        calls.append(name)
    for name in ['_malloc_r', '_calloc_r', '_realloc_r', '_free_r', '_sbrk_r']:
        if name in c.sym:
            at = c.sym[name] & ~1
            c.u.hook_add(UC_HOOK_CODE, record, name, begin=at, end=at)
    c.u.ctl_flush_tb()
    primes = []
    for q in range(2, 46341):
        if all(q % t for t in primes if t*t <= q):
            primes.append(q)
    powers, tests = targets()
    pairs = 0
    for n in tests:
        j, y = n, 1
        for q in primes:
            if q*q > j:
                break
            while j % (q*q) == 0:
                j //= q*q
                y *= q
        c.u.mem_write(p, b'\x5a'*16)
        c.call(c.sym[SPLIT], n, p+4, p+8)
        left, simple, whole, right = struct.unpack('<4I', c.u.mem_read(p, 16))
        assert left == right == 0x5a5a5a5a
        assert (simple, whole) == (j, y) and simple*whole**2 == n, (n, j, y, simple, whole)
        if n < 8:
            continue
        e, root = powers.get(n, (0, simple))
        got = c.call(c.sym[POWER], n, p+4)
        assert (got, c.read32(p+4)) == (e, root), (n, e, root, got, c.read32(p+4))
        assert c.read32(p+8) == whole and c.read32(p) == c.read32(p+12) == left
        pairs += bool(got)
    assert pairs == len(powers) and not calls, calls[:10]
    print('PASS linked', len(tests), 'radicands, all', pairs, 'powers >= 3 through 2^31, zero allocator calls')


def workers(path, baseline):
    cases = (
        ('sqrt(0)', '0'), ('sqrt(1)', '1'), ('sqrt(6)', 'sqrt(6)'),
        ('sqrt(8)', '2*sqrt(2)'), ('sqrt(125)', '5*sqrt(5)'),
        ('sqrt(9973)', 'sqrt(9973)'), ('sqrt(-10007)', 'i*sqrt(10007)'),
        ('sqrt(2*10007^2)', '10007*sqrt(2)'), ('sqrt(987654321)', '51*sqrt(379721)'),
        ('sqrt(-2147483648)', '32768*i*sqrt(2)'), ('sqrt(2147483647)', 'sqrt(2147483647)'),
        ('sqrt(3+4*i)', '2+i'), ('sqrt(x^2)', 'abs(x)'),
        ('sqrt(81%13)', '4 % 13'), ('sqrt(128/81)', '8/9*sqrt(2)'),
        ('sqrt([-4,9,16])', '[2*i,3,4]'), ('(-8)^(1/3)', '2*(i/2*sqrt(3)+1/2)'),
        ('8^(1/3)', '2'), ('81^(3/4)', '27'), ('125^(1/3)', '5'),
        ('normal(sqrt(72)*sqrt(2))', '12'), ('sqrt(46340^2)', '46340'),
        ('sqrt(2^32)', '65536'), ('sqrt((2^70+3)^2)-2^70', '3'),
    )
    controls = [
        'sqrt(3+sqrt(2))', 'sqrt(1+2*sqrt(6)+sqrt(3))',
        'rref([[sqrt(3),sqrt(2),1],[1,2,3]])', 'solve(x^2-10007=0,x)',
        'sqrt(2147483646)', 'sqrt(300001/500001)', 'sqrt(373/491)',
        '(-16)^(1/4)', '(-500)^(2/3)', '125^(7/9)', '16^(5/6)',
        'sqrt(0.0001234567)', 'sqrt(-3+4*i)', 'sqrt((x+1)^2)', 'sqrt(1/2)',
        'sqrt(1291^2-1)', 'sqrt(1291^2+1)', 'sqrt(1290^3)', 'sqrt(3^19)',
        'sqrt(2+2*sqrt(2)+1)', '1/sqrt(7)', 'sqrt(7)/sqrt(3)',
    ]
    c = Calc(path)
    ref = Calc(baseline) if baseline else None
    count = 0
    for dec, deg in [(False, False), (True, False), (False, True), (True, True)]:
        for text, expected in list(cases) + [(s, None) for s in controls]:
            got = ev(c, text, dec, deg)
            if expected is not None and not dec:
                assert got[:2] == (0, expected), (text, got)
            if ref:
                old = ev(ref, text, dec, deg)
                assert old == got, (text, dec, deg, old, got)
            count += 1
    print('PASS', count, 'signed, complex, modulo, mode and matrix worker rows; baseline', bool(ref))


def storage(path):
    v = FatFs()
    c = Calc(path, volume=v)
    names = [('q', '10007'), ('w', '10007'), ('L1', '[125,9973]'), ('M1', '[[45,12],[8,5]]')]
    for k, x in names:
        text = k+':='+('q' if k == 'w' else x)
        assert ev(c, text)[:2] == (0, x)
    for dec in [False, True]:
        for x in ['sqrt(q)', 'sqrt(-w)', 'sqrt(L1)', 'sqrt(M1[0,0])', 'q^(1/3)']:
            got = ev(c, x, dec)
            assert got[0] == 0, (x, got)
    for k, x in names:
        assert ev(c, k)[:2] == (0, x)
    assert c.shutdown() and v.writes
    r = Calc(path, volume=FatFs(v.files))
    for k, x in names:
        assert ev(r, k)[:2] == (0, x)
    print('PASS shared q/w, L1 and M1 intact through independent FatFs reopen')


def cancel(path):
    n = 0
    for dec in [False, True]:
        for text, symbol in [
            ('q:=sqrt(10007)', SPLIT), ('q+=sqrt(2147483647)', SPLIT),
            ('u:=sqrt(987654321)', SPLIT), ('M1[0,0]:=sqrt(125)', SPLIT),
            ('q:=10007^(1/3)', POWER), ('q:=625^(2/3)', POWER),
        ]:
            state, saved = observe(path, text, symbol, 1, dec)
            assert state == ('19', str(B), '[1,2,3]', '[[1,2],[3,4]]', str(A), 'u') and saved is None
            n += 1
            gc.collect()
    print('PASS', n, 'real ON cancellations; previous 43/47, binding and reopened state kept')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    p.add_argument('--only', choices=['check', 'workers', 'storage', 'cancel'])
    args = p.parse_args()
    for fn in [check, workers, storage, cancel]:
        if not args.only or fn.__name__ == args.only:
            if fn is workers:
                fn(args.elf, args.baseline)
            else:
                fn(args.elf)
