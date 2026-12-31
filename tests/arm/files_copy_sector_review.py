"""Real Files keypad path with synthetic FAT file calls.
No flash, FTL, scheduler timing or physical-media writes are modeled here.
The real FatFs sector model is tests/storage/copy_flash_workflow.cpp.
"""
import argparse
from pathlib import Path
from collections import Counter
from files_r6 import ManagedVolume, Desktop, KEYS
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_PC, UC_ARM_REG_LR


class CountVolume(ManagedVolume):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.io = []

    def call(self, u, addr, size, data):
        op = self.functions[addr]
        if op in ('f_read', 'f_write'):
            handle = u.reg_read(UC_ARM_REG_R0)
            if handle in self.handles and self.handles[handle][0] in (b'/x.txt', b'/box/x.txt'):
                self.io.append((op, u.reg_read(UC_ARM_REG_R2)))
        return super().call(u, addr, size, data)


def copy_session(elf, expected_block, *, short=False, low_memory=False):
    KEYS.update(VARS=24, ALPHA=56)
    content = bytes(range(256))*256 + b'end'
    disk = CountVolume({b'/x.txt': content}, [b'/box'])
    d = Desktop(elf, disk)
    for key in 'F2 9 VARS 2 0 ENTER'.split():
        d.verify(key)

    blocked = []
    request = []
    # Unicorn code hooks receive aligned instruction addresses for both
    # ELF ISA modes. Preserve LR's mode bit when returning an injected NULL.
    malloc = d.sym['malloc'] & ~1
    def allocator(u, address, size, data):
        n = u.reg_read(UC_ARM_REG_R0)
        request.append(n)
        if low_memory and n == 2048:
            blocked.append(n)
            u.reg_write(UC_ARM_REG_R0, 0)
            u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))
    hook = d.u.hook_add(UC_HOOK_CODE, allocator, begin=malloc, end=malloc)
    d.u.ctl_flush_tb()
    if short:
        disk.short_write = 513
    d.verify('VARS')
    d.verify('4')
    d.u.hook_del(hook)
    reads = [n for op, n in disk.io if op == 'f_read']
    writes = [n for op, n in disk.io if op == 'f_write']
    assert reads and reads[0] == expected_block, (reads,request,blocked)
    assert disk.files[b'/x.txt'] == content
    if short:
        assert b'/box/x.txt' not in disk.files
        assert d.text('fm_notice') == b'Disk full or too short'
    else:
        assert disk.files[b'/box/x.txt'] == content
        count = (len(content)+expected_block-1)//expected_block
        assert len(reads) == len(writes) == count
    assert not disk.handles
    if low_memory:
        assert blocked == [2048]
    d.verify('HOME')
    assert not disk.handles and not disk.dirs
    print(elf.name, 'block', expected_block, 'short', short, 'fallback', low_memory,
          'file API calls', Counter(op for op, _ in disk.io),
          'copy bytes intact, alloc requests', request)
    return len(reads)+len(writes)


def suite(elf, block):
    normal=copy_session(elf, block)
    copy_session(elf, block, short=True)
    if block==2048:
        copy_session(elf, 512, low_memory=True)
        copy_session(elf, 512, low_memory=True, short=True)
    return normal


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    p.add_argument('--baseline-block', type=int, choices=(512,2048), default=512,
                   help='512 for pre-sector-copy controls; 2048 for an RC4 comparison and fallback check')
    p.add_argument('--baseline-only', action='store_true')
    args = p.parse_args()
    if args.baseline_only:
        suite(args.elf,args.baseline_block)
    else:
        new=suite(args.elf,2048)
        if args.baseline:
            old=suite(args.baseline,args.baseline_block)
            if args.baseline_block==2048:
                assert old==new
            else:
                assert old>new
    print('PASS linked Files copy, actual key sequence, short-write cleanup, fallback and source preservation')
