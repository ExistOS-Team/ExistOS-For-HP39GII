"""Smoke-test the linked ARM926 Calc worker. Requires unicorn 2 and pyelftools.

Run from the repository root with python3 tests/arm/calc.py build/System/sys.elf.
The UI and worker run serially at semaphore boundaries. No MMU, hardware I/O,
scheduler timing, or filesystem behavior is modeled.
"""
import struct
import sys

from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import (UC_CPU_ARM_926, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_SP, UC_ARM_REG_R0)

ENGINE = 0x3000000
TEXT = ENGINE + 0x4000
RESULT = ENGINE + 0x5000
RETURN = ENGINE + 0x6000
SP = ENGINE + 0x10000


def word(v):
    return struct.pack('<I', v)


class Calc:
    def __init__(self, path):
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u.ctl_set_cpu_model(UC_CPU_ARM_926)
        u.mem_map(0x100000, 0x400000)
        u.mem_map(0x2000000, 336 * 1024)
        u.mem_map(ENGINE, 0x10000)
        with open(path, 'rb') as src:
            elf = ELFFile(src)
            for seg in elf.iter_segments():
                if seg['p_type'] == 'PT_LOAD' and seg['p_filesz']:
                    u.mem_write(seg['p_vaddr'], seg.data())
            sym = self.sym = {s.name: s['st_value'] for s in
                              elf.get_section_by_name('.symtab').iter_symbols()}

        # Stub only platform calls. Keep the firmware allocator, Giac, RPN,
        # CalcEngine, and the 28 KiB worker stack from the linked ELF.
        for name in ['xTaskCreateStatic', 'xQueueGenericSend', 'll_get_time_ms',
                     'vTaskDelay', 'll_rtc_get_sec', 'll_enable_irq', 'll_mem_swap_size',
                     '_ZN10CalcEngine16loadVarsFromDiskEv']:
            addr = sym[name]
            u.mem_write(addr & ~1, bytes.fromhex('01207047' if addr & 1
                                                  else '0100a0e31eff2fe1'))
        u.mem_write(sym['OnChipMemorySize'], word(336 * 1024))
        for p in range(sym['__ctors_start__'], sym['__ctors_end__'], 4):
            addr = self.read32(p)
            if addr:
                self.call(addr)
        self.call(sym['_ZN10CalcEngineC1Ev'], ENGINE)
        assert self.call(sym['_ZN10CalcEngine5startEv'], ENGINE)
        self.stack = sym['g_cas_stack']
        u.mem_write(self.stack, b'\xa5' * 28672)
        u.reg_write(UC_ARM_REG_SP, self.stack + 28672)
        u.reg_write(UC_ARM_REG_R0, ENGINE)
        self.worker(sym['_ZN10CalcEngine10workerLoopEv'])

    def read32(self, addr):
        return struct.unpack('<I', self.u.mem_read(addr, 4))[0]

    def run(self, addr, stop):
        u = self.u
        try:
            u.emu_start(addr, stop, timeout=15_000_000)
            assert u.reg_read(UC_ARM_REG_PC) == stop, 'timeout'
        except Exception:
            print('PC LR SP', *(hex(u.reg_read(r)) for r in
                                (UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP)))
            raise

    def call(self, addr, *args, stack=b''):
        u = self.u
        u.reg_write(UC_ARM_REG_SP, SP - 128)
        if stack:
            u.mem_write(SP - 128, stack)
        u.reg_write(UC_ARM_REG_LR, RETURN)
        for i, arg in enumerate(args):
            u.reg_write(UC_ARM_REG_R0 + i, arg)
        self.run(addr, RETURN)
        return u.reg_read(UC_ARM_REG_R0)

    def worker(self, entry=None):
        u = self.u
        if entry is None:
            u.context_restore(self.saved)
            u.reg_write(UC_ARM_REG_R0, 1)
            entry = u.reg_read(UC_ARM_REG_LR)
            # Interworking veneers can leave an ARM LR even for Thumb callers.
        self.run(entry, self.sym['xQueueSemaphoreTake'] & ~1)
        self.saved = u.context_save()
        assert u.mem_read(self.stack, 128) == b'\xa5' * 128, 'CAS stack exhausted'

    def evaluate(self, expr):
        self.u.mem_write(TEXT, expr.encode() + b'\0')
        assert self.call(self.sym['_ZN10CalcEngine9beginEvalEPKcbb'], ENGINE, TEXT, 0, 0)
        self.worker()
        assert self.call(self.sym['_ZN10CalcEngine14takeEvalResultEP14CalcEvalResult'],
                         ENGINE, RESULT)
        out = self.u.mem_read(RESULT+1, 256).split(b'\0')[0].decode()
        print(expr, '=>', out, flush=True)
        return out


    def plot(self, text, span=6.5, reuse=False, cancel=False):
        self.u.mem_write(TEXT, text.encode() + b'\0')
        args = struct.pack('<4d3I', -span, span, -2.5, 2.5, 256, 0, reuse)
        assert self.call(self.sym['_ZN10CalcEngine16beginPlotCompileEPKcbddddiib'],
                         ENGINE, TEXT, 0, stack=args)
        if cancel:
            self.call(self.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
        self.worker()
        p = self.call(self.sym['_ZN10CalcEngine14takePlotResultEv'], ENGINE)
        assert p
        data = self.u.mem_read(p, 120 + 3136)
        valid, fast, implicit, aborted = data[4:8]
        assert bool(aborted) == cancel
        assert bool(valid) != cancel, data[8:72]
        assert struct.unpack_from('<d', data, 72)[0] == -span
        return fast, implicit, data[120:], struct.unpack_from('<ff', data, 112)

    def root(self):
        args = struct.pack('<3d', -3., 3., 1.)
        assert self.call(self.sym['_ZN10CalcEngine13beginPlotRootEbbddd'],
                         ENGINE, 0, 0, stack=args)
        self.worker()
        assert self.call(self.sym['_ZN10CalcEngine12takePlotRootEP14CalcRootResult'],
                         ENGINE, RESULT)
        data = self.u.mem_read(RESULT, 24)
        assert data[1] and not data[2]
        return struct.unpack_from('<dd', data, 8)


def smoke(calc):
    for expr, expected in [
        ('x+x', '2*x'),
        ('int(sqrt(1-x^2),x,0,1)', '1/4*pi'),
        ('rref([[1,2],[3,4]])', '[[1,0],[0,1]]'),
        ('rref([[2,3,4],[0,0,0]])', '[[1,3/2,2],[0,0,0]]'),
        ('rref([[0,1,2],[0,0,2]])', '[[0,1,0],[0,0,1]]'),
        ('rref([[sqrt(6),sqrt(10)],[sqrt(15),5]])', '[[1,1/3*sqrt(15)],[0,0]]'),
        ('rref([[-sqrt(2),1],[0,0]])', '[[1,-1/2*sqrt(2)],[0,0]]'),
        ('rref([[sqrt(2),sqrt(3),sqrt(5),sqrt(7)],[1,2,3,4],[1,3,4,5],[2,3,4,5]])',
         '[[1,0,0,0],[0,1,0,0],[0,0,1,0],[0,0,0,1]]'),
        ('rref([[1/2,3/4],[0,1]])', '[[1,0],[0,1]]'),
        ('rref([[x,2],[0,1]])', '[[1,0],[0,1]]'),
    ]:
        assert calc.evaluate(expr) == expected
    assert 'Error' in calc.evaluate('rref([])')
    assert calc.evaluate('42') == '42'
    for expr in ('1+', '1+*2', '1+2+3+4+5+6+7+8+9+10+*4'):
        assert 'syntax error' in calc.evaluate(expr)
        assert calc.u.mem_read(RESULT, 1)[0] == 1
        assert calc.evaluate('ans') == '42'
    assert calc.evaluate('i*i') == '-1'
    assert calc.evaluate('2**5') == '32'
    assert calc.evaluate('sqrt(-1)') == 'i'
    assert calc.evaluate('f(x):=x^2').strip() == '(x)->x^2'
    assert calc.evaluate('f(4)') == '16'
    assert len(calc.evaluate('120!')) == 199
    fast, implicit, _, (lo, hi) = calc.plot('y=2000000+x')
    assert fast and not implicit and lo < 2000000 < hi
    eq = 'x^2+y^2=1'
    fast, implicit, original, _ = calc.plot(eq)
    assert fast and implicit and any(original)
    x, y = calc.root()
    assert abs(x-1) < 1e-8 and y == 0
    _, _, scaled, _ = calc.plot(eq, span=4, reuse=True)
    assert scaled != original and any(scaled)
    calc.plot(eq, reuse=True, cancel=True)
    assert calc.plot(eq, reuse=True)[2] == original
    assert calc.evaluate('1+1') == '2'
    assert calc.evaluate('rref([[50000,1],[1,50000]])') == '[[1,0],[0,1]]'
    assert calc.plot('max(x,-2)+y=1')[:2] == (0, 1)
    x, y = calc.root()
    assert abs(x-1) < 1e-8 and y == 0
    # A truncated variable label must not be used to purge a shorter name.
    for n in (23, 24):
        assert calc.evaluate('a'*n + ':=' + str(n)) == str(n)
    assert calc.call(calc.sym['_ZN10CalcEngine13beginListVarsEv'], ENGINE)
    calc.worker()
    assert calc.call(calc.sym['_ZN10CalcEngine12takeVarsListEP11CalcVarList'], ENGINE, RESULT)
    labels = {}
    for i in range(calc.read32(RESULT)):
        item = calc.u.mem_read(RESULT + 4 + i * 73, 73)
        labels[bytes(item[:24]).split(b'\0')[0]] = item[72]
    assert labels[b'a'*23] == 0 and labels[b'a'*20+b'...'] == 1
    print('PASS ARM Calc worker, CAS, plot, resample, root, cancel and recovery')


if __name__ == '__main__':
    calc = Calc(sys.argv[1])
    if len(sys.argv) == 2:
        smoke(calc)
    for expr in sys.argv[2:]:
        calc.evaluate(expr)
