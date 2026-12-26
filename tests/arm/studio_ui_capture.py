#!/usr/bin/env python3
"""Actual ARM LCD snapshots of Workbench Studio, both languages."""
from pathlib import Path
import argparse
from keypad import run, KEYS
KEYS.update(VARS=24)
from wrap_feedback import volume
from edition import png
from fatfs import snapshot,PRIMARY

SCENES=[
 ('home',''),
 ('home_engineer','RIGHT RIGHT DOWN'),
 ('units','1'),
 ('unit_result','1 F2 3 7 DOT 5 DOWN'),
 ('constants','0 DOWN'),
 ('base','9 F1 F1'),
 ('engineering','6'),
 ('logic','6 5 F3'),
 ('rc','6 3'),
 ('control','6 4 F2'),
 ('analysis','6 1'),
 ('analysis_plot','6 1 F3 RIGHT'),
 ('rc-sizing','6 2'),('rc-results','6 3 F4'),
 ('data','F3'),
 ('measure_input','2 1 ENTER 2 ENTER 3 ENTER'),
 ('measure_result','2 1 ENTER 2 ENTER 3 ENTER F3 0 DOT 5 F5 DOWN'),
 ('measure_B','2 1 ENTER 2 ENTER F3'),
 ('solver','3'),
 ('solver_linear','3 F1'),
 ('solver_num','3 F1 F1'),
 ('solver_result','3 F5'),
 ('chance','7'),
 ('chance_result','7 0 F5'),
 ('chance_details','7 0 F5 F3'),
 ('complex','8'),
 ('complex_result','8 F5'),
 ('complex_part','8 F5 RIGHT RIGHT'),
 ('guide','F4'),
 ('matrix_tools','5 . MATH'),
 ('list_tools','4 . MATH'),
]
NEW_SCENES=[
 ('units_picker','1 VARS'),
 ('units_group_picker','1 SYMB'),
 ('constants_picker','0 VARS'),
 ('chain','1 F4'),
 ('analysis_query','6 1 F3 SH F4'),
 ('analysis_query_locus','6 1 F5 4 SH F4 2'),
]
# R3 reference uses its original physical keys, but the same intended task.
REFERENCE={
 'constants':'2 DOWN','base':'3 F1 F1','logic':'6 1 F3','rc':'6 2',
 'control':'6 3 F2','analysis':'6 5','analysis_plot':'6 5 F3 RIGHT',
 'rc-sizing':'6 4','rc-results':'6 2 F4','data':'F3',
 'measure_input':'F3 1 1 ENTER 2 ENTER 3 ENTER',
 'measure_result':'F3 1 1 ENTER 2 ENTER 3 ENTER F3 0 DOT 5 F5 DOWN',
 'measure_B':'F3 1 1 ENTER 2 ENTER F3',
 'solver':'7','solver_linear':'7 F1','solver_num':'7 F1 F1','solver_result':'7 F5',
 'chance':'8','chance_result':'8 0 F5','chance_details':'8 0 F5 F3',
 'complex':'9','complex_result':'9 F5','complex_part':'9 F5 RIGHT RIGHT',
 'matrix_tools':'4 . MATH','list_tools':'5 . MATH','constants_picker':'2 VARS',
 'analysis_query':'6 5 F3 SH F4','analysis_query_locus':'6 5 F5 4 SH F4 2',
}
def capture(elf,out,new=False,reference=False):
    out.mkdir(parents=True,exist_ok=True)
    for lang in (0,1):
        frames=[]
        for name,keys in (SCENES+NEW_SCENES if new else SCENES):
            if reference:keys=REFERENCE.get(name,keys)
            disk=volume(lang,True);disk.files[PRIMARY]=snapshot(7,b'M1\t[[1,2],[3,4]]\nL1\t[1,2,3]\n')
            seen=[]
            def observe(c,key,fb):
                if key is not None:seen.append(bytes(c.u.mem_read(fb,128*127)))
            run(elf,disk,'SH F5 '+keys+' . HOME',settings=True,observe=observe)
            assert seen, (name,lang)
            frame=seen[-1]
            (out/f'{name}-{lang}.lcd').write_bytes(frame)
            frames.append(frame)
            print(name,lang,flush=True)
        for i in range(0,len(frames),10):
            png(out/f'montage-{lang}-{i//10}.png',frames[i:i+10],2,2)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('out',type=Path)
    p.add_argument('new',nargs='?',choices=['new']);p.add_argument('--reference',action='store_true')
    a=p.parse_args();capture(a.elf,a.out,bool(a.new),a.reference)
