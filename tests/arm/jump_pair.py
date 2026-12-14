"""APPS → Calc/SYMB: real pairing jumps, editor cursor, off-screen mate.
Counts linked ARM blocks and submitted LCD pixels, not device time.
"""
import argparse
import hashlib
from editor import replay
from fd import session, H, FatFs, snapshot, frames


def seed(s):
    return ('E\t'+s+'\t123\n').encode()


def typed(path, keys, expected, saved=None):
    v = FatFs({H: snapshot(1, saved)} if saved else {})
    req, mode, _ = session(path, keys+' ENTER . .', v)
    assert req == [(expected.encode(), 0)] and not mode, (keys, req)


def check(path):
    for keys, expr in [
            ('SIN 1 PLUS 2 RP SH F2 4', 'sin(41+2)'),
            ('SIN 1 PLUS 2 RP SH F2 SH F2 4', 'sin(1+24)'),
            ('SIN 1 2 3 4 RP LEFT LEFT LEFT SH F2 5', 'sin(12345)'),
            ('SIN SH F2 PLUS 5', 'sin()+5'),
            ('LP 1 SH F2 SH F2 RP PLUS 3', '(1)+3'),
            ('SIN COS 2 RP RP SH F2 1 PLUS', 'sin(1+cos(2))')]:
        typed(path, keys, expr)
    typed(path, 'UP SH F2', '123', seed('f(12)'))   # focused history: CopyR
    typed(path, 'UP F1 SH F2 4', 'f(412)', seed('f(12)'))
    # Starting at the outer closing bracket targets the entire matrix.
    typed(path, 'UP F1 SH F2 4', '[4[1,2],[3,4]]', seed('[[1,2],[3,4]]'))
    for text, left in [('sin(1]', 0), ('"\\\\(1)"', 2),
                       ('sin("a\\"(123)")', 3), ('([1)]', 0), ('1234', 2)]:
        ticks, h = replay(path, 'UP F1 '+'LEFT '*left+'SH F2', True, saved=seed(text))
        assert h == snapshot(1, seed(text))
        before, shifted, after = [t.frame for t in ticks[-3:]]
        assert before[:14*128] != shifted[:14*128]
        assert before[92*128:] == after[92*128:] and before != after
        frames.extend(t.frame for t in ticks)
    for start in ('', 'SYMB DOWN '):
        t, h = replay(path, start+'SIN X PLUS 1 RP LEFT SH F2 SH F2', True)
        assert not h
        a, b, c = (t[i].frame for i in (-5,-3,-1))
        assert a == c != b
        frames.extend(x.frame for x in t)


def long_jump(path, direct):
    prefix, body, suffix = '1+'*31+'sin(', '2+'*28+'3', ')'+ '+1'*31
    record = seed(prefix+body+suffix)
    init = 'UP F1 '+'LEFT '*len(suffix)
    lr = ['SH F2 ', 'SH F2 '] if direct else ['LEFT '*len(body), 'RIGHT '*len(body)]
    for n, expected in [(1, prefix+'4'+body+suffix), (2, prefix+body+'4'+suffix)]:
        typed(path, init+''.join(lr[:n])+'4', expected, record)
    t, h = replay(path, init+''.join(lr), True, saved=record)
    assert h == snapshot(1, record)
    if direct:
        frames.extend(x.frame for x in t)
        # Four-bit offscreen pointers replace a one-pixel scroll bar.
        for i, col, other in [(-5,6,249), (-3,249,6), (-1,6,249)]:
            def strip(x):
                return [t[i].frame[y*128+x//2] >> (0 if x&1 else 4)&15 for y in range(98,106)]
            assert strip(col) == [1]*8 and strip(other) == [15]*8
    route = t[len(init.split()):]
    return len(route), sum(x.work for x in route), sum(x.pixels for x in route)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args = p.parse_args()
    check(args.elf)
    after = long_jump(args.elf, True)
    count = len(frames)
    digest = hashlib.sha256(b''.join(frames)).hexdigest()[:16]
    before = long_jump(args.baseline or args.elf, False)
    assert before[0] == 114 and after[0] == 4 and after[1]*6 < before[1]
    print('PASS templates, nested and empty pairs, SYMB, quotes, mismatches, original history, LCD arrows')
    print('current frames', count, digest)
    print('186-byte draft, 57-char body, round trip (keys, ARM blocks, LCD pixels)', before, '->', after)
