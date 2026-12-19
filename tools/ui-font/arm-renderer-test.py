#!/usr/bin/env python3
"""Linked ARM bit-for-bit oracle for clipped CJK glyphs on patterned gray."""
import hashlib
import random
import struct
import sys
from pathlib import Path
from calc import Calc, FatFs, ENGINE
from unicorn import UC_HOOK_CODE


def verify(path):
    c=Calc(path,volume=FatFs(),ui=True)
    u,obj=c.u,ENGINE+128
    fn=c.sym['_ZN10UI_Display13draw_ui_glyphEiihsPKh']
    fb,table=0x4100000,0x4200000
    u.mem_map(fb,4096)
    u.mem_map(table,4096)
    rng=random.Random(39012)
    pix=rng.getrandbits(144).to_bytes(18,'big')
    u.mem_write(table+4096-18,pix)
    cases=0
    instructions=0
    def tick(*args):
        nonlocal instructions
        instructions+=1
    hook=u.hook_add(UC_HOOK_CODE,tick)
    extrema={False:[99999,0],True:[99999,0]}
    for clip in ((0,0,31,19),(5,3,20,13),(12,8,12,8)):
        for x in (-2,0,1,6,8,21,27):
            for y in (-3,0,1,6,8,13):
                for bg in (-1,0x80):
                    data=rng.randbytes(320)
                    want=bytearray(data)
                    base=fb+4096-len(data)
                    u.mem_write(base,data)
                    u.mem_write(obj,struct.pack('<I?3x12iI',base,False,32,20,16,1,32,20,-1,-1,*clip,0))
                    for j in range(12):
                        for i in range(12):
                            X,Y=x+i,y+j
                            if not (clip[0]<=X<=clip[2] and clip[1]<=Y<=clip[3]): continue
                            bit=j*12+i
                            ink=0x30 if pix[bit>>3]&(0x80>>(bit&7)) else bg
                            if ink>=0:
                                where=Y*16+X//2
                                sh=4 if not X%2 else 0
                                want[where]=(want[where]&~(15<<sh))|((ink>>4)<<sh)
                    instructions=0
                    c.call(fn,obj,x&0xffffffff,y&0xffffffff,0x30,
                           stack=struct.pack('<II',bg&0xffffffff,table+4096-18))
                    assert u.mem_read(base,len(data))==want,(clip,x,y,bg)
                    if clip==(0,0,31,19) and 0<=x<=20 and 0<=y<=8:
                        m=extrema[bg!=-1]
                        m[:]=[min(m[0],instructions),max(m[1],instructions)]
                    cases+=1
    u.hook_del(hook)
    print(path,hashlib.sha256(Path(path).read_bytes()).hexdigest(), 'PASS',cases,
          'guarded linked ARM glyphs; full-glyph instructions transparent min/max',extrema[False],
          'opaque min/max',extrema[True])


for path in sys.argv[1:]: verify(path)
