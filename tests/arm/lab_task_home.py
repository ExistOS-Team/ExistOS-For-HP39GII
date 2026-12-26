"""First-use task home and legacy navigation. Actual linked ARM FIFO / 4bpp commits.

The baseline is the preceding nine-tile Lab (F1 XY, F2 systems).
No saved worksheet is loaded just by displaying the task homepage.
"""
import argparse,hashlib,json,re
from pathlib import Path
import studio_workflow_audit as m
from wrap_feedback import volume
from fatfs import PRIMARY,snapshot
from edition import png
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_R1

FIX=b'L1\t[1,2,3]\nL2\t[3,5,7]\nM1\t[[1,2],[3,4]]\n'
def rendered(f):return '\n'.join(t[2] for t in f['text'])
def check(elf,out,baseline=False):
 results={}
 allchars=set()
 for lang in (0,1):
    t=lambda en,zh:zh if lang else en
    frames_out=[]
    def run(name,seq,marks=(),pairs=(),dirty=False,measure=False,answer=None):
        d=volume(lang,bool(lang));data=snapshot(11,FIX);d.files[PRIMARY]=data
        route=seq.split()+(['HOME'] if dirty else [])
        allocs=[];opens=[];step=[]
        old=m.run
        def wrapper(path,vol,names,**kwargs):
            observe=kwargs.pop('observe')
            if dirty:
                assert names.endswith(' HOME');names=names[:-4]+'F5'
            def obs(c,key,fb):
                if key is None:
                    def malloc(u,*_):allocs.append(u.reg_read(UC_ARM_REG_R0))
                    def fopen(u,*_):
                        opens.append(bytes(u.mem_read(u.reg_read(UC_ARM_REG_R1),32)).split(b'\0')[0].decode(errors='replace'))
                    for n,fn in [('malloc',malloc),('f_open',fopen)]:
                        pc=c.sym[n]&~1;c.u.hook_add(UC_HOOK_CODE,fn,begin=pc,end=pc)
                else:
                    step.append(dict(key=key,malloc=allocs[:],fopen=opens[:]));allocs.clear();opens.clear()
                observe(c,key,fb)
            return old(path,vol,names,observe=obs,**kwargs)
        m.run=wrapper
        try:f=m.hook_run(elf,lang,False,route,d,measure)
        finally:m.run=old
        for i,msg in marks:assert msg in rendered(f[i]),(name,i,msg,rendered(f[i]))
        for i,j in pairs:assert f[i]['frame']==f[j]['frame'],(name,i,j)
        assert d.files[PRIMARY]==data and d.committed is None,(name,'modified slots')
        assert '/labxy1.dat' not in d.files and '/labxy2.dat' not in d.files,(name,'unexpected auto-save')
        h=m.hist(d)
        if answer is None:assert not h,(name,'unexpected calculation')
        else:assert len(h)==1 and h[0][1:3]==['7+5',str(answer)],(name,h)
        if name=='first_home':
            # After normal Calc startup (observer installed), displaying Lab
            # must perform no heap allocation or filesystem open.
            assert not step[1]['malloc'] and not step[1]['fopen'],step
        z=dict(keys=sum(k!='.' for k in seq.split()),route=seq,
               frames=[dict(key=x['key'],pixels=x['pixels'],instr=x['instructions'],text=rendered(x),
                       sha256=hashlib.sha256(x['frame']).hexdigest(),**{k:v for k,v in st.items() if k!='key'})
                       for x,st in zip(f,step)])
        if lang:
            allchars.update(ch for x in f for ch in rendered(x) if ord(ch)>=0x4e00)
        results[str(lang)+'_'+name]=z
        print('PASS',lang,name,flush=True)
        return f

    more=t('Lab   0:Constants','工具  0:常数')
    unit=t('Units','单位')
    book=t('XY worksheet','XY 数据表')
    system=t('System analysis','系统分析')
    task=t('Experimental data','实验数据')
    feedback=t('Feedback model','反馈模型')
    if baseline:
        f=run('first_home','SH F5',((1,more),),measure=True)
        xy=run('xy_f1','SH F5 F1',((2,book),),measure=True)
        sys=run('system_f2','SH F5 F2',((2,system),),measure=True)
        unitf=run('default_enter','SH F5 ENTER',((2,unit),))
        frames_out.extend([f[-1]['frame'],xy[-1]['frame'],sys[-1]['frame'],unitf[-1]['frame']])
    else:
        f=run('first_home','SH F5',((1,task),(1,feedback),(1,t('More','更多'))),measure=True)
        h=run('focus_cycle','SH F5 DOWN DOWN UP UP',((1,task),(2,feedback)),pairs=((2,3),(1,4),(1,5)))
        xy=run('default_enter','SH F5 ENTER F6',((2,book),(3,task)),pairs=((1,3),),measure=True)
        xy2=run('xy_f1','SH F5 F1',((2,book),),measure=True)
        assert xy[2]['frame']==xy2[2]['frame']
        sys=run('system_enter','SH F5 DOWN ENTER F6',((3,system),(4,feedback)),measure=True)
        sys2=run('system_f2','SH F5 F2',((2,system),),measure=True)
        assert sys[3]['frame']==sys2[2]['frame']
        moref=run('more_guide','SH F5 F4 F4 F6 F6',((2,more),(3,t('Key map','按键说明')),(5,task)),pairs=((2,4),(1,5)))
        run('shift_guide','SH F5 DOWN SH VIEWS F6',((4,t('Key map','按键说明')),(5,feedback)),pairs=((2,5),))
        run('cancel_preserves_draft','7 PLUS SH F5 DOWN F4 F4 F6 F6 F6 5 ENTER . .',answer=12)
        run('direct_unit_task_return','SH F5 DOWN 1 F6',((3,unit),(4,feedback)),pairs=((2,4),))
        run('more_unit_return','SH F5 DOWN F4 1 F6 F6',((3,more),(4,unit),(5,more),(6,feedback)),pairs=((3,5),(2,6)))
        run('stats_task_return','SH F5 DOWN F3 . 1 . F6 F6',((4,t('Choose X','选择X')),(8,feedback)),pairs=((2,8),))
        run('stats_more_return','SH F5 F4 RIGHT F3 . 1 . F6 F6',((5,t('Choose X','选择X')),(9,more)),pairs=((3,9),))
        run('list_more_return','SH F5 F4 RIGHT RIGHT RIGHT F5 . F6',((7,'L1'),(8,more)),pairs=((5,8),))
        run('xy_reselects_task','SH F5 DOWN F1 F6',((3,book),(4,task)),pairs=((1,4),))
        run('system_more_return','SH F5 F4 RIGHT F2 F6 F6',((4,system),(5,more),(6,feedback)),pairs=((3,5),))
        run('book_more_return','SH F5 DOWN F4 RIGHT F1 F6 F6',((5,book),(6,more),(7,feedback)),pairs=((4,6),(2,7)))
        run('book_column_return','SH F5 F4 RIGHT F1 1 ENTER 3 ENTER F1 F6 F6 APPS',((4,book),(9,t('Measurements','重复测量')),(10,book),(11,more)),pairs=((3,11),),dirty=True)
        for digit in range(10):
            n=str(digit);a=run('num_'+n,'SH F5 '+n+' .');b=run('more_num_'+n,'SH F5 F4 '+n+' .')
            assert a[-1]['frame']==b[-1]['frame'],(lang,digit,'legacy direct numeric changed')
        frames_out.extend([f[-1]['frame'],h[2]['frame'],xy[2]['frame'],sys[3]['frame'],moref[2]['frame'],moref[3]['frame']])
    png(out.with_name(out.stem+f'-{lang}.png'),frames_out,2,2)
 codepoints=Path(__file__).resolve().parents[2]/'System/graphics/UIFontData.inc'
 supported={int(h,16) for h in re.findall(r'0x([0-9a-fA-F]+)',codepoints.read_text().split('};')[0])}
 assert all(ord(ch) in supported for ch in allchars),sorted(ch for ch in allchars if ord(ch) not in supported)
 out.write_text(json.dumps({'elf_sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),'baseline':baseline,
     'actual_chinese_chars':len(allchars),'results':results},ensure_ascii=False,indent=2))
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--baseline',action='store_true');a=p.parse_args();check(a.elf,a.out,a.baseline)
