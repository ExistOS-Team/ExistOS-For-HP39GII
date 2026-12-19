"""Linked ARM keypad checks for the Calc Modes toggle (not physical timing)."""
import argparse
import json
from pathlib import Path
from fd import CFG, KEYS, FatFs, session

KEYS.update(ALPHA=56)
OLD = 'SH HOME F2 RIGHT F6'
FAST = 'SH HOME F2 F5 F6'
SELECT_2 = '1 PLUS 2 SH F1 LEFT'
COPY_SELECTED = 'SH LP ON ON SH RP'
LINEAR_DRAFT = '1 PLUS 2 LEFT'
TWO_EQ = 'X PLUS ALPHA 2 SH DOT 5 F5 F4 4 X MINUS ALPHA 2 SH DOT 1'


def check(elf, keys, expected, *, start=False, end=None, writes=None, approx=0):
    raw = json.dumps(dict(language=0, calc_natural=start, calc_pretty=False,
                          calc_alpha_once=True)).encode()
    fs = FatFs({CFG: raw})
    requests, _, _ = session(elf, keys+' ENTER . .', fs)
    assert requests == [(e.encode(), approx) for e in expected], (keys, requests, expected)
    data = [json.loads(fs.files[k]) for k in (CFG, '/existos_config.bak') if k in fs.files]
    latest = max(data, key=lambda s: s.get('generation', 0))
    assert latest.get('calc_natural', False) == (start if end is None else end), (keys, latest)
    assert latest.get('calc_pretty') is False, (keys, latest)
    if writes is not None:
        assert any(s.get('generation', 0) for s in data) == writes, (keys, data)


def run(elf, reproduce_b=False):
    # Control: identical caret position across both layouts on the established picker path.
    check(elf, f'{LINEAR_DRAFT} {OLD} 3 {OLD}', ['1+32'], writes=True)
    # Refused toggle is not destructive and does not persist an edit.
    check(elf, f'1 ABC {OLD} 2 RIGHT PLUS 3', ['((1)/(2))+3'], start=True, writes=False)
    check(elf, f'{TWO_EQ} {OLD}', ['solve([x+y=5,x-y=1],[x,y])'], start=True, writes=False)
    if reproduce_b:
        check(elf, f'{SELECT_2} {OLD} {COPY_SELECTED}', ['1+2'], end=True, writes=True)
        print('REPRO B: selecting only 2 before old Modes loses selection and copies 1+2')
        return

    for toggle in (OLD, FAST):
        for before in (False, True):
            check(elf, f'{SELECT_2} {toggle} {COPY_SELECTED}', ['2'],
                  start=before, end=not before, writes=True)
        check(elf, f'{SELECT_2} {toggle} {toggle} {COPY_SELECTED}', ['2'], writes=True)
        check(elf, f'1 ABC RIGHT PLUS 2 SH F1 LEFT {toggle} {COPY_SELECTED}', ['2'],
              start=True, writes=False)
    check(elf, f'{LINEAR_DRAFT} {FAST} 3 {FAST}', ['1+32'], writes=True)
    check(elf, f'3 ABC 4 {FAST} {FAST}', ['((3)/(4))'], start=True, writes=True)
    # F1 must not leak into the normal CAS function catalog while Modes is open.
    check(elf, f'1 ABC {FAST} 2 RIGHT PLUS 3', ['((1)/(2))+3'], start=True, writes=False)
    check(elf, f'{TWO_EQ} {FAST}', ['solve([x+y=5,x-y=1],[x,y])'], start=True, writes=False)
    # Toggle to Linear, then verify the read-only Auto Solve row is inert.
    check(elf, 'SH HOME F2 F5 DOWN F5 F6 X SH DOT 2', ['x=2'], start=True, end=False, writes=True)
    # In Natural the very same row toggles Auto Solve, not DEC.
    check(elf, 'SH HOME F2 F5 DOWN F5 F6 X SH DOT 2', ['x=2'], end=True, writes=True)
    print('PASS linked Calc Modes: caret, selection, persistence, fallback, independent display, fast picker focus')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('--reproduce-b', action='store_true', help='verify the known selected-copy loss on shipped B')
    a = p.parse_args()
    run(a.elf, a.reproduce_b)
