#!/usr/bin/env python3
"""Menu cursor/return focus, actual dirty-area transfer and forced LCD redraw.
Old/new static titles may intentionally differ; each must be reversible and
candidate partial draws must exactly equal its own complete renderer.
"""
import argparse,json,hashlib
from pathlib import Path
from studio_workflow_audit import hook_run,volume,png
ROUTES={
 'home':'SH F5 RIGHT DOWN LEFT UP',
 'engineering':'SH F5 6 DOWN DOWN UP UP',
 'stats_pick':'SH F5 F3 . RIGHT LEFT',
 'system_modes':'SH F5 6 1 F5 DOWN UP',
}
NEW={
 'unit_family':'SH F5 1 SYMB DOWN UP',
 'constant_list':'SH F5 0 VARS F2 F1',
}
def hashb(b):return hashlib.sha256(b).hexdigest()
def check(elf,prefix,lang,candidate):
    allroutes=dict(ROUTES,**NEW) if candidate else ROUTES
    if candidate:allroutes['home']='SH F5 F4 RIGHT DOWN LEFT UP'
    out={};frames=[]
    for name,route in allroutes.items():
        s=route.split();idx=s.index('RIGHT') if name in ('home','stats_pick') else (s.index('F2') if name=='constant_list' else s.index('DOWN'))
        seq=s[:idx]+[a for x in s[idx:] for a in (x,'.')]
        d=volume(lang,bool(lang))
        if name=='stats_pick':
            from fatfs import PRIMARY,snapshot
            d.files[PRIMARY]=snapshot(73,b'L1\t[1,2,3]\nL2\t[4,5,6]\n')
        ticks=hook_run(elf,lang,False,seq,d,True,True)
        assert ticks[idx-1]['frame']==ticks[-1]['frame'],(name,'focus cycle did not restore')
        rows=[]
        for j in range(idx,len(ticks),2):
            k,f=ticks[j],ticks[j+1]
            assert f['key']=='.' and f['pixels']>=32512,(name,j,'force idle did not repaint full',f['pixels'])
            assert k['frame']==f['frame'],(name,j,'partial vs full mismatch')
            rows.append(dict(key=k['key'],pixels=k['pixels'],instructions=k['instructions'],full_pixels=f['pixels'],full_instructions=f['instructions'],same_frame=True))
        frames.extend([ticks[idx-1]['frame'],ticks[idx]['frame']])
        out[name]=dict(route=route,rows=rows)
        print('PASS',name,lang,rows,flush=True)
    png(prefix.with_name(prefix.name+f'-{lang}.png'),frames,2,2)
    prefix.with_name(prefix.name+f'-{lang}.json').write_text(json.dumps(dict(elf_sha256=hashb(elf.read_bytes()),language=lang,routes=out),indent=2)+'\n')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('prefix',type=Path);p.add_argument('--lang',type=int,choices=(0,1),default=0);p.add_argument('--candidate',action='store_true')
    a=p.parse_args();check(a.elf,a.prefix,a.lang,a.candidate)
