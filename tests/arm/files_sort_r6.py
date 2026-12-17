"""Normal Files folder open and reopen: nearly sorted, shuffled and duplicate-fold names."""
import argparse,random
from pathlib import Path
from desktop_panel import Desktop,Volume,action_hint_neutral
from viewer_r4 import Cost
def use(elf,files):
    v=Volume({b'/':files});d=Desktop(elf,v,Cost)
    expected=sorted(files,key=lambda r:(not r[2],r[0].lower()))
    results=[]
    for tick in ('F2','F2'):
        frame=d.tick(tick)
        assert d.rows()==expected
        results.append((d.cost[-1][2],action_hint_neutral(frame,d)))
    assert not v.writes and d.num('fm_sel')==0
    return results,d.stack,len(v.calls)
def cases():
    rng=random.Random(7869)
    records=[(b'Notes%03d.txt'%i,i,False) for i in range(256)]
    yield 'ordered',records
    yield 'late import',records[:40]+records[41:]+records[40:41]
    yield 'four batches',records[64:128]+records[:64]+records[192:]+records[128:192]
    yield 'reverse',records[::-1]
    a=records.copy();rng.shuffle(a);yield 'shuffled',a
    x=[(bytes([97+i%26])+b'!%03d'%i,i,i%12==0) for i in range(228)]
    x[:4]=[(b'alpha.txt',100,False),(b'Folder',0,True),
           (b'Alpha.txt',103,False),(b'ALPHA.TXT',105,False)]
    rng.shuffle(x);yield 'mixed and equal-fold stable',x
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path)
    a=p.parse_args()
    for label,items in cases():
        b=use(a.elf,items);x=[r[0] for r in b[0]]
        if a.baseline:
            old=use(a.baseline,items)
            assert [r[1]for r in b[0]]==[r[1]for r in old[0]] and old[-1]==b[-1],label
            print(label,[r[0]for r in old[0]],'->',x,'stack',old[1],b[1],flush=True)
        else: print(label,x,b[1],flush=True)
