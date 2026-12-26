#!/usr/bin/env python3
"""Independent R3/R4 task replay. Real ARM ELF/UI FIFO and LCD commits.
Counts physical keys from open Calc (launcher/APPS and shutdown excluded,
same for both), idle frames separately, and ARM instructions including any
calculation. These are constructed tasks, not telemetry or physical timing.
"""
import argparse,hashlib,json,math
from pathlib import Path
from fractions import Fraction
from studio_workflow_audit import hook_run,volume,hist,png,KEYS
from fatfs import PRIMARY,snapshot
KEYS.update(NEG=75,ALPHA=56)
ONE=b'L3\t[1,2,3]\n'
TWO=b'L1\t[9,9]\n'+ONE
BAD=b'L3\t[1,a]\n'
LONG=b'L3\t['+b','.join(str(i).encode() for i in range(1,26))+b']\n'
# Name, version, natural input, route, expected expression, answer, fixture,
# inspection screenshot index. The last LCD frame is also captured.
CASES=[
 ('mean_lab_old','old',False,'7 PLUS SH F5 F3 2 . RIGHT RIGHT NUM . ENTER ENTER . .','7+2.0',9,ONE,10),
 ('mean_direct_old','old',False,'7 PLUS SH 7 . RIGHT RIGHT NUM . ENTER ENTER . .','7+2.0',9,ONE,8),
 ('mean_unique_new','new',False,'7 PLUS SH F5 F3 . . ENTER ENTER . .','7+2.0',9,ONE,6),
 ('mean_multi_new','new',False,'7 PLUS SH F5 F3 . 3 . ENTER ENTER . .','7+2.0',9,TWO,5),
 ('mean_empty_new','new',False,'7 PLUS SH F5 F3 . F5 F6 F6 2 ENTER . .','7+2',9,None,5),
 ('mean_long_new','new',False,'7 PLUS SH F5 F3 . 3 F6 F6 2 ENTER . .','7+2',9,LONG,5),
 ('mean_bad_new','new',False,'7 PLUS SH F5 F3 . . F6 F6 2 ENTER . .','7+2',9,BAD,6),
 ('control_digit_old','old',False,'SH F5 6 5 2 F5 7 F5 ENTER . .','120',120,None,6),
 ('control_focus_old','old',False,'SH F5 6 UP F5 2 F5 7 F5 ENTER . .','120',120,None,7),
 ('control_digit_new','new',False,'SH F5 6 1 2 F5 7 F5 ENTER . .','120',120,None,6),
 ('control_focus_new','new',False,'SH F5 6 F5 2 F5 7 F5 ENTER . .','120',120,None,6),
 ('rc_e12_old','old',False,'SH F5 6 4 2 DOWN 1 0 0 F3 F5 ENTER . .','0.82',.82,None,9),
 ('rc_e12_new','new',False,'SH F5 6 2 2 DOWN 1 0 0 F3 F5 ENTER . .','0.82',.82,None,9),
 ('constant_old','old',False,'SH F5 2 MATH F5 ENTER . .','1079252848.8',1079252848.8,None,3),
 ('constant_new','new',False,'SH F5 0 MATH F5 ENTER . .','1079252848.8',1079252848.8,None,3),
 ('abs_template_old','old',False,'SH F5 6 F4 RIGHT DOWN DOWN F5 NEG 3 ENTER . .','abs(-3)',3,None,6),
 ('abs_native_old','old',False,'SH NEG NEG 3 ENTER . .','abs(-3)',3,None,3),
 ('abs_native_new','new',False,'SH NEG NEG 3 ENTER . .','abs(-3)',3,None,3),
 ('complex_template_old','old',False,'SH F5 6 F4 RIGHT DOWN DOWN F5 3 PLUS 4 TIMES SH 2 ENTER . .','abs(3+4*i)',5,None,6),
 ('complex_native_old','old',False,'SH NEG 3 PLUS 4 TIMES SH 2 ENTER . .','abs(3+4*i)',5,None,7),
 ('complex_native_new','new',False,'SH NEG 3 PLUS 4 TIMES SH 2 ENTER . .','abs(3+4*i)',5,None,7),
 ('integral_template_old','old',True,'SH F5 6 F4 UP UP F5 X X2 ENTER . .','int(x^2,x,0,1)',1/3,None,5),
 ('integral_native_old','old',True,'F1 2 X X2 LEFT 0 RIGHT 1 ENTER . .','int(x^2,x,0,1)',1/3,None,7),
 ('integral_native_new','new',True,'F1 2 X X2 LEFT 0 RIGHT 1 ENTER . .','int(x^2,x,0,1)',1/3,None,7)
]
# R3 old form is only a path to a native expression; we measure both old
# form and old direct paths instead of comparing against a strawman.
def texts(frame):
    return '\n'.join(t for x,y,t in frame['text'])
def sha(data):
    return hashlib.sha256(data).hexdigest()
def check(old,new,out,lang):
    out.parent.mkdir(parents=True,exist_ok=True)
    old_sha,new_sha=sha(old.read_bytes()),sha(new.read_bytes())
    result={}; captures=[]; order=[]
    for name,version,natural,route,wexpr,want,source,shot in CASES:
        d=volume(lang,natural)
        original=snapshot(73,source) if source else None
        if original:d.files[PRIMARY]=original
        seq=route.split()
        frames=hook_run(old if version=='old' else new,lang,False,seq,d,True)
        h=hist(d)
        assert len(h)==1 and h[0][0]=='E' and h[0][1]==wexpr and math.isclose(float(Fraction(h[0][2])),want,rel_tol=2e-9,abs_tol=2e-12),(name,lang,h)
        if name.startswith('integral_'):
            # Giaс creates the established empty assumptions record on a
            # first definite integral; it is not a list edit. Reject any
            # other variable change and ensure same math on both versions.
            assert d.committed==b'assumptions\t[]\n'
            assert d.files.get(PRIMARY)==snapshot(1,b'assumptions\t[]\n'),(name,'unexpected assumptions')
        else:
            assert d.files.get(PRIMARY)==original and d.committed is None,(name,'source modified')
        if name.startswith('mean_') and version=='new':
            chosen='X:L3'
            if name=='mean_unique_new':
                assert chosen in texts(frames[6]) and ('Mean' if not lang else '均值') in texts(frames[6]),frames[6]['text']
            elif name=='mean_multi_new':
                assert ('Choose X' if not lang else '选择X') in texts(frames[5])
                assert ('L1  2' in texts(frames[5]) and 'L3  3' in texts(frames[5])),frames[5]['text']
                assert chosen not in texts(frames[5]) and chosen in texts(frames[7])
            elif name in ('mean_empty_new','mean_long_new'):
                assert ('Need 1-24 item list' if not lang else '需1-24项列表') in texts(frames[5]),frames[5]['text']
                assert ('Need list' if not lang else '需含') in texts(frames[6]),frames[6]['text']
            elif name=='mean_bad_new':
                assert ('need a finite real' if not lang else '需有限实数') in texts(frames[6]),frames[6]['text']
        for index in (shot,len(frames)-1):
            order.append(dict(case=name,index=index,sha256=sha(frames[index]['frame'])))
            captures.append(frames[index]['frame'])
        result[name]=dict(version=version,route=route,natural=natural,expression=h[0][1],answer=h[0][2],
                          physical_keys=sum(x!='.' for x in seq),idle_frames=seq.count('.'),
                          instructions=sum(t['instructions'] for t in frames),pixels=sum(t['pixels'] for t in frames),
                          frames=[dict(key=t['key'],instructions=t['instructions'],pixels=t['pixels'],sha256=sha(t['frame'])) for t in frames],
                          inspection_text=texts(frames[shot]))
        print('PASS',lang,name,result[name]['physical_keys'],result[name]['instructions'],h[0][1:3],flush=True)
    # Keep a screen pair per row and the ordering record for exact provenance.
    png(out.with_suffix('.png'),captures,2,2)
    assert old_sha==sha(old.read_bytes()) and new_sha==sha(new.read_bytes()),'ELF changed during test'
    out.with_suffix('.json').write_text(json.dumps(dict(oldSHA=old_sha,newSHA=new_sha,language=lang,capture_order=order,routes=result),ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('old',type=Path);p.add_argument('new',type=Path)
    p.add_argument('--out',type=Path,required=True);p.add_argument('--lang',type=int,choices=(0,1),required=True)
    a=p.parse_args();check(a.old,a.new,a.out,a.lang)
