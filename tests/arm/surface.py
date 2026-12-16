"""Exercise the actual ARM desktop and standalone 3D keys, display and stack."""
import argparse
import hashlib
import struct

from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP

from calc import Calc, ENGINE, TEXT, SP, RETURN, word
from fatfs import FatFs
from keypad import KEYS


class Surface:
    def __init__(self, path, *, direct=False, measure=False, no_memory=False):
        self.volume = FatFs()
        self.c = c = Calc(path, volume=self.volume, ui=True)
        self.u = u = c.u
        self.fb = ENGINE + 0x8000
        self.transfers = []
        self.ms = 0
        self.held = None
        self.allocations = {}
        self.freed = []
        self.request = None
        callback = ENGINE + 0x7f00
        u.mem_write(callback, bytes.fromhex('1eff2fe1'))
        u.mem_write(TEXT, struct.pack('<I?3x12iI', self.fb, False, 256, 127, 128, 0, 256,
                                      127, -1, -1, 0, 0, 255, 126, callback))
        u.mem_write(c.sym['uidisp'], word(TEXT))
        self.press = None
        self.calls = self.rows = self.blocks = 0
        self.on_calc = False

        def transfer(uc, pc, size, opaque):
            ptr,x0,y0,x1 = [u.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
            y1 = c.read32(u.reg_read(UC_ARM_REG_SP))
            assert ptr == self.fb and 0 <= x0 <= x1 < 256 and 0 <= y0 <= y1 < 127
            self.transfers.append((x0,y0,x1,y1))

        u.hook_add(UC_HOOK_CODE, transfer, begin=callback, end=callback)

        def stub(name, fn=None):
            addr = c.sym[name]
            u.mem_write(addr & ~1, bytes.fromhex('7047' if addr & 1 else '1eff2fe1'))
            def call(uc, pc, size, opaque):
                if fn:
                    fn()
                else:
                    uc.reg_write(UC_ARM_REG_R0, 0)
            u.hook_add(UC_HOOK_CODE, call, begin=addr & ~1, end=addr & ~1)

        def pop():
            u.reg_write(UC_ARM_REG_R0, 0xffffffff if self.press is None else self.press)
            self.press = None

        def calc():
            self.on_calc = True
            u.reg_write(UC_ARM_REG_R0, 0)

        def count(uc, pc, size, opaque):
            self.blocks += 1

        def reached(uc, pc, size, name):
            if name == 'row':
                self.rows += 1
            else:
                self.calls += 1

        for name in ('ll_disp_set_indicator', 'll_get_bat_voltage',
                     'SystemNotifyUserActivity', 'config_get_power_save', 'config_flush_if_dirty'):
            if name in c.sym:
                stub(name)
        stub('ll_vm_is_key_down', lambda: u.reg_write(UC_ARM_REG_R0,
                                                      u.reg_read(UC_ARM_REG_R0) == self.held))
        stub('ll_get_time_ms', lambda: u.reg_write(UC_ARM_REG_R0, self.ms))

        # Capture only the real application's allocation, not unrelated desktop work.
        app = c.sym['_Z13RunSurfaceAppP10UI_Display']
        malloc = c.sym['malloc'] & ~1
        free = c.sym['free'] & ~1
        def before_malloc(uc, pc, size, opaque):
            lr = uc.reg_read(UC_ARM_REG_LR)
            n = uc.reg_read(UC_ARM_REG_R0)
            if not (app <= lr < app+512 and 4*1024 <= n <= 6*1024):
                return
            self.request = n
            if no_memory:
                uc.reg_write(UC_ARM_REG_R0, 0)
                uc.reg_write(UC_ARM_REG_PC, lr)
                return
            def after_malloc(cpu, _pc, _size, _opaque):
                addr = cpu.reg_read(UC_ARM_REG_R0)
                assert addr and addr not in self.allocations
                self.allocations[addr] = n
                cpu.hook_del(h)
            h = uc.hook_add(UC_HOOK_CODE, after_malloc, begin=lr & ~1, end=lr & ~1)
        def before_free(uc, pc, size, opaque):
            addr = uc.reg_read(UC_ARM_REG_R0)
            if addr in self.allocations:
                self.freed.append(self.allocations.pop(addr))
        u.hook_add(UC_HOOK_CODE, before_malloc, begin=malloc, end=malloc)
        u.hook_add(UC_HOOK_CODE, before_free, begin=free, end=free)
        def no_cas():
            raise AssertionError('3D launched a worker')

        stub('xTaskCreateStatic', no_cas)
        stub('ll_vm_pop_key', pop)
        stub('RunNativeCalc', calc)  # interception for APPS handoff only
        stub('SystemUICheckSuspendPoint', u.emu_stop)
        for name, addr in c.sym.items():
            if name == '_ZN7surface4Mesh7advanceEv':
                what = 'row'
            elif name.startswith(('_ZL14evalRpnProgram', '_Z14evalRpnProgram')):
                what = 'eval'
            else:
                continue
            u.hook_add(UC_HOOK_CODE, reached, what, begin=addr & ~1, end=addr & ~1)
        if measure:
            u.hook_add(UC_HOOK_BLOCK, count)
        u.ctl_flush_tb()
        self.menu = c.sym.get('keyMsg') or c.sym['keyMsg.part.0']
        self.sel = c.sym['_ZL8home_sel']
        self.page = c.sym['_ZL7curPage']
        c.call(self.menu, KEYS['HOME'], 0)
        assert c.read32(self.page) == c.read32(self.sel) == 0
        self.home = self.image()
        if not direct:
            c.call(self.menu, KEYS['DOWN'], 0)
            assert c.read32(self.sel) == 3
            self.selected = self.image()
            assert self.selected != self.home
        u.mem_write(SP-128-8192, b'\xa5'*8192)
        u.reg_write(UC_ARM_REG_SP, SP-128)
        u.reg_write(UC_ARM_REG_LR, RETURN)
        u.reg_write(UC_ARM_REG_R0, KEYS['3' if direct else 'ENTER'])
        u.reg_write(UC_ARM_REG_R0+1, 0)
        self.resume(self.menu)
        self.blocks = 0

    def image(self):
        return bytes(self.u.mem_read(self.fb, 128*127))

    def resume(self, entry):
        u = self.u
        u.emu_start(entry, RETURN, timeout=8_000_000)
        self.exited = u.reg_read(UC_ARM_REG_PC) == RETURN
        if self.exited:
            return
        assert u.reg_read(UC_ARM_REG_PC) == self.c.sym['SystemUICheckSuspendPoint'] & ~1
        self.entry = u.reg_read(UC_ARM_REG_LR)

    def tick(self, names='.', *, exit=False, advance_ms=0):
        for key in names.split():
            assert not self.exited
            self.ms = (self.ms+advance_ms) & 0xffffffff
            extra = {'LP': 42, 'RP': 43, 'MINUS': 60, 'DOT': 74}
            if key != '.':
                raw = key.removeprefix('~')
                self.press = (extra[raw] if raw in extra else KEYS[raw]) | (
                    0 if key.startswith('~') else 0x10000)
            self.resume(self.entry)
            assert self.press is None
        assert self.exited == exit
        return self.image()

    def force(self):
        self.u.mem_write(self.c.sym['UIForceRefresh'], b'\x01')
        return self.tick()

    def settle(self, n=25):
        return self.tick('. ' * n)

    def finish(self, key='HOME'):
        self.tick(key, exit=True)
        assert self.c.read32(self.page) == self.c.read32(self.sel) == 0
        assert self.on_calc == (key == 'APPS')
        assert not self.volume.handles and not self.volume.writes
        assert not self.allocations and self.freed == [self.request], self.freed
        used = len(self.u.mem_read(SP-128-8192, 8192).lstrip(b'\xa5'))
        assert 0 < used < 4096, used
        return used


def graph(frame):
    return frame[14*128:100*128]


def benchmark(path, *, baseline=False):
    print(path, flush=True)
    v = Surface(path, measure=True)
    first = v.settle()
    assert v.rows == 25 and v.calls == 50, (v.rows, v.calls)
    print('first view: 25 rows, 50 RPN calls,', v.blocks, 'translated blocks')
    v.blocks = 0
    v.transfers.clear()
    turned = v.tick('RIGHT')
    assert first != turned and v.rows == 25 and v.calls == 50
    area = lambda: sum((r-l+1)*(b-t+1) for l,t,r,b in v.transfers)
    print('orbit: 0 RPN calls,', v.blocks, 'blocks, LCD area', area())
    v.tick('F5')
    v.blocks = 0
    v.transfers.clear()
    calls = v.calls
    traced = v.tick('RIGHT')
    assert v.calls == calls+1
    print('trace step: 1 RPN call,', v.blocks, 'blocks, LCD area', area())
    if not baseline:
        assert area() < 4000 and traced == v.force()
    v.tick('F6')
    v.tick('F1 SIN X RP')
    v.blocks = 0
    calls = v.calls
    v.tick('ENTER')
    v.settle(24)
    print('sin(x) rebuild:', v.calls-calls, 'RPN calls,', v.blocks, 'blocks')
    # Accept either pre-cache or cached previous releases, but keep the
    # requirement strict for the actual candidate.
    assert v.calls-calls in ((25, 625) if baseline else (25,))
    assert v.finish() < 4096
    return tuple(map(graph,(first,turned)))


def check(path):
    v = Surface(path)
    screens = [v.home, v.selected]
    first = v.settle()
    screens.append(first)
    assert first == v.tick('RIGHT LEFT')
    assert first == v.tick(' '.join(['RIGHT'] * 24))
    assert v.tick('UP '*6) == v.tick('UP')
    assert v.tick('MINUS '*4) == v.tick('MINUS')
    assert v.tick('PLUS '*8) == v.tick('PLUS')
    assert v.tick('BS') == first and v.rows == 25 and v.calls == 50
    # Dropped clamped movement has no LCD transfer; software repeat reaches
    # the same elevation step and stops immediately on a FIFO release event.
    v.transfers.clear()
    v.held = KEYS['UP']
    up = v.tick('UP')
    assert up != first
    assert v.tick(advance_ms=259) == up
    up2 = v.tick(advance_ms=1)
    assert up2 != up
    up3 = v.tick(advance_ms=75)
    assert up3 != up2
    v.transfers.clear()
    assert v.tick(advance_ms=75) == up3 and not v.transfers
    v.tick('~UP')
    v.held = None
    v.transfers.clear()
    assert v.tick(advance_ms=1000) == up3 and not v.transfers
    assert v.tick('BS') == first
    shaded = v.tick('F3')
    traced = v.tick('F5 RIGHT UP')
    assert first != shaded != traced
    screens.extend((shaded, traced))
    # A canceled resample returns to the prior trace without moving its cursor.
    v.tick('F4 ON')
    assert v.rows == 30 and v.tick('RIGHT LEFT') == traced
    assert v.tick('F6 F3') == first
    first_rows = v.rows
    v.tick('F1 X X2 PLUS F2 X2 ENTER')
    paraboloid = v.settle(24)
    assert first != paraboloid and v.rows == first_rows+25
    screens.append(paraboloid)
    # At fixed fake time, a slice samples five rows. Two slices,
    # then ON: the previous 25-row mesh is still usable.
    v.tick('F4 . ON')
    assert v.rows == first_rows+35 and v.tick('BS') == paraboloid
    invalid = v.tick('F1 X PLUS ENTER')
    assert v.rows == first_rows+35 and v.tick('F6') == paraboloid
    v.tick('F1 1 SLASH 0 ENTER')
    empty = v.settle(24)
    assert empty != invalid and v.tick('F6') == paraboloid
    screens.extend((invalid, empty))
    for expr in ('1 SLASH X', '1 SLASH LP X MINUS DOT 2 RP', 'F3 1 MINUS X X2 MINUS F2 X2 RP', '7',
                 'LP LP LP LP 1 DOT 5 RP RP RP RP'):
        v.tick('F1 ' + expr + ' ENTER')
        screens.append(v.settle(24))
        v.tick('PLUS '*4+'F5')
        for key in ['LEFT']*12+['UP']*12+['RIGHT']*12:
            assert v.tick(key) == v.force(), 'dirty trace redraw differs from full redraw'
        v.tick('F6 BS')
    # Parser rejects deeper expressions; it must not exhaust the UI stack.
    saved = screens[-1]
    v.tick('F1 ' + 'LP '*15 + '1 ' + 'RP '*15 + 'ENTER')
    assert v.tick('F6') == saved
    # Check the actual pressure of a long, valid numeric literal at depth.
    v.tick('F1 ' + 'LP '*4 + '1 DOT ' + '3 '*75 + 'RP '*4 + 'ENTER')
    v.settle(24)
    used = v.finish()
    w = Surface(path, direct=True)
    assert w.settle() == first  # direct 3 shortcut
    w.tick('F2 . .')
    used = max(used, w.finish('APPS'))
    w = Surface(path)
    w.tick('ON')  # No prior surface yet. Cancel to editor; exit safely.
    assert w.rows == 0
    used = max(used, w.finish())
    # A held ON caps one scheduling slice at a single row even when
    # the test clock is fixed. Its FIFO event then cancels that mesh.
    w = Surface(path)
    w.held = KEYS['ON']
    w.tick()
    assert w.rows == 1
    w.tick('ON')
    assert w.rows == 1
    used = max(used, w.finish())
    w = Surface(path, no_memory=True)
    assert w.exited and w.request and not w.allocations and not w.freed
    print('PASS launch, edit, rotation, trace, holes, rollback, HOME/APPS; UI stack bytes', used)
    print('screen digest', hashlib.sha256(b''.join(screens)).hexdigest())
    return screens


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('elf', nargs='+')
    cli.add_argument('--baseline', help='optional earlier 3D build to compare mesh-only pixels')
    args = cli.parse_args()
    reference = benchmark(args.baseline, baseline=True) if args.baseline else None
    frames = None
    for path in args.elf:
        current = benchmark(path)
        if reference is not None:
            assert current == reference, 'non-identical sampled or rotated frame'
        actual = check(path)
        if frames is not None:
            assert frames == actual, 'non-identical 4bpp UI'
        frames = actual
