"""Reproduce the three known R7 observations on release ELFs with in-memory FatFs."""
import argparse
import json
from pathlib import Path

from boot_ui import Trace, cfg
from desktop_panel import Desktop, KEYS
from files_r6 import ManagedVolume


def check(elf):
    KEYS.update(SH=64, LP=42, RP=43, VARS=24)
    volume = ManagedVolume({b'/z': b'original'}, [b'/box'])
    desktop = Desktop(elf, volume)
    caps = "RunCalcSlots" in desktop.sym
    copy, paste = ("SH LP", "SH RP") if caps else ("VARS 2", "VARS 4")
    desktop.verify('F2 9 VARS 3 0 ' + copy)
    assert desktop.text('fm_notice') == b'Files only'
    desktop.verify('ENTER ' + paste)
    print(elf, 'after rejected copy', volume.files)
    assert volume.files == {b'/box/z': b'original'}

    originals = {b'/z': b'original', b'/za': b'other'}
    volume = ManagedVolume(originals, [b'/box'])
    desktop = Desktop(elf, volume)
    desktop.verify('F2 DOWN ' + copy + ' VARS 1 VARS ENTER F6')
    notice = desktop.text('fm_notice')
    desktop.verify('0 ENTER ' + paste)
    print(elf, 'after rename collision', notice, desktop.text('fm_notice'))
    assert notice.startswith(b'Copied') and desktop.text('fm_notice') == b'Nothing to paste'
    assert volume.files == originals

    primary = '/existos_config.json'
    volume = Trace(files={primary: cfg(8, 'L', 101), '/existos_config.bak': cfg(7, 'S')})
    volume.read_error = primary
    desktop = Desktop(elf, volume)
    volume.read_error = None
    desktop.verify('F5 RIGHT HOME')
    saved = json.loads(volume.files[primary])
    print(elf, 'config opens', volume.calls, 'contrast 101 ->', saved['contrast'])
    assert volume.writes == 1 and saved['contrast'] == 65


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path, nargs='+')
    for path in parser.parse_args().elf:
        check(path)
