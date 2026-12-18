"""History Find: Calc keys, LCD damage, real settings, persistence, explicit copies.

python3 -B tests/arm/history_find.py NEW.elf [--baseline OLD.elf]
No on-device timing, NAND or power assertions. All files below are simulated.
"""
from pathlib import Path
import argparse
import contextlib
import gc
import io

from editor import replay
from fatfs import FatFs, snapshot
from keypad import run

HISTORY = '/calc_history.txt'
BACKUP = '/calc_history.bak'
SEED = b'E\t7+1\t8\nE\t927\t927\nE\t3+4\t7\n'
TRIG = b'E\t7+sin(0)\t7\nE\t7+sin(7)\t8\nE\t8\t8\n'


def live(path, keys, saved=SEED, pretty=True, *, raw=None, hold=0):
    files = {HISTORY: snapshot(1, saved)} if saved else {}
    if raw is not None:
        files = {HISTORY: raw}
    volume = FatFs(files.copy())
    frames = []

    def watch(c, key, lcd):
        if key is not None:
            frames.append(bytes(c.u.mem_read(lcd, 128 * 127)))

    with contextlib.redirect_stdout(io.StringIO()):
        run(path, volume, keys + ' HOME', settings=pretty, observe=watch, hold=hold)
    assert len(frames) == len(keys.split())
    gc.collect()
    return frames, volume, files


def read_only(path, keys, *args, **kw):
    frames, volume, files = live(path, keys, *args, **kw)
    assert not volume.writes and volume.files == files, keys
    return frames


def appended(path, keys, line, saved=SEED, pretty=True):
    frames, volume, _ = live(path, keys + ' ENTER . .', saved, pretty)
    key = BACKUP if saved else HISTORY
    assert volume.writes == 1, (keys, volume.writes)
    actual = volume.files[key]
    expected = snapshot(2 if saved else 1, saved + line)
    assert actual == expected, (keys, actual, expected)
    return frames


def main_keys(path, pretty):
    direct, preserved = replay(path, '7 F5 F3 SH F3 SH F3 F6', pretty, saved=SEED)
    manual, original = replay(path, '7 UP UP UP DOWN ON', pretty, saved=SEED)
    assert preserved == original == snapshot(1, SEED)
    assert direct[2].frame == direct[6].frame == manual[2].frame == manual[4].frame
    assert direct[4].frame == manual[3].frame
    assert direct[0].frame == direct[-1].frame == manual[-1].frame
    quick, current = replay(path, '7 SH F3 SH F3 SH F3 F6', pretty, saved=SEED)
    assert current == original
    assert [f.frame for f in direct[2:]] == [f.frame for f in quick[2:]]
    appended(path, '7 SH F3 F1', b'E\t927\t927\n', SEED, pretty)
    appended(path, '7 PLUS SIN SH F3 F6 BS 8', b'E\t7+8\t15\n', TRIG, pretty)
    appended(path, '7 PLUS SIN SH F3 BS 8', b'E\t7+8\t15\n', SEED, pretty)
    read_only(path, '7 F5 F3 LEFT RIGHT UP DOWN ON', SEED, pretty)
    appended(path, '7 F5 F3 F1', b'E\t927\t927\n', SEED, pretty)
    appended(path, '7 F5 F3 F2', b'E\t7927\t7927\n', SEED, pretty)
    appended(path, '7 F5 F3 SH F3 ENTER', b'E\t7+1\t8\n', SEED, pretty)
    # Search literal bytes before the cursor. Leave suffix, insertion
    # point, generated ')' and the previous one-key correction intact.
    appended(path, '7 5 LEFT F5 F3 F6 8', b'E\t785\t785\n', SEED, pretty)
    frames = appended(path, '7 PLUS SIN F5 F3 SH F3 F6 BS 8', b'E\t7+8\t15\n', TRIG, pretty)
    assert frames[2] == frames[7] and frames[1] == frames[8]
    appended(path, '7 PLUS SIN F5 F3 ON BS 8', b'E\t7+8\t15\n', TRIG, pretty)
    appended(path, '7 PLUS SIN F5 F3 BS 8', b'E\t7+8\t15\n', SEED, pretty)
    # 7 appears only in the result. No match must leave an editable 7.
    appended(path, '7 F5 F3 2', b'E\t72\t72\n', b'E\t3+4\t7\n', pretty)
    appended(path, '7 F5 F3 2', b'E\t72\t72\n', b'', pretty)
    read_only(path, '7 F5 F3', SEED, pretty, raw=snapshot(1, SEED)[:-1] + b'_')
    print('PASS mode', pretty, 'focus, LCD, both copies, cursor, undo, read failures', flush=True)


def controls(path, baseline):
    single = b'E\t177\t177\nE\t3+4\t7\n'
    appended(path, '7 F5 F3 SH F3 F1', b'E\t177\t177\n', single)
    for s in ('π+7'.encode(), b'"7\\\\" + 2'):
        older = b'E\t' + s + b'\t' + s + b'\nE\t3+4\t7\n'
        look = read_only(path, '7 F5 F3 F1', older)
        scroll = read_only(path, '7 UP UP F1', older)
        assert look[-2:] == scroll[-2:]
    # A historical file record is archived on reload. Only the most
    # recent live result can flip. Check both branches, not just one.
    frac = b'E\t1/7\t1/7\t0.142857142857\nE\t3+4\t7\n'
    f = read_only(path, '7 F5 F3 F3 F3 F6', frac)
    manual = read_only(path, '7 UP UP F3 F3 F6', frac)
    assert f[2:] == manual[2:] and f[2] != f[3] == f[4]
    live_keys = '1 SLASH 7 ENTER . . 7 F5 F3 F3 F3 F6'
    fresh, volume, _ = live(path, live_keys, b'')
    assert volume.writes == 1 and volume.files[HISTORY] == snapshot(1, frac.splitlines(True)[0])
    assert fresh[8] != fresh[9] and fresh[8] == fresh[10] and fresh[6] == fresh[-1]
    # Keep any unrelated pending setting. Find must neither trigger an
    # extra write nor discard the pending mode before Calc closes.
    edited, saved, _ = live(path, '7 F4')
    searched, after, _ = live(path, '7 F4 F5 F3 F6')
    assert saved.writes == after.writes == 1 and saved.files == after.files
    assert edited[-1] == searched[-1]
    # Pause at a real sin() call, try Menu/Find while busy and cancel.
    # The user's last search must not reuse the worker's scratch or leave
    # a history record. Only the requested DEC setting may be written.
    body = 'SH HOME DOWN RIGHT F6 SH PLUS SIN X SH DOWN SH DOWN 1 SH DOWN 1 0 0 0 0 ENTER '
    _, busy, _ = live(path, body + 'F5 F3 ON . .', hold=3)
    _, paused, _ = live(path, body + '. . ON . .', hold=3)
    assert busy.writes == paused.writes == 1 and busy.files == paused.files
    assert busy.files[HISTORY] == snapshot(1, SEED)
    _, held, _ = live(path, body + 'SH F3 ON . .', hold=3)
    assert held.writes == 1 and held.files == paused.files
    print('PASS pending settings, busy Find and ON, unchanged history', flush=True)
    if baseline:
        # No query: Shift-F3 acts on the result; MENU / F3 alone stays inert.
        # Ordinary F<>D, arrows, typed drafts and menu cancel keep old behavior.
        for keys in ('UP UP F3 F3 F6', 'UP UP SH F3 F6', 'F5 F3 F6',
                     '7 PLUS 3 LEFT RIGHT F3', '7 PLUS SIN F5 F6 BS'):
            a = read_only(path, keys, frac)
            b = read_only(baseline, keys, frac)
            assert a[-1] == b[-1], keys
        print('PASS baseline empty query, F3, arrows, no menu change without draft', flush=True)
    print('PASS wrapped search, quoted/legacy input, live and archived cards', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('elf', type=Path)
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    controls(args.elf, args.baseline)
    main_keys(args.elf, False)
    main_keys(args.elf, True)
    print('PASS history search', flush=True)
