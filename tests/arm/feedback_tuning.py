#!/usr/bin/env python3
"""Physical-key FIFO, actual ARM/4bpp LCD and Calc paste checks.

Two gain selections on G(s)=1/(s+1), each with PM, pole list and exact
closed-loop step at t=1; baseline reconstructs the equivalent transfer
function by hand (fastest direct coefficient edit, not a contrived menu route).
"""
import argparse, hashlib, json, math
from pathlib import Path
from system_analysis_flow import observe_run,history,numeric,has_close
from editor import replay
from edition import png

def scalar_on(frame,value):
    for text in frame[2]:
        try:
            if math.isclose(float(text),value,rel_tol=4e-6,abs_tol=1e-10):return True
        except ValueError:pass
    return False

def sh(elf,lang,keys):
    return observe_run(elf,lang,False,keys,True)

def check_hist(d,value):
    h=history(d);assert h and h[-1][0]=='E' and has_close(numeric(h[-1][1]),value),(h,value)

def expect_frames(rows,seq,expected,prefix=2):
    """Verify draw text in specific full LCD frames; frames saved separately."""
    allkeys=seq.split()
    i=0
    matched=[]
    for pattern,label,value in expected:
        p=pattern.split()
        while allkeys[i:i+len(p)]!=p:
            i+=1
            assert i<len(allkeys),(pattern,seq)
        row=rows[prefix+i+len(p)-1]
        assert scalar_on(row,value),(label,value,row[2])
        matched.append((label,row[1]))
        i+=len(p)
    return matched

def journey(elf,lang,base,tuned):
    # Both paths use exact same model/data, gain values, observables. No idle
    # frames count as physical keypresses; final evaluation verifies paste.
    if tuned:
        seq=base+' F5 F3 2 F2 F3 F4 F1 SH F4 1 F6 F3 4 F2 F3 F4 F1 SH F4 1 F5 ENTER . .'
        patterns=('2 F2','F3 F4','SH F4 1','4 F2','F3 F4','SH F4 1')
    else:
        seq=base+' 2 F5 7 F3 DOWN 3 F5 6 F1 SH F4 1 F6 F3 1 UP 4 F5 7 F3 DOWN 5 F5 6 F1 SH F4 1 F5 ENTER . .'
        patterns=('2 F5 7','3 F5 6','SH F4 1','4 F5 7','5 F5 6','SH F4 1')
    wanted=[120.,-3.,2/3*(-math.expm1(-3)),180-math.degrees(math.atan(math.sqrt(15))),-5.,4/5*(-math.expm1(-5))]
    labels=['PM K2','pole K2','step K2','PM K4','pole K4','step K4']
    d,frames=sh(elf,lang,seq);check_hist(d,wanted[-1])
    matched=expect_frames(frames,seq,list(zip(patterns,labels,wanted)))
    if tuned:
        for row in frames:
            if ("Closed P/Z" if not lang else "闭环极零点") in row[2]:
                footer="P:D+KN; Z:KN; no cancellation" if not lang else "P为D+KN根，Z为KN根，未约消"
                assert footer in row[2],row[2]

    full='SH F5 '+seq
    perf,h=replay(elf,full,insns=True) if not lang else ([],None)
    return matched,dict(keys=sum(k!='.' for k in full.split()),instructions=sum(x.work for x in perf) if perf else None,
                        pixels=sum(x.pixels for x in perf) if perf else None,route=full)

def extras(elf,lang,base):
    ans=[]
    checks=(
      ('ordinary-open-step',base+' F5 F3 4 F6 5 SH F4 1 F5 ENTER . .',-math.expm1(-1)),
      ('menu-retains-tuned-model',base+' F5 F3 4 F5 MATH 5 SH F4 1 F5 ENTER . .',4/5*(-math.expm1(-5))),
      ('tuned-open-bode',base+' F5 F3 4 F5 SH F4 1 F5 ENTER . .',20*math.log10(4/math.sqrt(2))),
      ('locus-is-absolute-K',base+' F5 F3 4 F5 F2 F2 F2 SH F4 2 F5 ENTER . .',(-3,0)),
      ('zero-gain',base+' F5 F3 0 F3 SH F4 1 F5 ENTER . .',0.),
      ('cubic-gm',base+' DOWN LEFT 3 LEFT 3 LEFT 1 F5 F3 9 F2 DOWN F5 ENTER . .',20*math.log10(8/9)),
      ('cubic-unstable-poles',base+' DOWN LEFT 3 LEFT 3 LEFT 1 F5 F3 9 F4 RIGHT F5 ENTER . .',(-1+9**(1/3)/2,-math.sqrt(3)*9**(1/3)/2)),
    )
    for label,seq,want in checks:
        d,rows=sh(elf,lang,seq);check_hist(d,want)
        ans.append(label)
    for label,exp in (
      ('negative gain',base+' F5 F3 NEG 1 F2'),
      ('overrange gain',base+' F5 F3 1 0 0 0 0 0 0 0 0 0 0 0 0 0 F2'),
      ('singular feedback',base+' NEG 1 DOWN LEFT 0 F5 F3 F2'),
    ):
        seq='7 SH F5 '+exp+' '+('F6 '*(4 if base=='F2' else 5))+'ENTER . .'
        # observe_run direct=False prepends SH F5, so call run directly for
        # the leading preexisting Calc draft.
        from keypad import run
        from wrap_feedback import volume
        d=volume(lang,bool(lang));run(elf,d,seq+' HOME',settings=True);check_hist(d,7)
        ans.append(label)
    # Long K is exact in the editable field, explicitly approximate on the
    # graph tag; verify the numeric result still uses the full input.
    seq=base+" F5 F3 1 DOT 2 3 4 5 6 7 8 9 0 1 2 3 F5 SH F4 1 F5 ENTER . ."
    d,rows=sh(elf,lang,seq);check_hist(d,20*math.log10(1.234567890123/math.sqrt(2)))
    assert any("K~" in row[2] for row in rows), "missing rounded K tag"
    ans.append('long-gain-tag')
    # G=1/(s+1)^3: K=7 strict; K=8 boundary; K=9 violates cubic Routh.
    cubic=base+' DOWN LEFT 3 LEFT 3 LEFT 1 F5 F3 '
    shots=[]
    for k,token in ((7,('Hurwitz','严格稳定多项式')),(8,('Boundary / uncertain','边界或不确定')),(9,('Not Hurwitz','非严格稳定'))):
        d,rows=sh(elf,lang,cubic+str(k))
        assert token[lang] in rows[-1][2],(k,rows[-1][2])
        shots.append(rows[-1][1]);ans.append('Routh K'+str(k))
    if base!='6 1':
        d,_=sh(elf,lang,'6 1 F5 5 SH F4 1 F5 ENTER . .');check_hist(d,-math.expm1(-1));ans.append('legacy-6-1')
    return ans,shots

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('old',type=Path);p.add_argument('new',type=Path);p.add_argument('out',type=Path)
    p.add_argument('--new-base',default='6 1');a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True)
    report={'old':hashlib.sha256(a.old.read_bytes()).hexdigest(),'new':hashlib.sha256(a.new.read_bytes()).hexdigest(),'runs':[]}
    for lang in (0,1):
        old,om=journey(a.old,lang,'6 1',False)
        new,nm=journey(a.new,lang,a.new_base,True)
        checks,shots=extras(a.new,lang,a.new_base)
        png(a.out/f'journey-{lang}.png',[f for pair in zip(old,new) for _,f in pair],2,2)
        png(a.out/f'routh-{lang}.png',shots,2,3)
        report['runs'].append(dict(lang=lang,old=om,new=nm,extra=checks))
        print('PASS',lang,om,nm,checks,flush=True)
        (a.out/'summary.json').write_text(json.dumps(report,indent=2,ensure_ascii=False)+'\n')
