#!/usr/bin/env python3
"""Historical R3 entry/return oracle. Use lab_r4_focus for the R4 map and direct-statistics replacement."""
import argparse,json,hashlib
from pathlib import Path
from studio_workflow_audit import hook_run,volume,png,hist,DATA
from fatfs import PRIMARY,snapshot

def check(elf,prefix,lang):
    def run(route):
        d=volume(lang,bool(lang))
        d.files[PRIMARY]=snapshot(73,DATA)
        frames=hook_run(elf,lang,False,route.split(),d,True)
        assert d.files[PRIMARY]==snapshot(73,DATA)
        return frames,d
    images=[];out={}
    for label,route,pairs in [
        ('matrix_lab_back','SH F5 RIGHT RIGHT RIGHT F5 . F6',[(4,7)]),
        ('list_lab_on','SH F5 RIGHT RIGHT RIGHT RIGHT F5 . ON',[(5,8)]),
        ('data_list_back','SH F5 RIGHT F3 DOWN F5 . F6 F6',[(4,7),(2,8)]),
        ('data_matrix_on','SH F5 RIGHT F3 UP F5 . ON F6',[(4,7),(2,8)]),
        ('measure_direct','SH F5 0 F6',[(1,3)]),
        ('measure_data','SH F5 F3 1 F6 F6',[(2,4),(1,5)]),
        ('measurement_resume','SH F5 0 1 ENTER 2 ENTER 3 F6 0',[(7,9)]),
        ('measurement_to_hub','SH F5 0 1 ENTER 2 ENTER F6 F3 1',[(6,9)]),
        ('measurement_unit_resume','SH F5 0 1 ENTER 2 ENTER F6 1 F6 0',[(6,10)]),
        ('measurement_replaced','SH F5 0 1 ENTER 2 ENTER F6 9 F6 0',[(2,10)]),
        ('raw_list_close','7 SH 7 . F6',[(0,4)]),
        ('raw_matrix_close','7 SH 4 . ON',[(0,4)]),
    ]:
        f,d=run(route)
        for a,b in pairs:
            assert f[a]['frame']==f[b]['frame'],(label,a,b,f[a]['text'],f[b]['text'])
        images.extend([f[-2]['frame'],f[-1]['frame']])
        out[label]=dict(route=route,equalFramePairs=pairs,keys=len(f),instructions=sum(x['instructions'] for x in f))
    for label,route in [
        ('apps_from_lab_list','7 SH F5 5 . APPS ENTER . .'),
        ('apps_from_data_matrix','7 SH F5 F3 3 . APPS ENTER . .'),
        ('direct_measure_value','7 PLUS SH F5 0 F1 1 F5 . F5 F5 ENTER . .'),
        ('legacy_measure_value','7 PLUS SH F5 F3 1 F1 1 F5 . F5 F5 ENTER . .'),
    ]:
        f,d=run(route)
        h=hist(d)
        want=9 if 'measure' in label else 7
        assert len(h)==1 and float(h[0][2])==want,(label,h)
        out[label]=dict(route=route,answer=h[0][2],keys=sum(x['key']!='.' for x in f),instructions=sum(x['instructions'] for x in f))
    f,_=run('SH F5 6 F6 F4')
    text='\n'.join(t for _,_,t in f[-1]['text'])
    expected=('4 RC设计','5系统分析','F4旧公式') if lang else ('4 RC design','5 system analysis','F4 formulas')
    assert all(item in text for item in expected),(lang,text)
    images.append(f[-1]['frame'])
    out['engineering_guide']=dict(text=text,sha256=hashlib.sha256(f[-1]['frame']).hexdigest())
    png(prefix.with_name(prefix.name+'-%d.png'%lang),images,2,2)
    prefix.with_name(prefix.name+'-%d.json'%lang).write_text(json.dumps(dict(elf_sha256=hashlib.sha256(elf.read_bytes()).hexdigest(),language=lang,routes=out),ensure_ascii=False,indent=2)+'\n')
    print('PASS',lang,len(out),out)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('prefix',type=Path);p.add_argument('--lang',type=int,required=True)
    a=p.parse_args();check(a.elf,a.prefix,a.lang)
