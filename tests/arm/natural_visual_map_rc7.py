#!/usr/bin/env python3
"""Read the actual projected caret and its 4bpp pixels after physical keys."""
from argparse import ArgumentParser
from pathlib import Path
from struct import unpack
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_SP
from edition import png
from fd import CFG, H, FatFs, snapshot
from keypad import run
from natural_keys import SETUP
from operator_ink_rc3 import bitmap

def trace(elf, seq, seed=None):
    disk=FatFs({CFG:SETUP})
    if seed is not None:
        disk.files[H]=snapshot(1,f'E\t{seed}\t0\n'.encode())
    rows=[]
    pending=None

    def observe(c,key,fb):
        nonlocal pending
        if key is None:
            name,=tuple(n for n in c.sym if n.startswith('_Z17calcNaturalRender'))
            a=c.sym[name]&~1
            def entering(u,pc,size,data):
                nonlocal pending
                text=bytes(u.mem_read(u.reg_read(UC_ARM_REG_R1),192)).split(b'\0')[0].decode()
                pos=u.reg_read(UC_ARM_REG_R2)
                sp=u.reg_read(UC_ARM_REG_SP)
                vp=c.read32(sp+28)
                caret=bool(c.read32(sp+24)&255)
                pending=(text,pos,vp,caret)
            c.u.hook_add(UC_HOOK_CODE,entering,begin=a,end=a)
        elif pending:
            text,pos,vp,caret=pending
            pending=None
            pan,pan_y,x,y,height=unpack('<hhhhB',bytes(c.u.mem_read(vp,9)))
            frame=bytes(c.u.mem_read(fb,128*127))
            if text and height and caret:
                assert 0<=x<256 and 0<=y<127 and y+height<=127
                # The active caret itself must be present, not just a
                # predicted coordinate in a helper or host screenshot.
                ink=bitmap(frame,x,y,x+1,y+height)
                assert ink==['#']*height,(text,pos,x,y,height,ink)
            rows.append((text,pos,x,y,height,pan,pan_y,caret,frame))
    run(elf,disk,seq+' HOME',settings=True,observe=observe)
    return rows

def legs(rows,count):
    return rows[-count:]

def show(case,rows):
    print(case,[item[1:7] for item in rows])

def check(elf,base=None,out=None):
    shots=[]
    draft='int(123,x,123,567)'
    path='UP F1 LEFT LEFT LEFT UP DOWN UP'
    n=trace(elf,path,draft)
    end,dxend,dxstart,body,top,back,up=legs(n,7)
    show('integral right-entry / column',legs(n,7))
    assert [i[1] for i in (end,dxend,dxstart,body)]==[18,9,8,7]
    assert 14<=top[1]<=17 and top[3]<body[3]
    assert back[3]>top[3] and up[3]<back[3]
    assert dxend[2]<end[2] and body[2]<dxstart[2]
    if base:
        p=trace(base,path,draft)
        show('old integral right-entry / column',legs(p,7))
        shots.extend(q[-1] for pair in zip(legs(p,7),legs(n,7)) for q in pair)
    else: shots.extend(q[-1] for q in legs(n,7))

    frac=trace(elf,'ABC 1 2 DOWN 3 4 UP')
    from_den,to_num=legs(frac,2)
    show('fraction rise',legs(frac,3))
    assert from_den[3]>to_num[3] and to_num[1]<from_den[1]
    assert from_den[0]==to_num[0]=='((12)/(34))'
    shots+=[from_den[-1],to_num[-1]]

    # Return from a far-right derivative variable to the left-facing
    # integral bounds; the camera follows the raw target rather than
    # assigning coordinates from a prior clipped viewport.
    wide='int('+'x+'*37+'x,x,0,1)'
    long=trace(elf,'UP F1 LEFT LEFT LEFT UP',wide)
    lbody,upper=legs(long,2)
    show('wide integral / pan',legs(long,5))
    assert lbody[0]==upper[0]==wide
    assert lbody[5]>upper[5] and upper[1]>=len(wide)-2
    assert upper[3]<lbody[3]
    near=trace(elf,'UP F1 LEFT LEFT LEFT UP','int(20,x,0,1)')[-1]
    assert near[0]=='int(20,x,0,1)' and near[4]==upper[4]==8
    def preceding_cell(pose):
        _,_,x,y,h,*_=pose
        assert x>=9,(x,"target symbol would be off screen")
        return bitmap(pose[-1],x-6,y,x,y+h)
    ref=preceding_cell(near)
    assert sum(r.count('#') for r in ref)>=6
    assert preceding_cell(upper)==ref,(upper[1:7],near[1:7])
    shots+=[lbody[-1],upper[-1]]
    for text,positions in (
        ('sum(123,x,12,456)',(7,16,12)),
        ('product(x+1,x,12,34)',(11,19,16)),
        ('diff(123,x,2)',(8,12,10)),
        ('limit(x+1,x,0,1)',(9,15,13)),
    ):
        body,upper=legs(trace(elf,'UP F1 LEFT UP',text),2)
        same_body,lower=legs(trace(elf,'UP F1 LEFT DOWN',text),2)
        q=(body,upper,lower)
        show(text,q)
        assert body==same_body
        assert tuple(i[1] for i in q)==positions
        assert all(i[-2] for i in q)
        assert upper[3]<body[3]<lower[3]
    for text,seq,positions in (
        ('2^(3)','UP F1 LEFT UP DOWN',(5,4,5)),
        ('sqrt(((12)/(34)))','UP F1 LEFT LEFT DOWN UP',(16,14,9)),
    ):
        q=legs(trace(elf,seq,text),3)
        show(text,q)
        assert tuple(i[1] for i in q)==positions
        assert all(i[-2] for i in q)
    for text,seq,positions in (
        ('int(20,x,0,9)+2^(3)','UP F1 SH LEFT RIGHT RIGHT UP DOWN',({5},{11,12},{4,5,6,9,10})),
        ('((1)/(2))+((3)/(4))','UP F1 SH LEFT RIGHT DOWN UP',({2,3},{6,7},{2,3})),
    ):
        q=legs(trace(elf,seq,text),3)
        show('neighbor must not capture: '+text,q)
        assert len(q)==3 and all(i[1] in allowed for i,allowed in zip(q,positions))
        assert all(i[-2] for i in q)
    deep='int('*13+'123'+',x,0,1)'*13
    stress=legs(trace(elf,'UP F1 '+'LEFT '*15+'UP DOWN UP DOWN',deep),4)
    show('146-byte nested stack exercise',stress)
    assert len(deep)==146 and all(i[0]==deep for i in stress)
    assert stress[0][1]==stress[2][1] and stress[1][1]==stress[3][1]
    assert stress[0][3]<stress[1][3]
    if out: png(out,shots,1,2)
    print('PASS visible 4bpp structural re-entry, sum/product/diff/limit, powers, nested fractions, adjacent owners, camera and 146-byte stack stress')

if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--old-elf',type=Path)
    p.add_argument('--out',type=Path)
    p.add_argument('--trace-only',action='store_true')
    a=p.parse_args()
    if a.trace_only: show('raw',trace(a.elf,'UP F1 LEFT LEFT LEFT UP DOWN UP','int(123,x,123,567)'))
    else: check(a.elf,a.old_elf,a.out)
