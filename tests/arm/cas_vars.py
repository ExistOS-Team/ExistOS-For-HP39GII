"""Real APPS → Calc, worker VARS, simulated reboot and partial snapshot warnings."""
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_SP
from fatfs import FatFs, PRIMARY, ALTERNATE, snapshot
from fd import H
from keypad import run, KEYS
from calc import ENGINE, RESULT
from cas_stores import Calc,ev
import io,contextlib,sys,gc
KEYS['VARS']=24
OLD=snapshot(4,b'a\t1\nq\t19\n')
def catalog(c):
    assert c.call(c.sym['_ZN10CalcEngine13beginListVarsEv'],ENGINE)
    c.worker()
    assert c.call(c.sym['_ZN10CalcEngine12takeVarsListEP11CalcVarList'],ENGINE,RESULT)
    n=c.read32(RESULT)
    assert 0<=n<=24
    result={}
    for i in range(n):
        field=c.u.mem_read(RESULT+4+i*73,73)
        name=bytes(field[:24]).split(b'\0')[0]
        preview=bytes(field[24:72]).split(b'\0')[0]
        assert name not in result and 1 <= (field[-1] >> 3) <= 5
        result[name]=(preview,field[-1]&7)
    return result
def ui(elf,expr,*,keys='UP F1 ENTER . . VARS . . F6 HOME',initial=OLD,short=False,read=False,save=False,extra=()):
    v=FatFs({PRIMARY:initial,H:snapshot(3,b''.join(b'E\t'+s.encode()+b'\t1\t\n'for s in [*extra,expr]))})
    draws=[];cards=[];asked=[];frames=[]
    def observer(c,key,fb):
        if key is not None:
            frames.append(bytes(c.u.mem_read(fb,127*128)))
            return
        def cstr(p):
            return bytes(c.u.mem_read(p,128)).split(b'\0')[0] if p else b''
        def reg(i):
            return c.u.reg_read(UC_ARM_REG_R0+i)
        def draw_raw(u,pc,size,opaque):
            if reg(1)==16 and reg(2)==21:
                draws.append(cstr(c.read32(u.reg_read(UC_ARM_REG_SP)+8)))
        def clipped(u,pc,size,opaque):
            if reg(1)==18 and 35<=reg(2)<100:
                draws.append(cstr(c.read32(u.reg_read(UC_ARM_REG_SP)+12)))
        def centered(u,pc,size,opaque):
            msg=cstr(c.read32(u.reg_read(UC_ARM_REG_SP)+12))
            if b'RAM' in msg or b'variable' in msg:draws.append(msg)
        def card(u,pc,size,opaque):
            cards.append(tuple(cstr(reg(i)) for i in (1,2,3)))
        def request(u,pc,size,opaque):
            asked.append(cstr(reg(1)))
        for name,fn in [('_ZN10UI_Display13draw_text_rawEiihhsPKc',draw_raw),
                        ('_ZN10UI_Display17draw_text_clippedEiiihhsPKc',clipped),
                        ('_ZN10UI_Display18draw_text_centeredEiiihhsPKc',centered),
                        ('_ZN8UI_Modal8drawCardEP10UI_DisplayPKcS3_S3_',card),
                        ('_ZN10CalcEngine9beginEvalEPKcbb',request)]:
            pc=c.sym[name]&~1
            c.u.hook_add(UC_HOOK_CODE,fn,begin=pc,end=pc)
    if short:v.short_write=28
    if read:v.read_error=PRIMARY
    if save:v.fail_save=True
    with contextlib.redirect_stdout(io.StringIO())as log:
        run(elf,v,keys,observe=observer)
    assert not v.handles
    return v,asked,draws,cards,frames,log.getvalue().strip()

from calc import SAVE, READ, GRID_IO, GRID_CANCELLED
from argparse import ArgumentParser
A=b'New value only in RAM'
B=b'VARS: *RAM only'
C=(b'Calculator',b'Some new values not saved',b'Previously saved values kept')
def table(data):
    return dict(row.split(b'\t',1) for row in data.splitlines())
def memory(p):
    v=FatFs({PRIMARY:OLD})
    c=Calc(p,volume=v)
    assert ev(c,'q')[1]=='19'
    terms=[
        ('i1', '2^315',       True),
        ('i2', '2^316',       True),
        ('i3', '2^319',       True),
        ('i4', '2^375',       True),
        ('i5', '2^376',       False),
        ('i6', '-2^371',      True),
        ('i7', '-2^372',      False),
        ('i8', '-2^315',      True),
        ('i9', '-2^316',      True),
        ('q',  '2^3800',      False),
        ('r1', '1/7',         True),
        ('r2', '(2^260+1)/(2^290-1)',False),
        ('f1', '0.125',       True),
        ('l1a','[1,2,3]',     True),
        ('l2a','seq(x,x,1,55)',False),
        ('m1a','[[1,2],[3,4]]',True),
        ('x'*24,'3',          True),
        ('y'*23,'4',          True),
        ('M1', '[[2^1550]]',  True)
    ]
    for name,expr,ok in terms:
        got=ev(c,name+':='+expr)
        assert got[0] in (0,5), (name,got)
    assert ev(c,'q>0')[1] in ('1','true')
    before=ev(c,'43/47')
    labels=catalog(c)
    assert ev(c,'ans')[:2]==before[:2]
    assert len(labels)==len(terms)+1, labels
    for name,expr,ok in terms:
        key=name.encode()
        if len(key)>23:key=key[:20]+b'...'
        assert labels[key][1]==(int(len(name)>23)|2*int(not ok)), (key,labels[key])
    assert v.files=={PRIMARY:OLD} and not v.writes
    data=c.shutdown()
    t=table(data)
    assert [(k.encode() in t)for k,e,ok in terms] == [ok or k=='q' for k,e,ok in terms]
    assert t[b'a']==b'1' and len(t[b'i2'])==96 and len(t[b'i4'])==96 and len(t[b'i6'])==96
    assert t[b'i3'].startswith(b'0x') and t[b'i6'].startswith(b'-0x')
    assert v.files[PRIMARY]==OLD and v.files[ALTERNATE]==snapshot(5,data)
    c=Calc(p,volume=FatFs(v.files))
    for k,e,ok in terms:
        if not ok:
            assert ev(c,k)[1]==('19' if k=='q' else k), k
        elif k in ('i1','i2','i3','i4','i6','i8','i9','r1','f1','l1a','m1a','M1'):
            answer=ev(c,'('+k+')==('+e+')')
            assert answer[1] in ('1','true'), (k,answer)
    assert c.shutdown()is None
    print('PASS 19 mixed labels, 96-byte decimal, hex fallback and sign boundaries; Ans and reboot')
    gc.collect()
def grids(p):
    v=FatFs({PRIMARY:OLD});c=Calc(p,volume=v)
    assert ev(c,'q:=2^376')[0]==0
    c.grid(SAVE,'M1',[['1']])
    one=v.committed
    assert table(one)=={b'a':b'1',b'M1':b'[[1]]',b'q':b'19'}
    assert catalog(c)[b'q'][1]==2
    c.grid(SAVE,'L2',[['1'],['2']])
    two=v.committed
    assert table(two)[b'L2']==b'[1,2]' and table(two)[b'q']==b'19'
    v.fail_save=True
    c.grid(SAVE,'M1',[['77']],error=GRID_IO)
    assert v.committed==two and ev(c,'M1')[1]=='[[1]]'
    v.fail_save=False
    assert ev(c,'q:=7')[1]=='7' and catalog(c)[b'q'][1]==0
    c.grid(SAVE,'L2',[['3']])
    saved=v.committed
    assert table(saved)[b'q']==b'7'
    count=v.writes
    c.shutdown()
    assert v.writes==count
    c=Calc(p,volume=FatFs(v.files))
    assert ev(c,'q')[1]=='7' and ev(c,'M1')[1]=='[[1]]'
    assert ev(c,'L2')[1]=='[3]'
    assert c.shutdown()is None
    print('PASS successful partial snapshot is not a read error; grid retry and later replacement survive')
def cards(p,baseline):
    expr='q:=2^3800'
    v,asked,d,cards,frames,_=ui(p,expr)
    assert asked==[expr.encode()] and d.count(A)==1 and d.index(A)<d.index(B) and b'*q = <large>' in d
    assert cards==[C] and v.files[PRIMARY]==OLD and not v.files.get(ALTERNATE)
    o,ao,do,co,_,_=ui(p,expr,keys='UP F1 ENTER . . VARS . . ON HOME')
    assert o.files==v.files and ao==asked and co==cards and B in do
    if baseline:
        x,ar,dr,cr,fr,_=ui(baseline,expr)
        assert ar==asked and x.files[ALTERNATE]==snapshot(5,b'a\t1\n') and not cr and A not in dr and B not in dr
        assert b'q = <large>' in dr and any(a!=b for a,b in zip(fr,frames))
    for mode in ('short','read','save'):
        # An older but valid payload order ensures a physical save is needed.
        ordered_differently=snapshot(4,b'q\t19\na\t1\n')
        w,aa,dd,cc,_,_=ui(p,expr,initial=ordered_differently,**{mode:True})
        assert w.files[PRIMARY]==ordered_differently and aa==asked and cc[0][1]==b'Variables not saved' and C not in cc
        if mode=='read':
            assert b'VARS: session only' in dd and A not in dd and B not in dd and not w.files.get(ALTERNATE)
        else:
            assert A in dd and B in dd and cc[0][-1]==b'Check M/L size and storage'
        r=Calc(p,volume=FatFs(w.files))
        assert ev(r,'q')[1]=='19' and r.shutdown()is None
    for n,flag in [(375,False),(376,True)]:
        expr='q:=2^'+str(n)
        args={'keys':'UP F1 ENTER . . VARS . . DOWN F1 ENTER . . HOME'}
        w,aa,dd,cc,f,_=ui(p,expr,**args)
        assert aa==[expr.encode(),b'q'] and (cc==[C])==flag
        assert (A in dd)==(B in dd)==any(z.startswith(b'*q = ')for z in dd)==flag
        if baseline:
            r,a,d,c,b,_=ui(baseline,expr,**args)
            assert aa==a
            if not flag:assert r.files==w.files and b==f and d==dd and c==cc
    _,a,d,c,_,_=ui(p,'q:=2^3800',keys='UP F1 ENTER . . VARS . . DOWN BS ENTER . . . F6 HOME')
    assert B in d and d[-1]==b'a = 1' and c==[(b'Delete variable?',b'q',b'ENTER / F5: Delete    F6: Cancel')]
    for invoke,cancel in (('BS','F6'),('F4','ON')):
        v,a,d,c,frames,_=ui(p,'1',keys=f'VARS . . {invoke} {cancel} . F6 HOME')
        assert frames[2]==frames[4]==frames[5] and frames[2]!=frames[3]
        assert c[0][:2]==(b'Delete variable?',b'a') and not v.writes and v.files[PRIMARY]==OLD
    db=snapshot(5,b''.join(b'v%02d\t%d\n'%(i,i)for i in range(24)))
    _,_,d,c,_,_=ui(p,'zz:=3',initial=db)
    assert c==[C] and b'VARS: first 24' in d
    _,_,d,c,_,_=ui(p,'q:=2^3800',initial=db)
    assert c==[C] and b'VARS: *RAM only (24+)' in d
    w,_,d,c,_,_=ui(p,'L1:=[1,2]',initial=db)
    assert not c and b'VARS: first 24' in d and b'L1 = [1,2]' in d
    assert len(w.files[ALTERNATE].splitlines())==26
    print('PASS real VARS, insertion, purge, 24 names plus slots, ON/exit status and I/O precedence')
def series(p,baseline):
    live=b'F3: view; variable RAM only'
    for expr,ok in [('q:=harmonic(1000)',True),('q:=harmonic(2000)',False),
                    ('q:=(2^1400+1)/(3*2^1400+5)',True)]:
        v,asked,d,cards,frames,_=ui(p,expr,keys='UP F1 ENTER . . F3 VARS . . F6 HOME')
        assert asked==[expr.encode()]
        if ok:
            assert d.count(live)==1 and d.index(live)<d.index(B) and b'*q = <large>' in d
            assert cards==[C] and v.files[PRIMARY]==OLD and not v.files.get(ALTERNATE)
        else:
            assert live not in d and B not in d and b'q = 19' in d
            assert not cards and not v.files.get(ALTERNATE)
        if baseline:
            o,aa,dd,cc,ff,_=ui(baseline,expr,keys='UP F1 ENTER . . F3 VARS . . F6 HOME')
            assert aa==asked and not cc
            assert live not in dd
            if not ok:assert v.files==o.files and dd==d and ff==frames
            # Only the transient guidance changes, not the live F3 result.
            else:assert frames[5]==ff[5],(expr,[i for i,(a,b) in enumerate(zip(frames,ff)) if a!=b])
    print('PASS wide F3 and RAM-only notice coexist; rejected series keeps the previous variable')
if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path)
    args=p.parse_args()
    memory(args.elf)
    grids(args.elf)
    cards(args.elf,args.baseline)
    series(args.elf,args.baseline)
