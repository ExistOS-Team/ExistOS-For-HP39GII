#!/usr/bin/env python3
"""ARM smoke test for the two independently gated HP39 CAS changes.
Use: PYTHONPATH=build/arm-sim python3 -B tests/arm/cas_selective.py System/sys.elf
Optionally add --baseline OLD.ELF from the same toolchain for block deltas.
Preserves the old negative bit contract; translated blocks are not cycles.
"""
import argparse
from fractions import Fraction
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from numeric import Calc, begin, take
from calc import SAVE, READ
from fatfs import PRIMARY, FatFs, snapshot
from fd import session, H, DEC

MATRIX = [['2','0','2'],['0','sqrt(5)','3'],['sqrt(2)','sqrt(3)','1']]
TEXT = '[[2,0,2],[0,sqrt(5),3],[sqrt(2),sqrt(3),1]]'
EXACT = '[[1,0,0],[0,1,0],[0,0,1]]'
DECIMAL = '[[1,0.0,0.0],[0.0,1,0.0],[0.0,0.0,1]]'
PIVOT = '_ZN4giacL18hpRrefDecimalPivot'
GENERIC = '_ZN4giacL10mrref_impl'


def observe(c):
    events = []
    for symbol in (PIVOT, GENERIC):
        pc = next(v for k, v in c.sym.items() if k.startswith(symbol)) & ~1
        c.u.hook_add(UC_HOOK_CODE, lambda u, a, n, key: events.append(key), symbol,
                     begin=pc, end=pc)
    c.u.ctl_flush_tb()
    return events


def answer(c, expr, dec=False):
    begin(c, expr, dec)
    c.worker()
    status, value, alternate = take(c)
    assert status == 0, (expr, status, value)
    return value


def integers(path):
    cases = [
        ('bitand(-4294967297,4294967295)', '1'),
        ('bitor(-4294967297,4294967295)', '8589934591'),
        ('bitxor(-4294967297,4294967295)', '8589934590'),
        ('(-2147483648)*17/19', str(Fraction(-2**31*17, 19))),
        ('gcd(2^1024-1,2^768-1)', str(2**256-1)),
        ('sum(1/n,n,1,100)', str(sum(Fraction(1, i) for i in range(1, 101)))),
        ('ifactor(32416187567*65537)', '65537*32416187567'),
        ('ifactor(2540095645138550784)', '2^35*3^4*97^3'),
        ('isprime(2147483647)', 'true'), ('isprime(3215031751)', 'false')]
    for b in (3, 65537, 2**28-1, 2**28, 2**28+1):
        for n in (-2**99+1, 2**99-1):
            cases.extend([(f'iquo({n},{b})', str(n//b)), (f'irem({n},{b})', str(n % b))])
    c = Calc(path)
    for expr, expected in cases:
        got = answer(c, expr)
        assert got == expected, (expr, got, expected)
    print('PASS', len(cases), 'signed bit, trial factor, quotient, prime, GCD and rational results')


def guards(path):
    c = Calc(path)
    events = observe(c)
    for expr in ('rref([[sqrt(2),sqrt(3)],[sqrt(5),sqrt(7)]])',
                 'rref([[sqrt(2)/512,64*sqrt(3)],[sqrt(5)/512,64*sqrt(7)]])',
                 'rref([[32767*sqrt(2),32766*sqrt(3)],[32765*sqrt(5),32764*sqrt(7)]])'):
        events.clear()
        assert answer(c, expr, True) == '[[1,0.0],[0.0,1]]'
        assert events == [PIVOT, PIVOT], (expr, events)
    # An exact zero must not be "fixed" by returning an identity.
    singular = 'rref([[sqrt(2),1],[2*sqrt(2),2]])'
    exact = answer(c, singular)
    assert exact == '[[1,1/2*sqrt(2)],[0,0]]', exact
    for expr in (singular, 'rref([[sqrt(2),1.5],[1,2]])', 'rref([[1,i],[0,1]])'):
        events.clear()
        val = answer(c, expr, True)
        assert GENERIC in events and (expr != singular or val == '[[1,.707106781],[0.0,0.0]]')
    answer(c, 'epsilon(1e-6)')
    events.clear()
    assert answer(c, 'rref([[sqrt(2),1],[0,1]])', True) == '[[1,0.0],[0.0,1]]'
    assert events == [GENERIC]
    print('PASS 4-generator rank proof, row/column scaling, exact, singular, float, complex and epsilon')


def slots(path):
    v = FatFs()
    c = Calc(path, volume=v)
    c.grid(SAVE, 'M1', MATRIX)
    assert c.grid(READ, 'M1') == MATRIX
    assert c.shutdown() == ('M1\t' + TEXT + '\n').encode()
    slot = v.files[PRIMARY]
    c = Calc(path, snapshot=slot)
    events = observe(c)
    assert answer(c, 'rref(M1)') == EXACT and PIVOT not in events
    events.clear()
    assert answer(c, 'rref(M1)', True) == DECIMAL and events == [PIVOT]*3
    assert answer(c, 'ans[1,2]', True) in ('0', '0.0')
    assert c.grid(READ, 'M1') == MATRIX
    saved = b'E\trref(M1)\t0\n'
    v = FatFs({H: snapshot(1, saved), PRIMARY: slot})
    r, modes, _ = session(path, DEC + 'UP F1 ENTER . . F3 F3 SH ENTER ENTER . .', v)
    assert r == [(b'rref(M1)', 1), (b'ans', 1)] and modes == [1]
    expected = saved + ('A\trref(M1)\t'+DECIMAL+'\nA\tans\t'+DECIMAL+'\n').encode()
    assert v.files['/calc_history.bak'] == snapshot(2, expected) and v.files[PRIMARY] == slot
    v = FatFs({H: snapshot(1, saved), PRIMARY: slot})
    pause = next(k for k in c.sym if k.startswith(PIVOT))
    seq = DEC + '4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    r, modes, frames = session(path, seq, v, hold=3, skip=1, pause_at=(pause, 2))
    assert r == [(b'43/47', 1), (b'rref(M1)', 1), (b'ans', 1)] and modes == [1]
    assert len(frames) == 4 and frames[0] == frames[1]
    expected = saved + b'A\t43/47\t0.914893617021\t43/47\nA\tans\t0.914893617021\n'
    assert v.files['/calc_history.bak'] == snapshot(2, expected) and v.files[PRIMARY] == slot
    print('PASS M1 grid, DEC/EXACT, FIFO F3/ON, Ans and persisted history')


def work(path):
    result = []
    for expr, dec in [('sum(1/n,n,1,100)', False), ('ifactor(32416187567*65537)', False),
                      ('rref('+TEXT+')', True)]:
        blocks = 0
        def count(u, a, n, data):
            nonlocal blocks
            blocks += 1
        c = Calc(path)
        c.u.hook_add(UC_HOOK_BLOCK, count)
        c.u.ctl_flush_tb()
        result.append((answer(c, expr, dec), blocks))
    return result


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args = p.parse_args()
    integers(args.elf)
    guards(args.elf)
    slots(args.elf)
    if args.baseline:
        old, new = work(args.baseline), work(args.elf)
        assert [v for v, _ in old] == [v for v, _ in new]
        print('PASS translated blocks harmonic, factor, full-rank DEC square',
              [(a[1], b[1]) for a, b in zip(old, new)])

