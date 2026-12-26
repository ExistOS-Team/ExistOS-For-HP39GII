#!/usr/bin/env python3
"""Real ARM FIFO/LCD equation import, checked vector reuse and untouched source.
R1 exact CAS reference is an independent valid route, not a deliberately
slow manual solver re-entry baseline.
"""
import argparse, ast, json, math, hashlib
from pathlib import Path
from fractions import Fraction
from studio_workflow_audit import hook_run,hist
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from edition import png

M=b'M1\t[[2,1,-1,8],[-3,-1,2,-11],[-2,1,2,-3]]\nM2\t[[1,2,0],[0,1,1],[2,0,1]]\nM3\t[[1,1,2],[1,1,3]]\nM4\t[[3,0,1],[0,7,1]]\nM5\t[[1,2,3],[4,5]]\nM6\t[[1,1,2],[1,1.0000000000001,2]]\nM7\t[[1,0,0,0,1],[0,1,0,0,-2],[0,0,1,0,3],[0,0,0,1,-4]]\nM8\t[[1,0,1/3],[0,1,1/7]]\n'
OPEN='SH F5 3 F1'
LOAD=OPEN+' VARS 1 . .'
EXACT='ALPHA ABC COMMA LP ALPHA ALPHA LP SH 4 . F3 F4 COMMA 3 RP ENTER . .'

def equal(got,want):
    if isinstance(want,list):return len(got)==len(want) and all(equal(x,y) for x,y in zip(got,want))
    try:return math.isclose(float(Fraction(str(got))),want,rel_tol=2e-8,abs_tol=2e-10)
    except Exception:return False

def vector(s):
    # Exact results in these fixtures are vector lists with decimal entries.
    return ast.literal_eval(s)

def execute(elf,lang,seq,wants=(),count=False,fixture=M):
    d=volume(lang,bool(lang));raw=snapshot(7,fixture);d.files[PRIMARY]=raw
    frames=hook_run(elf,lang,False,seq.split(),d,count)
    h=hist(d)
    assert d.files[PRIMARY]==raw and d.committed is None
    assert len(h)>=len(wants),(seq,h,wants)
    for row,w in zip(h[-len(wants):] if wants else [],wants):
        assert row[0] in ('E','A')
        assert equal(vector(row[2]) if isinstance(w,list) else row[2],w),(seq,h,w)
    return frames,dict(route=seq,physical_keys=sum(k!='.' for k in seq.split()),instructions=sum(f['instructions'] for f in frames),pixels=sum(f['pixels'] for f in frames),history=h)

def check(old,new,out,lang,resume_field=False):
    # Exact one-shot extraction via existing RREF and col(ans, 3).
    of,om=execute(old,lang,EXACT,([2,3,-1],),True)
    # Numeric import + verified vector, then return and adjust final RHS
    # from -3 to -4; 3x4 fields preserved without another read or transcription.
    once=LOAD+' F5 SH F5 ENTER . .'
    nf,nm=execute(new,lang,once,([2,3,-1],),True)
    cases={'exact_reference':om,'numeric_one_shot':nm}
    # Practical exact non-destructive repeat route on R1: evaluate M1, copy
    # its actual matrix display into editor, change only the final RHS,
    # wrap it using the exact col/rref functions. Existing M1 not changed.
    ex=EXACT+' SH 4 . F5 . . UP F2 LEFT LEFT BS 4 SH LP ON ALPHA ABC COMMA LP ALPHA ALPHA LP ALPHA 9 9 SIN COS ALPHA ALPHA LP SH RP RP COMMA 3 RP ENTER . .'
    fe,me=execute(old,lang,ex,([3,2,0],),True)
    assert equal(vector(me['history'][0][2]),[2,3,-1]),me
    assert me['history'][-1][1]=='col(rref([[2,1,-1,8],[-3,-1,2,-11],[-2,1,2,-4]]),3)',me
    cases['exact_repeat_non_destructive']=me

    seq=once+' SH F5 3 '+'LEFT '+'NEG 4 F5 SH F5 ENTER . .'
    # Re-entry resumes at first field; LEFT wraps immediately to final RHS.
    f,m=execute(new,lang,seq,([2,3,-1],[3,2,0]),True)
    cases['resume_edit_rhs']=m
    if resume_field:
        fpos,mpos=execute(new,lang,seq+' SH F5 3 NEG 3 F5 SH F5 ENTER . .',([2,3,-1],[3,2,0],[2,3,-1]),True)
        cases['resume_same_field']=mpos

    # Existing matrix multiplication inside a preceding draft. Raw M2 is
    # inserted from its highlighted slot, not opened or changed.
    seq='SH 4 . RIGHT F4 TIMES '+once
    f2,m2=execute(new,lang,seq,([8,2,3],),True)
    cases['matrix_product']=m2
    # After source import, cancel a different M3 replacement; old source and
    # its data are still usable. Source remains in the text ribbon.
    seq=LOAD+' VARS 3 . . F6 F5 SH F5 ENTER . .'
    fc,mc=execute(new,lang,seq,([2,3,-1],))
    texts='\n'.join(t for f in fc for _,_,t in f['text'])
    assert 'Replace equations?' in texts or '替换方程？' in texts
    cases['cancel_replacement']=mc
    # Confirm singular replacement; vector paste refuses and existing draft
    # can still evaluate untouched.
    seq='7 '+LOAD+' VARS 3 . . F5 F5 SH F5 APPS ENTER . .'
    fr,mr=execute(new,lang,seq,(7,))
    cases['rank_refuse']=mr
    # 4x5 supports four signed components. Clipboard yields same vector.
    seq=OPEN+' VARS 7 . . F5 SH F4 APPS SH RP ENTER . .'
    f4,m4=execute(new,lang,seq,([1,-2,3,-4],))
    cases['4x5_clipboard']=m4
    # Fractional solutions copied in the exact 14 displayed digits.
    seq=OPEN+' VARS 4 . . F5 SH F5 ENTER . .'
    ff,mf=execute(new,lang,seq,([1/3,1/7],))
    assert mf['history'][-1][1]=='[0.33333333333333,0.14285714285714]',mf['history']
    cases['fraction_vector']=mf
    # Recover source on non-augmented matrix: stays on picker until cancel.
    seq=LOAD+' VARS 2 . . F6 F5 SH F5 ENTER . .'
    fx,mx=execute(new,lang,seq,([2,3,-1],))
    cases['shape_refuse']=mx
    # Near rank deficiency and per-row check refusal must not release vector.
    seq='7 '+OPEN+' VARS 6 . . F5 SH F5 APPS ENTER . .'
    fv,mv=execute(new,lang,seq,(7,));cases['near_rank_refuse']=mv
    from equation_review import BAD
    fb,mb=execute(new,lang,'7 '+BAD+' SH F5 APPS ENTER . .',(7,));cases['row_check_refuse']=mb
    # Rational imported coefficients are announced as approximate.
    fq,mq=execute(new,lang,OPEN+' VARS 8 . . F5 SH F5 ENTER . .',([1/3,1/7],))
    assert any('approximate' in t or '近似值' in t for f in fq for _,_,t in f['text']),fq
    cases['rational_import']=mq

    # Import last actual Calc matrix (not re-eval, not textual expression).
    seq='SH 4 . F5 . . '+OPEN+' SH F4 F5 SH F5 ENTER . .'
    fl,ml=execute(new,lang,seq,([2,3,-1],))
    cases['last_result_matrix']=ml
    # Copy the last actual matrix result, then import through the clipboard.
    seq='SH 4 . F5 . . UP SH LP F6 '+OPEN+' SH RP F5 SH F5 ENTER . .'
    fclip,mclip=execute(new,lang,seq,([2,3,-1],));cases['clipboard_matrix']=mclip
    # Explicitly save the copied solution in an empty L1, then multiply
    # by M2. All previous M records must remain byte-for-byte.
    d=volume(lang,bool(lang));data=b'\n'.join(M.splitlines()[:2])+b'\n'
    d.files[PRIMARY]=snapshot(7,data)
    seq=LOAD+' F5 SH F4 APPS SH 7 . SH RP F5 . APPS SH 4 . RIGHT F4 TIMES SH 7 . F4 ENTER . .'
    flist=hook_run(new,lang,False,seq.split(),d,True)
    h=hist(d);assert h and h[-1][1]=='M2*L1' and equal(vector(h[-1][2]),[8,2,3]),h
    assert d.committed==b'L1\t[2.0,3.0,-1.0]\n'+data,d.committed
    cases['explicit_list_save']=dict(route=seq,physical_keys=sum(k!='.' for k in seq.split()),instructions=sum(f['instructions'] for f in flist),pixels=sum(f['pixels'] for f in flist),history=h)


    out.mkdir(parents=True,exist_ok=True)
    png(out/f'line-{lang}.png',[nf[-5]['frame'],f[-5]['frame'],fc[-9]['frame'],f4[-7]['frame']],2,2)
    (out/f'line-{lang}.json').write_text(json.dumps(dict(old_sha=hashlib.sha256(old.read_bytes()).hexdigest(),new_sha=hashlib.sha256(new.read_bytes()).hexdigest(),cases=cases),ensure_ascii=False,indent=2))
    print('PASS',lang,{k:v['physical_keys'] for k,v in cases.items()},flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('old',type=Path);p.add_argument('new',type=Path);p.add_argument('out',type=Path);p.add_argument('--lang',type=int,choices=(0,1),required=True);p.add_argument('--resume-field',action='store_true')
    a=p.parse_args();check(a.old,a.new,a.out,a.lang,a.resume_field)
