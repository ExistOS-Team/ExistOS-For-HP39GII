"""Test linked ARM System memset across alignment, page boundaries and ABI.

Compares exact byte writes, returned pointer, dynamic ARM instruction counts
for direct fills, and Calc results/work with optional matching-toolchain ELF.
"""
import argparse
from calc import Calc, ENGINE
from matrix_fd import calc
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE

BASE=ENGINE+0xA000
PAD=8192
PATTERN=bytes((k*37+19)&255 for k in range(PAD))
EXPRESSIONS=(
    '1+2','7!','normal((x+1)^3)','rref([[2,1],[1,2]])',
    'sum(k^2,k,1,1000000)',
    'simplify(sqrt(7+4*sqrt(3))+sqrt(7-4*sqrt(3)))',
    'simplify(1/(sqrt(2)+sqrt(3)+sqrt(5)))',
    'rsolve(u(n+2)=u(n+1)+u(n),u(n),[u(0)=0,u(1)=1])'
)

def span(c, offset, size, value):
    u = c.u
    u.mem_write(BASE,PATTERN)
    ptr=BASE+offset
    assert c.call(c.sym['memset'],ptr,value&0xFFFFFFFF,size)==ptr
    expected=PATTERN[:offset]+bytes([value&255])*size+PATTERN[offset+size:]
    assert bytes(u.mem_read(BASE,PAD)) == expected,(offset,size,value)

def direct(path):
    c=Calc(path)
    test_cases=0
    for i in range(16):
        for n in range(130):
            span(c,1016+i,n,((i*613+n*271)&65535)-32768)
            test_cases+=1
    for offset in (8,9,10,11,1007,1023,1024,2047,4094):
        for n in (0,1,15,16,31,255,1023,1024,1025,2049,4093):
            for value in (0,-1,0x1234,-130):
                span(c,offset,n,value)
                test_cases+=1
    # A zero-length fill must not dereference even an unmapped destination.
    for p in (0, 0x123, 0xffffff00):
        assert c.call(c.sym['memset'],p,0xFF,0)==p
    count=0
    def step(*unused):
        nonlocal count
        count+=1
    c.u.hook_add(UC_HOOK_CODE,step)
    c.u.ctl_flush_tb()
    costs={}
    for align in (0,1,3):
        for size in (0,1,4,8,16,24,64,128,1024,4093):
            count=0
            span(c,16+align,size,0xD9)
            costs[align,size]=count
    print('PASS exact fill and untouched sentinels',test_cases+3,'cases')
    return costs

def work(path):
    c=Calc(path)
    count=0
    def visit(*unused):
        nonlocal count
        count+=1
    c.u.hook_add(UC_HOOK_BLOCK,visit)
    c.u.ctl_flush_tb()
    results={}
    for exp in EXPRESSIONS:
        count=0
        res=calc(c,exp)
        assert res[0]==0,(exp,res)
        results[exp]=(res,count)
    return results

def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('elf')
    cli.add_argument('--baseline')
    args=cli.parse_args()
    new=direct(args.elf)
    current=work(args.elf)
    if args.baseline:
        old=direct(args.baseline)
        previous=work(args.baseline)
        assert all(current[e][0]==previous[e][0] for e in EXPRESSIONS)
        assert all(new[a,n]<0.35*old[a,n] for a in (0,1,3) for n in (128,1024,4093))
        for k in ((0,0),(0,1),(1,24),(0,64),(3,1024)):
            print('fill instructions',k,old[k],'->',new[k])
        for e in EXPRESSIONS:
            print('Calc blocks',e,previous[e][1],'->',current[e][1])
    else:
        print('Calc blocks:',[(e,v[1]) for e,v in current.items()])

if __name__=='__main__':
    main()
