"""APPS -> SHIFT 7: confirm missing list rows, restore, insertion and paging.
Compare --baseline against the same compiler's opt20. Times here mean
translated ARM blocks / submitted pixels, not hardware timings.
"""
import argparse
import hashlib

from calc import Calc, READ
from fatfs import FatFs, PRIMARY, snapshot
from keypad import run
from selection import measure, total

TAIL = b'L2\t[5,7,9]\n'
PAIR = {PRIMARY: snapshot(77, b'L1\t[1,2,3]\n'+TAIL)}
GAP = 'SH 7 1 . DOWN SH BS '


def payload(rows, tail=TAIL):
    return ('L1\t['+','.join(map(str, rows))+']\n').encode()+tail


def evaluate(path, old):
    frames = []

    def edit(keys, fail=False, disk=PAIR):
        v = FatFs(disk)
        v.fail_save = fail
        begin = len(frames)

        def see(c, key, fb):
            if key is not None:
                frames.append(bytes(c.u.mem_read(fb, 128*127)))

        run(path, v, keys+' APPS HOME', observe=see)
        assert len(frames) == begin+len(keys.split())+1
        return v

    if old:
        prior = FatFs(PAIR)
        run(old, prior, GAP+'F5 . APPS HOME')
        assert prior.committed == payload([1, 3])
    # No write from a single Save, ENTER, ON, HOME or APPS. Preserve L2.
    v = edit(GAP+'F5 . ENTER F5 ON F5 HOME F5 APPS F6 F5')
    assert v.files == PAIR and v.writes == 0
    v = edit(GAP+'F5 . F6 4 F5 .')
    assert v.writes == 1 and v.committed == payload([1, 4, 3])
    v = edit(GAP+'F5 . F5 .')
    assert v.writes == 1 and v.committed == payload([1, 3])
    v = edit(GAP+'F5 F5 . HOME F6 F5', fail=True)
    assert v.writes == 1 and v.files == PAIR
    # Save-then-insert and save-then-evaluate both honor the same gate.
    for use in ('F4 . F5 . ENTER', 'SH F5 . F5 .'):
        v = edit(GAP+'F3 '+use+' .')
        assert v.writes == 2 and v.committed == payload([1, 3])
        assert v.files['/calc_history.txt'] == snapshot(1, b'E\tmean(L1)\t2\n')
    # Returning to edit must find each gap in order.
    v = edit('SH 7 1 . SH F1 SH DOWN SH F1 UP F5 . F6 8 F5 . ENTER 7 F5 .')
    assert v.committed == payload([8, 1, 2, 7, 3])
    v = edit('SH 7 1 . DOWN SH F1 9 F1 F5 .')
    assert v.committed == payload([1, 9, 2, 3])
    reread = Calc(path, volume=FatFs(v.files))
    assert reread.grid(READ, 'L1') == [['1'], ['9'], ['2'], ['3']]
    assert reread.grid(READ, 'L2') == [['5'], ['7'], ['9']]
    reread.shutdown()
    rows = list(range(1, 25))
    keys = ' ENTER '.join(' '.join(str(i)) for i in rows)
    v = edit('SH 7 1 '+keys+' SH F1 F5 .', disk={})
    assert v.committed == payload(rows, b'')
    fixed = edit('SH 7 1 . SH BS SH DOWN UP SH BS F5 ENTER 1 F5 ENTER 9 3 F5 .', disk=v.files)
    assert fixed.committed == payload(rows[:-2]+[93, 24], b'')
    v = edit('SH 7 1 . RIGHT RIGHT LEFT SH BS 8 SH DOWN SH F1 SH UP F5 .', disk=v.files)
    rows[5] = 8
    assert v.committed == payload(rows, b'')
    # New footer legends occupy lines 101..108; all 119 other scanlines,
    # including the count, cells, scrollbar and softkeys, must be identical.
    seq = ' ENTER 2'*23+' F6 F5 APPS'
    now = measure(path, 'SH 7 5 1', seq)
    appends = [t for t in now if t.key == 'ENTER']
    assert len(appends) == 23
    if old:
        before = measure(old, 'SH 7 5 1', seq)
        assert len(before) == len(now)
        for a, b in zip(before, now):
            assert a.key == b.key
            assert a.frame[:128*101] == b.frame[:128*101]
            assert a.frame[128*109:] == b.frame[128*109:]
        for name, a, b in [('23 appends', [t for t in before if t.key == 'ENTER'], appends),
                           ('24 digits + 23 appends', before[:-3], now[:-3])]:
            print(name, 'blocks/pixels', total(a), '->', total(b))
            assert 2*total(b)[0] < total(a)[0] and total(b)[1] < total(a)[1]
    frames.extend(t.frame for t in now)
    print('PASS list: gaps/edit/omit, failure, mean, re-open, 24 rows,',
          len(frames), 'frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    options = parser.parse_args()
    evaluate(options.elf, options.baseline)
