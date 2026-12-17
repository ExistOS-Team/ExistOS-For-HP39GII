"""Compare cold/repeated List NUM jobs with verified matching binary replies."""
import argparse
import hashlib
import math
import struct
from fractions import Fraction
from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK, UC_HOOK_MEM_READ
from calc import Calc, GRID, TEXT
from fatfs import FatFs, PRIMARY, snapshot
from stats import query
from vrom import Pager


def measure(elf):
    datasets = {
        'integer': ([i-12 for i in range(24)], [6*i+i%3 for i in range(24)]),
        'decimal': ([i/7 for i in range(24)], [i*i/11 for i in range(24)]),
        'offset': ([2**50+i for i in range(24)], [3*(2**50+i)+2 for i in range(24)]),
        'mixed': (['1e-300', '-1e300', 0, 3, '1e300'], [-5, 2, 3, -3, 4]),
        'tiny': (['1e-308', '5e-309', '-1e-308'], [2, 3, 4]),
        'constant': ([2]*24, [3]*24),
    }
    for label,(xs,ys) in datasets.items():
        for paired in (0,2):
            payload = ''.join(f'L{i}\t['+','.join(map(str,v))+']\n' for i,v in [(1,xs),(2,ys)])
            v = FatFs({PRIMARY: snapshot(77,payload.encode())})
            c = Calc(elf, volume=v)
            instructions = 0

            def tick(u, addr, size, data):
                nonlocal instructions
                instructions += 1

            hook = c.u.hook_add(UC_HOOK_CODE,tick)
            pager=Pager()
            c.u.hook_add(UC_HOOK_BLOCK,pager.span,begin=0x100000,end=0x4fffff)
            c.u.hook_add(UC_HOOK_MEM_READ,pager.read,begin=0x100000,end=0x4fffff)
            c.u.ctl_flush_tb()
            counts, hashes = [], []
            for _ in range(2):
                instructions = 0
                before=pager.reads
                query(c,1,paired)
                stack=bytes(c.u.mem_read(c.stack,28672))
                touched=len(stack.lstrip(b'\xa5')) # init + jobs
                counts.append((instructions,pager.reads-before,touched))
                hashes.append(hashlib.sha256(c.u.mem_read(TEXT,GRID.size)).hexdigest())
            c.u.hook_del(hook)
            assert hashes[0]==hashes[1] and not v.writes
            yield (label, paired), tuple(counts), hashes[0]


def fit_accuracy(elf, *, corrected):
    for case in ('dyadic', 'noisy', 'non-dyadic', 'negative', 'negative-noisy'):
        # Exact rational literals must arrive at the worker unchanged. A
        # decimal spelling instead exercises the CAS decimal parser.
        third=case in ('non-dyadic','negative','negative-noisy')
        sign=-1 if case.startswith('negative') else 1
        xs=[Fraction(sign*(3*2**46 if third else 2**48))+Fraction((3 if third else 1)*i,8)
            for i in range(6)]
        ys=[(Fraction(sign,3) if third else Fraction(3,2))*x+Fraction(1,8) for x in xs]
        if case.endswith('noisy'):
            ys[1]+=Fraction(1,8)
        def record(i,data):
            return f'L{i}\t['+','.join(map(str,data))+']\n'
        v=FatFs({PRIMARY:snapshot(77,(record(1,xs)+record(2,ys)).encode())})
        c=Calc(elf,volume=v)
        answer=query(c,1,2)
        pairs=struct.unpack('<12d',c.u.mem_read(TEXT+175,96))
        x=list(map(Fraction,pairs[::2]))
        y=list(map(Fraction,pairs[1::2]))
        assert x==xs and y==ys
        a,b=sum(x)/6,sum(y)/6
        slope=sum((i-a)*(j-b) for i,j in zip(x,y))/sum((i-a)**2 for i in x)
        intercept=b-slope*a
        assert math.isclose(answer[10], float(slope), rel_tol=1e-15)
        if case=='dyadic':
            assert intercept==Fraction(1,8) and answer[11]==(0.125 if corrected else 0.09375)
        elif third and not case.endswith('noisy'):
            assert intercept==Fraction(1,8) and slope==Fraction(sign,3)
            rounded_model=float(b-Fraction(answer[10])*a)
            assert rounded_model!=float(intercept)
            if corrected:
                assert answer[11]==float(intercept)
        else:
            assert Fraction(float(slope))!=slope
            assert math.isclose(answer[11],float(intercept),rel_tol=1e-13)
        assert not v.writes
        print('fit',case,'slope',answer[10],str(slope),'intercept',answer[11],str(intercept),flush=True)


if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    p.add_argument('--fit',action='store_true',help='also require corrected intercept')
    args=p.parse_args()
    if args.fit:
        if args.baseline:
            fit_accuracy(args.baseline,corrected=False)
        fit_accuracy(args.elf,corrected=True)
    base={key:(counts,h) for key,counts,h in measure(args.baseline)} if args.baseline else {}
    print("each repeat: (ARM instructions, VROM page reads, worker stack high-water bytes)")
    for key,counts,h in measure(args.elf):
        if base:
            old, old_hash=base[key]
            assert h==old_hash, (key,h,old_hash)
        else:
            old=()
        print(*key,old,'->',counts,h,flush=True)
