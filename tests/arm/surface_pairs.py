"""3D editor: check actual keypad -> draft, highlighted cells, LCD and sampler.

Find the unique live 95-byte input row via ordinary typing. No private App
offsets, no debugger symbols, no mutation of expression or mesh from Python.
"""
import argparse
import hashlib
import random

from surface import Surface
from section import LCD


def run(path):
    v = Surface(path)
    first = v.settle()
    v.transfers = lcd = LCD(v)
    v.tick('F1 X PLUS 1 DOT ' + '2 '*40)
    pointer, = v.allocations
    probe = b'x+1.' + b'2'*40 + b'\0'
    blob = bytes(v.u.mem_read(pointer, v.request))
    assert blob.count(probe) == 1
    start = pointer + blob.index(probe)
    assert start+96 <= pointer+v.request
    frames = hashlib.sha256()
    count = 0

    def text():
        row = bytes(v.u.mem_read(start, 96))
        assert b'\0' in row
        return row.split(b'\0', 1)[0].decode('ascii')

    def press(keys, want=None):
        nonlocal count
        for name in keys.split():
            rows = v.rows
            frame = v.tick(name)
            assert frame == lcd.pixels, ('damage', count, name, text())
            assert v.rows == rows, ('unexpected sampling', count, name)
            assert frame == v.force() == lcd.pixels, ('forced', count, name, text())
            assert v.rows == rows and len(text()) <= 95
            frames.update(frame)
            count += 1
        if want is not None:
            assert text() == want, (keys, want, text())
        return frame

    def build():
        r = v.rows
        out = v.tick('ENTER . . . .')
        assert v.rows == r+25 and out == lcd.pixels == v.force()
        return out

    # Both spellings must send identical ASCII to the sampler. Do not
    # accidentally capture an existing outer ')' when entering another '('.
    clean = press('F4', '')
    press('SIN LP', 'sin(())')
    press('BS', 'sin()')
    press('F4 SIN F3 BS', 'sin()')
    press('F4 SH F3', 'abs()')
    assert press('BS', '') == clean
    press('SIN F3 X RP PLUS COS F2', 'sin(sqrt(x)+cos(y))')
    nested = build()
    assert nested != first
    press('F1 SIN F3 X RP PLUS COS F2 RP RP', 'sin(sqrt(x)+cos(y))')
    assert press('ENTER') == nested
    press('F1 LEFT RP', 'sin(sqrt(x)+cos(y)))')   # old close is literal
    press('BS', 'sin(sqrt(x)+cos(y))')
    assert press('F5') == nested
    press('F1 SIN X PLUS F2 SH F2 2 TIMES', 'sin(2*x+y)')
    press('SH F2 PLUS 1 RP', 'sin(2*x+y+1)')
    press('F4 SIN X LEFT BS RIGHT RP', 'sinx))')  # deleted opener
    press('F4 LP X RP PLUS F2 UP LP', '()(x)+y')
    press('F4 X PLUS F2 UP LP DOWN RP', '(x+y)')
    press('F4 X PLUS F2 UP F3 DOWN RP', 'sqrt(x+y)')
    press('F4 LP LP SH F2 X RP', '(()x)')
    press('F4 SIN SH F3 LEFT RIGHT BS', 'sin(abs)')
    press('F4 SH F3 X RP', 'abs(x)')
    press('F4 LP COS F2 RP SH F2', '(cos(y))')

    # No truncation or partial template when near the NUL terminator.
    source = '3'*89
    press('F4 ' + '3 '*89 + 'F3', source+'sqrt()')
    press('1', source+'sqrt()')
    press('SH BS ' + '3 '*90 + 'F3', '3'*90)
    press('SH BS LP ' + '3 '*93 + 'RP', '('+'3'*93+')')
    press('LEFT '*94 + 'BS', '3'*93+')')
    press('DOWN RP', '3'*93+'))')
    # Ensure pair provenance survives viewport shifts and large insertions.
    press('F4 LP LP LP ' + '3 '*87 + 'RP RP RP', '((('+'3'*87+')))')
    press('UP RIGHT SH F2', '((('+'3'*87+')))')
    press('F4')
    rnd = random.Random(39002)
    keys = ('F3 LP LP RP RP BS BS BS BS LEFT LEFT RIGHT RIGHT X F2 '
            'SH 4 2 PLUS SIN COS UP DOWN DOT TIMES').split()
    for i in range(360):
        press('F4' if i and i%93 == 0 else rnd.choice(keys))
    assert press('F6') == nested
    print('PASS', count, 'overscan/pair/full-repaint checks',
          frames.hexdigest()[:16], 'stack', v.finish())

    # If sampling is aborted before the first result, confirming the
    # prefilled initial formula must keep its place in the demo carousel.
    w = Surface(path)
    w.tick('ON ENTER')
    assert w.settle(4) == first
    assert w.tick('F2 . . . .') != first
    w.finish()
    return frames.digest()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', nargs='+')
    digest = None
    for path in parser.parse_args().elf:
        result = run(path)
        if digest is not None:
            assert digest == result
        digest = result
