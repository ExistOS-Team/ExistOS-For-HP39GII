#!/usr/bin/env python3
"""Visible inner and outer cursor poses through real linked key dispatch."""
from argparse import ArgumentParser
from pathlib import Path
from edition import png
from natural_equation_review import run

TOP, BOT = 76, 112

def ink(frame, x, y):
    b=frame[y*128+x//2] >> (0 if x&1 else 4)
    return (b&15)==1

def pixels(frame):
    return {(x,y) for y in range(TOP,BOT) for x in range(2,173) if ink(frame,x,y)}

def positions(a,b,gap,height=12,same_axis=True):
    prior,after=pixels(a),pixels(b)
    erased=prior-after
    added=after-prior
    ex={x for x,y in erased}
    ax={x for x,y in added}
    assert len(ex)==len(ax)==1 and len(added)==height,(ex,ax,len(erased),len(added))
    assert ax.pop()-ex.pop()==gap,(erased,added,gap)
    if same_axis:
        assert len(erased)==height and {y for x,y in erased}=={y for x,y in added}
    return len(erased)+len(added)

def pair(elf, seq, assume='RIGHT', seed=None):
    k=seq+' '+assume
    req,_,frames=run(elf,k,seed)
    assert not req
    i=len(seq.split())-1
    return frames[i],frames[i+len(assume.split())]

def check(elf, old=None, out=None):
    shots=[]
    for name,seq,gap,inside_axis,prior in (
        ('differential variable','F1 2 X SH DOWN SH UP',3,True,True),
        ('integral body','F1 2 X',18,True,False),
        ('summand','SH PLUS X',3,True,True),
        ('radicand','SH X2 2',4,True,False),
    ):
        inner,outside=pair(elf,seq)
        changes=positions(inner,outside,gap,same_axis=inside_axis)
        assert changes==24
        print(name,gap,'px, 24 changed raster pixels')
        if old:
            a,b=pair(old,seq,'SH RIGHT')
            if prior: assert pixels(a)==pixels(b),(name,'old cursors did not overlap')
            shots.extend((a,b))
        shots.extend((inner,outside))
    for k,req,result in (
        ('F1 2 X SH DOWN SH UP RIGHT PLUS 2','int(x,x)+2','1/2*x^2+2'),
        ('SH PLUS X RIGHT PLUS 2','sum(x,x,1,3)+2','8'),
        ('SH X2 2 RIGHT PLUS 2','sqrt(2)+2','sqrt(2)+2'),
    ):
        # For sum, revisit and fill the two blank bounds before committing.
        if k.startswith('SH PLUS'):
            k='SH PLUS X SH DOWN 1 SH DOWN 3 RIGHT PLUS 2'
        got,hist,_=run(elf,k+' ENTER . .')
        assert got==[req] and hist[-1]==('E',req,result),(k,got,hist)
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        png(out,shots,1,4 if old else 2)
        threshold=bytes(((15 if i>>4>=8 else 0)<<4)|(15 if i&15>=8 else 0) for i in range(256))
        png(out.with_stem(out.stem+'-1bit'),[f.translate(threshold) for f in shots],1,4 if old else 2)
    print('PASS visible cursor exits, paired frames and byte-identical linked calculations')

if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--old-elf',type=Path)
    p.add_argument('--out',type=Path)
    a=p.parse_args()
    check(a.elf,a.old_elf,a.out)
