"""Linked ARM926 desktop -> 3D Plot -> slices, including actual LCD dirty rectangles."""
import argparse
import hashlib

from surface import Surface, KEYS


class LCD(list):
    """Simulate the 4bpp transfer as it happens, including single edge nibbles."""
    def __init__(self, app):
        super().__init__()
        self.app = app
        self.pixels = bytearray(app.image())

    def append(self, rect):
        super().append(rect)
        l, t, r, b = rect
        src, dst = self.app.image(), self.pixels
        for y in range(t, b+1):
            a, z = y*128+l//2, y*128+r//2
            left, right = dst[a], dst[z]
            dst[a:z+1] = src[a:z+1]
            if l & 1:
                dst[a] = (left & 0xf0) | (dst[a] & 15)
            if not r & 1:
                dst[z] = (right & 15) | (dst[z] & 0xf0)

    def area(self):
        return sum((r-l+1)*(b-t+1) for l, t, r, b in self)


def trace(path):
    v = Surface(path, measure=True)
    v.settle()
    v.tick('F5')
    v.transfers = lcd = LCD(v)
    views = []
    v.blocks = 0
    for key in ('RIGHT '*8+'UP '*4+'LEFT '*8+'DOWN '*4).split():
        views.append(v.tick(key))
        assert views[-1] == lcd.pixels, key
    assert (v.rows, v.calls) == (25, 75)
    result = views, v.blocks, lcd.area()
    print('24 Trace moves:', path, result[1], 'blocks, LCD', result[2],
          'app bytes', v.request, 'stack touched', v.finish())
    return result


def slices(path):
    v = Surface(path, direct=True)
    first = v.settle()
    v.transfers = lcd = LCD(v)
    frames = []
    moved = []

    def press(key, *, compare=True, motion=False, **opts):
        lcd.clear()
        rows, calls = v.rows, v.calls
        painted = v.tick(key, **opts)
        assert v.rows == rows and 0 <= v.calls-calls <= 1, (key, v.rows, v.calls)
        assert painted == lcd.pixels, ('stale LCD', key)
        if motion:
            moved.append(lcd.area())
            assert 0 < moved[-1] < 4096, (key, moved[-1])
        frames.append(painted)
        if compare:
            assert painted == v.force() == lcd.pixels, ('partial vs full', key)
        return painted

    cut = press('PLOT')
    assert first != cut and press('F6') == first
    press('SH')
    assert press('F5') == cut
    press('MATH')
    assert press('ON') == cut
    press('F4', motion=True)
    end = press('RIGHT', compare=False)
    assert not lcd and press('F3', motion=True) != end
    for _ in range(24):
        press('RIGHT', motion=True)
    assert press('BS', motion=True) == cut
    press('F2')
    for _ in range(12):
        press('UP')
    press('UP', compare=False)
    assert not lcd
    press('F1')
    assert press('BS') == cut

    # Cut moves change the actual Trace sample, not a second shadow cursor.
    press('RIGHT', motion=True)
    press('UP')
    press('F2')
    press('RIGHT', motion=True)
    press('UP')
    traced = press('ENTER')
    press('BS')
    for key in ('RIGHT', 'RIGHT', 'UP', 'UP'):
        press(key, motion=True)
    assert frames[-1] == traced
    press('PLOT')
    assert press('F6') == traced
    press('PLOT')
    assert press('NUM') == traced
    press('F6')
    assert press('BS') == first
    v.tick('F4 . . ON')
    # Fixed clock: three scheduling slices at five rows, then ON.
    assert v.rows == 40 and press('PLOT') == cut

    # A held key must move inside a slice, then stop on release.
    v.held = KEYS['RIGHT']
    a = press('RIGHT', motion=True, compare=False)
    b = press('.', advance_ms=300, motion=True, compare=False)
    v.held = None
    assert a != b and press('~RIGHT') == b
    assert press('BS') == cut
    press('PLOT')

    # Editor PLOT is still Apply. Check centred undefined, between-sample
    # pole, empty sqrt rows, constant plane and mixed-axis surface.
    for expr in ('1 SLASH X', '1 SLASH LP X MINUS DOT 2 RP',
                 'F3 1 MINUS X X2 MINUS F2 X2 RP', '7', 'X TIMES F2'):
        old = v.rows
        v.tick('F1 '+expr+' PLOT')
        orbit = v.settle(24)
        assert v.rows == old+25 and orbit == lcd.pixels, expr
        center = press('PLOT')
        if expr == '1 SLASH X':
            assert center[27*128+64] == 0, 'missing sample has a caret'
        press('RIGHT', motion=True)
        press('F2')
        press('UP')
        press('RIGHT', motion=True)
        press('F4', motion=True)
        press('F1')
        press('F3', motion=True)
        assert press('BS') == center
        if expr.startswith('F3'):
            for _ in range(5):
                press('UP')
            old_calls = v.calls
            press('RIGHT', motion=True)
            assert v.calls == old_calls, 'empty row should not evaluate a fake z'
            assert press('BS') == center
        press('F5')
        assert press('F6') == orbit
    print('slices:', len(frames), hashlib.sha256(b''.join(frames)).hexdigest()[:16],
          'max motion LCD', max(moved), 'stack touched', v.finish('APPS'))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('firmware')
    p.add_argument('--baseline')
    args = p.parse_args()
    new = trace(args.firmware)
    if args.baseline:
        old = trace(args.baseline)
        assert new[0] == old[0] and new[1] < old[1] and new[2] < old[2]
    slices(args.firmware)
    print('PASS 3D slices, help, both axes, endpoints, camera, repeat, cancel, holes, LCD')
