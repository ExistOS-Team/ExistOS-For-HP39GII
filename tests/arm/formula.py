"""Replay 2D formula panning from an on-volume history and real Calc entries.

With --baseline compare formula pixels to the earlier same-compiler image.
Header, softkeys, and the selected card behind the popup intentionally changed.
Counts are for linked ARM instructions/blocks and submitted LCD rectangles.
"""
import argparse
import hashlib
from math import factorial
from editor import replay
from fatfs import snapshot


def crop(frame):
    return b''.join(frame[y*128+5:y*128+123] for y in range(32, 105))


def movement(path, insns=False):
    # Include both long and tall results. Startup, dialog opening, and
    # choosing a different entry are not included in the panning counts.
    n = 8
    matrix = '[[' + '],['.join(','.join(str(i*n+j) for j in range(n))
                                for i in range(n)) + ']]'
    roots = '[' + ','.join('sqrt(%d)/%d' % (i, i*3) for i in range(1, 17)) + ']'
    records = [('matrix(8,8)', matrix), ('seq(sqrt(x)/(3*x),x,1,16)', roots),
               ('125!', str(factorial(125)))]
    saved = ''.join('E\t%s\t%s\n' % r for r in records).encode()
    groups = [
        ('open', '. UP F4'),
        ('integer', 'RIGHT '*6+'LEFT '*6),
        ('prev', 'F2 F4'),
        ('radicals', 'RIGHT '*5+'LEFT '*5),
        ('matrix', 'F4'),
        ('vertical', 'DOWN DOWN UP UP'),
    ]
    t, h = replay(path, ' '.join(s for _, s in groups), True, insns=insns, saved=saved)
    assert h == snapshot(1, saved)
    result = {}
    pos = 0
    for group, names in groups:
        end = pos+len(names.split())
        if group in ('integer', 'radicals', 'vertical'):
            ticks = t[pos:end]
            result[group] = sum(v.work for v in ticks), sum(v.pixels for v in ticks)
            assert crop(t[pos-1].frame) == crop(ticks[-1].frame)
            assert all(crop(t[i-1].frame) != crop(t[i].frame) for i in range(pos, end))
        pos = end
    print('instructions' if insns else 'blocks', 'and pixels:', result)
    return [crop(v.frame) for v in t[2:]], result


def edges(path):
    big = str(factorial(125))
    saved = ('E\t125!\t'+big+'\n').encode()
    t, h = replay(path, 'UP F4 SH RIGHT RIGHT SH LEFT LEFT F2 F2 RIGHT F1', True, saved=saved)
    assert h == snapshot(1, saved)
    assert t[1].frame == t[6].frame == t[7].frame != t[3].frame == t[4].frame
    assert t[4].pixels == t[7].pixels == t[10].pixels == 0
    # With an uncopyable exact result, F1 refuses and keeps the draft; do
    # not truncate, silently clear, or submit it. Input copy remains usable.
    t, h = replay(path, '2 SH F4 F1 F6 PLUS 3 ENTER . .', True, saved=saved)
    assert h.endswith(b'E\t2+3\t5\n')
    # Both -> Result -> Input, copying the expression, not its answer.
    t, h = replay(path, '1 PLUS 2 ENTER . . UP F4 F2 F2 F1 PLUS 3 ENTER . .', True)
    assert h.endswith(b'E\t1+2\t3\nE\t1+2+3\t6\n')
    # A failed expression is still in the draft. Recall for repair once.
    t, h = replay(path, '1 PLUS ENTER . . UP F4 ENTER 3 ENTER . .', True)
    assert b'!\t1+\t' in h and h.endswith(b'E\t1+3\t4\n')
    # F4/F5 navigation returns to the viewed card in history, not the prior
    # focus. A SHIFT+F4 preview returns to the editor even after F<>D.
    t, h = replay(path, '1 SLASH 2 ENTER . . 4 ENTER . . UP F4 F4 F6 F1 PLUS 1 ENTER . .', True)
    assert h.endswith(b'E\t1/2+1\t3/2\t1.5\n')
    t, h = replay(path, '1 SLASH 2 ENTER . . 4 SH F4 F3 F6 PLUS 1 ENTER . .', True)
    assert h.endswith(b'E\t1/2\t1/2\t0.5\nE\t4+1\t5\n')


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--baseline')
    cli.add_argument('--instructions', action='store_true')
    cli.add_argument('elf')
    args = cli.parse_args()
    expected, scores = movement(args.elf)
    if args.baseline:
        old, previous = movement(args.baseline)
        assert old == expected
        for group in scores:
            assert scores[group][0] < previous[group][0]
            assert scores[group][1] < previous[group][1]
    if args.instructions:
        assert movement(args.elf, True)[0] == expected
        if args.baseline:
            assert movement(args.baseline, True)[0] == expected
    edges(args.elf)
    print('PASS formula viewport, edge jumps, recall, errors, draft, F<>D and focus',
          len(expected), hashlib.sha256(b''.join(expected)).hexdigest()[:16])
