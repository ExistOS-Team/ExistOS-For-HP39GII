"""HP39gII APPS -> SYMB -> PLOT: selection, branch order and Trace cost.
--baseline is the same compiler's opt19. ARM926 translated blocks and
submitted pixel areas do not measure LCD time or CPU cycles.
"""
import argparse
import hashlib
from collections import namedtuple
from unicorn import UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP
from fatfs import FatFs
from keypad import run

Tick = namedtuple("Tick", "key frame blocks area")
# Real multi-curve fixture: confirm the starter sin(x) in f1 before saving f2.
EXPLICIT = "SYMB ENTER ENTER DOWN X X2 ENTER . DOWN 1 SLASH X ENTER . DOWN SIN X TIMES 2 ENTER . PLOT . . 1 ."
MIXED = "SYMB ENTER ENTER DOWN X X2 PLUS F3 X2 F4 1 ENTER . PLOT . . 1 ."


def measure(path, setup, keys):
    ticks = []
    blocks = pixels = 0

    def observer(c, key, fb):
        nonlocal blocks, pixels
        if key is not None:
            ticks.append(Tick(key, bytes(c.u.mem_read(fb, 128*127)), blocks, pixels))
            blocks = pixels = 0
            return

        flush = c.sym['_ZN10UI_Display10flush_rectEiiii'] & ~1

        def block(u, pc, size, data):
            nonlocal blocks, pixels
            blocks += 1
            if pc == flush:
                x, y, right = (u.reg_read(UC_ARM_REG_R0+i) for i in (1, 2, 3))
                bottom = c.read32(u.reg_read(UC_ARM_REG_SP))
                assert x <= right < 256 and y <= bottom < 127
                pixels += (right+1-x)*(bottom+1-y)

        c.u.hook_add(UC_HOOK_BLOCK, block)
        c.u.ctl_flush_tb()

    disk = FatFs()
    sequence = (setup+' '+keys).split()
    run(path, disk, ' '.join(sequence)+' HOME', observe=observer)
    assert not disk.writes and [t.key for t in ticks] == sequence
    return ticks[len(setup.split())-1:]


def total(ticks):
    return sum(t.blocks for t in ticks), sum(t.area for t in ticks)


def review(title, old, new, target):
    if old:
        a, b = total(old), total(new)
        print(title, len(new), 'frames: blocks/pixels', a, '->', b)
        assert b[0]*target < a[0] and b[1] <= a[1]
    else:
        print(title, len(new), 'frames: blocks/pixels', total(new))


def evaluate(path, old):
    # Include both fast keys and the Up/Down path for real four-function
    # charts. Navigation without a change of x returns to exactly one frame.
    switches = ' 2 4 3 1 UP UP DOWN DOWN'*4
    horizontal = ' RIGHT'*16+' LEFT'*16
    extra = ' F1 3 F1 1 MATH F6 4 NUM NUM F6 F6'
    events = switches+horizontal+extra
    t = measure(path, EXPLICIT, events)
    assert len({tick.frame for tick in t[1:33]}) == 4
    assert t[0].frame == t[32].frame == t[64].frame
    a = measure(old, EXPLICIT, events) if old else []
    if old:
        assert [tick.frame for tick in t] == [tick.frame for tick in a]
    review('four curves', a[1:33], t[1:33], 2)
    review('horizontal', a[33:65], t[33:65], 1)

    # f1 = sin(x), followed by the two visible branches of f2 = unit
    # circle. Backwards must enter f2 at the bottom, not the top.
    sequence = 'DOWN DOWN DOWN UP DOWN UP UP UP DOWN DOWN DOWN 2 DOWN 1'
    ring = measure(path, MIXED, sequence)
    states = [ring[i].frame for i in (0, 1, 2)]
    assert len(set(states)) == 3
    indices = [0, 1, 2, 0, 2, 0, 2, 1, 0, 1, 2, 0, 1, 2, 0]
    assert [tick.frame for tick in ring] == [states[i] for i in indices]
    if old:
        previous = measure(old, MIXED, sequence)
        assert previous[4].frame == states[1] and previous[5].frame != states[0]
        assert [tick.frame for tick in previous[:4]] == [tick.frame for tick in ring[:4]]
        review('mixed forward', previous[1:4], ring[1:4], 2)
    return t+ring


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--baseline')
    cli.add_argument('elf')
    args = cli.parse_args()
    result = evaluate(args.elf, args.baseline)
    digest = hashlib.sha256(b''.join(t.frame for t in result)).hexdigest()
    print('PASS', len(result), 'Trace frames, reversible branches and legend', digest)
