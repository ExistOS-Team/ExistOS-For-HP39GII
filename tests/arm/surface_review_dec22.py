"""Profile ordinary 3D launch, initial mesh and four camera steps.

ARM instruction counts and screen hashes only, not wall time or LCD/FTL.
Uses the existing real key-dispatch runner and the default demo function.
No changes to sampling, renderer, user files, flash, or hardware.
"""
from argparse import ArgumentParser
from bisect import bisect_right
from collections import Counter
from hashlib import sha256
from pathlib import Path
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_CODE
from surface import Surface


def profile(path):
    with path.open('rb') as f:
        elf=ELFFile(f)
        symbols=sorted((s['st_value']&~1,s['st_size'],s.name) for s in
                       elf.get_section_by_name('.symtab').iter_symbols()
                       if s['st_info']['type']=='STT_FUNC' and s['st_size'])
    starts=[x[0] for x in symbols]

    class Measured(Surface):
        def resume(self,entry):
            if not hasattr(self,'hits'):
                self.hits=Counter()
                self.u.hook_add(UC_HOOK_CODE,lambda u,a,n,o:self.hits.update((a,)))
            super().resume(entry)

        def report(self,label):
            group=Counter()
            for addr,n in self.hits.items():
                i=bisect_right(starts,addr)-1
                name=symbols[i][2] if i>=0 and addr<starts[i]+symbols[i][1] else 'other'
                group[name]+=n
            screen=sha256(self.image()).hexdigest()
            print(label,sum(group.values()),'rows',self.rows,'evals',self.calls,
                  'screen', screen, flush=True)
            for name,n in group.most_common(10):
                print(' ', n,name,flush=True)
            self.hits.clear()
            return sum(group.values()),self.rows,self.calls,screen

    print(path,flush=True)
    s=Measured(path,direct=True)
    results=[s.report('launch')]
    s.settle(); results.append(s.report('settle'))
    for k in ('RIGHT','LEFT','UP','DOWN'):
        s.tick(k); results.append(s.report(k))
        assert s.rows==results[1][1] and s.calls==results[1][2], 'camera step resampled mesh'
    s.finish()
    return results


if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('sys',type=Path)
    p.add_argument('--baseline',type=Path)
    args=p.parse_args()
    a=profile(args.sys)
    if args.baseline:
        b=profile(args.baseline)
        assert [x[1:] for x in a]==[x[1:] for x in b], 'output or evaluator counts changed'
        print('PASS same frames and mesh evaluation counts; instruction ratios',
              [round(x[0]/y[0],4) for x,y in zip(a,b)])
