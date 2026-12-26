#!/usr/bin/env python3
"""Read actual drawing calls and committed panel from the frozen ARM UI."""
from argparse import ArgumentParser
from pathlib import Path
import json,math,hashlib
from studio_workflow_audit import hook_run,volume,png

def check(elf,out):
    snapshots=[];rows=[]
    for lang in (0,1):
        for kind,keys,target in (
            ('R-neg','SH F5 6 2 2 DOWN 1 0 0 F3',100),
            ('C-pos','SH F5 6 2 F2 2 DOWN 9 0 F3',90),
            ('ideal','SH F5 6 2',None),('hub','SH F5 6',None)):
            ticks=hook_run(elf,lang,False,keys.split(),volume(lang,bool(lang)),False)
            t=ticks[-1];snapshots.append(t['frame'])
            row={'language':lang,'kind':kind,'keys':keys,
                 'labels':t['text'],'lcd_sha256':hashlib.sha256(t['frame']).hexdigest()}
            if target:
                f=1000/(2*math.pi*.82*2);err=100*(f/target-1)
                values=[]
                for x,y,z in t['text']:
                    if y==84:
                        try:values.append(float(z))
                        except ValueError:pass
                assert any(math.isclose(f,x,rel_tol=1e-6) for x in values),values
                assert any(math.isclose(err,x,rel_tol=3e-6) for x in values),values
                row.update(expected_fc=f,expected_error_pct=err,rendered_values=values)
            print('PASS',lang,kind,flush=True);rows.append(row)
    png(out,snapshots,2,2)
    out.with_suffix('.json').write_text(json.dumps({'elf_sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),
                                                   'rows':rows},ensure_ascii=False,indent=2)+'\n')

if __name__=='__main__':
    p=ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    check(a.elf,a.out)
