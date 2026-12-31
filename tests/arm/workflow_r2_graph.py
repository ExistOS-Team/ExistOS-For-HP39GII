#!/usr/bin/env python3
"""Workflow R2 graph copy, native NUM controls and frame-local trace timing.

Run with the Workflow R1 released QA harness, an equivalent baseline and the
candidate's actual ARM926 System ELFs. Use only model FAT files and LCD damage.
No board, user disk, hardware timing or physical NAND is involved.
"""
import argparse
import ast
import hashlib
import json
from pathlib import Path
import struct
import sys

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('r1_harness', type=Path)
p.add_argument('baseline', type=Path)
p.add_argument('candidate', type=Path)
p.add_argument('out', type=Path)
p.add_argument('--lang', type=int, choices=(0, 1), action='append')
p.add_argument('--only', choices=('values', 'trace', 'navigation'))
p.add_argument('--trace-experiment', action='store_true')
args = p.parse_args()
r1 = args.r1_harness.resolve()
work = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(r1 / d) for d in
                ('qa-workflow', 'data-qa', 'qa-sheet', 'qa-r9', 'qa-v6', 'qa-v7', 'qa/r4-core', 'qa/r4-data')]
sys.path[:0] = [str(work / 'tests/arm'), str(work / 'tools')]
sys.path.append(str(r1.parent / 'ExistOS-For-HP39GII/build/arm-sim'))

from fatfs import snapshot
from fit_selection_arm import history
from shutdown_autosave import KEYS
from workflow_harness import arm, machine, all_utf8
from unicorn import UC_HOOK_CODE, UC_QUERY_TIMEOUT
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP

KEYS.setdefault('VARS', 24)

def sha(raw):
    return hashlib.sha256(raw).hexdigest()

def book(rows):
    f = float('nan')
    payload = b'LDT\2' + struct.pack('<HBBBB4d', len(rows), 0, 1, 0, 0, f, f, f, f)
    payload += b''.join(struct.pack('<4d', x, y, f, f) for x, y in rows)
    return {'/labdata1.dat': snapshot(1, payload)}

class Replay:
    def __init__(self, elf, lang, output, files, *, metered=False):
        self.m = m = machine(elf, lang, files)
        self.out = output
        self.utf = all_utf8(m)
        self.panel = bytearray(m.u.mem_read(m.fb, 128*127))
        self.steps = {}
        self.frames = {}
        self.current = [0, 0, 0, 0]
        self.cells = []
        self.metered = metered
        def damage(u, *_):
            x0, y0, x1 = (u.reg_read(r) for r in (UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3))
            y1 = m.c.read32(u.reg_read(UC_ARM_REG_SP))
            assert 0 <= x0 <= x1 < 256 and 0 <= y0 <= y1 < 127
            raw = u.mem_read(m.fb, 128*127)
            a, b = x0//2, x1//2
            for y in range(y0, y1+1):
                i, j = y*128+a, y*128+b
                left, right = self.panel[i], self.panel[j]
                self.panel[i:j+1] = raw[i:j+1]
                if x0 & 1:
                    self.panel[i] = (left & 0xf0) | (self.panel[i] & 0x0f)
                if not x1 & 1:
                    self.panel[j] = (right & 0x0f) | (self.panel[j] & 0xf0)
            self.current[2] += (x1-x0+1)*(y1-y0+1)
            self.current[3] += 1
        def point(*_):
            self.current[1] += 1
        def ink(u, *_):
            x, y, width = (u.reg_read(r) for r in (UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3))
            if x not in (88, 171) or y not in (32, 48, 64, 80, 96) or width not in (77, 80):
                return
            ptr = m.c.read32(u.reg_read(UC_ARM_REG_SP)+12)
            if ptr:
                s = bytes(u.mem_read(ptr, 32)).split(b'\0', 1)[0].decode('ascii')
                self.cells.append((int(x), int(y), int(width), s))
        def hook(symbol, fn):
            a=m.sym[symbol]&~1
            m.u.hook_add(UC_HOOK_CODE, fn, begin=a, end=a)
        hook('ll_disp_put_area_4bpp', damage)
        hook('_ZN13calc_internal16objectTracePointEPKNS_9CalcStateEjRN5track5PointERd', point)
        hook('_ZN10UI_Display17draw_text_clippedEiiihhsPKc', ink)
        if metered:
            def count(*_):
                self.current[0] += 1
            self.counter = count
        m.u.ctl_flush_tb()
    def step(self, name, keys, *, force=False, measure=False):
        m=self.m
        self.current[:] = [0, 0, 0, 0]
        self.utf.clear()
        m.all_seen_texts.clear()
        self.cells.clear()
        if measure:
            assert self.metered
            hook = m.u.hook_add(UC_HOOK_CODE, self.counter)
            m.u.ctl_flush_tb()
        arm.send(m, keys)
        if measure:
            m.u.hook_del(hook)
            m.u.ctl_flush_tb()
        assert m.stop_reason=='tick' and not m.u.query(UC_QUERY_TIMEOUT), (name, keys, m.stop_reason)
        raw=bytes(m.u.mem_read(m.fb,128*127))
        assert raw==self.panel, (name,'submitted LCD regions do not reconstruct framebuffer')
        count,points,pixels,windows=self.current
        if force:
            self.utf.clear()
            self.cells.clear()
            drawn=m.screen_texts()
            reference=bytes(m.u.mem_read(m.fb,128*127))
            assert raw[14*128:]==reference[14*128:], (name,'body mismatch after forced repaint')
        else:
            drawn=m.all_seen_texts
        texts=list(dict.fromkeys([*drawn,*self.utf]))
        self.frames[name]=raw
        self.steps[name]=dict(keys=keys,key_count=len([k for k in keys.split() if k!='.']),
                text=texts,cells=self.cells.copy(),frame=sha(raw),system_arm=count,
                point_calls=points,lcd_pixels_requested=pixels,lcd_windows=windows)
        if force:
            self.out.mkdir(parents=True,exist_ok=True)
            (self.out/(name+'.4bpp')).write_bytes(raw)
            arm.r9.save_raw_png(raw,self.out/(name+'.png'),2)
        return self.steps[name]

tail='HOME SH RP ENTER APPS'

def check_values(path, lang, old, out):
    r={}
    initial=book(((1e14+1,1e14+2),(1e14+12,1e14+14),(1e14+21,1e14+24)))
    high=Replay(path,lang,out/'high',initial)
    high.step('table','4 PLOT NUM',force=True)
    high.step('copy','F5',force=True)
    high.step('consume',tail,force=True)
    expr=history(high.m.volume.files)[-1].split('\t')
    assert expr[0]=='E',expr
    pair=ast.literal_eval(expr[1])
    if old: assert pair==[1e14,1e14],expr
    else: assert pair==[1e14+1,1e14+2],expr
    high.step('difference','1 SH ENTER SH 5 1 SH 6 MINUS SH ENTER SH 5 0 SH 6 ENTER APPS',force=True)
    diff=history(high.m.volume.files)[-1].split('\t')
    assert diff[0]=='E' and diff[1]=='ans[1]-ans[0]' and float(diff[2])==(0 if old else 1),diff
    assert high.m.volume.files['/labdata1.dat']==initial['/labdata1.dat']
    r['high']=dict(pair=pair,difference=float(diff[2]),stages=high.steps)

    initial=book(((1.23456789e-100,2.34567891e-101),(2.34567891e-100,3.45678912e-101),
                  (3.45678912e-100,4.56789123e-101)))
    tiny=Replay(path,lang,out/'tiny',initial)
    a=tiny.step('table','4 PLOT NUM',force=True)
    values=[(w,text) for x,y,w,text in a['cells'] if 'e-' in text]
    assert len(values)==6,(a['cells'],a['text'])
    assert any(len(s)>w//6 for w,s in values)==old,values
    assert [int(s.rsplit('e',1)[-1]) for _,s in values]==[-100,-101]*3,values
    tiny.step('consume','F5 '+tail)
    p=ast.literal_eval(history(tiny.m.volume.files)[-1].split('\t')[1])
    assert p==[1.23456789e-100,2.34567891e-101],p
    r['tiny']=dict(stages=tiny.steps,pair=p)

    n=1e14+1
    initial=book(((n,n+1/64),(n+2,n+3),(n+3,n+4)))
    close=Replay(path,lang,out/'close',initial)
    close.step('saved-clipboard','1 2 3 SH LP ON APPS 4 PLOT NUM',force=True)
    b=close.step('try-copy','F5',force=True)
    assert any(('精度不足' if lang else 'Calc loses detail') in t for t in b['text'])==(not old),b
    close.step('consume',tail)
    expr=history(close.m.volume.files)[-1].split('\t')
    assert ast.literal_eval(expr[1])==([1e14,1e14] if old else 23),expr
    assert close.m.volume.files['/labdata1.dat']==initial['/labdata1.dat']
    r['refusal']=dict(stages=close.steps,result=expr)
    return r

def navigation(path, lang, old, out):
    a=Replay(path,lang,out/'parameter-back',{})
    draft='1 ALPHA VARS ALPHA ALPHA TIMES X'
    launch='PLOT MATH 7 0 DOT 1 2 3 ENTER MATH 8'
    seed=draft+' '+launch
    a.step('tune',seed,force=True)
    assert 'a=1' in ' '.join(a.steps['tune']['text']),a.steps['tune']
    a.step('table','F3 DOWN',force=True)
    assert 'dx=' in ' '.join(a.steps['table']['text']),a.steps['table']
    a.step('tune-back','F6',force=True)
    assert 'x=0.123' in ' '.join(a.steps['tune-back']['text']),a.steps['tune-back']
    a.step('plot-back','F6',force=True)
    back=a.step('calc-back','F6',force=True)
    assert ('F<>D' in back['text'])!=old,back

    b=Replay(path,lang,out/'parameter-copy',{})
    b.step('draft',draft,force=True)
    b.step('table',launch+' F3',force=True)
    b.step('shift-f5','SH F5',force=True)
    assert ('dx=' in ' '.join(b.steps['shift-f5']['text']))!=old,b.steps
    if not old:
        b.step('preserved-draft','F6 F6 HOME',force=True)
        assert b.frames['draft'][93*128:111*128]==b.frames['preserved-draft'][93*128:111*128],b.steps
        b.step('consume','ON SH RP ENTER APPS',force=True)
        row=history(b.m.volume.files)[-1].split('\t')
        vals=ast.literal_eval(row[1])
        assert len(vals)==6 and all(abs(v-(i*.5+.123))<1e-15 for i,v in enumerate(vals)),row

    c=Replay(path,lang,out/'parameter-range',{})
    c.step('table',seed+' F3 F2 F2 F2 F2',force=True)
    rejected=c.step('commit-outside','ENTER',force=True)
    has_notice=any(('参数视窗固定' if lang else 'Parameter view is fixed') in t for t in rejected['text'])
    assert has_notice!=old,rejected
    if not old:
        c.step('return-then-continue','F6 F3 DOWN ENTER',force=True)
        assert 'x=0.623' in ' '.join(c.steps['return-then-continue']['text']),c.steps
        c.step('keep','F5 F6',force=True)
        assert 'F<>D' in c.steps['keep']['text']
    return dict(back=a.steps,copy=b.steps,range=c.steps)

def trace_control(path, lang, out):
    seqs=[
      ('param','1 SYMB F1 3 PLOT',
       [('movement','RIGHT RIGHT RIGHT LEFT'),('zoom','PLUS RIGHT LEFT MINUS'),
        ('pan','F1 RIGHT LEFT F1'),('return','NUM F6 RIGHT')],{}),
      ('data','4 PLOT',
       [('movement','RIGHT RIGHT RIGHT LEFT'),('zoom','PLUS RIGHT LEFT MINUS'),
        ('layers','F2 F6 RIGHT'),('return','NUM F6 RIGHT')],
       book([(float(i),float(i)*1.5+(i%2)*3.) for i in range(32)])),
      ('implicit','1 SYMB F1 1 X PLOT SYMB F1 1 X X2 PLOT SYMB F1 1 0 PLOT '
                  'SYMB F1 1 1 PLOT SYMB F1 2 PLOT SH PLOT F1 0 DOT 9 5 DOWN F1 1 0 F5',
       [('movement','RIGHT RIGHT RIGHT LEFT'),('zoom','PLUS RIGHT LEFT MINUS'),
        ('layers','UP DOWN RIGHT'),('return','NUM F6 RIGHT')],{}),
      ('pole','1 1 SLASH X PLOT MATH 7 0 ENTER',
       [('movement','RIGHT RIGHT LEFT LEFT'),('zoom','PLUS MINUS'),
        ('return','NUM F6 RIGHT')],{}),
      ('native','1 X X2 PLOT MATH 7 0 DOT 1 2 3 ENTER',
       [('movement','RIGHT RIGHT RIGHT LEFT'),('zoom','PLUS RIGHT LEFT MINUS'),
        ('layers','F2 F6 RIGHT'),('return','NUM F6 RIGHT')],{}),
    ]
    results={};frame_groups={}
    for name, keys, stages, files in seqs:
        s=Replay(path,lang,out/name,files,metered=True)
        s.step('start',keys)
        for step,route in stages:
            for i,key in enumerate(route.split()):
                # Uninstrumented geometry changes can run expensive
                # worker jobs under the simulator's host watchdog. Keep
                # the exact instructions scoped to settled cursor keys.
                try:
                    s.step(f'{step}-{i}',key,measure=step=='movement')
                except TimeoutError as e:
                    raise TimeoutError((lang, name, step, key)) from e
        s.step('repaint-check','.',force=True)
        results[name]=s.steps
        frame_groups[name]=s.frames
    return results,frame_groups

result={'baseline_elf':sha(args.baseline.read_bytes()),'candidate_elf':sha(args.candidate.read_bytes()),'language':{}}
for lang in args.lang or (0,1):
    detail={};result['language'][lang]=detail
    if args.only in (None,'values'):
        for elf,old in ((args.baseline,True),(args.candidate,False)):
            phase='r1' if old else 'r2'
            detail[phase]=check_values(elf,lang,old,args.out/f'{lang}-{phase}/values')
        print(lang,'PASS 1e14 difference, pre-flight refusal, exponent fit; true keys',flush=True)
    if args.only in (None,'navigation'):
        for elf,old in ((args.baseline,True),(args.candidate,False)):
            phase='r1' if old else 'r2'
            detail['nav_'+phase]=navigation(elf,lang,old,args.out/f'{lang}-{phase}/navigation')
        print(lang,'PASS parameter return, shifted copy, and off-window refusal',flush=True)
    if args.only in (None,'trace'):
        old, before=trace_control(args.baseline,lang,args.out/f'{lang}-r1/trace')
        new, after=trace_control(args.candidate,lang,args.out/f'{lang}-r2/trace')
        assert before==after,'native grayscale frame regression on unchanged controls'
        for n in old:
            reduce=[]
            for s in old[n]:
                a,b=old[n][s],new[n][s]
                assert a['lcd_windows']==b['lcd_windows'] and a['lcd_pixels_requested']==b['lcd_pixels_requested'], (n,s,a,b)
                if s.startswith('movement-'):
                    reduce.append((s,a['system_arm'],b['system_arm'],a['point_calls'],b['point_calls']))
            counts=[sum(c[i] for c in reduce) for i in range(1,5)]
            if n in ('param','data','implicit') and args.trace_experiment:
                assert counts[2]==counts[3]*2 and counts[3]>0 and counts[0]>counts[1],(n, reduce)
            print(lang,n,counts,reduce,flush=True)
        detail['trace']={'r1':old,'r2':new}
    args.out.mkdir(parents=True,exist_ok=True)
    (args.out/'report.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
