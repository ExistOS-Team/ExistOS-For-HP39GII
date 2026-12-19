#!/usr/bin/env python3
"""Linked ARM Calc Auto Solve, normal and intentional original-equation history recall."""
import argparse
import json
from pathlib import Path
from fd import KEYS, session, snapshot, H, CFG, FatFs, frames
from numeric import Calc, answer

KEYS.update(ALPHA=56)
X_EQ = '2 TIMES X PLUS 3 SH DOT 7'
Y = 'ALPHA 2'
XY = 'X PLUS ' + Y
PAIR = XY + ' SH DOT 5 F5 F4 4 X MINUS ' + Y + ' SH DOT 1'
NONLINEAR = 'X X2 PLUS ' + Y + ' X2 SH DOT 5 F5 F4 4 ' + XY + ' SH DOT 3'

def run(path, keys, *, seed=None, enabled=True, **schedule):
    fs = FatFs({CFG: json.dumps({
        'power_save': ' ', 'calc_natural': True, 'calc_auto_solve': enabled, 'calc_alpha_once': True,
    }).encode()})
    if seed is not None:
        fs.files[H] = snapshot(1, ('E\t'+seed+'\t0\n').encode())
    req, _, _ = session(path, keys, fs, **schedule)
    rows = [line.split(b'\t') for line in fs.files.get(H, b'').splitlines()
            if line.startswith((b'E\t', b'A\t', b'X\t'))]
    return [e.decode() for e, _ in req], rows

def test(path):
    direct = Calc(path)
    variants = [
        (X_EQ, 'solve(2*x+3=7,x)', 'list[2]'),
        ('X X2 SH DOT 9', 'solve(x^2=9,x)', 'list[-3,3]'),
        (PAIR, 'solve([x+y=5,x-y=1],[x,y])', 'list[[3,2]]'),
        (NONLINEAR, 'solve([x^2+y^2=5,x+y=3],[x,y])', 'list[[1,2],[2,1]]'),
        ('X SH DOT X', 'solve(x=x,x)', 'list[x]'),
        ('X SH DOT X PLUS 1', 'solve(x=x+1,x)', '[]'),
        ('X X2 PLUS 1 SH DOT 0', 'solve(x^2+1=0,x)', '[]'),
    ]
    for keys, cmd, expected in variants:
        args, saved = run(path, keys+' ENTER . .')
        assert args == [cmd], (keys, args)
        assert answer(direct, cmd) == expected
        assert saved[-1][1:3] == [cmd.encode(), expected.encode()], (keys, saved)
    keys = XY+' SH DOT 5 ENTER DOWN ENTER . .'
    args, saved = run(path, keys)
    assert args == ['solve(x+y=5,y)'] and saved[-1][2] == b'list[-x+5]', (args, saved)
    assert run(path, X_EQ+' F5 F4 DOWN ENTER . .')[0] == ['2*x+3=7']
    assert run(path, X_EQ+' ENTER . .', enabled=False)[0] == ['2*x+3=7']
    assert run(path, '1 PLUS 1 SH DOT 2 ENTER . .')[0] == ['1+1=2']
    assert run(path, 'UP F1 ENTER . .', seed='solve(x^2=4,x)')[0] == ['solve(x^2=4,x)']
    assert run(path, 'UP F1 ENTER . .', seed='x==2')[0] == ['x==2']
    assert run(path, 'UP F1 ENTER . .', seed='[x=1,y=2]')[0] == ['[x=1,y=2]']
    assert run(path, X_EQ+' F5 F4 3 ENTER . .')[0] == []
    assert run(path, X_EQ+' F5 F4 3 BS ENTER . .')[0] == ['solve(2*x+3=7,x)']
    cmd = 'solve([x+y=5,x-y=1],[x,y])'
    assert run(path, 'UP ENTER ENTER . .', seed=cmd)[0] == [cmd]
    assert run(path, 'UP SH F1 BS 2 ENTER . .', seed=cmd)[0] == ['solve([x+y=5,x-y=2],[x,y])']
    assert run(path, X_EQ+' ENTER . . SH ENTER ENTER . .')[1][-1][2] == b'list[2]'
    args, saved = run(path, 'X SH 1 3 ENTER . . '+X_EQ+' ENTER . .')
    assert args == ['x:=3','solve(2*x+3=7,x)'] and saved[-1][1] == b'x:=3', (args,saved)
    args, saved = run(path, 'UP F1 ENTER . . '+X_EQ+' ENTER . .', seed='assume(x>0)')
    assert args == ['assume(x>0)','solve(2*x+3=7,x)'] and saved[-1][1] == b'assume(x>0)', (args,saved)
    args, saved = run(path, '1 ENTER . . '+X_EQ+' ENTER ON . . BS 8 ENTER . .',
                      hold=1, skip=1, pause_at=('_ZN10CalcEngine10runEvalJobEv',1))
    assert args == ['1','solve(2*x+3=7,x)','solve(2*x+3=8,x)'], args
    assert [r[1] for r in saved] == [b'1',b'solve(2*x+3=8,x)'], saved
    assert saved[-1][2] == b'list[5/2]', saved
    assert run(path, X_EQ+' PLOT . .')[0] == []
    long_eq = '1+'*94 + 'x=1'
    assert len(long_eq) == 191
    assert run(path, 'UP F1 ENTER . .', seed=long_eq)[0] == []
    assert run(path, 'UP F1 ENTER . . F5 F4 DOWN ENTER . .', seed=long_eq)[0] == [long_eq]
    print("PASS linked Calc Auto Solve: pairings, exact Ans, original escape, recall, bound and assumed names")

def record(path, image):
    from edition import png
    cells=[]
    for seq in (X_EQ, X_EQ+' ENTER . .', 'X X2 SH DOT 9 ENTER . .',
                XY+' SH DOT 5 ENTER', PAIR+' ENTER . .', NONLINEAR+' ENTER . .'):
        offset = len(frames)
        run(path, seq)
        cells.append(frames[offset+len(seq.split())-1])
    png(image,cells,2,3)

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf',type=Path)
    parser.add_argument('--image', type=Path)
    args = parser.parse_args()
    test(args.elf)
    if args.image:
        record(args.elf,args.image)
