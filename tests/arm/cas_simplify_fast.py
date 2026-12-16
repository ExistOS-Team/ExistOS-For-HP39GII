#!/usr/bin/env python3
"""Bounded simplify: real parser, ON and storage; optional slab-pressure test.

Probe live bitmap updates, not merely calls to allocfast: a typed CAS allocation
can acquire an already existing slab slot without going through that front door.
A caller supplies a pre-S6 reference firmware for each paired run.
"""
import argparse
import gc
import json
from collections import Counter
from hashlib import sha256
from pathlib import Path

from cas_pair import name, verify, usage, shutdown
from cas_root_scope import ev, SLOT, FatFs, PRIMARY, Calc
from cas_abort_store import pause
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_R0 as R0

Q0 = 'simplify((x^2-1)/(x-1))'
Q1 = 'simplify((x^3-y^3)/(x-y))'
Q2 = 'simplify(sin(2*x)/(2*sin(x)))'
Q3 = 'simplify(sin(x)^2+cos(x)^2)'
Q4 = 'simplify(1/x+1/y)'
Q5 = 'simplify(((x+y)^2-x^2-2*x*y-y^2)^(-1))'
R = 'hpRatOnlyE'
J = 'hpRatQuotientE'
T = 'hpRatEngine4emitE'
N = 'hpRatPoly10accumulateE'
V = 'hpRatPoly6circleE'


def cases():
    for tag, x in enumerate((Q0, Q1, Q2, Q3, Q4, Q5, 'simplify(1/(sin(x)^2+cos(x)^2-1))', 'simplify((x^11-1)/(x-1))', 'simplify((x+y+z)^2)', 'simplify((x^2-1)/(x-1),[x=2])', 'simplify(sqrt(x^2))')):
        yield ('basic%d' % tag, (), x, False, False, ('op(ans)', 'q', 'x', 'y'))
    for tag, s, d, g in [('epsilon', 'epsilon(1/100)', 0, 0),
                            ('bound', 'x:=2', 0, 0),
                            ('positive', 'assume(x>0)', 0, 0),
                            ('cx', 'complex_mode(1)', 0, 0),
                            ('cv', 'complex_variables(1)', 0, 0),
                            ('deg', '', 0, 1),
                            ('dec', '', 1, 0),
                            ('both', '', 1, 1),
                            ('digits', 'Digits(6)', 0, 0)]:
        yield (tag, (s,) if s else (), Q2, d, g, ('ans', 'q', 'x'))
    for tag, e, tail in [('store', 'q:=' + Q0, ('ans', 'q', 'u:=q', 'q:=0', 'u', 'x')),
                            ('store2', 'q:=' + Q4, ('op(ans)', 'q', 'u:=q', 'q', 'u')),
                            ('list', 'l[1]:=' + Q3, ('l', 'q', 'M1')),
                            ('matrix', 'M1[1,0]:=' + Q3, ('M1', 'l', 'q')),
                            ('nested', 'q:=[' + Q3 + ',' + Q1 + ']', ('op(ans)', 'q', 'u:=q', 'q[0]:=37', 'q', 'u')),
                            ('multi', 'q:=21;u:=' + Q3, ('ans', 'q', 'u')),
                            ('compound', 'q+=' + Q3, ('q', 'a', 'b')),
                            ('zero-den', 'q:=' + Q5, ('ans', 'q', 'x', 'y'))]:
        yield (tag, (), e, False, False, tail)


def observe(path, case, trial):
    tag, setup, x, dec, deg, tail = case
    vol = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=vol)
    hits = Counter()
    pre = [ev(c, a) for a in setup]
    prior = ev(c, '43/47')

    def hit(u, pc, n, key):
        hits[key] += 1
    for key in ([R, J, T, N, V] if trial else []) + ['4giac8simplifyERKNS_3genE']:
        options = [n for n in c.sym if key in n and (not n.startswith('__'))]
        if not options:
            continue
        for f in options:
            pc = c.sym[f] & ~1
            c.u.hook_add(UC_HOOK_CODE, hit, key, begin=pc, end=pc)
    c.u.ctl_flush_tb()
    val = ev(c, x, dec, deg)
    routes = dict(hits)
    after = [ev(c, t) for t in tail]
    last = [ev(c, t) for t in ('q', 'u', 'a', 'b', 'l', 'M1', 'x', 'y')]
    out = c.shutdown()
    new = Calc(path, volume=FatFs(vol.files))
    opened = [ev(new, t) for t in ('q', 'u', 'a', 'b', 'l', 'M1', 'x', 'y')]
    digest = {k: sha256(bytes(d)).hexdigest() for k, d in vol.files.items()}
    return ([pre, prior, val, after, last, str(out), opened, digest], routes)


def domain(before, after):
    n = 0
    for t in cases():
        a, p = observe(before, t, False)
        b, q = observe(after, t, True)
        print('CASE', json.dumps([t, a, p, q]), flush=True)
        assert a == b, (t, a, b)
        if t[0] in ('basic0', 'basic1', 'basic2', 'basic3', 'basic4', 'store', 'store2', 'list', 'matrix', 'compound'):
            assert q.get(J), (t, q)
        if t[0] in ('epsilon', 'cx', 'cv', 'dec', 'both', 'basic7', 'basic8', 'basic9', 'basic10'):
            assert not q.get(J), (t, q)
        n += 1
        gc.collect()
    assert n == 28
    print('PASS domain', n, flush=True)


def abort_early(path):
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    n = 0
    for pre in ('', 'q:=', 'u:=', 'q+=', 'l[1]:=', 'M1[0,0]:='):
        for x, key in ((Q0, R), (Q3, J), (Q3, V), (Q1, N), (Q1, T)):
            f = name(c, key)
            prior = ev(c, '43/47')
            e = pre + x
            print('ON', e, key, flush=True)
            pause(c, e, f, 1)
            assert ev(c, 'ans') == prior
            verify(c)
            assert ev(c, 'u')[1] == 'u'
            assert ev(c, '23+19')[1] == '42'
            n += 1
    shutdown(c, v, path)
    assert n == 30
    print('PASS ON', n, flush=True)


SIZES = (16, 24, 32)
SLOTS = (256, 512, 384)
PROBES = (
    Q0, Q1, Q2, Q3, Q4, Q5,
    'simplify((x^2+2*x+1)/(x+1))',
    'simplify((x^2+2*x+3)/(x+4))',
    'simplify(2*x^2*y^2+3*x*y^3-7*x^2*y)',
    'simplify((2*x^2*y^2+3*x*y^3-7*x^2*y)/(x+y+4))',
    'simplify((x^3+y^3)/(x+y))', 'simplify((x^5-1)/(x-1))',
)
LEVELS = ((0, 0), (0, 140), (0, 199), (0, 218), (0, 236), (0, 249),
          (1, 502), (2, 370), (1, 248), (1, 254), (1, 255), (1, 256),
          (1, 257), (1, 320))


class Holds:
    def __init__(self, c, trial):
        self.c = c
        self.live = False
        self.alloc = c.sym['_ZN4giacL9allocfastEj']
        self.release = c.sym['_ZN4giacL10deletefastEPv']
        self.tab = [c.read32(c.sym['_ZN4giac5tab%dE' % n]) for n in SIZES]
        self.slab = [c.sym['_ZN4giacL6slab%dE' % n] for n in SIZES]
        assert all(self.tab)
        watch = [('_malloc_r', 'malloc'), ('_free_r', 'free'),
                 ('_ZN4giacL9allocfastEj', 'slot'), ('_ZN4giacL10deletefastEPv', 'retire')]
        if trial:
            watch.extend((name(c, key), key) for key in (R, J, T, N, V))
        for symbol, key in watch:
            a = c.sym[symbol] & ~1
            c.u.hook_add(UC_HOOK_CODE, self.watch, key, begin=a, end=a)
        for i, a in enumerate(self.slab):
            c.u.hook_add(UC_HOOK_MEM_WRITE, self.update, i,
                         begin=a + 4, end=a + 4 * (SLOTS[i] // 32) + 3)
        c.u.ctl_flush_tb()

    def words(self):
        snap = []
        for a, capacity in zip(self.slab, SLOTS):
            row = [self.c.read32(a + 4 * k) for k in range(1, capacity // 32 + 1)]
            free = sum(0x80000000 >> k for k, w in enumerate(row) if w != 0xffffffff)
            assert self.c.read32(a) == free
            snap.append(row)
        return snap

    def update(self, u, kind, addr, size, value, i):
        if not self.live:
            return
        assert size == 4 and not addr % 4
        j = (addr - self.slab[i]) // 4 - 1
        old = self.bits[i][j]
        value &= 0xffffffff
        diff = value.bit_count() - old.bit_count()
        # One grant or release, never a mixture. A4 monomial pairs use
        # words 10-11 of tab24; digit leases use aligned runs in tab32.
        mask = old ^ value
        assert mask.bit_count() == abs(diff)
        if abs(diff) > 1:
            assert 'hp39_digit_lease' in self.c.sym
            width = 2 if i == 1 and j in (10,11) else (
                4 if i == 2 and 8 <= j <= 10 else 8 if i == 2 and j == 11 else 0)
            assert width and mask in [((1 << width) - 1) << bit for bit in range(0,32,width)], (i,j,hex(mask))
        self.used[i] += diff
        assert 0 <= self.used[i] <= SLOTS[i]
        self.bits[i][j] = value
        self.peak[i] = max(self.peak[i], self.used[i])

    def watch(self, u, pc, size, key):
        if not self.live:
            return
        self.trace[key] += 1
        if key == J:
            self.gate = tuple(self.used)
        if key in ('malloc', 'free') and self.gate is not None:
            self.after[key] += 1
        if key == 'slot':
            n = u.reg_read(R0)
            if n in SIZES:
                i = SIZES.index(n)
                if self.used[i] == SLOTS[i]:
                    self.spill[i] += 1

    def run(self, expr, n, idx):
        c = self.c
        step, base = SIZES[idx], self.tab[idx]
        old = usage(c)
        assert n + old[idx + 1] <= SLOTS[idx], (idx, n, old)
        ps = [c.call(self.alloc, step) for _ in range(n)]
        assert len(set(ps)) == n and all(base <= p < base + step * SLOTS[idx] for p in ps)
        # Test-only held slots contain no live C++ object. Guard each one in full.
        marks = [(p, sha256(p.to_bytes(4, 'little')).digest()[:step]) for p in ps]
        for p, mark in marks:
            c.u.mem_write(p, mark)
        start = usage(c)
        self.bits = self.words()
        self.trace, self.after = Counter(), Counter()
        self.gate = None
        self.used = list(start[1:])
        self.peak = self.used.copy()
        self.spill = [0, 0, 0]
        self.live = True
        try:
            result = ev(c, expr)
        finally:
            self.live = False
        at = usage(c)
        assert self.bits == self.words() and tuple(self.used) == at[1:]
        for p, mark in reversed(marks):
            assert bytes(c.u.mem_read(p, step)) == mark
            c.call(self.release, p)
        new = usage(c)
        assert at[idx + 1] - new[idx + 1] == n
        return result, dict(pressure=n, size=step, gate=self.gate, peak=self.peak,
                            spill=self.spill, trace=self.trace, after=self.after,
                            old=old, new=new)


def pressure(path, trial):
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    h = Holds(c, trial)
    answers = []
    for _ in range(2):
        for x in PROBES:
            ev(c, x)
        ev(c, 'q:=19')
        ev(c, '43/47')
    base = usage(c)
    for i, n in LEVELS:
        if i == 2 and 'hp39_digit_lease' in c.sym:
            # A4 keeps 16 live 32-byte units here. With 370 more we
            # would be testing the fixture's own spill. Fill the bank.
            assert base[3] == 16, base
            n = SLOTS[2] - base[3]
        assert base[1 + i] + n <= SLOTS[i], (base, i, n)
        for x in PROBES:
            prior = ev(c, '43/47')
            a, d = h.run('q:=' + x, n, i)
            obs = (a, ev(c, 'ans'), ev(c, 'q'), ev(c, 'op(ans)'))
            if a[0]:
                assert obs[1] == prior and obs[2][1] == '19', (x, a, prior, obs)
            ev(c, 'q:=19')
            ev(c, '43/47')
            now = usage(c)
            assert now[1:] == base[1:] and now[0] <= base[0] + 64, (x, base, now)
            answers.append(obs)
            print('PROBE', json.dumps([int(trial), x, d, obs]), flush=True)
        print('LEVEL', i, n, base, usage(c), flush=True)
    verify(c)
    c.shutdown()
    verify(Calc(path, volume=FatFs(v.files)))
    return answers


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path)
    parser.add_argument('--baseline', type=Path, required=True)
    parser.add_argument('--case', choices=('on', 'domain', 'pressure'))
    args = parser.parse_args()
    assert __debug__
    if args.case in ('on', None):
        abort_early(args.elf)
    if args.case in ('domain', None):
        domain(args.baseline, args.elf)
    if args.case in ('pressure', None):
        left = pressure(args.baseline, False)
        right = pressure(args.elf, True)
        assert len(left) == len(right) == len(PROBES) * len(LEVELS)
        for i, (a, b) in enumerate(zip(left, right)):
            assert a == b, (i, a, b)
        print('PASS paired', len(left), flush=True)
