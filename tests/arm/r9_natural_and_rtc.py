#!/usr/bin/env python3
"""R9 targeted ARM926 verification: OSLoader RTC hardening + Natural Input editing."""
import argparse
import sys
from pathlib import Path

from rtc import Board, GOOD, AUTO, P0, CTRL, STATUS, FORCE, INITIAL, SEC
from rtc_async import start, drive
from fd import KEYS
from natural_equation_review import run

KEYS.update(COMMA=48, ABC=26, POW=49, ALPHA=56)

WATCHDOGEN = 0x10
ALARM_WAKE = 0x80
OFFPOL_R9 = 0x30096
OFFPOL_R8 = 0x30016


def test_rtc(rom: Path, old_rom: Path | None):
    # 1. ALARM_WAKE (bit 7) is cleared at boot and on rtc_prepare_poweroff(1).
    b = start(rom, GOOD | ALARM_WAKE)
    drive(b)
    assert (b.analog & OFFPOL_R9) == 0, hex(b.analog)
    assert (b.get(P0) & OFFPOL_R9) == 0, hex(b.get(P0))

    b = start(rom, GOOD)
    drive(b)
    b.put(P0, GOOD | AUTO | ALARM_WAKE)
    b.analog = GOOD | AUTO | ALARM_WAKE
    prior = len(b.ops())
    b.call('rtc_prepare_poweroff', 1)
    assert (b.analog & OFFPOL_R9) == 0, hex(b.analog)
    assert b.ops()[prior:] == [(P0 + 8, OFFPOL_R9), (CTRL + 4, FORCE)], b.ops()[prior:]

    # 2. WATCHDOGEN is cleared when set, untouched when clear.
    b = start(rom, GOOD)
    drive(b)
    prior = len(b.ops())
    t0 = b.now
    b.call('rtc_prepare_poweroff', 1)
    assert b.now == t0 and b.ops()[prior:] == []

    b.put(CTRL, WATCHDOGEN)
    prior = len(b.ops())
    b.call('rtc_prepare_poweroff', 1)
    assert not (b.get(CTRL) & WATCHDOGEN), hex(b.get(CTRL))
    assert b.ops()[prior:] == [], b.ops()[prior:]  # CTRL+8 handled before ops log

    # 3. Slow master copy (>10 ms) with unsafe P0 clears OFFPOL instead of READ_LATE bypass.
    b = start(rom, GOOD | AUTO | ALARM_WAKE, copy_delay=500000)
    drive(b, n=80)
    assert (b.analog & OFFPOL_R9) == 0, (hex(b.analog), b.ops())
    assert b.swi(0xef30) == GOOD, (hex(b.swi(0xef30)), b.ops())

    # 4. Permanently STALE copy (NEW == 0) still attempts best-effort OFFPOL clear.
    class StaleCopy(Board):
        def write(self, u, access, addr, size, val, data):
            if addr == P0 + 8 and not (self.get(STATUS) & 0xff00):
                self.writes.append((addr, val, self.now))
                self.put(P0, self.get(P0) & ~val)
                self.put(STATUS, self.get(STATUS) | 0x100)
                self.pending = (self.now + 500, P0, self.analog & ~val)
                return
            super().write(u, access, addr, size, val, data)

    b = StaleCopy(rom)
    b.setup(GOOD | AUTO | ALARM_WAKE, 0x10000, master=(GOOD | AUTO | ALARM_WAKE, INITIAL), copy_delay=0)
    b.call('rtc_prepare_poweroff', 1)
    assert b.ops() == [(CTRL + 4, FORCE), (P0 + 8, OFFPOL_R9)], b.ops()
    assert b.analog == GOOD, hex(b.analog)

    # 5. Stuck NEW_REGS still performs 0 writes.
    b = Board(rom)
    b.setup(GOOD | AUTO, 0x100, master=(GOOD | AUTO, INITIAL), copy_delay=0)
    b.call('rtc_prepare_poweroff', 1)
    assert b.ops() == [], b.ops()

    # 6. Healthy boot timing unchanged (no added delay vs R8).
    b_new = start(rom, GOOD)
    drive(b_new)
    if old_rom is not None:
        b_old = start(old_rom, GOOD)
        drive(b_old)
        assert b_new.now <= b_old.now, (b_new.now, b_old.now)
        assert b_new.ops() == b_old.ops(), (b_new.ops(), b_old.ops())
    print('PASS R9 OSLoader RTC: ALARM_WAKE, WATCHDOGEN, slow-copy cleanup, STALE fallback, NEW safety, 0 us healthy overhead')


def test_natural(elf: Path):
    def check(keys: str, want: str, seed: str | None = None, *, submit: bool = True, raw_prefix: str = ''):
        seq = (raw_prefix + ('UP F1 ' if seed is not None else '') + keys + (' ENTER . .' if submit else ''))
        req, hist, _ = run(elf, seq, seed)
        if submit:
            assert req == [want], (seed, keys, req, hist, want)
        else:
            assert req == [], (seed, keys, req, hist)

    # Matrices & lists & sets: commas and empty containers are editable.
    check('SH 5 1 COMMA 2 COMMA 3 COMMA BS 4', '[1,2,34]')
    check('LEFT LEFT BS', '[1,23]', '[1,2,3]')
    check('LEFT LEFT LEFT LEFT BS', '[12,3]', '[1,2,3]')
    check('LEFT BS 2', '[12]', '[1,]')
    check('LEFT BS BS 5', '[[1,2],5]', '[[1,2],[3,4]]')
    check('LEFT BS BS BS 5', '[[1,2]5]', '[[1,2],[3,4]]')
    check('SH LEFT RIGHT RIGHT RIGHT RIGHT BS', '[[12],[3,4]]', '[[1,2],[3,4]]')
    check('SH LEFT ' + 'RIGHT ' * 7 + 'BS', '[[1,2][3,4]]', '[[1,2],[3,4]]')
    check('SH LEFT ' + 'RIGHT ' * 10 + 'BS', 'matrix[[12],[3,4]]', 'matrix[[1,2],[3,4]]')
    check('LEFT LEFT BS', 'list[1,23]', 'list[1,2,3]')
    check('LEFT LEFT BS', '{12}', '{1,2}')
    check('SH 8 BS', '', submit=False)
    check('SH 8 BS 7', '7')
    check('SH 5 BS', '', submit=False)
    check('SH 5 BS 7', '7')

    # Parens, unmatched brackets, and empty calls.
    check('LP BS', '', submit=False)
    check('LP BS 7', '7')
    check('SH LEFT RIGHT BS', '1+2)', '(1+2)')
    check('BS', '1+', '1+]')
    check('BS', '1+', '1+)')
    check('BS', '1+', '1+}')
    check('SH LEFT RIGHT BS', '1,2', '[1,2')
    check('SH LEFT RIGHT BS', '1,2', '{1,2')
    check('SIN 9 BS BS', 'sin')

    # Ordinary functions & templates (round, gcd, lcm, solve, median, indexing).
    check('F2 2 2 SLASH 3 SH DOWN 1 BS BS', 'round(2/3)')
    check('LEFT BS BS', 'round(2/3)', 'round(2/3,1)')
    check('LEFT LEFT BS', 'gcd(128)', 'gcd(12,8)')
    check('LEFT LEFT BS', 'solve(x^2=4x)', 'solve(x^2=4,x)')
    check('SH LEFT RIGHT RIGHT RIGHT RIGHT BS', 'A[01]', 'A[0,1]')
    check('1 COMMA 2 LEFT BS', '12')

    # Non-projected overloads: commas editable & arrows do NOT skip visible 'abs('.
    check('LEFT LEFT LEFT BS', 'abs([12])', 'abs([1,2])')
    check('SH LEFT RIGHT 9', 'a9bs([1,2])', 'abs([1,2])')
    check('SH LEFT RIGHT RIGHT RIGHT RIGHT LEFT 9', 'abs9([1,2])', 'abs([1,2])')
    check('LEFT LEFT BS', 'binomial(np)', 'binomial(n,p)')
    check('LEFT LEFT BS', 'diff(x,xy)', 'diff(x,x,y)')
    check('LEFT LEFT LEFT BS', 'int("ff"16)', 'int("ff",16)')
    check('LEFT LEFT BS', 'root(-83)', 'root(-8,3)')

    # Mixed nesting: visible inner containers editable; outer 2D projected syntax protected.
    check('SH LEFT ' + 'RIGHT ' * 7 + 'BS', '[((1)/(2))((3)/(4))]', '[((1)/(2)),((3)/(4))]')
    check('SH LEFT RIGHT RIGHT RIGHT RIGHT BS', 'int([12],x,0,1)', 'int([1,2],x,0,1)')
    # Projected 2D boundaries remain strictly protected against BS past the field edge.
    for keys, expr in (
        ('LEFT BS BS BS 4 9', 'sqrt(49)'),
        ('LEFT BS BS BS NEG 2', 'abs(-2)'),
        ('LEFT BS BS 2', '((1)/(2))'),
        ('LEFT BS BS 3', '2^(3)'),
        ('LEFT BS BS BS 6 4', 'root(64,3)'),
        ('LEFT BS BS 8', 'logb(8,2)'),
        ('LEFT BS BS 2', 'comb(5,2)'),
        ('LEFT BS BS X', 'sum(x,x,1,3)'),
        ('LEFT BS BS 5', 'diff(5,x,2)'),
        ('LEFT BS BS X', 'limit(x,x,0,1)'),
        ('LEFT BS BS ALPHA 1', 'int([1,2],x,0,1)'),
    ):
        check(keys, expr, expr)

    # Quotes, depth >= 5 raw fallback, and 2-row equations (entered via F5 F4).
    check('LEFT LEFT BS', '"ab"', '"a,b"')
    check('LEFT LEFT LEFT BS', '"1)"', '"(1)"')
    check('SH LEFT ' + 'RIGHT ' * 10 + 'BS', '[[[[[sqrt4)]]]]]', '[[[[[sqrt(4)]]]]]')
    check('X SH DOT 1 F5 F4 3 ALPHA 2 SH DOT 1 COMMA 2 LEFT BS',
          'solve([x=1,y=12],[x,y])')
    check('1 ABC 2 RIGHT SH DOT X F5 F4 3 3 ABC 4 RIGHT SH DOT ALPHA 2 LEFT LEFT LEFT BS BS 4',
          'solve([((1)/(2))=x,((3)/(4))=y],[x,y])')

    # Verify deleting row/comma in a matrix and evaluating the modified list/matrix works.
    req, hist, _ = run(elf, 'UP F1 LEFT BS BS 5 ENTER . .', '[[1,2],[3,4]]')
    assert req == ['[[1,2],5]'] and hist[-1][:2] == ('E', '[[1,2],5]'), (req, hist)
    # Deleting the trailing comma of round(2/3,1) evaluates round(2/3) == 1.
    req, hist, _ = run(elf, 'UP F1 LEFT BS BS ENTER . .', 'round(2/3,1)')
    assert req == ['round(2/3)'] and hist[-1][:3] == ('E', 'round(2/3)', '1'), (req, hist)

    print('PASS R9 Natural Input: matrices, lists, sets, parens, unmatched, functions, overloads, mixed nesting, 2D guards, depth>=5, 2-row equations, quotes')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('rom', type=Path)
    ap.add_argument('sys_elf', type=Path)
    ap.add_argument('--old-rom', type=Path)
    a = ap.parse_args()
    test_rtc(a.rom, a.old_rom)
    test_natural(a.sys_elf)
