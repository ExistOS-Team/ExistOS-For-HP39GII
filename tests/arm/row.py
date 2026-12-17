"""Actual APPS → NUM display checks. --baseline: same compiler's opt18 ELF.
Meters count translated ARM blocks, not time or cycles; LCD/keys/FatFs mocked.
"""
import argparse
import hashlib
from table import Meter
from keypad import run
from fatfs import FatFs


class Rows(Meter):
    def __call__(self, c, key, fb):
        super().__call__(c, key, fb)
        if key is None:
            c.u.ctl_flush_tb()


def drive(path, setup, events):
    meter = Rows()
    disk = FatFs()
    seq = (setup+' '+events).split()
    run(path, disk, ' '.join(seq)+' HOME', observe=meter)
    assert seq == [t.key for t in meter.ticks]
    assert not disk.writes
    return meter.ticks[len(setup.split())-1:]


def labels(fb):
    # Recover the glyph masks without reading firmware memory other than
    # the displayed 4bpp pixels. Alternating row backgrounds are not text.
    rows = set()
    for r in range(6):
        y0 = 31 + r*13
        # Single-function table: x is right-aligned up to x=107 (divider at 112).
        pixels = b''.join(fb[y*128+3:y*128+55] for y in range(y0, y0+8))
        rows.add(bytes(int((v >> sh & 15)<8) for v in pixels for sh in (4, 0)))
    return len(rows)


def spacing(path, zeros, old):
    init = 'NUM . SH NUM F1 1 '+'0 '*zeros+'DOWN F1 0 DOT 5 ENTER .'
    x = float(10**zeros)
    t = drive(path, init, 'DOWN UP NUM DOWN UP SH NUM F6 F6 F3')
    assert labels(t[0].pixels) == 6
    assert t[1].samples == [(x+3., 0)]
    assert t[2].samples == [(x, 0)] and t[2].pixels == t[0].pixels
    assert t[3].samples == t[5].samples == [(x, 0)]
    assert t[4].samples == [(x+.5, 0)]
    assert t[3].pixels == t[5].pixels == t[8].pixels != t[4].pixels
    assert t[9].pixels == t[0].pixels and t[10].samples[0] == (0., 0)
    if old:
        o = drive(old, init, 'DOWN UP')
        assert labels(o[0].pixels) == 1
        assert [f.samples for f in o] == [f.samples for f in t[:3]]
        print('x=1e%d, dx=.5, distinct labels 1 -> 6; DOWN+UP:' % zeros,
              sum(f.blocks for f in o[1:]), '->', sum(f.blocks for f in t[1:3]))
    return t


# Real multi-curve fixture: confirm the starter sin(x) in f1 before saving f2.
def curves(path):
    init = ('SYMB ENTER ENTER DOWN X X2 ENTER . DOWN 1 SLASH X ENTER . DOWN SIN X TIMES 2 ENTER . '
            'NUM . . 3 F3')
    t = drive(path, init, 'NUM DOWN F5 F5 3 ENTER . NUM NUM F6 F6')
    assert t[1].samples == [(0., j) for j in range(4)]  # f3 pole
    assert t[2].samples == [(0.5, j) for j in range(4)]
    assert len({f.pixels for f in t[2:5]}) == 3
    assert t[2].pixels == t[5].pixels == t[9].pixels
    assert t[6].samples[0] == (.5, 2)
    assert t[8].samples[:2] == [(.5, 2), (.5, 3)]
    assert t[8].pixels == t[10].pixels and t[6].pixels == t[11].pixels
    return t


def ordinary(path, count, old):
    setup = ('SYMB ENTER ENTER DOWN X X2 ENTER . . ' if count == 2 else '')+'NUM . .'
    keys = ' DOWN'*6+' UP'*12+' DOWN'*6+' F2 F2 F1 F1'
    ticks = drive(path, setup, keys)
    assert ticks[0].pixels == ticks[-1].pixels
    if old:
        o = drive(old, setup, keys)
        for a, b in zip(o, ticks):
            assert a.samples == b.samples and a.pixels[14*128:] == b.pixels[14*128:]
        for s in (slice(1,25), slice(25,None)):
            print(count, 'curves,', len(o[s]), 'steps:',
                  sum(t.blocks for t in o[s]), '->', sum(t.blocks for t in ticks[s]))
    return ticks


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline')
    parser.add_argument('elf')
    args = parser.parse_args()
    ticks = curves(args.elf)
    for power in (9,15):
        ticks += spacing(args.elf, power, args.baseline)
    for n in (1,2):
        ticks += ordinary(args.elf, n, args.baseline)
    h = hashlib.sha256(b''.join(t.pixels for t in ticks))
    print('PASS', len(ticks), 'NUM frames: high offset, row, four curves, Trace, grid', h.hexdigest())
