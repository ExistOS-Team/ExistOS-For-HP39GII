"""Native R4 Solver workflow (physical Key FIFO; lcd scan, no UI state edits)."""
from pathlib import Path
import argparse, json
from studio_workflow_audit import hook_run,hist
from wrap_feedback import volume
from edition import png
from keypad import run

def test(elf,out,lang):
    # Direct desktop slot 5. Six mode cards have true numeric shortcuts.
    cases={
       'complex':'F1 1 F2 F2 1 ENTER 0 ENTER 0 ENTER 0 ENTER 1 F5 F3 F3 F3',
       'ohm':'F1 4 F4 2 1 DOWN 2 DOWN 6 F5',
       'ode':'F1 7 F5 F4 F4 NUM F6 F6',
       'phase':'F1 7 F2 F5 F4 F5 NUM F6 F6',
    }
    rows={}
    for name,seq in cases.items():
        frames=hook_run(elf,lang,'5',seq.split(),volume(lang,bool(lang)),False)
        labels=['\n'.join(x[2] for x in f['text']) for f in frames]
        print(name,lang,labels[-1],flush=True)
        png(out/(name+str(lang)+'.png'),[f['frame'] for f in frames],2,4)
        rows[name]={'keys':seq,'text':labels}
        if name=='complex':
            assert sum('0.707106' in s for s in labels)>=4,labels
        elif name=='ohm':
            assert any('12' in s.splitlines() for s in labels),labels
        elif name=='ode':
            assert any('2.71828' in s for s in labels),labels
            assert frames[3]['frame']==frames[-1]['frame'], 'plot did not return to originating ODE table'
        elif name=='phase':
            assert any('1.54308' in s for s in labels),labels
            assert frames[4]['frame']==frames[-1]['frame'], 'phase did not return to original table'
    seen=[]
    def shot(c,key,fb):
        if key is not None: seen.append((key,bytes(c.u.mem_read(fb,128*127))))
    disk=volume(lang,bool(lang))
    run(elf,disk,'F1 1 2 DOWN 3 HOME 7 PLUS 8 ENTER . . APPS',settings=True,desk='5',observe=shot,revisits=(('', '5','. F5 APPS'),))
    previous=next(f for k,f in seen if k=='3')
    resumed=next(f for k,f in seen if k=='.' and f==previous)
    assert resumed==previous
    assert any(r[1:3]==['7+8','15'] for r in hist(disk)),hist(disk)
    png(out/('home-'+str(lang)+'.png'),[f for k,f in seen],2,4)
    rows['home']={'keys':[k for k,f in seen],'history':hist(disk)}
    (out/('labels-'+str(lang)+'.json')).write_text(json.dumps(rows,ensure_ascii=False,indent=2))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path);p.add_argument('out',type=Path);p.add_argument('--lang',type=int,default=0)
    a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True);test(a.elf,a.out,a.lang)
