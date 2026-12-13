"""Linked ARM Matrix/List catalog replay over real CalcStorage and a RAM volume.

python3 -B tests/arm/slots.py before/sys.elf after/sys.elf
Compares exact payloads, counts translated blocks (not cycles) and reports the
largest individual malloc request, not total heap use or a hardware timing.
"""
from calc import Calc, INDEX, READ, SAVE
from fatfs import FatFs, PRIMARY, snapshot
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
import sys
import struct


def filled():
    slots = {}
    lines = []
    for i in range(1, 10):
        for kind in ('L', 'M'):
            name = kind + str(i)
            start = i * 10000000
            if kind == 'M':
                rows = [[str(start + r*5 + c) for c in range(5)] for r in range(5)]
                values = ['[' + ','.join(row) + ']' for row in rows]
            else:
                rows = [[str(r-start)] for r in range(24)]
                values = [row[0] for row in rows]
            slots[name] = rows
            lines.append(name + '\t[' + ','.join(values) + ']\n')
    return slots, ''.join(sorted(lines)).encode()


class Probe(FatFs):
    def install(self, calc):
        super().install(calc)
        self.largest = self.blocks = 0
        def alloc(u, addr, size, data):
            self.largest = max(self.largest, u.reg_read(UC_ARM_REG_R0 + 1))
        addr = calc.sym['_malloc_r'] & ~1
        calc.u.hook_add(UC_HOOK_CODE, alloc, begin=addr, end=addr)


def measure(path, old_cells=False):
    print(path, flush=True)
    slots, payload = filled()
    outputs = []
    for data in (b'', b'M1\t[[41]]\n', payload):
        v = Probe({PRIMARY: snapshot(41, data)} if data else {})
        c = Calc(path, volume=v)
        if old_cells:
            c.grid_layout = struct.Struct('<6B9s' + '16s' * 25)
        print('restore payload', len(data), 'largest malloc', v.largest, flush=True)
        if data != payload:
            continue

        def block(u, addr, size, opaque):
            v.blocks += 1

        c.u.hook_add(UC_HOOK_BLOCK, block)
        c.u.ctl_flush_tb()
        assert c.grid(INDEX, 'L1') == bytes([24] * 9)
        assert c.grid(INDEX, 'M1') == bytes([45] * 9)
        for name, rows in slots.items():
            assert c.grid(READ, name) == rows
        print('two catalogs + read all 18 blocks', v.blocks)
        v.blocks = v.largest = 0
        c.grid(SAVE, 'M9', slots['M9'])
        assert not v.writes and not v.handles
        print('identical save blocks', v.blocks, 'writes', v.writes)
        v.blocks = v.largest = 0
        slots['M9'][4][4] = '-42'
        c.grid(SAVE, 'M9', slots['M9'])
        assert v.writes == 1 and not v.handles
        assert v.committed == payload.replace(b'90000024', b'-42')
        print('one-cell edit + commit blocks', v.blocks, 'largest malloc', v.largest)
        touched = len(c.u.mem_read(c.stack, 28672).lstrip(b'\xa5'))
        print('worker touched', touched, 'bytes, excluding real FatFs')
        outputs.append(v.committed)
        # Reopen from committed files without an orderly exit.
        again = Calc(path, volume=FatFs(v.files))
        again.grid_layout = c.grid_layout
        for name, rows in slots.items():
            assert again.grid(READ, name) == rows
        assert again.shutdown() is None
    return outputs


if __name__ == '__main__':
    # Use --base16 for an older ELF with a 16-byte cell mailbox.
    legacy = sys.argv[1:2] == ['--base16']
    paths = sys.argv[2:] if legacy else sys.argv[1:]
    results = [measure(path, legacy and i == 0) for i, path in enumerate(paths)]
    assert results and all(r == results[0] for r in results)
    print('PASS 18 full slots, unchanged skip, edit + power-loss model, exact payloads')
