"""ARM926 actual RREF typing, exact radicals, CopyR, matrix/list and numeric guards."""
import argparse
import ast
import hashlib
import io
import re
from contextlib import redirect_stdout
from decimal import Decimal, localcontext
from unicorn import UC_HOOK_BLOCK
from compact import stats
from editor import replay
from fd import H, DEC, KEYS, FatFs, frames, session, snapshot
from matrix_fd import calc, Calc

KEYS.update(AL=56, COMMA=48)
# Real keyboard labels ALPHA, 9, 9, sin, cos = rref. No seeded history.
TYPE = ('AL 9 9 SIN COS AL AL LP SH 5 SH X2 3 RP COMMA SH X2 2 RP COMMA 1 SH 6 '
        'COMMA SH 5 1 COMMA 2 COMMA 3 SH 6 RP ENTER . . ')
RREF = 'rref([sqrt(3),sqrt(2),1],[1,2,3])'
NESTED = 'rref([[sqrt(3),sqrt(2),1],[1,2,3]])'
SOLVE = 'linsolve([sqrt(3)*x+sqrt(2)*y=1,x+2*y=3],[x,y])'
ROOTS = ('1/5*(sqrt(2)+2*sqrt(3)-3*sqrt(6)-3)', '-1/10*(sqrt(2)+2*sqrt(3)-3*sqrt(6)-18)')
EXACT = '[[1,0,%s],[0,1,%s]]' % ROOTS
TEXT = ('-1.09403081017','2.04701540508')
VIEW = '[[1,0,%s],[0,1,%s]]' % TEXT
DEC_VIEW = '[[1,0.0,-1.09403081],[0.0,1,2.04701541]]'
CASES = [(3,2,1,1,2,3),(3,5,2,1,1,4),(5,7,-1,1,3,4),
         (2,5,-3,2,7,-3),(7,11,2,-3,-8,1),(17,23,5,-1,2,6)]


def proof(c):
    # Independent Cramer's rule, not evaluation of Giac's printed answer.
    with localcontext() as ctx:
        ctx.prec=70
        for p,q,k,a,b,t in CASES:
            expr=f'rref([sqrt({p}),sqrt({q}),{k}],[{a},{b},{t}])'
            code,primary,alt=calc(c,expr)
            assert not code and alt and 'sqrt(' in primary, (expr,code,primary,alt)
            data=ast.literal_eval(alt)
            assert len(data)==2 and [r[:2] for r in data]==[[1,0],[0,1]]
            assert all(len(r)==3 for r in data)
            u,v=Decimal(p).sqrt(),Decimal(q).sqrt()
            det=u*b-v*a
            x,y=(k*b-v*t)/det,(u*t-k*a)/det
            for r,z in zip(data,[x,y]):
                assert abs(Decimal(str(r[2]))-z) <= Decimal('0.50001').scaleb(z.adjusted()-11)
            if expr==RREF:
                assert primary==EXACT and alt==VIEW
                s=Decimal(2).sqrt()+2*Decimal(3).sqrt()-3*Decimal(6).sqrt()
                assert abs((s-3)/5-x)<Decimal('1e-66') and abs((18-s)/10-y)<Decimal('1e-66')
    assert calc(c,NESTED)==(0,EXACT,VIEW)
    assert calc(c,SOLVE)[2]=='[%s,%s]' % TEXT
    for e,d in zip(ROOTS,TEXT):
        assert calc(c,e)==(0,e,d)
    assert calc(c,'[[sqrt(3)-sqrt(2),sin(1)]]')[2]=='[[0.317837245196,0.841470984808]]'
    assert calc(c,'solve(x^2=2,x)')[2]=='list[-1.41421356237,1.41421356237]'
    for e,d in [('matrix[[1/3,2/3]]','matrix[[0.333333333333,0.666666666667]]'),
                ('list[1/3,2/3]','list[0.333333333333,0.666666666667]'),
                ('list[[1/3,1/2]]','list[[0.333333333333,0.5]]'),
                ('[1/3,[1/2]]','[0.333333333333,[0.5]]'),
                ('[1/3,2/3]','[0.333333333333,0.666666666667]')]:
        assert calc(c,e)==(0,e,d)
        assert calc(c,e,True)[2]==e
        assert calc(c,d)[1].startswith(e.split('[')[0]+'[')
    assert calc(c,'['+','.join(['1/3']*24)+']')[2].count('.')==24
    for e in ('set[1/2,1/3]','poly1[1/2,1/3]','1/3,1/2','list[[1/3,x]]','[1/2,1..2]',
              '[[x,1/2]]','[1/3,i]','[1/3,[1/2,i]]','[sqrt(-1),1/2]','[1/3,inf]',
              '1/2_m','['+','.join(['1/3']*25)+']'):
        code,p,alt=calc(c,e)
        assert p and not alt,(e,p,alt)
    for e in ('0.75','[1/3,0.75]','[0.75,sqrt(3)]','[[0.75,1/3]]'):
        assert not calc(c,e,True)[2],e
    assert calc(c,'[sqrt(2),1/2,1e-309]')[2]=='[1.41421356237,0.5,1e-309]'
    for e in ('sqrt(100000001)-10000','sqrt(10^24+1)-10^12','1/(sqrt(100000001)-10000)'):
        for x in (e,'['+e+']','[['+e+']]'):
            assert calc(c,x)[2]=='',x
    for e in ('exp(-400)*exp(-500)','sqrt(2)/exp(1000)'):
        for x in (e,'[1/3,'+e+']','[[1/3,'+e+']]'):
            assert calc(c,x)[2]==''
            assert calc(c,'7')[1]=='7'
            assert calc(c,x,True)==(4,'DEC out of range - retry EXACT','')
            assert calc(c,'ans')[1]=='7'
    assert calc(c,'Digits(6)')[1]=='6' and calc(c,'scientific_format(1)')[1]=='1'
    assert calc(c,RREF)[2]=='[[1,0,-1.09403e0],[0,1,2.04702e0]]'


def real_keys(path,old=False):
    v=FatFs()
    requests,modes,_=session(path,TYPE+'F3 UP F2 ENTER . .',v)
    assert requests==[(RREF.encode(),0),((EXACT if old else VIEW).encode(),0)] and not modes
    expected=snapshot(1,b'E\t'+RREF.encode()+b'\t'+EXACT.encode()+b'\n')
    t,h=replay(path,TYPE+'F3 F3 UP F4 F2 F3 F3',True)
    assert h==expected
    if not old:
        assert t[-8].frame==t[-6].frame!=t[-7].frame
        assert t[-1].frame==t[-3].frame!=t[-2].frame
        frames.extend(k.frame for k in t)
        w=FatFs({H:h})
        assert session(path,'UP F3 F6 F3',w)==([],[],[]) and not w.writes
    return sum(k.work for k in t[-10:-7]), h


def workflow(path):
    for row in (0,1):
        v=FatFs()
        keys=TYPE+f'F3 SH ENTER SH 5 {row} COMMA 2 SH 6 ENTER . . F3 UP F2 ENTER . .'
        r,m,_=session(path,keys,v)
        assert r==[(RREF.encode(),0),(f'ans[{row},2]'.encode(),0),(TEXT[row].encode(),0)] and not m,r
        assert b'\t'+ROOTS[row].encode()+b'\n' in v.files[H]
    v=FatFs()
    r,m,_=session(path,TYPE+'UP F4 F3 F1 ENTER . .',v)
    assert r==[(RREF.encode(),0),(VIEW.encode(),0)] and not m
    r,m,_=session(path,DEC+TYPE+'F3 UP F2 ENTER . .',FatFs())
    assert r[0]==(RREF.encode(),1) and r[1][1]==1 and b'sqrt(3)' in r[1][0] and m==[1]
    assert calc(Calc(path),RREF,True)[1]==DEC_VIEW
    for expr in (SOLVE,'solve(x^2=2,x)','matrix[[1/3,2/3]]','list[1/3,2/3]'):
        expected=calc(Calc(path),expr)[2].encode()
        data=snapshot(1,b'E\t'+expr.encode()+b'\t0\n')
        r,m,_=session(path,'UP F1 ENTER . . F3 UP F2 ENTER . .',FatFs({H:data}))
        assert r==[(expr.encode(),0),(expected,0)] and not m
    t,h=replay(path,TYPE+'F3 F3',False)
    assert t[-3].frame==t[-1].frame!=t[-2].frame
    frames.extend(k.frame for k in t)
    v=FatFs()
    target='_ZN12calc_radicalL4readERKN4giac3genERNS_6NumberEjRj'
    r,m,pending=session(path,TYPE.replace('ENTER . . ','ENTER ')+'F3 ON F3 . . F3 ON 7 ENTER . .',
                        v,hold=3,pause_at=(target,5))
    assert v.files[H]==snapshot(1,b'E\t7\t7\n')
    assert r==[(RREF.encode(),0),(b'7',0)] and not m and len(pending)==4


def measure(path):
    c=Calc(path)
    cost=0
    def block(*unused):
        nonlocal cost
        cost+=1
    c.u.hook_add(UC_HOOK_BLOCK,block)
    c.u.ctl_flush_tb()
    ordinary=[calc(c,e) for e in ('1+2','1/3','sin(1)','sqrt(2)','x^2','5!','pi','2*ans')]
    scalars=cost
    covered=sum(bool(calc(c,f'rref([sqrt({p}),sqrt({q}),{k}],[{a},{b},{t}])')[2])
                for p,q,k,a,b,t in CASES)
    return ordinary,scalars,covered,cost-scalars


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--baseline')
    ap.add_argument('elf')
    args=ap.parse_args()
    proof(Calc(args.elf))
    now=measure(args.elf)
    assert now[2]==6
    with redirect_stdout(io.StringIO()) as out:
        start,h=real_keys(args.elf)
        workflow(args.elf)
        count=len(frames)
        digest=hashlib.sha256(b''.join(frames)).hexdigest()[:16]
        stacks=re.findall(r'stack bytes touched UI/worker (\d+) (\d+)',out.getvalue())
        maximum=tuple(max(map(int,z)) for z in zip(*stacks))
    if args.baseline:
        old=measure(args.baseline)
        assert old[0]==now[0] and old[2]<now[2]
        with redirect_stdout(io.StringIO()):
            prev,disk=real_keys(args.baseline,True)
        assert h==disk
        before,after=stats(args.baseline),stats(args.elf)
        assert all(before[k][:2]==after[k][:2] for k in before)
        print('Six RREF previews:',old[2],'->',now[2],'; six ARM worker blocks:',old[3],'->',now[3])
        print('Original RREF ENTER + 2 idle:',prev,'->',start,'; eight scalar workers:',old[1],'->',now[1])
        print('20 rational matrix workers:',sum(r[-1] for r in before.values()),'->',
              sum(r[-1] for r in after.values()))
    print('PASS typed RREF, 70-digit reference, cancellation guard, true list/vector, Ans, disk, LCD;',
          count,'frames',digest,'UI/worker stack',maximum)
