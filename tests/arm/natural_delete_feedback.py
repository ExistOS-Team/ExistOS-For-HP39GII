#!/usr/bin/env python3
"""Linked Natural delete confirmation and unchanged-axis fixtures."""
from pathlib import Path
from fractions import Fraction
import argparse
from edition import png
from natural_equation_review import run
from natural_keys import KEYS,SETUP
from fd import H,CFG,FatFs
from keypad import run as keypad

CASES=(
    ('1+sqrt(49)','BS','1+sqrt(49)',8),
    ('1+sqrt(49)','BS BS 4','1+4',5),
    ('sqrt(49)','LEFT BS','sqrt(4)',2),
    ('sqrt(sqrt(16))','LEFT BS BS 9','sqrt(9)',3),
    ('((1)/(23))','LEFT BS','((1)/(2))',Fraction(1,2)),
    ('abs(-23)','LEFT BS','abs(-2)',2),
    ('1+root(64,3)','BS BS 2','1+2',3),
    ('1+sum(1,x,1,24)','BS BS 2','1+2',3),
    ('1+x^alpha','BS BS 2','1+2',3),
    ('1+x**pi','BS BS 2','1+2',3),
    ('1+sqrt(pi)','LEFT BS 9','1+sqrt(9)',4),
    ('1+sqrt(49)','BS ON','1+sqrt(49)',8),
    ('1+sqrt(49)','BS F6','1+sqrt(49)',8),
    ('1+sqrt(49)','BS BS|BS 4','1+4',5),
    ('1+sqrt(49)','BS|BS','1+sqrt(49)',8),
    ('1+sqrt(49)','BS LEFT BS','1+sqrt(4)',3),
    ('1+sqrt(49)','BS APPS','1+sqrt(49)',8),
    ('1+sqrt(49)+2','LEFT LEFT BS BS 5','1+5+2',8),
    ('1!=2','SH LEFT RIGHT RIGHT BS 4','142',142),
    ('sqrt(49)','SH LEFT RIGHT BS 2','sqrt(249)',None),
    ('1+'*60+'sqrt(49)','BS BS 3','1+'*60+'3',63),
)

def judge(elf):
    for seed,keys,want,value in CASES:
        req,h,_=run(elf,'UP F1 '+keys+' ENTER . .',seed)
        assert req==[want] and h[-1][:2]==('E',want),(seed,keys,req,h)
        if value is not None: assert Fraction(h[-1][2])==value,(seed,h,value)
    for keys,want in [
        ('SH X2 BS 4','4'),
        ('1 PLUS 4 ABC BS','1+4'),
        ('1 PLUS 4 ABC 2 RIGHT BS','1+((4)/(2))'),
        ('1 PLUS 4 ABC 2 RIGHT BS BS 7','1+7'),
        ('SH X2 4 PLUS 2 ABC BS RP','sqrt(4+2)'),
        ('3 X2 BS','3^2'),
        ('3 X2 BS BS 4','4'),
        ('1 PLUS 2 SH F1 F5 X2 BS F6 PLUS 3','1+2+3'),
    ]:
        req,_,_=run(elf,keys+' ENTER . .')
        assert req==[want],(keys,req,want)
    def reach(path,confirm):
        held,clock=None,0
        def key(name):
            nonlocal clock,held
            clock+=60
            if name=='HOLD':
                held=KEYS['BS']
                return (0x10000|held,clock,held)
            if name=='REPEAT':
                clock+=290
                return (None,clock,held)
            if name=='RELEASE':
                release,held=held,None
                return (release,clock,None)
            return (None if name=='.' else KEYS[name]|0x10000,clock,None)
        disk=FatFs({CFG:SETUP})
        keypad(path,disk,'1 PLUS 4 ABC 2 RIGHT HOLD REPEAT REPEAT REPEAT RELEASE '+
               ('HOLD REPEAT REPEAT RELEASE 8 ' if confirm else '')+'ENTER . . HOME',
               settings=True,physical=key)
        exp=b'E\t1+8\t9' if confirm else b'E\t1+((4)/(2))\t3'
        assert exp in disk.files[H],disk.files
    for confirm in (False,True): reach(elf,confirm)
    print('PASS guarded Natural BS: groups, nested boundaries, fields, symbols, repeat/release/FIFO and unchanged submission')

def axis(elf,baseline=False):
    # Recover a plain Natural line using the actual editor/HW event path.
    # Counts are black-nibble pixels from the 4bpp System frame, not a
    # typesetting mockup. y=76..111 is the draft pane alone.
    _,_,f=run(elf,'UP F1','1+2-3*4/5')
    raw=f[1]
    def ink(x,y):
        b=raw[y*128+x//2]
        return ((b&15) if x&1 else b>>4)==1
    def rows(left):
        return {y:sum(ink(x,y) for x in range(left,left+6))
                for y in range(76,112)}
    plus,minus,times=[rows(3+6*i) for i in (1,3,5)]
    axis=max(plus,key=plus.get)
    center=max(minus,key=minus.get)
    bottom=max(y for y in times if times[y])
    if baseline:
        assert (axis-center,axis-bottom)==(2,1),(axis,center,bottom)
    else:
        assert axis==center==bottom,(axis,center,bottom)
        assert plus[axis]==5 and minus[axis]==5 and times[axis]==2
    print('Natural 12-row axis: plus/minus/dot bottom',axis,center,bottom)

def capture(elf):
    for seed in ('1+2-3*4/5=6','sqrt(1+2-3*4/5)','1*2-3+4','1<=2+3>=4','theta+pi-oo'):
        _,_,f=run(elf,'UP F1',seed)
        yield f[1]

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--old-elf',type=Path)
    p.add_argument('--out',type=Path)
    p.add_argument('--reproduce',action='store_true')
    a=p.parse_args()
    if a.reproduce:
        for s in ('sqrt(49)','((1)/(23))','root(64,32)'):
            req,_,_=run(a.elf,'UP F1 BS ENTER . .',s)
            assert req==[s],(s,req)
        print('REPRO: RC1 DEL moves an invisible wrapper boundary without deleting any input')
        axis(a.elf,True)
    else:
        judge(a.elf)
        axis(a.elf)
    if a.out:
        a.out.mkdir(parents=True,exist_ok=True)
        f=list(capture(a.elf))
        png(a.out/'axis-1x.png',f,1,3)
        png(a.out/'axis-3x.png',f,3,3)
        if a.old_elf:
            old=list(capture(a.old_elf))
            seq=[frame for rows in zip(old,f) for frame in rows]
            png(a.out/'axis-before-after.png',seq,2,2)
            lut=bytes(((15 if x>>4>=8 else 0)<<4)|(15 if (x&15)>=8 else 0) for x in range(256))
            png(a.out/'axis-before-after-1bit.png',[x.translate(lut) for x in seq],2,2)
