#!/usr/bin/env python3
"""Exercise the real store paths, worker shutdown and two CRC slots in RAM."""
import gc
import sys
from pathlib import Path

from fatfs import FatFs, PRIMARY, ALTERNATE, snapshot
from fd import H, session
from numeric import Calc, begin, take

ORIG = b'a\t3\nb\t[1,2,3]\n'
SLOT = snapshot(4, ORIG)
FIRST = ('3', '[1,2,3]')


def ev(c, expr, dec=False):
    begin(c, expr, dec)
    c.worker()
    return take(c)


def inspect(c):
    a, b = ev(c, 'a'), ev(c, 'b')
    assert a[0] == b[0] == 0
    return a[1], b[1]


def fresh(path, expr, a='3', b='[1,2,3]', *, fault=None):
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    got = ev(c, expr)
    assert got[0] == 0 and inspect(c) == (a, b), (expr, got)
    if fault == 'open':
        v.fail_save = True
    elif fault == 'short':
        v.short_write = 28
    out = c.shutdown()
    assert v.files[PRIMARY] == SLOT and v.writes == 1, (expr, v.files, v.writes)
    if fault:
        assert out is None
    else:
        payload = ('a\t' + a + '\nb\t' + b + '\n').encode()
        assert out == payload and v.files[ALTERNATE] == snapshot(5, payload)
    w = FatFs(v.files)
    c = Calc(path, volume=w)
    assert inspect(c) == (FIRST if fault else (a, b)), (expr, fault, v.files)
    assert c.shutdown() is None and w.writes == 0
    gc.collect()


def preserve(path):
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    for expr in ['a==3', 'a+b[0]', '"purge"', '"history"', 'custom(4)',
                 '(a=4)+1', 'sum(x,x,1,10)', 'diff(sin(x),x)', 'solve(x^2=4,x)',
                 'rref([[1,2],[3,4]])']:
        ev(c, expr)
    assert inspect(c) == FIRST
    prev = ev(c, '43/47')
    errors = [
        'a+=300!', 'a^=300!', 'a:=300!', 'a+=binomial(5000,2500)',
        'a+=betad_icdf(.001,2,.25)', 'b[0]+=300!', 'b[1]+=binomial(5000,2500)',
        'b[0]:=undef', 'b[0]+=undef', 'a+=undef', 'a:=undef', 'a=undef',
        'a+=a[1]', 'a+=0/0', 'b[9]++', 'array_sto(300!,b[0])',
        'a+=inv([[1,1],[1,1]])', 'a:=inv([[1,1],[1,1]])', 'sto(0/0,a)',
    ]
    for dec in (False, True):
        for expr in errors:
            got = ev(c, expr, dec)
            assert got[0] == 4 and ev(c, 'ans') == prev, (expr, dec, got)
    assert inspect(c) == FIRST
    assert c.shutdown() is None and v.writes == 0
    # Earlier successful subexpressions are kept, not rolled back.
    v = FatFs({PRIMARY: SLOT})
    c = Calc(path, volume=v)
    prev = ev(c, '43/47')
    assert ev(c, 'a+=(b[0]:=7)+300!')[0] == 4 and ev(c, 'ans') == prev
    assert inspect(c) == ('3', '[7,2,3]')
    assert c.shutdown() == b'a\t3\nb\t[7,2,3]\n'
    gc.collect()


def references(path):
    mslot = b'M1\t[[1,2],[3,4]]\n'
    for expr, value in [('M1[0,1]++', '[[1,3],[3,4]]'),
                        ('M1[0][1]+=8', '[[1,10],[3,4]]'),
                        ('purge(M1[1])', '[[1,2]]')]:
        vol = FatFs({PRIMARY: snapshot(4, mslot)})
        c = Calc(path, volume=vol)
        assert ev(c, expr)[0] == 0 and ev(c, 'M1')[1] == value, expr
        data = c.shutdown()
        assert data and vol.files[ALTERNATE] == snapshot(5, data)
        d = Calc(path, data)
        assert ev(d, 'M1')[1] == value and d.shutdown() is None
        gc.collect()
    for definition, call, value in [('f(t):=(a+=t)', 'f(4)', ('7', '[1,2,3]')),
                                    ('f(t):=(t+=1)', 'f(4)', FIRST),
                                    ('f(t):=(t[1]+=8)', 'f(b)', ('3', '[1,10,3]'))]:
        c = Calc(path, ORIG)
        assert ev(c, definition)[0] == 0
        data = c.shutdown()
        assert data is not None
        c = Calc(path, data)
        assert ev(c, call)[0] == 0 and inspect(c) == value, call
        update = c.shutdown()
        assert (update is not None) == (value != FIRST)
        d = Calc(path, update or data)
        assert inspect(d) == value and d.shutdown() is None
        gc.collect()


def entry(path):
    for expr, payload in [(b'a+=4', b'a\t7\nb\t[1,2,3]\n'),
                          (b'b[0]++', b'a\t3\nb\t[2,2,3]\n'),
                          (b'a+=300!', None)]:
        seed = b'E\t' + expr + b'\t0\n'
        v = FatFs({H: snapshot(1, seed), PRIMARY: SLOT})
        requests, changes, _ = session(path, 'UP F1 ENTER . .', v)
        assert requests == [(expr, 0)] and not changes
        assert v.files[PRIMARY] == SLOT
        assert v.files.get(ALTERNATE) == (snapshot(5, payload) if payload else None)
        gc.collect()
    # Pause before the first operation and then between two completed steps.
    where = next(s for s in Calc(path).sym if 'L15increment_value' in s)
    for expr, n, payload in [(b'a+=4', 1, None),
                             (b'[a++,a++]', 2, b'a\t4\nb\t[1,2,3]\n'),
                             (b'[b[0]++,a++]', 2, b'a\t3\nb\t[2,2,3]\n')]:
        seed = b'E\t' + expr + b'\t0\n'
        v = FatFs({H: snapshot(1, seed), PRIMARY: SLOT})
        keys = '4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
        requests, changes, pause = session(path, keys, v, hold=3, skip=1, pause_at=(where, n))
        assert requests == [(b'43/47', 0), (expr, 0), (b'ans', 0)] and not changes
        assert len(pause) == 4 and v.files[PRIMARY] == SLOT
        assert v.files.get(ALTERNATE) == (snapshot(5, payload) if payload else None)
        assert v.files['/calc_history.bak'].endswith(b'E\tans\t43/47\t0.914893617021\n')
        gc.collect()


def run(path):
    for expr, a in [('a++', '4'), ('a+=4', '7'), ('a*=2', '6'), ('a^=2', '9'),
                    ('a<<=1', '6'), ('a=4', '4'), ('(a:=4)+1', '4'), ('sto(4,a)', '4')]:
        fresh(path, expr, a=a)
    for expr, b in [('b[0]++', '[2,2,3]'), ('b[1]--', '[1,1,3]'),
                    ('b[2]*=3', '[1,2,9]'), ('array_sto(7,b[0])', '[7,2,3]')]:
        fresh(path, expr, b=b)
    fresh(path, 'purge(b[0])', b='[2,3]')
    fresh(path, 'a+=4', a='7', fault='open')
    fresh(path, 'b[1]+=7', b='[1,9,3]', fault='short')
    print('PASS compound stores, exits/reloads, open and short-write failures')
    preserve(path)
    print('PASS controls, 38 refusals, Ans and distinct completed side effects')
    references(path)
    print('PASS matrix slots, indexed purge and local/global functions')
    entry(path)
    print('PASS six key paths including ON before and between mutations')


if __name__ == '__main__':
    run(Path(sys.argv[1]))
