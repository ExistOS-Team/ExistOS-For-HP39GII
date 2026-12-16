#!/usr/bin/env python3
"""On-image CAS probes for a bounded low-degree candidate.
Inputs use the original firmware parser, Calc worker, heap and Giac state. Case division
is by exact whole expression, never textual substitution on user data. FatFs only in RAM."""
import argparse
import json
from collections import Counter
from hashlib import sha256
from pathlib import Path
from cas_root_scope import ev, SLOT, FatFs, PRIMARY, Calc, ERR, A, B
from cas_abort_store import pause
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0 as R0, UC_ARM_REG_R1 as R1,
                               UC_ARM_REG_LR as LR, UC_ARM_REG_PC as PC)
Q = 'solve([x^2+y^2=10, 2*x^2-y^2=2], [x,y])'
T = 'solve([2*x^2=1,3*y^2=1],[x,y])'
L = 'solve([3*x=y-2,x+y^2=0],[x,y])'
J = 'solve([x+y=3,x*y=2],[x,y])'
S = 'solve([x^2+y^2=13,x*y=-6],[x,y])'
AA = '_ZnajRKSt9nothrow_t'
SA = '_ZnwjRKSt9nothrow_t'


def usage(c):
    top = c.read32(c.sym['heap'])
    base = c.sym['__HEAP_START']
    ptr = c.read32(c.sym['__malloc_free_list'])
    used = top - base
    last = base
    while ptr:
        assert last <= ptr < top and (not ptr % 4)
        length = c.read32(ptr)
        assert 12 <= length <= top - ptr and length % 4 == 0
        used -= length
        last = ptr + length
        ptr = c.read32(ptr + 4)
    assert 0 < used <= top - base
    occupancy = []
    for size, words in [(16, 8), (24, 16), (32, 12)]:
        start = c.sym['_ZN4giacL6slab%dE' % size]
        occupancy.append(sum(c.read32(start + 4 * k).bit_count() for k in range(1, words + 1)))
    return (used, *occupancy)


def name(c, s):
    choices = [n for n in c.sym if s in n and (not n.startswith('__'))]
    assert len(choices) == 1, (s, choices[:5])
    return choices[0]


def verify(c):
    for x, val in [('q', '19'), ('a', str(A)), ('b', str(B)), ('l', '[1,2,3]'), ('M1', '[[1,2],[3,4]]')]:
        result = ev(c, x)
        assert result[:2] == (0, val), (x, result)


def shutdown(c, v, path):
    verify(c)
    saved = c.shutdown()
    assert not v.writes and v.files[PRIMARY] == SLOT and (saved is None), (saved, v.writes)
    f = Calc(path, volume=FatFs(v.files))
    verify(f)


class Fire:

    def __init__(self, c):
        self.c = c
        self.live = False
        for s in [AA, SA, '_malloc_r', '_Znaj', '_Znwj', '_free_r', '_realloc_r', '_calloc_r']:
            if s not in c.sym:
                continue
            address = c.sym[s] & ~1
            c.u.hook_add(UC_HOOK_CODE, self.watch, s, begin=address, end=address)
        c.u.ctl_flush_tb()

    def watch(self, u, pc, size, s):
        if not self.live:
            return
        n = u.reg_read(R1 if s.startswith(('_malloc', '_free', '_realloc', '_calloc')) else R0)
        if s != '_free_r':
            self.trace.append((s, n))
        if s == self.what:
            self.count += 1
            if self.count == self.hit:
                self.blocked = True
                u.reg_write(R0, 0)
                u.reg_write(PC, u.reg_read(LR))

    def call(self, expr, what=None, hit=0):
        self.live = True
        self.what = what
        self.hit = hit
        self.trace = []
        self.count = 0
        self.blocked = False
        try:
            out = ev(self.c, expr)
        finally:
            self.live = False
        if what:
            assert self.blocked, (expr, what, hit, self.trace)
        return (out, self.trace)


def memory(path):
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    fire = Fire(c)
    n = 0
    for expr in [Q, T, L, J, S]:
        old = ev(c, '43/47')
        assert old[1] == '43/47'
        ok, trace = fire.call(expr)
        assert ok[0] == 0
        tags = [u for u, b in trace]
        print('ALLOC', expr, trace, flush=True)
        assert set(tags) <= {AA, SA, '_malloc_r'}, (expr, trace)
        assert tags.count('_malloc_r') == tags.count(AA) + tags.count(SA), (expr, trace)
        assert tags.count(AA) == 0
        assert tags.count(SA) == {Q: 1, T: 5, L: 2, J: 0, S: 1}[expr]
        good = ev(c, '43/47')
        u = usage(c)
        for what in [AA, SA, '_malloc_r']:
            for j in range(1, 1 + tags.count(what)):
                prior = ev(c, '43/47')
                reply, events = fire.call(expr, what, j)
                assert reply == ERR, (expr, what, j, reply, events)
                assert ev(c, 'ans') == prior
                verify(c)
                assert ev(c, '7*9')[:2] == (0, '63')
                assert ev(c, expr) == ok
                assert ev(c, '43/47') == good and usage(c) == u, (expr, j, u, usage(c))
                n += 1
        for j in range(23):
            assert ev(c, expr) == ok
            assert ev(c, '43/47') == good and usage(c) == u, (expr, j, u, usage(c))
        print('BALANCED', expr, u, flush=True)
    shutdown(c, v, path)
    assert n == 18, n
    print('PASS memory', n, 'injections +', 23 * 5, 'retirements and reopen', flush=True)


def aborted(path):
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    count = 0
    # The last four stores deliberately take the general Giac route.
    steps = [
        (Q, 'CalcPairL7literal', 1),
        (Q, 'CalcPair7Answers5roots', 2),
        (Q, 'CalcPair7Answers4pair', 4),
        (Q, SA, 1),
        (Q, 'CalcExactTextL5print', 1),
        (T, SA, 1),
        (T, SA, 4),
        (T, SA, 5),
        (L, SA, 2),
        (S, SA, 1),
        ('q:=' + Q, '4giac6gsolve', 1),
        ('q:=' + L, '4giac6gsolve', 1),
        ('u:=' + Q, '4giac6gsolve', 1),
        ('M1[0,0]:=' + Q, '4giac6gsolve', 1),
    ]
    for expr, key, hit in steps:
        s = key if key in (AA, SA) else name(c, key)
        prior = ev(c, '43/47')
        print('INTERRUPT', expr, key, hit, flush=True)
        pause(c, expr, s, hit)
        assert ev(c, 'ans') == prior
        verify(c)
        assert ev(c, 'u')[1] == 'u'
        assert ev(c, '23+19')[1] == '42'
        count += 1
    shutdown(c, v, path)
    assert count == 14
    print('PASS abort', count, 'precommit and reopen', flush=True)


def filemap(v):
    return {k: bytes(f).hex() for k, f in v.files.items()}


def state(c):
    return {x: ev(c, x) for x in ['q', 'u', 'a', 'b', 'l', 'M1', 'x', 'y']}


class Flow:

    def __init__(self, c, candidate):
        self.hits = Counter()

        def hit(u, pc, n, key):
            self.hits[key] += 1
        keys = [('parser', '4giac12giac_yyparseE'), ('solve', '4giac6_solveE')]
        if candidate:
            keys.append(('try', 'CalcPairL7literal'))
        for alias, f in keys:
            pc = c.sym[name(c, f)] & ~1
            c.u.hook_add(UC_HOOK_CODE, hit, alias, begin=pc, end=pc)
        c.u.ctl_flush_tb()


def run(path, spec, candidate):
    label, setup, x, mode, tail, will = spec
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    pre = [ev(c, e) for e in setup]
    old = ev(c, '43/47')
    g = Flow(c, candidate)
    answer = ev(c, x, mode[0], mode[1])
    hits = dict(g.hits)
    post = [ev(c, e) for e in tail]
    final = state(c)
    save = c.shutdown()
    w = FatFs(v.files)
    fresh = Calc(path, volume=w)
    reopen = state(fresh)
    return (dict(pre=pre, old=old, result=answer, post=post, state=final,
                 closed=str(save), reopen=reopen, fat=filemap(v)), hits)


def suite():
    exact = (False, False)
    dec = (True, False)

    def ex(label, text=Q, setup=(), tail=('ans',), mode=exact, will=False):
        yield (label, setup, text, mode, tail, will)
    for label, text, tail in [
        ('four', Q, ['ans', 'q:=ans[0]', 'q[1]^2', 'q[0]', 'q[1]']),
        ('frac', T, ['ans', 'q:=ans[1,1]', '3*q^2', 'q']),
        ('integer', S, ['ans', 'q:=ans', 'u:=q', 'q[0,1]:=37', 'u', 'q']),
        ('line', L, ['ans', 'M1:=ans', 'M1[1,0]', 'M1']),
        ('single', 'solve([x+y=5,3*x-y=7],[x,y])', ['ans', 'q:=ans[0]', 'l:=q', 'l[1]']),
        ('double', 'solve([x+y=2,x*y=1],[x,y])', ['ans', 'q:=ans[0]']),
        ('zero', 'solve([x^2+y^2=-1,2*x^2-y^2=2],[x,y])', ['ans', 'size(ans)']),
        ('zero2', 'solve([x+y=1,x^2+y^2=-2],[x,y])', ['ans', 'q:=19']),
        ('swap-ok', 'solve([x^2+y^2=10,2*x^2+y^2=14],[y,x])', ['ans', 'q:=ans[0,0]', 'q^2']),
        ('linear', 'solve([3*x+2*y=-13,2*x-y=3],[x,y])', ['ans', 'q:=ans[0,1]', 'q*7']),
        ('large', 'solve([63*x+62*y=61,-62*x+63*y=59],[x,y])', ['ans', 'q:=ans[0,0]']),
    ]:
        yield from ex(label, text, tail=tail, will=True)
    for label, setup, will in [
        ('bx', 'x:=2', False),
        ('by', 'y:=4', False),
        ('ax', 'assume(x>0)', False),
        ('ay', 'assume(y<0)', False),
        ('epsilon', 'epsilon(1/100)', False),
        ('complex', 'complex_mode(1)', False),
        ('cv', 'complex_variables(1)', False),
        ('ordinary', 'a:=5', True),
        ('digits6', 'Digits(6)', True),
        ('digits9', 'Digits(9)', True),
        ('digits13', 'Digits(13)', True),
    ]:
        yield from ex(label, setup=[setup], will=will)
    # Negative first coefficient under reversal plus an irrational root:
    # keep Giac ordering. The positive reversed control above must accelerate.
    yield from ex('swap', 'solve([x^2+y^2=10,2*x^2-y^2=2],[y,x])', tail=['ans', 'q:=ans[0,0]', 'q^2'])
    yield from ex('DEC', mode=dec)
    yield from ex('DEG', mode=(False, True), will=True)
    yield from ex('BOTH', mode=(True, True))
    for label, t in [
        ('qstore', 'q:=' + Q),
        ('multi', 'q:=21;u:=' + Q),
        ('as-list', '[' + Q + ']'),
        ('limit', Q.replace('=10', '=64')),
        ('variable', Q.replace('10', 'q')),
        ('repeated', Q.replace('[x,y]', '[x,x]')),
        ('decimal', Q.replace('10', '10.0')),
        ('complex-entry', Q.replace('solve', 'csolve')),
        ('cubic', 'solve([x^3+y=0,x+y=2],[x,y])'),
        ('degenerate', 'solve([x+y=2,2*x+2*y=4],[x,y])'),
        ('mixed', 'solve([x^2=y,y^2=x],[x,y])'),
        ('with-bound', 'solve([x=1,y=ans],[x,y])'),
        ('zero-factor', 'solve([x^2-y^2=0,x^2+y^2=2],[x,y])'),
        ('negative', 'solve([-x^2+y^2=3,2*x^2+y^2=9],[x,y])'),
        ('flat', 'solve([x^2+y^2+2*x*y=25,x*y=6],[x,y])'),
    ]:
        # E3 visits rationally split zero-level and expanded-square rows.
        # The mixed negative irrational remains on the original Giac route.
        yield from ex(label, t, will=label in ('zero-factor', 'flat'))


def domain(left, right):
    allrows = []
    for i, spec in enumerate(suite(), 1):
        label = spec[0]
        a, p = run(left, spec, False)
        b, q = run(right, spec, True)
        if a != b:
            print('DIFF', label, [(k, str(a[k])[:150], str(b[k])[:150]) for k in a if a[k] != b[k]], flush=True)
        assert a == b, (label, p, q)
        assert bool(p.get('parser')), (label, 'original did not parse', p)
        d = q == {'try': 1}
        assert d == spec[-1], (label, spec, q, a['result'])
        if d:
            assert b['result'][0] == 0
        else:
            assert q.get('parser') or q.get('solve'), (label, q)
        row = dict(label=label, input=spec, result=a['result'], pre=a['pre'], after=a['post'],
                   previous=p, current=q, state=a['state'], reopen=a['reopen'],
                   bytes=sha256(json.dumps(a['fat'], sort_keys=True).encode()).hexdigest())
        print('CASE', json.dumps(row, ensure_ascii=True), flush=True)
        allrows.append(d)
    assert len(allrows) == 41 and sum(allrows) == 18
    print('PASS domain', len(allrows), 'direct', sum(allrows),
          'fallback', len(allrows) - sum(allrows), flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path)
    parser.add_argument('--baseline', type=Path,
                        help='matching previous WS build (before the direct pair route)')
    args = parser.parse_args()
    assert __debug__
    memory(args.elf)
    aborted(args.elf)
    if args.baseline:
        domain(args.baseline, args.elf)
