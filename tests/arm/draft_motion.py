"""Python scratch cursor/edits: compare pixels at every step, including LCD rectangles.

The optional --baseline is the previous same-compiler ARM ELF. Work units are
Unicorn translated blocks and flushed pixels, not hardware times.
"""
import argparse
import hashlib

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP

from python_app import PythonKeys
from python_flow import Meter
from section import LCD


class Screen:
    def __init__(self, w):
        self.w = w
        self.lcd = LCD(self)
        addr = w.c.sym['_ZN10UI_Display10flush_rectEiiii'] & ~1
        self.hook = w.u.hook_add(UC_HOOK_CODE, self.flush, begin=addr, end=addr)
        w.u.ctl_flush_tb()

    def image(self):
        return self.w.u.mem_read(self.w.fb, 128*127)

    def flush(self, uc, addr, size, opaque):
        l, t, r = (uc.reg_read(UC_ARM_REG_R0+i) for i in (1, 2, 3))
        b = self.w.c.read32(uc.reg_read(UC_ARM_REG_SP))
        assert 0 <= l <= r < 256 and 0 <= t <= b < 127
        self.lcd.append((l, t, r, b))

    def close(self):
        self.w.u.hook_del(self.hook)


def screen_checks(path, force):
    s = hashlib.sha256()
    count = 0
    stress = ('UP DOWN RIGHT LEFT LEFT UP DOWN BS 1 2 BS ENTER '
              'UP SH RIGHT F2 LEFT SH F2 X2 SH LEFT DOWN ENTER '
              'F3 UP ENTER F4 LEFT ENTER MATH F6 SH UP SH DOWN ')
    for src, seq in [
        (b'1\n'*471 + b'xx'*40 + b'\n\n',
         '1 BS BS 2 BS SH RIGHT UP SH RIGHT LEFT RIGHT DOWN LEFT RIGHT '+
         'UP '*16+'DOWN '*14+'LEFT RIGHT SH DOWN BS ENTER F6 F6'),
        (b'\n'.join([bytes(range(32, 127)), b'', b'x'*39, b'.'*40, b'y'*325,
                     b'12', b'1'*196, b'34', b'', b'z'*140, b'8', b'', b'0'*105]),
         'UP '*14+'DOWN '*14+'SH UP SH RIGHT RIGHT LEFT BS ENTER '+stress*5),
        (b'\n'*1024, '1 2 F2 SH F2 ENTER '+'UP '*18+'DOWN '*18+
         'BS BS 1 BS BS 9 SH UP RIGHT LEFT ENTER DOWN SH DOWN F6 F6'),
        (b'1234567890'*100, 'LEFT '*49+'RIGHT '*49+stress*3),
        (b'#\r\n# b\r\n\n'+b'#\n'*300, 'UP '*16+'DOWN '*16+stress*4),
    ]:
        assert len(src) <= 1024
        w = PythonKeys(path, {'/a.py': src})
        w.tick('DOWN ENTER F1 SH DOWN')
        screen = Screen(w)
        for idx, key in enumerate(seq.split()):
            got = w.tick(key)
            assert got == screen.lcd.pixels, ('LCD mismatch', len(src), idx, key)
            s.update(got[14*128:])  # header shortcut text intentionally changed
            if force and (idx % 4 == 0 or key in ('ENTER', 'F6', 'SH')):
                w.u.mem_write(w.c.sym['UIForceRefresh'], b'\1')
                assert got == w.tick('.') == screen.lcd.pixels, ('full paint', len(src), idx, key)
            count += 1
        screen.close()
        w.tick('F6 F5')
        w.finish()
    print('PASS', count, 'draft/LCD frames (partial, palette, status, CRLF, full, joins)',
          s.hexdigest()[:16])
    return s.digest()


def benchmark(path):
    results = {}
    for tag, src in [('dense', b'1\n'*499 + b'0123456789'),
                     ('short', b'123456789'),
                     ('long', b' '.join([b'0123456789']*92)),
                     ('blank', b'\n'*1000),
                     ('mixed', b'\n'.join(b'0123456789'*(i%6) for i in range(36)))]:
        w = PythonKeys(path, {'/a.py': src})
        w.tick('DOWN ENTER F1 SH DOWN')

        def move(name, keys):
            meter = Meter(w)
            frames = [w.tick(k) for k in keys.split()]
            blocks, _, pixels = meter.get()
            digest = hashlib.sha256(b''.join(frame[14*128:] for frame in frames)).hexdigest()[:16]
            results[(tag, name)] = blocks, pixels, digest
            print(tag, name, blocks, pixels, digest)

        if tag != 'blank':
            move('walk', 'LEFT '*8+'RIGHT '*8)
        move('type', '1 2 BS BS '*5)
        if tag in ('dense', 'blank', 'mixed'):
            move('vertical', 'UP '*10+'DOWN '*10)
        w.tick('F6 F5')
        w.finish()
    return results


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args = p.parse_args()
    screen = screen_checks(args.elf, True)
    current = benchmark(args.elf)
    if args.baseline:
        assert screen == screen_checks(args.baseline, False)
        before = benchmark(args.baseline)
        for k, (b, p, digest) in current.items():
            old, area, ref = before[k]
            assert digest == ref and p <= area, (k, p, area, digest, ref)
            print('same frames', k, 'blocks ratio %.4f, LCD ratio %.4f' % (b/old, p/area))
