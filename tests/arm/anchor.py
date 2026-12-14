"""Real APPS → PLOT arrows, viewport, curve, header, slope and NUM.
Optional --baseline = opt31 ELF built by the same compiler. Translated
blocks and submitted LCD areas are proxies, not hardware cycle counts.
"""
import argparse
import hashlib
import struct
from row import drive
from slope import drive as header, GIAC
from selection import EXPLICIT, MIXED, measure, total


def at(t, i, x, slot=0):
    point, fn = t[i].samples[0]
    # Pixel proximity is not enough: the exact off-column input must survive.
    assert fn == slot and struct.pack('<d', point) == struct.pack('<d', x), (i, point, x, fn)


def walk(path, old):
    step = 13/255
    t = drive(path, EXPLICIT,
              '0 RIGHT LEFT 2 RIGHT 1 LEFT SH RIGHT SH LEFT PLUS MINUS NUM F6 '
              '2 6 0 DOT 1 2 3 ENTER RIGHT LEFT NUM ENTER RIGHT 1 LEFT 2 NUM')
    for i in (1, 3, 7, 11, 12, 13, 14, 15):
        at(t, i, 0.)
    for i in (2, 5, 6):
        at(t, i, step, int(i==5))
    at(t, 9, 10*step)
    assert t[1].pixels == t[3].pixels == t[7].pixels == t[11].pixels
    for i in (23, 25, 26, 27, 30, 31, 32):
        at(t, i, .123, int(i!=30))
    assert t[23].pixels == t[25].pixels == t[27].pixels == t[31].pixels
    assert t[24].samples == t[28].samples
    assert t[24].samples[0][0] == t[29].samples[0][0] > .123
    if old:
        before = drive(old, 'PLOT . . MATH 6 0 ENTER', 'RIGHT LEFT PLUS MINUS NUM')
        at(before, 0, 0.)
        assert before[2].samples[0][0] != 0. and before[-1].samples[0][0] != 0.
        print('left/right and zoom→NUM after Jump 0:',
              before[2].samples[0][0], before[-1].samples[0][0], '→ 0 0')
    return [f.pixels for f in t]


def viewport(path, old):
    start = 'PLOT . . MATH 6 5 ENTER'
    keys = 'F1 PLUS F1 NUM F6'
    if old:
        previous = drive(old, start, keys)
        at(previous, 3, 5.)  # stale point beyond xmax=4.225
    t = drive(path, start, keys+' 0 6 0 DOT 1 2 3 ENTER F6 PLOT NUM')
    half = 6.5*.65
    x = -half+(226/255)*(2*half)
    for i in (3, 4, 5):
        at(t, i, x)
    at(t, 6, 0.)
    at(t, 13, .123)
    x = -half+(131/255)*(2*half)
    for i in (15, 16):
        at(t, i, x)
    u = drive(path, 'PLOT . .', '6 1 0 ENTER RIGHT LEFT NUM F6 F1 0 NUM')
    for i in (4, 6, 7, 8):
        at(u, i, 10.)
    for i in (10, 11):
        at(u, i, 0.)  # Pan → Trace, outside the previous window
    return [f.pixels for f in t+u]


def values(path):
    m = header(path, EXPLICIT, '2 0 5 RIGHT LEFT 5 3 RIGHT LEFT')
    assert len(m.events) == 3
    for (_, (op, ok, abort, x, y, d)), target in zip(m.events, (0., 13/255, 0.)):
        assert (op, ok, abort, x, y, d) == (4, 1, 0, target, target*target, 2*target)
    assert m.info[-3][1] == m.info[-1][1] == b'f3 x=0 y=undef'
    assert m.info[-2][1].endswith(b'y=19.62')
    implicit = header(path, MIXED, '2 0 RIGHT LEFT 5 1 5')
    assert implicit.info[-6][1] == implicit.info[-4][1] == b'f2 x=0 y~1'
    assert implicit.info[-3][1].endswith(b"f'=undef")
    assert implicit.info[-1][1] == b'f1 x=0 y=0'
    slow = header(path, 'SYMB DOWN '+GIAC+' ENTER . PLOT . . 2',
                  '6 0 DOT 2 5 ENTER RIGHT LEFT 5 5')
    assert slow.calls == 0 and b'y~' in slow.info[-1][1]
    assert slow.info[-5][1] == slow.info[-3][1] == slow.info[-1][1]
    return [f[-1] for f in m.ticks+implicit.ticks+slow.ticks]


def workflow(path, old):
    frames = []
    for label, new_keys, old_keys, speed in [
            ('Origin', '0', 'MATH 6 0 ENTER', 10),
            ('Jump 1', '6 1 ENTER', 'MATH 6 1 ENTER', 1.5),
            ('Regular walk', 'RIGHT LEFT '*8, 'RIGHT LEFT '*8, .94)]:
        now = measure(path, EXPLICIT, new_keys)[1:]
        frames.extend(f.frame for f in now)
        if not old:
            continue
        prev = measure(old, EXPLICIT, old_keys)[1:]
        assert prev[-1].frame == now[-1].frame
        if label == 'Jump 1':
            assert [f.frame for f in now] == [f.frame for f in prev[1:]]
        if new_keys == old_keys:
            assert [f.frame for f in now] == [f.frame for f in prev]
        a, b = total(prev), total(now)
        print(label, '(keys, blocks, pixels)', (len(prev), *a), '→', (len(now), *b))
        assert b[0]*speed < a[0] and b[1] <= a[1]
    return frames


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf')
    p.add_argument('--baseline')
    a = p.parse_args()
    frames = (walk(a.elf, a.baseline)+viewport(a.elf, a.baseline)+
              values(a.elf)+workflow(a.elf, a.baseline))
    print('PASS Trace anchors, slopes, pan, NUM, overlays:', len(frames),
          'frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])
