"""Smoke-test the linked ARM926 Calc worker. Requires unicorn 2 and pyelftools.

Run from the repository root with python3 tests/arm/calc.py build/System/sys.elf.
The UI and worker run serially at semaphore boundaries. No MMU, hardware I/O,
scheduler timing or physical media is modeled. The storage tests run the
linked snapshot implementation on a RAM-backed FatFs API substitute.
"""
import math
import struct
import sys

from fatfs import FatFs, PRIMARY
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_CPU_ARM_926, UC_ARM_REG_LR, UC_ARM_REG_PC,
                               UC_ARM_REG_SP, UC_ARM_REG_R0)

ENGINE = 0x3000000
TEXT = ENGINE + 0x4000
RESULT = ENGINE + 0x5000
RETURN = ENGINE + 0x6000
SP = ENGINE + 0x10000
INDEX, READ, SAVE, CLEAR = range(4)
GRID_BAD_SHAPE, GRID_BAD_CELL, GRID_TOO_LONG, GRID_IO = range(1, 5)
GRID_CANCELLED, GRID_RESTORE_FAILED, GRID_SLOT_LIMIT = range(5, 8)
GRID = struct.Struct('<6B9s' + '26s' * 25)


def word(v):
    return struct.pack('<I', v)


class Calc:
    grid_layout = GRID

    def __init__(self, path, snapshot=None, *, volume=None, ui=False):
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
        stubs = ['xTaskCreateStatic', 'xQueueGenericSend', 'll_get_time_ms',
                 'vTaskDelay', 'll_rtc_get_sec', 'll_enable_irq', 'll_mem_swap_size']
        if snapshot is not None:
            assert volume is None
            volume = FatFs({PRIMARY: snapshot})
        self.volume = volume
        if volume is None:
            stubs.append('_ZN10CalcEngine16loadVarsFromDiskEv')
        else:
            # Keep the real CRC/dual-slot code and hook only FatFs calls.
            stubs.append('SystemFSIsMounted')
            volume.install(self)
        for name in stubs:
            addr = sym[name]
            u.mem_write(addr & ~1, bytes.fromhex('01207047' if addr & 1
                                                  else '0100a0e31eff2fe1'))
        u.mem_write(sym['OnChipMemorySize'], word(336 * 1024))
        for p in range(sym['__ctors_start__'], sym['__ctors_end__'], 4):
            addr = self.read32(p)
            if addr:
                self.call(addr)
        if ui:
            # keypad.py lets the actual desktop launch and own this engine.
            assert volume is not None
            return
        self.call(sym['_ZN10CalcEngineC1Ev'], ENGINE)
        assert self.call(sym['_ZN10CalcEngine5startEv'], ENGINE)
        self.stack = sym['g_cas_stack']
        u.mem_write(self.stack, b'\xa5' * 28672)
        u.reg_write(UC_ARM_REG_SP, self.stack + 28672)
        u.reg_write(UC_ARM_REG_R0, ENGINE)
        u.reg_write(UC_ARM_REG_LR, RETURN)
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

    def shutdown(self):
        # UI requests stop and blocks on done. Resume the worker to save
        # variables and return, without modeling RTOS task destruction.
        u = self.u
        u.reg_write(UC_ARM_REG_SP, SP - 128)
        u.reg_write(UC_ARM_REG_R0, ENGINE)
        self.run(self.sym['_ZN10CalcEngine4stopEv'], self.sym['xQueueSemaphoreTake'] & ~1)
        u.context_restore(self.saved)
        u.reg_write(UC_ARM_REG_R0, 1)
        self.run(u.reg_read(UC_ARM_REG_LR), RETURN)
        if self.volume is not None:
            assert not self.volume.handles
            return self.volume.committed

    def evaluate(self, expr):
        self.u.mem_write(TEXT, expr.encode() + b'\0')
        assert self.call(self.sym['_ZN10CalcEngine9beginEvalEPKcbb'], ENGINE, TEXT, 0, 0)
        self.worker()
        assert self.call(self.sym['_ZN10CalcEngine14takeEvalResultEP14CalcEvalResult'],
                         ENGINE, RESULT)
        out = self.u.mem_read(RESULT+1, 256).split(b'\0')[0].decode()
        print(expr, '=>', out, flush=True)
        return out

    def grid(self, cmd, name, values=(), *, error=0, cancel=False):
        matrix = name[0] == 'M'
        slot = int(name[1]) - 1
        stride = 5 if matrix else 1
        cols = len(values[0]) if values else 0
        cells = [b''] * 25
        for r, row in enumerate(values):
            assert len(row) == cols <= stride
            for c, val in enumerate(row):
                cells[r * stride + c] = str(val).encode()
                assert len(cells[r * stride + c]) < (self.grid_layout.size - 15) // 25
        payload = self.grid_layout.pack(cmd, matrix, slot, len(values), cols, 0, b'', *cells)
        self.u.mem_write(TEXT, payload)
        assert self.call(self.sym['_ZN10CalcEngine9beginGridERK8CalcGridb'], ENGINE, TEXT, 0)
        if cancel:
            self.call(self.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
        self.worker()
        assert self.call(self.sym['_ZN10CalcEngine8takeGridEP8CalcGrid'], ENGINE, TEXT)
        op, kind, idx, rows, cols, status, sizes, *cells = self.grid_layout.unpack(
            self.u.mem_read(TEXT, self.grid_layout.size))
        assert (op, kind, idx) == (cmd, matrix, slot)
        assert status == error, (cmd, name, status)
        if error:
            # takeGrid updates only the error byte in the editor's draft.
            assert self.u.mem_read(TEXT + 6, self.grid_layout.size - 6) == payload[6:]
        if cmd == INDEX:
            return sizes
        if cmd == READ and not error:
            return [[cells[r * stride + c].split(b'\0')[0].decode()
                     for c in range(cols)] for r in range(rows)]

    def plot(self, text, span=6.5, reuse=False, cancel=False, slot=0, error=None):
        self.u.mem_write(TEXT, text.encode() + b'\0')
        args = struct.pack('<4d3I', -span, span, -2.5, 2.5, 256, slot, reuse)
        assert self.call(self.sym['_ZN10CalcEngine16beginPlotCompileEPKcbddddiib'],
                         ENGINE, TEXT, 0, stack=args)
        if cancel:
            self.call(self.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
        self.worker()
        p = self.call(self.sym['_ZN10CalcEngine14takePlotResultEv'], ENGINE)
        assert p
        data = self.u.mem_read(p, 128)
        assert self.read32(p) == slot
        valid, fast, implicit, aborted = data[4:8]
        assert bool(aborted) == cancel
        assert bool(valid) == (not cancel and error is None), data[8:72]
        if error:
            assert data[8:72].split(b'\0')[0] == error, data[8:72]
        assert struct.unpack_from('<d', data, 72)[0] == -span
        bits = b''
        bits_ptr = struct.unpack_from('<I', data, 120)[0]
        if not implicit or not valid:
            assert bits_ptr == 0
        else:
            assert bits_ptr != 0
            bits = bytes(self.u.mem_read(bits_ptr, 3136))
        return fast, implicit, bits, struct.unpack_from('<ff', data, 112)

    def root(self, intersection=False, slot1=0, slot2=1):
        args = struct.pack('<II3d', 0, 0, -3., 3., 1.)
        assert self.call(self.sym['_ZN10CalcEngine21beginPlotRootForSlotsEbiibddd'],
                         ENGINE, int(intersection), slot1, slot2, stack=args)
        self.worker()
        assert self.call(self.sym['_ZN10CalcEngine12takePlotRootEP14CalcRootResult'],
                         ENGINE, RESULT)
        data = self.u.mem_read(RESULT, 24)
        assert data[1] and not data[2]
        return struct.unpack_from('<dd', data, 8)


def smoke(calc):
    # Exercise the linked decimal formatter at the signed limits. Guard the
    # byte after the terminator, even for single digits and zero.
    for value in (-2**31, -1000000000, -1, 0, 9, 10, 2**31-1):
        calc.u.mem_write(TEXT, b'!' * 16)
        n = calc.call(calc.sym['_ZN4giac10sprint_intEPci'], TEXT, value & 0xffffffff)
        expect = str(value).encode()
        assert n == len(expect) and calc.u.mem_read(TEXT, n+2) == expect + b'\0!'

    # Exercise the UI's numeric form parser with the target's soft-float libm and strtod.
    for text, expected in [('sin(30)', 0.5), ('pi/2', math.pi/2), ('1e-25', 1e-25),
                           ('1e-400', None), ('1e309', None), ('0e-999', 0),
                           ('1.2.3', None), ('sign(exp(1000))', None), ('0^0', None)]:
        calc.u.mem_write(TEXT, text.encode() + b'\0')
        ok = calc.call(calc.sym['_Z21calcEvalSimpleNumericPKcbPd'], TEXT, 1, RESULT)
        assert bool(ok) == (expected is not None), text
        if ok:
            value, = struct.unpack('<d', calc.u.mem_read(RESULT, 8))
            assert math.isclose(value, expected, rel_tol=1e-12), (text, value)
    for expr, expected in [
        ('x+x', '2*x'),
        ('1e −25', '1e-25'),
        ('rref([[1/2,-3*sqrt(2)/4,1/3]])', '[[1,-3/2*sqrt(2),2/3]]'),
        ('rref([[1/2,1/3,1/4],[0,1/6,1/3]])', '[[1,0,-5/6],[0,1,2]]'),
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
    assert calc.evaluate('170!') == 'Result too long - use ans'
    assert calc.u.mem_read(RESULT, 1)[0] == 5
    assert calc.evaluate('ans/170!') == '1'
    calc.u.mem_write(TEXT, b'1'*192 + b'\0')
    assert not calc.call(calc.sym['_ZN10CalcEngine9beginEvalEPKcbb'], ENGINE, TEXT, 0, 0)
    calc.u.mem_write(TEXT, b'6*7\0')
    assert calc.call(calc.sym['_ZN10CalcEngine9beginEvalEPKcbb'], ENGINE, TEXT, 0, 0)
    calc.worker()
    assert not calc.call(calc.sym['_ZN10CalcEngine13beginListVarsEv'], ENGINE)
    assert calc.call(calc.sym['_ZN10CalcEngine14takeEvalResultEP14CalcEvalResult'], ENGINE, RESULT)
    assert calc.evaluate('ans') == '42'
    fast, implicit, _, (lo, hi) = calc.plot('y=2000000+x')
    assert fast and not implicit and lo < 2000000 < hi
    # Constant RPN programs should fill the same 256 columns, including
    # complete domain failure, and a later plot must recover normally.
    calc.plot('sqrt(-1)', error=b'No real points in range')
    fast, implicit, _, bounds = calc.plot('(-2)^3')
    assert fast and not implicit and bounds == (-10.0, -6.0)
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
    assert calc.evaluate('rref([[2*sqrt(3),1/2],[1,sqrt(3)]])') == '[[1,0],[0,1]]'
    # PlotVarGuard: stored user variable x must not shadow plot variable during Giac fallback.
    assert calc.evaluate('x:=5') == '5'
    assert calc.evaluate('y:=7') == '7'
    calc.plot('diff(x^3,x)', cancel=True)
    calc.plot('diff(x^3,x)+', error=b'Syntax error')
    assert calc.evaluate('x+y') == '12'
    assert calc.plot('diff(x^3,x)')[:2] == (1, 0)
    assert calc.plot('max(x,-2)+y=1')[:2] == (0, 1)
    assert abs(calc.root()[0] - 1) < 1e-8
    assert calc.evaluate('x') == '5'
    assert calc.evaluate('y') == '7'
    assert calc.evaluate('purge(y)') != ''
    assert calc.evaluate('purge(x)') != ''
    # Post-Giac implicit detection & RPN recompile from stored variable.
    assert calc.evaluate('g:=x^2+y^2-1') == 'x^2+y^2-1'
    assert calc.plot('g')[:2] == (1, 1)
    assert calc.evaluate('purge(g)') != ''
    # Explicit + implicit intersection (circle x^2+y^2=1 and line y=x near x=1).
    assert calc.plot('x^2+y^2=1', slot=2)[:2] == (1, 1)
    assert calc.plot('x', slot=3)[:2] == (1, 0)
    ix, iy = calc.root(intersection=True, slot1=2, slot2=3)
    assert abs(ix - math.sqrt(0.5)) < 1e-6 and abs(iy - math.sqrt(0.5)) < 1e-6
    rx, ry = calc.root(intersection=True, slot1=3, slot2=2)
    assert abs(rx - ix) < 1e-8 and abs(ry - iy) < 1e-8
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


def snapshots(path):
    calc = Calc(path, b"a\t3\nb\t1/2\n")
    assert calc.evaluate("a+b") == "7/2"
    # Overwriting via '=' does not grow the symbol table.
    assert calc.evaluate("a=4") == "4"
    data = calc.shutdown()
    assert data and b"a\t4\n" in data and b"b\t1/2\n" in data
    calc = Calc(path, data)
    assert calc.evaluate("a+b") == "9/2"
    assert calc.shutdown() is None
    calc = Calc(path, b'')
    assert calc.evaluate("f(x):=x^2").strip() == "(x)->x^2"
    assert calc.evaluate("mat1:=[[1,2],[3,4]]") == "[[1,2],[3,4]]"
    assert calc.evaluate("x:=5") == "5"
    assert calc.evaluate("y:=7") == "7"
    calc = Calc(path, calc.shutdown())
    assert calc.evaluate("f(3)") == "9"
    assert calc.evaluate("det(mat1)") == "-2"
    assert calc.plot("diff(x^3,x)")[:2] == (1, 0)
    assert calc.evaluate("x+y") == "12"
    assert calc.shutdown() is None
    print("PASS ARM variable snapshot round trip and unchanged exit")


def grids(path):
    calc = Calc(path, b'')
    for name in ('M1', 'L9'):
        assert calc.grid(INDEX, name) == bytes(9)
    assert calc.grid(READ, 'M1') == [['', ''], ['', '']]
    assert calc.grid(READ, 'L9') == [['']]
    matrix = [['1', '2'], ['3', '4']]
    column = [['3'], ['7'], ['8']]
    calc.grid(SAVE, 'M1', matrix)
    calc.grid(SAVE, 'L9', [['sqrt(9)'], [''], ['7'], ['4*2']])
    assert calc.grid(INDEX, 'M1') == bytes([2 * 8 + 2]) + bytes(8)
    assert calc.grid(INDEX, 'L9') == bytes(8) + bytes([3])
    assert calc.evaluate('det(M1)') == '-2'
    assert calc.evaluate('mean(L9)') == '6'
    assert calc.grid(READ, 'M1') == matrix
    assert calc.grid(READ, 'L9') == column
    original = calc.volume.committed
    assert original
    for invalid in ('1+', '1,2', 'purge(M1)', 'a:=42', '1/**2', '1//2', '1/0', '0/0'):
        calc.grid(SAVE, 'M1', [['9', '8'], ['7', invalid]], error=GRID_BAD_CELL)
    # 2^90 now reopens losslessly as a 25-character explicit hexadecimal
    # cell. Reject the first positive power that needs 26 characters.
    calc.grid(SAVE, 'M1', [['2^92']], error=GRID_TOO_LONG)
    calc.grid(SAVE, 'L9', [['']], error=GRID_BAD_CELL)
    assert calc.volume.writes == 2
    assert calc.grid(READ, 'M1') == matrix
    calc.volume.fail_save = True
    attempts = calc.volume.writes
    calc.grid(SAVE, 'L9', [['42']], error=GRID_IO)
    calc.grid(CLEAR, 'M1', error=GRID_IO)
    calc.grid(SAVE, 'M2', [['7']], error=GRID_IO)
    assert calc.grid(INDEX, 'M2')[1] == 0
    assert calc.volume.writes == attempts + 3
    assert calc.volume.committed == original
    assert calc.evaluate('mean(L9)') == '6'
    assert calc.evaluate('det(M1)') == '-2'
    calc.volume.fail_save = False
    calc = Calc(path, calc.shutdown())
    assert calc.grid(READ, 'M1') == matrix
    assert calc.grid(READ, 'L9') == column
    assert calc.evaluate('M1:=[[5,6,7]]') == '[[5,6,7]]'
    assert calc.grid(INDEX, 'M1')[0] == 8 + 3
    assert calc.grid(READ, 'M1') == [['5', '6', '7']]
    assert calc.evaluate('L9:=17') == '17'
    assert calc.grid(INDEX, 'L9')[8] == 255
    calc.grid(READ, 'L9', error=GRID_BAD_SHAPE)
    calc.grid(CLEAR, 'M1')
    assert calc.grid(INDEX, 'M1')[0] == 0
    # The serialized value exceeds the normal 191-byte expression limit.
    dense = [[str(10000000 + r * 5 + c) for c in range(5)] for r in range(5)]
    calc.grid(SAVE, 'M9', dense)
    assert calc.grid(READ, 'M9') == dense
    calc = Calc(path, calc.shutdown())
    assert calc.grid(INDEX, 'M9') == bytes(8) + bytes([5 * 8 + 5])
    assert calc.grid(READ, 'M9') == dense
    assert calc.evaluate('L9') == '17'
    calc.grid(CLEAR, 'M9')
    assert calc.grid(INDEX, 'M9') == bytes(9)
    calc.grid(CLEAR, 'L9')
    full = [[str(i - 12)] for i in range(24)]
    calc.grid(SAVE, 'L1', full)
    assert calc.grid(INDEX, 'L1')[0] == 24
    calc.grid(SAVE, 'L1', full + [['0']], error=GRID_BAD_CELL)
    assert calc.grid(READ, 'L1') == full
    calc.grid(CLEAR, 'L1')
    assert calc.shutdown() == b''
    c = Calc(path, volume=FatFs())
    data = [['1.000000000001', '1234567890.0123', '1/3'], ['1e-12', '0.1234567890123', '-0.01']]
    c.grid(SAVE, 'M2', data)
    assert c.grid(READ, 'M2') == data
    c.grid(SAVE, 'L3', [['1.4+1.1'], ['1.0/3'], ['2^60']])
    lst = c.grid(READ, 'L3')
    assert abs(float(lst[0][0]) - 2.5) < 1e-13 and abs(float(lst[1][0]) - 1/3) < 1e-13
    assert lst[2][0] == str(2**60)
    assert c.evaluate('q:=1.000000000001')
    v = FatFs(c.volume.files)
    c.shutdown()
    assert b'q\t1.000000000001\n' in c.volume.committed
    c = Calc(path, volume=v)
    assert c.grid(READ, 'M2') == data
    assert c.grid(READ, 'L3') == lst
    huge = [['12345678901234567890']*5 for _ in range(5)]
    c.grid(SAVE, 'M2', huge, error=GRID_SLOT_LIMIT)
    assert c.grid(READ, 'M2') == data and not v.writes
    c.grid(SAVE, 'M4', [['2^90', '2^91', '-2^87']])
    editable = [['0x%X' % (2**90), '0x%X' % (2**91), '-0x%X' % (2**87)]]
    assert all(len(cell) == 25 for cell in editable[0])
    assert c.grid(READ, 'M4') == editable
    c.grid(SAVE, 'M4', editable)
    c.grid(SAVE, 'M4', [['-2^88']], error=GRID_TOO_LONG)
    assert c.evaluate('M4') == '[[%d,%d,%d]]' % (2**90, 2**91, -(2**87))
    c.shutdown()
    r = Calc(path, volume=FatFs(c.volume.files))
    assert r.grid(READ, 'M4') == editable
    assert r.shutdown() is None and not r.volume.writes
    print('PASS ARM grid storage, CAS, rollback and long matrix reload')


def grid_failures(path):
    from fatfs import ALTERNATE, TEMP, snapshot
    good = snapshot(1, b'M1\t[[41]]\n')
    newer = snapshot(2, b'M1\t[[42]]\n')
    faults = [
        ({PRIMARY: good}, PRIMARY),
        ({PRIMARY: good, ALTERNATE: newer}, ALTERNATE),
        ({PRIMARY: b'#Calc1 '}, None),
        ({ALTERNATE: newer[:-1]}, None),
        ({TEMP: b'broken'}, None),
    ]
    for bad in (b'broken\n', b'M1\t[[1]]\nM1\t[[2]]\n', b'x\t\x00\n',
                b'bad\t1+\n', b'L2\t1\t2\n', b'L2\t\n'):
        faults.append(({PRIMARY: snapshot(3, b'z\t7\n' + bad)}, None))
    for files, error in faults:
        v = FatFs(files)
        v.read_error = error
        c = Calc(path, volume=v)
        v.read_error = None
        c.grid(INDEX, 'M1', error=GRID_RESTORE_FAILED)
        c.grid(READ, 'L1', error=GRID_RESTORE_FAILED)
        c.grid(SAVE, 'L1', [['7']], error=GRID_RESTORE_FAILED)
        c.grid(CLEAR, 'M1', error=GRID_RESTORE_FAILED)
        assert c.evaluate('z') == 'z'  # no partially restored prefix
        assert c.evaluate('q:=7') == '7'
        assert c.shutdown() is None and not v.writes and v.files == files
    for files in ({PRIMARY: good, ALTERNATE: newer[:-1]},
                  {TEMP: b'M1\t[[41]]\r\n'}, {PRIMARY: b'M1\t[[41]]'}):
        c = Calc(path, volume=FatFs(files))
        assert c.grid(READ, 'M1') == [['41']]
        assert c.shutdown() is None
    v = FatFs()
    c = Calc(path, volume=v)
    assert c.grid(INDEX, 'M1') == bytes(9)
    c.grid(SAVE, 'M1', [['41']])
    assert v.files == {PRIMARY: good}
    c.grid(SAVE, 'M1', [['42']], cancel=True, error=GRID_CANCELLED)
    assert c.grid(READ, 'M1') == [['41']] and v.files == {PRIMARY: good}
    for cut in (0, 1, 24, 25, len(newer)-1):
        v.short_write = cut
        c.grid(SAVE, 'M1', [['42']], error=GRID_IO)
        assert c.grid(READ, 'M1') == [['41']]
        reopened = Calc(path, volume=FatFs(v.files))
        assert reopened.grid(READ, 'M1') == [['41']]
        assert reopened.shutdown() is None
    v.short_write = None
    c.grid(SAVE, 'M1', [['42']])
    assert v.files == {PRIMARY: good, ALTERNATE: newer}
    c.evaluate('M1:=2^2000')
    c.grid(SAVE, 'L1', [['5']], error=GRID_SLOT_LIMIT)
    assert c.grid(INDEX, 'L1') == bytes(9)
    writes = v.writes
    c.shutdown()
    assert v.writes == writes and v.files == {PRIMARY: good, ALTERNATE: newer}
    c = Calc(path, volume=FatFs(v.files))
    assert c.grid(READ, 'M1') == [['42']]
    c.grid(CLEAR, 'M1')
    c = Calc(path, volume=FatFs(c.volume.files))
    assert c.grid(INDEX, 'M1') == bytes(9)
    assert c.shutdown() is None
    print('PASS ARM restore errors, malformed payloads, cancel, power cuts and oversized CAS slot')


if __name__ == '__main__':
    calc = Calc(sys.argv[1])
    if len(sys.argv) == 2:
        smoke(calc)
        snapshots(sys.argv[1])
        grids(sys.argv[1])
        grid_failures(sys.argv[1])
    for expr in sys.argv[2:]:
        calc.evaluate(expr)
