"""Compare stored coefficient-grid workflows by actual ARM FIFO/LCD.
No direct UI-state edits, no external hardware. All filesystem operations RAM-only."""
import argparse, json, math, hashlib
from pathlib import Path
from fractions import Fraction
from studio_workflow_audit import hook_run,hist
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from edition import png

OPEN='SH F5 3 F1'
# A=[[2,1,-1],[-3,-1,2],[-2,1,2]], b=[8,-11,-3].
# True (2,3,-1). Change last RHS to -4 -> (3,2,0).
GRID3='F2 2 ENTER 1 ENTER NEG 1 ENTER 8 ENTER NEG 3 ENTER NEG 1 ENTER 2 ENTER NEG 1 1 ENTER NEG 2 ENTER 1 ENTER 2 ENTER NEG 3'
REEDIT=OPEN+' '+GRID3+' F5 F1 NEG 4 F5'
BAD=OPEN+' 0 DOT 0 1 ENTER NEG 1 POW NEG 5 ENTER 1 POW 8 ENTER 1 0 0 ENTER 0 ENTER 1 POW NEG 8 F5'
FRACTION=OPEN+' 3 ENTER 0 ENTER 1 ENTER 0 ENTER 7 ENTER 1 F5'
NEAR=OPEN+' 1 ENTER 1 ENTER 2 ENTER 1 ENTER 1 DOT 0 0 0 0 0 0 0 0 1 ENTER 2 DOT 0 0 0 0 0 0 0 0 1 F5'
RANK=OPEN+' 1 ENTER 1 ENTER 2 ENTER 1 ENTER 1 DOT 0 0 0 0 0 0 0 0 0 0 0 1 ENTER 2 F5'

def execute(elf,lang,keys,want,markers=(),count=False):
    d=volume(lang,bool(lang));data=snapshot(12,b'L1\t[1,2,3]\n')
    d.files[PRIMARY]=data
    frames=hook_run(elf,lang,False,keys.split(),d,count)
    assert d.files[PRIMARY]==data and d.committed is None
    h=hist(d)
    if want is not None:
        assert h and h[-1][0]=='E' and math.isclose(float(Fraction(h[-1][2])),want,rel_tol=1e-10,abs_tol=1e-13),(keys,h)
    else:assert not h,(keys,h)
    texts=['\n'.join(t[2] for t in f['text']) for f in frames]
    alltext='\n'.join(texts)
    for marker in markers:assert marker in alltext,(marker,keys,alltext)
    return {'keys':sum(k!='.' for k in keys.split()),'instructions':sum(f['instructions'] for f in frames),
            'pixels':sum(f['pixels'] for f in frames),'history':h,'route':keys,'text':texts},frames

def main(a):
    res={}
    for lang in (0,1):
        m=lambda en,zh:zh if lang else en
        if a.baseline:
            cases=[
                ('all_components_reedit','7 PLUS '+REEDIT+' RIGHT RIGHT LEFT LEFT F5 ENTER . .',10,(m('Max residual','最大残差'),)),
                ('wrongly_accepted',BAD+' F5 ENTER . .',0,(m('Max residual','最大残差'),)),
            ]
        else:
            cases=[
                ('all_components_reedit','7 PLUS '+REEDIT+' F5 ENTER . .',10,(m('Linear solution (14 digits)','线性方程解 14位'),)),
                ('full_reedit_check','7 PLUS '+REEDIT+' F3 DOWN DOWN F6 F5 ENTER . .',10,(m('Check shown values','代入显示值'),m('Small residual is not accuracy','残差小不代表解精度'))),
                ('bad_row_rejected','7 '+BAD+' F5 F4 F3 DOWN F6 APPS ENTER . .',7,(m('Check failed; edit or use CAS','残差过大，请用 CAS'),m('|r| / scale','相对差'))),
                ('rounded_values','7 PLUS '+FRACTION+' F3 DOWN F6 RIGHT F5 ENTER . .',7+1/7,(m('Check shown values','代入显示值'),)),
                ('small_residual_not_condition',NEAR+' F3 DOWN F6 F5 ENTER . .',1,(m('Small residual is not accuracy','残差小不代表解精度'),)),
                ('rank_rejected','7 '+RANK+' APPS ENTER . .',7,(m('Singular or too close','矩阵奇异或近似奇异'),)),
                ('four_components_zero_scale',OPEN+' F2 F2 F5 F3 DOWN DOWN DOWN F6 LEFT F5 ENTER . .',0,('n/a (0/0)',m('Both sides are zero','等式两边均为零'))),
                ('scalar_copy_preserved','7 PLUS '+OPEN+' F5 RIGHT F4 APPS SH RP ENTER . .',8,()),
            ]
        images=[]
        for name,route,want,markers in cases:
            result,frames=execute(a.elf,lang,route,want,markers,count=name=='all_components_reedit')
            res[str(lang)+'_'+name]=result
            texts=result['text']
            if name=='all_components_reedit':
                solve=[i for i,k in enumerate(route.split()) if k=='F5'][-2]
                if a.baseline:
                    for offset,v in ((0,'3'),(1,'2'),(2,'0')):
                        assert v in texts[solve+offset].splitlines(),(name,offset,texts[solve+offset])
                    images += [frames[solve+i]['frame'] for i in range(3)]
                else:
                    assert all(v in texts[solve].splitlines() for v in ('3','2','0')),texts[solve]
                    images.append(frames[solve]['frame'])
            elif name=='full_reedit_check':
                idx=route.split().index('F3')
                for i,v in enumerate(('8','-11','-4')):
                    assert texts[idx+i].splitlines().count(v)>=2,(i,v,texts[idx+i])
                    images.append(frames[idx+i]['frame'])
                assert frames[idx-1]['frame']==frames[idx+3]['frame'],'review exit did not restore answer focus/frame'
            elif name=='bad_row_rejected':
                idx=route.split().index('F3')+1
                assert '1e-08' in texts[idx] or '1e-8' in texts[idx],texts[idx]
                assert '1' in texts[idx].splitlines(),texts[idx]
                images.append(frames[idx]['frame'])
            elif name=='rounded_values':
                idx=route.split().index('F3')
                # 3 * 0.33333333333333 - 1 must not be shown as zero.
                vals=texts[idx].splitlines()
                assert any('e-14' in v for v in vals),vals
                images.append(frames[idx]['frame'])
            elif name=='four_components_zero_scale':
                idx=route.split().index('F3')+3
                images.append(frames[idx]['frame'])
            print('PASS',lang,name,result['keys'],result['instructions'],result['history'],flush=True)
        png(a.out.with_name(a.out.stem+f'-{lang}.png'),images,2,3)
    a.out.write_text(json.dumps({'elf':hashlib.sha256(a.elf.read_bytes()).hexdigest(),'results':res},ensure_ascii=False,indent=2))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--baseline',action='store_true');main(p.parse_args())
