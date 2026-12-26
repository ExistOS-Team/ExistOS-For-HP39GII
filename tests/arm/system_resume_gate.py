#!/usr/bin/env python3
"""Physical-key closed-loop session resume, same task against previous final."""
from pathlib import Path
import argparse,hashlib,json,math
from fractions import Fraction
from studio_workflow_audit import hook_run,hist
from wrap_feedback import volume
from edition import png

ENTER='SH F5 F2'
# N=2, D=3+s; w=0.1..20 rad/s, T=2 s, root locus cap=8.
MODEL='2 DOWN 3 F4 0 DOT 1 DOWN 2 0 DOWN 2 DOWN 8 F3 F5 F3'
QUERY='F3 SH F4 1 F5 ENTER . .'
def step(k):return (2*k)/(3+2*k)*(-math.expm1(-(3+2*k)))

def evaluate(elf,lang,seq,expected,count=True):
    d=volume(lang,bool(lang))
    frames=hook_run(elf,lang,False,seq.split(),d,count)
    h=hist(d)
    assert len(h)==len(expected),(h,expected)
    for r,w in zip(h,expected):
        assert r[0] in ('E','A') and math.isclose(float(Fraction(r[2])),w,rel_tol=2e-8,abs_tol=1e-10),(r,w)
    assert d.committed is None
    return frames,dict(route=seq,physical_keys=sum(k!='.' for k in seq.split()),
        instructions=sum(f['instructions'] for f in frames),pixels=sum(f['pixels'] for f in frames),history=h)

def oom_session(elf,lang):
    from keypad import run
    from unicorn import UC_HOOK_CODE
    from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_PC,UC_ARM_REG_LR
    d=volume(lang,bool(lang));fail=[];gate=[False]
    def observe(c,key,fb):
        if key is not None:
            if key=='F5' and not fail:gate[0]=True
            return
        pc=c.sym['malloc']&~1
        def alloc(u,*_):
            if gate[0] and not fail and u.reg_read(UC_ARM_REG_R0)==210:
                fail.append(True)
                u.reg_write(UC_ARM_REG_R0,0)
                u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
        c.u.hook_add(UC_HOOK_CODE,alloc,begin=pc,end=pc)
    # First Systems entry fails model token allocation, second succeeds.
    # No prior computation can be mistaken for the requested model.
    seq='7 PLUS SH F5 F2 F2 F5 F3 2 '+QUERY+' HOME'
    run(elf,d,seq,settings=True,observe=observe)
    assert fail, 'resume allocation was not exercised'
    h=hist(d);assert len(h)==1 and math.isclose(float(Fraction(h[-1][2])),7+2/3*(-math.expm1(-3)),rel_tol=2e-8),(h,seq)
    print('PASS OOM model token refusal and subsequent retry',lang,flush=True)

def check(old,new,out,lang):
    wanted=[7+step(4),step(4),step(2)]
    a='7 PLUS '+ENTER+' '+MODEL+' 4 '+QUERY
    # The prior candidate has all individual tuning features, but each
    # paste returns to the editor and discards the original panel.
    oldseq=a+' '+ENTER+' '+MODEL+' 4 '+QUERY+' '+ENTER+' '+MODEL+' 2 '+QUERY
    # New task card resumes directly in Tune, not a stale expanded transfer.
    newseq=a+' '+ENTER+' '+QUERY+' '+ENTER+' 2 '+QUERY
    of,om=evaluate(old,lang,oldseq,wanted)
    nf,nm=evaluate(new,lang,newseq,wanted)
    print('PASS closed-loop Calc resume',lang,om['physical_keys'],nm['physical_keys'],om['instructions'],nm['instructions'],flush=True)
    # Re-enter legacy 6/1 after a paste: old numbered route starts at
    # coefficient editor, whose N, D and windows must be retained exactly.
    seq=a+' SH F5 6 1 F4'
    f,_=evaluate(new,lang,seq,wanted[:1],False)
    text=[t for _,_,t in f[-1]['text']]
    assert all(v in text for v in ('0.1','20','2','8')),(text,lang)
    ct=[t for _,_,t in f[-2]['text']]
    assert '2' in ct and '3' in ct,(lang,ct)
    # Retain invalid gain text, but it must not be usable as the last valid
    # or default K after returning to the editor. Original draft untouched.
    seq=a+' 9 '+ENTER+' NEG 1 F2 APPS '+ENTER+' F2 APPS ENTER . .'
    ff,_=evaluate(new,lang,seq,[wanted[0],9.],False)
    assert any('Invalid K' in t or 'K或模型无效' in t for frame in ff for _,_,t in frame['text'])
    # Gain correction reuses prior H even after invalid intermediate state.
    seq=a+' '+ENTER+' NEG 1 APPS '+ENTER+' 2 '+QUERY
    evaluate(new,lang,seq,[wanted[0],step(2)],False)
    shots=[nf[2][ 'frame'],nf[-1]['frame'],f[-2]['frame'],f[-1]['frame']]
    png(out/f'resume-{lang}.png',shots,2,2)
    (out/f'resume-{lang}.json').write_text(json.dumps(dict(elf_old=hashlib.sha256(old.read_bytes()).hexdigest(),
        elf_new=hashlib.sha256(new.read_bytes()).hexdigest(),old=om,new=nm,retained_windows=text,retained_coeff=ct,
        verified=['closed-loop with draft','repeat previous K','absolute new K','legacy restored coefficients/window','invalid gain blocked','invalid gain corrected']),ensure_ascii=False,indent=2))
    print('PASS legacy path and invalid gain resume',lang,flush=True)
    oom_session(new,lang)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('old',type=Path);p.add_argument('new',type=Path);p.add_argument('out',type=Path);p.add_argument('--lang',type=int,choices=(0,1),required=True)
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True);check(a.old,a.new,a.out,a.lang)
