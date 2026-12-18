"""SYMB row-only edit transitions on linked ARM. No hardware timing claims."""
import argparse
from pathlib import Path
from editor import replay

ROUTES = {
    'unchanged': ('SYMB ENTER F5 ENTER F6 ENTER ON ENTER 1 F6', (1,2,3,4,5,6,7,9)),
    'cancel-draft': ('SYMB DOWN ENTER SH 3 PLUS 1 LEFT RIGHT F6 ENTER F2 0 ON', (2,9,10,13)),
    'compile-edit': ('SYMB DOWN ENTER X PLUS 1 ENTER UP ENTER F6 . . DOWN ENTER LEFT RIGHT ENTER . .',
                     (2,8,9,13,16)),
    'pending-fail': ('SYMB DOWN ENTER X PLUS ENTER . . ENTER F6 UP ENTER ON . .', (2,8,9,11,12)),
    'cursor-blink': ('SYMB ENTER LEFT . . SH . . RIGHT F6 .', (1,9)),
    'last-slot': ('SYMB UP ENTER F6 ENTER X X2 F5 . . ENTER F5 DOWN ENTER ON', (2,3,4,10,11,13,14)),
    'direct': ('SYMB DOWN 1 ON 2 F5 . . ENTER F5 UP 3 F6', (2,3,4,8,9,11,12)),
}


def one_glyph_changed(old, new):
    # This release restores the original seven-column glyph and puts
    # the caret one pixel farther right. Compare exact nibble colors in
    # that patch, every other pixel bitwise, and the same LCD area.
    bitmaps = ((0x48,0xb4,0x84,0xb4,0x48), (0x6c,0x92,0x92,0x92,0x6c))
    assert old.pixels==new.pixels
    for y in range(127):
        a,b=old.frame[y*128:(y+1)*128],new.frame[y*128:(y+1)*128]
        if not 40<=y<50:
            assert a==b,y
            continue
        assert a[:30]==b[:30] and a[34:]==b[34:],y
        for frame,rows,width in zip((a,b),bitmaps,(6,7)):
            for col in range(8):
                x=60+col
                byte=frame[x//2]
                actual=(byte&15) if x&1 else byte>>4
                glyph=43<=y<48 and col<width and (rows[y-43]&(128>>col))
                expected=1 if col==width or glyph else 15
                assert actual==expected,(x,y,width,actual)


def check(candidate, baseline=None, wide_infinity=False):
    totals = [0]*4
    frames = 0
    for tag, (seq, compact) in ROUTES.items():
        toggles = dict(insns=True, blink=tag=='cursor-blink')
        got, hist = replay(candidate, seq, True, **toggles)
        assert len(got)==len(seq.split())
        for i in compact:
            assert got[i].pixels == 15483, (tag, i, got[i].key, got[i].pixels)
        if baseline:
            old, previous = replay(baseline, seq, True, **toggles)
            assert previous==hist, tag
            for i,(x,y) in enumerate(zip(old,got)):
                if wide_infinity and tag=="cancel-draft" and i==12:
                    one_glyph_changed(x,y)
                else:
                    assert x.frame==y.frame, (tag,x.key,x.pixels,y.pixels)
            counters = [sum(t.work for t in old), sum(t.work for t in got),
                        sum(t.pixels for t in old), sum(t.pixels for t in got)]
            print(tag, 'ARM instructions and LCD rectangle pixels, baseline/candidate:', *counters)
            totals = [a+b for a,b in zip(totals,counters)]
        frames += len(got)
    result = ('and reference history and frames match (exact seven-column delta checked)' if wide_infinity
              else 'and reference frames/history identical') if baseline else ''
    print('PASS', frames, 'SYMB frames; bounded transition transfers',result,*totals if baseline else [])


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('candidate',type=Path)
    p.add_argument('--baseline',type=Path)
    p.add_argument('--wide-infinity',action='store_true',help='exact comparison against six-column v37 glyph baseline')
    a=p.parse_args()
    if a.wide_infinity and not a.baseline:
        p.error('--wide-infinity requires --baseline')
    check(a.candidate,a.baseline,a.wide_infinity)
