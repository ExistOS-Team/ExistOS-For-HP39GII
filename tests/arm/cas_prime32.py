#!/usr/bin/env python3
"""HP39 prime tests: same witnesses, call order, RNG stream, UI cancellation and Ans.
Use with the existing tests/arm modules and Unicorn; --baseline is optional.
"""
import argparse
from math import isqrt
from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R1
from numeric import Calc, begin, take
from fd import H, FatFs, snapshot, session


def is_prime(n):
    return n >= 2 and all(n % k for k in range(2, isqrt(n)+1))


def evaluate(c, expr):
    begin(c, expr)
    c.worker()
    status, text, _ = take(c)
    assert not status, (expr, status, text)
    return text


def trace(path):
    blank = Calc(path)
    draws = [evaluate(blank, 'rand(100000)') for _ in range(3)]
    c = Calc(path)
    witnesses = []
    def probe(u, pc, size, _):
        b = u.reg_read(UC_ARM_REG_R1)
        assert c.read32(b) == 1
        witnesses.append(c.read32(c.read32(b+12)))
    pc = c.sym['mp_prime_miller_rabin'] & ~1
    c.u.hook_add(UC_HOOK_CODE, probe, begin=pc, end=pc)
    c.u.ctl_flush_tb()
    ordered = [n for n in range(2, 108) if is_prime(n)]
    assert len(ordered) == 28
    records = []
    seen = [evaluate(c, 'rand(100000)')]
    for n, rounds in [(1048583,28), (2147483647,28), (25326001,4), (3215031751,0),
                      (4294967291,28), (4294967295,0), (4294967311,28)]:
        witnesses.clear()
        ans = evaluate(c, f'isprime({n})')
        assert ans == str(is_prime(n)).lower(), (n, ans)
        assert witnesses == ordered[:rounds], (n, witnesses)
        records.append((n, ans, witnesses[:]))
        if n == 2147483647:
            seen.append(evaluate(c, 'rand(100000)'))
    for expr in ('nextprime(2147483646)', 'prevprime(2147483648)'):
        witnesses.clear()
        assert evaluate(c, expr) == '2147483647'
        assert witnesses == ordered
    seen.append(evaluate(c, 'rand(100000)'))
    assert seen == draws, (seen, draws)
    print('PASS unchanged RNG stream, exact witness order, 4-base pseudoprime check and 33-bit fallback')
    return records, seen


def cancel(path):
    seed = b'E\tisprime(2147483647)\t0\n'
    v = FatFs({H: snapshot(1, seed)})
    keys = '4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    requests, changes, pause = session(path, keys, v, hold=3, skip=1,
                                       pause_at=('mp_prime_miller_rabin', 8))
    assert requests == [(b'43/47',0), (b'isprime(2147483647)',0), (b'ans',0)] and not changes
    assert len(pause) == 4 and pause[0] == pause[1]
    lines = b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert v.files['/calc_history.bak'] == snapshot(2, seed + lines)
    print('PASS pause at witness 8, F3 ignored, ON, retained 43/47 and history')


def measure(path):
    c = Calc(path)
    blocks = 0
    def count(u, pc, size, _):
        nonlocal blocks
        blocks += 1
    c.u.hook_add(UC_HOOK_BLOCK, count)
    c.u.ctl_flush_tb()
    assert evaluate(c, 'isprime(2147483647)') == 'true'
    return blocks


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    a = parser.parse_args()
    now = trace(a.elf)
    cancel(a.elf)
    if a.baseline:
        assert trace(a.baseline) == now
        print('PASS translated blocks (not wall time)', measure(a.baseline), '->', measure(a.elf))
