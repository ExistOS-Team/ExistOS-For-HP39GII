"""Verify linked CP15 line operations for pager and arbitrary MVA ranges.

PYTHONPATH=build/arm-sim python3 -B tests/arm/loader_lines.py old.elf new.elf
Unicorn executes the ARM instructions but does not emulate cache coherence.
"""
from pathlib import Path
import argparse
import struct
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_CPU_ARM_926, UC_ARM_REG_R0 as R, UC_ARM_REG_SP as SP,
                               UC_ARM_REG_LR as LR, UC_ARM_REG_PC as PC)


def probe(path):
    u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    u.ctl_set_cpu_model(UC_CPU_ARM_926)
    u.mem_map(0, 0xa0000)
    with path.open('rb') as f:
        elf = ELFFile(f)
        syms = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
        for seg in elf.iter_segments():
            if seg['p_type'] == 'PT_LOAD':
                u.mem_write(seg['p_vaddr'], seg.data())
    observed = []
    dispatched = 0

    def hook(u, pc, width, unused):
        nonlocal dispatched
        dispatched += 1
        assert width == 4
        ins = struct.unpack('<I', u.mem_read(pc, 4))[0]
        if ins & 0x0f100f10 == 0x0e000f10:  # MCR, coprocessor 15
            reg = ins >> 12 & 15
            assert reg < 13
            observed.append((ins & 0xffff0fff, u.reg_read(R + reg)))

    u.hook_add(UC_HOOK_CODE, hook)
    totals, cases = {}, 0
    for name, op in (('mmu_clean_invalidated_dcache', 14), ('mmu_invalidate_dcache', 6),
                     ('mmu_invalidate_icache_range', 5)):
        for base in (0, 0x100000, 0x020ffc00, 0xfffffc00, 0xffffffe0):
            for off in range(32):
                for length in (0, 1, 31, 32, 33, 991, 992, 993, 1023, 1024, 1025, 2048):
                    a = base + off
                    expected = [] if not length else [
                        (0xee070f30 | op, p)
                        for p in range(a & ~31, min(1 << 32, a + length), 32)]
                    u.reg_write(SP, 0x90000)
                    u.reg_write(LR, 0x9fff0)
                    u.reg_write(R, a)
                    u.reg_write(R+1, length)
                    dispatched = 0
                    observed.clear()
                    u.emu_start(syms[name], 0x9fff0, count=1024)
                    assert u.reg_read(PC) == 0x9fff0 and u.reg_read(SP) == 0x90000
                    assert observed == expected, (name, hex(a), length, observed, expected)
                    if length == 1024 and off == 0 and base == 0x100000:
                        totals[name] = dispatched
                    cases += 1
    print(path.name, cases, 'ordered ranges; dispatched per page', totals)
    return totals


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('before', type=Path)
    ap.add_argument('after', type=Path)
    args = ap.parse_args()
    a, b = probe(args.before), probe(args.after)
    assert len(a) == 3 and all(b[k] < a[k] for k in a)
    print('PASS line order and count')
