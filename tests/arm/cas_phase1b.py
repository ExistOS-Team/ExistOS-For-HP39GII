#!/usr/bin/env python3
"""Linked calculator: exact tangent identities, principal roots, matrix signs,
scaled fsolve and ON/reopen. PYTHONPATH=build/arm-sim python3 -B
tests/arm/cas_phase1b.py candidate.elf baseline.elf
"""
from fractions import Fraction
from math import isclose, pi, sqrt, tan
from pathlib import Path
import sys

from cas_abort_store import observe
from numeric import Calc, answer


def expands(c):
    # Gaussian integer powers, independent of the binomial implementation.
    real, imag = 1, 0
    for n in range(1, 64):
        real, imag = real - 2 * imag, imag + 2 * real
        for s in (-1, 1):
            if n < 2:
                continue
            text = f'subst(texpand(tan({s*n}*x)),tan(x),2)'
            assert Fraction(answer(c, text)) == Fraction(s * imag, real), text
    assert answer(c, 'texpand(tan(64*x))') == 'tan(64*x)'
    assert answer(c, 'texpand(tan(2*x))') == '-2*tan(x)/(tan(x)^2-1)'
    assert answer(c, 'texpand(tan(5*x))') == (
        '(tan(x)^5-10*tan(x)^3+5*tan(x))/(5*tan(x)^4-10*tan(x)^2+1)')
    print('PASS 124 exact Gaussian powers, cap, parity and display', flush=True)


def roots(c):
    def word(n):
        return 'tan(x)' if n == 1 else f'tan({n}*x)'

    total = poles = 0
    for m in range(1, 13):
        for n in range(m + 1, 13):
            for s in (-1, 1):
                q = abs(m + s * n)
                if q > 12:
                    continue
                expected = []
                for i in range(-q, q):
                    r = Fraction(2*i+1, 2*q)
                    if abs(r) >= Fraction(1, 2):
                        continue
                    if (r*m).denominator == 2 or (r*n).denominator == 2:
                        poles += 1
                        continue
                    y = float(r)*pi
                    assert isclose(tan(m*y)*tan(n*y), s, rel_tol=1e-11)
                    expected.append(r)
                eq = f'{word(m)}*{word(n)}={s}'
                for deg in (False, True):
                    terms = [str(180*t) if deg else str(t)+'*pi' for t in expected]
                    text = 'list['+','.join(terms)+']' if terms else '[]'
                    seen = answer(c, f'solve({eq},x)', False, deg)
                    assert seen == text, (eq, deg, seen, text)
                    total += 1
    unchanged = 'list[-5/12*pi,-1/4*pi,-1/12*pi,1/12*pi,1/4*pi,5/12*pi]'
    for eq in ('tan(x)*tan(5*x)=1', '1=tan(5*x)*tan(x)'):
        assert answer(c, f'solve({eq},x)') == unchanged
        assert answer(c, 'op(ans)') == unchanged[5:-1]
    print('PASS', total, 'ordered RAD/DEG answers;', poles, 'excluded poles; op(Ans)', flush=True)


def other(c, baseline):
    a = '[[1/2,1/3],[2/3,7/4]]'
    assert answer(c, 'det('+a+')') == '47/72'
    assert answer(c, 'inv('+a+')') == '[[126/47,-24/47],[-48/47,36/47]]'
    # Giac interpolates det(A-xI) here, not det(xI-A).
    assert answer(c, 'charpoly([[1/2,0,0],[0,1/3,0],[0,0,1/4]])') == (
        'poly1[-1,13/12,-3/8,1/24]')
    assert answer(c, 'charpoly([[1,0,0],[0,2,0],[0,0,3]])') == 'poly1[1,-6,11,-6]'
    for dec in (False, True):
        for box in ('0..2', '[0,2]'):
            for factor in ('1e-40', '-1e-103', '1e-180', '-1e185'):
                text = f'fsolve(({factor})*(x^2-2),x,{box})[0]'
                v = float(answer(c, text, dec))
                assert isclose(v, sqrt(2), rel_tol=5e-12), (text, v)
    # GCC 10 and GCC 14 have different order on the device baseline.
    expr = 'int(x*exp(x),x)'
    assert answer(c, expr) == answer(baseline, expr)
    assert answer(c, 'op(ans)') == answer(baseline, 'op(ans)')
    print('PASS determinant, inverse, two charpoly orientations, 16 scales and term order', flush=True)


def interrupts(path, symbols):
    for expr, fn, hit in [
        ('texpand(tan(15*x))', '10tan_expand', 1),
        ('solve(tan(x)*tan(5*x)=1,x)', 'hp_tan_index', 2),
        ('inv([[1/2,1/3],[2/3,7/4]])', 'Certificate5build', 1),
        ('fsolve(-1e-40*(x^2-2),x,[0,2])', 'BisectionSamples3get', 20),
    ]:
        symbol, = [s for s in symbols if fn in s and not s.startswith('__')]
        state, saved = observe(path, 'q:='+expr, symbol, hit, False)
        assert state[0] == '19' and saved is None, (expr, state, saved)
    print('PASS four in-worker ON cancellations, Ans, persistent q and clean reopen', flush=True)


if __name__ == '__main__':
    path = Path(sys.argv[1])
    calc = Calc(path)
    expands(calc)
    roots(calc)
    other(calc, Calc(Path(sys.argv[2])))
    interrupts(path, calc.sym)
