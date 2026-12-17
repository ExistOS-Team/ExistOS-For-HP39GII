#!/usr/bin/env python3
"""Linked Calc ordinary range-product arithmetic and mixed cold/warm counts.

PYTHONPATH=build/arm-sim:tests/arm:tools python3 -B tests/arm/cas_release.py candidate.elf [baseline.elf]
"""
import argparse
from math import factorial, perm
from pathlib import Path

from cas_abort_store import observe
from cas_combinations import exact, stores
from numeric import Calc, begin, take
from unicorn import UC_HOOK_CODE
from vrom_workflow import Counter

P = 1000000007
CASES = [
    ('64!', factorial(64)), ('63!', factorial(63)), ('254!', factorial(254)),
    ('perm(200,64)', perm(200,64)), ('perm(200,63)', perm(200,63)),
    ('perm(254,254)', factorial(254)), ('Gamma(161)', factorial(160)),
    ('perm(250,0)', 1), ('1!', 1), ('0!', 1), ('perm(61,64)', 0),
    ('perm(500,65)', perm(500,65)), ('perm(1000000,64)', perm(1000000,64)),
    ('perm(67108863,64)', perm(67108863,64)),
]
HOT = [(f'irem({expr},{P})', False) for expr, _ in CASES if expr in
       ('64!', '254!', 'perm(200,64)', 'perm(254,254)', 'Gamma(161)', 'perm(500,65)')]
MIX = [
    ('(7/31+11/29)/(5/13)', False), ('rref([[12,3,5],[7,11,1],[9,2,0]])', False),
    ('sum(ln(x)/x,x,1,100)', True), ('solve(x^3-4*x,x)', False),
    ('limit(sin(2*x)/x,x,0)', False), ('int(x*cos(x),x)', False),
    ('fsolve(x^3-3*x-1,x,[1,3])', True), ('comb(600,300)', False),
]


def gate(elf):
    c = Calc(elf)
    for expr, n in CASES:
        exact(c, f'irem({expr},{P})', n % P)
        # Use the actual displayed integer or reconstruct all of Ans.
        exact(c, expr, n)
    del c
    stores(elf)  # limit errors must still retain Ans and assignments
    # Abort inside the limb loop, well after the worker has parsed the input.
    state, saved = observe(elf, 'q:=254!', 'mp_mul_d', 27, False)
    assert state[0] == '19' and saved is None, (state, saved)
    print('PASS', len(CASES), 'exact results/moduli, boundaries, stores/Ans and cancellation', flush=True)


def counts(elf, rows):
    allrows = []
    for expr, dec in rows:
        c = Calc(elf)
        meter = Counter(c)
        insn = [0]
        def count(*_):
            insn[0] += 1
        c.u.hook_add(UC_HOOK_CODE, count, begin=0x100000, end=0x4fffff)
        c.u.ctl_flush_tb()
        def run():
            prev = meter.marker()
            insn[0] = 0
            begin(c, expr, dec)
            c.worker()
            result = take(c)
            return result, (insn[0], *meter.since(prev))
        first, a = run()
        repeat, b = run()
        assert first == repeat, (expr, first, repeat)
        allrows.append((first, a, b))
    return allrows


def main():
    p = argparse.ArgumentParser()
    p.add_argument('elf', type=Path)
    p.add_argument('baseline', type=Path, nargs='?')
    args = p.parse_args()
    gate(args.elf)
    if not args.baseline:
        return
    for name, rows in [('range',HOT), ('mixed control',MIX)]:
        old, new = counts(args.baseline, rows), counts(args.elf, rows)
        def total(data, i):
            return tuple(map(sum, zip(*(r[i] for r in data))))
        print(name, 'instructions, reads, faults, blocks')
        for (expr, _), (a, ac, aw), (b, bc, bw) in zip(rows, old, new):
            assert a == b, (expr, a, b)
            print(expr, 'cold',ac, '->',bc, 'warm',aw,'->',bw)
        print(name,'TOTAL cold',total(old,1),'->',total(new,1),
              'warm',total(old,2),'->',total(new,2),flush=True)

if __name__ == '__main__':
    main()
