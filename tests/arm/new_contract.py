"""Exercise actual C++ runtime symbols, fallback order, and bounded arithmetic error paths."""
from new_failure import data,advance,hook,NEW,WAIT,calc
from numeric import begin,take
from calc import Calc
from a4_test import has_leases,busy_slots
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_LR,UC_ARM_REG_PC
import argparse
def deny(u,r=0):
    u.reg_write(UC_ARM_REG_R0,r)
    u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
def sizes(elf):
    c=Calc(elf);u=c.u
    requested=[];freed=[]
    hook(c,'malloc',lambda u,*a:requested.append(u.reg_read(UC_ARM_REG_R0)))
    hook(c,'free',lambda u,*a:freed.append(u.reg_read(UC_ARM_REG_R0)))
    u.ctl_flush_tb()
    seq=[0,0,1,2,3,4,5,7,8,11,13,16,20,24,28,40,44,48,56,64,80,100,101,128,129,255,256,257,512]
    breaks=[]
    for i in range(12):
        requested.clear();freed.clear();p=[]
        for j,n in enumerate(seq):
            a=c.call(c.sym[NEW],n,c.sym['_ZSt7nothrow'])
            assert a and a%8==0,(n,hex(a))
            assert all(not (a<b+max(1,l) and b<a+max(1,n)) for b,l,t in p)
            buf=bytes([j+1])*max(n,1)
            u.mem_write(a,buf);p.append((a,n,buf))
        assert requested==[max(1,n) for n in seq],requested
        for j,(a,n,t) in enumerate(p):
            assert bytes(u.mem_read(a,len(t)))==t
            if (i+j)%2:c.call(c.sym['_ZdlPvj'],a,n)
            else:c.call(c.sym['_ZdlPv'],a)
        assert freed==[a for a,n,t in p]
        breaks.append(c.read32(c.sym['heap']))
    assert len(set(breaks[2:]))==1
    print('PASS',len(seq)*12,'scalar allocations; distinct zero-size, 8-byte alignment, payload, sized/unsized frees, stable heap break')
def sorting(elf,control=False):
    c=data(elf);assert advance(c,True)==WAIT
    for mode in ('normal','first','each','normal'):
        state={'armed':False,'target':False}
        requested=[];denied=[];hs=[]
        def record(u,*args):
            if not state['armed']:return
            requested.append(u.reg_read(UC_ARM_REG_R0))
            state['target']=True
        def fail(u,*args):
            if not state['target']:return
            state['target']=False
            if mode=='normal' or (mode=='first' and denied):return
            denied.append(u.reg_read(UC_ARM_REG_R0))
            deny(u)
        hs.append(hook(c,NEW,record));hs.append(hook(c,'malloc',fail))
        hs.append(hook(c,'abort',lambda u,*args:u.emu_stop()))
        c.u.ctl_flush_tb()
        begin(c,'q:=scatterplot([[3,7],[2,4],[1,3],[2,1]])')
        state['armed']=True
        end=advance(c)
        state['armed']=False
        for h in hs:c.u.hook_del(h)
        assert requested and denied==(requested if mode=='each' else requested[:1] if mode=='first' else [])
        if control and denied:
            assert end=='abort'
            print('PASS old runtime abort observed on stable sort scratch malloc',denied)
            return
        assert end==WAIT and take(c)[:2]==(0,'Graphic object')
        calc(c,'size(q)',4)
        for j,v in enumerate(['1+3*i','2+4*i','2+i','3+7*i']):
            calc(c,f'affix(q[{j}])',v)
        print('PASS stable sort, tie order and exact points',mode,'requests',requested,'denied',denied)
def numerics(elf):
    # Hook the result only after entering the arithmetic function. On HP39
    # the argument 2^80 now also allocates a checked 20-byte result box;
    # failing that operand would not test the downstream combination code. The MP_MEM
    # cases simulate failure before writes. Pre-A4 uses calloc for
    # digits. With busy A4 banks, a 128/256-byte malloc follows
    # the 20-byte outer box. Don't confuse these with each other.
    spec=[
        ('binomial(600,300)','malloc',1),('binomial(600,300)','calloc',1),
        ('comb(1693,846)','realloc',1),('comb(1693,846)','mp_grow',1),
        ('binomial(600,300)','mp_mul_d',8),('binomial(600,300)','mp_mul_2d',1),
        ('comb(2^80,6)','malloc',1),('comb(2^80,6)','calloc',1),
        ('comb(2^80,6)','calloc',2),('comb(2^80,6)','mp_copy',1),
        ('comb(2^80,6)','mp_add_d',2),('comb(2^80,6)','mp_mul',2),
        ('comb(2^80,6)','mp_div_d',2)]
    c=data(elf);assert advance(c,True)==WAIT
    # Also check the operand itself when its own checked kernel is linked.
    power='_ZN4giacL16hp_integer_powerEPK6mp_intjbj'
    comb='_ZN4giac4combERKNS_3genES2_PKNS_7contextE'
    stages=[(expr,name,seq,False) for expr,name,seq in spec]
    if power in c.sym:
        stages.extend(('comb(2^80,6)',name,1,True) for name in ('malloc','calloc'))
    for dec in (False,True):
        for expr,name,seq,operand in stages:
            calc(c,'q:=19',19)
            seed=calc(c,'43/47','43/47')
            state={'active':False,'inside':expr!='comb(2^80,6)','n':0,'hit':False};ops=[]
            def entering(u,*a):
                state['inside']=True
            def arm(u,*a):
                if state['inside'] and not state['hit'] and u.reg_read(UC_ARM_REG_R0)==20:state['active']=True
            def intercept(u,pc,n,data):
                if not state['active']:return
                if name=='calloc' and has_leases(c) and u.reg_read(UC_ARM_REG_R0)==20:return
                if name=='calloc' and has_leases(c):assert u.reg_read(UC_ARM_REG_R0) in (128,256)
                state['n']+=1
                if state['n']!=seq:return
                state['active']=False;state['hit']=True
                ops.append((u.reg_read(UC_ARM_REG_R0),u.reg_read(UC_ARM_REG_R1)))
                deny(u,0 if name in ('malloc','realloc','calloc') else 0xfffffffe)
            site='malloc' if name=='calloc' and has_leases(c) else name
            handles=[hook(c,NEW,arm),hook(c,site,intercept),hook(c,'abort',lambda u,*a:u.emu_stop())]
            if has_leases(c):handles.append(busy_slots(c))
            if not state['inside']:
                handles.append(hook(c,power if operand else comb,entering))
            c.u.ctl_flush_tb()
            begin(c,'q:='+expr,dec)
            pc=advance(c)
            for h in handles:c.u.hook_del(h)
            assert pc==WAIT and state['hit'],(dec,expr,name,seq,pc,state)
            r=take(c)
            print('OBS',dec,expr,name,seq,ops,r,flush=True)
            expected='Integer out of memory' if operand else 'Combination limit exceeded'
            assert r==(4,expected,''),(dec,expr,name,seq,r)
            assert calc(c,'ans','43/47')==seed
            calc(c,'q',19)
            calc(c,'q:=binomial(500,498)',124750)
    print('PASS',len(spec)*2,'failed arithmetic operations; previous Ans, assignment and next request')
    if power in c.sym:
        print('PASS 4 power-operand allocation failures before combination; preserved Ans and assignment')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--control',action='store_true')
    p.add_argument('--combo',action='store_true')
    a=p.parse_args()
    sorting(a.elf,a.control)
    if not a.control:sizes(a.elf)
    if a.combo:numerics(a.elf)
