"""ARM926 MicroPython catalogue, immutable preview, scroll, cancel and rerun.
Compare same-toolchain --baseline body pixels. The new Top / End softkeys
are excluded across versions, but every fast frame is independently checked
against a forced FULL repaint of the current UI. No physical LCD or USB.
"""
import argparse
import hashlib
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP
from python_app import PythonKeys


class Meter:
    def __init__(self, w):
        self.w = w
        self.blocks = self.lines = self.pixels = 0
        self.source = w.c.sym['_ZN5pyappL10sourceLineEPKciiPc'] & ~1
        self.flush = w.c.sym['_ZN10UI_Display10flush_rectEiiii'] & ~1
        self.hook = w.u.hook_add(UC_HOOK_BLOCK, self.count)
        w.u.ctl_flush_tb()

    def count(self, uc, addr, size, data):
        self.blocks += 1
        if addr == self.source:
            self.lines += 1
        if addr == self.flush:
            x0, y0, x1 = [uc.reg_read(UC_ARM_REG_R0+i) for i in (1, 2, 3)]
            y1 = self.w.c.read32(uc.reg_read(UC_ARM_REG_SP))
            self.pixels += (x1-x0+1)*(y1-y0+1)

    def get(self):
        self.w.u.hook_del(self.hook)
        self.w.u.ctl_flush_tb()
        return self.blocks, self.lines, self.pixels


def scripts():
    data = b'print("chosen")\r\n'
    for i in range(400):
        data += b'#%04d '%i + b'.'*(i%67) + [b'\r\n', b'\n'][i%2]
    return [data[:8192], b''.join(b'#%05d\r\n'%k for k in range(1024)), b'\n'*8192,
            b''.join(b'# short %d\n'%k for k in range(36))]


def repaint(w, key):
    frame = w.tick(key)
    w.u.mem_write(w.c.sym['UIForceRefresh'], b'\1')
    assert frame == w.tick('.'), 'partial redraw drift: '+key
    return frame


def scroll(path, old=False):
    samples, bodies = [], []
    for n, src in enumerate(scripts()):
        assert len(src) == 8192 or n==3
        w = PythonKeys(path, {'/a.py':src})
        w.tick('DOWN')
        m = Meter(w)
        first = w.tick('ENTER')
        opening = m.get()[0]
        if old:
            last = w.tick('RIGHT '*[35, 103, 820, 3][n])
        else:
            last = repaint(w, 'F3')
            assert last == w.tick('DOWN') and first == repaint(w, 'F2')
            assert last == repaint(w, 'F3')
        m = Meter(w)
        frames = [w.tick(k) for k in (['UP']*8 + ['DOWN']*8)]
        blocks, calls, pixels = m.get()
        assert frames[-1] == last
        bodies.extend(f[:128*112] for f in [first, last]+frames)
        if not old:
            assert calls <= 16*65 and pixels == 16*256*83
            for key in ['UP']*8 + ['DOWN']*8 + 'LEFT RIGHT F2 DOWN RIGHT UP F3'.split():
                repaint(w, key)
            assert last == w.tick('F4 F6')
            if n == 0:
                w.disk.files['/a.py'] = b'print("replaced")'
                w.tick('F5')
                assert w.execute().strip() == b'chosen'
                w.tick('F5')
                assert w.execute().strip() == b'chosen'
                assert w.tick('F1') == last
        w.finish()
        print(n, 'open', opening, 'scroll', blocks, 'row decodes', calls, 'pixels', pixels)
        samples.append(blocks)
    return samples, bodies


def library_focus(path, baseline=False):
    disk = {'/' + prefix + str(i) + '.py': b'print(12)\n'
            for i in range(10) for prefix in ('a', 'z'*43)}
    w = PythonKeys(path, disk)
    sequence = ('DOWN DOWN DOWN DOWN UP UP UP UP '*3).split()
    m = Meter(w)
    insns = [0]
    def count(*args):
        insns[0] += 1
    code = w.u.hook_add(UC_HOOK_CODE, count)
    w.u.ctl_flush_tb()
    for key in sequence:
        w.tick(key)
    w.u.hook_del(code)
    blocks, _, lcd = m.get()
    print('Library 24 moves, instructions / blocks / LCD pixels:',
          insns[0], blocks, lcd, flush=True)
    if not baseline:
        # Two 244px rows; 4bpp transfer alignment can round to four pixels.
        assert lcd <= 24*2*248*15
        for key in ['DOWN']*32 + ['UP']*32 + ['RIGHT','LEFT','SH','SH']:
            repaint(w, key)
    w.finish()
    return insns[0], blocks, lcd


def exceptions(path):
    # Two wrapped rows before f(), CRLF, and a traceback with two frames.
    files = {'/a.py':b'# long: '+b'-'*78+b'\r\n'+b'# before\r\n'*16 +
             b'def f():\r\n return 2/0\r\nf()\r\n'+b'# after\r\n'*18,
             '/b.py':b'#line\n'*21+b'for :\n'+b'# more\n'*15,
             '/c.py':b'print(\'  File "<stdin>", line 7\')\n'+b'#ok\n'*24}
    w = PythonKeys(path, files)
    for i, line in enumerate((19, 22, 0)):
        initial = w.tick('DOWN ENTER')
        w.tick('F5')
        result = w.execute()
        if not line:
            assert b'line 7' in result and w.tick('F1') == initial
        else:
            assert b'line %d'%line in result
            located = repaint(w, 'F1')
            # x=244 is past the last character. Only the first visual row of
            # the error is inverted, two display rows below the top.
            mark = lambda f: [i for i in range(10) if f[(29+i*8)*128+122] != 255]
            assert mark(located) == [2]
            assert mark(repaint(w, 'UP')) == [3]
            assert mark(repaint(w, 'DOWN')) == [2]
            # Match the exact row by scrolling from the beginning. An 86-byte
            # first line in a.py wraps to three rows, not three physical lines.
            w.tick('F2')
            assert w.tick('DOWN '*(line-3+(2 if i==0 else 0))) == located
            assert w.tick('F3 F1') == located
        w.tick('F6')
    w.finish()

    common = '/'+'very-long-same-prefix-'+'x'*23
    w = PythonKeys(path, {common+'-a.py': b'print(1)', common+'-b.py': b'print(2)'})
    a, b = w.tick('DOWN'), w.tick('DOWN')
    assert a[100*128:108*128] != b[100*128:108*128]
    w.tick('F3 F5')
    assert w.execute().strip() == b'2'
    w.finish()


def workflows(path):
    files = {'/%02d.py'%i: ('print(%d)'%i).encode() for i in range(1, 15)}
    loop = b'#\n'*35 + b'while True: pass\n'
    files['/05.py'] = loop
    w = PythonKeys(path, files)
    w.tick('RIGHT')  # one five-entry page from the built-in demo
    w.disk.files['/00.py'] = b'print(0)'
    w.tick('F3 ENTER')
    spot = repaint(w, 'RIGHT')
    for stop, back in (('ON', 'ENTER'), ('F6', 'F6')):
        w.tick('F5')
        assert b'stopped' in w.execute(stop)
        assert w.tick(back) == spot
    w.tick('F6')
    # Failed directory scans must not redirect the selection to another file.
    addr = w.c.sym['f_readdir'] & ~1
    hook = w.u.hook_add(UC_HOOK_CODE, lambda uc,*_: uc.reg_write(UC_ARM_REG_R0, 1),
                        begin=addr, end=addr)
    w.u.ctl_flush_tb()
    w.tick('F3')
    w.u.hook_del(hook)
    w.u.ctl_flush_tb()
    assert not w.disk.dirs
    w.disk.files['/05.py'] = b'for i in range(80): print(i)\n'
    w.tick('F3 F5')
    assert w.execute().splitlines() == [str(i).encode() for i in range(16, 80)]
    tail = w.frames[-1]
    for key in 'UP UP LEFT DOWN RIGHT F2 DOWN LEFT F3'.split():
        repaint(w, key)
    assert w.frames[-1] == tail
    w.tick('F6 F6')
    del w.disk.files['/05.py']
    w.tick('F3 F5')
    assert b'Hello, HP 39gII!' in w.execute(), 'silent substitution after deletion'
    w.finish()


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('firmware')
    ap.add_argument('--baseline')
    args = ap.parse_args()
    library_focus(args.firmware)
    exceptions(args.firmware)
    workflows(args.firmware)
    costs, frames = scroll(args.firmware)
    if args.baseline:
        old, ref = scroll(args.baseline, True)
        assert ref == frames
        assert all(a > 2*b for a, b in zip(old, costs))
    print('PASS selection, retry, cancel, rerun, indexed source/result and redraw',
          hashlib.sha256(b''.join(frames)).hexdigest()[:16])
