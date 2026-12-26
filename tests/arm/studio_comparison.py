#!/usr/bin/env python3
"""Create compact side-by-side actual screen comparisons on two locked ELFs."""
import argparse,json
from pathlib import Path
from studio_workflow_audit import hook_run,volume,png,DATA,MEASURE_L1,snapshot,PRIMARY
SCREENS=[
 ('home','SH F5','SH F5',None),
 ('engineering','SH F5 6','SH F5 6',None),
 ('data','SH F5 F3','SH F5 F3 . .',MEASURE_L1),
 ('unit_choice','SH F5 1 F2 F2 F2','SH F5 1 SYMB',None),
 ('constant_choice','SH F5 2 RIGHT RIGHT DOWN','SH F5 0 VARS F2',None),
 ('step_exact','SH F5 6 3 F2 MATH '+'UP '*5,'SH F5 6 4 F2 MATH SH F4 4',None),
 ('list_mean','SH F5 F3 2 . NUM .','SH F5 4 . NUM .',MEASURE_L1),
 ('matrix_det','SH F5 4 . MATH','SH F5 5 . MATH',DATA),
 ('solver_root','SH F5 7 F5 RIGHT','SH F5 3 F5 RIGHT',None),
]
def capture(a,b,prefix):
    for lang in (0,1):
        cells=[];labels=[]
        for name,prev,now,fixture in SCREENS:
            for label,elf,seq in [('reference',a,prev),('R4',b,now)]:
                d=volume(lang,bool(lang))
                if fixture:d.files[PRIMARY]=snapshot(73,fixture)
                frame=hook_run(elf,lang,False,seq.split(),d,False)[-1]
                cells.append(frame['frame']);labels.append(dict(name=name,firmware=label,keys=seq,text=frame['text']))
                print('CAPTURE',lang,name,label,flush=True)
        png(prefix.with_name(prefix.name+f'-{lang}.png'),cells,2,2)
        prefix.with_name(prefix.name+f'-{lang}.json').write_text(json.dumps(labels,ensure_ascii=False,indent=2)+'\n')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('baseline',type=Path);p.add_argument('candidate',type=Path);p.add_argument('prefix',type=Path);a=p.parse_args();capture(a.baseline,a.candidate,a.prefix)
