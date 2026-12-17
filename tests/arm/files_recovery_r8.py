"""Files clipboard recovery on linked ARM firmware and an in-memory FAT model."""
import argparse
from pathlib import Path
from desktop_panel import Desktop, KEYS
from files_r6 import ManagedVolume
from unicorn.arm_const import UC_ARM_REG_R0


class Disk(ManagedVolume):
    rename_fault = False
    def call(self, u, addr, size, data):
        if self.rename_fault and self.functions[addr] == 'f_rename':
            u.reg_write(UC_ARM_REG_R0, 1)  # FR_DISK_ERR: result uncertain
            return
        super().call(u, addr, size, data)


def check(elf, old=False):
    KEYS.update(SH=64, LP=42, RP=43, VARS=24)
    for new in ('SH LP', 'VARS 3'):
        v = Disk({b'/z':b'original'}, [b'/box'])
        d = Desktop(elf,v)
        d.verify('F2 9 VARS 3 0 '+new)
        d.verify('ENTER SH RP')
        assert v.files == ({b'/box/z':b'original'} if old else {b'/z':b'original'}), v.files
    print('PASS rejected copy and cut',flush=True)

    files = {b'/z':b'original',b'/za':b'distinct'}
    v = Disk(files,[b'/box'])
    d = Desktop(elf,v)
    d.verify('F2 DOWN SH LP VARS 1 VARS ENTER F6')
    d.verify('0 ENTER SH RP')
    assert v.files == (files if old else {**files,b'/box/z':b'original'}),v.files
    print('PASS known rename collision',flush=True)

    v=Disk({b'/z':b'source',b'/box/z':b'existing'},[b'/box',b'/next'])
    d=Desktop(elf,v)
    d.verify('F2 9 VARS 3 0 ENTER SH RP')
    assert v.files=={b'/z':b'source',b'/box/z':b'existing'}
    d.verify('VIEWS 0 DOWN ENTER SH RP')
    assert v.files=={b'/next/z':b'source',b'/box/z':b'existing'},v.files
    print('PASS paste collision can retry',flush=True)

    for operation in ('rename','delete','uncertain'):
        v=Disk({b'/z':b'original'},[b'/box'])
        d=Desktop(elf,v)
        d.verify('F2 9 VARS 3')
        v.rename_fault=operation=='uncertain'
        if operation=='delete':
            d.verify('BS'); d.verify('ENTER')
            assert b'/z' not in v.files
        else:
            d.verify('VARS 1 VARS ENTER'+(' F6' if v.rename_fault else ''))
            if operation=='rename':
                assert v.files=={b'/za':b'original'},v.files
            else:
                assert v.files=={b'/z':b'original'},v.files
        v.files[b'/z']=b'new file at the old name'; v.refresh()
        d.verify('0 ENTER SH RP')
        assert v.files[b'/z']==b'new file at the old name' and b'/box/z' not in v.files,v.files
        print('PASS invalidated source after '+operation,flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path)
    a=p.parse_args()
    if a.baseline: check(a.baseline,True)
    check(a.elf)
