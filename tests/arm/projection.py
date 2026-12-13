"""HP 39gII ARM926 PLOT, APPS entry, and non-graph controls.
--baseline points at the same compiler's opt32. Compare every frame and
LCD area. Translated blocks do not estimate NAND, bus or device latency.
"""
import argparse
import hashlib
from math import factorial
from editor import replay
from selection import EXPLICIT, MIXED, measure, total


def plot(path, old, frames):
    # F1 twice redraws the same canvas without recompiling or resampling.
    # Zoom and moving the window include calculation and drawing.
    workloads = [
        ('sin', 'PLOT . .', 'F1 F1 PLUS MINUS RIGHT LEFT 0 5 RIGHT LEFT 5', 1.4),
        ('four', EXPLICIT, 'F1 F1 PLUS MINUS 3 F1 RIGHT LEFT F1 0 NUM F6', 1.9),
        ('implicit+sin', MIXED, 'F1 F1 2 DOWN UP 1 0 RIGHT LEFT', 1.1),
        ('clipped', 'SYMB DOWN X TIMES 1 0 0 ENTER . PLOT . . 2',
         'F1 F1 PLUS MINUS 6 0 ENTER F4 F4', 1.25),
        ('domain', 'SYMB DOWN SH X2 X RIGHT ENTER . PLOT . . 2',
         'F1 F1 PLUS MINUS 0 LEFT RIGHT', 1.25),
    ]
    for name, setup, events, target in workloads:
        now = measure(path, setup, events)
        assert now[0].frame == now[2].frame != now[1].frame
        if name == 'domain':
            assert now[-3].frame == now[-1].frame != now[-2].frame  # 0, sqrt hole, 0
        frames.extend(tick.frame for tick in now)
        if not old:
            continue
        prev = measure(old, setup, events)
        assert [(t.frame, t.area) for t in prev] == [(t.frame, t.area) for t in now], name
        a, b = total(prev[1:3]), total(now[1:3])
        print(name, 'two redraws', a[0], '->', b[0], 'blocks;', b[1], 'px', flush=True)
        assert b[0]*target < a[0] and a[1] == b[1]
        if now[3].key == 'PLUS':
            za, zb = total(prev[3:5]), total(now[3:5])
            print(name, 'zoom pair', za[0], '->', zb[0])
            assert zb[0] < za[0]
        if name == 'four':
            a, b = total(prev[1:]), total(now[1:])
            print('four complete', len(now)-1, 'events:', a[0], '->', b[0])
            assert b[0] < a[0]


def controls(path, old, frames):
    payload = ('E\t125!\t'+str(factorial(125))+'\n').encode()
    for name, seq, saved in [
            ('editing', '. LP 1 PLUS 2 RP TIMES 3 SLASH 4 PLUS 5 X2 LEFT LEFT BS 3 RIGHT '
                        'SH LEFT SH RIGHT ON SYMB DOWN SIN X RIGHT PLUS COS X', None),
            ('history', 'UP'+' RIGHT'*6+' LEFT'*6+' F6', payload),
            ('NUM', 'NUM . .'+' DOWN'*8+' UP'*8+' NUM DOWN UP F6', None)]:
        now, data = replay(path, seq, saved=saved)
        frames.extend(t.frame for t in now)
        if not old:
            continue
        prev, prior = replay(old, seq, saved=saved)
        assert data == prior
        assert [(t.frame, t.pixels) for t in prev] == [(t.frame, t.pixels) for t in now]
        a, b = [sum(t.work for t in run[1:]) for run in (prev, now)]
        print(name, len(now)-1, 'events', a, '->', b, 'blocks', flush=True)
        assert b < a*1.03


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf')
    p.add_argument('--baseline')
    a = p.parse_args()
    frames = []
    plot(a.elf, a.baseline, frames)
    controls(a.elf, a.baseline, frames)
    print('PASS projection', len(frames), 'frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])
