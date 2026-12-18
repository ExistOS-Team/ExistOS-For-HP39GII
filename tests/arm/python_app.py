"""ARM926 desktop -> MicroPython, FatFs snapshots, worker and real framebuffer.

python3 -B tests/arm/python_app.py build/System/sys.elf
The UI and worker are switched explicitly at task boundaries (or in a live
VM poll), not by a real scheduler. The disk, time, buttons and LCD are mocked.
"""
import hashlib
from pathlib import Path
import struct
import sys

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)
from calc import Calc, ENGINE, SP, TEXT, RETURN, word
from fatfs import FatFs
from keypad import KEYS


def cstr(u, addr):
    return bytes(u.mem_read(addr, 128)).split(b'\0')[0].decode()


class Programs(FatFs):
    def install(self, c):
        super().install(c)
        self.dirs = {}
        for name in ('f_opendir', 'f_closedir', 'f_readdir'):
            addr = c.sym[name]
            c.u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
            self.functions[addr & ~1] = name
            c.u.hook_add(UC_HOOK_CODE, self.call, begin=addr & ~1, end=addr & ~1)

    def call(self, u, addr, size, data):
        op = self.functions[addr]
        f, ptr, mode = [u.reg_read(UC_ARM_REG_R0 + i) for i in range(3)]
        if op == 'f_opendir':
            base = cstr(u, ptr)
            entries = {}
            for path, contents in self.files.items():
                if path.startswith(base):
                    item, sep, _ = path[len(base):].partition('/')
                    entries[item] = (len(contents), 16 if sep else 0)
            self.dirs[f] = iter(entries.items())
        elif op == 'f_readdir':
            name, (length, attr) = next(self.dirs[f], ('', (0, 0)))
            u.mem_write(ptr, word(length))
            u.mem_write(ptr+8, bytes([attr]))
            u.mem_write(ptr+22, name.encode() + b'\0')
        elif op == 'f_closedir':
            del self.dirs[f]
        elif op == 'f_open':
            name = cstr(u, ptr)
            assert name in self.files and mode == 1 and not self.handles, (name, mode)
            self.handles[f] = [name, 0, mode]
            u.mem_write(f+12, word(len(self.files[name])))
        else:
            return super().call(u, addr, size, data)
        u.reg_write(UC_ARM_REG_R0, 0)


class PythonKeys:
    def __init__(self, path, files, route='2'):
        self.disk = Programs(files)
        self.c = c = Calc(path, volume=self.disk, ui=True)
        self.u = u = c.u
        self.fb = ENGINE + 0x8000
        u.mem_write(TEXT, struct.pack('<I?3x12iI', self.fb, False, 256, 127, 128, 0, 256,
                                      127, -1, -1, 0, 0, 255, 126, 0))
        u.mem_write(c.sym['uidisp'], word(TEXT))
        self.press = self.worker = self.suspended = None
        self.worker_done = self.started = self.ended = self.ms = self.worker_used = 0

        def stub(name, fn=None):
            addr = c.sym[name]
            u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))

            def hook(uc, pc, size, opaque):
                result = fn() if fn else 0
                uc.reg_write(UC_ARM_REG_R0, result or 0)
            u.hook_add(UC_HOOK_CODE, hook, begin=addr & ~1, end=addr & ~1)

        def pop():
            key, self.press = self.press, None
            return 0xffffffff if key is None else 0x10000 | key

        def task():
            assert self.worker is None and not self.disk.handles
            self.worker = u.reg_read(UC_ARM_REG_R0)
            self.job = u.reg_read(UC_ARM_REG_R3)
            self.stack = c.read32(u.reg_read(UC_ARM_REG_SP)+4)
            assert self.stack == c.sym['g_cas_stack'] and u.reg_read(UC_ARM_REG_R2) == 7168
            u.mem_write(self.stack, b'\xa5' * 28672)
            self.started += 1
            return 7

        def finish():
            assert self.worker and u.reg_read(UC_ARM_REG_R0) == 7
            assert self.worker_done == self.started
            self.ended += 1
            self.worker = None

        for name in ('ll_vm_is_key_down', 'll_disp_set_indicator', 'll_get_bat_voltage',
                     'SystemNotifyUserActivity', 'config_get_power_save', 'config_flush_if_dirty'):
            stub(name)
        stub('ll_vm_pop_key', pop)
        stub('ll_get_time_ms', lambda: self.ms)
        stub('xTaskCreateStatic', task)
        stub('vTaskDelete', finish)
        stub('SystemUICheckSuspendPoint', u.emu_stop)
        u.ctl_flush_tb()
        self.menu = c.sym.get('keyMsg') or c.sym['keyMsg.part.0']
        self.page = c.sym['_ZL7curPage']
        c.call(self.menu, KEYS['HOME'], 0)
        self.before = c.call(c.sym['getHeapAllocateSize'])
        self.frames = []
        route = route.split()
        for key in route[:-1]:
            c.call(self.menu, KEYS[key], 0)
        u.mem_write(SP-128-8192, b'\xa5'*8192)
        for reg, val in ((UC_ARM_REG_SP, SP-128), (UC_ARM_REG_LR, RETURN),
                         (UC_ARM_REG_R0, KEYS[route[-1]]), (UC_ARM_REG_R0+1, 0)):
            u.reg_write(reg, val)
        self.resume(self.menu)
        assert not self.worker
        self.tick('.')
        assert not self.worker and not self.disk.handles and not self.disk.dirs

    def resume(self, entry):
        u = self.u
        u.emu_start(entry, RETURN, timeout=10_000_000)
        pc = u.reg_read(UC_ARM_REG_PC)
        self.exited = pc == RETURN
        assert self.exited or pc == self.c.sym['SystemUICheckSuspendPoint'] & ~1, hex(pc)
        self.entry = u.reg_read(UC_ARM_REG_LR)

    def tick(self, keys, exit=False):
        for key in keys.split():
            assert not self.exited
            self.press = None if key == '.' else KEYS[key]
            self.resume(self.entry)
            assert self.press is None
        assert self.exited == exit
        frame = bytes(self.u.mem_read(self.fb, 128*127))
        self.frames.append(frame)
        return frame

    def execute(self, interrupt=None, *, exit_after=None):
        assert self.worker and not self.disk.handles
        c, u = self.c, self.u
        ui = u.context_save()
        u.reg_write(UC_ARM_REG_SP, self.stack+28672)
        u.reg_write(UC_ARM_REG_LR, RETURN)
        u.reg_write(UC_ARM_REG_R0, self.job)
        if interrupt:
            poll = c.sym['_ZN5pyapp3Job4pollEPv']
            # Stop inside an already executing loop, not before compilation.
            seen = 0

            def pause(uc, pc, size, arg):
                nonlocal seen
                seen += 1
                if seen == 257:
                    uc.emu_stop()

            hook = u.hook_add(UC_HOOK_CODE, pause, begin=poll & ~1, end=poll & ~1)
            u.ctl_flush_tb()
            u.emu_start(self.worker, c.sym['vTaskSuspend'] & ~1, timeout=8_000_000)
            assert seen == 257, seen
            u.hook_del(hook)
            paused = u.context_save()
            u.context_restore(ui)
            if interrupt == 'deadline':
                self.ms += 31000
                self.tick('.')
            else:
                self.tick(interrupt)
            ui = u.context_save()
            u.context_restore(paused)
            u.ctl_flush_tb()
            entry = poll
        else:
            entry = self.worker
        c.run(entry, c.sym['vTaskSuspend'] & ~1)
        used = len(u.mem_read(self.stack, 28672).lstrip(b'\xa5'))
        assert 0 < used < 28672-512, used
        self.worker_used = max(self.worker_used, used)
        self.worker_done += 1
        # Job starts with the 64x41 output ring. Validate the actual MP output
        # passed to the display, including wrapping and the most recent tail.
        first, count, col = struct.unpack('<iii', u.mem_read(self.job+64*41, 12))
        assert 0 <= first < 64 and 1 <= count <= 64 and 0 <= col <= 40
        result = b'\n'.join(bytes(u.mem_read(self.job + ((first+i)%64)*41, 41)).split(b'\0')[0]
                            for i in range(count))
        u.context_restore(ui)
        self.tick('.', exit=(interrupt=='HOME' if exit_after is None else exit_after))
        assert self.worker is None and self.ended == self.started
        assert u.mem_read(c.sym['g_cas_stack_busy'], 1) == b'\0'
        return result

    def finish(self, key='HOME'):
        if not self.exited:
            self.tick(key, exit=True)
        if self.c.read32(self.page) != 0:
            self.c.call(self.menu, KEYS['HOME'], 0)
        assert not self.disk.handles and not self.disk.dirs and not self.disk.writes
        assert not self.worker and self.ended == self.started
        self.ui_used = len(self.u.mem_read(SP-128-8192, 8192).lstrip(b'\xa5'))
        assert 0 < self.ui_used < 4096, self.ui_used
        after = self.c.call(self.c.sym['getHeapAllocateSize'])
        assert after == self.before, (self.before, after)
        return self.ui_used, self.worker_used

def check(path):
    files = {'/a.PY': b'\xef\xbb\xbfimport math\r\nprint(math.sqrt(4))\r\n',
             '/b.py': b'print(1/0)\n',
             '/c.py': b"for k in range(96): print('row', k)\n",
             '/d.py': b'while True: pass\n',
             '/e.py': b"print('do not run')\0\n",
             '/f.py': b'#' * 8193,
             '/g.py': b'',
             '/h.py': b'print(123)\n#'.ljust(8192, b' '),
             '/i.py': b'print([0]*100000)\n',
             '/j.py': b'for :\n',
             '/k.py': b"open('/state.txt','w')\n",
             '/l.py': b'print(4097)\n#'.ljust(4097, b'.'),
             '/scripts/hello.py': b"print('USB OK')\n"}
    samples = []
    frames = []
    w = PythonKeys(path, files)
    initial = w.frames[-1]
    assert w.tick('F4') != initial and w.tick('F6') == initial
    assert w.tick('ENTER') != initial and not w.started
    w.tick('F5')
    sample = w.execute()
    assert b'Hello, HP 39gII!' in sample and b'385' in sample and str(2**100).encode() in sample, sample
    w.tick('F5')
    assert w.execute() == sample
    w.tick('F6 F6 DOWN ENTER')
    w.disk.files['/a.PY'] = b'print(999)'  # preview must be the exact code run
    w.tick('F5')
    value = w.execute()
    assert b'2.0' in value and b'999' not in value, value
    w.tick('F6 F6 DOWN F5')
    error = w.execute()
    assert b'ZeroDivisionError' in error, error
    w.tick('F6 F6 DOWN F5')
    output = w.execute()
    assert len(output.splitlines()) == 64 and output.startswith(b'row 32\n'), output
    assert b'row 95' in output and b'row 0\n' not in output
    assert w.tick('UP') != w.tick('DOWN')
    w.tick('F6 F6 DOWN F5')
    assert b'stopped' in w.execute('ON')
    w.tick('F5')
    assert b'stopped' in w.execute('deadline')
    launched = w.started
    w.tick('F6 F6')
    for _ in range(3):
        w.tick('DOWN ENTER F5')
        assert w.started == launched, 'binary, oversized or empty script was executed'
        w.tick('F6')
    w.tick('DOWN F5')
    assert w.execute().strip() == b'123'
    for marker in (b'MemoryError', b'SyntaxError', b'NameError'):
        w.tick('F6 F6 DOWN F5')
        err = w.execute()
        assert marker in err, err
    w.tick('F6 F6 DOWN F5')
    assert w.execute().strip() == b'4097'
    w.tick('F6 F6 F3 F5')
    assert w.execute().strip() == b'4097'  # F3 retains the exact script name
    w.tick('F6 F6 LEFT LEFT LEFT F5')
    assert w.execute() == sample  # VM healthy after exceptions
    frames.extend(w.frames)
    samples.append(w.finish())

    w = PythonKeys(path, files, 'DOWN RIGHT ENTER')
    w.disk.read_error = '/a.PY'
    w.tick('DOWN ENTER F5')
    assert not w.worker and not w.disk.handles
    w.tick('F6 DOWN DOWN DOWN F5')
    w.execute('HOME')
    samples.append(w.finish())

    w = PythonKeys(path, files, 'F2 ENTER ENTER')
    assert not w.worker
    w.tick('F5')
    assert w.execute().strip() == b'USB OK'
    w.tick('F6')
    samples.append(w.finish('F6'))
    # Runtime guards and GC on an independent foreground app. Recursion depth
    # varies by compiler, so this traceback is not part of the pixel digest.
    extra = {'/a.py': b'def r(i):\n return r(i+1)\nr(0)\n',
             '/b.py': b'import gc\nx=list(range(200))\ngc.collect()\nprint(len(x))\n',
             '/c.py': b'import os\n',
             '/d.py': b'while True:\n try:\n  while True: pass\n except: pass\n',
             '/e.py': b'while True: pass\n',
             '/f.py': b'print(sum(range(100000000)))\n',
             '/g.py': (Path(__file__).resolve().parents[2]/'examples/python/hello.py').read_bytes()}
    w = PythonKeys(path, extra)
    w.tick('DOWN F5')
    assert b'recursion depth' in w.execute()
    w.tick('F6 F6 DOWN F5')
    assert w.execute().strip() == b'200'
    w.tick('F6 F6 DOWN F5')
    assert b'ImportError' in w.execute()
    w.tick('F6 F6 DOWN F5')
    assert b'stopped' in w.execute('ON')  # except: must not defeat ON
    w.tick('F6 F6 DOWN F5')
    assert b'budget' in w.execute()
    w.tick('F6 F6 DOWN F5')
    assert b'stopped' in w.execute('ON')
    w.tick('F6 F6 DOWN F5')
    assert w.execute().strip().endswith(b'5 25')
    samples.append(w.finish())
    print('PASS desktop shortcut + tile, real scripts, preview, read failure, exceptions,')
    print('     cancellation, timeout, heap release, 8 KiB boundary and nested Files route')
    print('UI/worker bytes touched:', *map(max, zip(*samples)))
    print('screen digest', hashlib.sha256(b''.join(frames)).hexdigest())
    return frames


if __name__ == '__main__':
    base = None
    for elf in sys.argv[1:]:
        images = check(elf)
        if base is not None:
            assert base == images
        base = images
