#!/usr/bin/env python3
"""Solve: clustered roots, independent decimal truth, explicit Ans replay and UI.
Use PYTHONPATH=tests/arm:build/arm-sim; kit includes cas_scalar_solve.py beside this file.
"""
import argparse,ast,json,re
from decimal import Decimal as D, getcontext
from cas_scalar_solve import run,hit,Calc
from calc import RESULT
from fd import session,snapshot,DEC,A3,CFG,FatFs,H
getcontext().prec=80

def number(node):
    if isinstance(node,ast.Constant) and type(node.value) is int:return D(node.value)
    if isinstance(node,ast.UnaryOp) and isinstance(node.op,ast.USub):return -number(node.operand)
    if isinstance(node,ast.BinOp):
        x,y=number(node.left),number(node.right)
        if isinstance(node.op,ast.Add):return x+y
        if isinstance(node.op,ast.Sub):return x-y
        if isinstance(node.op,ast.Mult):return x*y
        if isinstance(node.op,ast.Div):return x/y
    if isinstance(node,ast.Call) and isinstance(node.func,ast.Name) and node.func.id=='sqrt':
        assert len(node.args)==1 and not node.keywords
        return number(node.args[0]).sqrt()
    raise AssertionError(ast.dump(node))

def formula(m,s,L,R,rev):
    # y=s*x-1: P=y²+my-1, Q=P+y(my-1); at P=0 and y>0, Q=-y³<0.
    p=f'x^2{(m-2)*s:+d}*x-{m}>{L}0'
    q=f'{m+1}*x^2{-(m+3)*s:+d}*x+1<{R}0'
    r='x>1' if s==1 else 'x<-1'
    return 'solve(['+','.join([q,r,p] if rev else [p,q,r])+'],x)'
def truth(m,s,L,R,text):
    match=re.fullmatch(r'list\[\(\(x(>=?)(.+)\) and \(x(<=?)(.+)\)\)\]',text)
    assert match,text
    a=(2-m+D(m*m+4).sqrt())/2
    b=(m+3+D((m+3)**2-4*(m+1)).sqrt())/(2*(m+1))
    assert 1<a<b and b-a<D('1e-8'),(a,b)
    if s<0:a,b,L,R=-b,-a,R,L
    assert (match[1],match[3])==('>'+L,'<'+R)
    for k,q in [(2,a),(4,b)]:
        trial=number(ast.parse(match[k],mode='eval').body)
        assert abs(trial-q)<D('1e-65'),(text,trial,q)
    return b-a
def meta(c):
    return bytes(c.u.mem_read(RESULT+520,4))
def check(c,e,d=False,g=False):
    r=run(c,e,d,g)
    assert r[0]==0,(e,r)
    return r
def precision(p):
    count=0;widths=[]
    for s in (1,-1):
        for m in (128,199,501,768,1999,2000,4000,8188):
            c=Calc(p)
            for L,R in [('',''),('=',''),('','='),('=','=')]:
                for d,g in [(False,False),(True,False),(False,True),(True,True)]:
                    e=formula(m,s,L,R,g)
                    _,text,alt=check(c,e,d,g)
                    assert not alt and meta(c) in (b'\0'*4,b'\0\x04\0\0'),(e,d,g,text,alt,meta(c))
                    widths.append(truth(m,s,L,R,text));count+=1
                    a=['ans','ans()','ans(0)','ans(-1)'][count%4]
                    assert check(c,a,True,g)==(0,text,'') and meta(c)==b'\0'*4,(a,text,meta(c))
                    if count%5==0:
                        assert check(c,'ans[0]',True,g)[1]==text[5:-1] and meta(c)[0]==0
                        assert check(c,'ans',True,g)[1]==text[5:-1] and meta(c)[0]==0
    print('PASS narrow',count,'ordered intervals, Ans replay; min/max widths',*(f'{z:.9e}' for z in [min(widths),max(widths)]))
    c=Calc(p)
    for s in (1,-1):
        r=check(c,formula(64,s,'','',False),True)
        assert meta(c)[0]==1 and '1.01562119' in r[1] and '1.01562125' in r[1]
    e=formula(2000,1,'','',False)
    for d in range(1,14):
        c=Calc(p);h,_=hit(c)
        assert check(c,f'Digits({d})')[1]==str(d)
        h.clear()
        r=check(c,e,True)
        assert meta(c)[0]==0 and 'intervals' in h and 'giac' not in h
        truth(2000,1,'','',r[1])
        assert check(c,'solve(x!=x,x)')[1]=='[]'
        for sci in (0,1):
            if sci:assert check(c,'scientific_format(1)')[1]=='1'
            for z in ('solve((50*x-49)*(49*x-48)=0,x)','ans'):
                _,exact,alt=check(c,z)
                assert exact=='list[48/49,49/50]' and not meta(c)[0]
                if d<=3:assert not alt and not meta(c)[1],(d,sci,z,alt)
                else:
                    a,b=alt[5:-1].split(',')
                    assert D(a)<D(b),(d,sci,z,alt)
            r=check(c,'ans',True)
            assert r[1]=='list[.979591837,.98]' and meta(c)[0]
            assert check(c,'Digits()')[1]==str(d)
    print('PASS 1..13 Digits, AUTO/SCI: no identical F3 pair; ordinary DEC still distinct')
    for eps in ('0.01','0.00000000000101','0.00000000000099'):
        c=Calc(p);h,_=hit(c)
        check(c,'epsilon('+eps+')');check(c,'Digits(6)');h.clear()
        check(c,'solve(x^2=2,x)')
        assert 'giac' in h and not {'finite','intervals','Cut4make'}.intersection(h),(eps,h)
    print('PASS actual custom epsilon outside both defaults remains on original Giac')
def budget(p):
    c=Calc(p)
    for row in ('x^2+x','2*x^2+x','3*x^2-8189*x'):
        t='solve(['+','.join(row+'!='+str(k)for k in [1,3,4,7,8,9])+'],x)'
        assert check(c,'43/47')[1]=='43/47'
        assert run(c,t)==(4,'Solve result too large',''),(row,run(c,t))
        assert check(c,'ans')[1]=='43/47'
        r=run(c,t,True)
        assert r[:2]==(5,'Result too long - use ans'),(row,r)
        assert check(c,'size(ans)')[1]=='13',row
    print('PASS structural over-budget preserves 43/47, text overflow keeps all 13 DEC regions')
def compatible(p,old):
    count=0
    a,b=Calc(old),Calc(p)
    for t in ('list[1/2,1/2]','list[sqrt(2),sqrt(2)]','list[1,1]','[1/2,1/2]','[1/3,1/4]',
              'list[2,1,3]','list[1/3,1/3,1/4]','list[4094/4095,4095/4096]','list[1/3,1/2]',
              'list[0.125,0.25]','[1/2,[1/3]]','[[1/2,1],[0,1/3]]','43/47','1/3','sqrt(3)'):
        for command,dec in [(t,False),('ans',False),('ans',True),('ans',False),('1/3',True),('ans',True)]:
            x=run(a,command,dec);y=run(b,command,dec)
            assert x==y and meta(a)==meta(b),(t,command,dec,x,y,meta(a),meta(b))
            count+=1
    c=Calc(p)
    for t in ['solve(x!=2,x)','solve(3*x!=1,x)','solve(x^2!=2,x)']:
        check(c,t);check(c,'ans',True);assert meta(c)[0]==1
    print('PASS',count,'unrelated history commands and repeated-cut holes')
def ui(p):
    expr=formula(2000,1,'','',False).encode()
    exact=b'list[((x>(2000/(sqrt(1000001)+999))) and (x<(1/4002*(sqrt(4004005)+2003))))]'
    seed=b'E\t'+expr+b'\t0\n'
    cfg=None
    for digits in (0,6,9,12,13):
        v=FatFs({H:snapshot(1,seed)})
        if cfg:
            cfg['calc_digits']=digits
            v=FatFs({H:snapshot(1,seed),CFG:json.dumps(cfg).encode()})
        keys=('' if cfg else DEC)+'UP F1 ENTER . . F3 ON SH ENTER ENTER . . 1 SLASH 3 ENTER . .'
        req,mode,_=session(p,keys,v)
        assert req==[(expr,1),(b'ans',1),(b'1/3',1)] and mode==([] if cfg else [1]),(digits,req,mode)
        cfg=json.loads(v.files[CFG])
        assert cfg['calc_approx'] and cfg['calc_digits']==digits
        third=A3 if not digits else b'A\t1/3\t0.'+b'3'*digits+b'\t1/3\n'
        assert v.files['/calc_history.bak']==snapshot(2,seed+b'E\t'+expr+b'\t'+exact+b'\nE\tans\t'+exact+b'\n'+third)
    print('PASS physical-key DEC setup, all 5 UI caps, F3, Ans, exact history, then ordinary DEC')
    c=Calc(p)
    tags=[s for s in c.sym if 'CalcPolynomial' in s and 'protectReplay' in s and 'veneer' not in s]
    assert len(tags)==1,tags
    v=FatFs({H:snapshot(1,seed)})
    keys=DEC+'UP F1 ENTER . . SH ENTER ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    req,mode,pause=session(p,keys,v,hold=3,skip=1,pause_at=(tags[0],1))
    assert req==[(expr,1),(b'ans',1),(b'ans',1)] and mode==[1] and len(pause)==4
    assert v.files['/calc_history.bak']==snapshot(2,seed+b'E\t'+expr+b'\t'+exact+b'\nE\tans\t'+exact+b'\n')
    print('PASS ON inside direct replay, no stale mode or interrupted answer')
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    args=parser.parse_args()
    precision(args.elf)
    budget(args.elf)
    if args.baseline:compatible(args.elf,args.baseline)
    ui(args.elf)
