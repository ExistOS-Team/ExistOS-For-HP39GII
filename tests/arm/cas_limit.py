#!/usr/bin/env python3
"""Removable analytic limits: exact fractions, domain fallbacks, angles, UI, ON."""
import argparse
from fractions import Fraction as Q
from numeric import Calc,begin,take
from fd import session,snapshot,FatFs,H,frames
from unicorn import UC_HOOK_CODE

def run(c,e,d=False,g=False):
    begin(c,e,d,g);c.worker();return take(c)

def route(c):
    hits=[]
    tags={}
    for name,needle in [('old','_ZN4giac6_limitE'),('read','CalcLimit6Reader4read'),
                        ('calc','CalcLimitL5exact'),('pair','CalcLimit3Jet4pair'),
                        ('unary','CalcLimit3Jet5unary')]:
        sym,=[s for s in c.sym if needle in s and not s.startswith('__') and 'veneer' not in s]
        addr=c.sym[sym]&~1;tags[name]=sym
        c.u.hook_add(UC_HOOK_CODE,lambda *args,k=name:hits.append(k),begin=addr,end=addr)
    c.u.ctl_flush_tb()
    return hits,tags

def verify(r,ref,dec,digits=12):
    assert r[0]==0,r
    expected='0.0' if dec and not ref else str(ref)
    if Q(ref).denominator==1:
        assert r[1]==expected and not r[2],(r,expected)
        return
    exact,approx=(r[2],r[1]) if dec else (r[1],r[2])
    assert exact==expected,(exact,expected)
    assert abs(Q(approx)/ref-1) <= Q(6,10**digits),(approx,ref,digits)

def core(p):
    c=Calc(p);hits,tags=route(c)
    real=[
        ('(exp(x)-1)/x,x,0',1),('ln(1+x)/x,x,0',1),
        ('(exp(x)-1-x-x^2/2)/x^3,x,0',Q(1,6)),('(ln(1+x)-x+x^2/2)/x^3,x,0',Q(1,3)),
        ('(sqrt(1+x)-1)/x,x,0',Q(1,2)),('(sqrt(1+2*x)-1-x)/x^2,x,0',Q(-1,2)),
        ('(sqrt(1+4*x)-1-2*x)/x^2,x,0',-2),('(sinh(x)-x)/x^3,x,0',Q(1,6)),
        ('(cosh(x)-1)/x^2,x,0',Q(1,2)),('(tanh(x)-x)/x^3,x,0',Q(-1,3)),
        ('(1-exp(x))^2/x^2,x,0',1),('(exp(x-2)-1)/(x-2),x,2',1),
        ('ln(x)/(x-1),x,1',1),('(asinh(x)-x)/x^3,x,0',Q(-1,6)),
        ('(atanh(x)-x)/x^3,x,0',Q(1,3)),('(ln(1+x/3))/x,x=0,1',Q(1,3)),
        ('(sqrt(1+x)-1)/(sqrt(1+2*x)-1),x,0',Q(1,2)),
        ('(sqrt(1-2*x+x^2)-1+x)/x^2,x,0',0),
        ('(sqrt((1-x)^2)-1+x)/x^2,x,0',0),
        ('(sqrt(1-4*x+4*x^2)-1+2*x)/x^6,x,0',0),
        ('(sqrt(1-2*(x-1)+(x-1)^2)-1+(x-1))/(x-1)^2,x,1,1',0),
        ('(sqrt(1-2*(x-1)+(x-1)^2)-1+(x-1))/(x-1)^2,x,1,-1',0),
        ('(sqrt(1+8*x)-1-4*x+8*x^2-32*x^3+160*x^4-896*x^5)/((8*x)^6),x=0,1',Q(-21,1024)),
        ('(100000000*2*x)/x,x,0',200000000),
        ('(t^3-8)/(t-2),t,2',12),('(t^3+8)/(t+2),t,-2',12),
        ('(x+x^2)^4/x^3,x,0',0),('x^6/(3*x^6),x,0',Q(1,3)),
        ('(exp(ln(1+x))-1)/x,x=0,-1',1),('x^2/(exp(x)-1-x),x=0,0',2),
        ('((x/(1+x))-x)/x^2,x,0',-1),('(-x^2)/(-5*x^2),x,0',Q(1,5)),
    ]
    angular=[
        ('sin(x)/x,x',1),('sin(t)/t,t=0,1',1),('sin(t)/t,t=0,-1',1),
        ('sin(x)/x,x,0,-1',1),('sin(x)/x,x,0,1',1),
        ('sin(3*x)/x,x,0',3),('(1-cos(x))/x^2,x,0',Q(1,2)),
        ('(sin(x)-x)/x^3,x,0',Q(-1,6)),('(tan(x)-x)/x^3,x,0',Q(1,3)),
        ('(asin(x)-x)/x^3,x,0',Q(1,6)),('(atan(x)-x)/x^3,x,0',Q(-1,3)),
        ('(sin(x)-x+x^3/6)/x^5,x,0',Q(1,120)),('(cos(x)-1+x^2/2)/x^4,x,0',Q(1,24)),
        ('(cos(x)-1+x^2/2-x^4/24)/x^6,x,0',Q(-1,720)),
        ('(sin(3*x)-3*sin(x))/x^3,x,0',-4),('(sin(x)-tan(x))/x^3,x,0',Q(-1,2)),
        ('(1-cos(x)^2)/x^2,x,0',1),('(sin(x)^2-x^2)/x^4,x,0',Q(-1,3)),
        ('(sin(x)-x)/(exp(x)-1-x-x^2/2),x,0',-1),
        ('(tan(2*x)-sin(2*x))/(1-cos(x)),x,0',0),
        ('(exp(sin(x))-1-x)/x^2,x,0',Q(1,2)),('(ln(1+sin(x))-x)/x^2,x,0',Q(-1,2)),
        ('sin(sin(x))/sin(3*x),x,0',Q(1,3)),('sin(100000000*x)/sin(7*x),x,0',Q(100000000,7)),
        ('sin(100000001*x)/x,x,0',100000001),('sin(268435455*x)/x,x,0',268435455),
        ('sin(sin(sin(sin(sin(sin(sin(sin(x))))))))/x,x,0',1),
        ('sin(3*x-9)/(x-3),x,3',3),
    ]
    for deg in (False,True):
        for dec in (False,True):
            for body,ref in real+([] if deg else angular):
                e='limit('+body+')';hits.clear()
                result=run(c,e,dec,deg)
                try:
                    assert 'calc' in hits and 'read' in hits and 'old' not in hits
                    verify(result,ref,dec)
                except AssertionError as ex:raise AssertionError((e,dec,deg,ref,result,hits,ex)) from ex
    for expr in ['Digits(6)','Digits(12)']:
        run(c,expr)
        hits.clear()
        assert run(c,'limit((sin(x)-x)/x^3,x,0)')[:2]==(0,'-1/6')
        assert 'read' in hits and 'old' not in hits,(expr,hits)
        assert run(c,'ans')[:2]==(0,'-1/6')
        assert run(c,'normal(ans*6)')[:2]==(0,'-1')
    print('PASS',len(real)*4+len(angular)*2,'certified exact/DEC limits, RAD/angle-free DEG, default epsilon round-trip, Ans')
    return tags

def ui(p,tags):
    expr=b'limit((sin(x)-x)/x^3,x,0)'
    seed=b'E\t'+expr+b'\t0\n'
    v=FatFs({H:snapshot(1,seed)})
    frames.clear()
    req,changes,_=session(p,'UP F1 ENTER . . F3 F3 SH ENTER ENTER . .',v)
    assert req==[(expr,0),(b'ans',0)] and not changes,(req,changes)
    assert frames[4]!=frames[5] and frames[4]==frames[6]
    result=b'\t-1/6\t-0.166666666667\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+b'E\t'+expr+result+b'E\tans'+result),v.files['/calc_history.bak']
    w=FatFs({H:snapshot(1,seed)})
    req,changes,_=session(p,'UP F1 ENTER . . F3 UP F2 ENTER . .',w)
    assert req==[(expr,0),(b'-0.166666666667',0)] and not changes,(req,changes)
    print('PASS F3 reversible toggle and decimal copy, exact Ans, no hidden request')
    for branch,expr in [('read',b'limit((sqrt(1+x)-1)/x,x,0)'),
                        ('pair',b'limit((sin(x)-x)/x^3,x,0)'),
                        ('unary',b'limit((asin(x)-x)/x^3,x,0)')]:
        seed=b'E\t'+expr+b'\t0\n'
        v=FatFs({H:snapshot(1,seed)})
        keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
        requests,changes,paused=session(p,keys,v,hold=3,skip=1,pause_at=(tags[branch],1))
        assert requests==[(b'43/47',0),(expr,0),(b'ans',0)] and not changes,(branch,requests,changes)
        assert len(paused)==4 and paused[0]==paused[1]
        lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
        assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS ON interrupts in three branches retain 43/47 + history')

def controls(p,old):
    original=[
        'sin(x)/x,x,0','sin(3*x)/x,x=0','(sin(x)-x)/x^3,x,0',
        '(sqrt(1+x)-1)/x,x,0','(exp(x)-1)/x,x=0,1','(1-cos(x))/x^2,x,0',
        '(x^3-8)/(x-2),x,2','ln(1+x)/x,x,0',
    ]
    other=[
        'abs(x)/x,x,0','abs(x)/x,x,0,1','abs(x)/x,x,0,-1','1/x,x,0',
        '1/x,x=0,1','1/x,x=0,-1','ln(x)/x,x,0','sin(x)/x^2,x,0',
        'sqrt(x)/sqrt(x),x,0','sqrt(1-x^2)/(x-1),x,1,-1',
        '(1+1/x)^x,x,infinity','(1+x)^(1/x),x,0','sin(x)/x,x,0.0',
        'sin(1.5*x)/x,x,0','sin(1/x)/x,x,0','(x*(1/x))/x,x,0',
        '(x+1)/x,x,0','x/(x-x),x,0','x/0,x,0','(x-pi)/sin(x),x,pi',
        'sin(x)/x,x,0,2','sin(x)/x,x=0,-2','x/(1+x),x,0',
        'sin(x)/x,xx,0','sin(aa)/aa,aa,0','x/y,x,0','sin(x)/x,y,0',
        'sin(268435456*x)/x,x,0','(100000000*3*x)/x,x,0',
        '(sqrt(x^2)-x)/x^2,x,0','(sqrt(x^2)-x)/x^2,x,0,-1','(sqrt(x^2)-x)/x^2,x,0,1',
        '(sqrt(1-2*x+x^2)-1+x^2)/x^2,x,0','(sqrt(1-2*x+x^2)-1+x^2)/x^2,x,0,-1',
        '(sqrt(1-2*x+x^2)-1+x^2)/x^2,x,0,1',
        'x^7/x^7,x,0','x^x/x,x,0','(x^0-1)/x,x,0','(x^(-1)-1)/x,x,0',
        'sin(x)/x,x,0,1,1','(x+1-1+1-1+1-1+1-1+1-1)/x,x,0',
        'sin('*13+'x'+')'*13+'/x,x,0',
    ]
    count=0
    for deg in (False,True):
        for dec in (False,True):
            a=Calc(old);b=Calc(p);hits,_=route(b)
            for body in (['sin(x)/x,x,0','(1-cos(x))/x^2,x,0'] if deg else original)+other:
                e='limit('+body+')';hits.clear()
                before=run(a,e,dec,deg);after=run(b,e,dec,deg)
                assert before==after,(e,dec,deg,before,after,hits)
                assert not (body in other or deg) or 'old' in hits,(e,deg,hits,after)
                count+=1
    for setup in ('complex_mode(1)','complex_variables(1)','assume(x>0)','x:=3/5','autosimplify(0)','autosimplify(2)','epsilon(0.01)'):
        a=Calc(old);b=Calc(p);hits,_=route(b)
        for e in (setup,'limit(sin(x)/x,x,0)','limit((exp(x)-1)/x,x,0)','ans','x','assumptions'):
            hits.clear()
            before=run(a,e);after=run(b,e)
            assert before==after,(setup,e,before,after,hits)
            if setup in ('complex_mode(1)','complex_variables(1)','assume(x>0)','x:=3/5','epsilon(0.01)'):
                assert 'read' not in hits,(setup,e,hits)
            count+=1
    for seq in [('u:=0','limit((u:=2)*x/x,x,0)','u','ans'),
                ('u:=2','limit(sin(u*x)/x,x,0)','u','x','ans'),
                ('x:=5','limit(ln(x)/(x-1),x,1)','x','ans'),
                ('1/3','limit(sin(ans*x)/x,x,0)','x','ans'),
                ('2','1+limit(sin(x)/x,x,0)','ans','x')]:
        a=Calc(old);b=Calc(p);hits,_=route(b)
        for e in seq:
            hits.clear()
            before=run(a,e);after=run(b,e)
            assert before==after and ('read' not in hits or 'old' in hits),(seq,e,before,after,hits)
            count+=1
    print('PASS',count,'baseline commands: poles, cut, domains, DEG trigonometry, setups, side effects, budgets and Ans')
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf');parser.add_argument('--baseline')
    args=parser.parse_args()
    tags=core(args.elf)
    ui(args.elf,tags)
    if args.baseline:controls(args.elf,args.baseline)
