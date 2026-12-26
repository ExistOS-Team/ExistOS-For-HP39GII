"""Read-only paired list -> curve/residual -> bidirectional query -> draft.
Run through linked firmware keys, assert history and unchanged disk variables."""
import argparse,json,hashlib,math
from pathlib import Path
from fractions import Fraction
from studio_workflow_audit import hook_run,hist
from keypad import run as keyrun
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from edition import png

pair='SH 7 . NUM . 2 .'
fixture=b'L1\t[1,2,3,4]\nL2\t[3,5,7,9]\n'
noisy=b'L1\t[1,2,3,4]\nL2\t[2.8,5.2,7.2,8.8]\n'
def run(elf,lang,keys,expected,source=fixture,markers=(),count=True):
    d=volume(lang,bool(lang));data=snapshot(73,source)
    d.files[PRIMARY]=data
    frames=hook_run(elf,lang,False,keys.split(),d,count)
    assert d.files[PRIMARY]==data and d.committed is None
    h=hist(d)
    if expected is not None:
        assert h and h[-1][0]=='E',(keys,h)
        assert math.isclose(float(Fraction(h[-1][2])),expected,rel_tol=1e-9,abs_tol=1e-12),(keys,h)
    else:
        assert not h,(keys,h)
    alltext='\n'.join(t[2] for f in frames for t in f['text'])
    for marker in markers:
        assert marker in alltext,(marker,keys,alltext)
    return {'keys':sum(k!='.' for k in keys.split()),'instructions':sum(f['instructions'] for f in frames),
            'pixels':sum(f['pixels'] for f in frames),'history':h,'route':keys,'text':alltext},frames
def main(a):
    records={}
    for lang in (0,1):
        m=lambda en,zh:zh if lang else en
        ok=m('In fitted range','拟合范围内')
        out=m('Extrapolation: outside fitted range','超出拟合范围')
        noinv=m('No stable inverse','斜率为零或过小')
        nofit=m('Need distinct X values','X 不能相同')
        cases=[]
        if a.baseline:
            cases=[
              ('forward', '7 PLUS '+pair+' APPS 2 TIMES 2 DOT 5 PLUS 1 ENTER . .',13,fixture,()),
              ('inverse', '7 PLUS '+pair+' APPS LP 6 MINUS 1 RP SLASH 2 ENTER . .',9.5,fixture,()),
              ('residual_query','7 PLUS '+pair+' F4 F4 UP APPS 2 TIMES 2 DOT 5 PLUS 1 ENTER . .',13,noisy,()),
            ]
        else:
            cases=[
              ('forward','7 PLUS '+pair+' F3 2 DOT 5 F5 ENTER . .',13,fixture,(ok,)),
              ('inverse','7 PLUS '+pair+' F3 F2 6 F5 ENTER . .',9.5,fixture,(ok,)),
              ('residual_query','7 PLUS '+pair+' F4 F4 UP MATH 2 DOT 5 F5 ENTER . .',13,noisy,(ok,)),
              ('outward',pair+' F3 5 F5 ENTER . .',11,fixture,(out,)),
              ('inverse_outward',pair+' F3 F2 1 1 F5 ENTER . .',5,fixture,(out,)),
              ('scientific_query',pair+' F3 2 POW NEG 1 F5 ENTER . .',1.4,fixture,(out,)),
              ('overflow_refused','7 '+pair+' F3 1 POW 9 9 9 F5 F6 APPS ENTER . .',7,fixture,(m('Enter a real number','请输入实数'),)),
              ('underflow_refused','7 '+pair+' F3 1 POW NEG 9 9 9 F5 F6 APPS ENTER . .',7,fixture,(m('Enter a real number','请输入实数'),)),
              ('flat_y_forward',pair+' F3 3 F5 ENTER . .',5,b'L1\t[1,2,3,4]\nL2\t[5,5,5,5]\n',(ok,)),
              ('flat_y_inverse','7 '+pair+' F3 F2 5 F5 F6 APPS ENTER . .',7,b'L1\t[1,2,3,4]\nL2\t[5,5,5,5]\n',(noinv,)),
              ('flat_x_refusal','7 '+pair+' F3 3 F5 F6 APPS ENTER . .',7,b'L1\t[1,1,1,1]\nL2\t[3,5,7,9]\n',(nofit,)),
              ('zero_covariance','7 '+pair+' F3 F2 3 F5 F6 APPS ENTER . .',7,b'L1\t[1,2,3,4]\nL2\t[2,4,4,2]\n',(noinv,)),
              ('noisy_inverse',pair+' F3 F2 6 DOT 8 F5 ENTER . .',2.9,b'L1\t[1,2,3,4]\nL2\t[2.8,5.2,7.2,8.8]\n',(ok,)),
              ('last_result','2 DOT 5 ENTER . . '+pair+' F3 F3 F5 ENTER . .',6,fixture,(ok,)),
              ('copy_to_calc','7 PLUS '+pair+' F3 2 DOT 5 F4 F6 APPS SH RP ENTER . .',13,fixture,(ok,)),
              ('input_clipboard','2 DOT 5 ENTER . . UP SH LP F6 '+pair+' F3 SH RP F5 ENTER . .',6,fixture,(ok,)),
              ('invalid_input','7 '+pair+' F3 NEG F5 F6 APPS ENTER . .',7,fixture,(m('Enter a real number','请输入实数'),)),
              ('repeat','7 PLUS '+pair+' F3 2 DOT 5 F4 F2 6 F4 F1 3 F5 ENTER . .',14,fixture,(ok,)),
              ('large_offset',pair+' F3 '+' '.join('100000000000048')+' F5 ENTER . .',5,b'L1\t[100000000000000,100000000000032,100000000000064,100000000000096]\nL2\t[2,4,6,8]\n',(ok,)),
              ('observed_range_not_fit',pair+' F3 F2 0 F5 ENTER . .',5/12,b'L1\t[1,2,3,4]\nL2\t[0,6,6,8]\n',(out,)),
              ('negative_slope',pair+' F3 F2 6 F5 ENTER . .',2.5,b'L1\t[1,2,3,4]\nL2\t[9,7,5,3]\n',(ok,)),
              ('two_points',pair+' F3 2 F5 ENTER . .',5,b'L1\t[1,3]\nL2\t[3,7]\n',(ok,)),
              ('from_residual',pair+' F4 F4 RIGHT MATH 2 DOT 5 F6 MATH 2 DOT 5 F5 ENTER . .',6,fixture,(ok,)),
            ]
        if a.scratch and not a.baseline:
            seq='7 PLUS SH F5 F1 1 ENTER 3 ENTER 2 ENTER 5 ENTER 3 ENTER 7 ENTER F5 F3 2 DOT 5 F5 ENTER . . HOME F5'
            from lab_archive_gate import BookDisk
            d=BookDisk(volume(lang,bool(lang)).files);data=snapshot(73,fixture);d.files[PRIMARY]=data
            shot=[]
            def watch(c,k,fb):
                if k is not None:shot.append((k,bytes(c.u.mem_read(fb,128*127))))
            keyrun(a.elf,d,seq,settings=True,observe=watch)
            h=hist(d)
            assert h and h[-1][0]=='E' and float(Fraction(h[-1][2]))==13,h
            assert d.files[PRIMARY]==data and d.committed is None
            assert '/labxy1.dat' not in d.files and '/labxy2.dat' not in d.files
            png(a.out.with_name(a.out.stem+f'-scratch-{lang}.png'),[shot[seq.split().index('F3')+3][1]],2,1)
            records[str(lang)+'_scratch_forward']={'keys':sum(k!='.' for k in seq.split())-2,'history':h,'route':seq}
            print('PASS',lang,'scratch_forward',h,flush=True)
        imgs=[]
        if a.scratch_only:cases=[]
        for name,seq,want,data,marks in cases:
            result,frames=run(a.elf,lang,seq,want,data,marks,count=name in ('forward','inverse','residual_query'))
            records[str(lang)+'_'+name]=result
            print('PASS',lang,name,result['keys'],result['instructions'],result['history'],flush=True)
            if not a.baseline and name in ('forward','inverse','outward','flat_y_inverse','flat_x_refusal'):
                i=next(i for i in range(len(frames)-1,-1,-1) if any(ok in t[2] or out in t[2] or noinv in t[2] or nofit in t[2] for t in frames[i]['text']))
                imgs.append(frames[i]['frame'])
            if name=='from_residual':
                mindex=seq.split().index('MATH')
                i=seq.split().index('F6')
                assert frames[mindex-1]['frame']==frames[i]['frame'],'residual cancellation changed cursor/frame'
        if imgs:png(a.out.with_name(a.out.stem+f'-{lang}.png'),imgs,2,3)
    a.out.write_text(json.dumps({'elf':hashlib.sha256(a.elf.read_bytes()).hexdigest(),'results':records},ensure_ascii=False,indent=2))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--baseline',action='store_true');p.add_argument('--scratch',action='store_true');p.add_argument('--scratch-only',action='store_true');main(p.parse_args())
