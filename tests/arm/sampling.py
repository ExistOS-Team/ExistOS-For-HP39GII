"""Compare two linked ARM926 explicit-plot sampling paths, including Auto Y.

Run python3 -B tests/arm/sampling.py old/sys.elf new/sys.elf.
Unicorn blocks are a work proxy, not cycles or wall time. No ROM paging,
framebuffer rendering, scheduling or NAND I/O is modeled.
"""
from calc import Calc, ENGINE, TEXT, RESULT, SP
from unicorn import UC_HOOK_BLOCK
import struct
import sys

CASES = ('x', '-x', 'x^2', 'sin(x)', 'cos(x)', '1/x', 'tan(x)', 'sqrt(x)',
         'sqrt(4-x^2)', 'sin(x)*cos(2*x)', 'abs(x)', '3')


def measure(path):
    c = Calc(path)
    u = c.u
    kernel = c.sym.get('_ZNK10CalcEngine12evalPlotFastEddibP12CalcPlotDataiPm') or c.sym['_ZNK10CalcEngine12evalPlotFastEddibP12CalcPlotDataiPf']
    fit = (c.sym.get('_ZN10CalcEngine17computeAutoYRangeER12CalcPlotDataPf')
           or c.sym.get('_ZL18calcPlotAutoYRangeR12CalcPlotDataPm')
           or c.sym['_ZL18calcPlotAutoYRangeR12CalcPlotDataPf'])
    soft = {v & ~1 for k, v in c.sym.items() if k.startswith('__aeabi_fcmp')}
    blocks = comparisons = 0

    def block(uc, address, size, data):
        nonlocal blocks, comparisons
        blocks += 1
        comparisons += address in soft

    u.hook_add(UC_HOOK_BLOCK, block)
    u.ctl_flush_tb()
    results = []
    total = total_fit = total_cmp = high_water = 0
    print(path)
    for expr in CASES:
        fast, implicit, _, _ = c.plot(expr)
        assert fast and not implicit, expr
        u.mem_write(TEXT, bytes(2048))
        lo, hi = struct.unpack('<II', struct.pack('<d', -6.5))
        # UI resampling: 256 columns, radians, slot 0, caller-owned scratch.
        stack = struct.pack('<d5I', 6.5, 256, 0, TEXT, 0, RESULT)
        # Calc.call sets SP to SP - 128. A fill pattern below this point
        # measures touched bytes of this call, not the complete UI task.
        u.mem_write(SP - 128 - 4096, b'\xa5' * 4096)
        blocks = 0
        assert c.call(kernel, ENGINE, 0, lo, hi, stack=stack), expr
        full = blocks
        touched = len(u.mem_read(SP - 128 - 4096, 4096).lstrip(b'\xa5'))
        assert touched < 4096
        high_water = max(high_water, touched)
        data = bytes(u.mem_read(TEXT, 2048))
        assert data[4:8] == bytes([1, 1, 0, 0])
        assert c.read32(TEXT + 104) == 256
        results.append(data)
        blocks = comparisons = 0
        c.call(fit, TEXT, RESULT)
        assert bytes(u.mem_read(TEXT + 112, 8)) == data[112:120]
        print(expr, 'sample', full, 'fit', blocks, 'soft-cmp', comparisons)
        total += full
        total_fit += blocks
        total_cmp += comparisons
    print('total', total, 'fit', total_fit, 'soft-cmp', total_cmp, 'stack bytes touched', high_water)
    return results


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    baseline = measure(sys.argv[1])
    for path in sys.argv[2:]:
        candidate = measure(path)
        for expr, old, new in zip(CASES, baseline, candidate):
            assert old == new, expr
        print('PASS', len(CASES), 'identical ARM plots (ranges, edge data and samples)')
