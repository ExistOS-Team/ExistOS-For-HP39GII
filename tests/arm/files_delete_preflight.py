"""Files BS/ENTER on linked ARM firmware and real FatFs over a RAM-only sector disk."""
import argparse
from pathlib import Path
import struct

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0

from calc import Calc, TEXT
from desktop_panel import Desktop

SECTORS = 2048
BLOCK = 2048
FS, INFO, FILE, WORK = TEXT + 0x1000, TEXT + 0x1a00, TEXT + 0x2000, TEXT + 0x3000


class Disk:
    def __init__(self, image=None):
        self.blocks = bytearray(SECTORS * BLOCK if image is None else image)
        self.handles = {}
        self.dirs = {}  # Desktop mock-accounting interface; FatFs owns handles.
        self.reads = self.writes = 0

    def install(self, c):
        u = c.u

        def stub(name, fn):
            a = c.sym[name]
            u.mem_write(a & ~1, bytes.fromhex('7047' if a & 1 else '1eff2fe1'))

            def hook(cpu, addr, size, arg):
                args = [cpu.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
                cpu.reg_write(UC_ARM_REG_R0, fn(*args))
            u.hook_add(UC_HOOK_CODE, hook, begin=a & ~1, end=a & ~1)

        def transfer(write):
            def fn(drv, buf, lba, count):
                assert drv == 0 and 0 < count <= SECTORS and lba + count <= SECTORS
                start, end = lba * BLOCK, (lba + count) * BLOCK
                if write:
                    self.blocks[start:end] = u.mem_read(buf, count * BLOCK)
                    self.writes += count
                else:
                    u.mem_write(buf, bytes(self.blocks[start:end]))
                    self.reads += count
                return 0
            return fn

        def ioctl(drv, cmd, buf, _):
            assert drv == 0
            if cmd == 0 or cmd == 4:  # sync/trim; RAM has no physical erase
                return 0
            fmt, value = {1: ('<I', SECTORS), 2: ('<H', BLOCK), 3: ('<I', 1)}[cmd]
            u.mem_write(buf, struct.pack(fmt, value))
            return 0

        def create_sync(vol, dest, *_):
            u.mem_write(dest, struct.pack('<I', 1))
            return 1

        for name, fn in (
            ('disk_read', transfer(False)), ('disk_write', transfer(True)),
            ('disk_ioctl', ioctl), ('ff_cre_syncobj', create_sync),
            ('ff_del_syncobj', lambda *_: 1), ('ff_req_grant', lambda *_: 1),
            ('ff_rel_grant', lambda *_: 0),
        ):
            stub(name, fn)
        u.mem_write(TEXT, b'\0')
        assert c.call(c.sym['f_mount'], FS, TEXT, 0) == 0

    def readonly(self, sfn):
        # FF_USE_CHMOD is disabled in firmware. Set the FAT attribute on the
        # unique synthetic 8.3 directory entry before a fresh firmware mount.
        entry = [p for p in range(0, len(self.blocks), 32)
                 if self.blocks[p:p + 11] == sfn]
        assert len(entry) == 1, entry
        self.blocks[entry[0] + 11] |= 1


def call(c, fn, name, *args, stack=b''):
    c.u.mem_write(TEXT, name + b'\0')
    return c.call(c.sym[fn], TEXT, *args, stack=stack)


def put(c, path, text):
    assert c.call(c.sym['f_open'], FILE, pathstr(c, path), 6) == 0
    c.u.mem_write(WORK, text)
    assert c.call(c.sym['f_write'], FILE, WORK, len(text), INFO) == 0
    assert c.read32(INFO) == len(text) and c.call(c.sym['f_close'], FILE) == 0


def pathstr(c, path):
    c.u.mem_write(TEXT, path + b'\0')
    return TEXT


def run(elf, old):
    for case in ('nested-readonly', 'readonly-root', 'depth', 'long-path',
                 'writable', 'cancel'):
        d = Disk()
        c = Calc(elf, volume=d, ui=True)
        c.u.mem_write(INFO, struct.pack('<BB2xIII', 9, 1, 1, 0, BLOCK))
        assert call(c, 'f_mkfs', b'', INFO, WORK, BLOCK) == 0
        for path in (b'/BOX', b'/BOX/SUB'):
            assert call(c, 'f_mkdir', path) == 0
        put(c, b'/BOX/SUB/EARLY.TXT', b'first bytes: preserve me')
        put(c, b'/BOX/SUB/LATE.TXT', b'second file')
        put(c, b'/BOX/AFTER.TXT', b'later sibling')
        if case == 'nested-readonly':
            d.readonly(b'LATE    TXT')
        if case == 'readonly-root':
            d.readonly(b'BOX        ')
        if case in ('depth', 'long-path'):
            p = b'/BOX'
            for i in range(8 if case == 'depth' else 2):
                p += b'/A' + (b'N' * 127 if case == 'long-path' else bytes([65 + i]))
                assert call(c, 'f_mkdir', p) == 0

        before = bytes(d.blocks)
        volume = Disk(before)
        ui = Desktop(elf, volume)
        ui.verify('F2')
        assert ui.rows()[0][0] == b'BOX', ui.rows()
        ui.verify('BS')
        assert volume.writes == 0 and bytes(volume.blocks) == before  # pending
        volume.reads = volume.writes = 0
        ui.verify('F6' if case == 'cancel' else 'ENTER')
        independent = Calc(elf, volume=Disk(volume.blocks), ui=True)

        missing_box = case == 'writable'
        removed_early = missing_box or (old and case not in ('cancel',))
        assert call(independent, 'f_stat', b'/BOX', INFO) == (4 if missing_box else 0)
        rc = call(independent, 'f_stat', b'/BOX/SUB/EARLY.TXT', INFO)
        assert (rc in (4, 5)) if removed_early else (rc == 0), (case, rc)
        if not removed_early:
            assert bytes(volume.blocks) == before and volume.writes == 0, case
        else:
            assert volume.writes > 0
        print(f'{case}: EARLY={"deleted" if removed_early else "retained"} '
              f'BOX={"deleted" if missing_box else "retained"} sector_reads={volume.reads} sector_writes={volume.writes}')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('elf', type=Path)
    ap.add_argument('--baseline', action='store_true')
    args = ap.parse_args()
    run(args.elf, args.baseline)
