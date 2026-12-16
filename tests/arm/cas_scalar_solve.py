#!/usr/bin/env python3
"""Real scalar solve: accepted rows, explicit/implicit exclusions, rejections, UI and ON.
Run with PYTHONPATH=tests/arm:build/arm-sim; accepts an optional pre-change ELF.
"""
import argparse
from numeric import Calc, begin, take
from fd import session,snapshot,FatFs,H,frames
from unicorn import UC_HOOK_CODE

def run(c,e,d=False,g=False):
    begin(c,e,d,g);c.worker();return take(c)

def hit(c):
    tags={}
    seen=[]
    for tag in c.sym:
        if 'CalcPolynomial' not in tag or tag.startswith('__') or 'veneer' in tag:continue
        for s in ('finite','intervals','Cut4make'):
            if s in tag:
                assert s not in tags,(tag,tags)
                tags[s]=tag;addr=c.sym[tag]&~1
                c.u.hook_add(UC_HOOK_CODE,lambda *q,k=s:seen.append(k),begin=addr,end=addr)
    c.u.ctl_flush_tb()
    original='_ZN4giac19_solve_uncompressedERKNS_3genEPKNS_7contextE'
    addr=c.sym[original]&~1
    c.u.hook_add(UC_HOOK_CODE,lambda *q:seen.append('giac'),begin=addr,end=addr)
    c.u.ctl_flush_tb()
    return seen,tags

def core(p):
    c=Calc(p);seen,tags=hit(c)
    panel=[
        ('solve(x!=2,x)','list[x<2,x>2]','list[2>x,x>2]'),
        ('solve(x<>2,x)','list[x<2,x>2]','list[2>x,x>2]'),
        ('solve(t!=1)','list[t<1,t>1]','list[1>t,t>1]'),
        ('solve(2*x^2<1,x)','list[((x>(-1/2*sqrt(2))) and (x<(1/2*sqrt(2))))]',
         'list[((x>-.707106781) and (.707106781>x))]'),
        ('solve(x^2+x<1,x)','list[((x>(1/2*(-sqrt(5)-1))) and (x<(1/2*(sqrt(5)-1))))]',
         'list[((x>-1.61803399) and (.618033989>x))]'),
        ('solve(x/8191!=1/8191,x)','list[x<1,x>1]','list[1>x,x>1]'),
        ('solve(x^2-8191*x+1=0)','list[2/(sqrt(67092477)+8191),1/2*(sqrt(67092477)+8191)]',
         'list[.122085217e-3,8190.99988]'),
        ('solve(x!=x,x)','[]','[]'),('solve(x+1!=x,x)','list[x]','list[x]'),
        ('solve([x^2=4,x!=2],x)','list[-2]','list[-2]'),
        ('solve([x!=-2,x^2=4],x)','list[2]','list[2]'),
        ('solve(x^2=4 and x!=2)','list[-2]','list[-2]'),
        ('solve([x^2=4,x!=3],x)','list[-2,2]','list[-2,2]'),
        ('solve([x^2=4,x!=2,x!=-2],x)','[]','[]'),
        ('solve([x^2=4,x!=x],x)','[]','[]'),
        ('solve([x^2=4,x+1!=x],x)','list[-2,2]','list[-2,2]'),
        ('solve([2*x^2+7*x+3=0,x!=-1/2],x)','list[-3]','list[-3]'),
        ('solve([(x-1)^2<=0,x!=1],x)','[]','[]'),
        ('solve(x^2!=4,x)','list[x<-2,((x>-2) and (x<2)),x>2]','list[(-2)>x,((x>-2) and (2>x)),x>2]'),
        ('solve(x^2+1!=0,x)','list[x]','list[x]'),
        ('solve([x^2<=4,x!=0],x)','list[((x>=-2) and (x<0)),((x>0) and (x<=2))]',
          'list[((x>=-2) and (0.0>x)),((x>0.0) and (2>=x))]'),
        ('solve((2*x-1)*(3*x-1),x)','list[1/3,1/2]','list[.333333333,.5]'),
        ('solve(-8191*x^2-8191*x=0,x)','list[-1,0]','list[-1,0.0]'),
        ('solve([x^2<=2,x^2>=2],x)','list[-sqrt(2),sqrt(2)]','list[-1.41421356,1.41421356]'),
        ('solve([x^2<=2,x^2>=2,x^2!=2],x)','[]','[]'),
        ('solve([x^2>=2,x^2<=2,3*x^2!=6],x)','[]','[]'),
        ('solve([(x-1)^2<=0,x^2!=2],x)','list[1]','list[1]'),
        ('solve(x^2-8191*x+1=0,x)','list[2/(sqrt(67092477)+8191),1/2*(sqrt(67092477)+8191)]',
         'list[.122085217e-3,8190.99988]'),
        ('solve([x^2=2,x!=1],x)','list[-sqrt(2),sqrt(2)]','list[-1.41421356,1.41421356]'),
    ]
    for g in (False,True):
        for d in (False,True):
            for e,exact,dec in panel:
                r=run(c,e,d,g)
                assert r[:2]==(0,dec if d else exact),(d,g,e,r)
    assert {'finite','intervals','Cut4make'}<=set(seen),(seen,tags)
    status,primary,alt=run(c,'solve((2*x-1)*(3*x-1),x)')
    assert (status,primary,alt)==(0,'list[1/3,1/2]','list[0.333333333333,0.5]')
    assert run(c,'ans')[:2]==(0,primary)
    assert run(c,'normal(ans[0]+ans[1])')[:2]==(0,'5/6')
    assert run(c,'solve([x^2<=2,x^2>=2],x)')[1]=='list[-sqrt(2),sqrt(2)]'
    assert run(c,'normal(ans[1]^2)')[:2]==(0,'2')
    t=run(c,'solve(x^2-8191*x+1=0,x)')
    assert t[2]=='list[0.0001220852173,8190.99987791]',t
    assert run(c,'normal(ans[0]*ans[1])')[:2]==(0,'1')
    long='solve([x^2!=2,x^2!=3,x^2!=5,x^2!=7,x^2!=11,x^2!=13],x)'
    assert run(c,long)[:2]==(5,'Result too long - use ans')
    assert run(c,'size(ans)')[:2]==(0,'13')
    print('PASS',4*len(panel),'explicit/implicit formulae + no stale Ans; RAD/DEG x EXACT/DEC')
    return tags

def controls(p,old):
    ordinary=[
        'solve(x^2=2,x)','solve(x^2=4)','solve(x^2-4,x)','solve((x+1)^2=0,x)','solve(-2*x^2+7*x-3=0,x)',
        'solve(2*x^2+7*x+3=0,x)','solve((2*x-1)*(3*x-1),x)','solve(x^2+1=0,x)',
        'solve(x^2<4,x)','solve(x^2>=4,x)','solve(x^2>=0,x)','solve([x^2=4,x>0],x)',
        'solve(x^2=x/2,x)','solve([x^2=4,x<=2],x)','solve(x^2-4=0,x)','solve(1-x^2=0,x)',
        'solve(x>=1/3,x)','solve(-1*x=3,x)','solve(3*x=2,x)','solve(x=x,x)','solve(x=x+1,x)']
    other=[
        'solve(x^3-x,x)','solve(1/x=1,x)','solve((x^2-4)/(x-2)=0,x)','solve(1/(x-2)=0,x)',
        'solve(x^2=2.0,x)','solve(0.5*x=1,x)','solve(x^2+sqrt(2)=0,x)',
        'solve(a*x=1,x)','solve(a*x+1=0,x)','solve([x+y=2,x-y=1],[x,y])',
        'linsolve([x+y=2,x-y=1],[x,y])','solve([x^2=4,1/x!=0],x)',
        'solve([x^2=4,x!=1.0],x)','solve([x^2=4,x!=i],x)','csolve([x^2=-1,x!=i],x)',
        'solve([x^2=4,x!=y],x)','solve(x!=a)','solve(x!=x,y)','solve(x!=x,[x])',
        'solve(x^2-1,[x])','solve(x^2-1,x=-1..1)','solve(x^2-1,x,0..1)',
        'solve(8192*x=3,x)','solve(x/8192=3,x)','solve(x/0=3,x)','solve(0*(1/x)=x,x)',
        'solve((x^2)^2=1,x)','solve(x^4=16,x)','solve(x^2=0,X)','solve(t123^2=4,t123)',
        'solve(x^0=0,x)','solve(0^0=x,x)','solve([x=1,x=1,x=1,x=1,x=1,x=1,x=1],x)',
        'solve([x^2=4,x>0 and x!=2],x+1)','solve((x-1)*(x+1)=0,x,=)',
        'csolve(x^2+1=0,x)','fsolve(x^2=4,x,1)','factor(x^2-4)',
        'subst(solve(x^2=4,x),x,1)','ans','x','2/3']
    count=added=0
    for g in [False,True]:
        for d in [False,True]:
            a,b=Calc(old),Calc(p);hits,_=hit(b)
            for e in ordinary+other:
                hits.clear()
                oldr=run(a,e,d,g);newr=run(b,e,d,g)
                if oldr!=newr and d and e in ordinary and oldr[:2]==newr[:2] and not oldr[2] and newr[2]:
                    assert newr[2]==run(Calc(old),e,False,g)[1],(e,newr)
                    added+=1
                else:assert oldr==newr,(e,d,g,oldr,newr,hits)
                assert e not in other or not hits or ('giac' in hits and 'Cut4make' not in hits),(e,hits)
                count+=1
    for setup in ('complex_mode(1)','complex_variables(1)','assume(x>0)','x:=3/5','autosimplify(0)','autosimplify(2)','epsilon(0.01)'):
        a,b=Calc(old),Calc(p);hits,_=hit(b)
        for e in (setup,'solve(x^2=4,x)','solve(x^2-4,x)','ans','x','assumptions'):
            hits.clear();x,y=run(a,e),run(b,e)
            assert x==y,(setup,e,x,y,hits)
            if setup in ('complex_mode(1)','complex_variables(1)','assume(x>0)','x:=3/5','epsilon(0.01)'):
                assert not {'finite','intervals','Cut4make'}.intersection(hits),(setup,e,hits)
            count+=1
    for seq in [('u:=0','solve([x^2=4,x!=(u:=2)],x)','u','ans'),
                ('u:=2','solve([x=u,x!=u],x)','u','x','ans'),
                ('t:=2','solve(t!=1)','t','ans'),
                ('x:=7','solve(x^2=4,x)','x','solve(x!=2,x)','x')]:
        a,b=Calc(old),Calc(p);hits,_=hit(b)
        for e in seq:
            hits.clear()
            x,y=run(a,e),run(b,e)
            assert x==y and not {'finite','intervals','Cut4make'}.intersection(hits),(seq,e,x,y,hits)
            count+=1
    print('PASS',count,'baseline commands, including',added,'independently verified new DEC alternates')

def ui(p,tags):
    expr=b'solve((2*x-1)*(3*x-1),x)'
    seed=b'E\t'+expr+b'\t0\n'
    v=FatFs({H:snapshot(1,seed)})
    frames.clear()
    req,changes,_=session(p,'UP F1 ENTER . . F3 F3 SH ENTER ENTER . .',v)
    assert req==[(expr,0),(b'ans',0)] and not changes
    assert frames[4]!=frames[5] and frames[4]==frames[6]
    assert v.files['/calc_history.bak']==snapshot(2,seed+b'E\t'+expr+b'\tlist[1/3,1/2]\nE\tans\tlist[1/3,1/2]\n')
    w=FatFs({H:snapshot(1,seed)})
    req,changes,_=session(p,'UP F1 ENTER . . F3 UP F2 ENTER . .',w)
    assert req==[(expr,0),(b'list[0.333333333333,0.5]',0)] and not changes
    print('PASS F3 visual toggle and decimal copy preserve exact Ans, no hidden request')
    for branch,expr in [('finite',b'solve([x^2=4,x!=2],x)'),('intervals',b'solve(x^2!=4,x)'),('Cut4make',b'solve(x^2!=2,x)')]:
        seed=b'E\t'+expr+b'\t0\n'
        v=FatFs({H:snapshot(1,seed)})
        keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
        requests,changes,paused=session(p,keys,v,hold=3,skip=1,pause_at=(tags[branch],1))
        assert requests==[(b'43/47',0),(expr,0),(b'ans',0)] and not changes,(branch,requests,changes)
        assert len(paused)==4 and paused[0]==paused[1]
        lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
        assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS interrupt all three branches, retain earlier 43/47 + history')
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf');parser.add_argument('--baseline')
    args=parser.parse_args()
    keys=core(args.elf)
    ui(args.elf,keys)
    if args.baseline:controls(args.elf,args.baseline)
