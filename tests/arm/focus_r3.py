"""Datum R3: compare linked, transferred 4bpp frames and physical MATH keys."""
import argparse
from collections import Counter
from pathlib import Path
from editor import replay
from edition import png
from fatfs import FatFs, snapshot
from keypad import KEYS, run

KEYS.update(VARS=24, ABC=26, TAN=34, LN=35, LOG=36, XY=49, COMMA=48)
LETTERS = 'VARS MATH ABC X SIN COS TAN LN LOG X2 XY LP RP SLASH COMMA 7 8 9 TIMES 4 5 6 MINUS 1 2 3'.split()


def letters(s):
    return ' '.join(LETTERS[ord(c)-97] for c in s)


def repaint(path, seq):
    # A full redraw must commit exactly the same pixels as incremental LCD.
    ticks, _ = replay(path, seq, True)
    frames = []
    def observe(c, key, fb):
        if key is not None:
            frames.append(bytes(c.u.mem_read(fb, 128*127)))
        c.u.mem_write(c.sym['UIForceRefresh'], b'\x01')
    run(path, FatFs(), seq+' HOME', settings=True, observe=observe)
    assert len(ticks) == len(frames)
    for i, t in enumerate(ticks):
        assert t.frame == frames[i], (seq, i, t.key)
    return ticks


def diff(before, after, bounds, *, wrap_corners_removed=False):
    # No repaint expansion and no changed ink outside the editor cells.
    shifts = Counter()
    for i, (a, b) in enumerate(zip(before, after)):
        assert 0 <= a.pixels-b.pixels <= (72 if wrap_corners_removed else 0), (i, a.pixels, b.pixels)
        corners = Counter()
        for pos, (x,y) in enumerate(zip(a.frame, b.frame)):
            if x == y:
                continue
            assert bounds and bounds[0] <= pos//128 < bounds[1], (pos,i)
            for n in (4,0):
                pair = ((x>>n)&15, (y>>n)&15)
                if pair[0] != pair[1]:
                    if wrap_corners_removed and pair==(1,11):
                        row = pos//128
                        assert row in (96,107), (i,pos,pair)
                        corners[row] += 1
                    else:
                        assert pair in ((13,11), (6,4)), (i,pos,pair)
                        shifts[pair] += 1
        assert all(n <= 6 for n in corners.values()), (i,corners)
    if bounds:
        assert shifts[13,11] and shifts[6,4]
    return dict(shifts)


def focus(path, old, out):
    pair = '. 2 PLUS SIN 3 TIMES X'
    wrap = pair+' RP PLUS 5 LEFT LEFT SH F1 '+'LEFT '*8
    tests = [
        ('Pair', pair, (96,108)),
        ('Wrap', wrap, (96,108)),
        ('SYMB', 'SYMB DOWN ENTER SIN 2 TIMES X', (39,51)),
        ('Control', 'F1 DOWN DOWN', None),
        ('All', 'MATH', None)]
    if out:
        out.mkdir(exist_ok=True, parents=True)
    images = []
    for name, seq, bounds in tests:
        new = repaint(path, seq)
        n = len(seq.split())
        if old:
            orig, _ = replay(old, seq, True)
            if name != 'All':
                print(name, n, 'frames', diff(orig,new,bounds,wrap_corners_removed=(name=='Wrap')),
                      'LCD pixels on last tick', new[-1].pixels)
            images.extend([orig[-1].frame, new[-1].frame])
            if out:
                for tag, tick in [('r2',orig[-1]),('r3',new[-1])]:
                    (out/(name+'-'+tag+'.4bpp')).write_bytes(tick.frame)
    if out and images:
        png(out/'Datum-R2-R3.png', images, scale=2, width=2)
        png(out/'Math-R2-R3.png', images[-2:], scale=3, width=2)
    for seq in [wrap+' RIGHT RIGHT F5 F6 LEFT SH LEFT SH RIGHT',
                'SYMB DOWN ENTER SIN X RP SH F1 LEFT LEFT RIGHT F6',
                'LP '+'1 PLUS '*23+'2 RP SH F1 SH LEFT F5 RIGHT F6 SH RIGHT']:
        repaint(path, seq)


def picker(path, old):
    def pick(keys):
        return replay(path,'MATH '+keys+' F5',True)[0][-1].frame
    for i, name in enumerate(('fsolve','linsolve','inv','gcd','mean')):
        assert pick('DOWN '*i) == pick(letters(name)), name
    # F1 diff template is not removed from either search or Calc category.
    assert pick('RIGHT') == pick(letters('diff')) == replay(path,'F1 ENTER',True)[0][-1].frame
    for keys, row in [
        ('DOWN DOWN DOWN F5 1 2 RIGHT 8', b'gcd(12,8)\t4'),
        ('DOWN DOWN DOWN DOWN F5 2 COMMA 4', b'mean([2,4])\t3'),
        (letters('listmat')+' F5 1 COMMA 2 COMMA 3 COMMA 4',
         b'list2mat([1,2,3,4],2)\tmatrix[[1,2],[3,4]]'),
        (letters('negbinomialicdf')+' F5 1 RIGHT 1 SLASH 1 0 RIGHT 1 9 SLASH 1 0 0',
         b'negbinomial_icdf(1,1/10,19/100)\t1')]:
        _, h = replay(path,'MATH '+keys+' ENTER . .',True)
        assert h == snapshot(1,b'E\t'+row+b'\n'), (keys,h)
    seq = 'MATH '+letters('negbinomial')+' DOWN BS F4 UP F3 '+letters('fsolve')
    seq += ' BS BS RIGHT LEFT F3 RIGHT RIGHT RIGHT '+letters('x'*23)+' BS F3 F4 UP F6'
    print('PASS forced and partial query redraws',len(repaint(path,seq)))
    if not old:
        return
    # Same paths; exclude launch, popup open and clear. Compare every
    # transferred search frame; the empty All screen intentionally differs.
    names = ['fsolve','betad','negbinomial','inv','mean','sin','xa','gcd']
    route = '. MATH '+' F3 '.join(letters(x) for x in names)
    before, after = [replay(elf,route,True,insns=True)[0] for elf in (old,path)]
    total = [0]*4
    i = 2
    for word in names:
        j = i+len(word)
        pairs = list(zip(before[i:j],after[i:j]))
        assert all(a.frame == b.frame for a,b in pairs), word
        data = [sum(getattr(t,metric) for t in group[i:j])
                for group in (before,after) for metric in ('work','pixels')]
        total = list(map(sum,zip(total,data)))
        print(word,'R2 vs R3 (ARM,LCD)',data)
        i = j+1
    print('typed total (ARM,LCD)', total)
    assert i == len(before)+1 and total[2]<total[0] and total[3]<total[1]


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    p.add_argument('--out', type=Path)
    args = p.parse_args()
    focus(args.elf,args.baseline,args.out)
    picker(args.elf,args.baseline)
    print('PASS Datum + MATH R3')
