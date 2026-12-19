"""Run the actual desktop APPS → SYMB → PLOT → NUM path on ARM926.
Optional --baseline is the previous firmware of the same compiler. Report
translated blocks for whole key frames, not cycles, wall time or LCD latency.
"""
import argparse
import hashlib
import struct
from collections import namedtuple
from unicorn import UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP
from keypad import run
from fatfs import FatFs


Tick = namedtuple('Tick', 'key blocks samples pixels')


class Meter:
    def __init__(self):
        self.blocks = 0
        self.samples = []
        self.ticks = []

    def __call__(self, c, key, fb):
        if key is None:
            target = c.sym['_ZNK10CalcEngine17evalPlotPointFastEdbPdi'] & ~1

            def block(uc, addr, size, data):
                self.blocks += 1
                if addr == target:
                    # Soft-float AAPCS: this, padding, x in R2:R3; slot at SP+8.
                    bits = struct.pack('<2I', uc.reg_read(UC_ARM_REG_R2), uc.reg_read(UC_ARM_REG_R3))
                    x, = struct.unpack('<d', bits)
                    slot = c.read32(uc.reg_read(UC_ARM_REG_SP)+8)
                    self.samples.append((x, slot))

            c.u.hook_add(UC_HOOK_BLOCK, block)
            return
        self.ticks.append(Tick(key, self.blocks, self.samples, bytes(c.u.mem_read(fb, 128*127))))
        self.samples = []
        self.blocks = 0


def probe(path, keys):
    meter = Meter()
    run(path, FatFs(), keys+' HOME', observe=meter)
    assert [t.key for t in meter.ticks] == keys.split()
    return meter.ticks


# Real multi-curve fixture: confirm the starter sin(x) in f1 before saving f2.
def scroll(path, cols, baseline):
    init = ('SYMB ENTER ENTER DOWN X X2 ENTER . . ' if cols == 2 else '') + 'NUM . .'
    move = ' DOWN'*8+' UP'*16+' DOWN'*8
    frames = probe(path, init+move+' F2 F1 SH VIEWS F6')
    n = len(init.split())
    assert frames[n-2].pixels == frames[n-1].pixels
    ticks = frames[n:n+32]
    cells = blocks = pos = 0
    for t in ticks:
        pos += 1 if t.key == 'DOWN' else -1
        rows = range(6) if baseline else [5 if t.key == 'DOWN' else 0]
        assert t.samples == [((pos+r)*.5, fn) for r in rows for fn in range(cols)], t.samples
        cells += len(t.samples)
        blocks += t.blocks
    pages = frames[n+len(ticks):n+len(ticks)+2]
    assert [t.key for t in pages] == ['F2','F1']
    assert frames[n-1].pixels == ticks[-1].pixels == pages[-1].pixels == frames[-1].pixels
    assert [t.key for t in frames[-3:]] == ['SH','VIEWS','F6']
    assert frames[-2].pixels != frames[-1].pixels  # the help overlay actually opens
    assert all(len(t.samples) == 6*cols for t in pages)
    print(cols, 'columns, 32 single rows:', blocks, 'blocks,', cells,
          'point evaluations; two full pages:', sum(t.blocks for t in pages))
    return blocks, [t.pixels for t in ticks]


def editor(path, baseline):
    init = ('SYMB ENTER ENTER DOWN X X2 ENTER . DOWN 1 SLASH X ENTER . DOWN SIN X TIMES 2 ENTER . '
            'PLOT . . 4 MATH 6 ')
    edits = 'NEG 0 DOT 1 ENTER'
    rest = '' if baseline else ' NUM DOWN UP 3 DOWN ENTER NUM 1 DOWN F6 NUM F3 4 F1 F2'
    frames = probe(path, init+edits+rest)
    n = len(init.split())
    t = frames[n:]
    assert t[4].samples[0] == (-.1, 3)
    print('4 curves, Jump x = -0.1, four edit frames:', sum(f.blocks for f in t[:4]), 'blocks')
    if not baseline:
        assert all(not f.samples for f in t[:4])
        assert t[5].samples[:2] == [(-.1, 2), (-.1, 3)]
        assert t[5].pixels == t[7].pixels != t[6].pixels
        assert t[8].pixels != t[7].pixels  # selected f3, same visible columns
        assert t[10].samples[0] == (.4, 2)
        assert t[11].samples[:2] == [(.4, 2), (.4, 3)]
        assert t[12].samples[:2] == [(.4, 0), (.4, 1)]
        assert t[14].pixels == t[10].pixels  # F6: table move did not commit
        assert t[15].pixels == t[11].pixels
        assert t[16].samples[:2] == [(0., 2), (0., 3)]  # f3 = 1/x at zero
        assert t[17].pixels == t[19].pixels
    return [f.pixels for f in t[:5]]


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--baseline')
    cli.add_argument('elf')
    args = cli.parse_args()
    digest = hashlib.sha256()
    for cols in (1, 2):
        blocks, images = scroll(args.elf, cols, False)
        if args.baseline:
            old, _ = scroll(args.baseline, cols, True)
            assert 2*blocks < old, (blocks, old)
        digest.update(b''.join(images))
    edited = editor(args.elf, False)
    if args.baseline:
        assert edited == editor(args.baseline, True)
    digest.update(b''.join(edited))
    print('PASS 1/2-column scroll, full repaint, f3/f4, exact jump, commit and Back', digest.hexdigest())
