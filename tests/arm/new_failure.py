"""Failure of real malloc under scalar new(nothrow); separate pre-/post-adaptation paths."""
import argparse
from pathlib import Path
from calc import Calc, ENGINE, RETURN, SP, TEXT
from fatfs import FatFs, PRIMARY, snapshot
from numeric import begin, take
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP
WAIT='xQueueSemaphoreTake'
ENTRY='_ZN10CalcEngine11workerEntryEPv'
START='_ZN10CalcEngine5startEv'
STOP='_ZN10CalcEngine4stopEv'
NEW='_ZnwjRKSt9nothrow_t'
STORED=snapshot(7,b'z\t37\n')
def data(path):
    x=FatFs({PRIMARY:STORED})
    c=Calc(path,volume=x,ui=True)
    c.call(c.sym['_ZN10CalcEngineC1Ev'],ENGINE)
    assert c.call(c.sym[START],ENGINE)
    c.stack=c.sym['g_cas_stack']
    return c
def hook(c,name,fn):
    pc=c.sym[name]&~1
    return c.u.hook_add(UC_HOOK_CODE,fn,begin=pc,end=pc)
def track(c,local=False):
    rows=[];state={'armed':False,'requested':False}
    def visit(u,pc,n,_):
        k=by[pc]
        if k in ('vTaskSuspend','abort'):
            rows.append((k,u.reg_read(UC_ARM_REG_R0)))
            u.emu_stop();return
        if not state['armed']:return
        if local and k=='malloc' and u.reg_read(UC_ARM_REG_R0)==40:
            base=c.sym['_ZN10CalcEngine10workerLoopEv']&~1
            if base<=(u.reg_read(UC_ARM_REG_LR)&~1)<base+1024:
                state['requested']=True
                rows.append(('outer',40))
        if k==NEW:
            assert not local
            state['requested']=True
            rows.append(('new',u.reg_read(UC_ARM_REG_R0)))
        elif state['requested'] and k=='malloc':
            rows.append(('fail malloc',u.reg_read(UC_ARM_REG_R0)))
            state['armed']=False
            u.reg_write(UC_ARM_REG_R0,0)
            u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
    by={c.sym[k]&~1:k for k in [NEW,'malloc','abort','vTaskSuspend']}
    for k in by.values():hook(c,k,visit)
    c.u.ctl_flush_tb()
    return rows,state
def advance(c,at_entry=False):
    u=c.u
    if at_entry:
        entry=c.sym[ENTRY]
        u.mem_write(c.stack,b'\xa5'*28672)
        u.reg_write(UC_ARM_REG_SP,c.stack+28672)
        u.reg_write(UC_ARM_REG_R0,ENGINE)
        u.reg_write(UC_ARM_REG_LR,RETURN)
    else:
        u.context_restore(c.saved)
        u.reg_write(UC_ARM_REG_R0,1)
        entry=u.reg_read(UC_ARM_REG_LR)
    u.emu_start(entry,c.sym[WAIT]&~1,timeout=15_000_000)
    pc=u.reg_read(UC_ARM_REG_PC)
    assert u.mem_read(c.stack,128)==b'\xa5'*128
    c.saved=u.context_save()
    return next((k for k in [WAIT,'abort','vTaskSuspend'] if c.sym[k]&~1==pc),hex(pc))
def retire(c):
    # Only OS primitives are stubbed. Keep the engine, task state and stack ownership.
    u=c.u; originals={}
    for name in [WAIT,'vTaskDelete']:
        a=c.sym[name]
        body=bytes.fromhex('01207047' if a&1 else '0100a0e31eff2fe1')
        originals[a&~1]=bytes(u.mem_read(a&~1,len(body)))
        u.mem_write(a&~1,body)
    u.ctl_flush_tb()
    c.call(c.sym[STOP],ENGINE)
    for a,data in originals.items():u.mem_write(a,data)
    u.ctl_flush_tb()
def calc(c,e,s):
    begin(c,e)
    assert advance(c)==WAIT
    value=take(c)
    assert value[:2]==(0,str(s)),(e,value)
    return value
def endpoint(path,phase,expect_abort,local=False):
    c=data(path)
    rows,state=track(c,local)
    if phase!='boot':
        assert advance(c,True)==WAIT
        calc(c,'z',37)
    if phase in ('reset','cancel-reset'):
        calc(c,'z:=39',39)
        assert c.call(c.sym['_ZN10CalcEngine10beginResetEv'],ENGINE)
        if phase=='cancel-reset':c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'],ENGINE)
    if phase=='comb':
        calc(c,'q:=19',19)
        seed=calc(c,'43/47','43/47')
        begin(c,'q:=binomial(600,300)')
    state['armed']=True
    pc=advance(c,phase=='boot')
    print('OBS',phase,pc,rows,flush=True)
    assert len(rows)>=2 and rows[0][0]==('outer' if local else 'new') and rows[1]==('fail malloc',rows[0][1])
    if expect_abort:
        assert pc=='abort',pc
        return
    if phase=='comb':
        assert pc==WAIT and take(c)==(4,'Combination limit exceeded','')
        assert calc(c,'ans','43/47')==seed
        calc(c,'q',19)
        calc(c,'binomial(500,498)',124750)
        return
    assert pc=='vTaskSuspend'
    assert c.read32(c.sym['contextptr'])==0
    assert c.volume.files=={PRIMARY:STORED} and not c.volume.handles
    assert not c.call(c.sym['_ZN10CalcEngine13takeResetDoneEv'],ENGINE)
    assert not c.call(c.sym['_ZN10CalcEngine10beginResetEv'],ENGINE)
    retire(c)
    assert c.call(c.sym[START],ENGINE)
    assert advance(c,True)==WAIT
    calc(c,'z',37)
    calc(c,'1+2',3)
    assert c.call(c.sym['_ZN10CalcEngine10beginResetEv'],ENGINE)
    assert advance(c)==WAIT
    assert c.call(c.sym['_ZN10CalcEngine13takeResetDoneEv'],ENGINE)
    calc(c,'7*6',42)
    print('PASS worker retired, snapshot retained; restart, ordinary reset and evaluation',phase)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--expect-abort',action='store_true')
    p.add_argument('--comb',action='store_true')
    p.add_argument('--cancel',action='store_true')
    p.add_argument('--local',action='store_true')
    a=p.parse_args()
    phases=['boot','reset']+(['comb'] if a.comb else [])+(['cancel-reset'] if a.cancel else [])
    for phase in phases:endpoint(a.elf,phase,a.expect_abort,a.local)
    print('PASS',len(phases),'underlying malloc failures',('pre-fix abort observed' if a.expect_abort else 'returned safely'))
