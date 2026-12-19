#!/usr/bin/env python3
"""Physical entry and raster agreement between Natural operators and full 2D."""
import argparse
from pathlib import Path

from edition import png
from natural_equation_review import run

SUM = (
    '###########', ' #        #', '  #        ', '  #        ',
    '   #       ', '    #      ', '     #     ', '    #      ',
    '   #       ', '   #       ', '  #        ', ' #        #', '###########',
)
PRODUCT = ('###########',) + ('  #     #  ',)*11 + (' ###   ### ',)
TOP = ('    ## ', '    # #', '    #  ', '   ##  ')
BOTTOM = ('  ##   ', '  #    ', '# #    ', ' ##    ')

def bitmap(frame, left, top, right, bottom):
    return [
        ''.join('#' if (frame[y*128+x//2] >> (0 if x&1 else 4) & 15)==1 else ' '
                for x in range(left,right))
        for y in range(top,bottom)
    ]

def matches(rows, pattern):
    w,h=len(pattern[0]),len(pattern)
    found=[]
    for y in range(len(rows)-h+1):
        for x in range(len(rows[y])-w+1):
            if all(rows[y+j][x:x+w]==line for j,line in enumerate(pattern)):
                found.append((x,y))
    return found

LEFT_PAREN = (' #',) + ('# ',)*12 + (' #',)

def scopes_and_overloads(elf):
    pictures=[]
    for keys,expr,result in (
        ('SH PLUS X PLUS ALPHA 2 SH DOWN 1 SH DOWN 3','sum(x+y,x,1,3)','3*y+6'),
        ('SH PLUS NEG X SH DOWN 1 SH DOWN 3','sum(-x,x,1,3)','-6'),
        ('UP F1','product(x+1,x,1,3)','24'),
    ):
        seed=expr if keys=='UP F1' else None
        req,hist,f=run(elf,keys+' ENTER . .',seed)
        assert req==[expr] and hist[-1]==('E',expr,result),(keys,req,hist)
        pane=f[len(keys.split())-1]
        assert matches(bitmap(pane,0,76,120,112),LEFT_PAREN),(expr,'missing scope brackets')
        pretty=run(elf,'UP F4 F2','x',expr)[2][-1]
        pictures.extend((pane,pretty))
    # Already explicit grouping is not duplicated, nor is a minus in 1e-3.
    for expr in ('sum((x+y),x,1,3)','sum(1e-3,x,1,3)'):
        p=run(elf,'UP F1',expr)[2][-1]
        assert not matches(bitmap(p,0,76,120,112),LEFT_PAREN),(expr,'redundant brackets')
    for expr,result in (
        ('diff(x^2*y^2,x,y)','4*x*y'),
        ('diff(x^2*y^2,[x,y])','[2*x*y^2,x^2*2*y]'),
    ):
        req,hist,f=run(elf,'UP F1 ENTER . .',expr)
        assert req==[expr] and hist[-1]==('E',expr,result),(expr,req,hist)
        pretty=run(elf,'UP F4 F2','x',expr)[2][-1]
        for pane,edges in ((f[1],(0,76,120,112)),(pretty,(30,45,225,95))):
            assert not matches(bitmap(pane,*edges),('####################',)),(expr,'false nth derivative')
        pictures.extend((f[1],pretty))
    print('PASS scoped sums/products, scientific notation, mixed derivative and derivative-list overloads')
    return pictures

def check(elf, out=None, old=None):
    shots=[]
    for seq,expr,result in (
        ('SH PLUS X SH DOWN 1 SH DOWN 3','sum(x,x,1,3)','6'),
        ('F1 2 X SH DOWN 0 SH DOWN 2','int(x,x,0,2)','2'),
        ('F1 1 X X2 SH DOWN 2','diff(x^2,x,2)','2'),
        ('F1 1 X X2','diff(x^2,x)','2*x'),
    ):
        req,hist,frames=run(elf,seq+' ENTER . .')
        assert req==[expr] and hist[-1]==('E',expr,result),(seq,req,hist)
        shots.append(frames[len(seq.split())-1])
    for expr,sign in (
        ('sum(x,x,1,3)',SUM),('product(x,x,1,3)',PRODUCT),
        ('int(x,x,0,2)',TOP),('diff(x^3,x,2)',('####################',)),
    ):
        req,history,nat=run(elf,'UP F1',expr)
        assert not req and history==[('E',expr,'0')]
        req,history,pretty=run(elf,'UP F4 F2','x',expr)
        assert not req and history==[('E','x',expr)]
        n=bitmap(nat[-1],0,76,120,112)
        p=bitmap(pretty[-1],30,45,225,95)
        assert len(matches(n,sign))==len(matches(p,sign))==1,(expr,matches(n,sign),matches(p,sign))
        if sign is TOP:
            for pane in n,p:
                assert len(matches(pane,BOTTOM))==1
                assert matches(pane,BOTTOM)[0][0]==matches(pane,TOP)[0][0]
        if old:
            prev=run(old,'UP F1',expr)[2][-1]
            assert not matches(bitmap(prev,0,76,120,112),sign),(expr,'control unexpectedly matched')
            shots.append(prev)
        shots.extend((nat[-1],pretty[-1]))
    aliases=[]
    for expr in ('diff(x^3,x,2)','derive(x^3,x,2)'):
        aliases.append(run(elf,'UP F1',expr)[2][-1][76*128:112*128])
    assert aliases[0]==aliases[1]
    raw='int("ff",16)'
    req,hist,frames=run(elf,'UP F1 ENTER . .',raw)
    assert req==[raw] and hist[-1]==('E',raw,'255')
    assert not matches(bitmap(frames[1],0,76,120,112),TOP)
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        png(out,shots,2,4)
    print('PASS four physical calculus routes, four linked draft/result operator masks, derivative aliases and radix overload')
    return scopes_and_overloads(elf)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--old-elf',type=Path)
    p.add_argument('--out',type=Path)
    a=p.parse_args()
    check(a.elf,a.out,a.old_elf)
