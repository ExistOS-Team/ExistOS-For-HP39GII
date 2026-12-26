"""Actual ARM FIFO, submitted-pixel verification + history, no injected data/state.

Use baseline with --baseline and trial/release with no flag. Candidate HOME,
F5 confirmation exits the Calc session; final key omitted from frame observer
by original keypad harness (counted as teardown, not task).
"""
import argparse,ast,hashlib,json,math
from pathlib import Path
from fractions import Fraction
import studio_workflow_audit as m
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from edition import png

X='SH F5 F1 '
PAIR='1 ENTER 3 ENTER 2 ENTER 5 ENTER 3 ENTER 9 ENTER 4 ENTER 9 ENTER '
BASELINE='SH 7 . ENTER 1 ENTER 2 ENTER 3 ENTER 4 F5 . RIGHT ENTER 3 ENTER 5 ENTER 9 ENTER 9 F5 . LEFT NUM . 2 . F4 F4 UP F6 RIGHT ENTER . DOWN DOWN SH BS 7 F5 . LEFT NUM . 2 . F4 F4 F3 ENTER ENTER . .'
CANDIDATE=X+PAIR+'F5 F4 F4 UP F5 7 F5 F4 F4 F3 ENTER ENTER . .'
FIXTURE=b'L9\t[42,43]\nM1\t[[1,2],[3,4]]\n'

def run(elf,lang,name,seq,expect=None,marks=(),baseline=False,count=False,source=FIXTURE):
    disk=volume(lang,bool(lang));orig_data=snapshot(17,source)
    disk.files[PRIMARY]=orig_data
    route=seq.split()
    orig_run=m.run
    if not baseline:
        # Old hook_run appends HOME. The worksheet requires actual user
        # confirmation; send the confirmation last instead and preserve all
        # preceding observed keys. It runs through unmodified firmware gate.
        route+=['HOME']
        def wrapper(path,vol,names,**kwargs):
            assert names.endswith(' HOME')
            return orig_run(path,vol,names[:-4]+'F5',**kwargs)
        m.run=wrapper
    try: frames=m.hook_run(elf,lang,False,route,disk,count,force_idle=name=='partial_cell')
    finally: m.run=orig_run
    cards=m.hist(disk)
    if expect is not None:
        assert cards and cards[-1][0]=='E',(name,cards)
        if isinstance(expect,list):
            assert ast.literal_eval(cards[-1][2])==expect,(name,cards)
        else:
            assert math.isclose(float(Fraction(cards[-1][2])),expect,rel_tol=1e-10),(name,cards,expect)
    else: assert not cards,(name,cards)
    if baseline:
        assert disk.committed==b'L1\t[1,2,3,4]\nL2\t[3,5,7,9]\nL9\t[42,43]\nM1\t[[1,2],[3,4]]\n' or set(disk.committed.splitlines())=={b'L1\t[1,2,3,4]',b'L2\t[3,5,7,9]',b'L9\t[42,43]',b'M1\t[[1,2],[3,4]]'},disk.committed
    else:
        assert disk.files[PRIMARY]==orig_data and disk.committed is None,(name,'unexpected storage commit')
        assert '/labxy1.dat' not in disk.files and '/labxy2.dat' not in disk.files,(name,'unexpected archive write')
    texts=['\n'.join(t[2] for t in f['text']) for f in frames]
    alltext='\n'.join(texts)
    for label in marks: assert label in alltext,(name,label,alltext)
    if not baseline: assert 'Leave Calc?' in alltext if not lang else '退出计算' in alltext,(name,texts[-1])
    if name=='correction':
        up=route.index('UP')
        assert '#3 X=3 e=1.4' in texts[up],texts[up]
        assert frames[up]['pixels']<frames[up-1]['pixels'],[frames[i]['pixels'] for i in (up-1,up)]
    if name=='partial_cell':
        i=route.index('2')
        assert route[i+1]=='.'
        assert frames[i]['frame']==frames[i+1]['frame'],('partial/full frame mismatch',i)
        assert frames[i]['pixels']<frames[i+1]['pixels'],('not partial',frames[i]['pixels'],frames[i+1]['pixels'])
    if name=='long_field':
        assert any('12345678901234..' in z for z in texts),('missing ellipsis',alltext)
        assert any('12345678901234567' in z for z in texts),('missing full tail',alltext)
    # Task metrics exclude exiting the app (one old key vs two new keys).
    taskframes=frames[:len(seq.split())]
    result={'route':seq,'physical_keys':sum(k!='.' for k in seq.split()),
            'instructions':sum(f['instructions'] for f in taskframes),'lcd_pixels':sum(f['pixels'] for f in taskframes),
            'history':cards,'slots_changed':disk.committed is not None,'text':alltext,
            'per_key':[{'key':k,'pixels':f['pixels'],'instructions':f['instructions'],'text':t,'frame_sha':hashlib.sha256(f['frame']).hexdigest()} for k,f,t in zip(route,frames,texts)]}
    print('PASS',lang,name,result['physical_keys'],result['instructions'],cards,flush=True)
    return result,frames

def main(a):
    result={}
    for lang in (0,1):
        t=lambda en,zh:zh if lang else en
        correctionmarks=(t('All residuals zero','残差全为零'), '#3 X=3 e=1.4')
        cases=[('correction',BASELINE if a.baseline else CANDIDATE,2,correctionmarks)]
        if not a.baseline:
            cases += [
                ('predict_draft','7 PLUS '+X+PAIR+'F5 F4 F4 UP F5 7 F5 F3 2 DOT 5 F5 ENTER . .',13,(t('In fitted range','拟合范围内'),)),
                ('copy_x',X+PAIR+'F3 APPS SH RP ENTER . .',[1,2,3,4],(t('Copied column','已复制本列'),)),
                ('copy_y',X+PAIR+'F4 APPS SH RP ENTER . .',[3,5,9,9],(t('Copied column','已复制本列'),)),
                ('incomplete_keeps','7 '+X+'1 ENTER F5 APPS ENTER . .',7,(t('Need complete, finite X and Y','请填完整有效的 X 和 Y'),)),
                ('overflow_refused','7 '+X+'1 POW 9 9 9 ENTER APPS ENTER . .',7,(t('Check number','请检查数值'),)),
                ('delete_cancel',X+'1 ENTER 3 ENTER 2 ENTER 5 ENTER UP F2 F6 F3 APPS SH RP ENTER . .',[1,2],(t('Delete this pair?','删除本行'),)),
                ('delete_confirm',X+'1 ENTER 3 ENTER 2 ENTER 5 ENTER UP F2 F5 F3 APPS SH RP ENTER . .',[1],(t('Delete this pair?','删除本行'),)),
                ('session_resume',X+PAIR+'APPS SH F5 F1 F5 F4 F4 UP APPS',None,('#3 X=3 e=1.4',)),
                ('leave_cancel',X+PAIR+'APPS HOME F6 SH F5 F1 F5 F4 F4 UP APPS',None,('#3 X=3 e=1.4',)),
                ('capacity',X+' '.join(' '.join(str(i))+' ENTER '+' '.join(str(i+1))+' ENTER' for i in range(1,25))+' 9 F5 F4 F4 F3 ENTER ENTER . .',1,(t('All residuals zero','残差全为零'),'n=24',t('24 rows full; use arrows to edit','已满24行，用方向键修改'))),
                ('capacity_explicit_edit',X+' '.join(' '.join(str(i))+' ENTER '+' '.join(str(i+1))+' ENTER' for i in range(1,25))+' 9 LEFT RIGHT 8 ENTER F4 APPS SH RP ENTER . .',list(range(2,25))+[8],(t('24 rows full; use arrows to edit','已满24行，用方向键修改'),)),
                ('long_field',X+' '.join('12345678901234567')+' APPS',None,('12345678901234..','12345678901234567')),
                ('partial_cell',X+'1 2 . APPS',None,()),
            ]
        imgs=[]
        for name,seq,expect,marks in cases:
            if a.only and name not in a.only: continue
            res,frames=run(a.elf,lang,name,seq,expect,marks,a.baseline,name=='correction')
            result[f'{lang}_{name}']=res
            if name=='correction':
                imgs.extend(frames[i]['frame'] for i,f in enumerate(frames) if f['key'] in ('UP','F4','F5') and i>15)
            elif name in ('incomplete_keeps','overflow_refused','delete_cancel','capacity','predict_draft','long_field'):
                for mark in marks[:1]:
                    idx=next(i for i,f in enumerate(frames) if any(mark in tt[2] for tt in f['text']))
                    imgs.append(frames[idx]['frame'])
        if imgs:png(a.out.with_name(a.out.stem+f'-{lang}.png'),imgs,2,3)
    a.out.write_text(json.dumps({'elf_sha256':hashlib.sha256(a.elf.read_bytes()).hexdigest(),'baseline':a.baseline,'results':result},ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--baseline',action='store_true');p.add_argument('--only',nargs='*');main(p.parse_args())
