#!/usr/bin/env python3
"""Validate shared layout on linked firmware: no host-side mock glyphs."""
from argparse import ArgumentParser
from pathlib import Path
from edition import png
from natural_equation_review import run
from operator_ink_rc3 import TOP, BOTTOM, SUM, PRODUCT, bitmap, matches

DRAFT=(0,76,128,112)
RESULT=(20,40,235,100)

def frame(elf, expr, pretty=False):
    if pretty:
        req,hist,f=run(elf,'UP F4 F2','x',expr)
        assert not req and hist==[('E','x',expr)]
    else:
        req,hist,f=run(elf,'UP F1',expr)
        assert not req and hist==[('E',expr,'0')]
    return f[-1]

def line_axis(rows,x):
    ys=[y for y,r in enumerate(rows) if r[x:x+5]=='#####']
    assert len(ys)==1,(x,ys)
    return ys[0]

def digit(rows,x,axis):
    return tuple(r[x:x+5] for r in rows[axis-4:axis+4])

def hooks(rows,xoff):
    tops=matches(rows,TOP)
    bottoms=matches(rows,BOTTOM)
    assert len(tops)==len(bottoms)==1,(tops,bottoms)
    x,y=tops[0]
    assert bottoms[0][0]==x
    yb=bottoms[0][1]+3
    axis=line_axis(rows,x-xoff)
    assert y<axis<yb and y+yb==2*axis,(y,axis,yb)
    return x,axis

def check(elf,old=None,out=None):
    shots=[]
    for expr, columns in (
        ('2+(2+sqrt(2))+2',(21,41)),
        ('2+[2,{2,2}]+2',(21,39,51)),
        ('2+sin(2)+2',(39,)),
        ('2+int(2,x,0,1)+2',(32,)),
        ('2+sum(2,x,0,1)+2',(36,)),
        ('2+diff(2,x,2)+2',(39,)),
    ):
        now=frame(elf,expr)
        rows=bitmap(now,*DRAFT)
        a=line_axis(rows,9)
        ref=digit(rows,3,a)
        assert sum(r.count('#') for r in ref)>=10
        for x in columns:
            assert digit(rows,x,a)==ref,(expr,x,a,digit(rows,x,a),ref)
        if old: shots.append(frame(old,expr))
        shots.append(now)
    for expr in ('2+int(2,x,0,1)','2+int(2,x,1,((1)/(2)))','2+int(2,x,((1)/(2)),1)'):
        a,b=frame(elf,expr),frame(elf,expr,True)
        hooks(bitmap(a,*DRAFT),6)
        hooks(bitmap(b,*RESULT),8)
        if old: shots.append(frame(old,expr))
        shots.extend((a,b))
    for expr,mask in (('2+sum(2,x,1,3)',SUM),('2+product(2,x,1,3)',PRODUCT)):
        for pretty,area in ((False,DRAFT),(True,RESULT)):
            f=frame(elf,expr,pretty)
            rows=bitmap(f,*area)
            marks=matches(rows,mask)
            assert len(marks)==1,(expr,pretty,marks)
            x,y=marks[0]
            a=line_axis(rows,x-(11 if pretty else 9))
            assert y+len(mask)//2==a,(expr,y,a)
    plain=bitmap(frame(elf,'2+((1)/(3))'),*DRAFT)
    a=line_axis(plain,9)
    assert '##########' in plain[a][15:32],plain[a]
    # Parentheses around a tall fraction expand, but its neighbour remains
    # on the same axis; the paired sides must both enclose the tall box.
    stretch=bitmap(frame(elf,'2+(2+((1)/(3)))'),*DRAFT)
    a=line_axis(stretch,9)
    assert any(all(r[x]=='#' for r in stretch[a-7:a+7]) for x in range(16,22))
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        # Six list / inline examples above; three operator columns below.
        count=12 if old else 6
        png(out.with_stem(out.stem+'-inline'),shots[:count],1,2 if old else 1)
        png(out.with_stem(out.stem+'-integrals'),shots[count:],1,3 if old else 2)
    print('PASS linked common digit axis through brackets/radical/call/integral/sum/derivative, centered integral hooks, large operators, fraction bar and tall parentheses')

if __name__=='__main__':
    ap=ArgumentParser(description=__doc__)
    ap.add_argument('elf',type=Path)
    ap.add_argument('--old-elf',type=Path)
    ap.add_argument('--out',type=Path)
    a=ap.parse_args()
    check(a.elf,a.old_elf,a.out)
