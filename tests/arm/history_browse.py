"""Actual APPS -> Calc history. Check both tails and committed pixels.

Use --baseline with an opt21 ARM sys.elf from the same compiler. Counts are
Unicorn ARM926 translated blocks and LCD submission areas, not real timings.
"""
import argparse
import hashlib
from math import factorial

from editor import replay
from fatfs import snapshot


def history(path, old):
    frames = []

    def play(path_, saved, natural, seq):
        ts, h = replay(path_, seq, natural, saved=saved)
        assert h == snapshot(1, saved)
        if path_ == path:
            frames.extend(t.frame for t in ts)
        return ts

    def tail(path_, natural, tag, a, b):
        # Only the last byte changes: the old input never scrolled, and
        # adding a status prefix hid the last 2/4 bytes of 255-byte output.
        length = 17 if tag == 'input' else 23
        seq = 'UP'+' SH RIGHT'*length+' RIGHT'+' SH LEFT'*length+' LEFT'
        last = []
        for text in (a, b):
            data = (text+'\n').encode()
            ts = play(path_, data, natural, seq)
            edge = ts[2*length+1]
            assert ts[0].frame == ts[-1].frame
            assert edge.frame == ts[2*length].frame
            if path_ == path:
                assert edge.pixels == ts[-1].pixels == 0
                assert ts[0].frame != edge.frame
            last.append(edge.frame)
        assert (last[0] != last[1]) == (path_ == path), (tag, natural)

    for natural in (False, True):
        for candidate in [path] + ([old] if old else []):
            for label, base, suffix in [('input', 'E\t'+'1+'*95, '\t96'),
                                        ('answer', 'E\tQ\t'+'1'*254, ''),
                                        ('error', '!\tQ\t'+'W'*254, '')]:
                tail(candidate, natural, label, base+'1'+suffix, base+'9'+suffix)
        # Output-only pans on unchanged, valid history must match all pixels,
        # including the restored selection stripe and the short input line.
        for label, expr, ans in [('integer', '125!', str(factorial(125))),
                                 ('fraction', 'Q', '12345678901234567890123456789012345678901234567890123456789012345678901/97'),
                                 ('radicals', 'Q', '+'.join('sqrt(%d)' % i for i in range(105, 113)))]:
            data = ('E\t2^9\t512\nE\t9^20\t'+str(9**20)+'\nE\t'+expr+'\t'+ans+'\n').encode()
            seq = 'UP'+' RIGHT'*6+' LEFT'*6+' F6'
            now = play(path, data, natural, seq)
            assert now[0].frame == now[-2].frame
            if old:
                prev = play(old, data, natural, seq)
                assert [t.frame for t in prev] == [t.frame for t in now]
                def work(ticks):
                    pan = ticks[1:-1]
                    return sum(x.work for x in pan), sum(x.pixels for x in pan)
                a, b = work(prev), work(now)
                print('natural' if natural else 'plain', label, 'blocks/pixels', a, '->', b)
                assert b[0] < a[0] and b[1] < a[1]
                if label == 'integer':
                    assert b[0]*2 < a[0]
        # Jump without rewriting the saved history or changing a draft.
        # Stay beneath the format-migration threshold when adding one
        # result; history_r5.py separately asserts the 21st write and
        # actual search/delete at the full expanded capacity.
        data = ''.join('E\t%d\t%d\n' % (i, i) for i in range(19)).encode()
        seq = '7 UP SH UP SH DOWN SH UP F6'
        ts = play(path, data, natural, seq)
        assert ts[1].frame == ts[5].frame and ts[3].frame == ts[7].frame
        assert ts[1].frame != ts[3].frame and ts[0].frame == ts[-1].frame
        _, h = replay(path, seq+' PLUS 3 ENTER . .', natural, saved=data)
        assert h.endswith(b'E\t7+3\t10\n')
        _, h = replay(path, 'UP SH UP ENTER PLUS 3 ENTER . .', natural, saved=data)
        assert h.endswith(b'E\t0+3\t3\n')
    print('PASS history: 191-byte input and 255-byte output/error, jumps,',
          len(frames), 'frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    args = parser.parse_args()
    history(args.elf, args.baseline)
