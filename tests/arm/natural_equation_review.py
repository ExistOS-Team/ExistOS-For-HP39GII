#!/usr/bin/env python3
"""Test natural Eq domain guard, original/session recovery, and non-committing keys."""
import argparse
import json
from pathlib import Path
from fd import CFG, H, FatFs, frames, session, snapshot
from natural_equation import XY

OPTIONS = {'power_save': ' ', 'calc_natural': True, 'calc_auto_solve': True,
           'calc_alpha_once': True}
POLE = '(x-1)/(x-1)=x'
GUARDED = (POLE, '0/x=x', 'sqrt(x)^2=-1', 'exp(ln(x))=-1', 'sin(x)=0',
           'x^(-2)=1', 'x^0=1', 'x^0.5=2', 'x^(1/2)=2', 'x/1e-999999=1')
SAFE = (
    ('x^(2)=9', 'list[-3,3]'),
    ('x/(-2)=1', 'list[-2]'),
    ('x/2e-3=2', 'list[0.004]'),
    ('x*(-2)=6', 'list[-3]'),
    ('abs(x)=1', 'list[-1,1]'),
)

def run(elf, keys, seed=None, result='0'):
    fs = FatFs({CFG: json.dumps(OPTIONS).encode()})
    if seed is not None:
        fs.files[H] = snapshot(1, f'E\t{seed}\t{result}\n'.encode())
    start = len(frames)
    requests, _, _ = session(elf, keys, fs)
    raw = [fs.files.get(path, b'') for path in
           (H, '/calc_history.bak', '/history5.txt', '/history5.bak')]
    def generation(s):
        return int(s[:s.index(b'\n')].split()[1],16) if s.startswith(b'#Calc1 ') else 0
    active = max(raw, key=generation)
    history = [tuple(s.decode().split('\t')[:3]) for s in active.splitlines()
               if s.startswith((b'E\t', b'A\t', b'!\t'))]
    return [b.decode() for b, _ in requests], history, frames[start:]

def observe_b(elf):
    for text in GUARDED:
        req, hist, _ = run(elf, 'UP F1 ENTER . .', text)
        print('B', text, req, hist[-1] if hist else None)
    expr = XY + ' SH DOT 5'
    req, _, _ = run(elf, expr + ' ENTER SH ENTER . .')
    assert req == ['solve(x+y=5,x)'], req

def verify(elf):
    for text in GUARDED:
        req, hist, _ = run(elf, 'UP F1 ENTER ENTER . .', text)
        assert not req and hist == [('E', text, '0')], (text, req, hist)
    for text, answer in SAFE:
        req, history, _ = run(elf, 'UP F1 ENTER . .', text)
        command = f'solve({text},x)'
        assert req == [command] and history[-1][1] == command, (text, req, history)
        actual = history[-1][2]
        if text == 'x/2e-3=2':
            assert actual in ('list[.4e-2]', 'list[0.004]', 'list[1/250]'), actual
        else:
            assert actual == answer, (text, actual)
    req, _, _ = run(elf,'UP F1 ENTER F5 F4 ENTER . .',POLE)
    assert req == [POLE], req
    command = f'solve({POLE},x)'
    req, has_ans, _ = run(elf, 'UP F1 ENTER . . SH ENTER ENTER . .', command)
    assert req == [command, 'ans'], req
    assert has_ans[-1][2] == has_ans[-2][2] == 'list[1]', has_ans
    req, hist, _ = run(elf, 'UP SH F1 ENTER ENTER . .', command, 'list[1]')
    assert not req and hist == [('E', command, 'list[1]')], (req, hist)
    expr = XY + ' SH DOT 5'
    # Shift must not silently disable the confirmation keys.
    for confirm in ('SH ENTER','SH F5','1'):
        req, _, _ = run(elf, expr + ' ENTER '+confirm+' . .')
        assert req==['solve(x+y=5,x)'], req
    for back in ('ON', 'F6'):
        req, hist, _ = run(elf, expr + f' ENTER {back} BS 6 ENTER DOWN ENTER . .')
        assert req == ['solve(x+y=6,y)'] and hist[-1][2] == 'list[-x+6]', (req,hist)
    req, hist, _ = run(elf, expr + ' ENTER DOWN DOWN ENTER . .')
    assert req == ['x+y=5'] and hist[-1][2] == 'x+y=5', (req,hist)
    req, hist, _ = run(elf, 'UP F1 ENTER DOWN ENTER . .', 'a*x+b=0')
    assert req == ['solve(a*x+b=0,x)'] and hist[-1][2] == 'list[-b/a]', (req,hist)
    print('PASS domain guard, literal allowlist, explicit unchanged Ans, Eq editor recall, Shift+Enter, ON/F6')

if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('--observe-b', action='store_true')
    p.add_argument('--picture', type=Path, help='compare old/new render of a seeded prior explicit result')
    p.add_argument('--old-elf', type=Path)
    a = p.parse_args()
    (observe_b if a.observe_b else verify)(a.elf)
    if a.picture:
        assert a.old_elf
        from edition import png
        key = '.'
        cmd = f'solve({POLE},x)'
        old = run(a.old_elf, key, cmd, 'list[1]')[2][0]
        new = run(a.elf, key, cmd, 'list[1]')[2][0]
        assert old != new
        png(a.picture, [old,new], 2, 2)
