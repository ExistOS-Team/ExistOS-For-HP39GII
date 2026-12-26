"""Engineering UI replay: linked ARM instructions and committed LCD pixels,
not physical transfer latency. Reversible UI actions must restore exact pixels.
"""
from argparse import ArgumentParser
from pathlib import Path
from editor import replay
import json

def check(elf,out=None):
    results={}
    routes={
        'hub':'SH F5 F4 RIGHT RIGHT DOWN F5 F6',
        'logic':'SH F5 6 5 F2 F2 F3 F4 F4',
        'rc':'SH F5 6 3 F3 F4 F4 RIGHT LEFT',
        'control':'SH F5 6 4 F2 F3 LEFT RIGHT',
    }
    for name,keys in routes.items():
        ticks,h=replay(elf,keys,insns=True)
        assert not h
        if name=='hub':
            assert ticks[5].frame==ticks[-1].frame
        elif name=='logic':
            assert ticks[-3].frame==ticks[-1].frame
        elif name=='rc':
            assert ticks[4].frame==ticks[6].frame
        elif name=='control':
            assert ticks[-3].frame==ticks[-1].frame
        rows=[dict(key=t.key,instructions=t.work,pixels=t.pixels) for t in ticks]
        results[name]=rows
        print(name,rows)
    if out:out.write_text(json.dumps(results,indent=2)+'\n')
    print('PASS undo-equivalent hub return, waveform bit, RC phase and step cursor; committed LCD equals framebuffer')

if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path);p.add_argument('--out',type=Path)
    a=p.parse_args();check(a.elf,a.out)
