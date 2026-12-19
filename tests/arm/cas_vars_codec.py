#!/usr/bin/env python3
"""Exercise the linked storage formatter through its native ABI, plus real worker saves."""
from argparse import ArgumentParser
from struct import pack, unpack
from decimal import Decimal
import math
from calc import Calc, RESULT
from cas_vars import ev, PRIMARY, OLD, FatFs, catalog, table

def bits(x): return unpack('<Q',pack('<d',x))[0] & ~31

def probe(elf):
    c=Calc(elf)
    fmt=c.sym['_ZL11decimalTextRKN4giac3genE']
    dispose=c.sym['_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE10_M_disposeEv']
    def value(raw):
        # The ARM gen tag for double is 1 in the low five bits.
        text=RESULT+16
        q=RESULT+64
        c.u.mem_write(RESULT, b'#'*88)
        c.u.mem_write(q,pack('<Q',raw|1))
        c.call(fmt,text,q)
        at=c.read32(text)
        n=c.read32(text+4)
        assert n<32 and c.u.mem_read(at+n,1)==b'\0'
        s=bytes(c.u.mem_read(at,n)).decode()
        c.call(dispose,text)
        assert bytes(c.u.mem_read(RESULT,16))==b'#'*16
        assert bytes(c.u.mem_read(text+24,24))==b'#'*24
        assert bytes(c.u.mem_read(q,8))==pack('<Q',raw|1)
        assert bytes(c.u.mem_read(q+8,16))==b'#'*16
        return s
    return value

def direct(elf,baseline):
    trial=probe(elf)
    prior=probe(baseline) if baseline else None
    cells=set(range(1,257))|set(range((1<<32)-128,1<<32))
    for b in range(1,32):
        cells.update((1<<b)+d for d in (-1,0,1) if (1<<b)+d>0)
    for b in (3,6,12,18,22,25,29,31):
        cells.update((1<<b)+i for i in range(64))
    count=control=0
    for sign in (1,-1):
        for i in sorted(cells):
            x=sign*i/64
            target=format(Decimal(sign*i)/64,'f')
            if '.' not in target:target+='.0'
            s=trial(bits(x))
            assert s==target and (not prior or prior(bits(x))==s),(x,s,target)
            count+=1
    if prior:
        for x in (0.,-0.,1/3,math.pi,0.1,1e-200,1e-12,2**-7,2**-6,2**25,2**26,
                  1e14,1e30,-1e201,float('inf'),float('-inf'),float('nan')):
            b=bits(x)
            for raw in (b,b+32,b-32):
                if raw<0 or raw>=2**64:continue
                s=trial(raw)
                before=prior(raw)
                assert s==before,(x,raw,s,before)
                control+=1
    print('PASS',count,'signed exact dyadics,',control,'controls, storage ABI and canaries',flush=True)

def scenarios(elf,baseline):
    def one(image,requests):
        volume=FatFs({PRIMARY:OLD})
        c=Calc(image,volume=volume)
        answers=[ev(c,q) for q in requests]
        names=catalog(c)
        assert names==catalog(c)
        data=c.shutdown()
        assert data is not None and not volume.handles,(requests,answers)
        return data,answers,names,volume
    groups=[
        ['q:=3.125','b:=0.015625','j1:=-0.234375','j2:=67108863.984375',
         'j3:=67108864.','j4:=-0.0078125','M1:=[[1.125,-0.109375],[0.34375,4.]]',
         'L1:=[-2.25,3.5,8.,0.1015625]'],
        ['q:=seq(x,x,1,55)','b:=seq(0,x,1,47)','c1:=seq(0,x,1,48)',
         'c2:=seq(0,x,1,100)','c3:=seq(-1,x,1,31)','c4:=seq(-1,x,1,32)'],
        ['q:=[-2147483647,0,1,2,2147483647]','b:=[1,2^200,3]','k1:=[1,2^220,2^50+3]',
         'k2:=[2^250,2^160]','k3:=[1,2,3,4,5,6,7,8,9,2147483647,-2147483647]',
         'k4:=[[1,2],[-1,-2]]','k5:=[1,sqrt(2),3]','k6:=[2,-3/7,0]'],
    ]
    for i,seq in enumerate(groups):
        data,answers,names,v=one(elf,seq)
        assert all(c in (0,5)for c,_,_ in answers),(i,answers)
        saved=table(data)
        if baseline:
            old,prior,labels,_=one(baseline,seq)
            # The baseline may predate durable-value retention. The current
            # session answer/label must not change, and any legacy snapshot
            # difference must be this one old record, never rounded new text.
            legacy=table(old)
            assert (saved==legacy or (i==1 and b'q' not in legacy and
                    saved==(legacy|{b'q':b'19'}))) and answers==prior,(i,data,old,answers,prior)
            assert {k:t for k,(t,m) in names.items()}=={k:t for k,(t,m) in labels.items()},(i,names,labels)
        retained={b'q'} if i==1 else set()
        assert {k for k,(_,f) in names.items() if f&2}==(set(names)-set(saved))|retained,(names,saved)
        r=Calc(elf,volume=v)
        reopened=catalog(r)
        assert set(reopened)==set(saved),(reopened,saved)
        if i==0:
            assert saved[b'q']==b'3.125' and saved[b'j2']==b'67108863.984375'
            for k in (b'q',b'j1',b'j2',b'j3',b'j4',b'M1',b'L1'):
                assert reopened[k][0]==names[k][0],(k,reopened[k],names[k])
        if i==1:
            assert set(names)-set(saved)=={b'c1',b'c2',b'c4'},(saved,names)
            assert saved[b'q']==reopened[b'q'][0]==b'19'
            assert names[b'q'][0]!=b'19' and names[b'q'][1]&2 and not reopened[b'q'][1]&2
        print('PASS worker group',i,len(seq),'names, actual previews, save and reopen',flush=True)
if __name__=='__main__':
    p=ArgumentParser();p.add_argument('elf');p.add_argument('--baseline')
    p.add_argument('--direct-only',action='store_true');p.add_argument('--groups-only',action='store_true')
    opt=p.parse_args()
    if not opt.groups_only:direct(opt.elf,opt.baseline)
    if not opt.direct_only:scenarios(opt.elf,opt.baseline)
