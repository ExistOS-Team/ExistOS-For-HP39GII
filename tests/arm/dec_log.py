#!/usr/bin/env python3
"""Linked DEC positive affine logarithms: accuracy, gates, cancellation and work."""
import argparse
from decimal import Decimal as D, localcontext
import math
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from dec_sum import Calc, MAIN, KEYS_LN, SUM, evaluate
from fd import DEC, THIRD, H, A3, FatFs, session, snapshot

# MPFR, 320 binary bits: n*log(d) + lngamma(a/d+n) - lngamma(a/d),
# a=min(k*lo+c,k*hi+c)>0, d=abs(k). Divide by log(10) for log10.
# Truncated here after at least 24 digits, far from each tested half-cell.
REFERENCES = [
    ('ln(x),x,1,256', '1167.2572785628802132633774'),
    ('ln(x),x,1,5000', '37591.143508876766569173220'),
    ('log10(x),x,1,5000', '16325.626194338423308006045'),
    ('ln(2*x+1),x,1,5000', '41061.258865504836855170055'),
    ('ln(2*x-1),x,1,5000', '41052.048425137860339125648'),
    ('ln(8191*x+1),x,1,10000', '172216.84172688010857274881'),
    ('ln(2147483647-x),x,0,4999', '107437.80716485675952500463'),
    ('ln(x),x,2147483392,2147483647', '5500.8160096053316583725862'),
    ('ln(x),x,1,10001', '82118.138277181329971429437'),
    ('ln(x),x,1,1000000', '12815518.384658169624251075'),
    ('ln(2*x+1),x,1,1000000', '13508672.593756006550925582'),
    ('ln(x),x,1,1000000000', '19723265848.226982607923134'),
    ('ln(x),x,1,2147483647', '43996705655.378524342746323'),
    ('log10(x),x,1,2147483647', '19107526488.052485881828292'),
    ('ln(-x),x,-2147483647,-1', '43996705655.378524342746323'),
]
RATIO = '_ZN10hp_log_sum8logRatioEdd'


def compare(path):
    c, calls = Calc(path), []

    def watch(u, pc, size, name):
        calls.append(name)

    for name in (RATIO, 'log', 'log10', 'log1p', SUM):
        a = c.sym[name] & ~1
        c.u.hook_add(UC_HOOK_CODE, watch, name, begin=a, end=a)
    c.u.ctl_flush_tb()
    for digits in (12, 13, 6, 9):
        assert evaluate(c, f'Digits({digits})', False)[1] == str(digits)
        for args, reference in REFERENCES:
            calls.clear()
            code, text, alt = evaluate(c, f'sum({args})')
            ref = D(reference)
            expected = ref.quantize(D(1).scaleb(ref.adjusted()+1-digits))
            assert code == 0 and D(text) == expected and not alt, (args, digits, text, expected)
            assert set(calls) == {RATIO} and len(calls) <= 16, (args, len(calls), set(calls))
    assert evaluate(c, 'Digits(12)', False)[1] == '12'
    for a in (268, 10023):
        # The enclosure straddles a rounding boundary. Under the stream
        # cap use v2; above the cap do not start an unbounded loop.
        calls.clear()
        out = evaluate(c, f'sum(ln(x),x,1,{a})')
        assert RATIO in calls, (a, out)
        if a == 268:
            assert calls.count('log') >= a and out == (0, '1234.09925375', '')
        else:
            assert SUM in calls and out[0] == 4 and 'list limit' in out[1]
    for expr in ('sum(ln(x),x,0,5000)', 'sum(ln(5000-x),x,1,5000)',
                 'sum(ln(x)-ln(x+1),x,1,5000)'):
        assert evaluate(c, '7', False)[1] == '7'
        calls.clear()
        code, text, _ = evaluate(c, expr)
        assert code == 4 and SUM in calls and RATIO not in calls, (expr, text)
        assert evaluate(c, 'ans', False)[1] == '7'
    # A 5000-term, extremely small telescoping sum is not an integer
    # affine progression. Check the distinct, stable log1p stream.
    calls.clear()
    expr = 'sum(ln(1+1/x),x,2147478648,2147483647)'
    out = evaluate(c, expr)
    with localcontext() as ctx:
        ctx.prec = 72
        truth = (D(2147483648) / D(2147478648)).ln()
        assert D(out[1]) == truth.quantize(D('1e-17')), (out, truth)
    assert 'log1p' in calls and RATIO not in calls
    print('PASS', len(REFERENCES)*4, 'MPFR display checks, uncertain rounding, '
          'poles, cancellation, tiny log1p, 32-bit endpoints')


def cancel(path):
    v = FatFs()
    keys = DEC + THIRD + 'F3 ' + KEYS_LN + 'F3 ON F3 . . F3 ON SH ENTER ENTER . . ' + THIRD
    r, m, frames = session(path, keys, v, hold=3, skip=1, pause_at=(RATIO, 2))
    assert r == [(b'1/3', 1), (MAIN.encode(), 1), (b'ans', 1), (b'1/3', 1)] and m == [1]
    assert len(frames) == 4 and frames[0] == frames[1]
    assert v.files[H] == snapshot(1, A3 + b'A\tans\t0.333333333333\n' + A3)
    print('PASS ON during analytic kernel; no partial history or lost Ans')


def benchmark(path):
    c = Calc(path)
    blocks = 0

    def tick(*unused):
        nonlocal blocks
        blocks += 1

    c.u.hook_add(UC_HOOK_BLOCK, tick)
    c.u.ctl_flush_tb()
    costs = []
    for idx in (0, 1, 2, 3, 5, 6, 7):
        args, ref = REFERENCES[idx]
        blocks = 0
        status, text, _ = evaluate(c, f'sum({args})')
        assert status == 0 and math.isclose(float(text), float(ref), rel_tol=5.1e-12)
        costs.append(blocks)
    return costs


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--stream', help='v2 pure stream ELF, same toolchain')
    a = parser.parse_args()
    compare(a.elf)
    cancel(a.elf)
    if a.stream:
        old, new = benchmark(a.stream), benchmark(a.elf)
        assert all(now < then for now, then in zip(new, old)), (old, new)
        print('PASS translated blocks v2->v3', list(zip(old, new)))
