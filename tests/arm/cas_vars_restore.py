#!/usr/bin/env python3
"""Exact storage tags, parser fallback, capacity and allocation recovery, on linked ARM firmware."""
from argparse import ArgumentParser
from struct import pack, unpack
import gc
from calc import Calc, GRID_RESTORE_FAILED, INDEX
from cas_vars import ev, PRIMARY, FatFs, catalog
from fatfs import snapshot
from unicorn import UC_HOOK_CODE
from a4_test import has_leases,busy_slots
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_PC, UC_ARM_REG_LR

CTOR='_ZN4giac3genC1ERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEEPKNS_7contextE'
STORE='_ZN4giac3stoERKNS_3genES2_PKNS_7contextE'
NEW='_ZnwjRKSt9nothrow_t'

def norm(c,p,depth=0):
    t=c.read32(p)
    k=t&31
    v=c.read32(p+4)
    if k==1:return ('float', int.from_bytes(c.u.mem_read(p,8),'little')&~31)
    if k==0:return ('int',v-2**32 if v>=2**31 else v)
    if k==2:
        ref,n,cap,neg,dp=unpack('<5I',c.u.mem_read(v,20))
        assert ref>0 and 0<n<=cap<=128 and neg in (0,1)
        digits=unpack('<%dI'%n,c.u.mem_read(dp,4*n))
        assert digits[-1] and all(d<1<<28 for d in digits)
        return ('big',(-1 if neg else 1)*sum(d<<(28*i)for i,d in enumerate(digits)),cap)
    if k==7 and depth<3:
        n=unpack('<i',c.u.mem_read(v+4,4))[0]
        assert 0<abs(n)<=40
        data=v+8 if n<0 else c.read32(v+8)
        return ('row',(t>>8)&255,[norm(c,data+8*i,depth+1) for i in range(abs(n))])
    return ('opaque',k)

class Traced(Calc):
    def __init__(self,elf,volume,deny=None):
        self.deny=deny
        self.hits=[]
        self.bindings=[]
        self.constructors=0
        self.wide=0
        self.wait=None
        super().__init__(elf,volume=volume)
        self.tracking=False
    def worker(self,entry=None):
        if entry is not None:
            self.tracking=True
            self.token=next(s for s in self.sym if 'readWideGrid' in s and not s.startswith('___'))
            names=(CTOR,STORE,self.token,NEW,'mp_init','mp_init_size','malloc','abort')
            if not has_leases(self):names+=('calloc',)
            elif self.deny:busy_slots(self)
            for f in names:
                pc=self.sym[f]&~1
                self.u.hook_add(UC_HOOK_CODE,self.watch,f,begin=pc,end=pc)
            self.u.ctl_flush_tb()
        return super().worker(entry)
    def watch(self,u,pc,n,key):
        if not self.tracking:return
        if key=='abort':raise AssertionError('aborted')
        if key==CTOR:self.constructors+=1
        elif key==STORE:self.bindings.append(norm(self,u.reg_read(UC_ARM_REG_R1)))
        elif key==self.token:self.wide+=1
        if not self.deny or self.wide!=self.deny[0] or self.hits:return
        if key==NEW:self.wait='outer'
        elif key in ('mp_init','mp_init_size'):self.wait='limbs'
        elif key in ('malloc','calloc') and self.wait:
            size=u.reg_read(UC_ARM_REG_R0)
            if key=='calloc':size*=u.reg_read(UC_ARM_REG_R1)
            if self.wait==self.deny[1]:
                self.hits.append((self.wide,self.wait,size))
                u.reg_write(UC_ARM_REG_R0,0)
                u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
            self.wait=None

def payload(records):
    return {PRIMARY:snapshot(11,''.join(k+'\t'+v+'\n'for k,v in records.items()).encode())}
def trace(f,records):
    c=Traced(f,FatFs(payload(records)))
    names=catalog(c)
    assert set(records)=={n.decode()for n in names},(records,names)
    assert c.shutdown() is None
    assert len(c.bindings)==len(records),(c.bindings,records)
    return (c.bindings,{k:v[0]for k,v in names.items()}),c.constructors,c.wide

def number(s):
    if '.' in s:
        return ('float',int.from_bytes(pack('<d',float(s)),'little')&~31)
    a=int(s)
    if -(1<<31)<a<(1<<31):return ('int',a)
    return ('big',a,64 if 0<a<1<<63 else 32)

def rows(items):return {f'p{i}':x for i,x in enumerate(items)}

def compare(f,old):
    limits=('0','1','-1','999999999','-1000000000','2147483647','-2147483647','-2147483648',
            '2147483648','4294967295','9223372036854775807','-9223372036854775807',
            '9223372036854775808','-9223372036854775808','9999999999999999999999999','-999999999999999999999999')
    decimals=('1.0','-1.0','0.0','0.1','-0.1','0.50','0.015625','-0.015625',
              '0.00000000000000000000001','999999999.123456789012345','-100000000.001',
              '1.2345678901234567','-0.0000000833333333')
    groups=[rows(limits),rows(decimals)]
    for skip in (1,3,9):
        groups.append(rows([f'{(-1)**k*(k**3+skip)}.{(k+skip)**5:011d}'for k in range(1,25)]))
    groups.append({'M1':'[[1.25,-2,3.1415],[0.5,0,0.0]]','L1':'[1,-0.1,3.125,2147483648,-2147483648,9223372036854775808]',
                   'z1':'[1.5,-0.015625,9]','z2':'[[1.,-1],[2,3]]'.replace('1.,','1.0,'),
                   'z3':'[1,2,3]','z4':'[[2,3],[4,5]]'})
    for i,group in enumerate(groups):
        saved,k,wide=trace(f,group)
        assert k==0,(i,k,saved)
        if i<5:assert saved[0]==[number(v)for v in group.values()],(i,saved,group)
        if old:
            prev,n,w=trace(old,group)
            assert prev==saved,(i,prev,saved)
            assert n==len(group)-(2 if i==5 else 0),(n,i)
        gc.collect()
    print('PASS',sum(map(len,groups)),'bindings; ABI tags, signs, all 28-bit limbs, matched 32/64 reserves and previews',flush=True)
    lexical={'q':'1/7','p2':'-0.0','p3':'2^16','p4':'3.','p5':'1e-8','p6':'0xFFFFFFFF',
             'p7':'0.25+1','p8':'[2147483648,1/3]','p9':'[-0.0,7]','p10':'[1,2,3.0e-1]',
             'p11':'1234567890.0','p12':'0.1234567890123456789012345'}
    a,n,w=trace(f,lexical)
    assert n==len(lexical) and not w,(n,w)
    if old:assert (a,n,w)==trace(old,lexical)
    print('PASS',len(lexical),'parser fallbacks incl. signed zero/late formula, no speculative wide allocations',flush=True)

def denials(f):
    group={'q':'7','z1':'2147483648','z2':'-2147483648','z3':'9223372036854775808',
           'L4':'[0.125,-2147483648,2147483648]','M1':'[[1,-2147483648]]'}
    original=payload(group)
    for i,cap in enumerate((64,32,32,32,64,64),1):
        for site in ('outer','limbs'):
            v=FatFs(original.copy())
            c=Traced(f,v,(i,site))
            assert c.hits==[(i,site,20 if site=='outer'else 4*cap)],(i,site,c.hits)
            assert not catalog(c)
            c.grid(INDEX,'L4',error=GRID_RESTORE_FAILED)
            assert ev(c,'q')[1]=='q' and ev(c,'q:=19')[1]=='19'
            assert c.shutdown() is None and not v.handles and not v.writes and v.files==original
            gc.collect()
    a,n,w=trace(f,group)
    assert not n and w==6 and a[0][0]==('int',7)
    print('PASS 12 checked outer/limb failures, no partial catalog, no write and clean reopen',flush=True)
if __name__=='__main__':
    p=ArgumentParser(description=__doc__);p.add_argument('elf');p.add_argument('--baseline')
    a=p.parse_args()
    compare(a.elf,a.baseline)
    denials(a.elf)
