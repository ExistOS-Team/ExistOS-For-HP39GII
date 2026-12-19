"""Natural/Auto settings: key path, legacy defaults, restore, and merge."""
import argparse
import json
from pathlib import Path
from fatfs import FatFs
from keypad import run
from config_recovery_r8 import PRIMARY, BACKUP, Desktop, FaultVolume, cfg, call


def mode(d, natural, auto, pretty=1):
    assert call(d, 'config_get_calc_natural') == natural
    assert call(d, 'config_get_calc_auto_solve') == auto
    assert call(d, 'config_get_calc_pretty') == pretty


def stored(generation, **extra):
    out = json.loads(cfg(generation, 'S', 62))
    out.update(extra)
    return json.dumps(out).encode()


def main(elf):
    fs = FaultVolume({PRIMARY: stored(20)})
    d = Desktop(elf, fs)
    mode(d, 0, 1)
    keys = FatFs(fs.files)
    run(elf, keys, 'SH HOME F2 F5 DOWN F5 F6 HOME',
        settings=True)
    fs = FaultVolume(keys.files)
    data = json.loads(fs.files[BACKUP])
    assert data['generation'] == 21 and data['calc_natural'] is True
    assert data['calc_auto_solve'] is False
    mode(Desktop(elf, FaultVolume(fs.files)), 1, 0)
    mode(Desktop(elf, FaultVolume({PRIMARY: b'{', BACKUP: fs.files[BACKUP]})), 1, 0)

    fs = FaultVolume({PRIMARY: stored(40, calc_natural=True, calc_auto_solve=False),
                      BACKUP: stored(39)}, {PRIMARY: 'read'})
    d = Desktop(elf, fs)
    mode(d, 0, 1)
    call(d, 'config_set_calc_pretty', 0)
    call(d, 'config_save')
    assert not fs.write_targets
    fs.faults.clear()
    call(d, 'config_save')
    assert fs.write_targets == [BACKUP]
    mode(Desktop(elf, FaultVolume(fs.files)), 1, 0, 0)
    # Each optional field merges independently after reading the newest slot.
    for field, older, newer, requested, expected in (
        ('natural', (False, True), (False, False), 1, (1, 0)),
        ('auto_solve', (False, True), (True, True), 0, (1, 0)),
    ):
        def options(pair):
            return dict(calc_natural=pair[0], calc_auto_solve=pair[1])
        initial = {PRIMARY: stored(50, **options(newer)),
                   BACKUP: stored(49, **options(older))}
        fs = FaultVolume(initial, {PRIMARY: 'read'})
        d = Desktop(elf, fs)
        call(d, 'config_set_calc_' + field, requested)
        call(d, 'config_save')
        assert not fs.write_targets and fs.files == initial
        fs.faults.clear()
        call(d, 'config_save')
        assert fs.write_targets == [BACKUP] and fs.files[PRIMARY] == initial[PRIMARY]
        mode(Desktop(elf, FaultVolume(fs.files)), *expected)
    # Preserve the previous firmware's 384-byte read-buffer contract.
    fs = FaultVolume({PRIMARY: stored(0xfffffffe, power_save='L', auto_start=1,
        contrast=110, auto_off_min=15, calc_pretty=False, calc_digits=13,
        calc_alpha_once=True, calc_auto_solve=False)})
    d = Desktop(elf, fs)
    call(d, 'config_set_calc_natural', 1)
    call(d, 'config_save')
    assert 0 < len(fs.files[BACKUP]) < 384
    assert json.loads(fs.files[BACKUP])['generation'] == 0xffffffff
    mode(Desktop(elf, FaultVolume(fs.files)), 1, 0, 0)
    print('PASS natural modes: keys, older defaults, fallback, restart, recovery merge')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path)
    main(parser.parse_args().elf)
