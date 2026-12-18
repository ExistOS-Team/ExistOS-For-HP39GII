"""Tapping the already-active Files tab preserves the directory and clipboard."""
import argparse
from pathlib import Path

from desktop_panel import Desktop, KEYS
from files_r6 import ManagedVolume


def check(elf, old=False):
    KEYS.update(SH=64, LP=42, RP=43, VARS=24)
    for cut in (False, True):
        files = {b'/z': b'payload', b'/box/sub/a.txt': b'a', b'/box/sub/b.txt': b'b'}
        v = ManagedVolume(files.copy(), [b'/box', b'/box/sub'])
        d = Desktop(elf, v)
        stage = 'VARS 3' if cut else 'SH LP'
        nested = d.verify('F2 9 '+stage+' 0 ENTER ENTER DOWN')
        assert d.text('fm_path_buf') == b'/box/sub/' and d.num('fm_sel') == 1
        v.files[b'/box/sub/0.txt'] = b'new earlier name'
        v.refresh()
        calls = len(v.calls)
        after = d.verify('F2')
        if old:
            assert d.text('fm_path_buf') == b'/' and after != nested
            d.verify('0 ENTER ENTER')
        else:
            assert d.text('fm_path_buf') == b'/box/sub/' and d.num('fm_sel') == 2
            assert after != nested and v.calls[calls:] == [('dir', b'/box/sub/'), ('end', b'/box/sub/', 4)]
            assert d.verify('SH F2') == after and not v.writes
        files[b'/box/sub/0.txt'] = b'new earlier name'
        d.verify('SH RP')
        if not old:
            files[b'/box/sub/z'] = files[b'/z']
            if cut: del files[b'/z']
        assert v.files == files
        d.verify('HOME F2')
        assert d.text('fm_path_buf') == b'/'
        d.verify('0 ENTER ENTER SH RP')  # deliberate exit still clears clipboard
        assert v.files == files and not v.dirs and not v.handles
        print('PASS', 'Cut' if cut else 'Copy',
              'old tab reset reproduced' if old else 'same tab preserved; actual reentry resets')


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    a = p.parse_args()
    if a.baseline: check(a.baseline, True)
    check(a.elf)
