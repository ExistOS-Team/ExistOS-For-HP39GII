#!/usr/bin/env python3
"""DEC finite sums in the linked ARM926 firmware, including actual Calc keys.

Run: python3 -B tests/arm/dec_sum.py path/to/sys.elf [--baseline old.elf]
Uses the same Unicorn/pyelftools + FatFs model as keypad.py. Block counts are
comparable within a compiler, not clock cycles, wall time or physical I/O.
"""
import argparse
from decimal import Decimal, localcontext
import json
import math

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
from fd import A3, CFG, DEC, H, THIRD, KEYS, FatFs, session, snapshot
from numeric import Calc, begin, take

KEYS.update(LN=35)
MAIN = 'sum(ln(x),x,1,5000)'
EXPECTED = '37591.1435089'
KEYS_LN = 'SH PLUS LN X SH DOWN SH DOWN 1 SH DOWN 5 0 0 0 ENTER '
SUM = '_ZN4giac4_sumERKNS_3genEPKNS_7contextE'


def evaluate(c, expr, dec=True, deg=False):
    begin(c, expr, dec, deg)
    c.worker()
    return take(c)


def match(result, expected, expr):
    code, text, alt = result
    assert not code and not alt, (expr, result)
    actual = float(text)
    assert math.isclose(actual, expected, rel_tol=5.1e-12, abs_tol=1e-18), (
        expr, result, expected)


def keys(path, old=False):
    for natural in (False, True):
        config = {CFG: json.dumps(dict(language=0, calc_pretty=natural)).encode()}
        v = FatFs(config.copy())
        more = '' if old else 'SH ENTER ENTER . .'
        r, m, _ = session(path, DEC + KEYS_LN + '. . ' + more, v)
        assert r == [(MAIN.encode(), 1)] + ([] if old else [(b'ans', 1)]) and m == [1]
        saved = json.loads(v.files['/existos_config.bak'])
        assert saved['calc_pretty'] == natural and saved['calc_approx']
        if old:
            assert b'!\t' + MAIN.encode() + b'\t"sum: list limit' in v.files[H], v.files[H]
            continue
        lines = ('A\t' + MAIN + '\t' + EXPECTED + '\nA\tans\t' + EXPECTED + '\n').encode()
        assert v.files[H] == snapshot(1, lines), v.files[H]
        # Pause during a real multistep stream, not at dispatch. F3 during
        # work must not re-evaluate it; ON keeps the previously saved Ans.
        mixed = KEYS_LN.replace('LN X', 'LN X RIGHT SLASH X')
        k = DEC + THIRD + 'F3 ' + mixed + 'F3 ON F3 . . F3 ON SH ENTER ENTER . . ' + THIRD
        v = FatFs(config.copy())
        r, m, frames = session(path, k, v, hold=3, skip=1, pause_at=('log', 73))
        assert r == [(b'1/3', 1), (b'sum(ln(x)/x,x,1,5000)', 1),
                     (b'ans', 1), (b'1/3', 1)] and m == [1]
        assert len(frames) == 4 and frames[0] == frames[1]
        assert v.files[H] == snapshot(1, A3 + b'A\tans\t0.333333333333\n' + A3)
    print('PASS linear/natural keypad, setting and history,',
          'old limit reproduced' if old else 'live ON/F3, Ans and recovery')


def streams(path):
    c = Calc(path)
    visits = []
    addr = c.sym[SUM] & ~1
    c.u.hook_add(UC_HOOK_CODE, lambda *a: visits.append(1), begin=addr, end=addr)
    c.u.ctl_flush_tb()
    with localcontext() as context:
        context.prec = 66
        logs = sum(Decimal(i).ln() for i in range(1, 5001))
        assert str(+logs).startswith('37591.14350887676656917')
        assert format(logs, '.12g') == EXPECTED
    assert evaluate(c, MAIN) == (0, EXPECTED, '')
    assert evaluate(c, 'sum(ln(x),x,1,1000)') == (0, '5912.12817849', '')
    assert evaluate(c, 'sum(log(k),k,1.0,5e3)') == (0, EXPECTED, '')
    assert evaluate(c, 'sum(ln(1-x),x,-4999,0)') == (0, EXPECTED, '')
    assert evaluate(c, 'x:=3', False)[1] == '3'
    assert evaluate(c, MAIN) == (0, EXPECTED, '')
    assert evaluate(c, 'x', False)[1] == '3'
    assert not visits, 'unexpected generic fallback'
    cases = [
        ('ln(x)', math.log), ('log10(x)', math.log10), ('atan(x)', math.atan),
        ('exp(-x/1000)', lambda x: math.exp(-x/1000)),
        ('exp(-0.001*x)', lambda x: math.exp(-0.001*x)),
        ('1/(x+1)', lambda x: 1/(x+1)), ('1/(x+0.5)', lambda x: 1/(x+.5)),
        ('sqrt(x+1)', lambda x: math.sqrt(x+1)),
        ('(x+1)^2/(x+2)', lambda x: (x+1)**2/(x+2)),
        ('ln(x)/x', lambda x: math.log(x)/x), ('1/(1+x^2)', lambda x: 1/(1+x*x)),
        ('ln(1+1/x)', lambda x: math.log1p(1/x)),
        ('sqrt(x^2+1)', lambda x: math.sqrt(x*x+1)),
        ('abs(x-300)', lambda x: abs(x-300)),
        ('(ln(x)+sqrt(x))/x', lambda x: (math.log(x)+math.sqrt(x))/x),
        ('ln(x)+cos(x)', lambda x: math.log(x)+math.cos(x)),
        ('1/(2+cos(x))', lambda x: 1/(2+math.cos(x))),
        ('sin(x)/x', lambda x: math.sin(x)/x),
    ]
    count = 0
    for body, fn in cases:
        for n in (32, 257, 5000):
            expr = f'sum({body},x,1,{n})'
            expected = math.fsum(fn(i) for i in range(1, n+1))
            match(evaluate(c, expr), expected, expr)
            assert not visits, expr
            count += 1
    for body, fn in [('atan(x)', lambda x: math.degrees(math.atan(x))),
                     ('ln(x)+cos(x)', lambda x: math.log(x)+math.cos(math.radians(x%360)))]:
        expr = f'sum({body},x,1,5000)'
        match(evaluate(c, expr, deg=True), math.fsum(fn(i) for i in range(1, 5001)), expr)
        assert not visits, expr
    for lo, hi in [(1, 10000), (2147478648, 2147483647)]:
        expr = f'sum(ln(1+1/x),x,{lo},{hi})'
        match(evaluate(c, expr), math.log1p((hi-lo+1)/lo), expr)
        assert not visits, expr
    assert evaluate(c, 'Digits(6)', False)[1] == '6'
    assert evaluate(c, 'scientific_format(1)', False)[1] == '1'
    assert evaluate(c, MAIN)[1] == '3.75911e4'
    print('PASS 66-digit anchor, alias/binding,', count, 'streams, DEG, SCI, 10000, INT_MAX')


def guards(path, baseline):
    # Results and forced legacy dispatch matter separately: a matching
    # string alone would miss a changed binding, extra store or hidden pole.
    controls = [
        ('42', False), ('sum(ln(x),x,0,5000)', True), ('ans', False),
        ('sum(1/(x-501),x,1,5000)', True), ('ans', False),
        ('sum(ln(x),x,1,5000,1)', True), ('sum(ln(x),x,1,5000)+1', True),
        ('sum(ln(x),x,1,5000.5)', True), ('sum(ln(x),x,1,2^13)', True),
        ('sum(ln(x),x,5000,1)', True), ('sum(ln(x),x,2,1)', True),
        ('sum(ln(x),x,1,31)', True), ('sum(ln(x),x,1,8)', False), (MAIN, False),
        ('sum(exp(x/10),x,1,5000)', True), ('sum(sqrt(x-3),x,1,5000)', True),
        ('sum(ln(x)-ln(x+1),x,1,5000)', True),
        ('sum(ln(x)+ln(x+1)+ln(x+2),x,1,10000)', True),
        ('sum(atan(x),x,1,10001)', True), ('sum(1/x^2,x,1,5000)', True),
        ('sum(x^2,x,1,5000)', True), ('sum(sin(x),x,1,10001)', True),
        ('sum(sqrt(x),x,1,5000)', True), ('sum(1/x,x,1,5000)', True),
        ('sum(2*x^3-3*x^2+5*x-2,x,1,10000)', False),
        ('q:=0', False), ('sum((q:=q+1)+ln(x),x,1,32)', True), ('q', False),
        ('sum(ln(x)+q,x,1,5000)', True), ('q', False),
        ('complex_mode(1)', False), (MAIN, True),
        ('complex_mode(0)', False), ('assume(x>1)', False), (MAIN, True)]
    # Only these two positive DEC prefixes are allowed to leave _sum. Check
    # their argument ABI, direction, 12-digit values and exact route; the
    # original control must still have traversed _sum. Other guards unchanged.
    fast = {'sum(1/x^2,x,1,5000)': (1, '1.64473408685'),
            'sum(1/x,x,1,5000)': (0, '9.09450885298')}

    def trace(elf, old=False):
        c, visits, results = Calc(elf), [], []
        addr = c.sym[SUM] & ~1
        c.u.hook_add(UC_HOOK_CODE, lambda *a: visits.append(1), begin=addr, end=addr)
        prefixes = []
        if not old:
            pa = c.sym['_ZN4giacL14hpPackedPrefixEjbbRNS_3genE'] & ~1

            def hit(u, *args):
                prefixes.append(tuple(u.reg_read(r) for r in (
                    UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2)))

            c.u.hook_add(UC_HOOK_CODE, hit, begin=pa, end=pa)
        c.u.ctl_flush_tb()
        for expr, dec in controls:
            prefixes.clear()
            visits.clear()
            result = evaluate(c, expr, dec)
            if not old and expr in fast:
                power2, expected = fast[expr]
                assert dec and not visits and prefixes == [(5000, power2, 0)], (expr, visits, prefixes)
                assert result == (0, expected, ''), (expr, result)
            elif expr.startswith('sum('):
                assert not prefixes, (expr, prefixes)
                assert visits, (expr, 'generic path bypassed', result)
            results.append((result, len(visits)))
        return results
    results = trace(path)
    assert 'Pole at 0' in results[1][0][1] and 'Pole at 501' in results[3][0][1]
    assert results[2][0][1] == results[4][0][1] == '42'
    assert results[-1][0][0] == 4
    if baseline:
        for (expr, dec), new, old in zip(controls, results, trace(baseline, old=True)):
            if expr in fast:
                assert new[0] == old[0] and new[1] == 0 and old[1] == 1, (expr, new, old)
                continue
            assert new == old, (expr, new, old)
    print('PASS 2 Q90 prefixes, checked call counts, exponents and signs')
    print('PASS', len(controls), 'domain, budgets, old specializations, EXACT, complex, effects',
          'and baseline equivalence' if baseline else '')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    a = parser.parse_args()
    if a.baseline:
        keys(a.baseline, old=True)
    keys(a.elf)
    streams(a.elf)
    guards(a.elf, a.baseline)
