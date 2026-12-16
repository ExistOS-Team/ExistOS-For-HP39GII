#!/usr/bin/env python3
"""Portable HP39 harmonic ARM tests. Needs tests/arm and build/arm-sim on PYTHONPATH."""
import argparse
from decimal import Decimal as R, localcontext
from fractions import Fraction as F
from functools import lru_cache
from numeric import Calc,begin,take
from fd import session,H,FatFs,snapshot,DEC
from unicorn import UC_HOOK_CODE
from a4_test import has_leases,busy_slots
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_LR,UC_ARM_REG_PC
LONG='Result too long - use ans'
LIMIT='Harmonic resource limit'
SIZE='Series too large - try DEC'
def run(c,e,d=False,g=False):
    begin(c,e,d,g);c.worker();return take(c)
def value(c,e,v):
    y=run(c,e);assert y[:2]==(0,str(v)),(e,y,v)
def big(c,e,v):
    y=run(c,e)
    if not y[0]:
        assert y[1]==str(v),(e,y,v);return 0
    assert y[:2]==(5,LONG),(e,y,v)
    assert run(c,'q:=ans')[0]==5
    value(c,'sign(q)',1 if v>0 else -1)
    for j in range(0,abs(v).bit_length(),420):
        a='abs(q)' if not j else f'iquo(abs(q),2^{j})'
        b=abs(v)>>j
        if b>>420:a=f'irem({a},2^420)';b&=(1<<420)-1
        value(c,a,b)
    return 1
def exactRatio(c,e,v):
    y=run(c,e)
    if not y[0]:
        assert y[1]==str(v),(e,y,str(v));return 0
    assert y[:2]==(5,LONG),(e,y)
    assert run(c,'z:=ans')[0]==5
    return big(c,'numer(z)',v.numerator)+big(c,'denom(z)',v.denominator)
@lru_cache(maxsize=1024)
def ref(a,n,p=1,step=1):
    return sum((F(1,(a+step*k)**p) for k in range(n)),F(0))
def prefix(n,p=1):
    with localcontext()as c:
        c.prec=70
        if n<1024:
            return sum(R(1)/k**p for k in range(1,n+1))
        x=1/R(n+1)
        if p==1:
            h=R(n+1).ln()+R('0.577215664901532860606512090082402431042159335939923598805767')-x/2
        else:h=R('1.6449340668482264364724151666460251892189499012067984377355')-x-x*x/2
        # More terms than needed at m>=1025, independent of firmware constants.
        for j,(a,b) in enumerate([(1,6),(-1,30),(1,42),(-1,30),(5,66),(-691,2730),(7,6),(-3617,510),(43867,798),(-174611,330)],1):
            h-=R(a)/b*x**(2*j+p-1)/(2*j if p==1 else 1)
        return h

def exact(path):
    c=Calc(path);n=hits=0
    for p,limit in [(1,1000),(2,500)]:
        for x in (1,2,7,8,9,13,16,20,25,31,40,63,64,65,99,100,127,128,129,188,220,254,255,300,limit):
            e=f'harmonic({p},{x})'if p==2 or x%2==1 else f'harmonic({x})'
            hits+=exactRatio(c,e,ref(1,x,p));n+=1
        for a,b in [(1,8),(1,128),(50,91),(50,150),(-155,-50),(-101,-1),(-10000,-9992),(9950,10000),(1,limit)]:
            for form in ('1/x','x^-1')if p==1 else ('1/x^2','x^-2'):
                e=f'sum({form},x,{a},{b})'
                hits+=exactRatio(c,e,ref(a,b-a+1,p));n+=1
    for k in (7,8,9,1000,9999999):
        for p,t in [(0,k),(-1,k*(k+1)//2),(-2,k*(k+1)*(2*k+1)//6)]:
            value(c,f'harmonic({p},{k})',t);n+=1
    f=ref(1,2000)
    hits+=big(c,'numer(harmonic(2000))',f.numerator)
    hits+=big(c,'denom(harmonic(2000))',f.denominator)
    print('PASS',n,'whole exact values;',hits,'large signed components recovered by 420-bit chunks; nested projection',flush=True)

def precision(path):
    samples=[(128,1),(129,2),(5000,1),(5000,2),(10029,1),(10243,2),
             (5049778,1),(5929273,2),(8360804,1),(8024211,2),(9999999,1),(9999999,2)]
    total=0
    for digits in range(1,14):
        c=Calc(path)
        value(c,'Digits(%d)'%digits,digits)
        for sci in (0,1):
            value(c,'scientific_format(%d)'%sci,sci)
            for n,p in samples:
                v=prefix(n,p);quant=R(1).scaleb(v.adjusted()+1-digits)
                e=f'harmonic({p},{n})' if p==2 or sci else f'harmonic({n})'
                z=run(c,e,True,bool((digits+n)%2))
                assert z[0]==0 and not z[2] and R(z[1])==v.quantize(quant),(e,digits,sci,z,v)
                total+=1
    print('PASS',total,'AUTO/SCI scalar decimal cells at 1..13 digits, RAD/DEG mixed',flush=True)

def ranges(path):
    c=Calc(path);cases=[]
    for p,body in [(1,'1/x'),(2,'1/x^2')]:
        for a,b in [(1,128),(1,5000),(1,10000),(-10000,-1),(-7000,-500),(-7000,-1),(1000001,1009999),(2147480000,2147483647),(-2147483647,-2147480000),(16,2048)]:
            z=sum(R(1)/j**p for j in range(a,b+1))
            cases.append((f'sum({body},x,{a},{b})',z))
    for a,b in [(513,2),(9999,7),(1000001,12),(10000,1),(123456789,7)]:
        x=R(a)/b
        z=x.ln()-1/(2*x)-1/(12*x*x)+1/(120*x**4)-1/(252*x**6)+1/(240*x**8)
        cases.append((f'Psi({a}/{b})'if b>1 else f'Psi({a})',z))
    for g in (False,True):
        for e,v in cases:
            y=run(c,e,True,g)
            assert y[0]==0 and R(y[1])==v.quantize(R(1).scaleb(v.adjusted()-11)),(e,y,v)
    print('PASS',2*len(cases),'signed/elevated streams and Psi values, RAD/DEG',flush=True)

def guards(path):
    c=Calc(path)
    for e,r in [('harmonic(2000)',SIZE),('harmonic(2,1000)',SIZE),('sum(1/x^2,x,1,1000)',SIZE),
                ('harmonic(10001)',LIMIT),('harmonic(2,50000)',LIMIT),('q:=harmonic(10001)',LIMIT),
                ('q:=[1,harmonic(2,20000)]',LIMIT),('[q,r]:=[harmonic(10001),4]',LIMIT)]:
        value(c,'q:=19',19);value(c,'r:=23',23);old=run(c,'43/47')
        assert run(c,e)==(4,r,''),(e,r)
        assert run(c,'ans')==old,e
        value(c,'q',19);value(c,'r',23);value(c,'harmonic(8)',ref(1,8))
    for d in (False,True):
        for e in ['harmonic(0)','harmonic(10000000)','harmonic(2,-1)','sum(1/x,x,0,155)','sum(1/x,x,1,10001)']:
            assert run(c,e,d)[0]==4,(d,e)
    print('PASS limits, endpoints, nested assignment refusals, Ans and recovery',flush=True)

def oom(path):
    for e in ['harmonic(1000)','harmonic(2,500)','sum(1/x,x,1,1000)']:
        for key,seq in [('_malloc_r',i) for i in range(1,5)]+[('_realloc_r',1),('_realloc_r',2),('last',1)]:
            c=Calc(path);value(c,'q:=19',19);old=run(c,'43/47')
            # A4 grows a leased array by copying; the original two reallocs
            # still run when the bank is busy. Target that heap fallback.
            if has_leases(c):busy_slots(c)
            marks=[];hits=[];stopped=[]
            def visit(u,pc,sz,tag):
                if tag=='start':marks.append(1);return
                if not marks or stopped:return
                if (tag==key or key=='last' and len(marks)==3 and tag=='_malloc_r'):
                    hits.append(u.reg_read(UC_ARM_REG_R1))
                    if len(hits)==seq:
                        stopped.append(True);u.reg_write(UC_ARM_REG_R0,0);u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
            for tag,k in [('start','_ZnwjRKSt9nothrow_t'),('_malloc_r','_malloc_r'),('_realloc_r','_realloc_r')]:
                a=c.sym[k]&~1;c.u.hook_add(UC_HOOK_CODE,visit,tag,begin=a,end=a)
            c.u.ctl_flush_tb()
            y=run(c,'q:='+e if e.startswith('harmonic')else e)
            assert stopped and y==(4,LIMIT,''),(e,key,seq,y,len(marks),hits)
            assert run(c,'ans')==old
            value(c,'q',19);value(c,'harmonic(10)',ref(1,10))
            assert run(c,e)[0]==5
        print('PASS seven targeted allocations',e,'including both grows, fraction wrapper and recovery',flush=True)

def cancel(path):
    c=Calc(path)
    for expr,sub,hit in [(b'harmonic(1000)','hp39series4Pair',4),(b'sum(1/x^2,x,1,500)','hp39series4Pair',4)]:
        pause=next(k for k in c.sym if sub in k and 'append'in k)
        seed=b'E\t'+expr+b'\t0\n';v=FatFs({H:snapshot(1,seed)})
        keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
        req,ch,frames=session(path,keys,v,hold=3,skip=1,pause_at=(pause,hit))
        assert req==[(b'43/47',0),(expr,0),(b'ans',0)]and not ch,(expr,req,ch)
        assert len(frames)==4 and frames[0]==frames[1]
        lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
        assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
        print('PASS ON during',expr,'live F3 pause, retained Ans and history',flush=True)
    pause=next(k for k in c.sym if 'hp39prefix3mul'in k)
    seed=b'E\tharmonic(9999999)\t0\n';v=FatFs({H:snapshot(1,seed)})
    keys=DEC+'4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    req,ch,frames=session(path,keys,v,hold=3,skip=1,pause_at=(pause,7))
    assert req==[(b'43/47',1),(b'harmonic(9999999)',1),(b'ans',1)]and ch==[1]
    assert len(frames)==4 and frames[0]==frames[1]
    lines=b'A\t43/47\t0.914893617021\t43/47\nA\tans\t0.914893617021\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS ON during long DEC formula',flush=True)

def limbProof(path):
    # Verify the raw reduced ARM gen before trig terms, long-print elision
    # or a final tree-size refusal. No high limb may be dropped.
    import struct,math
    from unicorn.arm_const import UC_ARM_REG_R2,UC_ARM_REG_R3,UC_ARM_REG_SP
    c=Calc(path);pending=[];seen={};samples=[]
    def limbs(u,p):
        tag,b=struct.unpack('<II',u.mem_read(p,8))
        if tag&31==0:
            return b if b<2**31 else b-2**32
        assert tag&31==2,(tag,b)
        refs,n,cap,s,dp=struct.unpack('<IIIII',u.mem_read(b,20))
        assert 0<n<=cap<=1536 and s in (0,1) and refs>=1,(refs,n,cap,s)
        digits=struct.unpack('<%dI'%n,u.mem_read(dp,4*n))
        assert digits[-1] and max(digits)<2**28
        return (-1 if s else 1)*sum(x<<(28*i)for i,x in enumerate(digits))
    def leave(u,address,size,data):
        if not pending or pending[-1][-1]!=address:return
        dst,a,s,n,p,neg,_=pending.pop()
        tag,f=struct.unpack('<II',u.mem_read(dst,8));assert tag&31==10,(tag,hex(f))
        x,y=limbs(u,f+4),limbs(u,f+12)
        z=(-s if neg else s)*ref(a,n,p,s)
        assert x==z.numerator and y==z.denominator,(a,s,n,p,neg)
        samples.append((a,s,n,p,neg,max(abs(x).bit_length(),y.bit_length())))
    def enter(u,pc,size,data):
        dst,a,s,n=(u.reg_read(i) for i in [UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3])
        ctx,sq,neg=struct.unpack('<III',u.mem_read(u.reg_read(UC_ARM_REG_SP),12))
        assert ctx
        ret=u.reg_read(UC_ARM_REG_LR)&~1
        pending.append((dst,a,s,n,1+(sq&1),neg&1,ret))
        if ret not in seen:seen[ret]=u.hook_add(UC_HOOK_CODE,leave,None,begin=ret,end=ret)
    addr=next(v for k,v in c.sym.items()if 'hp39ScaledHarmonic'in k)&~1
    c.u.hook_add(UC_HOOK_CODE,enter,begin=addr,end=addr);c.u.ctl_flush_tb()
    requests=[]
    for s in range(2,13):
        for a in range(1,s):
            if math.gcd(a,s)==1:
                n=8+(a*73+s*41)%75
                requests.append((f'Psi({n*s+a}/{s})',(a,s,n,1,0)))
    for n in (8,17,63,128,255,500,1000,2000,5000,10000):
        for p in (1,2):requests.append((f'harmonic({p},{n})',(1,1,n,p,0)))
    for e,t in [('sum(1/x,x,-155,-50)',(50,1,106,1,1)),('sum(1/x^2,x,-155,-50)',(50,1,106,2,0)),
                ('Psi(9999)',(1,1,9998,1,0)),('Psi(9999/2)',(1,2,4999,1,0))]:
        requests.append((e,t))
    for e,k in requests:
        old=len(samples);z=run(c,e)
        assert len(samples)==old+1 and samples[-1][:5]==k and not pending,(e,z,k,samples[-1:])
        assert z[0]in (0,5)or z==(4,SIZE,''),(e,z)
    print('PASS',len(samples),'complete ARM limb pairs; largest component bits',max(z[-1]for z in samples),flush=True)

def paired(path,base):
    old,new=Calc(base),Calc(path);num=0
    tests=['harmonic(0)','harmonic(1)','harmonic(7)','harmonic(8)','harmonic(23)','harmonic(2,18)',
           'harmonic(3,8)','harmonic(-1,9)','harmonic(-2,11)','harmonic(1.0,18)','harmonic(10.0)',
           'harmonic(2,oo)','harmonic(x)','Psi(8)','Psi(9)','Psi(17/2)','Psi(-19/2)','Psi(25/3)',
           'Psi(101/7)','sum(1/x,x,1,9)','sum(x^-1,x,1,19)','sum(1/x^2,x,1,19)','sum(1/x,x,0,12)',
           'sum(1/x,x,9,3)','sum(1/x,x,1,15,2)','sum(1/x,x,1.,12.)','sum(1/(x+1),x,1,22)',
           'sum(1/x,x,1,1001)','x:=19','sum(1/x,x,1,18)','x','purge(x)','43/47','ans','7*8']
    for d in (False,True):
        for e in tests:
            a=run(old,e,d);b=run(new,e,d)
            assert a==b,(e,d,a,b)
            num+=1
    print('PASS',num,'unchanged ordinary and unsupported cases against baseline',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf');p.add_argument('groups',nargs='*');p.add_argument('--baseline')
    a=p.parse_args()
    for k in a.groups or ['exact','precision','ranges','guards','oom','cancel','limbProof']:globals()[k](a.elf)
    if a.baseline:paired(a.elf,a.baseline)
