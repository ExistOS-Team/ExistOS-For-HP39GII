"""Linked ARM UI: preserve a custom surface across demos and unchanged edits.

Compare translator work on exactly the same key and idle schedule; these are
not hardware timings. LCD tracks every actual nibble, not just final frames.
"""
import argparse
import hashlib

from section import LCD
from surface import Surface

CUSTOM = 'F1 SIN X PLUS F2 RP ENTER'
IDLES = ' . . . .'


def unchanged(path, baseline=False):
    v = Surface(path, measure=True)
    v.settle()
    original = v.tick(CUSTOM + IDLES)
    assert (v.rows, v.calls) == (50, 675)
    v.transfers = lcd = LCD(v)
    v.blocks = 0
    assert v.tick('F1 ENTER' + IDLES) == original == lcd.pixels
    delta = (v.rows-50, v.calls-675)
    assert delta == ((25, 625) if baseline else (0, 0)), delta
    total = (v.blocks, lcd.area())
    print(path, 'F1 ENTER + four idle ticks:', delta, 'rows/RPN, blocks/LCD pixels', total,
          'heap', v.request, 'stack touched', v.finish())
    return original, total


def exercise(path):
    v = Surface(path, direct=True)
    first = v.settle()
    v.transfers = lcd = LCD(v)
    snapshots = [first]

    def check(keys, rows=0, *, sample=False, shift_damage=0):
        lcd.clear()
        r, c = v.rows, v.calls
        frame = v.tick(keys + (IDLES if sample else ''))
        assert v.rows-r == rows, (keys, v.rows-r, rows)
        assert frame == lcd.pixels, ('LCD', keys)
        if shift_damage:
            # Badge, rule, optional F2 Recall and F5 action, not the mesh.
            assert lcd.area() == shift_damage, (keys, lcd.area(), lcd)
        assert frame == v.force() == lcd.pixels, ('forced repaint', keys)
        assert v.rows-r == rows
        if not rows:
            assert v.calls-c <= 2+len(keys.split()), ('unexpected sampling', keys, v.calls-c)
        snapshots.append(frame)
        return frame

    # Confirming the default demo must not silently relabel it demo -1.
    assert check('SYMB ENTER') == first
    assert check('F2', 25, sample=True) != first
    for _ in range(5):
        check('F2', 25, sample=True)
    assert snapshots[-1] == first
    custom = check(CUSTOM, 25, sample=True)
    ranged = check('F4', 25, sample=True)
    assert custom != ranged
    for key in ('ENTER', 'F5', 'PLOT', 'F6', 'ON'):
        assert check('F1 ' + key) == ranged
    # Restore orbit or trace, including a noncentral cursor. Re-entering
    # byte-for-byte identical text also preserves its committed geometry.
    trace = check('F5 RIGHT UP')
    for key in ('F1 F6', 'F1 LEFT RIGHT ENTER', 'F1 ON', CUSTOM):
        assert check(key) == trace
    assert check('F6') == ranged
    check('F2 ON', 5)
    assert check('BS') == ranged
    demo = check('F2', 25, sample=True)
    assert demo == first
    # The Shift affordance changes only the status and key labels. A draft,
    # a bad sample, a cancelled resample, and slices must not erase the slot.
    shifted = check('SH', shift_damage=16*10+256+36*12+32*12)
    assert shifted != demo and check('SH', shift_damage=16*10+256+36*12+32*12) == demo
    check('MATH')
    assert check('ON') == demo
    assert check('F1 ENTER') == demo
    check('F1 X PLUS ENTER')
    assert check('F6') == demo
    check('F1 1 SLASH 0 ENTER', 25, sample=True)
    assert check('F6') == demo
    check('F1 SH F2')
    assert check('F6') == demo
    check('PLOT SH F2')
    assert check('F6') == demo
    check('SH F2 . F6', 10)
    assert check('BS') == demo
    check('F4', 25, sample=True)
    assert check('SH F2', 25, sample=True) == ranged

    # Normal F2 also returns from the last demo. Its "Recall" label must
    # remain visible when Shift toggles and vanish when this session ends.
    assert check('F2', 25, sample=True) == demo
    for _ in range(5):
        check('F2', 25, sample=True)
    last = snapshots[-1]
    check('SH', shift_damage=16*10+256+32*12)
    assert check('SH', shift_damage=16*10+256+32*12) == last
    assert check('F2', 25, sample=True) == ranged

    # Replace the old user surface explicitly, then visit several demos.
    # Keep the current viewing angle/shading while restoring the saved span.
    next_plot = check('F1 X PLUS F2 ENTER', 25, sample=True)
    assert next_plot not in (custom, ranged)
    check('F2', 25, sample=True)
    check('F2', 25, sample=True)
    check('RIGHT F3')
    check('SH F2', 25, sample=True)
    assert check('LEFT F3') == next_plot

    # A long draft at ExprBytes-1 exercises the terminating byte of the slot.
    long_plot = check('F1 X PLUS 1 DOT ' + '2 '*91 + 'ENTER', 25, sample=True)
    assert long_plot != next_plot
    check('F2', 25, sample=True)
    assert check('SH F2', 25, sample=True) == long_plot
    used = v.finish()
    print('PASS', len(snapshots), 'screen checks; 4bpp digest',
          hashlib.sha256(b''.join(snapshots)).hexdigest()[:16], 'stack touched', used)
    return snapshots


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('elf', nargs='+')
    cli.add_argument('--baseline', help='optional pre-reuse firmware, same toolchain')
    args = cli.parse_args()
    before = unchanged(args.baseline, True) if args.baseline else None
    previous = None
    for path in args.elf:
        frame, after = unchanged(path)
        if before:
            assert before[0] == frame and all(a < b for a, b in zip(after, before[1]))
        actual = exercise(path)
        if previous is not None:
            assert actual == previous
        previous = actual

