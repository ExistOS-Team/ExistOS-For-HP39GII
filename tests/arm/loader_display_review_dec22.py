"""Review ordinary 4bpp LCD conversion from a built Loader.

CPU instructions and bytes only; no LCD transport, DMA, cache or wall time.
Run with a Python interpreter that has unicorn and pyelftools, e.g. the
project's existing build/arm-sim dependency directory on PYTHONPATH.
python3 -B tests/arm/loader_display_review_dec22.py path/to/rom.elf
"""
import argparse
from pathlib import Path
from random import Random
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import (UC_CPU_ARM_926, UC_ARM_REG_R0, UC_ARM_REG_R1,
                               UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP,
                               UC_ARM_REG_LR, UC_ARM_REG_PC)


def probe(path):
    u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    u.ctl_set_cpu_model(UC_CPU_ARM_926)
    u.mem_map(0, 0x100000)
    with path.open('rb') as f:
        elf = ELFFile(f)
        syms = {s.name:s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
        for seg in elf.iter_segments():
            if seg['p_type'] == 'PT_LOAD':
                u.mem_write(seg['p_vaddr'], seg.data())
    n = 0

    def count(*_):
        nonlocal n
        n += 1

    u.hook_add(UC_HOOK_CODE, count)
    rng = Random(92639)
    pixels = bytes(rng.randrange(16) for _ in range(256))
    row = bytes((pixels[i] << 4) | pixels[i+1] for i in range(0, 256, 2))
    u.mem_write(0x90000, row)
    res = {}
    for start, stop in ((0,256), (0,255), (3,255), (3,6), (3,24), (12,72),
                        (75,111), (126,256), (0,192), (249,256)):
        res[start, stop] = []
        for offset in range(4):
            u.mem_write(0x90100, b'\x55'*264)
            for reg, value in ((UC_ARM_REG_R0, 0x90000), (UC_ARM_REG_R1,start),
                               (UC_ARM_REG_R2,stop), (UC_ARM_REG_R3,0x90100+offset),
                               (UC_ARM_REG_SP,0x97000), (UC_ARM_REG_LR,0x95000)):
                u.reg_write(reg, value)
            n = 0
            u.emu_start(syms['lcd_expand'], 0x95000, count=5000)
            expected = (b'\x55'*offset + bytes(x*17 for x in pixels[start:stop])
                        + b'\x55'*(264-offset-stop+start))
            assert u.reg_read(UC_ARM_REG_PC) == 0x95000
            assert u.mem_read(0x90100, 264) == expected
            res[start,stop].append(n)
        print(start, stop, 'width', stop-start, 'instructions', res[start,stop])
    print('PASS',len(res)*4,'ordinary screen segments')
    # WIDE uses 258 bytes per full row (two extra white bytes after 256 px).
    # Two rows fit each 519-byte strip; the aligned buffer starts again.
    # Excludes all other instructions including command and DMA overhead.
    print('Full 127-row WIDE conversion-only instruction estimate:',
          res[0,256][0]*64 + res[0,256][2]*63)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('rom', type=Path)
    probe(p.parse_args().rom)
