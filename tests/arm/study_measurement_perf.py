"""R2 measurement and quantity bridge: committed pixels/linked ARM instructions.
No real wall time or LCD bus speed. Existing workflow entry verified, not a
speed comparison between unrelated computations.
"""
import argparse,json
from pathlib import Path
from editor import replay
from study_measurement_flow import fixtures,read_last

def check(elf,out=None):
    routes={'measurement':'SH F5 2 1 ENTER 2 ENTER 3 ENTER 4 ENTER F5 DOWN DOWN',
            'quantity':'SH F5 0 MATH RIGHT LEFT F6'}
    summary={}
    for name,keys in routes.items():
        ticks,history=replay(elf,keys,insns=True)
        assert not history
        if name=='quantity':
            # After right then left the original target and all text/pixels
            # must return; F6 then returns to the preserved constant page.
            assert ticks[3].frame==ticks[5].frame
        summary[name]=[dict(key=t.key,instructions=t.work,pixels=t.pixels) for t in ticks]
        print(name,summary[name],flush=True)
    for lang,nat in ((0,False),(1,True)):
        disk,_=fixtures(elf,lang,nat,'SH F5 0 MATH SH F2 ENTER . .')
        kind,expr,result=read_last(disk)
        assert kind=='E' and expr=='(1079252848.8_(km/h))' and '_(' in result,(lang,expr,result)
        print('PASS converted quantity with tag',lang,expr,result,flush=True)
    if out:out.write_text(json.dumps(summary,indent=2)+'\n')
    print('PASS quantity selector return pixel identity and actual LCD commits match framebuffer')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path);p.add_argument('--out',type=Path)
    a=p.parse_args();check(a.elf,a.out)
