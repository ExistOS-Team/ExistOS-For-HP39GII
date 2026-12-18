"""Copy/Cut invalidates only an observed missing or no-longer-file source."""
import argparse
from pathlib import Path
from unicorn.arm_const import UC_ARM_REG_R0
from desktop_panel import Desktop, KEYS
from files_r6 import ManagedVolume


class Disk(ManagedVolume):
    fault = None

    def call(self, u, addr, size, data):
        if self.fault and self.fault[0] == self.functions[addr]:
            u.reg_write(UC_ARM_REG_R0, self.fault[1])
            return
        super().call(u, addr, size, data)


def check(elf, old=False):
    KEYS.update(SH=64, LP=42, RP=43, VARS=24)
    for cut in (False, True):
        key = 'VARS 3' if cut else 'SH LP'
        def stage():
            v = Disk({b'/z': b'original'}, [b'/box'])
            d = Desktop(elf, v)
            d.verify('F2 9 '+key+' 0 ENTER')
            return d, v

        for replaced_by_dir in (False, True):
            d, v = stage()
            del v.files[b'/z']
            if replaced_by_dir: v.names.add(b'/z')
            v.refresh()
            d.verify('SH RP')
            assert not v.files
            v.names.discard(b'/z')
            v.files[b'/z'] = b'replacement'
            v.refresh()
            d.verify('SH RP')
            want = {} if old and cut else {b'/z': b'replacement'}
            if old: want[b'/box/z'] = b'replacement'
            assert v.files == want, (cut, replaced_by_dir, v.files)

        for fault in (('f_stat', 1), ('f_stat', 3),
                      ('f_rename' if cut else 'f_open', 5),
                      ('f_rename' if cut else 'f_write', 1)):
            d, v = stage()
            v.fault = fault
            if fault == ('f_open', 5):
                # The source opens, but target creation reports FR_NO_PATH.
                v.fault = None
                v.names.remove(b'/box')
                v.refresh()
            d.verify('SH RP')
            assert v.files == {b'/z': b'original'}, (fault, v.files)
            v.fault = None
            v.names.add(b'/box')
            v.refresh()
            d.verify('SH RP')
            wanted = {} if cut else {b'/z': b'original'}
            assert v.files == {**wanted, b'/box/z': b'original'}, (cut, fault, v.files)
        print('PASS', 'Cut' if cut else 'Copy',
              'old behavior reproduced' if old else 'missing/type change clears; stat and destination errors retry')


if __name__ == '__main__':
    p = argparse.ArgumentParser(__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    a = p.parse_args()
    if a.baseline:
        check(a.baseline, True)
    check(a.elf)
