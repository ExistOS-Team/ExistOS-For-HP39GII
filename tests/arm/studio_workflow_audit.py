#!/usr/bin/env python3
"""Fixed representative student/engineering tasks through actual linked ARM UI.
Baseline and candidate routes may differ but targets, fixtures and checks do not.
Measure ARM instructions and committed LCD pixels, never represent as real time.
"""
import argparse,math,json,re,hashlib,ast
from pathlib import Path
from fractions import Fraction
from collections import Counter
from keypad import run,KEYS,ENGINE,TEXT,word
from wrap_feedback import volume
from edition import png
from fatfs import PRIMARY,snapshot
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_SP,UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2
KEYS.update(COMMA=48,POW=49,ALPHA=56,VAR=24,VARS=24,ABC=26)
DATA=b'L1\t[1,2,3]\nL2\t[4,5,6]\nM1\t[[1,2],[3,4]]\nM2\t[[2,-1],[0,1]]\n'
MEASURE_L1=b'L1\t[1,2,3,4]\n'
MAN='1 ENTER 2 ENTER 3 ENTER 4 ENTER '
DRAFT='7 SH F5 '
# Label / workbench area / R4 root route / expected answer / initial fixture.
# @ marks the frame immediately after the previous real key, before transfer.
# entry=lab -> both desktop and Calc Lab; calc=ordinary Calc workflow.
CASES=[
 ('unit_speed','1 Units','lab','1 F2 F2 F2 1 0 @ F5 ENTER . .',36,None),
 ('constant_convert','0 Constants','lab','0 MATH @ F5 ENTER . .',299792458*3.6,None),
 ('bit_xor','9 Bits','lab','9 F4 F6 F4 F6 F3 F3 1 ENTER @ F5 ENTER . .',254,None),
 ('matrix_det','5 Matrices','lab','5 . MATH @ F5 . .',-2,DATA),
 ('list_dot','4 Lists','lab','4 . MATH @ F5 . .',32,DATA),
 ('logic_truth','6 Engineering/digital','lab','6 5 DOWN DOWN DOWN @ F5 ENTER . .',1,None),
 ('rc_bode','6 Engineering/RC','lab','6 3 MATH '+'UP '*5+'@ F5 ENTER . .',-10*math.log10(2),None),
 ('step_import','6 Engineering/response','lab','6 4 F2 MATH '+'UP '*5+'@ F5 ENTER . .',1-math.exp(-2)*(math.cos(2*math.sqrt(3))+math.sin(2*math.sqrt(3))/math.sqrt(3)),None),
 ('system_pm','6 Engineering/system','lab','6 1 2 F5 7 @ F5 ENTER . .',120,None),
 ('rc_sizing','6 Engineering/design','lab','6 2 2 DOWN 1 0 0 F3 @ F5 ENTER . .',.82,None),
 ('quadratic_root','3 Equations','lab','3 F5 RIGHT @ F5 ENTER . .',3,None),
 ('linear_system','3 Equations','lab','3 F1 F5 @ F5 ENTER . .',2,None),
 ('normal_interval','7 Probability','lab','7 F2 F2 NEG 1 ENTER 1 F5 F3 F3 @ F5 ENTER . .',math.erf(1/math.sqrt(2)),None),
 ('complex_modulus','8 Complex','lab','8 F5 LEFT LEFT @ F5 ENTER . .',5,None),
 ('measure_combined','2 Measurement','lab','2 '+MAN+'F3 0 DOT 5 F5 '+'DOWN '*4+'@ F5 ENTER . .',math.hypot(math.sqrt(5/3)/2,.5),None),
 ('data_existing_mean','4 Lists/statistics','lab','4 . NUM . @ SH LP APPS SH RP ENTER . .',2.5,MEASURE_L1),
 ('keys_cancel_draft','SHIFT VIEWS Key guide','calc','7 SH F5 SH VIEWS RIGHT RIGHT @ F6 F6 ENTER . .',7,None),
 ('square_fit','Learning/functions→fit','calc','SYMB X X2 ENTER . . NUM . F3 VIEWS @ F2 ENTER . .','fit',None),
 ('path_length','Learning/parametric','calc','SYMB SYMB F5 F4 @ F5 APPS SH RP ENTER . .',2*math.pi,None),
]
def unpack_route(route):
    seq=route.split();idx=seq.index('@')-1;seq.remove('@');return seq,idx
def hashb(b):return hashlib.sha256(b).hexdigest()
def near(actual,expected):
    try: x=float(Fraction(actual))
    except Exception:x=float(actual)
    return math.isclose(x,expected,rel_tol=2e-7,abs_tol=2e-9)
def hist(d):
    b=d.files.get('/calc_history.bak',d.files.get('/calc_history.txt',b'')).decode()
    return [x.split('\t') for x in b.splitlines() if x.startswith(('E\t','A\t','!\t'))]
def verify_fit(elf,expr):
    from calc import Calc
    c=Calc(elf)
    for x,want in [(0,-5/6),(2,25/6)]:
        assert near(c.evaluate(f'subst({expr},x,{x})'),want),(expr,x)
def hook_run(elf,lang,direct,seq,disk,count=True,force_idle=False):
    frames=[];drawn=[];pixels=work=0;panel=bytearray(128*127)
    def watch(c,key,fb):
        nonlocal pixels,work
        u=c.u
        if key is not None:
            frame=bytes(u.mem_read(fb,128*127))
            assert panel==frame,(key,len(frames),'LCD commit missing pixels')
            frames.append(dict(key=key,frame=frame,pixels=pixels,instructions=work,text=list(drawn)))
            pixels=work=0;drawn.clear()
            if force_idle and len(frames)<len(seq) and seq[len(frames)]=='.':u.mem_write(c.sym['UIForceRefresh'],b'\1')
            return
        def transfer(uc,pc,size,opaque):
            nonlocal pixels
            buf,x0,y0,x1=[uc.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
            y1=c.read32(uc.reg_read(UC_ARM_REG_SP));assert buf==fb and 0<=x0<=x1<256 and 0<=y0<=y1<127
            pixels+=(x1-x0+1)*(y1-y0+1);src=uc.mem_read(fb,len(panel))
            for y in range(y0,y1+1):
                start=y*128+(x0>>1);stop=y*128+(x1>>1)+1
                if x0&1:panel[start]=(panel[start]&240)|(src[start]&15);start+=1
                if not x1&1:stop-=1;panel[stop]=(panel[stop]&15)|(src[stop]&240)
                panel[start:stop]=src[start:stop]
        callback=ENGINE+0x7f00
        u.mem_write(callback,bytes.fromhex('1eff2fe1'));u.mem_write(TEXT+56,word(callback))
        u.hook_add(UC_HOOK_CODE,transfer,begin=callback,end=callback)
        def ins(*_):
            nonlocal work
            work+=1
        if count:u.hook_add(UC_HOOK_CODE,ins)
        for name,off in (('_ZN10UI_Display13draw_text_rawEiihhsPKc',8),('_ZN10UI_Display18draw_text_centeredEiiihhsPKc',12),('_ZN10UI_Display17draw_text_clippedEiiihhsPKc',12),('_ZN10UI_Display9draw_utf8EiiihhsPKcbPFPKhmEb',12)):
            if name not in c.sym:continue  # English-only older builds omit UTF-8 drawing.
            pc=c.sym[name]&~1
            def call(uc,*_,offset=off):
                ptr=c.read32(uc.reg_read(UC_ARM_REG_SP)+offset)
                if ptr:drawn.append([uc.reg_read(UC_ARM_REG_R1),uc.reg_read(UC_ARM_REG_R2),bytes(uc.mem_read(ptr,96)).split(b'\0')[0].decode('utf-8','replace').lstrip('\x1f')])
            u.hook_add(UC_HOOK_CODE,call,begin=pc,end=pc)
    run(elf,disk,' '.join(seq)+' HOME',settings=True,desk=direct,observe=watch)
    assert [f['key'] for f in frames]==seq,(seq,frames)
    return frames
def check(elf,lang,prefix,only=None,overrides=None,count=True):
    images=[];results={}; overrides=overrides or {}
    for i,(name,area,entry,route,expected,fixture) in enumerate(CASES):
        if only and name not in only:continue
        direct=(entry=='lab' and bool((i+lang)&1))
        route=overrides.get(name,route)
        seq,shot=unpack_route(route)
        if entry=='lab' and not direct:seq=['SH','F5']+seq;shot+=2
        d=volume(lang,bool(lang))
        if fixture is not None:d.files[PRIMARY]=snapshot(73,fixture)
        print('BEGIN',name,lang,'desktop' if direct else 'Calc',' '.join(seq),flush=True)
        frames=hook_run(elf,lang,direct,seq,d,count)
        h=hist(d);assert len(h)==1 and h[0][0]=='E',(name,lang,h)
        expr,answer=h[0][1:3]
        if expected=='fit':verify_fit(elf,expr);verify_fit(elf,answer)
        else:assert near(answer,expected),(name,lang,answer,expected)
        assert d.committed is None,(name,'source slot changed')
        if fixture is not None:assert d.files[PRIMARY]==snapshot(73,fixture)
        screen=frames[shot];images.append(screen['frame'])
        physical=sum(k!='.' for k in seq)+(1 if direct else 0)
        row=dict(area=area,entry='desktop' if direct else 'Calc',route=' '.join(seq),physical_keys_excluding_home=physical,task_keys_excluding_entry=physical-(1 if direct else 2 if entry=='lab' else 0),
                 history_expr=expr,answer=answer,expected=expected,frames=[dict(key=f['key'],instructions=f['instructions'],pixels=f['pixels'],sha256=hashb(f['frame'])) for f in frames],
                 task_instructions=sum(f['instructions'] for f in frames),task_pixels=sum(f['pixels'] for f in frames),screen_sha256=hashb(screen['frame']),screen_labels=screen['text'])
        results[name]=row
        print('PASS',name,lang,physical,row['task_instructions'],row['task_pixels'],expr,answer,'LABELS',[(x,y,t) for x,y,t in screen['text']],flush=True)
    if images:png(prefix.with_name(prefix.name+f'-{lang}.png'),images,2,2)
    prefix.with_name(prefix.name+f'-{lang}.json').write_text(json.dumps(dict(elf_sha256=hashb(elf.read_bytes()),language=lang,order=list(results),cases=results),ensure_ascii=False,indent=2)+'\n')
    print('PASS',len(results),'workflows',flush=True)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('prefix',type=Path);p.add_argument('--lang',type=int,choices=(0,1),default=0);p.add_argument('--only',nargs='*');p.add_argument('--overrides',type=Path);p.add_argument('--no-count',action='store_true')
    a=p.parse_args();check(a.elf,a.lang,a.prefix,a.only,json.loads(a.overrides.read_text()) if a.overrides else None,not a.no_count)
