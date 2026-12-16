#!/usr/bin/env python3
"""Measure repeatability and PRNG consumption on the same real statistical request."""
import argparse,json,hashlib
from numeric import Calc,begin,take
from pathlib import Path
from unicorn import UC_HOOK_CODE
from collections import Counter
def run(c,e,d=True,g=True):
    begin(c,e,d,g);c.worker();return take(c)
def record(path):
    c=Calc(path); counts=Counter()
    bypc={v&~1:k for k,v in c.sym.items() if k=='rand' or 'giac_randE'in k or k.startswith('_ZN4giac6newtonE') or 'hp39betaL7pairCdf'in k}
    def enter(u,pc,n,z): counts[bypc[pc]]+=1
    for pc in bypc: c.u.hook_add(UC_HOOK_CODE,enter,begin=pc,end=pc)
    c.u.ctl_flush_tb()
    e='betad_icdf(600,800,0.75)'
    items=[]
    for _ in range(6):
        counts.clear()
        r=run(c,e)
        items.append(dict(out=r,calls=dict(counts)))
    rng=[run(c,'rand()',False,False) for _ in range(3)]
    ctrl=Calc(path)
    fresh=[run(ctrl,'rand()',False,False) for _ in range(3)]
    return dict(sha=hashlib.sha256(Path(path).read_bytes()).hexdigest(),expr=e,samples=items,rng=rng,fresh=fresh)
def main():
    p=argparse.ArgumentParser();p.add_argument('elf');p.add_argument('--baseline');p.add_argument('--out')
    args=p.parse_args()
    now=record(args.elf)
    rows=[now]
    if args.baseline:rows.insert(0,record(args.baseline))
    if args.out:
        with open(args.out,'x')as f: print(json.dumps(rows,indent=1),file=f)
    assert all(t['out']==(0,'0.437474466068','') for t in now['samples']),now
    assert now['rng']==now['fresh'],now
    assert not any('rand'in k or 'newton'in k for t in now['samples']for k in t['calls'])
    for row in rows:print([t['out'][1]for t in row['samples']],row['rng']==row['fresh'],row['samples'][0]['calls'])
    print('PASS six repeats and unchanged rand sequence')
if __name__=='__main__':main()
