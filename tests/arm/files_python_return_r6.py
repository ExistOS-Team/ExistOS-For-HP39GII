"""Files -> nested Python script -> F2 Files, using the linked desktop UI."""
import argparse
from pathlib import Path

from desktop_panel import Desktop, Volume, string
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1


def verify(elf, old=False):
    root = b'/'
    path = b'/nested/'
    script = b'\x81Experiment.py'
    rows = [(b'a.txt', 1, False), (script, 9, False)]
    disk = Volume({root: [(b'nested', 0, True)], path: rows})
    d = Desktop(elf, disk)
    args = []
    fn = d.sym['_Z12RunPythonAppP10UI_DisplayPKc']
    addr = fn & ~1
    d.u.mem_write(addr, bytes.fromhex('7047' if fn & 1 else '1eff2fe1'))

    def app(u, *_):
        args.append(string(u, u.reg_read(UC_ARM_REG_R1), 2048))
        assert d.num('fm_entries') == d.num('fm_name_arena') == 0
        disk.folders[path] = [(b'b.txt', 2, False)] + rows
        u.reg_write(UC_ARM_REG_R0, 3)  # PY_FILES

    d.u.hook_add(UC_HOOK_CODE, app, begin=addr, end=addr)
    d.u.ctl_flush_tb()
    d.verify('F2')
    d.verify('ENTER')
    assert d.text('fm_path_buf') == path
    d.verify('9')
    assert d.rows()[d.num('fm_sel')][0] == script
    prev = len(disk.calls)
    d.verify('ENTER')
    assert args == [path + script] and not disk.writes
    if old:
        assert d.text('fm_path_buf') == root
        assert disk.calls[prev:] == [('dir', root), ('end', root, 2)]
    else:
        assert d.text('fm_path_buf') == path
        assert d.rows()[d.num('fm_sel')][0] == script and d.num('fm_sel') == 2
        assert disk.calls[prev:] == [('dir', path), ('end', path, 4)]
        if any('calcDraftViews' in name for name in d.sym):
            d.verify('LEFT')
            assert d.text('fm_path_buf') == path and d.num('fm_sel') == 2
            assert args == [path + script] and not disk.writes
            d.verify('F6')
        else:
            d.verify('LEFT')
        assert d.text('fm_path_buf') == root
    d.verify('HOME')
    print('PASS', elf, 'legacy root reset reproduced' if old else 'correct nested return + original raw name')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    p.add_argument('--reproduce-old', action='store_true')
    a = p.parse_args()
    verify(a.elf, a.reproduce_old)
    if a.baseline:
        verify(a.baseline, True)
