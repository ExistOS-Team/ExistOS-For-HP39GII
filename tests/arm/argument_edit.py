"""APPS -> Calc/SYMB. Local pair insertion, temporary ink and field navigation.
Pass --baseline with the opt38 ELF to reproduce its different submitted input.
ARM instruction counts and LCD areas below are proxies, not device timings.
"""
import argparse
import hashlib
import io
import re
from contextlib import redirect_stdout
from editor import replay
from fd import H, KEYS, FatFs, frames, session, snapshot

KEYS.update(COMMA=48)
BUG = 'SIN 1 PLUS 2 3 LEFT LEFT LP 4 PLUS 5 RIGHT TIMES'
OLD = 'sin(1+(4+52*3))'
NEW = 'sin(1+(4+5)*23)'


def seed(expr):
    return ('E\t'+expr+'\t0\n').encode()


def submit(path, keys, expected, answer=None, saved=None):
    v = FatFs({H: snapshot(1, saved)} if saved else {})
    requests, mode, _ = session(path, keys+' ENTER . .', v)
    assert requests == [(expected.encode(), 0)] and not mode, (keys, requests)
    if answer:
        row = v.files[H].splitlines()[-1].split(b'\t')
        assert row[:3] == [b'E', expected.encode(), answer.encode()], row


def check(path):
    # Accepted outer closer, untouched template preview and explicit inner
    # acceptance must all produce the same submission, not an ENTER repair.
    for k in (BUG, BUG.replace('3 LEFT', '3 RP LEFT LEFT'), BUG.replace('RIGHT', 'RP')):
        submit(path, k, NEW, 'sin(208)')
    submit(path, 'SYMB DOWN ENTER '+BUG+' ENTER . . ENTER SH LP F6 APPS SH RP',
           NEW, 'sin(208)')  # save, compile, reopen f2 and copy its actual text
    submit(path, 'LP 1 PLUS 2 3 LEFT LEFT LP 4 PLUS 5 RIGHT TIMES',
           '(1+(4+5)*23)', '208')
    submit(path, '1 PLUS 2 3 LEFT LEFT LP SH RIGHT RP', '1+(23)', '24')
    submit(path, 'SIN 1 PLUS 2 3 LEFT LEFT LP BS', 'sin(1+23)', 'sin(24)')
    submit(path, 'SH 5 1 COMMA 2 LEFT LP 3 RP TIMES', '[1,(3)*2]', '[1,6]')
    submit(path, 'LP 2 LEFT SH 5 1 SH 6 PLUS', '([1]+2)')
    submit(path, 'UP F1 LEFT LEFT LEFT LP 4 PLUS 5 RP TIMES', NEW, saved=seed('sin(1+23)'))
    submit(path, 'UP F1 LEFT LEFT LP', '"1(2"', saved=seed('"12"'))
    for start, finish in [('', ''), ('SYMB DOWN ENTER ', ' SH LP F6 APPS SH RP')]:
        submit(path, start+'SH PLUS X X2 SH DOWN SH DOWN 1 SH DOWN 1 0 0'+finish,
               'sum(x^2,x,1,100)', '338350')
        submit(path, start+'SH PLUS SIN X SH DOWN SH UP SLASH 2 SH DOWN SH DOWN 1 SH DOWN 1 0'+finish,
               'sum(sin(x)/2,x,1,10)')
    # An unmatched bracket and a quoted comma cannot steal the cursor.
    for expr, left in [('f(1,23]', 4), ('"123,4"', 4), ('([1,2)]', 4)]:
        k = 'UP F1 '+'LEFT '*left+'SH DOWN 9'
        submit(path, k, expr[:-left]+'9'+expr[-left:], saved=seed(expr))


def ink(path):
    for rich in (False, True):
        for prefix, x, y in [('', 7, 96), ('SYMB DOWN ENTER ', 60, 39)]:
            t, h = replay(path, prefix+'LP 1 RIGHT LEFT RP LEFT', rich)
            assert not h
            frames.extend(i.frame for i in t)
            temp, moved, back, _, accepted = [i.frame for i in t[-5:]]
            assert temp == back != moved
            diffs = []
            for j, (a, b) in enumerate(zip(temp, accepted)):
                for shift in (4, 0):
                    old, new = a >> shift & 15, b >> shift & 15
                    if old != new:
                        xx, yy = (j%128)*2+(not shift), j//128
                        assert x+14 <= xx < x+20 and y <= yy < y+11
                        assert (old, new) == (4, 1), (xx, yy, old, new)
                        diffs.append((xx, yy))
            assert diffs  # cursor and underline unchanged; only preview ink darkens
    for n in (188, 189):  # 190/191 bytes incl. an existing generated outer pair
        t, h = replay(path, 'LP '+'1 '*n+'LP', True)
        assert not h and t[-1].frame[93*128:] == t[-2].frame[93*128:]
        assert t[-1].frame != t[-2].frame  # a visible refusal above the editor
        frames.extend(i.frame for i in t[-2:])


def navigate(path, direct):
    # Five sums of fractions: the two interior field ends are not reachable
    # via a line-end or opposite-bracket shortcut. Check both destinations
    # by appending ^2, then measure just the same round trip without editing.
    terms = ['+'.join(f'{n}/{d}' for d in range(2, 9)) for n in range(1, 6)]
    expr = '['+','.join(terms)+']'
    a = 1+len(','.join(terms[:2]))
    b = 1+len(','.join(terms[:3]))
    init = 'UP F1 SH LEFT '+'RIGHT '*a
    fwd, back = ('SH DOWN ', 'SH UP ') if direct else ('RIGHT '*(b-a), 'LEFT '*(b-a))
    for dest, move in ((b, fwd), (a, fwd+back)):
        submit(path, init+move+'X2', expr[:dest]+'^2'+expr[dest:], saved=seed(expr))
    t, h = replay(path, init+fwd+back, True, insns=True, saved=seed(expr))
    assert h == snapshot(1, seed(expr))
    part = t[len(init.split()):]
    if direct:
        frames.extend(i.frame for i in part)
    return len(part), sum(i.work for i in part), sum(i.pixels for i in part)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args = p.parse_args()
    with redirect_stdout(io.StringIO()) as log:
        check(args.elf)
        ink(args.elf)
        after = navigate(args.elf, True)
        peak = tuple(max(map(int, part)) for part in zip(
            *re.findall(r'stack bytes touched UI/worker (\d+) (\d+)', log.getvalue())))
        digest = hashlib.sha256(b''.join(frames)).hexdigest()[:16]
        count = len(frames)
        if args.baseline:
            submit(args.baseline, BUG, OLD, 'sin(161)')
        before = navigate(args.baseline or args.elf, False)
    assert before[0] == 56 and after[0] == 4
    assert after[1] < before[1] and after[2] < before[2]
    if args.baseline:
        print('opt38 -> current, same keys:', OLD, '->', NEW)
    print('141-byte list, fields 2 -> 3 -> 2 (keys, ARM instructions, LCD pixels)', before, '->', after)
    print('PASS Calc/SYMB, pairs, quote/invalid boundaries, ink, full editor;',
          count, 'frames', digest, 'UI/worker stack', peak)
