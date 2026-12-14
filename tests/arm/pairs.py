"""Calc + SYMB pair editing: linked keypad, panel playback, warm input cost."""
import argparse
import hashlib
import io
import re
from contextlib import redirect_stdout
from editor import replay
from fd import H, KEYS, FatFs, frames, session, snapshot

KEYS.update(COMMA=48)

def edits(path):
    # Exclude the launch frame and count the same 30 physical events.
    raw = '1 PLUS 2 TIMES 3 '*6
    moves = 'LEFT '*17+'RIGHT '*13
    cases = [('digits', '. '+raw, None),
             ('moves', raw + moves, None),
             ('group', 'LP '+raw, None),
             ('string', 'UP F1 '+moves, b'E\tf("[(\\"{})] escaped text",sin(42)+cos(72))\t0\n')]
    data = {}
    for name, k, seed in cases:
        t, h = replay(path, k, True, saved=seed, insns=True)
        data[name] = (sum(x.work for x in t[-30:]), sum(x.pixels for x in t[-30:]),
                      [x.frame for x in t[-30:]])
    return data


def check(path):
    for k, expect in [
            ('LP LP 1 RP PLUS 2 RP', '((1)+2)'),
            ('SIN 0 RP PLUS 1', 'sin(0)+1'),
            ('SIN COS 0 RP RP', 'sin(cos(0))'),
            ('LP BS 7', '7'),
            ('SH 5 SH 8 2 SH 9 SH 6', '[{2}]'),
            ('SH 5 1 COMMA 2', '[1,2]'),
            ('1 PLUS 2 LEFT LP SH RIGHT RP', '1+(2)'),
            ('SH 5 1 SH 6 LEFT SH 6', '[1]]'),
            ('LP 2 SH LP ON SH RP LEFT RP', '(2))'),
            ('LP 1 SYMB APPS PLUS 2 RP', '(1+2)'),
            ('LP 1 PLUS 2', '(1+2)')]:
        r, m, _ = session(path, k+' ENTER . .', FatFs())
        assert r == [(expect.encode(),0)] and not m, (k, r)
    prior = snapshot(1,b'E\t[1]\t[1]\n')
    r, m, _ = session(path, 'UP F1 LEFT SH 6 ENTER . .', FatFs({H:prior}))
    assert r == [(b'[1]]',0)] and not m
    # End-of-draft closers yield their space to actual input. No shorter
    # number can be submitted merely because pairing consumed two bytes.
    v = FatFs()
    r, m, _ = session(path, 'LP LP '+'1 '*189+'ENTER . .', v)
    assert not r and not m and not v.writes
    # The first three frames alone prove immediate pairing, not ENTER fixup.
    # The empty and escaped templates must not disturb other rows.
    for natural in (False, True):
        t, _ = replay(path, '. LP BS LP 1 RP LEFT RIGHT BS BS BS', natural)
        assert t[0].frame == t[2].frame == t[-1].frame
        assert t[5].frame == t[7].frame != t[6].frame
        assert t[1].pixels < 480 and t[2].pixels < 480
        frames.extend(x.frame for x in t)
        for edit in ['LP 1 PLUS 2 RP PLUS 3 LEFT LEFT LEFT RIGHT RIGHT RIGHT',
                     'LP '+'1 PLUS '*22+'2 RP SH LEFT RIGHT SH RIGHT',
                     'SYMB DOWN SIN LP X RP RP PLUS 3 LEFT LEFT RIGHT RIGHT',
                     'SH 5 1 COMMA SH 8 2 SH 9 SH 6 LEFT RIGHT']:
            t, _ = replay(path,edit,natural)
            frames.extend(x.frame for x in t)
    # Idle blink must turn the caret on/off without changing either mate.
    t, _ = replay(path, 'LP . . 1 . . RP . .',True,blink=True)
    for i in (0,3,6):
        assert t[i].frame == t[i+2].frame != t[i+1].frame
        assert 0 < t[i+1].pixels <= 96
    frames.extend(x.frame for x in t)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline')
    parser.add_argument('elf')
    a = parser.parse_args()
    with redirect_stdout(io.StringIO()) as log:
        check(a.elf)
        new = edits(a.elf)
        stacks = re.findall(r'stack bytes touched UI/worker (\d+) (\d+)', log.getvalue())
        maximum = tuple(max(map(int,x)) for x in zip(*stacks))
        if a.baseline:
            old = edits(a.baseline)
            for k in ['digits','moves']:
                assert old[k][2] == new[k][2]
                assert new[k][1] <= old[k][1]
            for k in ['digits','moves','group']:
                assert new[k][1] <= old[k][1]
    for k in new:
        print(k, '30 keys, ARM instructions/LCD pixels:', old[k][:2] if a.baseline else '-', '->', new[k][:2])
    print('PASS typed/accepted/pasted/recalled delimiters, 191-byte draft, Calc + SYMB, blink;',
          len(frames), 'frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16],
          'UI/worker stack', maximum)
