"""Files directory open/reopen: compare linked ARM instruction counts, LCD, and FatFs calls.

The host supplies identical directory entries. This is not physical NAND or LCD timing.
"""
import argparse
import hashlib
import random
from pathlib import Path

from desktop_panel import Desktop, Volume, listing
from file_spot import Count

def cases():
    rng=random.Random(7869)
    records=listing(256,'ordered')
    yield 'ordinary-short',listing(9)
    yield 'ordinary-medium',listing(40)
    yield 'long-ordered',records
    yield 'long-late-import',records[:40]+records[41:]+records[40:41]
    yield 'long-four-batches',records[64:128]+records[:64]+records[192:]+records[128:192]
    yield 'long-shuffled',listing(256)
    yield 'long-reverse',records[::-1]
    mixed=[(bytes([97+i%26])+b'!%03d'%i,i,i%12==0) for i in range(220)]
    mixed[:8]=[(b'alpha.txt',100,False),(b'Folder',0,True),(b'Alpha.txt',103,False),
               (b'ALPHA.TXT',105,False),(b'\x81-raw',20,False),(b'\x82a',21,False),
               (b'\xb8b',22,True),(b'\x82A',23,False)]
    rng.shuffle(mixed)
    yield 'holdout-cp437-dirs-equal-fold',mixed
    cp=[(b'%03d'%i, i, False) for i in range(78)][::-1]
    cp[17:17]=[(cp[17][0],999,False)]
    assert cp[17][1]==999
    yield 'holdout-descending-tie',cp
    colliding=[(b'Semester 3 - Calculus Notes - Lecture %03d'%i,i,i%7==0) for i in range(56)]
    rng.shuffle(colliding)
    yield 'holdout-long-prefix-mixed',colliding

def use(elf,files):
    v=Volume({b'/':files})
    d=Desktop(elf,v,Count)
    expected=sorted(files,key=lambda r:(not r[2],r[0].lower()))
    frames=[]
    calls=[]
    for turn in range(2):
        if turn:
            # Re-enter the tab even on builds where pressing F2 again is a no-op.
            d.verify('F1')
        f=d.verify('F2')
        assert d.rows()==expected,(elf,len(d.rows()),len(expected))
        (k,pix,n),_=d.cost[-2:]
        frames.append((hashlib.sha256(f).hexdigest(),pix,n))
        calls.append(tuple(v.calls))
    assert not v.writes and not v.dirs and not v.handles and d.num('fm_sel')==0
    return frames,tuple(calls),d.stack

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path)
    args=p.parse_args()
    for label,files in cases():
        now,calls,stack=use(args.elf,files)
        cost=[x[2] for x in now]
        if args.baseline:
            old,old_calls,old_stack=use(args.baseline,files)
            assert [x[:2] for x in old]==[x[:2] for x in now] and old_calls==calls,label
            counts=[x[2] for x in old]
            delta=[round(100*(b/a-1),2) for a,b in zip(counts,cost)]
            print('PASS',label,counts,'->',cost,delta,'%','stack',old_stack,stack,flush=True)
        else:
            print('PASS',label,cost,'stack',stack,flush=True)
