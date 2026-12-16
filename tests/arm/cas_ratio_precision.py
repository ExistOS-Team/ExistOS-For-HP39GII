#!/usr/bin/env python3
"""Linked ARM regression for scalar, row and DEC integer-ratio conversion.

--baseline is optional and refers to a build BEFORE the integer-ratio
conversion, not to an arbitrary earlier release with the same fix.
"""
import argparse
from decimal import Decimal
from fractions import Fraction
from pathlib import Path

from cas_abort_store import A, B, observe
from cas_harmonic import Calc, LONG, run, value
from fd import FatFs, H, session, snapshot


def rounded(r, digits):
    """Rational half-even, independent of the firmware and host binary float."""
    a, b = abs(r.numerator), r.denominator
    scale = len(str(a)) - len(str(b))
    if a * 10 ** max(-scale, 0) < b * 10 ** max(scale, 0):
        scale -= 1
    scale += 1 - digits
    den = b * 10 ** max(scale, 0)
    whole, rem = divmod(a * 10 ** max(-scale, 0), den)
    if 2 * rem > den or (2 * rem == den and whole & 1):
        whole += 1
    return Decimal(-whole if r < 0 else whole).scaleb(scale)


def thin(path):
    count = 0
    for digits in range(1, 14):
        for sci in (0, 1):
            c = Calc(path)
            value(c, f'Digits({digits})', digits)
            value(c, f'scientific_format({sci})', sci)
            unit = 10 ** (digits - 1)
            for i, m in enumerate((unit, unit + 1, unit + 3, 10 * unit - 1)):
                # Four exact decimal midpoints; include both tie directions
                # and carry across a decade. The solve-list tag must survive.
                for sign in (1, -1):
                    r = Fraction(sign * (2 * m + 1), 2 * unit)
                    target = rounded(r, digits)
                    text = str(r)
                    raw = run(c, text)
                    assert raw[:2] == (0, text) and Decimal(raw[2]) == target, (text, digits, raw)
                    assert run(c, 'ans') == raw
                    direct = run(c, text, True)
                    assert direct[0] == 0 and Decimal(direct[1]) == target, (text, direct)
                    prefix, suffix, cell = (
                        ('[', ',1/2]', '[0]'), ('[[', ',1/2]]', '[0][0]'),
                        ('list[[', ',1/2]]', '[0][0]'))[(i + sci) % 3]
                    grid = prefix + text + suffix
                    row = run(c, grid)
                    assert row[:2] == (0, grid) and row[2].startswith(prefix), row
                    assert Decimal(row[2][len(prefix):].split(',')[0]) == target, row
                    out = run(c, grid, True)
                    assert out[0] == 0 and out[2] == grid, out
                    got = run(c, 'ans' + cell)
                    assert got[0] == 0 and Decimal(got[1]) == target, (grid, got, target)
                    count += 1
    print('PASS', count, 'signed scalar and aggregate midpoints; DEC replay and AUTO/SCI')


def large(path, baseline):
    expr = '(1234567890125*2^1320%s)/(10^12*2^1320+3)'
    c = Calc(path)
    old = Calc(baseline) if baseline else None
    for sign in (1, -1):
        prefix = '-' if sign < 0 else ''
        for step in (1, 7):
            text = prefix + (expr % f'+{step}')
            ratio = Fraction(sign * ((1234567890125 << 1320) + step), (10 ** 12 << 1320) + 3)
            target = str(rounded(ratio, 12))
            if old:
                assert run(old, text) == (5, LONG, '')
                assert run(old, text, True) == (0, prefix + '1.23456789012', '')
            assert run(c, text) == (5, LONG, target)
            assert run(c, 'ans') == (5, LONG, target)
            assert run(c, 'ans', True) == (0, target, '')
            assert run(c, text, True) == (0, target, '')
    print('PASS opposite sides of an unresolved high-limb boundary; code 5 and Ans')


def arithmetic(path, old=False):
    c = Calc(path)
    for a, b, residual in [(1, 3, '-3.5527136788e-15'), (2, 3, '-7.1054273576e-15'),
                           (1, 10, '-3.5527136788e-15')]:
        for prefix, suffix, index in [('', '', ''), ('[[', ',0],[2,1/2]]', '[0][0]')]:
            assert run(c, f'{prefix}{a}/{b}{suffix}', True)[0] == 0
            got = run(c, f'{b}*ans{index}-{a}', True)
            assert got[:2] == (0, residual if old else '0.0'), (a, b, index, got)
    print('PASS', 'legacy' if old else 'current', 'DEC scalar and matrix residuals')


def keypad(path, old=False):
    expr = b'solve([20*x-23=0,3*y-1=0],[x,y])'
    seed = b'E\t' + expr + b'\t0\nE\tDigits(2)\t0\n'
    exact = b'list[[23/20,1/3]]'
    approx = b'list[[1.1,0.33]]' if old else b'list[[1.2,0.33]]'
    for times in (1, 2, 3):
        vol = FatFs({H: snapshot(1, seed)})
        keys = 'UP F1 ENTER . . UP UP UP F1 ENTER . . ' + 'F3 ' * times + 'UP F2 ENTER . .'
        commands, changes, _ = session(path, keys, vol)
        result = approx if times & 1 else exact
        assert commands == [(b'Digits(2)', 0), (expr, 0), (result, 0)] and not changes
        body = seed + b'E\tDigits(2)\t2\nE\t' + expr + b'\t' + exact + b'\n'
        body += b'E\t' + result + b'\t' + result.replace(b',0.', b',.') + b'\n'
        assert vol.files == {H: snapshot(1, seed), '/calc_history.bak': snapshot(2, body)}
    print('PASS', 'legacy' if old else 'current', 'solve -> live F3 x1/2/3 -> copy and history')


def retained(path):
    vol = FatFs({})
    c = Calc(path, volume=vol)
    value(c, 'Digits(2)', 2)
    slots = {}
    for name, rhs in [('q', '[23/20,1/3]'), ('w', 'q'), ('M1', '[[23/20,1/3]]'), ('L1', 'q')]:
        text = '[[23/20,1/3]]' if name == 'M1' else '[23/20,1/3]'
        index = '[0][0]' if name == 'M1' else '[0]'
        decimal = run(c, name + ':=' + rhs, True)
        assert decimal[0] == 0 and decimal[2] == text
        assert run(c, 'ans' + index) == (0, '1.2', '')
        slots[name] = text
    data = ''.join(k + '\t' + slots[k] + '\n' for k in sorted(slots)).encode()
    assert c.shutdown() == data
    fresh = Calc(path, volume=FatFs(vol.files))
    for name, text in slots.items():
        assert run(fresh, name)[:2] == (0, text)
    print('PASS exact q, alias w, M1/L1, DEC Ans and FatFs reopen')


def cancel(path):
    c = Calc(path)
    cell, = [s for s in c.sym if '9RatioCell3get' in s and not s.startswith('__')]
    select, = [s for s in c.sym if s.startswith('_ZN17calc_ratio_direct6selectI')]
    for dec in (False, True):
        for name, hit in ((cell, 1), (cell, 20), (cell, 64), (select, 1)):
            state, saved = observe(path, 'makemat(23/20,8,8)', name, hit, dec)
            assert state == ('19', str(B), '[1,2,3]', '[[1,2],[3,4]]', str(A), 'u')
            assert saved is None
    print('PASS real ON, first to last matrix cell, prior 43/47 and no binding writes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path)
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    if args.baseline:
        arithmetic(args.baseline, True)
        keypad(args.baseline, True)
    arithmetic(args.elf)
    keypad(args.elf)
    large(args.elf, args.baseline)
    retained(args.elf)
    cancel(args.elf)
    thin(args.elf)
