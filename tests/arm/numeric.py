#!/usr/bin/env python3
"""ARM926 numeric/EXACT regressions. Pass --baseline old.elf for workload counts."""
import argparse
import math
import random
import struct

from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_PC, UC_ARM_REG_LR

from calc import Calc, ENGINE, RESULT, SP, TEXT


def begin(c, expr, dec=False, deg=False):
    c.u.mem_write(TEXT, expr.encode() + b'\0')
    assert c.call(c.sym['_ZN10CalcEngine9beginEvalEPKcbb'], ENGINE, TEXT, int(dec), int(deg))


def take(c):
    assert c.call(c.sym['_ZN10CalcEngine14takeEvalResultEP14CalcEvalResult'], ENGINE, RESULT)
    d = bytes(c.u.mem_read(RESULT, 513))
    return d[0], d[1:257].split(b'\0')[0].decode(), d[257:513].split(b'\0')[0].decode()


def answer(c, expr, dec=False, deg=False, *, status=0):
    begin(c, expr, dec, deg)
    c.worker()
    code, text, alt = take(c)
    assert code == status, (expr, code, text, alt)
    return text


def convert(c, n):
    # Firmware LibTomMath ABI: used, alloc, sign, dp, then 28-bit limbs.
    a, limbs = abs(n), []
    while a:
        limbs.append(a & 0xfffffff)
        a >>= 28
    c.u.mem_write(TEXT, struct.pack('<iiiI' + 'I' * len(limbs),
                                   len(limbs), len(limbs), int(n < 0), TEXT + 16, *limbs))
    lo = c.call(c.sym['_Z9mpz_get_dRK6mp_int'], TEXT)
    return struct.unpack('<d', struct.pack('<II', lo, c.u.reg_read(UC_ARM_REG_R1)))[0]


def rounding(path):
    c = Calc(path)
    cases = [0, 1, 2**53 - 1, 2**1023, 10**308, 10**400]
    # Both sides of half-way boundaries, odd/even mantissas, whole limb
    # transitions and the last finite double -> infinity transition.
    for cut in (1, 2, 27, 28, 29, 55, 56, 57, 559, 560, 561, 970, 971):
        for mantissa in (2**52, 2**52 + 1, 2**53 - 1):
            mid = (mantissa << cut) + (1 << (cut - 1))
            cases.extend((mid - 1, mid, mid + 1))
    rng = random.Random(39)
    cases.extend(rng.getrandbits(rng.randrange(1, 1101)) for _ in range(512))
    for a in cases:
        for n in (a, -a):
            try:
                expected = float(n)
            except OverflowError:
                expected = -math.inf if n < 0 else math.inf
            got = convert(c, n)
            assert got == expected, (n, expected, got)
    print('PASS', 2 * len(cases), 'signed mpz conversions vs Python binary64')


def cancel(c):
    # Pause in the live loop after significant progress (not pre-dispatch),
    # switch to the UI caller to abort, then resume the real worker.
    assert answer(c, '42') == '42'
    begin(c, 'sum(sin(x),x,1,10000)', True)
    u, hits = c.u, 0
    entry = c.sym['sin']

    def pause(uc, addr, size, data):
        nonlocal hits
        hits += 1
        if hits == 73:
            uc.emu_stop()

    hook = u.hook_add(UC_HOOK_CODE, pause, begin=entry & ~1, end=entry & ~1)
    u.ctl_flush_tb()
    u.context_restore(c.saved)
    u.reg_write(UC_ARM_REG_R0, 1)
    u.emu_start(u.reg_read(UC_ARM_REG_LR), c.sym['xQueueSemaphoreTake'] & ~1, timeout=15_000_000)
    assert hits == 73
    paused = u.context_save()
    pc = u.reg_read(UC_ARM_REG_PC)
    u.hook_del(hook)
    c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
    u.context_restore(paused)
    c.worker(pc | (entry & 1))
    assert take(c)[0] == 2
    assert answer(c, 'ans') == '42'
    assert answer(c, 'sum(x,x,1,4)') == '10'


def sums(path):
    c = Calc(path)
    assert 'Pole' in answer(c, 'sum(1/x,x,-1,1)', True, status=4)
    assert answer(c, 'x:=42') == '42'
    for n in (999, 1000, 1001, 10000, 10001, 100000, 100001, 1000000):
        assert int(answer(c, f'sum(x,x,1,{n})')) == n * (n + 1) // 2
    for lo, hi in ((-999, -998), (-50, 1001), (0, 2), (1, 1001),
                   (2147483630, 2147483647), (-2147483647, -2147483630)):
        for p in (1, 2, 3):
            got = answer(c, f'sum(x^{p},x,{lo},{hi})')
            assert int(got) == sum(x**p for x in range(lo, hi + 1)), (lo, hi, p, got)
        got = answer(c, f'sum(2*x^3-3*x^2+5*x-2,x,{lo},{hi})')
        assert int(got) == sum(2*x**3 - 3*x*x + 5*x - 2 for x in range(lo, hi + 1))
    for expr, expected in [('sum(x^2,x,1,1000000)', '333333833333500000'),
                           ('sum(k^2,k,1,1e3)', '333833500'), ('sum(x,x,5,3)', '-4'),
                           ('sum(x,x,1,5,2)', '9'), ('sum(sum(j,j,1,x),x,1,4)', '20'),
                           ('product(x,x,1,4)', '24'), ('x', '42')]:
        assert answer(c, expr) == expected, expr
    # With x bound, the original Giac fallback returns infinity, not a finite sum.
    assert answer(c, 'sum(1/x,x,-1,1)', True) == 'infinity'
    # Proved progressions bypass the *stream* ceiling, not the global
    # list bound. Keep both the exact angle and a numeric oracle.
    assert answer(c, 'sum(sin(x),x,1,1001)') == 'sin(501)*sin(1001/2)/sin(1/2)'
    actual = float(answer(c, 'sum(sin(x),x,1,10001)', True))
    assert math.isclose(actual, math.fsum(map(math.sin, range(1, 10002))), rel_tol=8e-12)
    assert 'try DEC' in answer(c, 'sum(sqrt(x),x,1,1001)', status=4)
    assert 'limit 10000' in answer(c, 'sum(1/x,x,1,10001)', True, status=4)
    for term, f, n, deg in [('sin(x)', math.sin, 1001, False),
                            ('sin(x)', math.sin, 10000, False),
                            ('sin(x)', lambda x: math.sin(math.radians(x % 360)), 10000, True),
                            ('cos(x)', math.cos, 1001, False), ('sqrt(x)', math.sqrt, 1001, False),
                            ('1/x', lambda x: 1/x, 1001, False),
                            ('1/x^2', lambda x: 1/(x*x), 1001, False)]:
        got = float(answer(c, f'sum({term},x,1,{n})', True, deg))
        expected = math.fsum(f(i) for i in range(1, n + 1))
        assert math.isclose(got, expected, rel_tol=8e-12, abs_tol=1e-12), (term, got, expected)
    for fn in ('sin', 'cos'):
        assert float(answer(c, f'sum({fn}(x),x,1,360)', True, True)) == 0
    assert answer(c, 'x') == '42'
    cancel(c)
    print('PASS sum bounds, bindings, fallback, pole, RAD/DEG, mid-loop abort and recovery')


def display(path):
    c = Calc(path)
    # Only these six outputs differ between the legacy and new 93-job VROM runs.
    for expr, expected in [('exp(2.1)', math.exp(2.1)), ('ln(2.5)', math.log(2.5)),
                           ('exp(-2.0)', math.exp(-2)), ('ln(3.1)', math.log(3.1)),
                           ('ln(10.0)', math.log(10)), ('log(100.0)', math.log(100))]:
        assert answer(c, expr) == format(expected, '.12g'), expr
    assert answer(c, 'q:=17') == '17'
    for expr in ('q:=1e-400', 'q:=1e309'):
        assert 'out of range' in answer(c, expr, status=1)
        assert answer(c, 'ans') == '17' and answer(c, 'q') == '17'
    assert float(answer(c, '0e-999')) == 0
    assert answer(c, '1e-309') == '1e-309' and answer(c, 'ans*1e308') == '0.1'
    assert 0 < float(answer(c, '1e-320')) < 1.1e-320
    for expr, text in [('2^1023', '8.98846567431e307'), ('10^308', '1e308'),
                       ('10^(-309)', '1e-309')]:
        for sign in ('', '-'):
            assert answer(c, sign + expr, True) == sign + text
    for expr, undo in [('10^400', 'ans/10^400'), ('10^(-400)', 'ans*10^400')]:
        for sign in ('', '-'):
            assert answer(c, sign + expr) == sign + expr
            assert answer(c, undo) == sign + '1'
            assert 'out of range' in answer(c, sign + expr, True, status=4)
            assert answer(c, 'ans') == sign + '1'
    assert 'too long' in answer(c, '170!', status=5)
    assert answer(c, 'ans/170!') == '1'
    assert answer(c, '1/7', True) == '0.142857142857'
    assert answer(c, 'Digits(6)') == '6' and answer(c, 'scientific_format(1)') == '1'
    begin(c, '1/7')
    c.worker()
    assert take(c) == (0, '1/7', '1.42857e-1')
    assert answer(c, 'ans*7') == '1'
    assert answer(c, '1/7', True) == '1.42857e-1'
    assert answer(c, 'ans*7', True) == '1e0'
    print('PASS SCI, display precision, literal rejection, subnormals, compact powers and Ans')


def benchmark(path):
    print(path, flush=True)
    c, blocks = Calc(path), 0

    def tick(*args):
        nonlocal blocks
        blocks += 1

    c.u.hook_add(UC_HOOK_BLOCK, tick)
    c.u.ctl_flush_tb()
    scratch = SP - 128 - 4096
    c.u.mem_write(scratch, b'\xa5' * 4096)
    for n in (0, 1, -2**31, 2**53 + 3, 2**61, 2**128 - 1, 10**50 + 1,
              10**100 + 3, -10**120, 10**200, 10**307):
        assert convert(c, n) == float(n)
    used = len(c.u.mem_read(scratch, 4096).lstrip(b'\xa5'))
    print('11 mpz_get_d calls', blocks, 'translated blocks, stack bytes touched', used)
    for expr, dec in [('1/7', False), ('1/7', True), ('sum(x^2,x,1,999)', False),
                      ('sum(x^2,x,1,999)', True), ('sum(sin(x),x,1,1000)', True),
                      ('sum(1/x^2,x,1,33)', True), ('sum(sqrt(x),x,1,15)', True),
                      ('sum(x,x,1,1000000)', False), ('2^900', True),
                      ('solve(x^2=2,x)', False), ('solve(x^2=2,x)', True)]:
        blocks = 0
        out = answer(c, expr, dec)
        print('DEC' if dec else 'EXACT', expr, '=>', out, blocks, 'blocks', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline', help='earlier, ABI-compatible ELF; compare costs, not UI strings')
    args = parser.parse_args()
    if args.baseline:
        benchmark(args.baseline)
        benchmark(args.elf)
    rounding(args.elf)
    sums(args.elf)
    display(args.elf)
