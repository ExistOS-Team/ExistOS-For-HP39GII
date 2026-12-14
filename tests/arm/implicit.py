"""ARM926 implicit curves via the real worker and APPS → SYMB → PLOT.
--baseline compares all bytes against the previous same-compiler firmware.
Translation blocks are not cycles, NAND reads, or real display latency.
"""
import argparse
import hashlib
import struct

from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0
from calc import Calc, ENGINE, TEXT
from table import probe


CASES = ['x^2+y^2=1', '4*x^2+y^2=4', 'sin(x)=cos(y)', 'x*y=1', 'x=y',
         'x=1', 'x^2+y^2=0', '1/x=y', 'sqrt(1-x^2)=y',
         'x^2-2*x*y+y^2=1', 'sin(x*y)=0.5']
KEYS = ('SYMB ENTER F1 X X2 PLUS F3 X2 F4 1 ENTER . PLOT . . RIGHT UP '
        'F2 . . F3 . . F1 RIGHT . . NUM F6')


def cancel(c):
    # Interrupt a mixed expression after sampling has begun, not just a
    # request waiting in the mailbox. Resume at exactly the paused entry.
    expr = CASES[-1]
    original = c.plot(expr)
    u = c.u
    u.mem_write(TEXT, expr.encode()+b'\0')
    args = struct.pack('<4d3I', -6.5, 6.5, -2.5, 2.5, 256, 0, 1)
    assert c.call(c.sym['_ZN10CalcEngine16beginPlotCompileEPKcbddddiib'],
                  ENGINE, TEXT, 0, stack=args)
    entry = c.sym['sin']
    hits = 0

    def pause(uc, addr, size, data):
        nonlocal hits
        hits += 1
        if hits == 193:
            uc.emu_stop()

    hook = u.hook_add(UC_HOOK_CODE, pause, begin=entry & ~1, end=entry & ~1)
    u.ctl_flush_tb()
    u.context_restore(c.saved)
    u.reg_write(UC_ARM_REG_R0, 1)
    u.emu_start(u.reg_read(UC_ARM_REG_LR), c.sym['xQueueSemaphoreTake'] & ~1,
                timeout=15_000_000)
    assert hits == 193
    paused = u.context_save()
    pc = u.reg_read(UC_ARM_REG_PC)
    u.hook_del(hook)
    c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
    u.context_restore(paused)
    c.worker(pc | (entry & 1))
    p = c.call(c.sym['_ZN10CalcEngine14takePlotResultEv'], ENGINE)
    assert p and not u.mem_read(p+4, 1)[0] and u.mem_read(p+7, 1)[0]
    assert not c.read32(p+120), 'interrupted bitmap escaped'
    assert c.plot(expr, reuse=True) == original


def worker(path):
    c = Calc(path)
    count = 0

    def block(uc, addr, size, data):
        nonlocal count
        count += 1

    hook = c.u.hook_add(UC_HOOK_BLOCK, block)
    c.u.ctl_flush_tb()
    outputs, costs = [], []
    for expr in CASES:
        assert c.plot(expr)[:2] == (1, 1)
        count = 0
        fast, implicit, bits, bounds = c.plot(expr, span=6, reuse=True)
        costs.append(count)
        assert (fast, implicit) == (1, 1) and any(bits)
        outputs.append(bits + struct.pack('<ff', *bounds))
    c.u.hook_del(hook)
    for expr in ('1/x=0', 'x^2+y^2=-1'):
        c.plot(expr, error=b'No curve in view')
    fast, implicit, bits, bounds = c.plot('max(x,-2)+y=1')
    assert (fast, implicit) == (0, 1) and any(bits)
    outputs.append(bits + struct.pack('<ff', *bounds))
    cancel(c)
    c.shutdown()
    return costs, outputs


def measure(path):
    costs, data = worker(path)
    ticks = probe(path, KEYS)
    frames = [t.pixels for t in ticks]
    assert len({frames[j] for j in (14, 15, 16, 19, 22, 26, 27)}) == 7
    # Each group includes the key and any subsequent idle/service ticks.
    ui = [sum(t.blocks for t in ticks[a:b]) for a, b in
          ((10, 15), (17, 20), (20, 23), (24, 27))]
    print('work', sum(costs), 'keys', ui, 'sum', sum(ui),
          'frames', len(frames), hashlib.sha256(b''.join(frames)).hexdigest()[:16],
          'bitmap+bounds', hashlib.sha256(b''.join(data)).hexdigest()[:16])
    return costs, ui, frames, data


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('firmware')
    ap.add_argument('--baseline')
    args = ap.parse_args()
    new = measure(args.firmware)
    if args.baseline:
        old = measure(args.baseline)
        assert old[2:] == new[2:], 'frame, bitmap or range drift'
        for expr, a, b in zip(CASES, old[0], new[0]):
            print('%-18s %7d -> %7d %.2fx' % (expr, a, b, a/b))
        assert sum(new[0])*2 < sum(old[0])
        assert all(b < a for a, b in zip(old[1], new[1]))
    print('PASS implicit worker, Giac fallback, live cancel, trace, zoom, pan and NUM')
